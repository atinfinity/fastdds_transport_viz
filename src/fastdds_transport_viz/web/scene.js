// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Pure scene functions of the web viewer: which pairs, ghosts and nodes to draw for the
// current filters, the column layout, the edge paths and the label positions. No DOM, no
// d3, so they run under Node for the unit tests (web/test/scene.test.js) and in the
// browser, where app.js reads them from globalThis.TransportVizScene (#136).

(function (root, factory) {
  const model = typeof module !== 'undefined' && module.exports ? require('./model.js') : root.TransportVizModel;
  const api = factory(model);
  root.TransportVizScene = api;
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
})(typeof globalThis !== 'undefined' ? globalThis : this, (modelApi) => {
  'use strict';
  const { isInternalTopic, filterRegex, visiblePairs, visibleNodesModel, bundle, pairWarns, pairKey, keyId, markedPairs, pruneNodes, serversOf, isIpcSplit } = modelApi;

  /** Mark of a visible pair, ' ' when none. */
  function markOf(vp, marks) {
    const m = marks.get(keyId(pairKey(vp.topic, vp.pair)));
    return m ? m.mark : ' ';
  }

  /** Ghosts that pass the topic / node / transport filters (a ghost's transport is known only with the before document). */
  function visibleGhosts(ghosts, f) {
    const re = filterRegex(f.topic);
    const nre = filterRegex(f.node);
    return ghosts.filter(g => {
      if (f.hideInternal && isInternalTopic(g.topic || { topic: g.key.topic })) return false;
      if (re && !re.test(g.key.topic)) return false;
      if (nre && !nre.test(g.key.writer_node) && !nre.test(g.key.reader_node)) return false;
      if (g.pair && !f.transports.has(g.pair.transport)) return false;
      return true;
    });
  }

  /**
   * The pairs, ghosts and node model to draw: `filter` (topic, node, transports,
   * hideInternal), then `changes only` against `deco` ({marks, ghosts}).
   */
  function visibleScene(fullModel, filter, changesOnly, deco) {
    let pairs = visiblePairs(fullModel, filter);
    const ghosts = visibleGhosts(deco.ghosts, filter);
    if (changesOnly) pairs = markedPairs(pairs, deco.marks);
    let { model, matched } = visibleNodesModel(fullModel, pairs, filter.node);
    // a ghost edge needs both of its nodes: those the after document still has by name
    const ghostNodes = ghosts.flatMap(g => [g.key.writer_node, g.key.reader_node]).filter(id => fullModel.nodes.has(id));
    if (filter.node) {
      const nre = filterRegex(filter.node);
      const keep = new Set([...model.nodes.keys(), ...ghosts.filter(g => nre && (nre.test(g.key.writer_node) || nre.test(g.key.reader_node)))
        .flatMap(g => [g.key.writer_node, g.key.reader_node])]);
      model = pruneNodes(fullModel, [], [...keep].filter(id => fullModel.nodes.has(id)));
    }
    if (changesOnly) model = pruneNodes(model, pairs, ghostNodes);
    return { pairs, ghosts, model, matched, marks: deco.marks };
  }

  const MARK_RANK = { '+': 3, '~': 2, ' ': 0 };

  /**
   * Bundled edges plus one dashed ghost edge per removed pair whose nodes are both still
   * there, each with `k`, its index among the parallel edges of the same node pair.
   * With `doc`, the document of the scene, each edge also gets its `traffic` (#255) unless
   * `withTraffic` is false (the default is true; app.js always passes it); `doc` also decides which edges are `warn` (the verdict of the table).
   */
  function sceneEdges(scene, doc, withTraffic = true) {
    const edges = bundle(scene.pairs, doc);
    for (const e of edges) {
      e.mark = e.pairs.reduce((best, vp) => { const m = markOf(vp, scene.marks); return MARK_RANK[m] > MARK_RANK[best] ? m : best; }, ' ');
      e.split = e.pairs.filter(vp => isIpcSplit(vp.pair)).length;
    }
    for (const g of scene.ghosts) {
      if (!scene.model.nodes.has(g.key.writer_node) || !scene.model.nodes.has(g.key.reader_node)) continue;
      edges.push({ id: g.id, source: g.key.writer_node, target: g.key.reader_node, transport: g.pair ? g.pair.transport : 'NONE',
        confidence: g.pair ? g.pair.confidence : 'certain', pairs: [], warn: false, mark: '-', ghost: g });
    }
    // one client -> server edge per attributed client node whose server is in view (#86);
    // no transport, no label, never bundled with the topic edges
    for (const n of scene.model.nodes.values()) {
      for (const s of serversOf(n)) {
        if (!scene.model.nodes.has(s)) continue;
        edges.push({ id: `client|${n.id}|${s}`, source: n.id, target: s, transport: 'NONE', confidence: 'certain', pairs: [], warn: false, mark: ' ', client: true });
      }
    }
    // parallel-edge index per (source,target) so bundles do not overlap
    const groups = new Map();
    for (const e of edges) {
      const g = [e.source, e.target].join('→');
      if (!groups.has(g)) groups.set(g, []);
      groups.get(g).push(e);
    }
    for (const list of groups.values()) list.forEach((e, i) => { e.k = i - (list.length - 1) / 2; });
    if (doc && withTraffic) for (const e of edges) e.traffic = edgeTraffic(e, doc);
    return edges;
  }

  // ---------------------------------------------------------------- measured bytes/s (#255)

  const prefixOf = (ep, guid) => (ep && ep.participant_guid_prefix) || String(guid || '').split('|')[0];
  const isMulticast = a => /^(22[4-9]|23\d)\.|^ff[0-9a-f]{2}:/i.test(a || '');

  const positive = n => Number.isFinite(n) && n > 0;

  /** Whether the document has statistics at all: without them no arrow was measured. */
  function hasStats(doc) { return !!(doc && doc.stats && doc.stats.enabled); }

  /**
   * The RTPS bytes/s measured on an arrow: what the writers' participants sent to locators
   * of the arrow's own transport towards the readers, over `observation_seconds`, so the mean
   * over the observation of `doc`. The counters (RTPS_SENT) belong to a participant and a
   * locator, not to a pair: every pair between the same two participants carries the same
   * numbers, so a locator counts once per writer participant and not once per pair. Returns
   * {bytesPerS, measured, pairs, multicast, why}: `bytesPerS` is null when nothing was
   * measured (`why` says the reason) and never 0: without a packet counted, an idle link and
   * one whose counters were lost look the same. `measured` is how many of the `pairs` of the
   * arrow it covers, `multicast` whether a multicast locator is in it.
   */
  function edgeTraffic(edge, doc) {
    const pairs = edge.pairs.length;
    const none = why => ({ bytesPerS: null, measured: 0, pairs, multicast: false, why });
    if (edge.ghost || edge.client || !pairs) return none('not a link of this document');
    if (edge.transport === 'NONE') return none('no transport');
    if (edge.transport === 'DATA_SHARING') return none('data-sharing sends no RTPS data');
    if (!hasStats(doc)) return none('no statistics in the document');
    if (!positive(doc.observation_seconds)) return none('no observation time in the document');
    const counters = new Map();   // writer participant and locator -> {bytes, multicast}
    const others = new Set();     // other transports with packets between the endpoints
    let measured = 0, available = false, delivered = false, invalid = false;
    for (const { pair, writer, reader } of edge.pairs) {
      const m = pair.measured;
      if (!m || !m.available) continue;
      available = true;
      const from = prefixOf(writer, pair.writer_guid);
      let found;
      if (Array.isArray(m.locators)) {
        for (const l of m.locators) if (l.kind !== edge.transport && l.packets > 0) others.add(l.kind);
        found = m.locators.filter(l => l.kind === edge.transport)
          .map(l => ({ key: `${from}|${l.kind}|${l.address}|${l.port}`, packets: l.packets, bytes: l.bytes, multicast: isMulticast(l.address) }));
      } else {
        // a document without `locators` has only the sum over every transport, usable when
        // the arrow's own transport is the only one in it
        const transports = m.transports || [];
        const own = transports.length === 1 && transports[0] === edge.transport;
        if (!own && m.packets > 0) for (const t of transports) if (t !== edge.transport || transports.length > 1) others.add(t);
        found = own ? [{ key: `${from}|${prefixOf(reader, pair.reader_guid)}`, packets: m.packets, bytes: m.bytes, multicast: false }] : [];
      }
      // a locator without a packet adds nothing: idle and lost counters look the same
      found = found.filter(l => l.packets !== 0);
      if (!found.length && m.delivered) delivered = true;
      // a pair with a counter that cannot be right is not covered, not even in part
      if (found.some(l => !positive(l.packets) || !positive(l.bytes))) { invalid = true; continue; }
      for (const { key, bytes, multicast } of found) counters.set(key, { bytes, multicast });
      if (found.length) measured++;
    }
    let bytes = 0, multicast = false;
    for (const c of counters.values()) {
      bytes += c.bytes;
      multicast = multicast || c.multicast;
    }
    const bytesPerS = bytes / doc.observation_seconds;
    if (!measured) {
      return none(!available ? 'the writer publishes no statistics' :
        invalid ? `the ${edge.transport} counters of the document are invalid` :
        others.size ? `no ${edge.transport} packet was counted, only ${[...others].sort().join(', ')}` :
        delivered ? `samples were delivered, but no ${edge.transport} packet was counted` :
        `no ${edge.transport} packet was counted, which does not tell an idle link from lost counters`);
    }
    if (!positive(bytesPerS)) return none(`the ${edge.transport} counters of the document are invalid`);
    return { bytesPerS, measured, pairs, multicast, why: '' };
  }

  // absolute, so that a width means the same in every document; the widest stays below the
  // 14 px between parallel arrows
  const WIDTH = { min: 1.5, max: 9, low: 1e3, high: 1e8 };

  /** Arrow width in px for a measured rate: log scale from 1 kB/s to 100 MB/s, clamped. */
  function edgeWidth(bytesPerS) {
    const t = Math.log(bytesPerS / WIDTH.low) / Math.log(WIDTH.high / WIDTH.low);
    return WIDTH.min + Math.max(0, Math.min(1, t)) * (WIDTH.max - WIDTH.min);
  }

  /** The curve ending `by` px earlier along its final direction: room for an arrowhead that a wide line must not cover. */
  function shortenCurve(c, by) {
    const dx = c[3].x - c[2].x, dy = c[3].y - c[2].y;
    const len = Math.hypot(dx, dy);
    if (!(len > by)) return c;
    return [c[0], c[1], c[2], { x: c[3].x - dx / len * by, y: c[3].y - dy / len * by }];
  }

  /** The label of a bundle at the frame of a dense process (#499): the topic, or how many, and how many nodes it reaches. */
  function frameLabel(d) {
    const topics = new Set(d.pairs.map(vp => vp.topic.topic));
    const topic = topics.size === 1 ? [...topics][0] : `${topics.size} topics`;
    const nodes = n => `${n} node${n === 1 ? '' : 's'}`;
    const tp = `${d.transport}${d.confidence === 'likely' ? '?' : ''}`;
    if (d.nodesTo) return `${topic} \u00b7 ${nodes(d.nodes)} \u2192 ${nodes(d.nodesTo)} \u00b7 ${tp}`;
    return d.dir === 'in' ? `${topic} \u2192 ${nodes(d.nodes)} \u00b7 ${tp}` : `${nodes(d.nodes)} \u2192 ${topic} \u00b7 ${tp}`;
  }
  /** Text of an edge label: topic (or count) and transport, with the change mark in front and, for pairs split by their IPC namespaces, what keeps them off SHM (#254). */
  function edgeLabel(d) {
    if (d.client) return '';
    const label = d.ghost ? `${d.ghost.key.topic} · removed` : d.frame ? frameLabel(d) :
      d.pairs.length === 1 ? `${d.pairs[0].topic.topic} · ${d.transport}${d.confidence === 'likely' ? '?' : ''}` : `${d.pairs.length} topics · ${d.transport}${d.confidence === 'likely' ? '?' : ''}`;
    return (d.mark === ' ' ? '' : d.mark + ' ') + label + (d.split ? ' · ✕ IPC split' : '');
  }

  // ---------------------------------------------------------------- dense processes (#499)
  /** Thresholds of the summary of a dense process: its frame must hold more than `L.maxRows` nodes and more than `denseEdges` arrows between them. */
  const D = { denseEdges: 30 };
  const processOf = (model, id) => { const n = model.nodes.get(id); return n ? n.process_key : null; };
  /**
   * The processes whose inside arrows are too many to read (#499): more than `L.maxRows`
   * nodes (a frame of several columns) and more than `D.denseEdges` arrows with both ends in
   * the process, a self loop included. key -> {label, nodes, inside, warn}; the others are absent.
   */
  function denseProcesses(model, edges) {
    const dense = new Map();
    for (const [key, info] of processInsides(model, edges)) if (info.dense) dense.set(key, info);
    return dense;
  }
  /**
   * Every process of two or more nodes (#516), dense or not, with the number of its inside arrows (0 included):
   * key -> {label, nodes, inside, warn, dense}. `dense` is the verdict of denseProcesses, whose entries are
   * these very objects; a process of one node is absent.
   */
  function processInsides(model, edges) {
    const nodes = new Map();
    for (const n of model.nodes.values()) if (n.process_key) nodes.set(n.process_key, (nodes.get(n.process_key) || 0) + 1);
    const inside = new Map();
    for (const e of edges) {
      const key = processOf(model, e.source);
      if (!key || key !== processOf(model, e.target)) continue;
      const c = inside.get(key) || { inside: 0, warn: 0 };
      c.inside++;
      if (e.warn) c.warn++;
      inside.set(key, c);
    }
    const all = new Map();
    for (const [key, count] of nodes) {
      if (count < 2) continue;
      const c = inside.get(key) || { inside: 0, warn: 0 };
      all.set(key, { label: ((model.processes && model.processes.get(key)) || {}).label || key, nodes: count, inside: c.inside,
        warn: c.warn, dense: count > L.maxRows && c.inside > D.denseEdges });
    }
    return all;
  }
  /**
   * The edges to draw: all of them, but the inside arrows of a dense process that is not
   * `expanded` (a Set of process keys, or every one with `all`), and those of a process in `matrix` (a Set of
   * process keys drawn as a node matrix (#510): never, and the process counts as folded whatever `expanded` / `all` say). Those stay when they touch the
   * selected node, are the selected edge / pair / ghost, or carry a change mark.
   * The arrows between such a summarised process and a node outside it are bundled into one
   * frame edge per (outside node, process, direction, transport) (#499), unless they are
   * selected, marked, removed (ghosts) or client links. A frame edge ends at the frame, not
   * at a node: `source` / `target` is `frame:<process key>` there. Without a dense process the
   * input array itself is returned.
   */
  function drawnEdges(edges, model, dense, { expanded = new Set(), selection = null, all = false, doc = null, matrix = new Set() } = {}) {
    if (!dense.size) return edges;
    const sel = selection;
    const folded = key => !!key && dense.has(key) && (matrix.has(key) || (!all && !expanded.has(key)));
    // the node selected inside a dense process draws its arrows one by one; an outside node's stay bundled
    const selKey = sel && sel.kind === 'node' ? processOf(model, sel.id) : null;
    const selected = e => !!sel && (
      (sel.kind === 'node' && !!selKey && dense.has(selKey) && (e.source === sel.id || e.target === sel.id)) ||
      (sel.kind === 'pair' && !!e.pairs && e.pairs.some(p => p.id === sel.id)) ||
      (sel.kind === 'problem' && !!sel.ids && !!e.pairs && e.pairs.some(p => sel.ids.has(p.id))) ||
      ((sel.kind === 'edge' || sel.kind === 'ghost') && e.id === sel.id));
    const out = [];
    const frames = new Map();
    for (const e of edges) {
      const sk = processOf(model, e.source), tk = processOf(model, e.target);
      // a matrix draws no arrow inside its process, whatever is selected or marked (the cells carry that)
      if (sk && sk === tk && matrix.has(sk)) continue;
      if (sk && sk === tk && folded(sk)) {
        // the arrows inside the process of the selected node are lines only (`quiet`: no label, the panel has the details)
        if (selected(e) && sel.kind === 'node') out.push({ ...e, quiet: true });
        else if (selected(e) || (e.mark !== undefined && e.mark !== ' ')) out.push(e);
        continue;
      }
      const fs = folded(sk), ft = folded(tk);
      if ((!fs && !ft) || e.client || e.ghost || !e.pairs || selected(e) || (e.mark !== undefined && e.mark !== ' ')) { out.push(e); continue; }
      // the frame end is the target when only it is folded (or both are: then the source frame leads)
      const key = fs ? sk : tk;
      const dir = fs ? 'out' : 'in';
      const other = fs ? (ft ? `frame:${tk}` : e.target) : e.source;
      const id = `frame|${key}|${other}|${dir}|${e.transport}`;
      let f = frames.get(id);
      if (!f) {
        f = { id, source: fs ? `frame:${sk}` : e.source, target: ft ? `frame:${tk}` : e.target, transport: e.transport,
          confidence: 'certain', pairs: [], warn: false, mark: ' ', split: 0, frame: key, dir, k: 0, ends: new Set(), ends2: new Set() };
        frames.set(id, f);
        out.push(f);
      }
      f.pairs.push(...e.pairs);
      if (e.confidence === 'likely') f.confidence = 'likely';
      if (e.warn) f.warn = true;
      f.split += e.split || 0;
      f.ends.add(fs ? e.source : e.target);
      if (fs && ft) f.ends2.add(e.target);
    }
    // parallel frame edges between the same two ends (directions, transports) are spread apart
    const groups = new Map();
    for (const f of frames.values()) {
      const g = [f.source, f.target].sort().join('\u2194');
      if (!groups.has(g)) groups.set(g, []);
      groups.get(g).push(f);
    }
    for (const list of groups.values()) list.forEach((f, i) => { f.k = (i - (list.length - 1) / 2) * 2; });   // twice the usual spread: their labels sit side by side
    for (const f of frames.values()) {
      // the bytes/s of the bundle: what edgeTraffic makes of all its pairs (a counter shared by pairs counts once;
      // `measured` of `pairs` tells when only some were measured, none gives bytesPerS null with the reason)
      if (doc) f.traffic = edgeTraffic(f, doc);
      f.nodes = f.ends.size;
      f.nodesTo = f.ends2.size;
      delete f.ends; delete f.ends2;
      const named = (id, n) => {
        if (!id.startsWith('frame:')) return id;
        const info = dense.get(id.slice(6));
        return `${info ? info.label : id.slice(6)} (${n} node${n === 1 ? '' : 's'})`;
      };
      f.names = [named(f.source, f.nodes), named(f.target, f.dir === 'in' ? f.nodes : f.nodesTo)];
    }
    return out;
  }
  // ---------------------------------------------------------------- topic junctions (#504)
  /** A topic needs at least this many distinct nodes (writers and readers) for a junction; the real test is `spokes < arrows`. */
  const JUNCTION_MIN = 3;
  /**
   * Replaces the arrows of a topic by spokes when that draws fewer lines: the topic has at least
   * `JUNCTION_MIN` distinct nodes and strictly fewer spokes (distinct node, role, transport) than
   * arrows (drawn edges carrying one of its pairs). So 2 writers x 3 readers (5 against 6) gets a
   * junction, but 1 x m, 2 x 2 and a topic whose transports split its spokes keep one arrow per
   * pair. A spoke runs between a node and the pseudo end `junction:<topic>`; `out` writes, `in`
   * reads. Only plain topic edges are touched (no frame, ghost, client or quiet edge); a bundle of
   * several topics keeps the pairs of the others under its own id. Without such a topic the input
   * array itself is returned. `marks` and `doc` as in sceneEdges; `warnDoc` is the document whose
   * verdicts decide `warn` of a spoke (none: a warning code does).
   */
  function junctionEdges(edges, { marks = new Map(), doc = null, warnDoc = null } = {}) {
    const plain = e => e.pairs && e.pairs.length && !e.frame && !e.ghost && !e.client && !e.quiet;
    const stat = new Map();   // topic -> { nodes, spokes, arrows }
    for (const e of edges) {
      if (!plain(e)) continue;
      const seen = new Set();
      for (const vp of e.pairs) {
        const t = vp.topic.topic;
        if (!stat.has(t)) stat.set(t, { nodes: new Set(), spokes: new Set(), arrows: 0 });
        const st = stat.get(t);
        st.nodes.add(e.source).add(e.target);
        st.spokes.add(`${e.source}|out|${e.transport}`).add(`${e.target}|in|${e.transport}`);
        if (!seen.has(t)) { seen.add(t); st.arrows++; }
      }
    }
    const topics = new Set([...stat].filter(([, st]) => st.nodes.size >= JUNCTION_MIN && st.spokes.size < st.arrows)
      .map(([t]) => t));
    if (!topics.size) return edges;
    const rank = (best, vp) => { const m = markOf(vp, marks); return MARK_RANK[m] > MARK_RANK[best] ? m : best; };
    const out = [];
    const spokes = new Map();
    for (const e of edges) {
      if (!plain(e)) { out.push(e); continue; }
      const rest = [];
      for (const vp of e.pairs) {
        const t = vp.topic.topic;
        if (!topics.has(t)) { rest.push(vp); continue; }
        for (const dir of ['out', 'in']) {
          const node = dir === 'out' ? e.source : e.target;
          const id = `junction|${t}|${node}|${dir}|${e.transport}`;
          let s = spokes.get(id);
          if (!s) {
            const j = `junction:${t}`;
            s = { id, source: dir === 'out' ? node : j, target: dir === 'out' ? j : node, transport: e.transport,
              confidence: 'certain', pairs: [], warn: false, mark: ' ', split: 0, junction: t, dir, k: 0 };
            spokes.set(id, s);
          }
          s.pairs.push(vp);
          if (e.confidence === 'likely') s.confidence = 'likely';
          if (pairWarns(vp.pair, warnDoc)) s.warn = true;
          if (isIpcSplit(vp.pair)) s.split++;
          s.mark = rank(s.mark, vp);
        }
      }
      if (rest.length === e.pairs.length) out.push(e);
      else if (rest.length) {
        const r = { ...e, pairs: rest, warn: rest.some(vp => pairWarns(vp.pair, warnDoc)),
          split: rest.filter(vp => isIpcSplit(vp.pair)).length, mark: rest.reduce(rank, ' ') };
        if (doc) r.traffic = edgeTraffic(r, doc);
        out.push(r);
      }
    }
    // spokes of one node and role with different transports run side by side
    const groups = new Map();
    for (const s of spokes.values()) {
      const g = `${s.junction}|${s.dir === 'out' ? s.source : s.target}|${s.dir}`;
      if (!groups.has(g)) groups.set(g, []);
      groups.get(g).push(s);
    }
    for (const list of groups.values()) list.forEach((s, i) => { s.k = i - (list.length - 1) / 2; });
    for (const s of spokes.values()) {
      if (doc) s.traffic = edgeTraffic(s, doc);
      out.push(s);
    }
    return out;
  }
  const JUNCTION_SAME_COLUMN_REACH = 40 + 80;   // the same-column bulge of edgeCurve + a pill with its margins
  /**
   * The point of every junction of `spokes`: a Map `junction:<topic>` -> {x, y}. x lies in the
   * gap beside the writers (right of the rightmost writer box when the writers sit left of the
   * readers, else left of the leftmost; right of all boxes when both groups share a column), y at the mean centre of all its node boxes. Junctions
   * on the same x less than 16 px apart are moved down in steps of 16. `rects` maps node id ->
   * {x, y, w, h}; nodes without a box are ignored.
   */
  function junctionPoints(spokes, rects, Lc = L) {
    const topics = new Map();
    for (const s of spokes) {
      if (!s.junction) continue;
      if (!topics.has(s.junction)) topics.set(s.junction, { writers: new Set(), readers: new Set() });
      const t = topics.get(s.junction);
      (s.dir === 'out' ? t.writers : t.readers).add(s.dir === 'out' ? s.source : s.target);
    }
    const mean = a => a.reduce((x, y) => x + y, 0) / a.length;
    const cx = b => b.x + b.w / 2;
    const points = new Map();
    const placed = [];
    for (const [topic, { writers, readers }] of topics) {
      const boxes = ids => [...ids].map(id => rects.get(id)).filter(Boolean);
      const all = boxes(new Set([...writers, ...readers]));
      if (!all.length) continue;
      const ws = boxes(writers).length ? boxes(writers) : all;
      const rs = boxes(readers).length ? boxes(readers) : all;
      // writers and readers in one column (their x ranges overlap): the junction lies right of every box,
      // as far out as a same-column arrow bulges (edgeCurve) plus room for a pill on each spoke
      const sameColumn = ws.some(w => rs.some(r => w.x < r.x + r.w && r.x < w.x + w.w));
      const x = sameColumn
        ? Math.max(...all.map(b => b.x + b.w)) + JUNCTION_SAME_COLUMN_REACH
        : mean(ws.map(cx)) < mean(rs.map(cx))
        ? Math.max(...ws.map(b => b.x + b.w)) + Lc.colGap / 2
        : Math.min(...ws.map(b => b.x)) - Lc.colGap / 2;
      let y = mean(all.map(b => b.y + b.h / 2));
      for (let moved = true; moved;) {
        moved = false;
        for (const p of placed) if (Math.abs(p.x - x) < 0.5 && Math.abs(p.y - y) < 16) { y = p.y + 16; moved = true; }
      }
      placed.push({ x, y });
      points.set(`junction:${topic}`, { x, y });
    }
    return points;
  }
  /** The label of a dense process frame: how many inside arrows are hidden (as a matrix: how many node pairs talk), and the action of a click. */
  function processSummary(info, expanded, mode) {
    // `info` is an entry of denseProcesses or processInsides: {label, nodes, inside, warn}; `info.cells` (the cells of its matrix) is optional
    const warn = info.warn ? ` (${info.warn} warning${info.warn === 1 ? '' : 's'})` : '';
    if (mode === 'matrix') {
      const n = typeof info.cells === 'number' ? info.cells : info.inside;
      return `${info.label} \u00b7 ${n} node pair${n === 1 ? '' : 's'}${warn}`;
    }
    return expanded
      ? `${info.label} \u00b7 ${info.inside} arrows inside${warn} \u00b7 hide`
      : `${info.label} \u00b7 ${info.inside} arrows inside hidden${warn} \u00b7 show`;
  }
  /** `name` with only `keep` characters kept, ceil(keep / 2) of the head and floor(keep / 2) of the tail, joined by an ellipsis; unchanged when it fits. */
  function elideMiddle(name, keep) {
    if (keep >= name.length) return name;
    const k = Math.max(0, keep);
    const tail = Math.floor(k / 2);
    return `${name.slice(0, k - tail)}\u2026${tail ? name.slice(-tail) : ''}`;
  }
  // ---------------------------------------------------------------- node matrix (#510)
  const natural = new Intl.Collator('en', { numeric: true });   // /node_2 before /node_10
  /** Metrics of the matrix of a dense process: cell side, label font size, label characters kept, padding (px). */
  const M = { cell: 22, font: 11.5, labelChars: 28, pad: 8, minW: 190 };
  /**
   * The matrix of the process `key`: one row and column per node, one cell per (source, target)
   * pair of nodes that an inside arrow joins (a self loop is a cell on the diagonal). `order` is
   * the process's nodes by number of distinct partners (in and out, itself excluded), most first,
   * then by name; nodes without a partner come last. A cell sums the arrows of its two nodes:
   * `transport` is the one transport or 'mixed', `topics` the sorted topic names, `pairs` the visible
   * pairs, `warn` any warning, `mark` the change mark ('~' when the arrows differ). A removed pair
   * (ghost) is a cell of no topic marked '-' unless a live arrow shares the cell.
   */
  function matrixOf(edges, model, key) {
    const order0 = [];
    for (const n of model.nodes.values()) if (n.process_key === key) order0.push(n.id);
    const inside = edges.filter(e => processOf(model, e.source) === key && processOf(model, e.target) === key);
    const partners = new Map(order0.map(id => [id, new Set()]));
    const cells = new Map();
    for (const e of inside) {
      if (e.source !== e.target) { partners.get(e.source).add(e.target); partners.get(e.target).add(e.source); }
      const id = `cell|${key}|${e.source}|${e.target}`;
      let c = cells.get(id);
      if (!c) {
        c = { id, s: e.source, t: e.target, row: 0, col: 0, transport: null, transports: [], topics: [], pairs: [],
          edges: [], warn: false, mark: ' ', marks: new Set() };
        cells.set(id, c);
      }
      if (e.transport && !c.transports.includes(e.transport)) c.transports.push(e.transport);
      for (const vp of e.pairs || []) {
        c.pairs.push(vp);
        if (!c.topics.includes(vp.topic.topic)) c.topics.push(vp.topic.topic);
      }
      c.edges.push(e.id);
      if (e.warn) c.warn = true;
      c.marks.add(e.mark === undefined ? ' ' : e.mark);
    }
    const order = order0.sort((a, b) => partners.get(b).size - partners.get(a).size || natural.compare(a, b) || (a < b ? -1 : a > b ? 1 : 0));
    const at = new Map(order.map((id, i) => [id, i]));
    for (const c of cells.values()) {
      c.row = at.get(c.s);
      c.col = at.get(c.t);
      c.topics.sort();
      c.transport = c.transports.length > 1 ? 'mixed' : c.transports[0] || null;
      c.mark = c.marks.size === 1 ? [...c.marks][0] : '~';
      delete c.marks;
    }
    return { key, order, cells: [...cells.values()].sort((a, b) => a.row - b.row || a.col - b.col) };
  }
  /**
   * The size of the matrix `m` of matrixOf: `labelW` of the row labels, `headH` of the column labels
   * (turned by -45\u00b0) and the `w` x `h` of the whole, labels and cells (labels are `elideMiddle`d to `M.labelChars`).
   */
  function matrixSize(m, head) {
    const cw = 6.5, chars = id => Math.min(id.length, M.labelChars);
    const labelW = m.order.reduce((n, id) => Math.max(n, chars(id)), 0) * cw;
    const headH = Math.ceil(labelW * Math.SQRT1_2) + M.pad + 8;   // the turned labels start below the head row of the frame
    // the turned label of a column reaches right beyond the cells; the head (summary + switch) needs its own width
    const reach = m.order.reduce((r, id, i) => Math.max(r, labelW + (i + 0.5) * M.cell + chars(id) * cw * Math.SQRT1_2 + M.pad), 0);
    const headW = head ? 16 + head.length * cw + 8 + 15 * cw + 7 : 0;   // summary, gap, `matrix | lines`
    const w = Math.ceil(Math.max(M.minW, labelW + m.order.length * M.cell + M.pad, reach, headW));
    return { labelW, headH, w, h: headH + m.order.length * M.cell + M.pad };
  }
  // ---------------------------------------------------------------- layout

  const L = { hostGap: 60, hostPad: 16, nodeW: 190, nodeH: 46, unmatchedH: 14, nodeGap: 20, colGap: 34, maxRows: 8, top: 40, left: 30, denseGap: 120 };

  // the boxes inside a host column (#254, #442): the nodes of a column are stacked by a running y.
  // Only a process of several nodes takes room for its frame (processTop for the label above,
  // processPad below, processGap between its own nodes); a lone node's box is just padding
  // around it. A zone adds its header.
  const B = { processTop: 16, processPad: 5, processGap: 8, zonePad: 8, zoneHead: 24, zoneGap: 22 };
  const ZONES = ['tool', 'other', 'unknown'];

  /**
   * The nodes of a zone in rows and columns: those of one process next to each other, and in
   * one column unless they are more than a column holds. Returns {cells: [{n, c, r}], rows, cols}.
   */
  function zoneGrid(nodes) {
    const groups = new Map();
    for (const n of nodes) {
      const key = n.process_key ? `p ${n.process_key}` : `n ${n.id}`;
      if (!groups.has(key)) groups.set(key, []);
      groups.get(key).push(n);
    }
    const cells = [];
    let c = 0, r = 0, rows = 0;
    for (const group of groups.values()) {
      // a process that needs more than one column starts in a new one and ends in its own
      const wide = group.length > L.maxRows;
      if (r && (wide || r + group.length > L.maxRows)) { c++; r = 0; }
      for (const n of group) {
        if (r === L.maxRows) { c++; r = 0; }
        cells.push({ n, c, r });
        rows = Math.max(rows, ++r);
      }
      if (wide) { c++; r = 0; }
    }
    return { cells, rows, cols: Math.max(...cells.map(x => x.c)) + 1 };
  }

  /**
   * One column per host. Inside it one zone per state of the IPC namespace (#254): the tool's
   * own, the only one with a frame; others, under a heading alone, because the document does
   * not say that two nodes there share theirs; and not known, which has a heading only beside
   * one of the former. Zones are stacked, or side by side when a stack would have more than
   * `maxRows` rows. `processBoxes` surround the nodes of a process.
   */
  function layout(model, wide = new Set(), matrices = new Map(), tall = new Set()) {
    let x = L.left;
    const pos = new Map();
    const hostBoxes = [], zoneBoxes = [], processBoxes = [];
    for (const h of model.hosts) {
      const zones = ZONES.map(ipc => ({ ipc, nodes: h.nodes.filter(n => n.ipc === ipc) })).filter(z => z.nodes.length)
        .map(z => {
          // the nodes of a matrix leave the grid; their process is one block (#510)
          const rest = z.nodes.filter(n => !(n.process_key && matrices.has(n.process_key)));
          const keys = [...new Set(z.nodes.filter(n => !rest.includes(n)).map(n => n.process_key))];
          const blocks = keys.map(key => ({ key, ...matrices.get(key) }));
          const grid = rest.length ? zoneGrid(rest) : { cells: [], rows: 0, cols: 0 };
          const blockRows = blocks.reduce((a, b) => a + Math.ceil(b.size.h / (L.nodeH + L.nodeGap)), 0);
          return { ...z, ...grid, rows: Math.max(grid.rows, blockRows), blocks };
        });
      const framed = zones.some(z => z.ipc !== 'unknown');
      const pad = framed ? B.zonePad : 0, head = framed ? B.zoneHead : 0;
      const stacked = zones.reduce((a, z) => a + z.rows, 0) <= L.maxRows;
      const left = x + L.hostPad, top = L.top + L.hostPad + 30;
      let zx = left, zy = top, right = left, bottom = top;
      for (const z of zones) {
        // room for the labels beside a dense process (#499): a column boundary next to a process in `wide`, also between its own columns, is wider
        const keysIn = c => new Set(z.cells.filter(x => x.c === c).map(x => x.n.process_key || null));
        const colX = [0];
        for (let c = 1; c < z.cols; c++) {
          const a = keysIn(c - 1), b = keysIn(c);
          const near = [...a, ...b].some(k => k && wide.has(k));
          colX.push(colX[c - 1] + L.nodeW + L.colGap + (near ? L.denseGap : 0));
        }
        const gridW = z.cols ? colX[z.cols - 1] + L.nodeW : 0;
        const blockX = zx + pad + gridW + (z.cols ? L.denseGap : 0) + B.processPad;
        const blockW = z.blocks.reduce((a, b) => Math.max(a, b.size.w + 2 * B.processPad), 0);
        const w = pad * 2 + gridW + (z.blocks.length ? (z.cols ? L.denseGap : 0) + blockW : 0);
        const size = new Map();
        for (const { n } of z.cells) if (n.process_key) size.set(n.process_key, (size.get(n.process_key) || 0) + 1);
        const multi = n => n.process_key && size.get(n.process_key) > 1;
        const byProcess = new Map();
        let colEnd = zy + head;
        for (let c = 0; c < z.cols; c++) {
          const col = z.cells.filter(x => x.c === c).sort((p, q) => p.r - q.r);
          let y = zy + head, prev = null;
          for (const { n } of col) {
            if (!prev) y += multi(n) ? B.processTop : 0;
            else if (multi(n) && multi(prev) && n.process_key === prev.process_key) y += B.processGap;
            else y += L.nodeGap + (multi(prev) ? B.processPad : 0) + (multi(n) ? B.processTop : 0);
            const h = tall.has(n.id) ? L.nodeH + L.unmatchedH : L.nodeH;   // a node with an unmatched line is taller
            const p = { x: zx + pad + colX[c], y, w: L.nodeW, h };
            pos.set(n.id, p);
            if (n.process_key) byProcess.set(n.process_key, [...(byProcess.get(n.process_key) || []), p]);
            y += h;
            prev = n;
          }
          colEnd = Math.max(colEnd, y + (prev && multi(prev) ? B.processPad : 0));
        }
        let by = zy + head;
        for (const b of z.blocks) {
          by += B.processTop;
          const fx = blockX - B.processPad, fw = b.size.w + 2 * B.processPad;
          b.order.forEach((id, i) => pos.set(id, { x: fx, y: by + b.size.headH + i * M.cell, w: fw, h: M.cell }));
          processBoxes.push({ id: `${h.label}|${b.key}`, process: model.processes.get(b.key), x: fx, y: by - B.processTop,
            nodes: b.order.length, w: fw, h: b.size.h + B.processTop + B.processPad,
            matrix: { x: blockX + b.size.labelW, y: by + b.size.headH, labelW: b.size.labelW, headH: b.size.headH } });
          by += b.size.h + B.processPad;
          colEnd = Math.max(colEnd, by);
          by += L.nodeGap;
        }
        const hgt = colEnd - zy + pad;
        for (const [key, ps] of byProcess) {
          const top = size.get(key) > 1 ? B.processTop : B.processPad;
          const x0 = Math.min(...ps.map(p => p.x)) - B.processPad, y0 = Math.min(...ps.map(p => p.y)) - top;
          processBoxes.push({ id: `${h.label}|${key}`, process: model.processes.get(key), x: x0, y: y0, nodes: ps.length,
            w: Math.max(...ps.map(p => p.x + p.w)) + B.processPad - x0, h: Math.max(...ps.map(p => p.y + p.h)) + B.processPad - y0 });
        }
        if (framed) zoneBoxes.push({ id: `${h.label}|${z.ipc}`, host: h, ipc: z.ipc, nodes: z.nodes, x: zx, y: zy, w, h: hgt });
        right = Math.max(right, zx + w);
        bottom = Math.max(bottom, zy + hgt);
        if (stacked) zy += hgt + B.zoneGap; else zx += w + L.colGap;
      }
      hostBoxes.push({ host: h, x, y: L.top, w: right - x + L.hostPad, h: bottom - L.top + L.hostPad });
      x = right + L.hostPad + L.hostGap;
    }
    return { pos, hostBoxes, zoneBoxes, processBoxes, width: x, height: L.top + Math.max(0, ...hostBoxes.map(b => b.h)) + 40 };
  }

  /** How many pairs of `edges` split by their IPC namespaces cross the frame of a zone (#254). */
  function splitCrossings(zone, edges) {
    const inside = new Set(zone.nodes.map(n => n.id));
    return edges.reduce((a, e) => a + (e.split && inside.has(e.source) !== inside.has(e.target) ? e.split : 0), 0);
  }

  /**
   * Cubic Bézier between two node boxes as its four control points; `k` spreads parallel
   * edges apart. `edgePathD` renders it, `edgeMidpoint` places the label.
   */
  function edgeCurve(a, b, k) {
    const spread = k * 14;
    if (a === b) {
      const x = a.x + a.w, y = a.y + a.h / 2 + spread;
      return [{ x, y: y - 8 }, { x: x + 50, y: y - 30 }, { x: x + 50, y: y + 30 }, { x, y: y + 8 }];
    }
    const ac = { x: a.x + a.w / 2, y: a.y + a.h / 2 };
    const bc = { x: b.x + b.w / 2, y: b.y + b.h / 2 };
    const sameColumn = Math.abs(ac.x - bc.x) < 1;
    if (sameColumn) {
      const x = a.x + a.w;
      const bulge = 40 + Math.abs(ac.y - bc.y) * 0.15 + spread;
      return [{ x, y: ac.y + spread * 0.3 }, { x: x + bulge, y: ac.y }, { x: x + bulge, y: bc.y }, { x, y: bc.y - spread * 0.3 }];
    }
    const leftToRight = ac.x < bc.x;
    const sx = leftToRight ? a.x + a.w : a.x;
    const tx = leftToRight ? b.x : b.x + b.w;
    const sy = ac.y + spread, ty = bc.y + spread;
    const dx = (tx - sx) * 0.5;
    return [{ x: sx, y: sy }, { x: sx + dx, y: sy }, { x: tx - dx, y: ty }, { x: tx, y: ty }];
  }

  /** SVG path data of an edge curve. */
  function edgePathD(c) {
    return `M${c[0].x},${c[0].y} C${c[1].x},${c[1].y} ${c[2].x},${c[2].y} ${c[3].x},${c[3].y}`;
  }

  /** Path between two node boxes (edgeCurve + edgePathD). */
  function edgePath(a, b, k) { return edgePathD(edgeCurve(a, b, k)); }

  function bezierAt(c, t) {
    const u = 1 - t;
    const w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
    return { x: w0 * c[0].x + w1 * c[1].x + w2 * c[2].x + w3 * c[3].x, y: w0 * c[0].y + w1 * c[1].y + w2 * c[2].y + w3 * c[3].y };
  }

  const MIDPOINT_SAMPLES = 16;

  /**
   * Edge labels that do not overlap (#566). `boxes` are label rectangles {x, y, w, h} (top left), `fixed: true` for an
   * obstacle that must stay (a junction's name, a node). Movable boxes that intersect form a cluster; a cluster is
   * stacked in order of y (`gap` between) and centred on the mean of its members' own places, so labels move up and
   * down; a member that would land on a fixed box is moved to the nearer free side of it (the fixed boxes are hard
   * intervals, never moved, and overlaps among them are left as they are). Clusters that now touch are merged, until
   * none does. x never changes. Sorted by y and swept: O(n log n) a pass. Returns the dy of every box (0 for a fixed
   * one); the input is not changed.
   */
  function spreadLabels(boxes, gap = 2) {
    const n = boxes.length;
    const mov = [], fixed = [];
    boxes.forEach((b, i) => (b.fixed ? fixed : mov).push(i));
    fixed.sort((i, j) => boxes[i].y - boxes[j].y || i - j);
    const y = boxes.map(b => b.y);
    const root = boxes.map((b, i) => i);
    const find = i => { while (root[i] !== i) i = root[i] = root[root[i]]; return i; };
    const xHit = (i, j) => boxes[i].x < boxes[j].x + boxes[j].w + gap && boxes[j].x < boxes[i].x + boxes[i].w + gap;
    // a sweep over the movable boxes in order of y: unions the ones that touch; true when a union was new
    const sweep = () => {
      const order = mov.slice().sort((i, j) => y[i] - y[j] || i - j);
      let merged = false;
      for (let a = 0; a < order.length; a++) {
        const i = order[a];
        for (let b = a + 1; b < order.length && y[order[b]] < y[i] + boxes[i].h + gap; b++) {
          const j = order[b];
          if (xHit(i, j) && find(i) !== find(j)) { root[find(i)] = find(j); merged = true; }
        }
      }
      return merged;
    };
    // the y nearest to `want` (not above `floor`) at which box i clears every fixed box over its x
    const clear = (i, want, floor) => {
      const near = fixed.filter(f => xHit(i, f));
      const h = boxes[i].h;
      let yy = Math.max(want, floor), upOk = true;
      for (let moved = true; moved;) {
        moved = false;
        for (const f of near) {
          const fb = boxes[f];
          if (yy < fb.y + fb.h + gap && fb.y < yy + h + gap) {
            const up = fb.y - h - gap;
            // the side nearer to where the label wants to be; up only if the cluster above it leaves room
            if (upOk && up >= floor && want - up < fb.y + fb.h + gap - want) yy = up;
            else { yy = fb.y + fb.h + gap; upOk = false; }   // once pushed down it never goes up again: ends
            moved = true;
          }
        }
      }
      // no gap within two label heights: the label stays where it wants to be (or just below the one above it) and may overlap
      // the fixed box, rather than being thrown far from its arrow
      const home = Math.max(want, floor);
      return Math.abs(yy - home) > 2 * h ? home : yy;
    };
    const place = () => {
      const groups = new Map();
      for (const i of mov) { const r = find(i); if (!groups.has(r)) groups.set(r, []); groups.get(r).push(i); }
      for (const g of groups.values()) {
        g.sort((i, j) => boxes[i].y - boxes[j].y || boxes[i].x - boxes[j].x || i - j);
        let top = 0;
        const off = g.map(i => { const o = top; top += boxes[i].h + gap; return o; });
        const start = g.reduce((s, i, k) => s + boxes[i].y - off[k], 0) / g.length;
        let floor = -Infinity;
        g.forEach((i, k) => { y[i] = clear(i, start + off[k], floor); floor = y[i] + boxes[i].h + gap; });
      }
    };
    sweep();
    do place(); while (sweep());
    return boxes.map((b, i) => (b.fixed ? 0 : y[i] - b.y));
  }
  /**
   * The point half way along the curve's length, like getPointAtLength(getTotalLength()/2)
   * but from the control points alone: the polyline through 16 samples is within a pixel
   * of the arc on these gently bent curves, and no SVG layout is forced per arrow (#136).
   */
  function edgeMidpoint(c) {
    const pts = [];
    for (let i = 0; i <= MIDPOINT_SAMPLES; i++) pts.push(bezierAt(c, i / MIDPOINT_SAMPLES));
    const seg = [];
    let total = 0;
    for (let i = 1; i < pts.length; i++) {
      const d = Math.hypot(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y);
      seg.push(d);
      total += d;
    }
    let remaining = total / 2;
    for (let i = 0; i < seg.length; i++) {
      if (remaining <= seg[i]) {
        const f = seg[i] ? remaining / seg[i] : 0;
        return { x: pts[i].x + (pts[i + 1].x - pts[i].x) * f, y: pts[i].y + (pts[i + 1].y - pts[i].y) * f };
      }
      remaining -= seg[i];
    }
    return pts[pts.length - 1];
  }

  /** Below this zoom factor edge labels, pills and junction names are hidden (selected / hovered ones stay). */
  const LOD_LABEL_K = 0.6;
  return { LOD_LABEL_K, L, B, D, denseProcesses, processInsides, drawnEdges, junctionEdges, junctionPoints, JUNCTION_MIN, processSummary, M, matrixOf, matrixSize, elideMiddle, markOf, visibleGhosts, visibleScene, sceneEdges, hasStats, edgeTraffic, edgeWidth, shortenCurve, edgeLabel, zoneGrid, layout, splitCrossings, edgeCurve, edgePathD, edgePath, edgeMidpoint, spreadLabels, bezierAt };
});

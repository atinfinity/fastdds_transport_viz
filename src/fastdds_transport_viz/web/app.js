// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Static viewer for `transport_viz --json` documents (schema_version 1).
// Hosts are columns, ROS nodes are boxes, writer -> reader pairs are arrows
// colored by transport. No build step; d3 is used for SVG data joins and zoom.

/* global d3 */
(() => {
  'use strict';

  // pure model / formatting functions live in model.js, the scene (filters, layout, edge
  // geometry) in scene.js; both unit-tested under Node
  const { TRANSPORTS, isInternalTopic, visiblePairs, normalizeDocument, buildModel, filterRegex,
    humanBytes, measuredText, latencyText, rateText, rateTitle, lossText, groupPairsByTopic, compareCells, escapeHtml, codeListHtml, shmText, hostText, participantShmText, datasharingText, typeHashText, unboundedText, statsText, clientParticipants, discoveryHtml, participantTrafficText, IPC_TEXT, SPLIT_CODE,
    pairKey, keyId, diffDocuments, changeText, changesSummary, decorations, holdChanges, heldDecorations, humanSeconds, SEVERITY_RANK, problemsOf, diffProblems, holdProblems, decisionPath, measuredPath, pathFacts,
    LEVEL_RANK, codeSentence, pairVerdict, pairsVerdict, verdictText, topicVerdict } = globalThis.TransportVizModel;
  const { L, B, markOf, visibleScene, sceneEdges, hasStats, edgeWidth, LOD_LABEL_K, shortenCurve, edgeLabel, layout, splitCrossings, edgeCurve, edgePathD, edgeMidpoint, spreadLabels,
    processInsides, drawnEdges, junctionEdges, junctionPoints, processSummary, elideMiddle, M, matrixOf, matrixSize } = globalThis.TransportVizScene;
  // recordings (#82): a JSON Lines file of documents, replayed frame by frame; the live history (#218)
  const { lineSplitter, parseFrame, createRecording, addFrame, identsOf, frameLatency, frameLoss, hasValues,
    transportRuns, nextChange, frameX, nearestFrame, streamIds, trackId, dropCount, dropFrames, shiftIndex } = globalThis.TransportVizReplay;
  const COLORS = {
    UDPv4: 'var(--c-udpv4)', UDPv6: 'var(--c-udpv6)', TCPv4: 'var(--c-tcp)', TCPv6: 'var(--c-tcp)',
    SHM: 'var(--c-shm)', DATA_SHARING: 'var(--c-ds)', NONE: 'var(--c-none)',
  };
  // the darker fill of a transport's badge and pill, white text on it (#566); COLORS stays for edges, strokes and the legend
  const FILLS = {
    UDPv4: 'var(--f-udpv4)', UDPv6: 'var(--f-udpv6)', TCPv4: 'var(--f-tcp)', TCPv6: 'var(--f-tcp)',
    SHM: 'var(--f-shm)', DATA_SHARING: 'var(--f-ds)', NONE: 'var(--f-none)',
  };
  // the text tone of a transport's hue (AA on the chip's surface); the pill keeps the hue itself
  const TEXT_TONES = {
    UDPv4: 'var(--tx-udpv4)', UDPv6: 'var(--tx-udpv6)', TCPv4: 'var(--tx-tcp)', TCPv6: 'var(--tx-tcp)',
    SHM: 'var(--tx-shm)', DATA_SHARING: 'var(--tx-ds)', NONE: 'var(--tx-none)',
  };

  const state = {
    doc: null,
    model: null,   // buildModel(doc), once per document (#136)
    scene: null,   // what the last render drew; selection changes reuse it (#136)
    view: 'graph',     // the tab
    detail: 'simple',  // 'simple' | 'detailed' (#299): what is said about a pair, not which pairs
    more: false,       // the folded controls of the simple view are open
    filter: { topic: '', node: '', transports: new Set(TRANSPORTS), hideInternal: true },
    // {kind: 'node', id} | {kind: 'edge', id} | {kind: 'pair', id} | {kind: 'ghost', id} |
    // {kind: 'problem', code, ids: Set of the ids of its pairs in view} (#256); while
    // replaying, a pair also carries `ident` (its series, id null when not in the frame) and
    // an edge `follow` (keep its two nodes when its transport changes)
    selection: null,
    sort: { key: 'topic', asc: true },
    collapsed: new Set(),   // DDS topic names whose pair rows are folded under their header (#144)
    // comparison (transport_viz diff): `changes` from the document itself (a diff file or a
    // live frame) or computed here against `before`; `hold` ages live marks over 3 frames
    before: null, changes: null, hold: null, previousLive: null, key: 'node', changesOnly: false,
    // the Problems tab (#256): what is listed; which codes appeared and went away, over the
    // whole documents ({added, removed}, null when there is nothing to compare), held in live mode
    severities: new Set(['error', 'warning']), kinds: new Set(['warning']),
    problemMarks: null, problemsIncomparable: false,
    fresh: null, freshProblems: null,   // the newest live frame's own changes / new codes: drawn with `fresh` (#563)
    newDoc: false, flashOk: false, pillFlash: false, pillTotal: 0,
    live: false,    // the document is a frame of the live stream
    insideOverride: new Map(), // process key -> true (expanded) / false (folded) once the user clicked it (#499, #506)
    insideDefault: 'matrix',   // the mode of a dense process nobody switched (#510): ?inside=lines / show make it 'lines'
    insideMode: new Map(),     // process key -> 'matrix' | 'lines', by the switch of its frame; kept across documents
    insideShow: false,     // ?inside=show: every dense process starts expanded, unless overridden in insideOverride (#506)
    width: false,   // arrow width = measured bytes/s (#255), in effect when the document has statistics
  };
  const HOLD_FRAMES = 3;
  const simple = () => state.detail === 'simple';

  /** Marks (Map keyId -> {mark, from}) and ghosts (removed pairs) to draw for the current document. */
  function currentDecorations() {
    if (state.hold) return heldDecorations(state.hold);
    return decorations(state.changes, state.before);
  }

  const MARK_CLASS = { '+': 'added', '~': 'changed', '-': 'removed', ' ': '' };
  const markHtml = m => (m === ' ' ? '' : `<span class="mark ${MARK_CLASS[m]}">${m}</span>`);

  /** The pairs, ghosts and node model to draw for the current filters. */
  function currentScene() {
    return visibleScene(state.model, state.filter, state.changesOnly, currentDecorations());
  }

  // ---------------------------------------------------------------- rendering: graph

  const svg = d3.select('#graph');
  const root = svg.append('g').attr('class', 'root');
  // below the arrows and nodes, whenever a host or a box is added
  const hostLayer = root.append('g').attr('class', 'hosts');
  const boxLayer = root.append('g').attr('class', 'boxes');
  svg.append('defs').html(TRANSPORTS.map(t =>
    `<marker id="arrow-${t}" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">
       <path d="M0,0 L10,5 L0,10 z" fill="${COLORS[t]}"/></marker>
     <marker id="arrow-fixed-${t}" viewBox="0 0 10 10" refX="1" refY="5" markerWidth="17" markerHeight="17" markerUnits="userSpaceOnUse" orient="auto-start-reverse">
       <path d="M0,0 L10,5 L0,10 z" fill="${COLORS[t]}"/></marker>`).join(''));
  const ARROWHEAD = 15;   // px from the end of the line to the tip of an arrow-fixed marker
  const zoom = d3.zoom().scaleExtent([0.2, 3]).on('zoom', (ev) => { root.attr('transform', ev.transform); svg.classed('lod-far', ev.transform.k < LOD_LABEL_K); });
  svg.call(zoom);
  const FIT_SLACK = 12;    // px of the drawing that may lie outside the graph area before it is zoomed out
  const FIT_MARGIN = 20;   // px kept free around a graph that is zoomed out to fit (#499)
  /**
   * The first time the graph of a newly opened document is drawn, zoom out until the whole of it is
   * in view (never in, never above 1); a graph that already fits keeps the identity transform. Done
   * once per document: live updates, filters, selections, show/hide and resizing keep the view.
   */
  function fitOnce() {
    if (!state.fitPending) return;
    const w = svg.node().clientWidth, full = svg.node().clientHeight;
    if (!w || !full) return;   // not laid out (another tab is shown): wait
    // #566: the legend is an overlay at the bottom of the canvas; the graph is fitted above it
    const ov = document.querySelector('.overlay');
    const h = Math.max(1, full - (ov ? ov.offsetHeight + 12 : 0));
    const bb = root.node().getBBox();   // what is drawn: boxes, arrows, labels and pills
    if (!bb.width || !bb.height) return;
    state.fitPending = false;
    const right = bb.x + bb.width, bottom = bb.y + bb.height;
    // a few px of overhang (an arrowhead, a pill) is not worth a zoom
    const fits = right <= w + FIT_SLACK && bottom <= h + FIT_SLACK;
    const k = fits ? 1 : Math.min(1, (w - FIT_MARGIN) / right, (h - FIT_MARGIN) / bottom);
    zoom.scaleExtent([Math.min(0.2, k), 3]);
    svg.call(zoom.transform, k < 1 ? d3.zoomIdentity.scale(k) : d3.zoomIdentity);
    svg.classed('lod-far', k < LOD_LABEL_K);   // the zoom event does the same; kept explicit for the first fit
  }
  /** Whether a pair row or a pair of an edge carries the selected problem's code (#256). */
  const inProblem = vp => !!state.selection && ['problem', 'cell', 'junction'].includes(state.selection.kind) && state.selection.ids.has(vp.id);
  // the bytes/s mode (#255); client edges are no pub/sub links and stay as they are
  const widthOn = () => state.width && hasStats(state.doc);
  const inWidthMode = d => !!d.traffic && !d.client;   // of the edge as drawn: the graph may be behind another tab
  const notMeasured = d => inWidthMode(d) && d.traffic.bytesPerS === null;
  /** Line width of an arrow in the bytes/s mode, null where the stylesheet's stays. */
  const lineWidth = d => (!inWidthMode(d) || notMeasured(d) ? null : edgeWidth(d.traffic.bytesPerS));
  /** The edges of a scene, bundled once; with their measured traffic when the mode is on. */
  const edgesOf = scene => scene.edges || (scene.edges = sceneEdges(scene, state.doc, widthOn()));
  /** Every process of two or more nodes (#516), dense or not, found once per scene from all its edges. */
  const insideOf = scene => scene.insides || (scene.insides = processInsides(scene.model, edgesOf(scene)));
  /** The dense processes of a scene (#499): the dense entries of insideOf, the same objects. */
  const denseOf = scene => scene.dense || (scene.dense = new Map([...insideOf(scene)].filter(([, i]) => i.dense)));
  /** The mode of a process frame: the switch, else matrix for a dense process (by ?inside=) and lines for the rest. */
  const modeOf = (scene, key) => state.insideMode.get(key) || (denseOf(scene).has(key) ? state.insideDefault : 'lines');
  /** The node matrix of a dense process (#510), found once per scene. */
  function matrixFor(scene, key) {
    const cache = scene.matrices || (scene.matrices = new Map());
    if (!cache.has(key)) {
      const m = matrixOf(edgesOf(scene), scene.model, key);
      const inf = insideOf(scene).get(key);
      m.size = matrixSize(m, inf ? processSummary({ ...inf, cells: m.cells.length }, false, 'matrix') : '');
      cache.set(key, m);
    }
    return cache.get(key);
  }
  /** The keys of the processes drawn as a matrix. */
  const matrixKeys = scene => new Set([...insideOf(scene).keys()].filter(k => modeOf(scene, k) === 'matrix'));
  /** What drawnEdges folds into a frame: the dense processes and the others drawn as a matrix. */
  const foldsOf = (scene, mkeys) => {
    const folds = new Map(denseOf(scene));
    for (const k of mkeys) folds.set(k, insideOf(scene).get(k));
    return folds;
  };
  const summarised = key => state.insideOverride.has(key) ? !state.insideOverride.get(key) : !state.insideShow;
  const expandedOf = scene => new Set([...denseOf(scene).keys()].filter(k => !summarised(k)));
  /** A pair that warns is an error when its verdict is: its marks are red then, amber (a warning) otherwise. */
  const warnErr = pairs => (pairs || []).some(vp => verdictOf(vp.pair).level === 'error');
  const warnClass = (warn, pairs, err) => (warn ? (err || warnErr(pairs) ? 'warn warn-error' : 'warn') : '');
  /** A pair of `pairs` that the newest live frame added or changed (a removed one is a ghost, not lit). */
  const isFresh = pairs => !!state.fresh && (pairs || []).some(vp => { const m = markOf(vp, state.fresh); return m === '+' || m === '~'; });
  const edgeClass = d => `edge ${d.confidence === 'likely' ? 'likely' : ''} ${warnClass(d.warn, d.pairs)} ${d.client ? 'client' : ''} ${MARK_CLASS[d.mark]} ${notMeasured(d) ? 'nomeasure' : ''} ${isSelected(d.ghost ? 'ghost' : 'edge', d.id) || (!d.ghost && d.pairs.some(inProblem)) ? 'selected' : ''} ${state.focus && state.focus.edges.has(d.id) ? 'focus' : ''} ${!d.ghost && isFresh(d.pairs) ? 'fresh' : ''}`;
  /** A matrix cell: `selected` for the selected cell, pair or edge inside it or a problem touching it (#510); `hl` in the row or column of the selected node. */
  const cellSelected = c => {
    const sel = state.selection;
    if (!sel) return false;
    if (sel.kind === 'cell') return sel.id === c.id;
    if (sel.kind === 'pair') return c.pairs.some(p => p.id === sel.id);
    if (sel.kind === 'problem') return !!sel.ids && c.pairs.some(p => sel.ids.has(p.id));
    if (sel.kind === 'edge' || sel.kind === 'ghost') return c.edges.includes(sel.id);
    return false;
  };
  const nodeHl = id => !!state.selection && state.selection.kind === 'node' && state.selection.id === id;
  const cellClass = c => `cell ${warnClass(c.warn, c.pairs)} ${{ '+': 'add', '-': 'del', '~': 'chg' }[c.mark] || ''} ${cellSelected(c) ? 'selected' : ''} ${nodeHl(c.s) || nodeHl(c.t) ? 'hl' : ''}`;
  const junctionClass = d => `junction ${warnClass(d.warn, null, d.err)} ${isSelected('junction', d.id) ? 'selected' : ''} ${state.focus && state.focus.nodes.has(d.id) ? 'focus' : ''}`;
  const nodeClass = d => `node ${d.n.server ? 'server' : ''} ${d.matched ? 'matched' : ''} ${isSelected('node', d.n.id) ? 'selected' : ''} ${state.focus && state.focus.nodes.has(d.n.id) ? 'focus' : ''}`;
  // the tag in a node's corner (#86): `client` for a node whose participant announced
  // itself CLIENT / SUPER_CLIENT; a Discovery Server is told by its shape, its name is long
  const nodeTag = n => !n.server && clientParticipants(n).length ? 'client' : '';
  const locatorText = l => `${l.kind} ${l.address}:${l.port}`;
  const pairSelected = d => (d.group ? null : String(isSelected(d.ghost ? 'ghost' : 'pair', d.id) || inProblem(d)));
  const rowClass = d => (d.group ? `topic ${d.collapsed ? 'collapsed' : ''}` : `${MARK_CLASS[d.mark || ' ']} ${isSelected(d.ghost ? 'ghost' : 'pair', d.id) || inProblem(d) ? 'selected' : ''} ${!d.ghost && isFresh([d]) ? 'fresh' : ''}`);

  /** The cell `id` (`cell|<key>|<s>|<t>`) of the matrix of its process (#510). */
  function cellOf(scene, id) {
    const key = [...insideOf(scene).keys()].find(k => id.startsWith(`cell|${k}|`));
    if (!key) return null;
    return matrixFor(scene, key).cells.find(c => c.id === id) || null;
  }
  /** Enter or Space on a keyboard-focused item does what a click on it does (#566). */
  const onActivate = fn => (ev, d) => {
    if (ev.altKey || ev.ctrlKey || ev.metaKey || ev.target !== ev.currentTarget) return;
    if (ev.key !== 'Enter' && ev.key !== ' ') return;
    ev.preventDefault();
    ev.stopPropagation();
    fn(ev, d);
  };
  /** The spoken name of an arrow: the topic, the ends, the transport (#566). */
  function edgeAria(d) {
    const topic = d.ghost ? d.ghost.key.topic : d.pairs && d.pairs.length === 1 ? d.pairs[0].topic.topic : `${d.pairs ? d.pairs.length : 0} topics`;
    const ends = d.names ? d.names.join(' → ') : `${d.source} → ${d.target}`;
    return `${topic}: ${ends}${d.ghost ? ', removed' : d.transport ? `, ${d.transport}` : ''}`;
  }

  /** The tooltip of an arrow in the simple view: the verdict first (#299). */
  function edgeTitle(d) {
    const ends = d.names ? d.names.join(' → ') : `${d.source} → ${d.target}`;
    if (d.ghost) return `removed\n${ends}`;
    return `${d.pairs.length === 1 ? verdictText(verdictOf(d.pairs[0].pair)) : edgeVerdict(d).text}\n${ends}`;
  }

  /** An edge label in its parts: the transport, with its separator, in a pill of its own colour. */
  function labelParts(d) {
    if (d.quiet) return [];
    const full = edgeLabel(d);
    if (d.ghost || d.client) return [{ cls: 'topic', text: full }];
    const tp = `${d.transport}${d.confidence === 'likely' ? '?' : ''}`;
    // a spoke of a topic junction carries the transport pill only; the topic is named at the junction (#504)
    if (d.junction) return [{ cls: 'tp', text: tp }];
    const i = full.lastIndexOf(` · ${tp}`);
    if (i < 0) return [{ cls: 'topic', text: full }];
    return [{ cls: 'topic', text: full.slice(0, i) }, { cls: 'sep', text: ' · ' },
      { cls: 'tp', text: tp }, { cls: 'topic after', text: full.slice(i + 3 + tp.length) }];
  }

  /**
   * The nodes and edges of the selected arrow or pair (#436): they keep their look, the rest
   * of the graph is dimmed by a class of the root. null when nothing of the graph is selected.
   */
  function focusOf(scene = state.scene) {
    const sel = state.selection;
    if (sel && scene && sel.kind === 'node') {
      // a node of a summarised process (#499): its arrows float, the rest of the graph is dimmed
      const n = scene.model.nodes.get(sel.id);
      if (!n || !n.process_key || !insideOf(scene).has(n.process_key) || !(modeOf(scene, n.process_key) === 'matrix' || (denseOf(scene).has(n.process_key) && summarised(n.process_key)))) return null;
      const hit = edgesOf(scene).filter(e => e.source === sel.id || e.target === sel.id);
      return { edges: new Set(hit.map(e => e.id)), nodes: new Set([sel.id, ...hit.flatMap(e => [e.source, e.target])]) };
    }
    if (sel && scene && sel.kind === 'junction') {
      // the spokes of a topic junction (#504) and their nodes; the junction itself is in `nodes`
      const spokes = drawnOf(scene).filter(e => e.junction && (e.source === sel.id || e.target === sel.id));
      return spokes.length ? { edges: new Set(spokes.map(e => e.id)), nodes: new Set([sel.id, ...spokes.flatMap(e => [e.source, e.target])]) } : null;
    }
    if (!sel || !scene || !['edge', 'pair', 'ghost'].includes(sel.kind)) return null;
    // a frame edge (#499) or a junction spoke (#504) exists only among the drawn edges
    const hit = [...edgesOf(scene), ...drawnOf(scene).filter(e => e.frame || e.junction)].filter(e => (sel.kind === 'pair' ? e.pairs && e.pairs.some(p => p.id === sel.id) : e.id === sel.id));
    return hit.length ? { edges: new Set(hit.map(e => e.id)), nodes: new Set(hit.flatMap(e => (e.frame ? e.pairs.flatMap(vp => [vp.writerNode, vp.readerNode]) : [e.source, e.target]))) } : null;
  }

  function renderGraph(scene) {
    state.focus = focusOf(scene);
    root.classed('dim', !!state.focus);
    const all = edgesOf(scene);   // the panel finds a selected edge there instead of bundling again
    const { model, matched } = scene;
    const dense = denseOf(scene);
    // what is drawn: the inside arrows of a summarised dense process are left out (#499)
    const mkeys = matrixKeys(scene);
    const matrices = new Map();
    for (const k of mkeys) { const m = matrixFor(scene, k); insideOf(scene).get(k).cells = m.cells.length; matrices.set(k, { order: m.order, size: m.size }); }
    const plain = drawnEdges(all, model, foldsOf(scene, mkeys), { expanded: expandedOf(scene), selection: state.selection, all: false, doc: widthOn() ? state.doc : null, matrix: mkeys });
    // topics with many endpoints are drawn through a junction point instead of direct arrows (#504)
    const edges = junctionEdges(plain, { marks: scene.marks, doc: widthOn() ? state.doc : null, warnDoc: state.doc });
    // a dense process keeps room beside its frame for the labels of its bundled arrows, summarised or not (#499)
    const hideInternal = state.filter.hideInternal;
    const unmatchedCount = n => n.unmatched.filter(u => !(hideInternal && isInternalTopic(u.topic))).length;
    const tall = new Set([...model.nodes.values()].filter(n => unmatchedCount(n) > 0).map(n => n.id));   // their box has a third line
    const { pos, hostBoxes, zoneBoxes, processBoxes } = layout(model, new Set(dense.keys()), matrices, tall);

    const hosts = hostLayer.selectAll('g.host').data(hostBoxes, d => d.host.label);
    const hostsEnter = hosts.enter().append('g').attr('class', 'host');
    hostsEnter.append('rect');
    hostsEnter.append('text').attr('class', 'label');
    hosts.exit().remove();
    const hostsAll = hostsEnter.merge(hosts);
    hostsAll.select('rect').attr('x', d => d.x).attr('y', d => d.y).attr('width', d => d.w).attr('height', d => d.h).attr('rx', 8);
    hostsAll.select('text.label').attr('x', d => d.x + L.hostPad).attr('y', d => d.y + L.hostPad + 6).text(d => `host: ${d.host.label}`);
    // a process of one node has no frame: its label is the second line of the node (#436)
    const lone = new Map(processBoxes.filter(b => b.nodes === 1).map(b => [b.process && b.process.key, b.process]));
    renderBoxes(zoneBoxes, processBoxes.filter(b => b.nodes > 1), all, scene, mkeys);

    const edgeSel = root.selectAll('g.edge').data(edges, d => d.id);
    const edgeEnter = edgeSel.enter().append('g').attr('class', 'edge');
    edgeEnter.append('path').attr('class', 'halo');
    edgeEnter.append('path').attr('class', 'main');
    edgeEnter.append('path').attr('class', 'hit');
    edgeEnter.append('rect').attr('class', 'tpbg').attr('rx', 6).attr('pointer-events', 'none');
    edgeEnter.append('text');
    edgeSel.exit().remove();
    const edgesAll = edgeEnter.merge(edgeSel)
      .attr('class', edgeClass)
      .attr('tabindex', 0).attr('role', 'button').attr('aria-label', edgeAria)
      .on('click', (ev, d) => { ev.stopPropagation(); select({ kind: d.ghost ? 'ghost' : 'edge', id: d.id }); })
      .on('keydown', onActivate((ev, d) => select({ kind: d.ghost ? 'ghost' : 'edge', id: d.id })))
      // the pill layer ignores the pointer, so a hovered spoke tells its pill copy (shown in lod-far by `.hover`)
      .on('mouseenter', function () { setCopyHover(this, true); })
      .on('mouseleave', function () { setCopyHover(this, false); });
    // the label sits at the curve's half-length point computed from the control points:
    // no getTotalLength / getPointAtLength, which forced one layout per arrow (#136)
    // a frame edge (#499) ends at the side of the frame, at the height of the node at its other end
    const frameBox = new Map(processBoxes.filter(b => b.nodes > 1).map(b => [b.process.key, b]));
    // parallel spokes of a node run further apart than parallel arrows: their pills (19 px high) must not touch
    const JUNCTION_SPOKE_SPREAD = 1.8;
    const jpoints = junctionPoints(edges, pos, L);
    const endRect = (id, other) => {
      if (id.startsWith('junction:')) { const j = jpoints.get(id); return { x: j.x, y: j.y, w: 0, h: 0 }; }
      if (!id.startsWith('frame:')) return pos.get(id);
      const box = frameBox.get(id.slice(6));
      const o = other.startsWith('frame:') ? frameBox.get(other.slice(6)) : pos.get(other);
      const mid = o.y + o.h / 2 - L.nodeH / 2;
      return { x: box.x, w: box.w, h: L.nodeH, y: Math.max(box.y, Math.min(box.y + box.h - L.nodeH, mid)) };
    };
    for (const e of edges) { e.curve = edgeCurve(endRect(e.source, e.target), endRect(e.target, e.source), e.junction ? e.k * JUNCTION_SPOKE_SPREAD : e.k); e.mid = edgeMidpoint(e.curve); }
    for (const e of edges) e.path = edgePathD(inWidthMode(e) && !(e.junction && e.dir === 'out') ? shortenCurve(e.curve, ARROWHEAD) : e.curve);
    // select, not selectAll: it hands the new edge to the kept paths, which hold the one of the last render
    for (const p of ['halo', 'main', 'hit']) edgesAll.select(`path.${p}`).attr('d', d => d.path);
    edgesAll.select('path.main').attr('stroke', d => d.client ? 'var(--c-none)' : COLORS[d.transport])
      // an out spoke (writer -> junction) has no arrowhead: the arrow points at the readers
      .attr('marker-end', d => d.junction && d.dir === 'out' ? null : `url(#arrow-${inWidthMode(d) ? 'fixed-' : ''}${d.ghost || d.client || d.dir === 'out' ? 'NONE' : d.transport})`)
      .style('stroke-width', lineWidth);
    edgesAll.select('path.halo').style('stroke-width', d => (lineWidth(d) === null ? null : lineWidth(d) + (d.mark === ' ' ? 5 : 7)));
    // no <title> in the detailed view, whose arrows have no tooltip
    edgesAll.selectAll('title').data(d => (simple() && !d.client ? [d] : [])).join('title').text(edgeTitle);
    outlineSelected(edgesAll);
    // the label is the topic, quiet, and the transport as a badge (a rect behind its tspan): textContent stays edgeLabel;
    // the separator is kept but not painted, and the tp tspan is pushed right so the badge's padding clears the topic
    edgesAll.select('text').attr('x', d => d.mid.x).attr('y', d => d.mid.y - 6).attr('text-anchor', 'middle')
      .selectAll('tspan').data(labelParts).join('tspan')
      .attr('class', p => p.cls).attr('dx', p => (p.cls === 'tp' || (p.cls === 'topic after' && p.text) ? 8 : null)).text(p => p.text);
    // #519: a label that reaches the label strip of a frame it enters is lifted above the frame; only these arrows are measured (reads together, then writes), the others do not move
    const frameOf = id => (id.startsWith('frame:') ? frameBox.get(id.slice(6)) : frameBox.get((model.nodes.get(id) || {}).process_key));
    const rectOf = id => (id.startsWith('frame:') ? frameBox.get(id.slice(6)) : pos.get(id));
    const sideOf = (box, o) => {
      const c = o.x + o.w / 2;
      return c < box.x ? -1 : c > box.x + box.w ? 1 : 0;
    };
    const clamps = [];
    edgesAll.each(function (d) {
      if (d.quiet) return;
      const ends = [];
      for (const [end, other] of [[d.source, d.target], [d.target, d.source]]) {
        const box = frameOf(end), o = box && frameOf(other) !== box && rectOf(other), side = o ? sideOf(box, o) : 0;
        if (side) ends.push({ box, side, o });
      }
      if (ends.length) clamps.push({ d, el: this.querySelector('text'), ends });
    });
    for (const c of clamps) c.bb = c.el.getBBox();
    for (const { d, el, ends, bb } of clamps) {
      const tops = ends.map(e => e.box).filter(box => bb.y < box.y + B.processTop && bb.y + bb.height > box.y
        && bb.x < box.x + box.w && bb.x + bb.width > box.x).map(box => box.y);
      // lifted above the frame (4px: the pill reaches 1px below the text); x stays at the midpoint
      if (tops.length) el.setAttribute('y', d.mid.y - 6 - (bb.y + bb.height - (Math.min(...tops) - 4)));
    }
    // #566: labels that would overlap (parallel arrows, spokes at one point) are pushed apart; the pill follows its tspan
    const spread = [];
    edgesAll.each(function () {
      const el = this.querySelector('text');
      if (el.textContent) spread.push({ el, bb: el.getBBox() });
    });
    // the names of the junctions stay where they are (centred above the dot) and are obstacles the labels move around
    const jnames = [];
    const probe = root.append('g').attr('class', 'junction');
    const probes = [...jpoints].map(([id, pt]) => ({ pt, t: probe.append('text').attr('text-anchor', 'middle').attr('y', -10).text(id.slice(9)).node() }));
    for (const p of probes) p.bb = p.t.getBBox();   // all appended, then all measured: one layout (#136)
    for (const { pt, bb } of probes) jnames.push({ x: pt.x + bb.x - 4, y: pt.y + bb.y - 4, w: bb.width + 8, h: bb.height + 8, fixed: true });
    probe.remove();
    // (the nodes are not obstacles: the labels are painted in a layer above them, see labeltop below)
    const dys = spreadLabels([...spread.map(({ bb }) => ({ x: bb.x - 8, y: bb.y - 1, w: bb.width + 16, h: bb.height + 2 })), ...jnames]);
    spread.forEach(({ el }, i) => { if (dys[i]) el.setAttribute('y', +el.getAttribute('y') + dys[i]); });
    // the transport pill: a rect behind the tp tspan like the badge of the verdict card; all writes first, then one pass of reads (#136)
    const pills = [];
    edgesAll.each(function (d) {
      const tp = this.querySelector('tspan.tp');
      const rect = this.querySelector('rect.tpbg');
      rect.style.display = tp ? null : 'none';
      if (tp) { rect.setAttribute('fill', FILLS[d.transport]); const likely = d.confidence === 'likely'; rect.style.stroke = likely ? 'var(--fg)' : ''; rect.style.strokeDasharray = likely ? '3 2' : ''; rect.style.strokeWidth = likely ? '1' : ''; pills.push({ tp, rect }); }
    });
    for (const p of pills) p.box = p.tp.getBBox();
    for (const { rect, box } of pills) {
      rect.setAttribute('x', box.x - 8); rect.setAttribute('y', box.y - 1);
      rect.setAttribute('width', box.width + 16); rect.setAttribute('height', box.height + 2);
    }
    // a spoke pill is painted above every arrow: the pills of the spokes are copied into a layer after all arrow groups
    // (an arrow group paints its pill only above its own paths); the originals stay, hidden, for measuring
    const top = root.selectAll('g.pilltop').data([0]).join('g').attr('class', 'pilltop').attr('pointer-events', 'none').raise();
    top.selectAll('*').remove();
    // a re-render reuses the originals, which the last render hid: the copy must not inherit that
    const shown = el => { el.style.visibility = ''; return el; };
    for (const { rect } of pills) {
      const edgeG = rect.parentNode, text = edgeG.querySelector('text');
      if (!edgeG.__data__.junction) continue;
      const copy = top.append('g').attr('class', 'pillcopy').node();
      copy.__src = edgeG;
      copy.appendChild(shown(rect.cloneNode(true)));
      copy.appendChild(shown(text.cloneNode(true)));
      rect.style.visibility = 'hidden'; text.style.visibility = 'hidden';
    }
    // every other label (and its pill) is copied into a layer above the nodes, so a node never hides it; the copy ignores the pointer
    const ltop = root.selectAll('g.labeltop').data([0]).join('g').attr('class', 'labeltop').attr('pointer-events', 'none');
    ltop.selectAll('*').remove();
    for (const g of edgesAll.nodes()) {
      const text = g.querySelector('text'), rect = g.querySelector('rect.tpbg');
      if (g.__data__.junction || !text || !text.textContent) continue;
      const copy = ltop.append('g').attr('class', 'labelcopy').node();
      copy.__src = g;
      if (rect && rect.style.display !== 'none') copy.appendChild(shown(rect.cloneNode(true)));
      copy.appendChild(shown(text.cloneNode(true)));
      if (rect) rect.style.visibility = 'hidden';
      text.style.visibility = 'hidden';
    }
    syncPillCopies();

    // the junction points: one dot per topic, named once; a warning ring when a pair of it has one
    const junctions = [...jpoints].map(([id, pt]) => {
      const sp = edges.filter(e => e.junction && (e.source === id || e.target === id));
      return { id, topic: id.slice(9), x: pt.x, y: pt.y, warn: sp.some(e => e.warn), err: sp.some(e => warnErr(e.pairs)),
        pubs: new Set(sp.filter(e => e.dir === 'out').map(e => e.source)).size,
        subs: new Set(sp.filter(e => e.dir === 'in').map(e => e.target)).size,
        pairs: new Set(sp.flatMap(e => e.pairs.map(vp => vp.pair))).size };
    });
    const jSel = root.selectAll('g.junction').data(junctions, d => d.id);
    const jEnter = jSel.enter().append('g');
    jEnter.append('circle').attr('class', 'halo').attr('r', 8);
    jEnter.append('circle').attr('class', 'dot').attr('r', 4);
    jEnter.append('circle').attr('class', 'hit').attr('r', 10);
    jEnter.append('text').attr('text-anchor', 'middle').attr('y', -10);
    jEnter.append('title');
    jSel.exit().remove();
    const jAll = jEnter.merge(jSel).attr('class', junctionClass)
      .attr('tabindex', 0).attr('role', 'button').attr('aria-label', d => `${d.topic}: ${d.pubs} pub, ${d.subs} sub`)
      .on('click', (ev, d) => { ev.stopPropagation(); select({ kind: 'junction', id: d.id, ids: junctionPairIds(edges, d.id) }); })
      .on('keydown', onActivate((ev, d) => select({ kind: 'junction', id: d.id, ids: junctionPairIds(edges, d.id) })))
      .attr('transform', d => `translate(${d.x},${d.y})`);
    jAll.select('text').text(d => d.topic);
    jAll.select('title').text(d => `${d.topic}\n${d.pubs} pub, ${d.subs} sub, ${d.pairs} pairs`);
    // the topic label of a junction stays centred above its dot, lifted in 4px steps until it clears every pill and
    // node box by a margin; measured from the drawn boxes, so it holds for any font
    const clearBoxes = [...pills.map(({ rect }) => ({ x: +rect.getAttribute('x'), y: +rect.getAttribute('y'),
      w: +rect.getAttribute('width'), h: +rect.getAttribute('height') })),
      ...[...pos.values()].map(r => ({ x: r.x, y: r.y, w: r.w, h: r.h }))].filter(b => b.w > 0);
    jAll.each(function (d) {
      const t = this.querySelector('text');
      t.setAttribute('y', -10);
      const bb = t.getBBox(), M = 4, STEP = 4;
      for (let lift = 0; lift < 120; lift += STEP) {
        const x0 = d.x + bb.x - M, x1 = d.x + bb.x + bb.width + M, y0 = d.y + bb.y - lift - M, y1 = d.y + bb.y + bb.height - lift + M;
        if (!clearBoxes.some(b => b.x < x1 && x0 < b.x + b.w && b.y < y1 && y0 < b.y + b.h)) { t.setAttribute('y', -10 - lift); break; }
      }
    });
    const nodeData = [...model.nodes.values()].filter(n => !mkeys.has(n.process_key)).map(n => ({ n, p: pos.get(n.id), unmatched: unmatchedCount(n), matched: matched(n.id) }));
    const nodeSel = root.selectAll('g.node').data(nodeData, d => d.n.id);
    const nodeEnter = nodeSel.enter().append('g').attr('class', 'node');
    nodeEnter.append('rect');
    nodeEnter.append('text').attr('class', 'name');
    nodeEnter.append('text').attr('class', 'proc');
    nodeEnter.append('text').attr('class', 'unmatched');
    nodeEnter.append('text').attr('class', 'tag');
    nodeSel.exit().remove();
    root.selectAll('g.pilltop, g.labeltop').raise();   // the labels and pills above the nodes
    const nodesAll = nodeEnter.merge(nodeSel)
      .attr('class', nodeClass)
      .attr('transform', d => `translate(${d.p.x},${d.p.y})`)
      .attr('tabindex', 0).attr('role', 'button').attr('aria-label', d => d.n.name)
      .on('click', (ev, d) => { ev.stopPropagation(); select({ kind: 'node', id: d.n.id }); })
      .on('keydown', onActivate((ev, d) => select({ kind: 'node', id: d.n.id })));
    // a Discovery Server is a pill, its second line its first locator instead of a pid
    nodesAll.select('rect').attr('width', L.nodeW).attr('height', d => d.p.h).attr('rx', d => d.n.server ? L.nodeH / 2 : 6);
    nodesAll.select('text.name').attr('x', d => d.n.server ? 18 : 10).attr('y', 19).text(d => d.n.name);
    nodesAll.select('text.proc').attr('x', d => d.n.server ? 18 : 10).attr('y', 36)
      .text(d => d.n.server ? (d.n.server.metatraffic_locators || []).slice(0, 1).map(locatorText).join('') : d.n.processes.length > 1 ? `${d.n.processes.length} processes` : d.n.process_key && lone.has(d.n.process_key) ? lone.get(d.n.process_key).label : d.n.process && !d.n.process_key ? `pid ${d.n.process}` : '');
    nodesAll.select('text.tag').attr('x', L.nodeW - 8).attr('y', 19).attr('text-anchor', 'end').text(d => nodeTag(d.n));
    nodesAll.select('text.unmatched').attr('x', d => d.n.server ? 18 : 10).attr('y', 50)
      .text(d => d.unmatched ? `+${d.unmatched} unmatched` : '');
    elideNames(nodesAll);
    fitOnce();
  }
  const ELIDE_FROM = 22;   // a name of this many characters or fewer is never measured
  const elideCache = new Map();   // name + available width -> the elided name (#499)
  /**
   * A name that does not fit between its left edge and the tag keeps its head and tail (#499):
   * the longest `elideMiddle` that fits, found by bisection. The box keeps its width; the full
   * name goes into a <title>, only for the elided ones. Reads are batched before the writes.
   */
  function elideNames(nodesAll) {
    const long = [];
    nodesAll.each(function (d) { if (d.n.name.length > ELIDE_FROM) long.push({ d, g: this }); });
    for (const c of long) {
      c.name = c.g.querySelector('text.name');
      c.tag = c.g.querySelector('text.tag');
      c.name.textContent = c.d.n.name;
    }
    for (const c of long) {
      c.avail = L.nodeW - Number(c.name.getAttribute('x')) - 8 - c.tag.getComputedTextLength() - (c.tag.textContent ? 6 : 0);
      c.full = c.name.getComputedTextLength();
    }
    const shown = new Map();
    for (const c of long) {
      const name = c.d.n.name;
      if (c.full <= c.avail) continue;
      const key = `${name}\u0000${Math.round(c.avail * 4)}`;
      let text = elideCache.get(key);
      if (text === undefined) {
        let lo = 0, hi = name.length - 1;   // the largest keep that fits
        while (lo < hi) {
          const mid = Math.ceil((lo + hi) / 2);
          c.name.textContent = elideMiddle(name, mid);
          if (c.name.getComputedTextLength() <= c.avail) lo = mid; else hi = mid - 1;
        }
        text = elideMiddle(name, lo);
        elideCache.set(key, text);
      }
      c.name.textContent = text;
      shown.set(c.d.n.id, name);
    }
    nodesAll.selectAll('title').data(d => (shown.has(d.n.id) ? [shown.get(d.n.id)] : [])).join('title').text(t => t);
  }

  const ZONE_LABEL = { tool: "the tool's IPC namespace", other: 'other IPC namespaces', unknown: 'IPC namespace not known' };

  /** The zones of the IPC namespaces and the boxes of the processes, inside the host columns (#254). */
  function renderBoxes(zoneBoxes, processBoxes, edges, scene, mkeys) {
    const dense = denseOf(scene), insides = insideOf(scene);
    const place = sel => sel.attr('x', d => d.x).attr('y', d => d.y).attr('width', d => d.w).attr('height', d => d.h);
    for (const z of zoneBoxes) z.split = z.ipc === 'tool' ? splitCrossings(z, edges) : 0;
    const zones = boxLayer.selectAll('g.zone').data(zoneBoxes, d => d.id).join(enter => {
      const g = enter.append('g');
      g.filter(d => d.ipc === 'tool').append('rect').attr('rx', 8);
      g.append('text').attr('class', 'label');
      g.append('text').attr('class', 'split');
      return g;
    }).attr('class', d => `zone ${d.ipc}`);
    place(zones.select('rect'));
    zones.select('text.label').attr('x', d => d.x + 8).attr('y', d => d.y + 14).text(d => ZONE_LABEL[d.ipc]);
    // on the frame's lower edge: the pairs that cross it and would have used SHM
    zones.select('text.split').attr('x', d => d.x + d.w / 2).attr('y', d => d.y + d.h + 4).attr('text-anchor', 'middle')
      .text(d => (d.split ? `✕ ${plural(d.split, 'pair')} split here` : ''))
      .on('click', ev => {
        ev.stopPropagation();
        const p = state.scene.problems.problems.find(x => x.code === SPLIT_CODE);
        if (p) selectProblem(p);
      });
    const processes = boxLayer.selectAll('g.process').data(processBoxes, d => d.id).join(enter => {
      const g = enter.append('g').attr('class', 'process');
      g.append('rect').attr('rx', 8);
      g.append('text').attr('class', 'head');
      return g;
    });
    place(processes.select('rect'));
    const info = d => insides.get(d.process.key);
    const isDense = d => dense.has(d.process.key);
    const matrixed = d => !!info(d) && mkeys.has(d.process.key);
    processes.select('text.head').attr('x', d => d.x + (matrixed(d) ? 16 : 7)).attr('y', d => d.y + 12)
      .classed('summary', d => isDense(d) && !matrixed(d))
      .text(d => (info(d) && (isDense(d) || matrixed(d)) ? processSummary(info(d), !summarised(d.process.key), matrixed(d) ? 'matrix' : 'lines') : d.process.label))
      .on('click', (ev, d) => {
        if (!isDense(d) || matrixed(d)) return;
        ev.stopPropagation();
        const k = d.process.key;
        // an override of this process only: the ?inside=show default stays for the others (#506)
        state.insideOverride.set(k, summarised(k));
        render();
      });
    // the switch `matrix | lines` of a dense process (#510): the current side is `.on`; a switch does not refit
    processes.selectAll('text.mode').data(d => (info(d) ? [d] : [])).join('text').attr('class', 'mode')
      .attr('x', d => d.x + d.w - 7).attr('y', d => d.y + 12).attr('text-anchor', 'end')
      .each(function (d) {
        const modes = ['matrix', 'lines'];
        d3.select(this).selectAll('tspan').data(modes).join('tspan')
          .attr('class', m => `${m} ${m === modeOf(scene, d.process.key) ? 'on' : ''}`)
          .attr('dx', (m, i) => (i ? 4 : null))
          .text((m, i) => (i ? `| ${m}` : m))
          .on('click', (ev, m) => { ev.stopPropagation(); state.insideMode.set(d.process.key, m); render(); });
      });
    // a frame of a non-dense process keeps clear of its switch: a head too long is cut, its whole text in a <title> (#516)
    processes.select('text.head').each(function (d) {
      const t = d3.select(this);
      t.selectAll('title').remove();
      if (isDense(d) || !info(d) || matrixed(d)) return;
      const sw = this.parentNode.querySelector('text.mode');
      const room = d.w - 7 - 7 - (sw && sw.getBBox ? sw.getBBox().width : 100) - 8;
      const full = t.text();
      if (!this.getComputedTextLength || this.getComputedTextLength() <= room) return;
      let n = full.length;
      while (n > 1 && (t.text(`${full.slice(0, n)}\u2026`), this.getComputedTextLength() > room)) n--;
      t.append('title').text(full);
    });
    // a g.matrix only in the frame drawn as a matrix
    processes.each(function (d) {
      const m = d3.select(this).selectAll('g.matrix').data(matrixed(d) ? [d] : []);
      m.enter().append('g').attr('class', 'matrix');
      m.exit().remove();
    });
    processes.select('g.matrix').each(function (d) { drawMatrix(d3.select(this), d, matrixed(d) ? matrixFor(scene, d.process.key) : null, scene.model); });
  }

  /** The cells of a dense process drawn as a node matrix (#510): column and row labels, a cell per node pair with its topic count. */
  function drawMatrix(g, d, m, model) {
    if (!m) { g.selectAll('*').remove(); return; }
    const { x, y, labelW } = d.matrix, C = M.cell, nodeName = id => (model.nodes.get(id) || { name: id }).name;
    const label = id => elideMiddle(nodeName(id), M.labelChars);
    const lbl = cls => {
      const sel = g.selectAll(`text.${cls}`).data(m.order, id => id).join('text').attr('class', id => `${cls} ${nodeHl(id) ? 'hl' : ''}`)
        .text(label).on('click', (ev, id) => { ev.stopPropagation(); select({ kind: 'node', id }); });
      sel.selectAll('title').data(id => [nodeName(id)]).join('title').text(t => t);
      return sel;
    };
    lbl('rowl').attr('x', x - 5).attr('y', (id, i) => y + i * C + C / 2).attr('text-anchor', 'end').attr('dominant-baseline', 'central');
    lbl('coll').attr('transform', (id, i) => `translate(${x + i * C + C / 2},${y - 5}) rotate(-45)`);
    g.selectAll('rect.back').data([0]).join('rect').attr('class', 'back').attr('x', x).attr('y', y)
      .attr('width', m.order.length * C).attr('height', m.order.length * C);
    const cells = g.selectAll('g.cell').data(m.cells, c => c.id).join(enter => {
      const e = enter.append('g');
      e.append('rect'); e.append('text'); e.append('title');
      return e;
    }).attr('class', cellClass).attr('data-id', c => c.id)
      .on('click', (ev, c) => { ev.stopPropagation(); select({ kind: 'cell', id: c.id, ids: new Set(c.pairs.map(p => p.id)) }); });
    cells.select('rect').attr('x', c => x + c.col * C + 1).attr('y', c => y + c.row * C + 1).attr('width', C - 2).attr('height', C - 2)
      .attr('rx', 3).style('fill', c => (c.transport === 'mixed' || !c.transport ? 'var(--c-none)' : COLORS[c.transport]));
    cells.select('text').attr('x', c => x + c.col * C + C / 2).attr('y', c => y + c.row * C + C / 2)
      .attr('text-anchor', 'middle').attr('dominant-baseline', 'central').text(c => c.topics.length);
    cells.select('title').text(c => `${nodeName(c.s)} \u2192 ${nodeName(c.t)}\n${c.topics.slice(0, 12).join('\n')}${c.topics.length > 12 ? `\n+${c.topics.length - 12} more` : ''}`);
  }

  /**
   * In the bytes/s mode a selected arrow keeps the width it was measured with: an outline
   * below the halo of a warning or a change shows the selection instead (#255).
   */
  function outlineSelected(edges) {
    edges.selectAll('path.outline')
      .data(function (d) { return inWidthMode(d) && this.classList.contains('selected') ? [d] : []; })
      .join(enter => enter.insert('path', ':first-child').attr('class', 'outline'))
      .attr('d', d => d.path)
      .style('stroke-width', d => (lineWidth(d) === null ? 2.5 : lineWidth(d)) + (d.mark === '+' || d.mark === '~' ? 12 : d.warn ? 10 : 6));
  }

  svg.on('click', () => select(null));

  // ---------------------------------------------------------------- rendering: table

  // `get` is a pair row's cell text, `sort` its sort value when that is not the text
  // (numbers sort numerically, missing values last); `group` / `groupSort` the same for a
  // topic header row (#144), whose numbers come from the document's `topics[]` entry only.
  const meas = v => v.pair.measured;
  const COLUMNS = [
    { key: 'mark', label: '', get: v => (v.mark || ' '), diff: true, group: () => '' },
    { key: 'topic', label: 'Topic', get: v => v.topic.topic, group: g => g.name },
    { key: 'transport', label: 'Transport', get: v => v.pair.transport, group: g => g.transports.join(' ') },
    { key: 'type', label: 'Type', get: v => v.topic.type, group: g => g.topic.type },
    { key: 'writer', label: 'Writer', get: v => `${v.pair.writer_node || v.writerNode}@${v.pair.writer_host}`,
      group: g => (g.pubs === null ? '' : `${g.pubs} pub${g.pubs === 1 ? '' : 's'}`), groupSort: g => g.pubs },
    { key: 'reader', label: 'Reader', get: v => `${v.pair.reader_node || v.readerNode}@${v.pair.reader_host}`,
      group: g => (g.subs === null ? '' : `${g.subs} sub${g.subs === 1 ? '' : 's'}`), groupSort: g => g.subs },
    { key: 'confidence', label: 'Confidence', get: v => v.pair.confidence, group: () => '' },
    { key: 'latency', label: 'Latency', get: v => latencyText(meas(v)), sort: v => (meas(v) && meas(v).latency_s ? meas(v).latency_s.mean : null),
      group: g => g.latency, groupSort: g => g.latencyValue, groupTitle: g => (g.latency ? 'slowest pair, mean' : '') },
    { key: 'rate', label: 'Hz', get: v => rateText(meas(v)), sort: v => (meas(v) ? meas(v).delivered_per_s : null), title: v => rateTitle(meas(v)), group: () => '' },
    { key: 'loss', label: 'Loss', get: v => lossText(meas(v)), sort: v => (meas(v) && meas(v).reliability ? meas(v).reliability.lost_packets : null),
      group: g => g.loss, groupSort: g => g.lostValue },
    { key: 'measured', label: 'Measured', get: v => measuredText(meas(v), v.pair.reasons), group: () => '' },
    { key: 'reasons', label: 'Reasons', get: v => [...v.pair.reasons, ...v.pair.warnings.map(w => '!' + w)].join(', '), group: g => g.reasons },
  ];
  // the simple view's (#299): some of them under shorter names, and the verdict in words
  const SIMPLE_LABELS = { mark: '', topic: 'Topic', writer: 'Pubs', reader: 'Subs', transport: 'Transport', latency: 'Latency', loss: 'Loss' };
  const levelSort = v => (v && v.level ? LEVEL_RANK.get('error') - LEVEL_RANK.get(v.level) : null);   // the worst first
  const SIMPLE_COLUMNS = ((cols) => ['mark', 'topic', 'transport', 'verdict', 'writer', 'reader', 'latency', 'loss'].map(k => cols.find(c => c.key === k)).filter(Boolean))([   // Transport and Verdict right after Topic (#566)
    ...COLUMNS.filter(c => Object.hasOwn(SIMPLE_LABELS, c.key)).map(c => ({ ...c, label: SIMPLE_LABELS[c.key], ifAny: c.key === 'latency' || c.key === 'loss' })),
    { key: 'verdict', label: 'Verdict', get: v => (v.ghost ? '' : verdictText(verdictOf(v.pair))), sort: v => (v.ghost ? null : levelSort(verdictOf(v.pair))),
      group: g => { const v = topicVerdict(g.members, state.doc); return v ? v.text : ''; }, groupSort: g => levelSort(topicVerdict(g.members, state.doc)) },
  ]);
  const sortValue = (c, v) => (c.sort ? c.sort(v) : c.get(v));
  const groupSortValue = (c, g) => (c.groupSort ? c.groupSort(g) : c.group(g));

  /** A removed pair as a table row: what the before document knew about it, else the key alone. */
  function ghostRow(g) {
    const p = g.pair;
    return { id: g.id, ghost: g, mark: '-', topic: g.topic || { topic: g.key.topic, type: '' },
      pair: p || { writer_node: g.key.writer_node, reader_node: g.key.reader_node, writer_host: '?', reader_host: '?',
        transport: '', confidence: '', reasons: [], warnings: [], measured: null },
      writerNode: g.key.writer_node, readerNode: g.key.reader_node };
  }

  /** Sorted pair rows and ghost rows of a topic group: pairs by the sort column, ghosts after them. */
  function groupRows(g, col) {
    const pairs = [...g.pairs].sort((a, b) => compareCells(sortValue(col, a), sortValue(col, b), state.sort.asc));
    return [...pairs, ...g.ghosts];
  }

  /** The Collapse all / Expand all button: collapse when any visible topic is expanded. */
  function renderCollapseButton(groups) {
    const anyExpanded = groups.some(g => !state.collapsed.has(g.key));
    d3.select('#collapse-all').text(anyExpanded ? 'Collapse all' : 'Expand all').on('click', () => {
      if (anyExpanded) for (const g of groups) state.collapsed.add(g.key);
      else for (const g of groups) state.collapsed.delete(g.key);
      render();
    });
  }

  /**
   * One header row per topic (#144) above its pair rows, the CLI's `--verbose` shape.
   * Topics sort by the column's aggregate, pairs within a topic by their own value; a
   * collapsed topic keeps its header only. Header numbers are the document's `topics[]`
   * aggregates, so they never change with the filters.
   */
  const CUT_COLUMNS = ['type', 'writer', 'reader', 'measured', 'reasons', 'verdict'];
  function renderTable(scene) {
    const hasChanges = !!(state.changes || state.hold);
    const all = simple() ? SIMPLE_COLUMNS : COLUMNS;
    const pairRows = scene.pairs.map(vp => ({ ...vp, mark: markOf(vp, scene.marks), from: (scene.marks.get(keyId(pairKey(vp.topic, vp.pair))) || {}).from }));
    const col = all.find(c => c.key === state.sort.key) || all[1];
    const groups = groupPairsByTopic(pairRows, scene.ghosts.map(ghostRow), state.doc.topics)
      .sort((a, b) => compareCells(groupSortValue(col, a), groupSortValue(col, b), state.sort.asc) || a.name.localeCompare(b.name));
    // the simple view has the latency and the loss when anything was measured, as the CLI
    const anyOf = c => groups.some(g => c.group(g)) || pairRows.some(v => c.get(v));
    const columns = all.filter(c => (!c.diff || hasChanges) && (!c.ifAny || anyOf(c)));
    renderCollapseButton(groups);
    const rows = [];
    for (const g of groups) {
      const collapsed = state.collapsed.has(g.key);
      rows.push({ id: g.id, group: g, collapsed, count: g.pairs.length + g.ghosts.length });
      if (!collapsed) rows.push(...groupRows(g, col));
    }
    const head = d3.select('#pairs-head').selectAll('th').data(columns, d => d.key);
    head.exit().remove();
    head.enter().append('th').merge(head)
      .text(d => `${d.label}${state.sort.key === d.key ? (state.sort.asc ? ' ▲' : ' ▼') : ''}`)
      .on('click', (ev, d) => { state.sort = { key: d.key, asc: state.sort.key === d.key ? !state.sort.asc : true }; render(); });
    const pbody = d3.select('#pairs-body');
    const focusedRow = document.activeElement && pbody.node().contains(document.activeElement) ? document.activeElement : null;
    const tr = pbody.selectAll('tr').data(rows, d => d.id);
    const trEnter = tr.enter().append('tr');
    tr.exit().remove();
    const rowActivate = (ev, d) => {
      if (!d.group) { select({ kind: d.ghost ? 'ghost' : 'pair', id: d.id }); return; }
      if (d.collapsed) state.collapsed.delete(d.group.key); else state.collapsed.add(d.group.key);
      render();
    };
    const trAll = trEnter.merge(tr)
      .attr('class', rowClass)
      .attr('tabindex', 0)
      .attr('aria-selected', pairSelected)
      .attr('aria-expanded', d => (d.group ? String(!d.collapsed) : null))
      .on('click', rowActivate)
      .on('keydown', (ev, d) => {
        if (ev.altKey || ev.ctrlKey || ev.metaKey) return;
        if (ev.key === 'ArrowDown' || ev.key === 'ArrowUp') {
          const next = ev.key === 'ArrowDown' ? ev.currentTarget.nextElementSibling : ev.currentTarget.previousElementSibling;
          if (next) next.focus();
          ev.preventDefault();
          return;
        }
        onActivate(rowActivate)(ev, d);
      });
    trAll.order();
    if (focusedRow && focusedRow.isConnected && document.activeElement !== focusedRow) focusedRow.focus();   // a row that moved
    const td = trAll.selectAll('td').data(d => columns.map(c => ({ c, v: d })));
    td.exit().remove();
    td.enter().append('td').merge(td)
      .attr('class', ({ c, v }) => `c-${c.key}${c.key === 'topic' ? (v.group ? ' topic-name' : ' indent') : ''}`)
      .attr('title', ({ c, v }) => ((v.group ? c.groupTitle && c.groupTitle(v.group) : c.title && c.title(v)) || cutText(c, v) || null))
      .html(({ c, v }) => {
        if (v.group) return topicCell(c, v);
        if (c.key === 'mark') return markHtml(v.mark || ' ');
        if (c.key === 'transport') {
          if (v.ghost) return v.pair.transport ? badge(v.pair) + ' <span class="muted">(removed)</span>' : '<span class="muted">(removed)</span>';
          return v.from && v.from.transport !== v.pair.transport ? `${badge(v.from)}<span class="arrow">→</span>${badge(v.pair)}` : badge(v.pair);
        }
        if (c.key === 'verdict') return v.ghost ? '' : levelHtml({ level: verdictOf(v.pair).level, text: c.get(v) });
        if (v.ghost && !v.pair.transport && ['confidence', 'latency', 'rate', 'loss', 'measured', 'reasons'].includes(c.key)) return '';
        return escapeHtml(c.get(v));
      });
  }

  /** The plain text of a cell the table cuts with an ellipsis (#443), for its title; '' for the others. */
  function cutText(c, v) {
    if (!CUT_COLUMNS.includes(c.key)) return '';
    if (v.group) return String(c.group(v.group) || '');
    if (v.ghost && !v.pair.transport && ['measured', 'reasons'].includes(c.key)) return '';
    return String(c.get(v) || '');
  }

  /** A topic header row's cell: the chevron and name, a badge per transport, or the aggregate text. */
  function topicCell(c, row) {
    const g = row.group;
    if (c.key === 'topic') {
      // A service's or an action's members share one header, named after the service or the
      // action rather than after its rq/rr topics (#84); the badge says which it is.
      const kind = g.kind === 'service' || g.kind === 'action'
        ? `<span class="badge kind">${g.kind.toUpperCase()}</span> ` : '';
      return `<span class="chevron">${row.collapsed ? '▸' : '▾'}</span>${kind}<b>${escapeHtml(g.name)}</b>` +
        (row.collapsed ? ` <span class="muted">(${row.count} pair${row.count === 1 ? '' : 's'})</span>` : '');
    }
    if (c.key === 'verdict') return levelHtml(topicVerdict(g.members, state.doc));
    if (c.key === 'transport') return g.transports.map(t => `<span class="badge transport" style="background:${FILLS[t]}">${t}</span>`).join(' ');
    return escapeHtml(c.group(g));
  }

  // ---------------------------------------------------------------- rendering: problems (#256)

  const MAX_PANEL_PAIRS = 100;
  const plural = (n, one) => `${n} ${one}${n === 1 ? '' : 's'}`;
  const textOf = (texts, code) => (texts && Object.prototype.hasOwnProperty.call(texts, code) && texts[code]) || '';   // a remedy may be null
  const description = code => textOf(state.doc.reason_code_descriptions, code);
  const remedy = code => textOf(state.doc.reason_code_remedies, code);
  /** The severity of a problem, or where a document without severities had it. */
  const levelOf = p => (p.severity === null ? p.kind : p.severity);
  /** A severity this viewer does not know is never filtered out. */
  const listed = p => (p.severity === null ? state.kinds.has(p.kind) : !SEVERITY_RANK.has(p.severity) || state.severities.has(p.severity));
  const levelClass = p => (p.severity === null ? 'unrated' : SEVERITY_RANK.has(p.severity) ? p.severity : 'error');

  /** The problems in view, and the rows of the table: those listed, then the codes that went away. */
  function currentProblems(scene) {
    const report = problemsOf(state.doc, scene.pairs, state.filter);
    const marks = state.problemMarks;
    const here = new Set(report.problems.map(p => p.code));
    const gone = marks ? [...marks.removed].filter(([code]) => !here.has(code)).map(([code, m]) => ({ code, severity: m.severity, kind: m.kind, gone: true, pairs: 0, topics: [], ids: new Set() })) : [];
    // a document that carries its own `changes` (a diff file, a recorded frame) has no before
    // to take the codes of: its rows say how many of their pairs the changes name
    const counts = state.changes && !marks && !state.before && !state.problemsIncomparable;
    const rows = [...report.problems, ...gone].filter(listed).map(p => ({ ...p, mark: p.gone ? '-' : marks && marks.added.has(p.code) ? '+' : ' ', added: 0, changed: 0 }));
    if (counts) {
      for (const vp of scene.pairs) {
        const m = markOf(vp, scene.marks);
        if (m !== ' ') for (const r of rows) if (r.ids.has(vp.id)) { if (m === '+') r.added++; else r.changed++; }
      }
    }
    return { ...report, rows };
  }

  /** Errors and warnings in view; info and a missing severity count as neither. An unknown severity is an error, as in levelClass. */
  function problemCounts(report) {
    let error = 0, warning = 0;
    for (const p of report.problems) {
      if (p.severity === null || p.severity === 'info') continue;
      if (p.severity === 'warning') warning++; else error++;
    }
    return { error, warning };
  }

  /** The tab's count: errors and warnings in view; none for a document without severities. */
  function renderProblemsTab(report) {
    const { error, warning } = problemCounts(report);
    const n = error + warning;
    const counted = !report.legacy && n > 0;
    const parts = [error, warning].filter(x => x > 0);
    const detail = [error > 0 ? plural(error, 'error') : null, warning > 0 ? plural(warning, 'warning') : null].filter(Boolean);
    state.pillFlash = state.newDoc && state.flashOk && n > state.pillTotal;   // only a render that takes a new document may flash
    state.newDoc = false;
    state.pillTotal = n;
    const tab = d3.select('#problems-tab');
    const inner = counted ? `Problems<span class="count ${error > 0 ? 'error' : 'warning'}${state.pillFlash ? ' flash' : ''}">${parts.join(' · ')}</span>` : 'Problems';
    if (tab.property('_pill') !== inner) { tab.html(inner); tab.property('_pill', inner); }   // a rewrite would restart the flash
    tab
      .attr('aria-label', report.legacy ? 'Problems' : counted ? `Problems (${detail.join(', ')})` : 'Problems (0)')
      .attr('title', report.legacy ? 'The document was written before severities: its problems cannot be counted' :
        `${counted ? detail.join(', ') : 'No errors or warnings'} in view`);
    const sum = d3.select('#problems-summary');
    const show = counted && state.view !== 'problems';
    sum.attr('hidden', show ? null : true).text(detail.join(' \u00b7 '))
      .classed('error', error > 0).classed('warning', error === 0 && warning > 0)
      .attr('title', show ? `${detail.join(', ')} in view: open the Problems tab` : null);
  }

  function renderProblemTools(report) {
    const levels = report.legacy ? ['warning', 'reason'] : ['error', 'warning', 'info'];
    const set = report.legacy ? state.kinds : state.severities;
    const box = d3.select('#problems-tools').selectAll('label').data(levels, d => `${report.legacy}${d}`);
    box.exit().remove();
    const enter = box.enter().append('label');
    enter.append('input').attr('type', 'checkbox').on('change', function (ev, d) {
      if (this.checked) set.add(d); else set.delete(d);
      render();
    });
    enter.append('span');
    const all = enter.merge(box);
    all.select('input').property('checked', d => set.has(d)).attr('data-level', d => d);
    all.select('span').text(d => ` ${d} (${report.problems.filter(p => levelOf(p) === d).length})`);
  }

  /** What the counts are over, and what they are not: the tab never differs from doctor unsaid. */
  function problemsNote(report) {
    const parts = [`${report.pairs} of ${plural(report.totalPairs, 'pair')} in view.`];
    if (report.legacy) {
      parts.push('This document was written before severities: the codes are its raw reasons and warnings, and the counts may differ from doctor, which leaves out the codes another one explains.');
      if (!state.kinds.has('reason')) parts.push('Reasons are hidden; tick "reason" above to show them.');
    } else if (report.complete) parts.push('The counts are those of transport_viz doctor --all on this document.');
    else parts.push('The counts cover the view; transport_viz doctor --all on this document counts all of it (clear the filters and show the internal topics for the same).');
    if (state.problemsIncomparable) parts.push('Only one of the two documents has severities, so the problems that appeared or went away are not marked.');
    return parts.join(' ');
  }

  const PROBLEM_COLUMNS = [
    { key: 'mark', label: '', html: p => markHtml(p.mark) },
    { key: 'severity', label: 'Severity', html: p => `<span class="level ${levelClass(p)}">${escapeHtml(levelOf(p))}</span>` },
    { key: 'code', label: 'Code', html: p => `<b>${escapeHtml(p.code)}</b>` + (p.environment ? ' <span class="badge kind" title="Of the environment transport_viz ran in, not of a pair">environment</span>' : '') +
      `<div class="muted">${escapeHtml(p.gone ? 'no longer in the document' : description(p.code))}</div>` },
    { key: 'pairs', label: 'Pairs', html: p => (p.gone ? '' : `${p.pairs}` +
      (p.added ? ` <span class="mark-count added" title="added pairs">+${p.added}</span>` : '') +
      (p.changed ? ` <span class="mark-count changed" title="changed pairs">~${p.changed}</span>` : '')) },
    { key: 'topics', label: 'Topics', html: p => (p.gone ? '' : `<span title="${escapeHtml(p.topics.slice(0, 20).join(', ') + (p.topics.length > 20 ? ', …' : ''))}">${p.topics.length}</span>`) },
    { key: 'remedy', label: 'Remedy', html: p => (p.gone ? '' : escapeHtml(remedy(p.code))) },
  ];
  /** A code of no pair and no topic (the environment's, one that went away) selects nothing. */
  const selectable = p => !p.gone && (p.pairs > 0 || p.topics.length > 0);
  const problemSelected = p => !p.gone && !!state.selection && state.selection.kind === 'problem' && state.selection.code === p.code;
  const problemClass = p => `${p.gone ? 'removed' : MARK_CLASS[p.mark]} ${selectable(p) ? 'selectable' : ''} ${problemSelected(p) ? 'selected' : ''} ${!p.gone && state.freshProblems && state.freshProblems.has(p.code) ? 'fresh' : ''}`;
  const selectProblem = p => { if (selectable(p)) select({ kind: 'problem', code: p.code, ids: p.ids }); };

  function renderProblems(report) {
    d3.select('#problems-note').text(problemsNote(report));
    const hidden = report.problems.filter(p => !listed(p)).length;
    d3.select('#problems-empty').attr('hidden', report.rows.length ? true : null)
      .text(hidden ? `No problem to list; ${plural(hidden, 'code')} not shown (see the checkboxes above).` : 'No problem in view.');
    const body = d3.select('#problems-body');
    const focused = document.activeElement && body.node().contains(document.activeElement) ? document.activeElement : null;
    d3.select('#problems-head').selectAll('th').data(PROBLEM_COLUMNS).join('th').attr('scope', 'col')
      .text(d => (d.key === 'severity' && report.legacy ? 'Found as' : d.label));
    const tr = body.selectAll('tr').data(report.rows, d => `${d.gone ? '-' : ''}${d.code}`);
    tr.exit().remove();
    const all = tr.enter().append('tr').merge(tr)
      .attr('class', problemClass)
      .attr('tabindex', 0)
      .attr('data-code', d => d.code)
      .attr('aria-selected', d => (selectable(d) ? String(problemSelected(d)) : null))
      .attr('aria-disabled', d => (selectable(d) ? null : 'true'))
      .on('click', (ev, d) => selectProblem(d))
      .on('keydown', (ev, d) => {
        if (ev.altKey || ev.ctrlKey || ev.metaKey) return;
        if (ev.key === 'Enter' || ev.key === ' ') selectProblem(d);
        else if (ev.key === 'ArrowDown' || ev.key === 'ArrowUp') {
          const next = ev.key === 'ArrowDown' ? ev.currentTarget.nextElementSibling : ev.currentTarget.previousElementSibling;
          if (next) next.focus();
        } else return;
        ev.preventDefault();
      });
    all.order();
    all.selectAll('td').data(d => PROBLEM_COLUMNS.map(c => ({ c, d }))).join('td')
      .attr('class', ({ c }) => `c-${c.key}`).html(({ c, d }) => c.html(d));
    if (focused && focused.isConnected && document.activeElement !== focused) focused.focus();   // a row that moved
  }

  function problemPanel(p, scene) {
    const pairs = scene.pairs.filter(vp => p.ids.has(vp.id));
    const shown = pairs.slice(0, MAX_PANEL_PAIRS);
    const fix = remedy(p.code);
    panel.html(`<h2>${escapeHtml(p.code)}</h2><div><span class="level ${levelClass(p)}">${escapeHtml(levelOf(p))}</span> ${plural(p.pairs, 'pair')}, ${plural(p.topics.length, 'topic')} in view</div>
      <p class="muted">${escapeHtml(description(p.code))}</p>${fix ? `<p>fix: ${escapeHtml(fix)}</p>` : ''}
      ${pairs.length ? `<h3>Pairs</h3>${shown.map((vp, i) => `<button class="problem-pair" data-index="${i}">${badge(vp.pair)} <b>${escapeHtml(vp.topic.topic)}</b><br>${escapeHtml(vp.pair.writer_node || vp.writerNode)}@${escapeHtml(vp.pair.writer_host)} → ${escapeHtml(vp.pair.reader_node || vp.readerNode)}@${escapeHtml(vp.pair.reader_host)}</button>`).join('')}` +
        (pairs.length > shown.length ? `<div class="muted">${pairs.length - shown.length} more pairs: see the Table</div>` : '') :
        `<h3>Topics</h3>${p.topics.map(t => `<div>${escapeHtml(t)}</div>`).join('')}`}`);
    panel.selectAll('button.problem-pair').on('click', function () { select({ kind: 'pair', id: shown[Number(this.dataset.index)].id }); });
  }

  // ---------------------------------------------------------------- rendering: panel

  const panel = d3.select('#panel');

  function badge(pair) {
    const t = pair.transport;
    const cls = `badge transport ${pair.confidence === 'likely' ? 'likely' : ''}`;
    return `<span class="${cls}" style="background:${FILLS[t]}">${t}${pair.confidence === 'likely' ? '?' : ''}</span>` +
      ((pair.warnings || []).length ? ` <span class="badge warn${warnErr([{ pair }]) ? ' warn-error' : ''}">!</span>` : '');
  }

  /** The change line of a pair card: "+ added", "~ changed: transport SHM → UDPv4", or ''. */
  function changeHtml(vp, marks) {
    const m = marks.get(keyId(pairKey(vp.topic, vp.pair)));
    if (!m) return '';
    if (m.mark === '+') return '<div class="change added"><span class="mark added">+</span> added</div>';
    const text = m.from ? changeText(m.from, {
      transport: vp.pair.transport, confidence: vp.pair.confidence, measured: (vp.pair.measured && vp.pair.measured.transports) || [],
      locator: vp.pair.locator, measured_locators: (vp.pair.measured && vp.pair.measured.locators) || [], warnings: vp.pair.warnings }) : '';
    return `<div class="change changed"><span class="mark changed">~</span> changed${text ? ': ' + escapeHtml(text) : ''}</div>`;
  }

  function ghostCard(g) {
    const k = g.key;
    const p = g.pair;
    return `<div class="pair"><div class="change removed"><span class="mark removed">-</span> removed</div>
      <div><b>${escapeHtml(k.topic)}</b>${g.topic ? ` <span class="muted">${escapeHtml(g.topic.type)}</span>` : ''}</div>
      ${p ? `<div style="margin:4px 0">${badge(p)} confidence ${p.confidence}</div>` : ''}
      <div>${escapeHtml(k.writer_node || 'guid:' + k.writer_guid)}${p ? '@' + escapeHtml(p.writer_host) : ''} → ${escapeHtml(k.reader_node || 'guid:' + k.reader_guid)}${p ? '@' + escapeHtml(p.reader_host) : ''}</div>
      ${p ? (simple() ? detailsHtml(`ghost|${g.id}`, codeList(p.reasons, false) + codeList(p.warnings, true)) : codeList(p.reasons, false) + codeList(p.warnings, true)) : '<div class="muted">as it was before: open the before document with "Compare with…" to see it</div>'}
    </div>`;
  }

  // the verdicts of the simple view (#299)
  const verdictOf = pair => pairVerdict(pair, state.doc);
  const edgeVerdict = e => pairsVerdict(e.pairs.map(vp => vp.pair), state.doc);
  const levelHtml = v => (v ? `<span class="level ${v.level || 'info'}">${escapeHtml(v.text)}</span>` : '');
  /** What the simple view folds of a card; renderPanel() keeps it open. */
  const detailsHtml = (id, html) => `<details class="more" data-key="${escapeHtml(id)}"><summary>Details</summary>${html}</details>`;

  const REASON_TITLES = globalThis.TRANSPORT_VIZ_REASON_TITLES || {};
  const VERDICT_WHY = globalThis.TRANSPORT_VIZ_VERDICT_WHY;
  const dash = '\u2014';

  /** The codes that are wrong with a pair: its warnings and the findings of its verdict, each once. */
  const warnCodes = p => [...new Set([...p.warnings, ...verdictOf(p).findings.map(f => f.code)])];

  /** The remedies of a pair's warnings and findings, once each: the How to fix card shows them (#436). */
  function fixCodes(p) {
    const rem = state.doc.reason_code_remedies || {};
    return warnCodes(p).filter(c => rem[c]);
  }

  /** The verdict of a pair as a card: its transport, the verdict in words, why in the document's own words. */
  function verdictCard(p) {
    const v = verdictOf(p);
    const ok = v.level === 'ok' || v.level === 'likely';
    const cls = ok ? 'ok' : v.level === 'error' ? 'error' : v.level === 'warning' ? 'warning' : 'info';
    const text = ok || !v.findings.length ? verdictText(v) : verdictText({ ...v, findings: [] });
    const why = VERDICT_WHY ? VERDICT_WHY.whyOf(p, v, state.doc.reason_code_descriptions || {}).text : '';
    return `<div class="vcard ${cls}"><div class="vhead">${badge(p)} ${levelHtml({ level: v.level, text })}</div>
      ${why ? `<div class="vwhy">${escapeHtml(why)}</div>` : ''}
      ${v.findings.map(f => `<div class="finding">${escapeHtml(f.sentence)}${f.sentence === f.code ? '' : ` <code>${escapeHtml(f.code)}</code>`}</div>`).join('')}
      ${v.notes.map(code => `<div class="finding muted">note: ${escapeHtml(codeSentence(code, state.doc))} <code>${escapeHtml(code)}</code></div>`).join('')}
      <div class="chips"><span class="chip2">confidence <b>${escapeHtml(v.level === 'likely' ? 'likely' : p.confidence)}</b></span>${v.level === 'likely' ? ' <span class="muted">(likely, not certain)</span>' : ''}</div></div>`;
  }

  /** The How to fix card: the remedies of the warnings, and nothing for a pair without one. */
  function fixCard(p) {
    const rem = state.doc.reason_code_remedies || {};
    const codes = fixCodes(p);
    if (!codes.length) return '';
    return `<div class="fixcard"><h3>How to fix</h3>${codes.map(c => `<div class="fixline">${escapeHtml(rem[c])}</div>`).join('')}</div>`;
  }

  /** The six cells of the Measured grid; a value that was not measured is a dash. */
  function measuredGrid(p) {
    const m = p.measured;
    const has = m && m.available;
    const cell = (k, v, sub, title) => `<div class="kv"><div class="k">${k}</div><div class="v"${title ? ` title="${escapeHtml(title)}"` : ''}>${v ? escapeHtml(v) : dash}</div>${sub ? `<div class="s">${escapeHtml(sub)}</div>` : ''}</div>`;
    const lat = m && m.latency_s && typeof m.latency_s.mean === 'number' ? m.latency_s : null;
    const rate = rateText(m);
    const loc = has && Array.isArray(m.locators) && m.locators.length ? m.locators[0] : null;
    const locMain = loc ? `${loc.kind} :${loc.port}${m.locators.length > 1 ? ` +${m.locators.length - 1}` : ''}` : has && m.transports && m.transports.length ? m.transports.join('+') : '';
    const note = has && !m.packets ? `<div class="muted mnote">${escapeHtml(measuredText(m, p.reasons))}</div>` : '';
    return `<h3>Measured</h3><div class="measured">${
      cell('Latency', lat ? humanSeconds(lat.mean) : '', lat ? `max ${humanSeconds(lat.max)}` : '') +
      cell('Rate', rate ? `${rate} Hz` : '', '', rateTitle(m)) +
      cell('Lost', lossText(m)) +
      cell('Packets', has && m.packets ? String(m.packets) : '') +
      cell('Data', has && typeof m.bytes === 'number' && m.packets ? humanBytes(m.bytes, 'B') : '') +
      cell('Locator', locMain, loc && loc.address ? loc.address : '')}</div>${note}`;
  }

  /** The RTPS counters of a pair's reader, one line (Detailed only). */
  function rtpsLine(p) {
    const r = p.measured && p.measured.reliability;
    return r ? `<div class="rtps">${['heartbeats', 'acknacks', 'gaps', 'nackfrags'].map(k => `${k} <b>${r[k]}</b>`).join(' ')}${typeof r.resent_datas === 'number' ? ` resent <b>${r.resent_datas}</b>` : ''}</div>` : '';
  }

  /** One reason or warning as a folded row: its one-line title and code, the description and a tip below. */
  function reasonRow(vp, c, warn, fixed) {
    const doc = state.doc;
    const title = REASON_TITLES[c] || codeSentence(c, doc) || c;
    const tip = !warn && !fixed.has(c) && (doc.reason_code_remedies || {})[c];
    const open = warn && !simple();
    return `<details class="reason${warn ? ' warn' : ''}" data-key="reason|${escapeHtml(state.detail)}|${escapeHtml(vp.id)}|${escapeHtml(c)}"${open ? ' open' : ''}>
      <summary><span class="dot"></span><span class="rt"><span class="ttl">${escapeHtml(title)}</span><span class="code${warn ? ' warn' : ''}"><b>${escapeHtml(c)}</b></span></span>${tip ? '<span class="tag">tip</span>' : ''}</summary>
      <div class="rb">${escapeHtml((doc.reason_code_descriptions || {})[c] || '')}${tip ? `<div class="tipline"><span class="tag">tip</span> ${escapeHtml(tip)}</div>` : ''}</div></details>`;
  }

  function codeList(codes, warn) {
    return codeListHtml(codes, state.doc.reason_code_descriptions, state.doc.reason_code_remedies, warn);
  }

  /** `selected` is the pair's chosen locator (reader side only); it is marked in the list. */
  function locators(ep, selected) {
    const fmt = l => `${l.kind}${l.address ? ' ' + l.address : ''}:${l.port}`;
    const isSel = l => selected && l.kind === selected.kind && l.address === selected.address && l.port === selected.port;
    const mark = l => fmt(l) + (isSel(l) ? ' (selected)' : '');
    return escapeHtml([...ep.unicast_locators.map(mark), ...ep.multicast_locators.map(l => mark(l) + ' (multicast)')].join(', ')) || '—';
  }

  /** Non-default request/offer policies (deadline, liveliness, ownership, partitions). */
  function qosExtras(q) {
    const parts = [];
    if (typeof q.deadline_s === 'number') parts.push(`deadline ${q.deadline_s} s`);
    if (q.liveliness && q.liveliness !== 'AUTOMATIC') parts.push(`liveliness ${q.liveliness}`);
    if (typeof q.liveliness_lease_s === 'number') parts.push(`lease ${q.liveliness_lease_s} s`);
    if (q.ownership && q.ownership !== 'SHARED') parts.push(`ownership ${q.ownership}`);
    if (q.partitions && q.partitions.length) parts.push(`partitions [${q.partitions.join(', ')}]`);
    return parts.length ? ', ' + escapeHtml(parts.join(', ')) : '';
  }

  function endpointDetails(label, ep, selected) {
    return `<dl>
      <dt>node</dt><dd>${escapeHtml(ep.node || '(non-ROS participant)')}</dd>
      <dt>host</dt><dd>${escapeHtml(ep.host)}${ep.process ? ` (pid ${escapeHtml(ep.process)})` : ''}</dd>
      <dt>guid</dt><dd><code>${escapeHtml(ep.guid)}</code></dd>
      <dt>locators</dt><dd>${locators(ep, selected)}</dd>
      ${datasharingText(ep, label === 'Writer') ? `<dt>data-sharing</dt><dd>${escapeHtml(datasharingText(ep, label === 'Writer'))}</dd>` : ''}
      ${participantShmText(state.doc, ep.participant_guid_prefix) ? `<dt>shm</dt><dd>${escapeHtml(participantShmText(state.doc, ep.participant_guid_prefix))}</dd>` : ''}
      ${typeHashText(ep) ? `<dt>type hash</dt><dd title="${escapeHtml(typeHashText(ep).full)}"><code>${escapeHtml(typeHashText(ep).short)}…</code></dd>` : ''}
      ${unboundedText(ep) ? `<dt>unbounded</dt><dd>${escapeHtml(unboundedText(ep))}</dd>` : ''}
      <dt>qos</dt><dd>${escapeHtml(ep.qos.reliability)}, ${escapeHtml(ep.qos.durability)}, data-sharing ${escapeHtml(ep.qos.data_sharing)}${ep.qos.data_sharing_domain_ids && ep.qos.data_sharing_domain_ids.length ? ` [${ep.qos.data_sharing_domain_ids.join(', ')}]` : ''}${qosExtras(ep.qos)}</dd>
    </dl>`;
  }

  /** The words of a measured end (#309): what the measurement did to the prediction. */
  const MEASURED_ENDS = { confirmed: 'confirmed:', replaced: 'replaced by', unchanged: 'prediction kept:' };

  /**
   * Why the pair has its transport: the steps of the rules it went through (#257), and with
   * statistics those of the measured table below them (#309).
   */
  function pathHtml(vp) {
    const p = vp.pair;
    const warns = new Set(p.warnings);
    const codes = found => found.map(c => `<span class="pcode ${warns.has(c) ? 'warn' : ''}"><b>${warns.has(c) ? '!' : ''}${escapeHtml(c)}</b><span class="desc">${escapeHtml((state.doc.reason_code_descriptions || {})[c] || '')}</span></span>`).join('');
    const path = decisionPath(state.doc, p);
    if (!path) {
      return `<div class="muted path-none">${state.doc.decision_rules ? 'No decision path: this viewer cannot read the decision rules of this document (a later version, or malformed).' :
        'No decision path: this document does not carry the decision rules; an earlier version wrote it or the document it was made from.'}</div>`;
    }
    const open = new Set([...panel.node().querySelectorAll('.path details[open], .path-measured details[open]')].map(d => d.dataset.step));
    const facts = (step, key) => {
      const rows = (Array.isArray(step.facts) ? step.facts : []).flatMap(f => pathFacts(f, vp, state.doc));
      return rows.length ? `<details data-step="${escapeHtml(key)}"${open.has(key) ? ' open' : ''}><summary>${key.startsWith('measured:') ? 'what was announced and measured' : 'what the endpoints announce'}</summary><dl>${rows.map(([k, v]) => `<dt>${escapeHtml(k)}</dt><dd>${escapeHtml(v)}</dd>`).join('')}</dl></details>` : '';
    };
    const others = (step, taken) => (Array.isArray(step.outcomes) ? step.outcomes : []).filter(o => o && o !== taken).map(o => o.label);
    const chip = transport => `<span class="badge transport" style="background:${FILLS[transport] || FILLS.NONE}">${escapeHtml(transport)}</span>`;
    // one table and its walk as a list; `prefix` keeps the open fact lists of the two apart
    const listOf = (table, walked, prefix, endHtml) => {
      const items = [];
      let skipped = [];
      const flush = () => {
        if (skipped.length) items.push(`<li class="skipped">${walked.unknown ? 'not reached or not known' : 'not asked on this path'}: ${escapeHtml(skipped.join(' · '))}</li>`);
        skipped = [];
      };
      for (const step of table.steps.filter(Boolean)) {
        const a = walked.asked.find(x => x.step === step);
        if (a) {
          flush();
          const rest = others(step, a.outcome);
          const silent = !(a.outcome.codes || []).length;
          items.push(`<li class="taken"><div>${escapeHtml(step.question)}</div><div><b>${escapeHtml(a.outcome.label)}</b>${silent ? ' <span class="muted">(no code says otherwise)</span>' : ''}</div>
            ${codes(a.codes)}${rest.length ? `<div class="muted">other answers: ${escapeHtml(rest.join(' · '))}</div>` : ''}${facts(step, prefix + step.id)}</li>`);
        } else if (step === walked.unknown) {
          flush();
          items.push(`<li class="unknown"><div>${escapeHtml(step.question)}</div><div><b>? cannot be told from this document</b></div>
            <div class="muted">answers: ${escapeHtml(others(step, null).join(' · '))}</div>${facts(step, prefix + step.id)}</li>`);
        } else {
          skipped.push(step.question);
        }
      }
      flush();
      if (walked.unknown && (walked.asked.some(a => a.step === walked.unknown) || !table.steps.includes(walked.unknown))) {
        items.push('<li class="unknown"><b>? cannot be told from this document</b></li>');   // no such step, or a circle
      }
      if (walked.end) items.push(`<li class="end">${endHtml(walked.end)}${codes(walked.endCodes)}</li>`);
      return items.join('');
    };
    const predicted = `<h3>Decision path</h3><ol class="path" aria-label="Decision path">${listOf(state.doc.decision_rules, path, '', end => `<b>predicted:</b> ${chip(end)}`)}</ol>`;
    const reports = path.end && path.end !== p.transport ? `; the document reports ${escapeHtml(p.transport)}` : '';
    const stats = state.doc.stats && state.doc.stats.enabled === true;
    const judged = stats ? measuredPath(state.doc, p) : null;
    if (!stats) {
      const rest = path.rest.length ? `<h3>Other codes</h3>${codes(path.rest)}` : '';
      return `${predicted}<div class="muted path-unmeasured">Not measured${reports}</div>${rest}`;
    }
    if (!judged) {   // statistics, but from a binary without the measured table (#257)
      const measured = p.measured && p.measured.available ? `measured ${measuredText(p.measured, p.reasons)}` : 'not measured';
      return `${predicted}
        <h3>Measured and other codes</h3><div>${escapeHtml(measured)}${reports}</div>${codes(path.rest)}`;
    }
    const measuredEnd = end => `<b>${escapeHtml(Object.hasOwn(MEASURED_ENDS, end) ? MEASURED_ENDS[end] : `${end}:`)}</b> ${chip(p.transport)}`;
    const kept = judged.end !== 'replaced' && reports ? `<div class="muted">the predicted path ends at ${escapeHtml(path.end)}${reports}</div>` : '';
    const neither = path.rest.filter(c => judged.rest.includes(c));
    return `${predicted}
      <h3>Measured</h3><ol class="path-measured" aria-label="Measured path">${listOf(state.doc.decision_rules.measured, judged, 'measured:', measuredEnd)}</ol>${kept}
      ${neither.length ? `<h3>Other codes</h3>${codes(neither)}` : ''}`;
  }

  function pairCard(vp, selected, marks) {
    const p = vp.pair;
    const names = `${escapeHtml(p.writer_node || vp.writerNode)} → ${escapeHtml(p.reader_node || vp.readerNode)}`;
    const fixed = new Set(fixCodes(p));
    const bad = warnCodes(p);
    const rows = [...bad.map(c => reasonRow(vp, c, true, fixed)), ...p.reasons.filter(c => !bad.includes(c)).map(c => reasonRow(vp, c, false, fixed))].join('');
    const ep = (role, e, sel) => `<div class="ep"><div class="who"><span class="role">${role}</span><b>${escapeHtml(e.node || '(non-ROS participant)')}</b>${e.process ? ` <span class="muted">pid ${escapeHtml(e.process)}</span>` : ''}</div>${simple() ? '' : endpointDetails(role, e, sel)}</div>`;
    const head = selected ?
      `<div class="ph"><div class="title">${names}</div><div class="sub"><code>${escapeHtml(vp.topic.topic)}</code> · ${escapeHtml(vp.topic.type)}</div></div>` :
      `<div><b>${escapeHtml(vp.topic.topic)}</b> <span class="muted">${escapeHtml(vp.topic.type)}</span></div><div class="muted">${escapeHtml(p.writer_node || vp.writerNode)}@${escapeHtml(p.writer_host)} → ${escapeHtml(p.reader_node || vp.readerNode)}@${escapeHtml(p.reader_host)}</div>`;
    return `<div class="pair ${selected ? 'selected' : ''}">
      ${marks ? changeHtml(vp, marks) : ''}
      ${head}
      ${verdictCard(p)}${fixCard(p)}
      ${replaying() ? replayCharts(identOf(vp), selected) : ''}
      ${measuredGrid(p)}${simple() ? '' : rtpsLine(p)}
      <h3>Why ${escapeHtml(p.transport)}</h3>${rows}${!simple() && selected ? pathHtml(vp) : ''}
      <h3>Endpoints</h3>${ep('Writer', vp.writer)}${ep('Reader', vp.reader, p.locator)}
      ${simple() ? '<button class="link show-all">Show everything (Detailed)</button>' : ''}
    </div>`;
  }

  /** The bytes/s of an arrow, while the widths show them (#255). */
  function trafficRow(t) {
    if (!t) return '';
    if (t.bytesPerS === null) return `<div class="traffic">bytes/s not measured: ${escapeHtml(t.why)}</div>`;
    const part = t.measured < t.pairs ? ` (${t.pairs - t.measured} of ${plural(t.pairs, 'pair')} not measured)` : '';
    return `<div class="traffic">${escapeHtml(humanBytes(t.bytesPerS, 'B/s') + part)}</div>
      <div class="muted">${escapeHtml(widthUnit())}, shared by all arrows between these processes${t.multicast ? '; it includes a multicast locator: sent once on the wire, counted in full on every arrow and bundle that reaches a reader of the group, so the widths can add up to more than the wire traffic' : ''}</div>`;
  }

  /** The panel keeps the open details of its cards, and the focus on one, when it is drawn again. */
  function renderPanel(scene) {
    const was = new Map([...panel.node().querySelectorAll('details.more, details.reason')].map(d => [d.dataset.key, d.open]));
    const at = document.activeElement && document.activeElement.closest('#panel details');
    const focused = at && { ...at.dataset };
    drawPanel(scene);
    if (state.selection) {
      const x = document.createElement('button');
      x.type = 'button'; x.className = 'close'; x.textContent = '\u00d7';
      x.title = 'Close (clear the selection)'; x.setAttribute('aria-label', 'Close the details');
      x.addEventListener('click', () => select(null));
      panel.node().appendChild(x);
    }
    for (const d of panel.node().querySelectorAll('details.more, details.reason')) if (was.has(d.dataset.key)) d.open = was.get(d.dataset.key);
    for (const b of panel.node().querySelectorAll('.show-all')) b.addEventListener('click', () => document.querySelector('#detail [data-detail=detailed]').click());
    if (!focused || (document.activeElement && document.activeElement !== document.body)) return;
    const back = [...panel.node().querySelectorAll('details')].find(d => d.dataset.step === focused.step && d.dataset.key === focused.key);
    if (back) back.querySelector('summary').focus({ preventScroll: true });
  }

  function drawPanel(scene) {
    const sel = state.selection;
    const model = state.model;
    if (!sel) { panel.html('<div class="panel-empty">Click a node, an edge, a table row or a problem for details.</div>'); return; }
    if (sel.kind === 'problem') {
      const p = scene.problems.problems.find(x => x.code === sel.code);
      if (!p || !selectable(p)) { select(null); return; }
      problemPanel(p, scene);
    } else if (sel.kind === 'edge') {
      const e = edgesOf(scene).find(x => x.id === sel.id) ||
        (sel.id.startsWith('frame|') || sel.id.startsWith('junction|') ? drawnOf(scene).find(x => x.id === sel.id) : null);
      if (!e) { select(null); return; }
      if (e.client) {
        const server = model.nodes.get(e.target);
        panel.html(`<h2>${escapeHtml(e.source)} → ${escapeHtml(server ? server.name : e.target)}</h2><div>client of this Discovery Server</div>${discoveryCard(model.nodes.get(e.source))}`);
        return;
      }
      // a spoke of a topic junction (#504): the topic and the node, the direction as the arrow
      const nodeName = id => (model.nodes.get(id) || { name: id }).name;
      const ends = e.junction
        ? (e.dir === 'out' ? [nodeName(e.source), e.target.slice(9)] : [e.source.slice(9), nodeName(e.target)])
        : [e.names ? e.names[0] : e.source, e.names ? e.names[1] : e.target];
      panel.html(`<h2 class="pairtitle">${escapeHtml(ends[0])} → ${escapeHtml(ends[1])}</h2><div>${e.pairs.length} pair(s), ${e.transport}${e.confidence === 'likely' ? ' (likely)' : ''}${simple() && e.pairs.length > 1 ? ` · ${levelHtml(edgeVerdict(e))}` : ''}</div>${trafficRow(e.traffic)}` +
        e.pairs.map(vp => pairCard(vp, false, scene.marks)).join(''));
    } else if (sel.kind === 'junction') {
      // the pairs of all spokes of the topic junction, each pair once (#504)
      const spokes = drawnOf(scene).filter(e => e.junction && (e.source === sel.id || e.target === sel.id));
      if (!spokes.length) { select(null); return; }
      const seen = new Set();
      const pairs = spokes.flatMap(e => e.pairs).filter(vp => !seen.has(vp.id) && seen.add(vp.id));
      const tr = [...new Set(spokes.map(e => e.transport))].join(', ');
      panel.html(`<h2 class="pairtitle topictitle">${escapeHtml(sel.id.slice(9))}</h2><div>${pairs.length} pair(s), ${tr}</div>` +
        pairs.map(vp => pairCard(vp, false, scene.marks)).join(''));
    } else if (sel.kind === 'cell') {
      const c = cellOf(scene, sel.id);
      if (!c) { select(null); return; }
      const nm = id => (model.nodes.get(id) || { name: id }).name;
      panel.html(`<h2 class="pairtitle">${escapeHtml(nm(c.s))} → ${escapeHtml(nm(c.t))}</h2><div>${c.pairs.length} pair(s), ${c.transport || 'no pair'}</div>` +
        c.pairs.map(vp => pairCard(vp, false, scene.marks)).join('') +
        edgesOf(scene).filter(e => e.ghost && c.edges.includes(e.id)).map(e => ghostCard(e.ghost)).join(''));
    } else if (sel.kind === 'ghost') {
      const g = scene.ghosts.find(x => x.id === sel.id);
      if (!g) { select(null); return; }
      panel.html(`<h2>${escapeHtml(g.key.writer_node || 'guid:' + g.key.writer_guid)} → ${escapeHtml(g.key.reader_node || 'guid:' + g.key.reader_guid)}</h2>${ghostCard(g)}`);
    } else if (sel.kind === 'pair') {
      const vp = model.pairs.find(x => x.id === sel.id);
      if (!vp && sel.ident && replaying()) {
        // the selected pair is not in this frame: its series still is
        panel.html(`<h2>Pair</h2><div class="pair selected"><div><b>${escapeHtml(sel.ident.slice(0, sel.ident.indexOf('|')))}</b></div>
          <div class="muted">not in this frame</div>${replayCharts(sel.ident, true)}</div>`);
        return;
      }
      if (!vp) { select(null); return; }
      panel.html(`<h2>Pair</h2>${pairCard(vp, true, scene.marks)}`);
    } else if (sel.kind === 'node') {
      const n = model.nodes.get(sel.id);
      if (!n) { select(null); return; }
      const list = (items) => items.length ? `<dl>${items.map(({ topic, ep }) => `<dt>${escapeHtml(topic.topic)}</dt><dd>${escapeHtml(topic.type)}${typeof ep.datasharing_history_bytes === 'number' ? ` · data-sharing history ${humanBytes(ep.datasharing_history_bytes, 'B')}` : ''}</dd>`).join('')}</dl>` : '<div class="muted">none</div>';
      if (n.server) {
        const clients = [...model.nodes.values()].filter(x => clientParticipants(x).some(p => `server ${p.discovery_server}` === n.id));
        panel.html(`<h2>${escapeHtml(n.name)}</h2><dl><dt>host</dt><dd>${escapeHtml(n.host)}</dd>${discoveryRows(n.server)}</dl>
          <h3>Clients (${clients.length})</h3>${clients.length ? `<ul>${clients.map(c => `<li>${escapeHtml(c.name)}</li>`).join('')}</ul>` : '<div class="muted">none attributed</div>'}`);
        return;
      }
      panel.html(`<h2>${escapeHtml(n.name)}</h2><dl><dt>host</dt><dd>${escapeHtml(n.host)}</dd>${n.process ? `<dt>pid</dt><dd>${escapeHtml(n.process)}</dd>` : ''}${processRows(n)}</dl>${discoveryCard(n)}
        <h3>Publishers (${n.pubs.length})</h3>${list(n.pubs)}
        <h3>Subscriptions (${n.subs.length})</h3>${list(n.subs)}
        ${n.unmatched.length ? `<h3>Unmatched topics (${n.unmatched.length})</h3>` + n.unmatched.map(u => `<div><b>${escapeHtml(u.topic.topic)}</b>${codeList(u.reasons, false)}</div>`).join('') : ''}`);
    }
  }

  /** The process and IPC namespace rows of a node card (#254); the pid row has the pid of one process. */
  function processRows(n) {
    const labels = n.processes.map(k => (n.processes.length > 1 ? `${state.model.processes.get(k).label} (${k})` : k));
    return (labels.length ? `<dt>${labels.length > 1 ? 'processes' : 'process'}</dt><dd>${escapeHtml(labels.join(', '))}</dd>` : '') +
      `<dt>IPC namespace</dt><dd>${escapeHtml(IPC_TEXT[n.ipc])}</dd>`;
  }

  /** The discovery rows of one `participants[]` entry (#86): what it announced, verbatim. */
  function discoveryRows(p) {
    const server = p.discovery_server ? state.model.nodes.get(`server ${p.discovery_server}`) : null;
    const traffic = participantTrafficText(p, state.doc);
    return `<dt>discovery</dt><dd>${escapeHtml(p.discovery_protocol || '(not announced)')}${p.vendor ? ` · ${escapeHtml(p.vendor)}` : ''}</dd>
      <dt>participant</dt><dd>${escapeHtml(p.guid_prefix)}${p.name ? ` · ${escapeHtml(p.name)}` : ''}</dd>
      ${(p.metatraffic_locators || []).length ? `<dt>metatraffic</dt><dd>${escapeHtml(p.metatraffic_locators.map(locatorText).join(', '))}</dd>` : ''}
      ${(p.metatraffic_multicast_locators || []).length ? `<dt>metatraffic multicast</dt><dd>${escapeHtml(p.metatraffic_multicast_locators.map(locatorText).join(', '))}</dd>` : ''}
      ${p.endpoints ? `<dt>endpoints</dt><dd>${escapeHtml(`${p.endpoints.writers} writers, ${p.endpoints.readers} readers`)}</dd>` : ''}
      ${traffic ? `<dt>metatraffic sent</dt><dd>${escapeHtml(traffic)}</dd>` : ''}
      ${p.discovery_server ? `<dt>server</dt><dd>${escapeHtml(server ? server.name : p.discovery_server)}</dd>` : ''}`;
  }

  /** The discovery section of a node card: its client participants, or else the participants a document has the load of (#253). */
  function discoveryCard(n) {
    const clients = n ? clientParticipants(n) : [];
    if (clients.length) return `<h3>Discovery Server client</h3><dl>${clients.map(discoveryRows).join('')}</dl>`;
    const known = n ? (n.participants || []).filter(p => p.endpoints) : [];
    return known.length ? `<h3>Discovery</h3><dl>${known.map(discoveryRows).join('')}</dl>` : '';
  }

  // ---------------------------------------------------------------- toolbar, legend, loading

  /** What the arrow widths are (#255). A live frame's observation goes on from the start of the watch. */
  function widthUnit() {
    const n = state.doc.observation_seconds;
    const s = typeof n === 'number' ? `${n.toFixed(1)} s` : 'the observation';
    return `RTPS bytes/s between the two participants, mean over ${s}${state.live ? ' since the watch started' : ''}`;
  }

  function widthLegend() {
    const item = (w, cls, text) => `<span class="item"><span class="sw width ${cls}" style="border-top-width:${w}px"></span>${escapeHtml(text)}</span>`;
    return item(edgeWidth(1e4), '', '10 kB/s') + item(edgeWidth(1e6), '', '1 MB/s') + item(edgeWidth(1e8), '', '100 MB/s') +
      item(2.5, 'nomeasure', 'not measured') + `<span class="unit">${escapeHtml(widthUnit())}</span>`;
  }

  /** The legend of the boxes the document has (#254). */
  function boxLegend() {
    const nodes = state.model ? [...state.model.nodes.values()] : [];
    const item = (cls, text) => `<span class="item"><span class="sw box ${cls}"></span>${escapeHtml(text)}</span>`;
    // only a process of several nodes is drawn as a frame (#442)
    const counts = new Map();
    for (const n of nodes) if (n.process_key) counts.set(n.process_key, (counts.get(n.process_key) || 0) + 1);
    return ([...counts.values()].some(c => c > 1) ? item('process', 'process') : '') +
      (nodes.some(n => n.ipc === 'tool') ? item('tool', "the tool's IPC namespace") : '');
  }

  /** The pairs the filters (and changes only) let through, whatever the transport boxes say. */
  function viewPairs() {
    return state.model ? visibleScene(state.model, { ...state.filter, transports: new Set(TRANSPORTS) }, state.changesOnly, currentDecorations()).pairs : [];
  }

  function renderToolbar() {
    const box = d3.select('#filter-transports');
    if (box.selectAll('label').empty()) {
      box.selectAll('label').data(TRANSPORTS).enter().append('label')
        .attr('class', 'chip').style('--chip', t => COLORS[t]).style('--chip-tx', t => TEXT_TONES[t] || COLORS[t])
        .html(t => `<input type="checkbox" checked><span class="name">${t}</span><span class="n">0</span>`)
        .select('input').on('change', function (ev, t) { this.checked ? state.filter.transports.add(t) : state.filter.transports.delete(t); render(); });
    }
    // how many pairs each transport has in the view (#566): the topic, node and internal filters count, the transport boxes themselves do not
    const perTransport = new Map();
    for (const vp of viewPairs()) perTransport.set(vp.pair.transport, (perTransport.get(vp.pair.transport) || 0) + 1);
    box.selectAll('label').select('.n').text(t => String(perTransport.get(t) || 0));
    d3.select('#legend').html(
      '<span class="item"><span class="sw" style="border-top-color:var(--c-none)"></span>certain</span>' +
      '<span class="item"><span class="sw dashed" style="border-top-color:var(--c-none)"></span>likely</span>' +
      '<span class="item"><span class="sw warn"></span>warning</span>' +
      '<span class="item"><span class="sw warn-error"></span>error</span>' +
      (simple() && boxLegend() ? `<span class="fold">${boxLegend()}</span>` : boxLegend()) +
      (state.changes || state.hold ? '<span class="item"><span class="sw added"></span>+ added</span><span class="item"><span class="sw changed"></span>~ changed</span><span class="item"><span class="sw removed"></span>- removed</span>' : ''));
    const stats = hasStats(state.doc);
    d3.select('#legend-width').attr('hidden', widthOn() ? null : true).html(widthOn() ? widthLegend() : '');
    d3.select('#width-bytes').property('checked', widthOn()).property('disabled', !stats);
    d3.select('#width-label').classed('disabled', !stats)
      .attr('title', stats ? 'Draw each arrow as wide as the RTPS bytes/s measured on it' : 'The document has no statistics (transport_viz --stats)');
    const hasChanges = !!(state.changes || state.hold);
    d3.select('#changes-group').attr('hidden', hasChanges ? null : true);
    d3.select('#changes-summary').text(state.hold ? changesSummary(state.changes) : changesSummary(state.changes));
    d3.select('#diff-key-label').attr('hidden', state.before ? null : true);
    d3.select('#diff-key').property('value', state.key);
    d3.select('#filter-changes').property('checked', state.changesOnly);
    // the simple view never folds a control that is not at its default (#299)
    d3.select('#node-label').classed('kept', state.filter.node !== '');
    d3.select('#filter-transports').classed('kept', TRANSPORTS.some(t => !state.filter.transports.has(t)));
    d3.select('#width-group').classed('kept', widthOn());
    d3.select('#table-tools').classed('kept', state.collapsed.size > 0);
    const asSet = (set, values) => set.size === values.length && values.every(v => set.has(v));
    d3.select('#problems-tools').classed('kept', !asSet(state.severities, ['error', 'warning']) || !asSet(state.kinds, ['warning']));
    d3.select('#more').attr('aria-expanded', String(state.more));
    d3.selectAll('#detail button').attr('aria-checked', function () { return String(this.dataset.detail === state.detail); })
      .attr('tabindex', function () { return this.dataset.detail === state.detail ? '0' : '-1'; });
    document.body.dataset.detail = state.detail;
    document.body.toggleAttribute('data-more', state.more);
  }

  document.getElementById('status').addEventListener('toggle', ev => {
    if (ev.target.open !== state.statusWant) state.statusUser = ev.target.open;
  });

  // the empty state (no ?src, ?sample or ?live, or a load that failed) and the SAMPLE chip (#566)
  let emptyWanted = false, sampleRequested = false, sampleActive = false;

  /** The active tab: the class, aria-selected and the roving tabindex move together (#566). */
  function syncTabs(view) {
    d3.selectAll('.tab').classed('active', function () { return this.dataset.view === view; })
      .attr('aria-selected', function () { return String(this.dataset.view === view); })
      .attr('tabindex', function () { return this.dataset.view === view ? '0' : '-1'; });
  }
  /** A summary for a screen reader, written only when it differs, so a live frame that changes nothing says nothing. */
  function announceMeta(text) {
    const el = document.getElementById('meta-live');
    if (el && el.textContent !== text) el.textContent = text;
  }

  function renderMeta() {
    const d = state.doc;
    if (!d) { d3.select('#meta').text('no document loaded'); announceMeta(''); document.getElementById('status').hidden = true; return; }
    const n = d.topics.reduce((a, t) => a + t.pairs.length, 0);
    const c = state.changes;
    const vs = c && c.before ? ` · vs ${c.before.observed_at}${c.before.domain !== d.domain ? ` (domain ${c.before.domain})` : ''} by ${c.key || 'guid'} key` : '';
    const stat = (html, cls) => `<span class="stat${cls ? ' ' + cls : ''}">${html}</span>`;
    const shown = viewPairs();
    const ofTotal = (k, total, noun) => (k < total ? `${k} of ${total} ${noun}` : `${total} ${noun}`);
    const topicsText = ofTotal(new Set(shown.map(vp => vp.topic)).size, d.topics.length, 'topics');
    const pairsText = ofTotal(shown.length, n, 'pairs');
    announceMeta(`${topicsText}, ${pairsText}`);
    d3.select('#meta').html(
      (sampleActive ? stat('SAMPLE', 'sample') : '') + stat(escapeHtml(`domain ${d.domain}`)) + stat(escapeHtml(d.observed_at)) +
      stat(escapeHtml(topicsText)) + stat(escapeHtml(pairsText)) +
      stat(statsText(d.stats, d.reason_code_descriptions, d.reason_code_remedies)) +
      (vs ? stat(escapeHtml(vs.replace(/^ · /, ''))) : ''));
    // in the simple view a line of the machine is there when it warns (the CLI's rule)
    const warned = s => !!(s && Array.isArray(s.warnings) && s.warnings.length);
    const warns = s => !simple() || warned(s);
    d3.select('#shm').html(!warns(d.shm) ? '' : shmText(d.shm, d.reason_code_descriptions, d.reason_code_remedies, d.host && d.host.profile));
    d3.select('#host').html(!warns(d.host) ? '' : hostText(d.host, d.reason_code_descriptions, d.reason_code_remedies));
    d3.select('#discovery').html(!warns(d.discovery_load) ? '' : discoveryHtml(d, d.reason_code_descriptions, d.reason_code_remedies));
    // the machine's lines fold into one chip; it is closed by default, also while one of them warns (the chip turns amber); the reader's choice is kept
    const anyWarn = warned(d.shm) || warned(d.host) || warned(d.discovery_load);
    const status = document.getElementById('status');
    status.classList.toggle('warn', anyWarn);
    status.hidden = !['shm', 'host', 'discovery'].some(i => document.getElementById(i).textContent);
    state.statusWant = state.statusUser !== undefined ? state.statusUser : false;
    status.open = state.statusWant;
    // the chip says the machine in one line when SHM is known, else what is in it
    const sh = d.shm;
    const staleN = sh && sh.available ? (sh.stale_segments || 0) + (sh.stale_ports || 0) : 0;
    const summary = document.getElementById('status-summary');
    summary.textContent = sh && sh.available && Number.isFinite(sh.total_bytes) ?
      `${sh.path} ${humanBytes(sh.used_bytes, 'B')} · ${staleN} stale` : 'SHM / Fast DDS';
    summary.classList.toggle('stale', staleN > 0);
  }

  let renders = 0;
  /** Counts renders and selection updates for the scale harness (scripts/scale_viewer.js waits on it). */
  function rendered() { document.body.dataset.render = String(++renders); }

  function render() {
    document.body.classList.toggle('empty', emptyWanted && !state.doc && !mg.doc);
    if (renderMergedChrome()) { rendered(); return; }
    renderMeta();
    renderToolbar();
    syncTabs(state.view);
    d3.select('#graph-view').attr('hidden', state.view === 'graph' ? null : true);
    d3.select('#table-view').attr('hidden', state.view === 'table' ? null : true);
    d3.select('#problems-view').attr('hidden', state.view === 'problems' ? null : true);
    d3.select('#problems-tools').attr('hidden', state.view === 'problems' && state.doc ? null : true);
    d3.select('#table-tools').attr('hidden', state.view === 'table' && state.doc ? null : true);
    if (!state.doc) { rendered(); return; }
    const scene = currentScene();
    state.scene = scene;
    followEdge(scene);
    scene.problems = currentProblems(scene);
    followProblem(scene);
    renderProblemsTab(scene.problems);
    renderProblemTools(scene.problems);
    if (state.view === 'graph') renderGraph(scene);
    else if (state.view === 'table') renderTable(scene);
    else renderProblems(scene.problems);
    renderPanel(scene);
    rendered();
  }

  /** The ids of the pairs of all spokes of the topic junction `id` (#504). */
  const junctionPairIds = (edges, id) => new Set(edges.filter(e => e.junction && (e.source === id || e.target === id)).flatMap(e => e.pairs.map(p => p.id)));
  /** A selected problem selects the pairs that carry its code in the document and view shown now. */
  function followProblem(scene) {
    const sel = state.selection;
    if (sel && sel.kind === 'junction') {   // the pairs of the topic as it is now (#504); gone: deselect
      const ids = junctionPairIds(drawnOf(scene), sel.id);
      if (!ids.size) { state.selection = null; return; }
      sel.ids = ids;
      return;
    }
    if (sel && sel.kind === 'cell') {   // the pairs of the cell as it is now (#510)
      const c = cellOf(scene, sel.id);
      sel.ids = new Set(c ? c.pairs.map(p => p.id) : []);
      return;
    }
    if (!sel || sel.kind !== 'problem') return;
    const p = scene.problems.problems.find(x => x.code === sel.code);
    sel.ids = p ? p.ids : new Set();
  }

  function isSelected(kind, id) { return state.selection && state.selection.kind === kind && state.selection.id === id; }

  function setCopyHover(edgeG, on) {
    root.selectAll('g.pilltop g.pillcopy, g.labeltop g.labelcopy').each(function () { if (this.__src === edgeG) this.classList.toggle('hover', on); });
  }
  /** A pill copy (layer `pilltop`) carries the classes of its spoke's edge group (selected, focus, warn, ...), so it dims with it. */
  function syncPillCopies() {
    root.selectAll('g.pilltop g.pillcopy, g.labeltop g.labelcopy').each(function () {
      this.setAttribute('class', `${this.classList.contains('labelcopy') ? 'labelcopy' : 'pillcopy'} ${(this.__src.getAttribute('class') || '').replace(/^edge\s*/, '')}`);
      if (this.__src.matches(':hover')) this.classList.add('hover');   // the pointer stays on the spoke across a redraw
    });
  }
  /** The classes of the graph for the selection: `selected`, `focus`, and `dim` on the root. */
  function applyFocus() {
    state.focus = focusOf();
    root.classed('dim', !!state.focus);
    outlineSelected(root.selectAll('g.edge').attr('class', edgeClass));
    syncPillCopies();
    root.selectAll('g.node').attr('class', nodeClass);
    root.selectAll('g.junction').attr('class', junctionClass);
    // the cells and the labels of a matrix follow the selection without a new render (#510)
    root.selectAll('g.matrix g.cell').attr('class', cellClass);
    root.selectAll('g.matrix text.rowl').classed('hl', nodeHl);
    root.selectAll('g.matrix text.coll').classed('hl', nodeHl);
  }

  /** The edges drawn now: the bundles of a summarised dense process included (#499). */
  function drawnOf(scene) {
    return junctionEdges(drawnEdges(edgesOf(scene), scene.model, foldsOf(scene, matrixKeys(scene)),
      { expanded: expandedOf(scene), selection: state.selection, all: false, doc: widthOn() ? state.doc : null, matrix: matrixKeys(scene) }),
      { marks: scene.marks, doc: widthOn() ? state.doc : null, warnDoc: state.doc });
  }
  /** The ids of the edges drawn now, to tell whether a selection changes them (#499). */
  function drawnIds() { return drawnOf(state.scene).map(e => e.id).join('\n'); }

  /** A selection change touches only the `selected` classes and the panel, not the graph (#136). */
  function select(sel) {
    const before = state.scene ? drawnIds() : null;
    state.selection = sel;
    if (!state.scene) { render(); return; }
    // a selection inside a summarised process draws its inside arrows (#499): draw again
    if (state.view === 'graph' && drawnIds() !== before) { render(); return; }
    applyFocus();
    d3.select('#pairs-body').selectAll('tr').attr('class', rowClass).attr('aria-selected', pairSelected);
    d3.select('#problems-body').selectAll('tr').attr('class', problemClass)
      .attr('aria-selected', d => (selectable(d) ? String(problemSelected(d)) : null));
    renderPanel(state.scene);
    revealSelectedRows();
    rendered();
  }

  /** Below 900px a selection shrinks the view and moves it up: keep the selected row visible once the layout settles. */
  function revealSelectedRows() {
    if (!window.matchMedia('(max-width: 899px)').matches) return;
    requestAnimationFrame(() => {
      for (const row of document.querySelectorAll('#pairs-body tr[aria-selected="true"], #problems-body tr[aria-selected="true"]')) {
        if (row.getClientRects().length) row.scrollIntoView({ block: 'nearest', inline: 'nearest' });
      }
    });
  }

  function isDocument(doc) { return doc && doc.schema_version === 1 && Array.isArray(doc.topics); }

  /**
   * Show `doc`. opts.before: compare against that document here (Compare with…, ?diff=);
   * opts.live: a frame of the live stream, whose own `changes` are held for a few frames;
   * opts.reselect(selection, oldModel, model): the selection in `doc` (a replayed frame).
   * Otherwise a `changes` object inside the document (a `transport_viz diff --json` file)
   * is shown as it is.
   */
  function setDocument(doc, sourceName, keepSelection, opts = {}) {
    const accepted = MERGED.isMerged(doc) || isDocument(doc);   // a refused file leaves the sample (and its chip) as it was
    if (accepted) {
      sampleActive = sampleRequested; sampleRequested = false;
      document.getElementById('load-error').hidden = true;
    }
    if (MERGED.isMerged(doc)) { showMerged(doc, sourceName, opts); return; }
    if (!opts.fromMerged) {   // a single-host document replaces the merged one
      mg.doc = null; mg.host = null; mg.sel = null;
      if (state.view === 'merged') state.view = 'graph';
    }
    if (!isDocument(doc)) {
      alert(`Not a transport_viz --json document (schema_version 1): ${sourceName}`);
      return;
    }
    normalizeDocument(doc);
    if (opts.before) normalizeDocument(opts.before);
    const problemsBefore = opts.live ? state.previousLive : opts.before || null;
    if (!problemsBefore) state.problemMarks = opts.live && state.problemMarks ? holdProblems(state.problemMarks, null, doc, HOLD_FRAMES) : null;
    else if (opts.live) state.problemMarks = holdProblems(state.problemMarks, problemsBefore, doc, HOLD_FRAMES);
    else state.problemMarks = diffProblems(problemsBefore, doc);
    state.problemsIncomparable = !!problemsBefore && diffProblems(problemsBefore, doc) === null;
    const newest = !!opts.live && !!opts.fresh && !!state.previousLive;   // a frame followed as it arrived, after another
    state.fresh = newest && doc.changes ? decorations(doc.changes, null).marks : null;
    state.freshProblems = newest && state.problemMarks && state.problemMarks.added.size ? new Set([...state.problemMarks.added].filter(([, m]) => m.ttl === HOLD_FRAMES).map(([c]) => c)) : null;
    state.newDoc = true;
    state.flashOk = newest;
    if (opts.live) {
      state.hold = holdChanges(state.hold, doc.changes || null, state.previousLive, HOLD_FRAMES);
      state.previousLive = doc;
      state.changes = doc.changes || null;
      state.before = null;
    } else if (opts.before) {
      state.hold = null;
      state.before = opts.before;
      state.changes = diffDocuments(opts.before, doc, state.key);
    } else {
      state.hold = null;
      state.before = null;
      state.changes = doc.changes && Array.isArray(doc.changes.added_pairs) ? doc.changes : null;
    }
    if (!state.changes && !state.hold) state.changesOnly = false;
    const oldModel = state.model;
    if (!oldModel || (!keepSelection && !opts.live)) state.fitPending = true;   // a new document, not a frame of one
    state.doc = doc;
    state.live = !!opts.live || replay.live;
    state.model = buildModel(doc);
    if (!keepSelection) state.selection = null;   // live updates keep the selection; render() drops it if gone
    else if (opts.reselect && state.selection) state.selection = opts.reselect(state.selection, oldModel, state.model);
    render();
    document.title = `transport_viz viewer – ${sourceName}`;
  }


  // ---------------------------------------------------------------- merged multi-host document (merged.js)

  const MERGED = globalThis.TRANSPORT_VIZ_MERGED;
  /** The merged document shown, the host whose own document is shown instead (null: the Merged tab), the selected row. */
  const mg = { doc: null, name: '', host: null, sel: null };

  const MERGED_COLUMNS = [
    { key: 'topic', label: 'Topic', get: r => r.topic },
    { key: 'writer', label: 'Writer', get: r => r.writerNode || r.writer },
    { key: 'writerOwner', label: 'Writer owner', get: r => r.writerOwner },
    { key: 'reader', label: 'Reader', get: r => r.readerNode || r.reader },
    { key: 'readerOwner', label: 'Reader owner', get: r => r.readerOwner },
    { key: 'transport', label: 'Transport', get: r => r.transport },
    { key: 'seenBy', label: 'Seen by', get: r => r.seenBy.join(', ') },
    { key: 'flags', label: 'Flags', get: r => r.flags },
  ];

  /** A merged document arrives (file, ?src=, ?live=merged); live frames keep the host and the selection. */
  function showMerged(doc, sourceName, opts = {}) {
    if (!opts.live) stopReplay();
    const first = !mg.doc;
    mg.doc = doc; mg.name = sourceName;
    if (!opts.live || first) { mg.host = null; mg.sel = null; state.view = 'merged'; }
    document.title = `transport_viz viewer – ${sourceName}`;
    if (mg.host !== null) {
      const hd = MERGED.hostDocument(doc, mg.host);
      if (hd) { setDocument(hd, `${sourceName} / ${mg.host}`, true, { fromMerged: true }); return; }
      mg.host = null; state.view = 'merged';
    }
    render();
  }

  function showMergedTable() {
    if (!mg.doc) return;
    mg.host = null; state.view = 'merged'; render();
  }

  function showHost(id) {
    if (!mg.doc) return;
    if (mg.host === id) { showMergedTable(); return; }   // the chip again goes back
    const hd = MERGED.hostDocument(mg.doc, id);
    if (!hd) return;
    mg.host = id;
    if (state.view === 'merged') state.view = 'graph';
    setDocument(hd, `${mg.name} / ${id}`, false, { fromMerged: true });
  }

  const mergedText = (v, fallback = '') => (v === null || v === undefined || v === '' ? fallback : String(v));

  /** The hosts band and the Merged tab; true when the Merged table is what the page shows. */
  function renderMergedChrome() {
    const on = !!mg.doc;
    d3.select('#hosts').attr('hidden', on ? null : true);
    d3.select('#merged-tab').attr('hidden', on ? null : true);
    const table = on && state.view === 'merged' && mg.host === null;
    document.querySelector('.toolbar').hidden = table;
    d3.select('#merged-view').attr('hidden', table ? null : true);
    if (on) renderBand();
    if (!table) return false;
    syncTabs('merged');
    for (const id of ['graph-view', 'table-view', 'problems-view']) d3.select('#' + id).attr('hidden', true);
    d3.select('#table-tools').attr('hidden', true);
    d3.select('#problems-tools').attr('hidden', true);
    const rows = MERGED.mergedRows(mg.doc);
    announceMeta(`${mg.doc.hosts.length} hosts, ${rows.length} pairs`);
    d3.select('#meta').html([`${mg.doc.hosts.length} hosts`, `${rows.length} pairs`, `${rows.filter(r => r.warn).length} flagged`]
      .map(t => `<span class="stat">${escapeHtml(t)}</span>`).join(''));
    document.getElementById('status').hidden = true;
    document.getElementById('problems-summary').hidden = true;
    renderMergedTable(rows);
    renderMergedPanel(rows);
    return true;
  }

  function renderBand() {
    const band = MERGED.hostBand(mg.doc);
    const box = d3.select('#hosts');
    const hosts = box.selectAll('button.host').data(band.hosts, d => d.id).join('button').attr('type', 'button')
      .attr('class', d => `host chip state-${d.knownState ? d.state : 'unknown'}${mg.host === d.id ? ' active' : ''}`)
      .attr('data-host', d => d.id).attr('title', d => d.title).attr('aria-pressed', d => String(mg.host === d.id))
      .attr('disabled', d => (d.hasDocument ? null : true))
      .html(d => `<b>${escapeHtml(d.id)}</b><span class="state">${escapeHtml(d.state)}</span>${d.clock ? `<span class="clock">${escapeHtml(d.clock)}</span>` : ''}`)
      .on('click', (ev, d) => showHost(d.id));
    hosts.order();
    box.selectAll('span.hostwarn').data(band.warnings).join('span').attr('class', 'hostwarn chip')
      .attr('title', d => d.title).text(d => '⚠ ' + d.text);
  }

  function renderMergedTable(rows) {
    d3.select('#merged-head').selectAll('th').data(MERGED_COLUMNS).join('th').attr('scope', 'col').text(d => d.label);
    d3.select('#merged-empty').attr('hidden', rows.length ? true : null);
    const tr = d3.select('#merged-body').selectAll('tr').data(rows, d => d.index).join('tr')
      .attr('class', d => `${d.warn ? 'warn' : ''}${mg.sel === d.index ? ' selected' : ''}`.trim())
      .on('click', (ev, d) => { mg.sel = mg.sel === d.index ? null : d.index; render(); });
    tr.selectAll('td').data(d => MERGED_COLUMNS.map(c => ({ c, d }))).join('td')
      .attr('class', x => 'c-' + x.c.key)
      .html(x => {
        const v = x.c.get(x.d);
        if (x.c.key === 'flags') return v.map(f => `<span class="badge flag${MERGED.KNOWN_FLAGS.includes(f) ? '' : ' unknown'}">${escapeHtml(f)}</span>`).join(' ');
        const raw = x.c.key === 'writer' ? x.d.writer : x.c.key === 'reader' ? x.d.reader : null;
        return `<span${raw && v !== raw ? ` title="${escapeHtml(raw)}"` : ''}>${escapeHtml(mergedText(v))}</span>`;
      });
  }

  function mergedEndHtml(role, end, node) {
    const claimed = end.claimed_by.length ? end.claimed_by.join(', ') : '–';
    return `<div class="vcard"><h4>${escapeHtml(role)}</h4>
      <div>${escapeHtml(node || end.endpoint)}</div>
      <div class="muted"><code>${escapeHtml(end.endpoint)}</code></div>
      <div>owner: <b>${escapeHtml(mergedText(end.owner, '–'))}</b></div>
      <div>ownership: <b>${escapeHtml(mergedText(end.ownership, '–'))}</b></div>
      <div>claimed_by: <b>${escapeHtml(claimed)}</b></div></div>`;
  }

  function renderMergedPanel(rows) {
    const r = rows.find(x => x.index === mg.sel);
    if (!r) { panel.html('<div class="panel-empty">Click a row for what each host saw.</div>'); return; }
    const views = r.views.map(v => `<div class="vcard mview">
      <h4>${escapeHtml(v.host)}${v.authority ? ' <span class="badge">authority</span>' : ''}</h4>
      <div><span class="badge">${escapeHtml(mergedText(v.transport, '–'))}</span> ${v.confidence ? `<span class="muted">${escapeHtml(String(v.confidence))}</span>` : ''}</div>
      <div class="muted">${v.problem_codes.length ? escapeHtml(v.problem_codes.join(', ')) : 'no problems'}</div></div>`).join('');
    panel.html(`<h3>${escapeHtml(r.topic)}</h3>
      <div>${r.flags.map(f => `<span class="badge flag">${escapeHtml(f)}</span>`).join(' ')}</div>
      <div class="mviews">${views}</div>
      <div class="mviews">${mergedEndHtml('Writer', r.writerEnd, r.writerNode)}${mergedEndHtml('Reader', r.readerEnd, r.readerNode)}</div>`);
    const x = document.createElement('button');
    x.type = 'button'; x.className = 'close'; x.textContent = '×'; x.title = 'Close (clear the selection)';
    x.addEventListener('click', () => { mg.sel = null; render(); });
    panel.node().appendChild(x);
  }

  /** Compare the loaded document with `doc` (which becomes the one shown). */
  function compareWith(doc, sourceName) {
    if (!state.doc) { setDocument(doc, sourceName); return; }
    setDocument(doc, `${document.title.replace(/^transport_viz viewer – /, '')} vs ${sourceName}`, false, { before: state.doc });
  }

  // ---------------------------------------------------------------- live mode (serve.py / transport_viz_web)

  /**
   * Live mode keeps the frames it receives (#218): each one's text as a Blob, a frame of the
   * replay machinery's recording, so the timeline, the charts and Save recording work while
   * the stream goes on. The kept bytes are bounded by ?history=<MB> (default HISTORY_MB);
   * 0 keeps none, and Pause then holds the newest frame back as before. `following`: the
   * newest frame is shown as it arrives; a move on the timeline or Pause stops on a frame
   * while the frames keep coming, `live ▶|` / End / Resume go back to the newest.
   */
  const HISTORY_MB = 512;
  const live = {
    es: null, limit: HISTORY_MB * (1 << 20),
    following: true,
    pending: null,          // the newest frame while paused without a history
    blobs: [], bytes: 0,    // the kept frames' text, frame i of replay.rec in blobs[i]
    ids: streamIds(), received: 0, newest: '',
    restarted: false,       // the server restarted and no frame of the new stream arrived yet
    firstBlob: null,        // the first frame of the stream after a restart
    trimmed: false,         // the oldest frames were dropped to stay within the bound
    shownDropped: false,    // ... and the frame on screen was one of them
    scanning: false,        // the kept frames are being read into a new recording (Match by)
    conn: 'connecting', message: '',   // connecting | reconnecting | ended (with its message) | ''
  };

  /** The header: what the stream does and which frame is on screen. */
  function liveHeader() {
    const rec = replay.live ? replay.rec : null;
    const viewing = rec && rec.frames ? `viewing #${replay.index + 1} of ${rec.frames}` : '';
    let text;
    if (live.conn === 'connecting') text = 'live: connecting…';
    else if (live.conn === 'reconnecting') text = 'live: connection lost, reconnecting…';
    else if (live.conn === 'ended') text = `live: ${live.message}${!live.following && viewing ? ` · ${viewing}` : ''}`;
    else if (live.following) text = `live: updated ${live.newest} (#${live.received})`;
    else if (viewing) text = `live: ${viewing} (newest ${live.newest})`;
    else text = `live: paused (newest ${live.newest || '–'})`;
    const cls = live.conn || (live.following ? '' : 'paused');
    const el = d3.select('#live').attr('hidden', null).attr('class', `live ${cls}`);
    el.select('#live-text').text(text);
    d3.select('#live-pause').text(live.following ? 'Pause' : 'Resume');
  }

  function connectLive(params) {
    const mb = params.get('history');
    if (mb !== null && Number.isFinite(Number(mb)) && Number(mb) >= 0) live.limit = Number(mb) * (1 << 20);
    live.es = new EventSource(params.get('live') === 'merged' ? 'merged/events' : 'events');
    liveHeader();
    live.es.addEventListener('document', (e) => {
      if (live.conn !== 'ended') live.conn = '';
      // serve.py numbers its documents: the latest one sent again on a reconnect is known
      const kind = trackId(live.ids, e.lastEventId === '' ? NaN : Number(e.lastEventId));
      if (kind === 'duplicate') { liveHeader(); return; }
      // a restarted server's first frame is not compared with the old stream's last one
      if (kind === 'restart') live.restarted = true;
      let doc = parseFrame(e.data);
      if (!doc && params.get('live') === 'merged') {   // the merged document: no timeline or history, Pause holds the newest
        try { doc = JSON.parse(e.data); } catch { doc = null; }
        if (MERGED.isMerged(doc)) {
          live.received++;
          live.newest = String(doc.observed_at || new Date().toLocaleTimeString());
          if (live.following) showMerged(doc, 'live', { live: true });
          else live.pending = doc;
          liveHeader();
          return;
        }
        doc = null;
      }
      if (!doc) { console.error('live: not a transport_viz --json document', e.data.slice(0, 200)); liveHeader(); return; }
      const first = live.restarted;
      live.restarted = false;
      if (first) { state.previousLive = null; state.problemMarks = null; }
      live.received++;
      live.newest = String(doc.observed_at || '');
      if (live.limit > 0) appendFrame(doc, e.data, first);
      else if (live.following) setDocument(doc, 'live', true, { live: true, fresh: true });
      else live.pending = doc;
      liveHeader();
    });
    live.es.addEventListener('status', (e) => {
      const st = JSON.parse(e.data);
      live.conn = 'ended';
      live.message = st.message || st.state;
      live.es.close();
      liveHeader();
    });
    live.es.onerror = () => {
      if (live.es.readyState === EventSource.CLOSED) return;
      live.conn = 'reconnecting';
      liveHeader();
    };
    d3.select('#live-pause').on('click', () => { if (live.following) pauseLive(); else resumeLive(); });
  }

  /** Keep a received frame: shown at once while following, else the timeline and charts grow. */
  function appendFrame(doc, text, first) {
    const blob = new Blob([text]);
    if (first) live.firstBlob = blob;
    live.blobs.push(blob);
    live.bytes += blob.size;
    if (!replay.live) { startHistory(); return; }   // it reads the kept frames, this one too
    if (live.scanning) return;                      // the scan reaches it
    addFrame(replay.rec, doc, 0, blob.size);
    trimHistory();
    replay.xs = frameX(replay.rec);
    if (live.following) showNewest(doc, true);
    else {
      renderTimeline();
      if (state.scene && replaying()) renderPanel(state.scene);   // the charts gain a frame
    }
  }

  /** The history's recording, from the frames kept so far (none but the first, or all after another load). */
  function startHistory() {
    stopReplay();
    Object.assign(replay, { live: true, name: 'live', rec: createRecording(state.key), xs: new Float64Array(0) });
    rescanLive();
  }

  /**
   * Read every kept frame into a recording keyed by state.key (the start, Match by): the
   * frames that arrive meanwhile are read after them, the bound waits until the end.
   */
  async function rescanLive() {
    const token = ++replay.token;
    replay.showToken++;
    live.scanning = true;
    renderTimeline();
    const rec = createRecording(state.key);
    for (let j = 0; j < live.blobs.length; ++j) {
      const blob = live.blobs[j];
      const doc = parseFrame(await blob.text());
      if (token !== replay.token) return;
      addFrame(rec, doc, 0, blob.size);
    }
    live.scanning = false;
    replay.rec = rec;
    trimHistory();
    replay.xs = frameX(rec);
    if (live.following) { resumeLive(); return; }
    replay.index = Math.min(replay.index, rec.frames - 1);
    replay.shown = -1;
    showFrame(replay.index);
    if (!replaying()) renderTimeline();
  }

  /** Drop the oldest frames over the bound; a dropped frame on screen moves to the oldest kept one. */
  function trimHistory() {
    if (live.bytes <= live.limit) return;
    const n = dropCount(live.blobs.map(b => b.size), live.limit);
    if (!n) return;
    dropFrames(replay.rec, n);
    for (const b of live.blobs.splice(0, n)) live.bytes -= b.size;
    live.trimmed = true;
    const want = shiftIndex(replay.index, n);
    const shown = replay.shown >= 0 ? shiftIndex(replay.shown, n) : { dropped: true };
    replay.showToken++;   // a frame being read has another index now
    replay.index = want.index;
    replay.shown = shown.dropped ? -1 : shown.index;
    if (live.following) return;   // the newest frame is shown next
    if (want.dropped) live.shownDropped = true;
    if (replay.shown !== replay.index) showFrame(replay.index);
  }

  /** The newest frame, which just arrived, on screen with the live hold of its changes. */
  function showNewest(doc, fresh) {
    const rec = replay.rec;
    const oldIdents = replay.idents;
    const newIdents = identsOf(doc, rec.key);
    replay.showToken++;   // a frame still being read is not wanted any more
    Object.assign(replay, { index: rec.frames - 1, shown: rec.frames - 1, idents: newIdents });
    setDocument(doc, 'live', true, {
      live: true,
      fresh,
      reselect: oldIdents ? (sel, oldModel, model) => followSelection(sel, oldModel, model, oldIdents, newIdents) : undefined,
    });
    renderTimeline();
  }

  /** Stop on the frame shown; the frames keep coming (Pause, a move on the timeline). */
  function pauseLive() {
    live.following = false;
    live.shownDropped = false;
    liveHeader();
  }

  /** Back to the newest frame and follow it (Resume, live ▶|, End). */
  function resumeLive() {
    live.following = true;
    live.shownDropped = false;
    clearTimeout(replay.timer);
    liveHeader();
    if (!replay.live) {   // no history: the frame held back by Pause
      if (live.pending) { setDocument(live.pending, 'live', true, { live: true }); live.pending = null; }
      return;
    }
    const n = replay.rec.frames;
    if (live.scanning || !n) return;   // the scan shows the newest frame when it ends
    // the hold starts over from the newest frame; its predecessor names the removed pairs
    const token = ++replay.showToken;
    state.hold = null;
    state.problemMarks = null;
    state.previousLive = null;
    const alone = n < 2 || live.blobs[n - 1] === live.firstBlob;   // nothing of its stream before it
    Promise.all([!alone ? live.blobs[n - 2].text() : null, live.blobs[n - 1].text()]).then(([before, text]) => {
      if (token !== replay.showToken) return;
      state.previousLive = before ? parseFrame(before) : null;
      showNewest(parseFrame(text));
    });
  }

  /** Save recording: the kept frames as JSON Lines, like --record (#218). */
  function saveRecording() {
    if (!live.blobs.length) return;
    const parts = [];
    for (const b of live.blobs) parts.push(b, '\n');
    const first = replay.rec && replay.rec.observedAt.length ? replay.rec.observedAt[0] : 'live';
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob(parts, { type: 'application/x-ndjson' }));
    a.download = `transport_viz-${first.replace(/[^0-9A-Za-z._-]/g, '-')}.jsonl`;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(a.href), 60000);
  }

  // ---------------------------------------------------------------- replay (#82)

  // A recording is read in chunks of CHUNK bytes. Only the byte range of each frame and a
  // few numbers per pair and frame are kept (replay.js); a frame is parsed again from the
  // file when it is shown, so a recording far larger than one document fits in memory.
  const CHUNK = 8 << 20;
  const SLIDER_DEBOUNCE_MS = 100;
  const CHART_W = 1000;   // viewBox width of the charts, stretched to the panel
  const replay = {
    blob: null, name: '', fromUrl: false,
    live: false,      // the live history (#218): frame i's text is live.blobs[i], not a range of `blob`
    rec: null,        // createRecording(): frames, their byte ranges and the series
    index: 0,         // the frame the timeline points at
    shown: -1,        // the frame on screen
    xs: null,         // frameX(rec)
    idents: null,     // identsOf(the shown frame): keyId of a pair -> its series
    loading: false, bytesRead: 0, skipped: 0,
    token: 0,         // bumped by stopReplay() and every new scan: a stale scan stops reading
    showToken: 0,     // the same for frames being read
    timer: null,      // slider debounce
  };
  const timeline = document.getElementById('timeline');
  const slider = document.getElementById('tl-slider');

  const replaying = () => !!(replay.rec && replay.rec.frames >= 2);
  const identOf = vp => (replay.idents ? replay.idents.get(keyId(pairKey(vp.topic, vp.pair))) : undefined);
  const isJson = (s) => { try { JSON.parse(s); return true; } catch { return false; } };

  /** The document of a file: the whole text, or the last document line of a recording (Compare with…, ?diff=). */
  function lastDocument(text) {
    try { return JSON.parse(text); } catch (e) {
      for (let end = text.length; end > 0;) {
        const start = text.lastIndexOf('\n', end - 1) + 1;
        const doc = parseFrame(text.slice(start, end));
        if (doc) return doc;
        end = start - 1;
      }
      throw e;
    }
  }

  /** Leave replay mode (any other load does): stop reading, hide the timeline. */
  function stopReplay() {
    replay.token++;
    replay.showToken++;
    clearTimeout(replay.timer);
    Object.assign(replay, { live: false, blob: null, rec: null, xs: null, idents: null, shown: -1, index: 0, loading: false, skipped: 0, timer: null });
    live.scanning = false;
    timeline.hidden = true;
  }

  /**
   * Open a file or a fetched ?src: a recording (JSON Lines) when its first line is JSON of its
   * own, else one document; a file that is neither but has document lines is a recording too.
   */
  async function openBlob(blob, name, { fromUrl = false, frame = 1 } = {}) {
    stopReplay();
    const token = replay.token;
    const fail = (msg, kind) => (fromUrl ? loadFailed(name, Object.assign(new Error(msg), { kind })) : alert(msg));
    const head = await blob.slice(0, Math.min(blob.size, CHUNK)).text();
    if (token !== replay.token) return;
    let from = 0;
    while (from < head.length && /\s/.test(head[from])) from++;
    const nl = head.indexOf('\n', from);
    let parseError = null;
    if (nl < 0 || !isJson(head.slice(from, nl))) {
      const text = blob.size <= CHUNK ? head : await blob.text();
      if (token !== replay.token) return;
      let doc;
      try { doc = JSON.parse(text); } catch (e) { parseError = e; }
      if (!parseError) {
        if (fromUrl && !isDocument(doc) && !MERGED.isMerged(doc)) fail(`Not a transport_viz --json document (schema_version 1): ${name}`, 'doc');
        else setDocument(doc, name);   // it reports a JSON that is not a document
        return;
      }
    }
    scanRecording(blob, name, token, { fromUrl, frame, fail, parseError });
  }

  /**
   * Read a recording once: every document line becomes a frame (other lines are counted as
   * skipped), frame `frame` (1-based) is shown as soon as it is read, the timeline grows
   * chunk by chunk. `opts.fail` reports a file without any document.
   */
  async function scanRecording(blob, name, token, opts) {
    const rec = createRecording(state.key);
    Object.assign(replay, { blob, name, fromUrl: opts.fromUrl, rec, xs: frameX(rec), loading: true, bytesRead: 0, skipped: 0 });
    const want = Math.max(0, opts.frame - 1);
    const split = lineSplitter();
    const decoder = new TextDecoder();
    let first = null;
    const take = (lines) => {
      for (const l of lines) {
        const text = decoder.decode(l.bytes);
        const doc = parseFrame(text);
        if (!doc) { if (text.trim()) replay.skipped++; continue; }
        addFrame(rec, doc, l.start, l.end);
        if (!first) first = doc;
        if (rec.frames - 1 === want) { replay.xs = frameX(rec); display(doc, want); }
      }
    };
    for (let at = 0; at < blob.size; at += CHUNK) {
      const bytes = new Uint8Array(await blob.slice(at, at + CHUNK).arrayBuffer());
      if (token !== replay.token) return;
      take(split.push(bytes, at));
      replay.bytesRead = Math.min(blob.size, at + CHUNK);
      replay.xs = frameX(rec);
      renderTimeline();
    }
    take(split.finish());
    replay.loading = false;
    if (rec.frames < 2) {
      // no recording after all: one document is shown as any other, none is an error
      stopReplay();
      if (first) setDocument(first, name);
      else if (opts.parseError) opts.fail(`Invalid JSON: ${opts.parseError.message}`, 'json');
      else opts.fail(`Not a transport_viz --json document (schema_version 1): ${name}`, 'doc');
      return;
    }
    replay.xs = frameX(rec);
    if (replay.shown < 0) showFrame(rec.frames - 1);   // ?frame= past the end: the last one
    renderTimeline();
    if (state.scene) renderPanel(state.scene);   // the charts now cover every frame
  }

  /** Show frame i: its bytes are read and parsed again, the newest request wins. */
  function showFrame(i) {
    const rec = replay.rec;
    if (!rec || i < 0 || i >= rec.frames) return;
    clearTimeout(replay.timer);
    replay.timer = null;
    replay.index = i;
    renderTimeline();
    if (i === replay.shown) return;
    const token = ++replay.showToken;
    const frame = replay.live ? live.blobs[i] : replay.blob.slice(rec.starts[i], rec.ends[i]);
    frame.text().then((text) => {
      if (token !== replay.showToken) return;
      const doc = parseFrame(text);
      if (doc) display(doc, i);
    });
  }

  /** Put frame i on screen, the selection following its pair or edge (Match by key). */
  function display(doc, i) {
    const oldIdents = replay.idents;
    const newIdents = identsOf(doc, replay.rec.key);
    replay.index = i;
    replay.shown = i;
    replay.idents = newIdents;
    const keep = !!oldIdents;
    setDocument(doc, `${replay.name} #${i + 1}`, keep,
      keep ? { reselect: (sel, oldModel, model) => followSelection(sel, oldModel, model, oldIdents, newIdents) } : {});
    renderTimeline();
    if (replay.fromUrl && replaying()) {
      const q = new URLSearchParams(location.search);
      q.set('frame', String(i + 1));
      history.replaceState(null, '', `${location.pathname}?${q}`);
    }
  }

  /** The selection in the next frame: a pair by its series, an edge by its nodes (followEdge). */
  function followSelection(sel, oldModel, model, oldIdents, newIdents) {
    if (sel.kind === 'pair') {
      const vp = oldModel && sel.id !== null ? oldModel.pairs.find(x => x.id === sel.id) : null;
      const ident = vp ? oldIdents.get(keyId(pairKey(vp.topic, vp.pair))) : sel.ident;
      if (!ident) return null;
      const next = model.pairs.find(x => newIdents.get(keyId(pairKey(x.topic, x.pair))) === ident);
      return { kind: 'pair', id: next ? next.id : null, ident };
    }
    if (sel.kind === 'edge') return { kind: 'edge', id: sel.id, follow: true };
    return sel.kind === 'ghost' ? null : sel;
  }

  // an edge id is `writer→reader|transport|confidence`: the part before the last two bars
  const edgeNodes = id => id.slice(0, id.lastIndexOf('|', id.lastIndexOf('|') - 1));

  /** A followed edge whose transport or confidence changed selects the edge between the same nodes. */
  function followEdge(scene) {
    const sel = state.selection;
    if (!sel || sel.kind !== 'edge' || !sel.follow) return;
    edgesOf(scene);
    if (sel.id.startsWith('frame|') || sel.id.startsWith('junction|') || scene.edges.some(e => e.id === sel.id)) return;
    const e = scene.edges.find(x => !x.ghost && !x.client && edgeNodes(x.id) === edgeNodes(sel.id));
    if (e) sel.id = e.id;
  }

  const frameLabel = i => `${replay.rec.observedAt[i]} · ${i + 1} / ${replay.rec.frames}`;
  const mb = b => (b / (1 << 20)).toFixed(1);

  function renderTimeline() {
    const rec = replay.rec;
    if (replay.live) liveHeader();
    timeline.hidden = !replaying();
    if (timeline.hidden) return;
    const n = rec.frames;
    const i = replay.index;
    slider.max = String(n - 1);
    slider.value = String(i);
    d3.select('#tl-label').text(frameLabel(i));
    d3.select('#tl-prev').property('disabled', i <= 0);
    d3.select('#tl-next').property('disabled', i >= n - 1);
    d3.select('#tl-prev-change').property('disabled', nextChange(rec, i, -1) < 0);
    d3.select('#tl-next-change').property('disabled', nextChange(rec, i, 1) < 0);
    d3.select('#tl-key').property('value', rec.key);
    d3.select('#tl-live').attr('hidden', replay.live ? null : true).property('disabled', live.following);
    d3.select('#tl-save').attr('hidden', replay.live ? null : true);
    const status = [];
    if (replay.loading) status.push(`loading ${mb(replay.bytesRead)} / ${mb(replay.blob.size)} MB`);
    if (replay.skipped) status.push(`${replay.skipped} line${replay.skipped === 1 ? '' : 's'} skipped (not a document)`);
    if (replay.live) {
      const k = live.ids.skipped;
      if (k) status.push(`${k} frame${k === 1 ? '' : 's'} skipped by the stream`);
      if (live.ids.restarts) status.push('stream restarted');
      if (live.trimmed) status.push(`history: ${+(live.limit / (1 << 20)).toFixed(3)} MB, oldest dropped`);
      if (live.shownDropped) status.push('the frame on screen was dropped');
      if (live.scanning) status.push('reading the kept frames…');
    }
    d3.select('#tl-status').text(status.join(' · '));
    // a tick above the slider for every frame whose `changes` is not empty
    const ticks = [];
    for (let k = 0; k < n; ++k) if (rec.changed[k]) ticks.push(k);
    d3.select('#tl-ticks').selectAll('line').data(ticks).join('line')
      .attr('x1', k => `${(k / (n - 1)) * 100}%`).attr('x2', k => `${(k / (n - 1)) * 100}%`).attr('y1', 0).attr('y2', 6);
  }

  /**
   * The charts of one pair's series over the recording: the transport strip, and with
   * `full` delivered/s, the latency of each frame's interval and the packets lost in it
   * (each only when the recording has values, i.e. was made with --stats). The cursor is
   * the shown frame; a click shows the frame nearest to it.
   */
  function replayCharts(ident, full) {
    const rec = replay.rec;
    const s = ident && rec.series.get(ident);
    if (!s) return '';
    const n = rec.frames;
    const xs = replay.xs;
    const i = replay.index;
    const X = k => xs[k] * CHART_W;
    const border = k => (k <= 0 ? 0 : k >= n ? CHART_W : (X(k - 1) + X(k)) / 2);   // left edge of frame k's span
    const chart = (h, body) => `<svg viewBox="0 0 ${CHART_W} ${h}" preserveAspectRatio="none" style="height:${h}px">${body}` +
      `<line class="cursor" x1="${X(i)}" x2="${X(i)}" y1="0" y2="${h}" vector-effect="non-scaling-stroke"/></svg>`;
    const strip = transportRuns(s, n).filter(r => r.transport).map(r =>
      `<rect x="${border(r.from)}" width="${border(r.to) - border(r.from)}" y="0" height="12" style="fill:${COLORS[r.transport]}">` +
      `<title>${r.transport}: frames ${r.from + 1}–${r.to}</title></rect>`).join('');
    const line = (label, a, fmt) => {
      if (!hasValues(a, n)) return '';
      let max = 0;
      for (let k = 0; k < n; ++k) if (a[k] > max) max = a[k];
      const h = 36;
      const y = v => h - 2 - (max > 0 ? v / max : 0) * (h - 4);
      let d = '';
      let pen = false;
      for (let k = 0; k < n; ++k) {
        if (Number.isNaN(a[k])) { pen = false; continue; }
        const lone = !pen && (k + 1 >= n || Number.isNaN(a[k + 1]));   // a dot for a value between gaps
        d += `${pen ? 'L' : 'M'}${X(k).toFixed(1)},${y(a[k]).toFixed(1)}${lone ? 'h1' : ''}`;
        pen = true;
      }
      return `<div class="chart-label">${label} <b>${Number.isNaN(a[i]) ? '—' : escapeHtml(fmt(a[i]))}</b> <span class="muted">max ${escapeHtml(fmt(max))}</span></div>` +
        chart(h, `<path d="${d}" vector-effect="non-scaling-stroke"/>`);
    };
    const now = s.transport[i] ? transportRuns(s, i + 1).pop().transport : 'not in this frame';
    return `<div class="replay-charts"><div class="chart-label">transport <b>${escapeHtml(now)}</b></div>${chart(12, strip)}` +
      (full ? line('delivered/s', s.hz, v => v.toFixed(1)) + line('latency', frameLatency(s, n), humanSeconds) +
        line('lost packets', frameLoss(s, n), v => String(v)) : '') + '</div>';
  }

  /** A move on the timeline: in live mode it stops following the newest frame (#218). */
  function goTo(i) {
    if (replay.live) pauseLive();
    showFrame(i);
  }
  const step = d => goTo(Math.max(0, Math.min(replay.rec.frames - 1, replay.index + d)));
  const jumpChange = (dir) => { const k = nextChange(replay.rec, replay.index, dir); if (k >= 0) goTo(k); };
  d3.select('#tl-prev').on('click', () => step(-1));
  d3.select('#tl-next').on('click', () => step(1));
  d3.select('#tl-prev-change').on('click', () => jumpChange(-1));
  d3.select('#tl-next-change').on('click', () => jumpChange(1));
  // dragging shows the frame once per pause of SLIDER_DEBOUNCE_MS, releasing it at once
  slider.addEventListener('input', () => {
    const i = Number(slider.value);
    d3.select('#tl-label').text(frameLabel(i));
    clearTimeout(replay.timer);
    replay.timer = setTimeout(() => goTo(i), SLIDER_DEBOUNCE_MS);
  });
  slider.addEventListener('change', () => goTo(Number(slider.value)));
  d3.select('#tl-live').on('click', () => resumeLive());
  d3.select('#tl-save').on('click', () => saveRecording());
  document.addEventListener('keydown', (ev) => {
    const key = ev.key;
    if (!replaying() || ev.altKey || ev.ctrlKey || ev.metaKey) return;
    if (key !== 'ArrowLeft' && key !== 'ArrowRight' && !(key === 'End' && replay.live)) return;
    const t = ev.target;
    if (t && /^(INPUT|SELECT|TEXTAREA)$/.test(t.tagName)) return;   // the slider moves itself
    ev.preventDefault();
    if (key === 'End') resumeLive();
    else step(key === 'ArrowLeft' ? -1 : 1);
  });
  document.getElementById('panel').addEventListener('click', (ev) => {
    const chart = ev.target.closest && ev.target.closest('.replay-charts svg');
    if (!chart || !replaying()) return;
    const r = chart.getBoundingClientRect();
    goTo(nearestFrame(replay.xs, (ev.clientX - r.left) / r.width));
  });
  // Match by: the series are keyed like transport_viz diff --key, so a change reads the file again
  d3.select('#tl-key').on('change', function () {
    if (!replaying()) return;
    state.key = this.value;
    if (replay.live) {   // the kept frames are read again, the ones arriving meanwhile after them
      replay.idents = state.doc ? identsOf(state.doc, state.key) : null;
      if (state.selection && state.selection.kind === 'pair' && state.selection.id === null) state.selection = null;
      rescanLive();
      return;
    }
    const { blob, name, fromUrl, index } = replay;
    replay.token++;
    replay.showToken++;
    replay.shown = -1;
    replay.idents = state.doc ? identsOf(state.doc, state.key) : null;
    if (state.selection && state.selection.kind === 'pair' && state.selection.id === null) state.selection = null;
    scanRecording(blob, name, replay.token, { fromUrl, frame: index + 1, fail: () => {} });
  });


  /** Open a file, or compare the shown document (a replayed frame too) with its (last) document. */
  function loadFile(file, compare) {
    if (!compare) { openBlob(file, file.name); return; }
    file.text().then((text) => {
      let doc;
      try { doc = lastDocument(text); } catch (e) { alert(`Invalid JSON: ${e.message}`); return; }
      stopReplay();
      compareWith(doc, file.name);
    });
  }

  /** The body of a fetch, or an error that says the server answered with a status (#566). */
  function okResponse(r) {
    if (!r.ok) throw Object.assign(new Error(`${r.status} ${r.statusText}`.trim()), { kind: 'http' });
    return r;
  }

  function fetchDocument(url) {
    return fetch(url).then(okResponse).then(r => r.text()).then(lastDocument);
  }

  /** The reason for a failed load, by cause: an HTTP status, a JSON that does not parse, a fetch that never left (#566). */
  function loadFailedText(url, e) {
    if (e.kind === 'http') return `Failed to load ${url}: the server answered ${e.message}.`;
    if (e.kind === 'json' || e instanceof SyntaxError) return `Failed to load ${url}: it is not valid JSON (${e.message.replace(/^Invalid JSON: /, '')}).`;
    if (e.kind === 'doc') return `Failed to load ${url}: ${e.message.endsWith(`: ${url}`) ? e.message.slice(0, -`: ${url}`.length) : e.message}`;
    if (location.protocol === 'file:') {
      return `Failed to load ${url}: browsers block fetch from a file:// page. Serve this folder over HTTP (for example python3 -m http.server in web/), or use Open… or drop the file.`;
    }
    return `Failed to load ${url}: ${e.message} (the request did not complete: the server is down, the address is wrong, or CORS blocks it).`;
  }

  function loadFailed(url, e) {
    const box = document.getElementById('load-error');
    sampleRequested = false;
    box.textContent = loadFailedText(url, e);
    box.hidden = false;
    emptyWanted = true;
    render();
  }

  /** ?src=: a document or a recording, whose frame `frame` (1-based, ?frame=) is shown. */
  function loadUrl(url, frame = 1) {
    stopReplay();
    const token = replay.token;
    fetch(url).then(okResponse).then(r => r.blob())
      .then(blob => { if (token === replay.token) return openBlob(blob, url, { fromUrl: true, frame }); })
      .catch(e => loadFailed(url, e));
  }

  /** ?src=before&diff=after: both fetched, then compared like `transport_viz diff before after`. */
  function loadDiffUrls(beforeUrl, afterUrl) {
    stopReplay();
    Promise.all([fetchDocument(beforeUrl), fetchDocument(afterUrl)])
      .then(([b, a]) => {
        if (!isDocument(b)) throw Object.assign(new Error('the before document is not a transport_viz --json document (schema_version 1)'), { kind: 'doc' });
        setDocument(a, `${beforeUrl} vs ${afterUrl}`, false, { before: b });
      })
      .catch(e => loadFailed(`${beforeUrl} / ${afterUrl}`, e));
  }

  // wiring
  d3.select('#file').on('change', function () { if (this.files[0]) loadFile(this.files[0]); this.value = ''; });
  d3.select('#file-empty').on('change', function () { if (this.files[0]) loadFile(this.files[0]); this.value = ''; });
  d3.select('#load-sample-empty').on('click', () => loadSample());
  d3.select('#file-diff').on('change', function () { if (this.files[0]) loadFile(this.files[0], true); this.value = ''; });
  d3.select('#filter-changes').on('change', function () { state.changesOnly = this.checked; render(); });
  d3.select('#diff-key').on('change', function () {
    state.key = this.value;
    if (state.before) { state.changes = diffDocuments(state.before, state.doc, state.key); render(); }
  });
  d3.select('#load-sample').on('click', () => loadSample());
  d3.select('#problems-summary').on('click', () => { state.view = 'problems'; render(); });
  d3.selectAll('.tab').on('click', function () {
    if (this.dataset.view === 'merged') { showMergedTable(); return; }
    state.view = this.dataset.view; state.fresh = null; render();   // a view shown late does not play the newest frame's animation again
  }).on('keydown', function (ev) {
    if (ev.altKey || ev.ctrlKey || ev.metaKey) return;
    if (!this.matches(':focus-visible')) return;   // a tab the mouse focused leaves the arrows to the timeline
    const tabs = [...document.querySelectorAll('.tab')].filter(t => !t.hidden);
    const i = tabs.indexOf(this);
    const to = ev.key === 'ArrowRight' ? (i + 1) % tabs.length : ev.key === 'ArrowLeft' ? (i - 1 + tabs.length) % tabs.length :
      ev.key === 'Home' ? 0 : ev.key === 'End' ? tabs.length - 1 : -1;
    if (to < 0) return;
    ev.preventDefault();
    ev.stopPropagation();   // the timeline steps on the arrow keys
    tabs[to].click();
    tabs[to].focus();
  });
  // typing re-renders once per pause of FILTER_DEBOUNCE_MS, or at once on Enter / blur (#136)
  const FILTER_DEBOUNCE_MS = 100;
  let filterTimer = null;
  const flushFilter = () => { if (filterTimer) { clearTimeout(filterTimer); filterTimer = null; render(); } };
  const onFilterInput = (key) => function () {
    state.filter[key] = this.value;
    this.classList.toggle('invalid', !!this.value && filterRegex(this.value) === null);
    clearTimeout(filterTimer);
    filterTimer = setTimeout(() => { filterTimer = null; render(); }, FILTER_DEBOUNCE_MS);
  };
  for (const key of ['topic', 'node']) {
    d3.select(`#filter-${key}`).on('input', onFilterInput(key))
      .on('blur', flushFilter)
      .on('keydown', (ev) => { if (ev.key === 'Enter') flushFilter(); });
  }
  d3.select('#width-bytes').on('change', function () { state.width = this.checked; render(); });
  d3.select('#filter-internal').on('change', function () { state.filter.hideInternal = this.checked; render(); });
  const overlay = document.getElementById('drop-overlay');
  let dragDepth = 0;
  document.addEventListener('dragenter', (e) => { e.preventDefault(); dragDepth++; overlay.hidden = false; });
  document.addEventListener('dragleave', () => { if (--dragDepth <= 0) { dragDepth = 0; overlay.hidden = true; } });
  document.addEventListener('dragover', (e) => e.preventDefault());
  document.addEventListener('drop', (e) => { e.preventDefault(); dragDepth = 0; overlay.hidden = true; if (e.dataTransfer.files[0]) loadFile(e.dataTransfer.files[0]); });

  function loadSample() {
    stopReplay();
    sampleRequested = true;
    // sample/sample.js embeds sample.json so this also works from file://
    if (window.TRANSPORT_VIZ_SAMPLE) setDocument(window.TRANSPORT_VIZ_SAMPLE, 'sample/sample.json');
    else loadUrl('sample/sample.json');
  }

  // simple or detailed (#299): ?view= > what was chosen here last > simple
  const DETAILS = ['simple', 'detailed'];
  const DETAIL_KEY = 'transport_viz.view';
  function setDetail(detail) {
    state.detail = detail;
    const q = new URLSearchParams(location.search);
    q.set('view', detail);
    // neither must stop the switch: storage may be blocked
    try { history.replaceState(null, '', `${location.pathname}?${q}${location.hash}`); } catch { /* keep the URL */ }
    try { localStorage.setItem(DETAIL_KEY, detail); } catch { /* not remembered */ }
    render();
  }
  function storedDetail() {
    try { return localStorage.getItem(DETAIL_KEY); } catch { return null; }
  }
  // an empty detail pane is collapsed under 900px (#566): the main view takes the whole width
  (function panelCollapse() {
    const main = document.querySelector('main'), node = panel.node();
    const sync = () => main.classList.toggle('no-detail', node.children.length === 0 || node.children.length === 1 && node.firstElementChild.classList.contains('panel-empty'));
    new MutationObserver(sync).observe(node, { childList: true });
    sync();
  })();
  // the detail pane's width (#436): 320px to 60vw, kept across reloads
  (function panelResize() {
    const KEY = 'transport_viz.panel', main = document.querySelector('main'), bar = document.getElementById('panel-resize');
    const clamp = (w) => Math.round(Math.min(Math.max(w, 320), Math.max(320, window.innerWidth * 0.6)));
    const apply = (w) => { main.style.setProperty('--panel-w', `${w}px`); bar.setAttribute('aria-valuenow', String(w)); };
    const save = (w) => { try { localStorage.setItem(KEY, String(w)); } catch { /* not remembered */ } };
    let w = 440;
    try { const v = Number(localStorage.getItem(KEY)); if (v > 0) w = v; } catch { /* default */ }
    w = clamp(w); apply(w);
    const setMax = () => bar.setAttribute('aria-valuemax', String(Math.round(window.innerWidth * 0.6)));
    setMax(); window.addEventListener('resize', setMax);
    bar.addEventListener('pointerdown', (ev) => {
      ev.preventDefault(); bar.setPointerCapture(ev.pointerId); bar.classList.add('drag');
      const move = (m) => { w = clamp(main.getBoundingClientRect().right - m.clientX); apply(w); };
      const up = () => { bar.classList.remove('drag'); bar.removeEventListener('pointermove', move); bar.removeEventListener('pointerup', up); bar.removeEventListener('pointercancel', up); save(w); };
      bar.addEventListener('pointermove', move); bar.addEventListener('pointerup', up); bar.addEventListener('pointercancel', up);
    });
    bar.addEventListener('keydown', (ev) => {
      const step = ev.shiftKey ? 80 : 20;
      const next = ev.key === 'ArrowLeft' ? w + step : ev.key === 'ArrowRight' ? w - step : ev.key === 'Home' ? 320 : ev.key === 'End' ? Infinity : null;
      if (next === null) return;
      ev.preventDefault(); w = clamp(next); apply(w); save(w);
    });
    window.addEventListener('resize', () => { w = clamp(w); apply(w); });
  })();
  d3.selectAll('#detail button')
    .on('click', function () { setDetail(this.dataset.detail); })
    .on('keydown', function (ev) {
      if (!['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown'].includes(ev.key) || ev.altKey || ev.ctrlKey || ev.metaKey) return;
      ev.preventDefault();
      ev.stopPropagation();   // the timeline steps on the arrow keys
      const other = DETAILS.find(d => d !== this.dataset.detail);
      setDetail(other);
      document.querySelector(`#detail button[data-detail=${other}]`).focus();
    });
  d3.select('#more').on('click', () => { state.more = !state.more; render(); });

  const params = new URLSearchParams(location.search);
  state.detail = [params.get('view'), storedDetail()].find(d => DETAILS.includes(d)) || state.detail;
  if (params.get('width') === 'bytes') state.width = true;
  // ?inside=: matrix (the default), lines (#501's summary), show (lines, every inside arrow drawn)
  if (['lines', 'show'].includes(params.get('inside'))) state.insideDefault = 'lines';
  if (params.get('inside') === 'show') state.insideShow = true;
  render();
  if (params.get('key') === 'guid') state.key = 'guid';
  if (params.get('live')) connectLive(params);
  else if (params.get('src') && params.get('diff')) loadDiffUrls(params.get('src'), params.get('diff'));
  else if (params.get('src')) loadUrl(params.get('src'), Number(params.get('frame')) || 1);
  else if (params.get('sample')) loadSample();
  else { emptyWanted = true; render(); }
})();

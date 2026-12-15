// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Pure data-model and formatting functions of the web viewer: no DOM, no d3, so they
// run under Node for the unit tests (web/test/model.test.js) and in the browser, where
// app.js reads them from globalThis.TransportVizModel.

(function (root, factory) {
  // the sentences of the simple view (#299): the page loads verdicts.js before this file
  const verdicts = typeof module !== 'undefined' && module.exports ? require('./verdicts.js') : root.TRANSPORT_VIZ_VERDICTS;
  const api = factory(verdicts || {});
  root.TransportVizModel = api;
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
})(typeof globalThis !== 'undefined' ? globalThis : this, (VERDICTS) => {
  'use strict';

  const TRANSPORTS = ['UDPv4', 'UDPv6', 'TCPv4', 'TCPv6', 'SHM', 'DATA_SHARING', 'NONE'];
  const INTERNAL_TOPICS = new Set(['/parameter_events', '/rosout', '/bond']);

  /** What the rmw reports for a node whose ros_discovery_info it has not received. */
  const UNKNOWN_NODE_NAME = '_NODE_NAMESPACE_UNKNOWN_/_NODE_NAME_UNKNOWN_';

  /**
   * Documents written before transport_viz read ros_discovery_info itself (#112) carry the
   * rmw's unknown node name: make it '' in place, so that such endpoints fall back to their
   * participant instead of all merging into one node. Returns `doc`.
   */
  function normalizeDocument(doc) {
    const clear = (o, k) => { if (o && o[k] === UNKNOWN_NODE_NAME) o[k] = ''; };
    for (const t of (doc && doc.topics) || []) {
      for (const ep of [...(t.writers || []), ...(t.readers || [])]) clear(ep, 'node');
      for (const p of t.pairs || []) { clear(p, 'writer_node'); clear(p, 'reader_node'); }
    }
    return doc;
  }

  /**
   * A native-buffer companion topic (`<topic>/_buf_cpu` of rmw_fastrtps_cpp) whose every
   * endpoint transport_viz folded into a writer or reader of the parent topic
   * (`buffer_parent_guid`): its counters are already in the parent's pairs.
   */
  function isFoldedBufferCompanion(topic) {
    const eps = [...(topic.writers || []), ...(topic.readers || [])];
    return eps.length > 0 && eps.every(ep => !!ep.buffer_parent_guid);
  }

  /** What "hide ROS internal topics" hides: /parameter_events, /rosout, /bond (the bondcpp lifecycle heartbeat) and folded companion topics. */
  function isInternalTopic(topic) {
    return INTERNAL_TOPICS.has(topic.topic) || isFoldedBufferCompanion(topic);
  }

  /** A `participants[]` entry that is a Discovery Server (#86). */
  function isDiscoveryServer(p) { return p.discovery_protocol === 'SERVER' || p.discovery_protocol === 'BACKUP'; }
  /** A `participants[]` entry that announced itself a client of a Discovery Server. */
  function isDiscoveryClient(p) { return p.discovery_protocol === 'CLIENT' || p.discovery_protocol === 'SUPER_CLIENT'; }
  /** Node id of a server participant: never a ROS node name. */
  function serverNodeId(p) { return `server ${p.guid_prefix}`; }
  /** The client participants of a node, those whose server is known first. */
  function clientParticipants(n) { return (n.participants || []).filter(isDiscoveryClient); }
  /** Server node ids a node is attributed to (#86): the `discovery_server` of its client participants. */
  function serversOf(n) {
    return [...new Set(clientParticipants(n).filter(p => p.discovery_server).map(p => `server ${p.discovery_server}`))];
  }

  /**
   * The process of a participant as its GUID prefix tells it: the first 8 of its 12 bytes,
   * `null` unless it is an eProsima one (01.0f). Only those hold host, pid and a per-process
   * random value there, the rule the tool uses for `intra-process` (decision.cpp). A pid does
   * not do: two containers of a host can have the same.
   */
  function processKeyOf(prefix) {
    const b = String(prefix || '').split('.');
    return b.length === 12 && b[0] === '01' && b[1] === '0f' ? b.slice(0, 8).join('.') : null;
  }

  /** What the document says about a participant's IPC namespace: 'tool' (the tool's own), 'other' (not the tool's, but not which one) or 'unknown'. */
  function ipcOf(participant) {
    if (!participant) return 'unknown';
    if (participant.own || participant.shm_visibility === 'visible') return 'tool';
    return participant.shm_visibility === 'not-visible' ? 'other' : 'unknown';
  }

  const IPC_TEXT = { tool: "the tool's", other: "not the tool's; which one is not known", unknown: 'not known' };

  /**
   * Give every node its `processes` (keys of the participants it is on), `process_key` (the
   * only one, or null) and `ipc`, and return the processes: key -> {key, label, ipc}.
   * A process has one IPC namespace, so what is known of one of its participants holds for
   * all of them; where they contradict each other, or a node is on several, nothing is known.
   */
  function attributeProcesses(nodes, participants) {
    const processes = new Map();
    const pids = new Map();
    for (const n of nodes.values()) {
      for (const { ep } of [...n.pubs, ...n.subs]) {
        const key = processKeyOf(ep.participant_guid_prefix);
        if (key && ep.process) pids.set(key, (pids.get(key) || new Set()).add(ep.process));
      }
    }
    const merge = states => {
      const known = new Set(states.filter(s => s !== 'unknown'));
      return known.size === 1 ? [...known][0] : 'unknown';
    };
    const seen = new Map();
    const add = (prefix, p) => {
      const key = processKeyOf(prefix);
      if (key) seen.set(key, [...(seen.get(key) || []), ipcOf(p)]);
    };
    for (const p of participants.values()) add(p.guid_prefix, p);
    for (const n of nodes.values()) for (const prefix of n.prefixes) if (!participants.has(prefix)) add(prefix, null);
    for (const [key, states] of seen) {
      const own = pids.get(key);
      const label = own && own.size === 1 ? `pid ${[...own][0]}` : `process ${key.split('.').slice(4).join('.')}`;
      processes.set(key, { key, label, ipc: merge(states) });
    }
    for (const n of nodes.values()) {
      const keys = [...n.prefixes].map(processKeyOf);
      n.processes = [...new Set(keys.filter(Boolean))].sort();
      n.process_key = n.processes.length === 1 && !keys.includes(null) ? n.processes[0] : null;
      const states = [...n.prefixes].map(prefix => (processKeyOf(prefix) ? processes.get(processKeyOf(prefix)).ipc : ipcOf(participants.get(prefix))));
      n.ipc = states.length && states.every(s => s === states[0]) ? states[0] : 'unknown';
    }
    return processes;
  }

  const SPLIT_CODE = 'shm-ipc-namespace-split';

  /** Whether a pair would have used SHM or data-sharing but is in two IPC namespaces, and nothing measured contradicts it. */
  function isIpcSplit(pair) {
    const w = (pair && pair.warnings) || [];
    return w.includes(SPLIT_CODE) && !w.some(c => c.startsWith(`${SPLIT_CODE}-but-`));
  }

  /** Flatten the document into nodes, hosts and pairs with resolved endpoints. */
  function buildModel(doc) {
    const nodes = new Map();      // key -> {id, name, host, process, pubs:[], subs:[], unmatched:[]}
    const hosts = new Map();      // host label -> {label, nodes:[]}
    const pairs = [];
    const endpointsByGuid = new Map();

    // Service endpoints carry no node name (the ROS graph API only covers
    // topics); attribute them to the node that owns the same participant.
    const nodeByParticipant = new Map();
    for (const t of doc.topics) {
      for (const ep of [...t.writers, ...t.readers]) {
        if (ep.node) nodeByParticipant.set(ep.participant_guid_prefix, ep.node);
      }
    }
    const nodeKey = (ep) => ep.node || nodeByParticipant.get(ep.participant_guid_prefix) || `participant ${ep.participant_guid_prefix}`;

    // what each participant announced about discovery (#86), by prefix
    const participants = new Map((doc.participants || []).map(p => [p.guid_prefix, p]));
    const addNode = (id, host, extra) => {
      nodes.set(id, { id, name: id, host, process: '', pubs: [], subs: [], unmatched: [], participants: [], prefixes: new Set(), server: null, ...extra });
      if (!hosts.has(host)) hosts.set(host, { label: host, nodes: [] });
      hosts.get(host).nodes.push(nodes.get(id));
      return nodes.get(id);
    };
    const touchNode = (ep) => {
      const id = nodeKey(ep);
      const n = nodes.get(id) || addNode(id, ep.host, { process: ep.process || '' });
      const p = participants.get(ep.participant_guid_prefix);
      if (p && !n.participants.includes(p)) n.participants.push(p);
      n.prefixes.add(ep.participant_guid_prefix);
      return n;
    };
    // Discovery Servers have no endpoint: one node per SERVER / BACKUP participant, named as
    // it announced itself (#86)
    for (const p of participants.values()) {
      if (!isDiscoveryServer(p) || p.own) continue;
      addNode(serverNodeId(p), p.host, { name: p.name || 'Discovery Server', server: p, participants: [p], prefixes: new Set([p.guid_prefix]) });
    }

    for (const t of doc.topics) {
      for (const w of t.writers) { endpointsByGuid.set(w.guid, w); touchNode(w).pubs.push({ topic: t, ep: w }); }
      for (const r of t.readers) { endpointsByGuid.set(r.guid, r); touchNode(r).subs.push({ topic: t, ep: r }); }
      if (t.unmatched_reasons.length) {
        for (const ep of [...t.writers, ...t.readers]) touchNode(ep).unmatched.push({ topic: t, reasons: t.unmatched_reasons });
      }
      t.pairs.forEach((p, i) => {
        const w = endpointsByGuid.get(p.writer_guid);
        const r = endpointsByGuid.get(p.reader_guid);
        pairs.push({
          id: `${t.dds_topic}#${i}`, topic: t, pair: p, writer: w, reader: r,
          writerNode: nodeKey(w), readerNode: nodeKey(r),
        });
      });
    }
    for (const n of nodes.values()) {
      n.pubs.sort((a, b) => a.topic.topic.localeCompare(b.topic.topic));
      n.subs.sort((a, b) => a.topic.topic.localeCompare(b.topic.topic));
    }
    const hostList = [...hosts.values()].sort((a, b) => (a.label === 'local' ? -1 : b.label === 'local' ? 1 : a.label.localeCompare(b.label)));
    for (const h of hostList) h.nodes.sort((a, b) => a.name.localeCompare(b.name));
    return { nodes, hosts: hostList, pairs, processes: attributeProcesses(nodes, participants) };
  }

  /** RegExp for a filter field, or null when empty or invalid (an invalid pattern filters nothing). */
  function filterRegex(pattern) {
    if (!pattern) return null;
    try { return new RegExp(pattern); } catch (e) { return null; }
  }

  /**
   * Same semantics as `transport_viz --node`: pairs where the writer's or the reader's node
   * matches. `filter` = {topic, node, transports: Set, hideInternal}.
   */
  function visiblePairs(model, filter) {
    const f = filter;
    const re = filterRegex(f.topic);
    const nre = filterRegex(f.node);
    return model.pairs.filter(({ topic, pair, writerNode, readerNode }) => {
      if (f.hideInternal && isInternalTopic(topic)) return false;
      if (!f.transports.has(pair.transport)) return false;
      if (re && !re.test(topic.topic)) return false;
      if (nre && !nre.test(writerNode) && !nre.test(readerNode)) return false;
      return true;
    });
  }

  /** With a node filter: matching nodes (even without visible pairs) plus the partners of visible pairs. */
  function visibleNodesModel(model, pairs, nodePattern) {
    const nre = filterRegex(nodePattern);
    if (!nre) return { model, matched: () => false };
    const keep = new Set();
    for (const n of model.nodes.values()) if (nre.test(n.id)) keep.add(n.id);
    for (const vp of pairs) { keep.add(vp.writerNode); keep.add(vp.readerNode); }
    keepServers(model, keep);
    const nodes = new Map([...model.nodes].filter(([id]) => keep.has(id)));
    const hosts = model.hosts.map(h => ({ ...h, nodes: h.nodes.filter(n => keep.has(n.id)) })).filter(h => h.nodes.length);
    return { model: { ...model, nodes, hosts }, matched: id => nre.test(id) };
  }

  /**
   * Whether a pair warns: its verdict in the table is a warning or an error, also for a document
   * without severities (a NONE pair is an error there; a contradicted warning code does not count).
   * With no `doc` (null), whether it has a warning code.
   */
  function pairWarns(pair, doc) {
    if (!doc) return pair.warnings.length > 0;
    const level = pairVerdict(pair, doc).level;
    return level === 'warning' || level === 'error';
  }

  /**
   * Bundle pairs into edges: same writer node, reader node, transport and confidence.
   * An edge is `warn` when a pair of it has a verdict of warning or error, as the table says, for
   * any document, with or without severities; without `doc` (null) a pair that has a warning code counts.
   */
  function bundle(pairs, doc) {
    const edges = new Map();
    for (const vp of pairs) {
      const key = `${vp.writerNode}→${vp.readerNode}|${vp.pair.transport}|${vp.pair.confidence}`;
      if (!edges.has(key)) {
        edges.set(key, { id: key, source: vp.writerNode, target: vp.readerNode, transport: vp.pair.transport, confidence: vp.pair.confidence, pairs: [], warn: false });
      }
      const e = edges.get(key);
      e.pairs.push(vp);
      if (pairWarns(vp.pair, doc)) e.warn = true;
    }
    return [...edges.values()];
  }

  /** SI formatting like the table: 3 significant digits below 1000 of a unit. */
  function humanBytes(v, unit) {
    const prefixes = ['', 'k', 'M', 'G', 'T'];
    let i = 0;
    while (v >= 1000 && i < 4) { v /= 1000; i++; }
    const digits = i === 0 ? 0 : v < 10 ? 2 : v < 100 ? 1 : 0;
    return `${v.toFixed(digits)} ${prefixes[i]}${unit}`;
  }

  /** "UDPv4 127.0.0.1:7413 + SHM:8169 47 pkt 1.31 kB": the addresses stay next to their
   *  transport, falling back to the kinds alone for a document without measured.locators. */
  function measuredText(m, reasons) {
    if (!m || !m.available) return '';
    // Delivered inside one process (#201): no packet was sent because none had to be, so
    // "unmeasured" would read like a measurement the tool missed.
    const intra = Array.isArray(reasons) && reasons.includes('intra-process');
    if (!m.transports.length) {
      if (!m.delivered) return 'none';
      return intra ? 'none (intra-process)' : 'none (delivered)';
    }
    const locators = Array.isArray(m.locators) ? m.locators : [];
    const label = locators.length
      ? locators.map(l => `${l.kind}${l.address ? ' ' + l.address : ''}:${l.port}`).join(' + ')
      : m.transports.join('+');
    // No packet in the window: with a delivery proof the link is not idle, its RTPS_SENT
    // samples did not arrive (#149).
    if (!m.packets) {
      if (!m.delivered) return `${label} (idle)`;
      return `${label} ${intra ? '(intra-process)' : '(unmeasured, delivered)'}`;
    }
    const bytes = typeof m.bytes === 'number' ? ` ${humanBytes(m.bytes, 'B')}` : '';
    return `${label} ${m.packets} pkt${bytes}`;
  }

  /** Seconds with 3 significant digits in ns / µs / ms / s (sign kept). */
  function humanSeconds(seconds) {
    const units = ['ns', 'µs', 'ms', 's'];
    let v = Math.abs(seconds) * 1e9;
    let i = 0;
    while (v >= 1000 && i < 3) { v /= 1000; i++; }
    const digits = v < 10 ? 2 : v < 100 ? 1 : 0;
    return `${seconds < 0 ? '-' : ''}${v.toFixed(digits)} ${units[i]}`;
  }

  /**
   * "3 lost, 2 resent" / "0" from measured.reliability, '' without counters, "- lost" when
   * lost_packets is null (the reader's participant does not publish RTPS_LOST).
   */
  function lossText(m) {
    if (!m || !m.reliability) return '';
    const r = m.reliability;
    const lostKnown = r.lost_packets !== null && r.lost_packets !== undefined;
    if (lostKnown && !r.lost_packets && !r.resent_datas) return '0';
    const parts = [];
    if (!lostKnown) parts.push('- lost');
    else if (r.lost_packets) parts.push(`${r.lost_packets} lost`);
    if (r.resent_datas) parts.push(`${r.resent_datas} resent`);
    return parts.join(', ');
  }

  /** "0.42 ms (max 1.30 ms)" from measured.latency_s, '' without values. */
  function latencyText(m) {
    if (!m || !m.latency_s || typeof m.latency_s.mean !== 'number') return '';
    return `${humanSeconds(m.latency_s.mean)} (max ${humanSeconds(m.latency_s.max)})`;
  }

  /** "120", "9.9" or "≥120" from measured.delivered_per_s (#143), '' without a rate. */
  function rateText(m) {
    if (!m || typeof m.delivered_per_s !== 'number') return '';
    const v = m.delivered_per_s;
    return (m.delivered_per_s_lower_bound ? '\u2265' : '') + (v >= 100 ? v.toFixed(0) : v.toFixed(1));
  }

  /** "delivered samples/s over the last 5 s" for the rate cell's tooltip (#143), '' without a rate. */
  function rateTitle(m) {
    if (!rateText(m)) return '';
    const w = typeof m.delivered_per_s_window_s === 'number' ? ` over ${m.delivered_per_s_window_s.toFixed(1)} s` : '';
    return `delivered samples/s${w}${m.delivered_per_s_lower_bound ? '; at least: the reader participant\'s statistics writer skipped samples' : ''}`;
  }

  /** "0.42 ms" from a topic's `latency_s` (the slowest pair's mean), '' when null. */
  function topicLatencyText(t) {
    return t && typeof t.latency_s === 'number' ? humanSeconds(t.latency_s) : '';
  }

  /**
   * The CLI's topic LOSS cell from `lost_packets` / `resent_datas`: "3 lost, 2 resent", "0",
   * "- lost" when RTPS_LOST is unknown, '' when the topic has no counters (`resent_datas` null).
   */
  function topicLossText(t) {
    if (!t || typeof t.resent_datas !== 'number') return '';
    return lossText({ reliability: { lost_packets: t.lost_packets, resent_datas: t.resent_datas } });
  }

  /** The `<kind>|<name>` a service's or action's member topics share, null for a plain topic (#84). */
  function groupKeyOf(t) {
    return t && t.group && (t.kind === 'service' || t.kind === 'action') ? `${t.kind}|${t.group}` : null;
  }

  // The tails rmw_fastrtps and rcl_action add to a member's type. An action's own type comes
  // from send_goal, get_result and feedback alone: cancel_goal and status carry action_msgs
  // types that every action shares, so they would print boilerplate rather than the action.
  const ACTION_TYPE_TAILS = ['_SendGoal_Request', '_SendGoal_Response', '_GetResult_Request', '_GetResult_Response', '_FeedbackMessage'];
  const SERVICE_TYPE_TAILS = ['_Request_', '_Response_', '_Request', '_Response'];

  /** The type a group's header shows: its members' types with those tails taken off (#84). */
  function groupTypeOf(members, kind) {
    const tails = kind === 'action' ? ACTION_TYPE_TAILS : SERVICE_TYPE_TAILS;
    const out = [];
    for (const m of members) {
      const tail = tails.find(x => m.type.length > x.length && m.type.endsWith(x));
      if (kind === 'action' && !tail) continue;   // cancel_goal, status
      const stem = tail ? m.type.slice(0, -tail.length) : m.type;
      if (stem && !out.includes(stem)) out.push(stem);
    }
    return out.join('|');
  }

  /** One header's worth of aggregates, from the document's topics and never from the rows. */
  function groupAggregates(members, kind) {
    const pairs = members.flatMap(m => m.pairs);
    const dir = d => members.filter(m => m.direction === d).reduce((n, m) => n + m.pairs.length, 0);
    const latencies = members.map(m => m.latency_s).filter(v => typeof v === 'number');
    const counted = members.filter(m => typeof m.resent_datas === 'number');
    const lost = counted.map(m => m.lost_packets).filter(v => typeof v === 'number');
    // RTPS_LOST belongs to the participant pair, so every member of a group reports the same
    // loss: the group's loss is one member's, not their sum, while resends really do add up.
    const synth = {
      latency_s: latencies.length ? Math.max(...latencies) : null,
      lost_packets: counted.length ? (lost.length ? Math.max(...lost) : null) : null,
      resent_datas: counted.length ? counted.reduce((n, m) => n + m.resent_datas, 0) : null,
    };
    return {
      // member pairs each way, so a complete service reads 1/1 and a complete action 3/5
      pubs: dir('to_server'), subs: dir('to_client'),
      transports: [...new Set(pairs.map(p => p.transport))],
      latency: topicLatencyText(synth), latencyValue: synth.latency_s,
      loss: topicLossText(synth), lostValue: synth.lost_packets,
      reasons: [...new Set(members.flatMap(m => m.unmatched_reasons))].join(', '),
      topic: { topic: members[0].group, type: groupTypeOf(members, kind) },
    };
  }

  /**
   * Table rows grouped under a header per topic (#144), the CLI's `--verbose` shape.
   * `rows` are visible pair rows, `ghosts` removed-pair rows; both carry `.topic.topic`.
   * `topics` is the document's `topics[]`: a header reads its aggregates from there and
   * never from the rows, so a filter that hides pairs leaves the topic's numbers alone.
   * A topic only ghosts still name (an orphan) gets a header without aggregates.
   * Groups are keyed by the DDS topic name, except that the member topics of a service or
   * an action share one header under the service's or action's own ROS name (#84) -- the
   * raw rq/rr topics are what #84 asked to stop showing. Headers follow the first
   * appearance of each group in `rows` then `ghosts`.
   */
  function groupPairsByTopic(rows, ghosts, topics) {
    const byDds = new Map((topics || []).map(t => [t.dds_topic, t]));
    const byName = new Map();
    for (const t of topics || []) if (!byName.has(t.topic)) byName.set(t.topic, t);
    const members = new Map();    // group key -> member topics, document order
    for (const t of topics || []) {
      const gk = groupKeyOf(t);
      if (gk) members.set(gk, [...(members.get(gk) || []), t]);
    }
    const groups = new Map();
    const groupOf = (row) => {
      // a ghost without its before document knows the display name only
      const named = row.topic.dds_topic ? null : byName.get(row.topic.topic);
      const dds = row.topic.dds_topic || (named ? named.dds_topic : row.topic.topic);
      const t = byDds.get(dds) || null;
      const gk = groupKeyOf(t);
      const key = gk || dds;
      if (!groups.has(key)) {
        const kind = gk ? t.kind : 'topic';
        const name = gk ? t.group : row.topic.topic;
        const base = {
          id: `topic|${key}`, key, name, kind, aggregates: !!t,
          topic: t || { topic: name, type: row.topic.type || '' },
          pubs: null, subs: null, transports: [], latency: '', latencyValue: null,
          loss: '', lostValue: null, reasons: '', pairs: [], ghosts: [], members: gk ? members.get(gk) : t ? [t] : [],
        };
        if (gk) {
          Object.assign(base, groupAggregates(members.get(gk), kind));
        } else if (t) {
          Object.assign(base, {
            pubs: t.writers.length, subs: t.readers.length,
            transports: [...new Set(t.pairs.map(p => p.transport))],
            latency: topicLatencyText(t), latencyValue: typeof t.latency_s === 'number' ? t.latency_s : null,
            loss: topicLossText(t), lostValue: typeof t.lost_packets === 'number' ? t.lost_packets : null,
            reasons: t.unmatched_reasons.join(', '),
          });
        }
        groups.set(key, base);
      }
      return groups.get(key);
    };
    for (const r of rows) groupOf(r).pairs.push(r);
    for (const g of ghosts) groupOf(g).ghosts.push(g);
    return [...groups.values()];
  }

  /**
   * Table sort order for two cell values: numbers numerically, strings by locale, and a
   * missing value (null, undefined or '') last whichever the direction.
   */
  function compareCells(a, b, asc = true) {
    const missing = v => v === null || v === undefined || v === '';
    if (missing(a) && missing(b)) return 0;
    if (missing(a)) return 1;
    if (missing(b)) return -1;
    const r = typeof a === 'number' && typeof b === 'number' ? a - b : String(a).localeCompare(String(b));
    return r * (asc ? 1 : -1);
  }

  function escapeHtml(s) { return String(s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c])); }

  /**
   * Reason / warning codes as HTML: the code, its description and, when the document knows
   * one, its remedy (`reason_code_descriptions` / `reason_code_remedies`; both optional).
   */
  function codeListHtml(codes, descriptions, remedies, warn) {
    const desc = descriptions || {};
    const rem = remedies || {};
    return (codes || []).map(c => `<span class="code ${warn ? 'warn' : ''}"><b>${warn ? '!' : ''}${escapeHtml(c)}</b>` +
      `<span class="desc">${escapeHtml(desc[c] || '')}</span>` +
      (rem[c] ? `<span class="fix">fix: ${escapeHtml(rem[c])}</span>` : '') + '</span>').join('');
  }

  /** `value` when it is an array, else an empty one: a document need not be one of ours. */
  function list(value) { return Array.isArray(value) ? value : []; }

  /** Shared memory of the environment transport_viz ran in (the `shm` object), as HTML. */
  function shmText(shm, descriptions, remedies, profile) {
    if (!shm || !shm.available) return '';
    const stale = shm.stale_segments + shm.stale_ports;
    const desc = descriptions || {};
    const rem = remedies || {};
    const tip = w => (desc[w] || '') + (rem[w] ? ` Fix: ${rem[w]}` : '');
    // the profile's SHM segment (#252, `host.profile`) that no longer fits
    const segment = profile && typeof profile === 'object' ? profile.shm_segment_bytes : null;
    const note = w => (w === 'shm-nearly-full' && Number.isFinite(segment) && Number.isFinite(shm.free_bytes) && segment > shm.free_bytes ?
      `: less is free than one SHM segment of the profile (${escapeHtml(humanBytes(segment, 'B'))})` : '');
    const warnings = list(shm.warnings).map(w => `<span class="code warn" title="${escapeHtml(tip(w))}"><b>!${escapeHtml(w)}</b></span>${note(w)}`).join(' ');
    return `shared memory: ${escapeHtml(shm.path)} ${humanBytes(shm.used_bytes, 'B')} used of ${humanBytes(shm.total_bytes, 'B')}` +
      ` · Fast DDS ${humanBytes(shm.fastdds_bytes, 'B')} in ${shm.segments} segment(s), ${shm.ports} port(s), ${shm.datasharing_histories} data-sharing histor${shm.datasharing_histories === 1 ? 'y' : 'ies'}` +
      (shm.datasharing_notifications ? `, ${shm.datasharing_notifications} data-sharing notification(s)` : '') +
      (stale ? ` (${stale} stale)` : '') + (shm.nodes_visible === false ? ' · nodes in another IPC namespace' : '') +
      (warnings ? ` ${warnings}` : '');
  }

  /**
   * The kernel counters of the network namespace transport_viz ran in (#252, the `host`
   * object), as HTML; '' for a document without it. A null is unknown and reads n/a, never 0.
   * Only an overflow laid to a participant names one; the counters are of every program.
   */
  function hostText(host, descriptions, remedies) {
    if (!host || typeof host !== 'object') return '';
    const number = n => (Number.isFinite(n) ? String(n) : 'n/a');
    const value = (section, key) => number(host[section] && host[section][key]);
    // without IPv6 its counters are not mentioned, unless the document says some are unknown
    const someUnknown = list(host.warnings).includes('host-counters-unreadable');
    const counts = (section, key) => {
      const v6 = value(`${section}6`, key);
      return value(section, key) + (v6 === 'n/a' && !someUnknown ? '' : ` (IPv6 ${v6})`);
    };
    const desc = descriptions || {};
    const rem = remedies || {};
    const tip = w => (desc[w] || '') + (rem[w] ? ` Fix: ${rem[w]}` : '');
    const text = s => (typeof s === 'string' && s ? s : 'n/a');
    const lost = list(host.overflows).filter(o => o && typeof o === 'object').map(o => {
      const nodes = list(o.nodes).filter(n => typeof n === 'string' && n).join(', ') || `participant ${text(o.guid_prefix)}`;
      return `${nodes} lost at least ${number(o.drops)} datagram(s) on ${text(o.kind)} port ${number(o.port)}`;
    }).join('; ');
    // the socket buffers the profile requests above the kernel's maximum, as the CLI's profile_excess_text()
    const profile = host.profile && typeof host.profile === 'object' ? host.profile : {};
    const sysctl = host.sysctl && typeof host.sysctl === 'object' ? host.sysctl : {};
    const capped = (r, m) => Number.isFinite(r) && Number.isFinite(m) && r > 0 && r > m;
    const excess = [['receive', profile.receive_buffer_bytes, 'rmem_max', sysctl.rmem_max], ['send', profile.send_buffer_bytes, 'wmem_max', sysctl.wmem_max]]
      .filter(([, r, , m]) => capped(r, m)).map(([w, r, n, m]) => `${w} ${r} > ${n} ${m}`).join(', ');
    // the whitelist entries no interface of the host has, as the CLI's whitelist_unknown_text(): an address as it is, a name by its position
    const entries = profile.whitelist_entries;
    const unknown = list(profile.whitelist_unknown).filter(e => e && typeof e === 'object' && Number.isInteger(e.position) && e.position > 0)
      .map(e => (typeof e.address === 'string' && e.address ? e.address : `entry ${e.position}` + (Number.isInteger(entries) ? ` of ${entries}` : ''))).join(', ');
    // the pairs whose datagrams leave in 8 or more IP fragments, as the CLI's fragmentation_text(); the interface is never named
    const heavy = list(host.fragmentation).filter(f => f && typeof f === 'object' && Number.isInteger(f.ip_fragments) && f.ip_fragments >= 8);
    const most = heavy.reduce((a, f) => (!a || f.ip_fragments > a.ip_fragments ? f : a), null);
    const fragments = most ? `${heavy.length} pair(s), the most about ${number(most.sample_bytes)} B in ${number(most.ip_fragments)} IP fragments at MTU ${number(most.mtu)}` : '';
    const note = { 'udp-receive-buffer-overflow': lost, 'ip-reassembly-failed': 'may not be DDS traffic', 'host-counters-unreadable': 'n/a is unknown, not 0', 'socket-buffer-too-small': 'the kernel caps the request, the sockets get less', 'interface-whitelist-unknown': 'no interface here has the entry, Fast DDS leaves it out', 'udp-fragmentation-heavy': 'one lost fragment loses the whole datagram', 'multicast-unavailable': 'SIMPLE discovery finds other hosts by multicast' };
    // the interfaces that carry multicast, said with the code only, as the CLI's multicast_text(); never named
    const multicast = list(host.warnings).includes('multicast-unavailable') ? `${Number.isInteger(host.multicast_interfaces) ? host.multicast_interfaces : 0}` : '';
    const warnings = list(host.warnings).map(w =>
      `<span class="code warn" title="${escapeHtml(tip(w))}"><b>!${escapeHtml(w)}</b></span>` + (own(note, w) ? `: ${escapeHtml(note[w])}` : '')).join(' · ');
    const others = host.other_host_participants;
    return escapeHtml(`host: the tool's network namespace over ${Number.isFinite(host.window_s) ? host.window_s.toFixed(1) : 'n/a'} s` +
      ` · UDP receive-buffer drops ${counts('udp', 'rcvbuf_errors')}, send-buffer errors ${counts('udp', 'sndbuf_errors')}` +
      `, failed IP reassemblies ${counts('ip', 'reasm_fails')} · net.core.rmem_max ${value('sysctl', 'rmem_max')}` +
      (excess ? ` · profile requests ${excess}` : '') +
      (unknown ? ` · unknown in the profile's interface whitelist: ${unknown}` : '') +
      (fragments ? ` · UDP datagrams in many IP fragments: ${fragments}` : '') +
      (multicast ? ` · interfaces that carry multicast: ${multicast}` : '') +
      ` · sockets of ${number(host.participants_checked)} of ${number(host.participants_checked + host.participants_unchecked)} participant(s) checked` +
      (others ? `; ${number(others)} on another host id` : '')) + (warnings ? ` · ${warnings}` : '');
  }

  /**
   * What the split verdicts saw of an endpoint's participant in shared memory (#125): its
   * `participants` entry as one line, '' when the document has no such section or entry.
   * Ports read "7417 held", with "(2 participants)" where the number is announced by more
   * than one, "(no proof)" where only its ros_discovery_info reader has it and "(held twice)"
   * where its process and another hold its lock in the tool's IPC namespace (#616).
   */
  function participantShmText(doc, prefix) {
    const p = ((doc && doc.participants) || []).find(x => x.guid_prefix === prefix);
    if (!p) return '';
    const ports = (p.shm_ports || []).map(sp => `${sp.port} ${sp.lock}` +
      (sp.announced_by > 1 ? ` (${sp.announced_by} participants)` : '') + (sp.proof ? '' : ' (no proof)') +
      (sp.held_twice ? ' (held twice)' : ''));
    return `${p.shm_visibility}${p.own ? ' (the tool\'s own)' : ''}` + (ports.length ? ` · ports ${ports.join(', ')}` : ' · no SHM port');
  }

  /**
   * The endpoint panel's data-sharing row (#163): the writer's history size in the tool's
   * /dev/shm, a reader's notification segment, and whether the segment the split verdicts
   * look for is there. '' when the document says nothing (no size, no visibility or
   * `unprobed`: a document before #163 or an endpoint without data-sharing).
   * `isWriter` names the segment when there is no size to show.
   */
  function datasharingText(ep, isWriter) {
    if (!ep) return '';
    const bytes = typeof ep.datasharing_history_bytes === 'number' ? `history ${humanBytes(ep.datasharing_history_bytes, 'B')} in /dev/shm` : '';
    const v = ep.datasharing_segment_visibility;
    if (!v || v === 'unprobed') return bytes;
    const segment = isWriter ? 'history segment' : 'notification segment';
    return bytes ? `${bytes} · segment ${v}` : `${segment} ${v}`;
  }

  /**
   * The `stats` object as the meta line shows it: what arrived, and what never did (#134).
   * The loss is cumulative over the run, and a pair can show no measurement because of it.
   */
  /**
   * The endpoint panel's type-hash row (#85): `{short, full}` of the REP-2011 hash the
   * endpoint announces, null when it announces none (ROS 2 Humble, a non-ROS participant,
   * a document before #85). `short` is what the row shows, `full` its title.
   */
  function typeHashText(ep) {
    const full = (ep && ep.type_hash) || '';
    if (!full) return null;
    const prefix = 'RIHS01_';
    const hex = full.startsWith(prefix) ? full.slice(prefix.length) : full;
    return { short: hex.slice(0, 8), full };
  }

  /**
   * The endpoint panel's row on an unbounded type (#251): the members that keep Fast DDS from
   * using data-sharing, '' when the type is bounded or not known. The tool lists the first 8.
   */
  function unboundedText(ep) {
    const members = ep && ep.type_bounded === false && ep.type_unbounded_members;
    return Array.isArray(members) ? members.join(', ') : '';
  }

  /**
   * The `stats` object as one line for the meta bar, warnings as tooltips like shmText.
   * `lost` is what never reached the tool (#134); `samples_lost_at_start` is the normal
   * burst from before the readers matched and stays out of it. Whether the loss cost a
   * measurement is the tool's call (#147): the marker follows `stats.warnings`, never the
   * numbers, so a lost count without a marker is a loss that did no harm.
   */
  function statsText(stats, descriptions, remedies) {
    if (!stats || !stats.enabled) return 'no statistics';
    const desc = descriptions || {};
    const rem = remedies || {};
    const tip = w => (desc[w] || '') + (rem[w] ? ` Fix: ${rem[w]}` : '');
    // HISTORY_LATENCY is received best-effort (#141): its gaps coarsen LATENCY, they do not
    // cost a pair its measurement, so they are named apart and raise no warning.
    const lostLatency = stats.samples_lost_latency || 0;
    const lostCounters = Math.max((stats.samples_lost || 0) - lostLatency, 0);
    const lost = lostCounters + (stats.samples_rejected || 0);
    const warnings = list(stats.warnings).map(
      w => ` <span class="code warn" title="${escapeHtml(tip(w))}"><b>!${escapeHtml(w)}</b></span>`).join('');
    return escapeHtml(`statistics: ${stats.samples} samples` + (lost ? `, ${lost} lost` : '') +
      (lostLatency ? `, ${lostLatency} latency lost` : '')) + warnings;
  }

  // ---------------------------------------------------------------- comparing two documents
  //
  // A port of the C++ pair_state() / diff_snapshots() (decision.cpp): the same `changes`
  // object as `transport_viz diff --json` and `--watch --json`, so that a document carrying
  // one (from the CLI or a live frame) and two documents compared here look the same.

  /** Identity of a pair as the `changes` object names it. */
  function pairKey(topic, pair) {
    return { topic: topic.topic, writer_guid: pair.writer_guid, reader_guid: pair.reader_guid,
      writer_node: pair.writer_node || '', reader_node: pair.reader_node || '' };
  }

  /** String form of a key, for Maps. */
  function keyId(k) { return `${k.topic}|${k.writer_guid}|${k.reader_guid}`; }

  const locatorId = l => ({ kind: l.kind, address: l.address, port: l.port });

  /** The part of a pair whose change is worth highlighting (C++ PairState; counters are left out). */
  function pairState(pair) {
    const m = pair.measured || {};
    return {
      transport: pair.transport, confidence: pair.confidence,
      measured: [...(m.transports || [])],
      locator: pair.locator ? locatorId(pair.locator) : null,
      measured_locators: (m.locators || []).map(locatorId),
      warnings: [...(pair.warnings || [])],
    };
  }

  function sameLocator(a, b, ignorePorts) {
    if (!a || !b) return a === b;
    return a.kind === b.kind && a.address === b.address && (ignorePorts || a.port === b.port);
  }

  /** PairState equality; the node key ignores the port numbers a restart renumbers. */
  function sameState(a, b, ignorePorts) {
    return a.transport === b.transport && a.confidence === b.confidence &&
      a.measured.length === b.measured.length && a.measured.every((t, i) => t === b.measured[i]) &&
      sameLocator(a.locator, b.locator, ignorePorts) &&
      a.measured_locators.length === b.measured_locators.length &&
      a.measured_locators.every((l, i) => sameLocator(l, b.measured_locators[i], ignorePorts)) &&
      a.warnings.length === b.warnings.length && a.warnings.every((w, i) => w === b.warnings[i]);
  }

  const byteOrder = (a, b) => (a < b ? -1 : a > b ? 1 : 0);
  const compareKeys = (a, b) => byteOrder(a.topic, b.topic) || byteOrder(a.writer_guid, b.writer_guid) || byteOrder(a.reader_guid, b.reader_guid);

  /**
   * The pairs of a document keyed for comparison: by GUIDs, or by node names (`node#<n>`,
   * the n-th endpoint of that node on the topic in GUID order; `guid:<guid>` without a
   * node name), sorted like the C++ std::map so the output order matches the binary's.
   */
  function keyedPairs(doc, key) {
    const out = [];
    forEachIdent(doc, key, (t, p, real, ident) => out.push({ ident, key: real, state: pairState(p) }));
    out.sort((a, b) => compareKeys(a.ident, b.ident));
    return out;
  }

  /** Call fn(topic, pair, key, ident) for every pair of `doc`, ident as keyedPairs() makes it. */
  function forEachIdent(doc, key, fn) {
    for (const t of doc.topics) {
      const byNode = new Map();
      if (key === 'node') {
        for (const ep of [...t.writers, ...t.readers]) {
          if (ep.node) { if (!byNode.has(ep.node)) byNode.set(ep.node, []); byNode.get(ep.node).push(ep.guid); }
        }
        for (const guids of byNode.values()) guids.sort(byteOrder);
      }
      const identity = (guid, node) => node ? `${node}#${byNode.get(node).indexOf(guid)}` : `guid:${guid}`;
      for (const p of t.pairs) {
        const real = pairKey(t, p);
        const ident = key === 'node'
          ? { topic: t.topic, writer_guid: identity(p.writer_guid, real.writer_node), reader_guid: identity(p.reader_guid, real.reader_node) }
          : real;
        fn(t, p, real, ident);
      }
    }
  }

  /**
   * Compare two documents: the `changes` object of `transport_viz diff --json` (`key` =
   * 'node', the default, or 'guid'). Added and changed pairs carry the after document's
   * GUIDs, removed pairs the before document's; changed_pairs[].from names the before GUIDs.
   */
  function diffDocuments(before, after, key = 'node') {
    const prev = new Map(keyedPairs(before, key).map(e => [keyId(e.ident), e]));
    const cur = keyedPairs(after, key);
    const changes = { key, before: { observed_at: before.observed_at, domain: before.domain }, added_pairs: [], removed_pairs: [], changed_pairs: [] };
    const seen = new Set();
    for (const e of cur) {
      const id = keyId(e.ident);
      seen.add(id);
      const p = prev.get(id);
      if (!p) changes.added_pairs.push(e.key);
      else if (!sameState(p.state, e.state, key === 'node')) {
        changes.changed_pairs.push({ ...e.key, from: { ...p.state, writer_guid: p.key.writer_guid, reader_guid: p.key.reader_guid }, to: e.state });
      }
    }
    for (const [id, p] of prev) if (!seen.has(id)) changes.removed_pairs.push(p.key);
    return changes;
  }

  /** What changed between two pair states, e.g. "transport SHM → UDPv4, warnings [] → [x]". */
  function changeText(from, to) {
    const loc = l => (l ? `${l.kind}${l.address ? ' ' + l.address : ''}:${l.port}` : 'none');
    const list = a => `[${a.join(', ')}]`;
    const parts = [];
    if (from.transport !== to.transport) parts.push(`transport ${from.transport} → ${to.transport}`);
    if (from.confidence !== to.confidence) parts.push(`confidence ${from.confidence} → ${to.confidence}`);
    if (from.measured.join() !== to.measured.join()) parts.push(`measured ${list(from.measured)} → ${list(to.measured)}`);
    if (loc(from.locator) !== loc(to.locator)) parts.push(`locator ${loc(from.locator)} → ${loc(to.locator)}`);
    const mls = a => a.map(loc).join(', ');
    if (mls(from.measured_locators) !== mls(to.measured_locators)) parts.push(`measured locators [${mls(from.measured_locators)}] → [${mls(to.measured_locators)}]`);
    if (from.warnings.join() !== to.warnings.join()) parts.push(`warnings ${list(from.warnings)} → ${list(to.warnings)}`);
    return parts.join(', ');
  }

  /** "+2 pairs  -1 pair  ~1 changed" like the CLI's `changes:` line, or "none". */
  function changesSummary(c) {
    if (!c) return '';
    const n = (list, sign, word) => list.length ? `${sign}${list.length} ${word}` : '';
    const parts = [
      n(c.added_pairs, '+', c.added_pairs.length === 1 ? 'pair' : 'pairs'),
      n(c.removed_pairs, '-', c.removed_pairs.length === 1 ? 'pair' : 'pairs'),
      n(c.changed_pairs, '~', 'changed'),
    ].filter(Boolean);
    return parts.length ? parts.join('  ') : 'none';
  }

  /**
   * Marks and ghosts of a `changes` object, as the viewer draws them: marks = Map(keyId ->
   * {mark: '+'|'~', from}), ghosts = the removed pairs, each with the transport and type it
   * had when `before` (the before document) is at hand.
   */
  function decorations(changes, before) {
    const marks = new Map();
    const ghosts = [];
    if (!changes) return { marks, ghosts };
    for (const k of changes.added_pairs) marks.set(keyId(k), { mark: '+', from: null });
    for (const c of changes.changed_pairs) marks.set(keyId(c), { mark: '~', from: c.from });
    const beforePairs = new Map();
    if (before) for (const t of before.topics) for (const p of t.pairs) beforePairs.set(keyId(pairKey(t, p)), { topic: t, pair: p });
    for (const k of changes.removed_pairs) {
      const was = beforePairs.get(keyId(k));
      ghosts.push({ key: k, id: `ghost|${keyId(k)}`, topic: was ? was.topic : null, pair: was ? was.pair : null });
    }
    return { marks, ghosts };
  }

  /**
   * Live mode: every mark and ghost stays `hold` frames after its change, like the CLI's
   * three frames. `prev` is the previous hold state (or null), `changes` the new frame's.
   */
  function holdChanges(prev, changes, before, hold = 3) {
    const marks = new Map();
    const ghosts = new Map();
    if (prev) {
      for (const [id, m] of prev.marks) if (m.ttl > 1) marks.set(id, { ...m, ttl: m.ttl - 1 });
      for (const [id, g] of prev.ghosts) if (g.ttl > 1) ghosts.set(id, { ...g, ttl: g.ttl - 1 });
    }
    const now = decorations(changes, before);
    for (const [id, m] of now.marks) { marks.set(id, { ...m, ttl: hold }); ghosts.delete(`ghost|${id}`); }
    for (const g of now.ghosts) { ghosts.set(g.id, { ...g, ttl: hold }); marks.delete(keyId(g.key)); }
    return { marks, ghosts };
  }

  /** Marks / ghosts of a hold state in the shape decorations() returns. */
  function heldDecorations(hold) {
    return hold ? { marks: hold.marks, ghosts: [...hold.ghosts.values()] } : { marks: new Map(), ghosts: [] };
  }

  /** The visible pairs that carry a mark (`changes only`). */
  function markedPairs(pairs, marks) {
    return pairs.filter(vp => marks.has(keyId(pairKey(vp.topic, vp.pair))));
  }

  /** Keep only the nodes that a visible pair or ghost touches (`changes only`). */
  function pruneNodes(model, pairs, ghostNodes) {
    const keep = new Set(ghostNodes);
    for (const vp of pairs) { keep.add(vp.writerNode); keep.add(vp.readerNode); }
    keepServers(model, keep);
    const nodes = new Map([...model.nodes].filter(([id]) => keep.has(id)));
    const hosts = model.hosts.map(h => ({ ...h, nodes: h.nodes.filter(n => keep.has(n.id)) })).filter(h => h.nodes.length);
    return { ...model, nodes, hosts };
  }

  /** A kept client keeps its Discovery Server in view (#86). */
  function keepServers(model, keep) {
    for (const id of [...keep]) {
      const n = model.nodes.get(id);
      if (n) for (const s of serversOf(n)) if (model.nodes.has(s)) keep.add(s);
    }
  }

  // ---------------------------------------------------------------- problems (#256)
  //
  // The codes of a document grouped by code, as `transport_viz doctor --all <document>` counts
  // them. Which code counts for a pair (`problem_codes`) and how bad it is
  // (`reason_code_severities`) are read from the document, which the binary wrote from the
  // table doctor uses: no code and no rule about codes is known here.

  const SEVERITY_RANK = new Map([['error', 3], ['warning', 2], ['info', 1]]);
  const KIND_RANK = new Map([['warning', 2], ['reason', 1]]);   // of a document without severities
  const own = (o, k) => (o && Object.prototype.hasOwnProperty.call(o, k) ? o[k] : undefined);

  /** Whether the document says what doctor counts (#256); false for one written before that. */
  function hasSeverities(doc) {
    const sev = doc && doc.reason_code_severities;
    return !!sev && typeof sev === 'object' && doc.topics.every(t => t.pairs.every(p => Array.isArray(p.problem_codes)));
  }

  /** The severity the document gives a code; `info` for one it does not list, as doctor does. */
  function severityOf(doc, code) { return own(doc.reason_code_severities, code) || 'info'; }

  /** Codes of the environment the tool ran in: no pair and no topic of theirs. */
  function environmentCodes(doc) {
    return [doc.shm, doc.host, doc.stats, doc.discovery_load].flatMap(section => list(section && section.warnings));
  }

  /**
   * The problems of `doc` over `pairs` (entries of buildModel().pairs), in doctor's order:
   * severity, pairs, topics, code. The reasons of topics without pairs follow `filter`'s
   * topic and hideInternal only; without a filter every topic counts.
   *
   * {legacy, problems: [{code, severity, kind, pairs, topics, environment, ids}], pairs,
   * totalPairs, complete}: `ids` are the pairs' model ids, `complete` is whether nothing of
   * the document is out of view, so that the counts are those of `doctor --all` on it.
   * A `legacy` document has no severities: its raw reasons and warnings are grouped, `kind`
   * ('warning' | 'reason') says where a code was found and `severity` is null.
   */
  function problemsOf(doc, pairs, filter) {
    const legacy = !hasSeverities(doc);
    const acc = new Map();
    const entry = (code, kind) => {
      let e = acc.get(code);
      if (!e) acc.set(code, e = { code, severity: legacy ? null : severityOf(doc, code), kind: legacy ? kind : null, pairs: 0, topicSet: new Set(), environment: false, ids: new Set() });
      else if (legacy && KIND_RANK.get(kind) > KIND_RANK.get(e.kind)) e.kind = kind;
      return e;
    };
    for (const vp of pairs) {
      const p = vp.pair;
      // a code counts once per pair, also one among both its reasons and its warnings
      const codes = new Map((legacy ? p.reasons || [] : p.problem_codes).map(c => [String(c), 'reason']));
      if (legacy) for (const c of p.warnings || []) codes.set(String(c), 'warning');
      for (const [c, kind] of codes) {
        const e = entry(c, kind);
        e.pairs++;
        e.ids.add(vp.id);
        e.topicSet.add(vp.topic.topic);
      }
    }
    const re = filter ? filterRegex(filter.topic) : null;
    let totalPairs = 0;
    let complete = true;
    for (const t of doc.topics) {
      totalPairs += t.pairs.length;
      const codes = t.unmatched_reasons || [];
      if (!codes.length) continue;
      if (filter && ((filter.hideInternal && isInternalTopic(t)) || (re && !re.test(t.topic)))) { complete = false; continue; }
      for (const c of codes) entry(String(c), 'reason').topicSet.add(t.topic);
    }
    for (const c of environmentCodes(doc)) entry(String(c), 'warning').environment = true;
    // a severity this viewer does not know comes first: it is never dropped
    const rank = e => (legacy ? KIND_RANK.get(e.kind) : SEVERITY_RANK.get(e.severity) || 4);
    const problems = [...acc.values()].map(({ topicSet, ...e }) => ({ ...e, topics: [...topicSet].sort(byteOrder) }))
      .sort((a, b) => rank(b) - rank(a) || b.pairs - a.pairs || b.topics.length - a.topics.length || byteOrder(a.code, b.code));
    return { legacy, problems, pairs: pairs.length, totalPairs, complete: complete && pairs.length === totalPairs };
  }

  /** Every code problemsOf() would list for the whole document, with its severity or kind: Map(code -> {severity, kind}). */
  function problemCodes(doc) {
    const legacy = !hasSeverities(doc);
    const out = new Map();
    const add = (codes, kind) => {
      for (const x of codes || []) {
        const c = String(x);
        const e = out.get(c);
        if (!e) out.set(c, { severity: legacy ? null : severityOf(doc, c), kind: legacy ? kind : null });
        else if (legacy && KIND_RANK.get(kind) > KIND_RANK.get(e.kind)) e.kind = kind;
      }
    };
    for (const t of doc.topics) {
      for (const p of t.pairs) {
        if (legacy) { add(p.reasons, 'reason'); add(p.warnings, 'warning'); } else add(p.problem_codes);
      }
      add(t.unmatched_reasons, 'reason');
    }
    add(environmentCodes(doc), 'warning');
    return out;
  }

  /**
   * Which codes `after` has and `before` had not (`added`, a Set) and the reverse (`removed`,
   * Map(code -> {severity, kind}) as `before` gave it), over the whole documents. null when
   * only one of them has severities: what they list as problems is not comparable.
   */
  function diffProblems(before, after) {
    if (hasSeverities(before) !== hasSeverities(after)) return null;
    const was = problemCodes(before);
    const is = problemCodes(after);
    return { added: new Set([...is.keys()].filter(c => !was.has(c))), removed: new Map([...was].filter(([c]) => !is.has(c))) };
  }

  /** Live mode: diffProblems' marks stay `hold` frames, as holdChanges' do. `added` and `removed` are Maps here. */
  function holdProblems(prev, before, after, hold = 3) {
    const added = new Map();
    const removed = new Map();
    const now = before ? diffProblems(before, after) : null;
    if (prev && !(before && !now)) {
      for (const [c, m] of prev.added) if (m.ttl > 1) added.set(c, { ...m, ttl: m.ttl - 1 });
      for (const [c, m] of prev.removed) if (m.ttl > 1) removed.set(c, { ...m, ttl: m.ttl - 1 });
    }
    if (now) {
      for (const c of now.added) { added.set(c, { ttl: hold }); removed.delete(c); }
      for (const [c, m] of now.removed) { removed.set(c, { ...m, ttl: hold }); added.delete(c); }
    }
    return { added, removed };
  }

  const count = v => (Number.isInteger(v) && v >= 0 ? v : null);
  const plural = (n, one) => `${n === null ? 'n/a' : n} ${one}${n === 1 ? '' : 's'}`;

  /** The four parts of a DiscoveryTraffic as rates over `window` seconds, '' when one is missing. */
  function trafficText(t, window) {
    if (!t || !(window > 0) || !Number.isFinite(window)) return '';
    const parts = ['multicast', 'unicast', 'to_tool', 'other'].map(k => t[k] && t[k].bytes);
    if (!parts.every(b => Number.isFinite(b) && b >= 0)) return '';
    const rate = b => humanBytes(b / window, 'B/s');
    const [multicast, unicast, tool, other] = parts;
    return `${rate(multicast + unicast)} (multicast ${rate(multicast)}), to the tool ${rate(tool)}, other ${rate(other)}`;
  }

  /** The `discovery_load{}` of a document (#253) as one line, '' for a document without it. */
  function discoveryLoadText(doc) {
    const load = doc && doc.discovery_load;
    if (!load || typeof load !== 'object') return '';
    const protocols = load.protocols && typeof load.protocols === 'object' ? Object.entries(load.protocols) : [];
    const names = protocols.map(([k, n]) => (protocols.length > 1 ? `${count(n) === null ? 'n/a' : n} ` : '') + (k || 'type not announced'));
    let s = `discovery: ${plural(count(load.participants), 'participant')}`;
    if (names.length) s += ` (${names.join(', ')})`;
    if (count(load.processes) !== null && count(load.hosts) !== null) {
      s += ` in ${load.processes} process${load.processes === 1 ? '' : 'es'} on ${plural(load.hosts, 'host')}`;
    }
    s += `, ${plural(count(load.participant_pairs), 'pair')}, ${plural(count(load.endpoints), 'endpoint')}`;
    const t = load.traffic;
    if (!t || typeof t !== 'object') {
      return s + (doc.stats && doc.stats.enabled === true && load.participants > 0 ? ' · metatraffic not measured: no participant reports RTPS_SENT' : '');
    }
    const text = trafficText(t, t.window_s);
    if (!text) return s;
    s += ` · metatraffic ${t.lower_bound ? 'at least ' : ''}${text} over ${t.window_s.toFixed(1)} s`;
    if (t.participants_reporting < load.participants) s += `, ${t.participants_reporting} of ${load.participants} reporting`;
    return s;
  }

  /** What one participant sent (#253), '' when it is not known. */
  function participantTrafficText(p, doc) {
    const t = doc && doc.discovery_load && doc.discovery_load.traffic;
    return t ? trafficText(p && p.discovery_traffic, t.window_s) : '';
  }

  /** The header line of discovery: how it was observed (#86, nothing for SIMPLE) and its load (#253). */
  function discoveryText(doc) {
    return [observerText(doc), discoveryLoadText(doc)].filter(Boolean).join(' · ');
  }

  /**
   * discoveryText() as HTML with the warnings of `discovery_load` (#253) after it, as the CLI
   * prints them under its line; '' when there is neither.
   */
  function discoveryHtml(doc, descriptions, remedies) {
    const desc = descriptions || {};
    const rem = remedies || {};
    const tip = w => (own(desc, w) || '') + (own(rem, w) ? ` Fix: ${own(rem, w)}` : '');
    const note = {
      'discovery-participants-high': '40 or more SIMPLE participants, each discovers every other one',
      'discovery-multicast-over-wifi': 'SIMPLE participants of this host use multicast discovery on a Wi-Fi interface',
      'discovery-traffic-dominant': 'more metatraffic than everything else the nodes sent, 10 kB/s or more',
    };
    const load = doc && doc.discovery_load;
    const warnings = list(load && typeof load === 'object' && load.warnings).map(String).map(w =>
      `<span class="code warn" title="${escapeHtml(tip(w))}"><b>!${escapeHtml(w)}</b></span>` + (own(note, w) ? `: ${escapeHtml(note[w])}` : ''));
    return [escapeHtml(discoveryText(doc)), ...warnings].filter(Boolean).join(' · ');
  }

  function observerText(doc) {
    const d = doc && doc.discovery;
    if (!d || !d.observer_protocol || d.observer_protocol === 'SIMPLE') return '';
    const locator = l => `${l.kind} ${l.address}:${l.port}`;
    let s = `observed as ${d.observer_protocol}`;
    if (d.easy_mode) s += ` (Easy Mode, ROS2_EASY_MODE=${d.easy_mode})`;
    else if (d.discovery_servers && d.discovery_servers.length) s += ` of ${d.discovery_servers.map(locator).join(', ')}`;
    return s;
  }

  // ---------------------------------------------------------------- decision path (#257)

  /**
   * The steps `pair`'s codes prove the tool to have taken, by the `decision_rules` table of the
   * document; null without a table this viewer can read. decision_path() of decision.cpp is the
   * same walk (web/test/fixtures/decision_path/). An outcome without codes is taken when no
   * other is proven, which holds only because the table and the codes are of one binary.
   *
   * `asked`: [{step, outcome, codes}] in order, `unknown` the step whose outcome the codes do
   * not tell (null when the path is complete), `end` the transport predicted (null without
   * one), `endCodes` the codes about it, `rest` the codes nothing here accounts for.
   */
  function decisionPath(doc, pair) {
    const rules = doc && doc.decision_rules;
    if (!rules || rules.version !== 1 || !Array.isArray(rules.steps) || !pair) return null;
    return walkRules(rules, pair);
  }

  /**
   * The same walk through `decision_rules.measured` (#309), as measured_path() of decision.cpp
   * (web/test/fixtures/decision_path/measured_cases.json): the steps judge_measured() took, and
   * as `end` what the measurement did to the prediction, "confirmed", "replaced" or
   * "unchanged". Null without a measured table this viewer can read; only for a document with
   * statistics, as the binary judges nothing without them.
   */
  function measuredPath(doc, pair) {
    const rules = doc && doc.decision_rules;
    if (!rules || rules.version !== 1 || !pair) return null;
    const measured = rules.measured;
    if (!measured || typeof measured !== 'object' || !Array.isArray(measured.steps)) return null;
    return walkRules(measured, pair);
  }

  /** decisionPath() and measuredPath(): one walk through either table, as walk() of decision.cpp. */
  function walkRules(rules, pair) {
    const codes = [...new Set([...list(pair.reasons), ...list(pair.warnings)])];
    const of = wanted => codes.filter(c => list(wanted).includes(c));
    const claimed = new Set();
    const asked = [];
    const done = (over) => ({ asked, unknown: null, end: null, endCodes: [], ...over, rest: codes.filter(c => !claimed.has(c)) });
    // a code is shown where it is first claimed: the measured end notes and the notes of two
    // steps may name it again
    const claim = found => found.filter(c => !claimed.has(c) && claimed.add(c));
    let id = rules.start;
    while (true) {
      const step = rules.steps.find(s => s && s.id === id);
      if (!step || asked.some(a => a.step === step)) return done({ unknown: step || { id } });
      const outcomes = list(step.outcomes).filter(Boolean);
      const proven = outcomes.filter(o => of(o.codes).length);
      const outcome = proven.length ? proven[0] : outcomes.find(o => Array.isArray(o.codes) && !o.codes.length);
      if (proven.length > 1 || !outcome) return done({ unknown: step });
      asked.push({ step, outcome, codes: [...claim(of(outcome.codes)), ...claim(of(step.notes))] });
      if (outcome.end) return done({ end: outcome.end, endCodes: claim(of(rules.end_notes)) });
      id = outcome.next;
    }
  }

  const FACT_LOCATORS = 6;   // per side; the endpoint blocks of the panel have them all

  /**
   * What the document says of the two endpoints beside a step: [label, text] rows for a fact id
   * of `decision_rules`, none for an id this viewer does not know. Shown, never decided on.
   */
  function pathFacts(fact, vp, doc) {
    const missing = 'not in this document';
    const both = text => [['writer', vp.writer], ['reader', vp.reader]].map(([label, ep]) => [label, (ep && text(ep, label === 'writer')) || missing]);
    const locator = l => `${l.kind}${l.address ? ' ' + l.address : ''}:${l.port}`;
    const hash = v => typeof v === 'string' && v ? `${v.slice(0, 8)}…` : '';
    const some = (items) => items.slice(0, FACT_LOCATORS).join(', ') + (items.length > FACT_LOCATORS ? `, +${items.length - FACT_LOCATORS} more` : '');
    const qos = ep => ep.qos || {};
    const measured = vp.pair && vp.pair.measured;
    switch (fact) {
      case 'type':
        return both(ep => [ep.dds_type, ep.type_hash && `type hash ${typeHashText(ep).short}…`,
          hash(ep.type_information_hash) && `TypeInformation ${hash(ep.type_information_hash)}`,
          hash(ep.type_information_minimal_hash) && `minimal ${hash(ep.type_information_minimal_hash)}`].filter(Boolean).join(', '));
      case 'qos':
        return both(ep => {
          const q = qos(ep);
          return [q.reliability, q.durability, typeof q.deadline_s === 'number' && `deadline ${q.deadline_s} s`, q.liveliness && `liveliness ${q.liveliness}`,
            typeof q.liveliness_lease_s === 'number' && `lease ${q.liveliness_lease_s} s`, q.ownership && `ownership ${q.ownership}`,
            list(q.partitions).length && `partitions [${q.partitions.join(', ')}]`].filter(Boolean).join(', ');
        });
      case 'host_id':
        return both(ep => ep.host_id && `host id ${ep.host_id}${ep.host ? ` (${ep.host})` : ''}`);
      case 'data_sharing':
        return both(ep => qos(ep).data_sharing && qos(ep).data_sharing +
          (list(qos(ep).data_sharing_domain_ids).length ? `, domain ids ${qos(ep).data_sharing_domain_ids.join(', ')}` : '') +
          (ep.type_bounded === true ? ', type bounded' : ep.type_bounded === false ? ', type unbounded' : ''));
      case 'ipc':
        return both((ep, isWriter) => [participantShmText(doc, ep.participant_guid_prefix), datasharingText(ep, isWriter)].filter(Boolean).join(' · '));
      case 'shm_locators':
        return both(ep => ep.unicast_locators && (some([...list(ep.unicast_locators), ...list(ep.multicast_locators)].filter(l => l.kind === 'SHM').map(locator)) || 'none'));
      case 'network_locators': {
        const network = (ep, name) => list(ep && ep[name]).filter(l => l.kind !== 'SHM');
        const sel = vp.pair.locator;
        const selected = (l, multicast) => sel && l.kind === sel.kind && l.address === sel.address && l.port === sel.port && multicast === (sel.multicast === true);
        const at = (name, multicast) => network(vp.reader, name).map(l => ({ first: selected(l, multicast), text: locator(l) + (multicast ? ' (multicast)' : '') + (selected(l, multicast) ? ' (selected by the rules)' : '') }));
        // the selected one first: the list is cut
        const reader = [...at('unicast_locators', false), ...at('multicast_locators', true)];
        const texts = [...reader.filter(l => l.first), ...reader.filter(l => !l.first)].map(l => l.text);
        const kinds = [...new Set([...network(vp.writer, 'unicast_locators'), ...network(vp.writer, 'multicast_locators')].map(l => l.kind))];
        return [
          ['writer', !vp.writer || !vp.writer.unicast_locators ? missing : `announces ${kinds.join(', ') || 'none'}`],
          ['reader', !vp.reader || !vp.reader.unicast_locators ? missing :
            some(texts) || 'none'],
          ['note', 'the first one of a kind the writer announces; Fast DDS may use another of them'],
        ];
      }
      // what the statistics measured of the pair (#309), the facts of `decision_rules.measured`
      case 'stats_writer':
        return [['writer', !measured ? missing : measured.available ? 'publishes statistics' : 'publishes no statistics']];
      case 'delivery':
        // HISTORY_LATENCY of the reader: there also when the writer publishes no statistics
        return [['reader', !measured || typeof measured.delivered !== 'boolean' ? missing : measured.delivered
          ? `delivered${typeof measured.delivered_samples === 'number' ? `, ${measured.delivered_samples} latency samples` : ''}` : 'no delivery measured']];
      case 'traffic':
        return [['writer', !measured || !measured.available || !Array.isArray(measured.transports) ? missing : `to the reader: ${measuredText(measured, vp.pair.reasons)}`]];
      case 'data_count':
        return [['writer', !measured || !measured.available || typeof measured.data_submessages !== 'number' ? missing
          : `${measured.data_submessages} DATA sent through a transport`]];
      default: return [];
    }
  }

  // ---------------------------------------------------------------- verdicts (#299)
  //
  // The simple view's words for a pair: pair_verdict() and the VERDICT cell of the CLI
  // (verdict.cpp, render_table.cpp; web/test/fixtures/verdict/cases.json is checked by both).
  // Which codes count and how bad they are is read from the document, as in problemsOf().

  const LEVEL_RANK = new Map([['ok', 0], ['likely', 1], ['warning', 2], ['error', 3]]);

  /** The short sentence of a code; of one newer than this viewer what the document says, else the code. */
  function codeSentence(code, doc) {
    const known = own(VERDICTS, code);
    if (known) return known;
    const text = own(doc && doc.reason_code_descriptions, code);
    const first = typeof text === 'string' ? text.split(/[.;]\s/)[0].replace(/[.;]$/, '') : '';
    return first || code;
  }

  /** How a pair's data travels, in words; '' for NONE. */
  function transportPhrase(pair) {
    const has = code => list(pair.reasons).includes(code);
    if (pair.transport === 'NONE') return '';
    if (has('intra-process')) return 'inside one process';   // the transport is never used
    const between = has('different-host') ? ' between hosts' : '';
    switch (pair.transport) {
      case 'SHM': return 'shared memory';
      case 'DATA_SHARING': return 'zero-copy (data sharing)';
      case 'UDPv4': case 'UDPv6': return `UDP${between}`;
      case 'TCPv4': case 'TCPv6': return `TCP${between}`;
      default: return String(pair.transport);
    }
  }

  // the codes that stop a pair from communicating, for a document without `problem_codes`
  const STOPS = /^(no-common-transport|qos-incompatible.*|type-.*-mismatch|shm-ipc-namespace-split)$/;
  // what contradicted_by_delivery() of the binary does, for such a document
  const isProof = code => code.endsWith('-but-delivered');
  function contradicted(code, codes) {
    const has = proof => codes.includes(proof);
    if (isProof(code)) return false;
    if (code.startsWith('qos-incompatible')) return has('qos-incompatible-but-delivered');
    if (/^type-(name|information|hash)-mismatch$/.test(code)) return has('type-name-mismatch-but-delivered') || has('type-information-mismatch-but-delivered');
    return code === 'shm-ipc-namespace-split' && has('shm-ipc-namespace-split-but-delivered');
  }

  /**
   * {level: 'ok' | 'likely' | 'warning' | 'error', phrase, findings: [{severity, code, sentence}],
   * notes: [code]}: the findings are what is wrong with the pair, errors first, the notes its
   * `!` codes that are only an info. A document of before severities has no `problem_codes`:
   * its warnings are the findings, and of a NONE pair the reasons that have a sentence.
   */
  function pairVerdict(pair, doc) {
    const legacy = !own(doc, 'reason_code_severities') || !Array.isArray(pair.problem_codes);
    const none = pair.transport === 'NONE';
    const legacyCodes = () => {
      const all = [...(none ? list(pair.reasons).filter(code => own(VERDICTS, code)) : []), ...list(pair.warnings)].map(String);
      // what stops a NONE pair first, the rest is beside it
      const left = all.filter(code => !contradicted(code, all));
      return none ? [...left.filter(code => STOPS.test(code)), ...left.filter(code => !STOPS.test(code))] : left;
    };
    const codes = [...new Set(legacy ? legacyCodes() : list(pair.problem_codes).map(String))];
    const severity = code => (legacy ? 'warning' : severityOf(doc, code));
    // a severity this viewer does not know is never dropped
    const rank = s => SEVERITY_RANK.get(s) || 4;
    const findings = codes.map(code => ({ severity: severity(code), code, sentence: codeSentence(code, doc) }))
      .filter(f => f.severity !== 'info')
      .sort((a, b) => rank(b.severity) - rank(a.severity));
    const notes = legacy ? [] : [...new Set(list(pair.warnings).map(String))].filter(code => severity(code) === 'info');
    let level;
    // NONE with a delivery proof only has the warning that says so
    if (none && (legacy ? !codes.some(isProof) : !findings.length)) level = 'error';
    else if (findings.length) level = findings[0].severity === 'warning' ? 'warning' : 'error';
    else level = pair.confidence === 'likely' ? 'likely' : 'ok';
    return { level, phrase: transportPhrase(pair), findings, notes };
  }

  const LEVEL_TEXT = { ok: 'ok', likely: 'ok?', warning: 'warning', error: 'no communication' };

  /** The verdict of several pairs: the worst decides, with how many of them are as bad. */
  function pairsVerdict(pairs, doc) {
    const verdicts = pairs.map(p => pairVerdict(p, doc));
    if (!verdicts.length) return null;
    const level = verdicts.map(v => v.level).sort((a, b) => LEVEL_RANK.get(b) - LEVEL_RANK.get(a))[0];
    const count = verdicts.filter(v => v.level === level).length;
    let text = LEVEL_TEXT[level];
    if (level === 'ok' || level === 'likely') {
      if (verdicts.every(v => v.phrase === verdicts[0].phrase)) text += `: ${verdicts[0].phrase}`;
    } else if (count < verdicts.length) text += `: ${count} of ${plural(verdicts.length, 'pair')}`;
    return { level, text };
  }

  /** "ok: shared memory", "warning: <its first finding>", … of one pair. */
  function verdictText(v) {
    if (v.level === 'ok' || v.level === 'likely') return `${LEVEL_TEXT[v.level]}: ${v.phrase}`;
    return LEVEL_TEXT[v.level] + (v.findings.length ? `: ${v.findings[0].sentence}` : '');
  }

  /** The side of a pair, by the participant of its GUID: what tells a service's clients apart. */
  const guidPrefix = guid => String(guid).split('|')[0];

  /**
   * The verdict of a table header: of the topic, or of every member of the service or action
   * its group key names. A service whose pairs between a client and a server go one way only
   * is not ok, as in the CLI; of an action the members to the server are only there with --all.
   */
  function topicVerdict(members, doc) {
    const pairs = members.flatMap(t => t.pairs);
    if (!pairs.length) {
      const codes = members.flatMap(t => list(t.unmatched_reasons));
      const code = groupKeyOf(members[0]) ? null : ['no-matching-writer', 'no-matching-reader'].find(c => codes.includes(c));
      return code ? { level: null, text: codeSentence(code, doc) } : null;
    }
    const v = pairsVerdict(pairs, doc);
    if (v.level === 'warning' || v.level === 'error' || !groupKeyOf(members[0])) return v;
    const ways = new Map();   // client and server -> the directions paired between them
    for (const t of members) {
      for (const p of t.pairs) {
        const [client, server] = t.direction === 'to_server' ? [p.writer_guid, p.reader_guid] : [p.reader_guid, p.writer_guid];
        const key = `${guidPrefix(client)}|${guidPrefix(server)}`;
        ways.set(key, (ways.get(key) || new Set()).add(t.direction));
      }
    }
    const lacks = direction => [...ways.values()].some(w => !w.has(direction));
    if (lacks('to_client')) return { level: 'warning', text: 'no way back' };
    if (members[0].kind === 'service' && lacks('to_server')) return { level: 'warning', text: 'no way to the server' };
    return v;
  }

  return { TRANSPORTS, INTERNAL_TOPICS, UNKNOWN_NODE_NAME, isFoldedBufferCompanion, isInternalTopic, normalizeDocument, processKeyOf, ipcOf, IPC_TEXT, SPLIT_CODE, isIpcSplit, buildModel, isDiscoveryServer, isDiscoveryClient, serverNodeId, clientParticipants, serversOf, discoveryText, discoveryHtml, participantTrafficText, filterRegex, visiblePairs, visibleNodesModel, bundle, pairWarns, humanBytes, humanSeconds, measuredText, latencyText, rateText, rateTitle, lossText, topicLatencyText, topicLossText, groupKeyOf, groupTypeOf, groupPairsByTopic, compareCells, escapeHtml, codeListHtml, shmText, hostText, participantShmText, datasharingText, typeHashText, unboundedText, statsText,
    pairKey, keyId, pairState, sameState, forEachIdent, diffDocuments, changeText, changesSummary, decorations, holdChanges, heldDecorations, markedPairs, pruneNodes,
    SEVERITY_RANK, hasSeverities, problemsOf, problemCodes, diffProblems, holdProblems,
    decisionPath, measuredPath, pathFacts,
    LEVEL_RANK, codeSentence, transportPhrase, pairVerdict, pairsVerdict, verdictText, topicVerdict };
});

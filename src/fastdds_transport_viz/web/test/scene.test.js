// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// Unit tests of web/scene.js (run: node --test web/test).
'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const M = require('../model.js');
const S = require('../scene.js');
const sample = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'sample', 'sample.json'), 'utf8'));
M.normalizeDocument(sample);
const model = M.buildModel(sample);

const allFilter = () => ({ topic: '', node: '', transports: new Set(M.TRANSPORTS), hideInternal: true });
const noDeco = () => ({ marks: new Map(), ghosts: [] });
const box = (x, y) => ({ x, y, w: 190, h: 46 });

// ------------------------------------------------------------------ bytes/s of an arrow (#255)

const loc = (kind, port, packets, bytes, address = '127.0.0.1') => ({ kind, address, port, packets, bytes });
let pairNo = 0;
/** A visible pair whose writer is in participant `w` and reader in `r`. */
const vp = (w, r, measured, extra = {}) => {
  const n = ++pairNo;
  const pair = { writer_guid: `${w}|0.0.${n}.3`, reader_guid: `${r}|0.0.${n}.4`, transport: 'UDPv4', confidence: 'certain', warnings: [], reasons: [],
    measured: { available: true, delivered: true, ...measured }, ...extra };
  return { id: String(n), pair, writer: { guid: pair.writer_guid, participant_guid_prefix: w }, reader: { guid: pair.reader_guid, participant_guid_prefix: r } };
};
const edgeOf = (pairs, over = {}) => ({ id: 'e', transport: 'UDPv4', pairs, ...over });
const statsDoc = (over = {}) => ({ stats: { enabled: true }, observation_seconds: 10, ...over });
const rate = (edge, doc = statsDoc()) => S.edgeTraffic(edge, doc).bytesPerS;

test('edgeTraffic: a locator counts once per writer participant, however many pairs share it', () => {
  const l = [loc('UDPv4', 7413, 13, 1704)];
  assert.equal(rate(edgeOf([vp('A', 'B', { locators: l }), vp('A', 'B', { locators: l })])), 170.4);
  // another writer participant has a counter of its own, another port is another locator
  assert.equal(rate(edgeOf([vp('A', 'B', { locators: l }), vp('C', 'B', { locators: l })])), 340.8);
  assert.equal(rate(edgeOf([vp('A', 'B', { locators: [...l, loc('UDPv4', 7415, 1, 296)] })])), 200);
  // the address tells two locators of one port apart
  assert.equal(rate(edgeOf([vp('A', 'B', { locators: [...l, loc('UDPv4', 7413, 1, 296, '10.0.0.1')] })])), 200);
});

test('edgeTraffic: the writer participant is in the GUID when the endpoint does not name it', () => {
  const l = [loc('UDPv4', 7413, 13, 1000)];
  const a = vp('A', 'B', { locators: l }), c = vp('C', 'B', { locators: l });
  a.writer = null;
  c.writer = null;
  assert.equal(rate(edgeOf([a, c])), 200);
});

test('edgeTraffic: the sample talks over one locator on two topics and counts it once', () => {
  const doc = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'sample', 'sample_all.json'), 'utf8'));
  M.normalizeDocument(doc);
  const all = S.visibleScene(M.buildModel(doc), { ...allFilter(), hideInternal: false }, false, noDeco());
  const e = S.sceneEdges(all, doc).find(x => x.source === '/talker' && x.target === '/listener_udp');
  assert.ok(e.pairs.length > 1, 'the fixture must bundle several pairs');
  assert.equal(e.traffic.bytesPerS, 1704 / doc.observation_seconds);
});

test('edgeTraffic: only the arrow\'s own transport counts', () => {
  const both = { locators: [loc('SHM', 8169, 5, 500), loc('UDPv4', 7413, 1000, 90000000)] };
  assert.equal(rate(edgeOf([vp('A', 'B', both)], { transport: 'SHM' })), 50);
  assert.equal(rate(edgeOf([vp('A', 'B', both)], { transport: 'UDPv4' })), 9000000);
  const t = S.edgeTraffic(edgeOf([vp('A', 'B', { locators: [loc('UDPv4', 7413, 5, 500)] })], { transport: 'SHM' }), statsDoc());
  assert.equal(t.bytesPerS, null);
  assert.equal(t.why, 'no SHM packet was counted, only UDPv4');
});

test('edgeTraffic: without locators, measured.bytes once per pair of participants', () => {
  const m = { transports: ['UDPv4'], packets: 13, bytes: 1704 };
  assert.equal(rate(edgeOf([vp('A', 'B', m), vp('A', 'B', m)])), 170.4);
  assert.equal(rate(edgeOf([vp('A', 'B', m), vp('A', 'C', m)])), 340.8);
  // a sum over two transports, or over another one, says nothing of this arrow
  assert.equal(rate(edgeOf([vp('A', 'B', { ...m, transports: ['SHM', 'UDPv4'] })])), null);
  assert.equal(rate(edgeOf([vp('A', 'B', { ...m, transports: ['UDPv4', 'SHM'] })])), null);
  assert.equal(rate(edgeOf([vp('A', 'B', { ...m, transports: ['SHM'] })])), null);
});

test('edgeTraffic: null, never 0, where nothing was measured', () => {
  const l = { locators: [loc('UDPv4', 7413, 13, 1704)] };
  const isNull = (edge, why, doc) => {
    const t = S.edgeTraffic(edge, doc || statsDoc());
    assert.equal(t.bytesPerS, null);
    assert.match(t.why, why);
  };
  isNull(edgeOf([vp('A', 'B', { ...l, available: false })]), /publishes no statistics/);
  isNull(edgeOf([vp('A', 'B', undefined, { measured: undefined })]), /publishes no statistics/);
  isNull(edgeOf([vp('A', 'B', { locators: [loc('UDPv4', 7413, 0, 0)], delivered: true })]), /delivered, but no UDPv4 packet/);
  isNull(edgeOf([vp('A', 'B', { locators: [loc('UDPv4', 7413, 0, 0)], delivered: false }, { reasons: ['intra-process'] })]), /no UDPv4 packet/);
  isNull(edgeOf([vp('A', 'B', { locators: [], transports: [], packets: 0, bytes: 0, delivered: false })]), /no UDPv4 packet/);
  for (const s of [0, undefined, null, NaN]) isNull(edgeOf([vp('A', 'B', l)]), /observation time/, statsDoc({ observation_seconds: s }));
  isNull(edgeOf([vp('A', 'B', l)]), /no statistics/, statsDoc({ stats: { enabled: false } }));
  isNull(edgeOf([vp('A', 'B', l)]), /no statistics/, statsDoc({ stats: undefined }));
  isNull(edgeOf([vp('A', 'B', l)], { ghost: {} }), /not a link/);
  isNull(edgeOf([vp('A', 'B', l)], { client: true }), /not a link/);
  isNull(edgeOf([], {}), /not a link/);
  isNull(edgeOf([vp('A', 'B', l)], { transport: 'NONE' }), /no transport/);
  isNull(edgeOf([vp('A', 'B', { locators: [loc('SHM', 8169, 3, 300)] })], { transport: 'DATA_SHARING' }), /data-sharing/);
  isNull(edgeOf([vp('A', 'B', { locators: [loc('DATA_SHARING', 1, 3, 300)] })], { transport: 'DATA_SHARING' }), /data-sharing/);
});

test('edgeTraffic: a locator without a packet is not measured: idle and lost counters look the same', () => {
  const traffic = (m, edge) => S.edgeTraffic(edgeOf([].concat(m).map(x => vp('A', 'B', x)), edge), statsDoc());
  const silent = { locators: [loc('UDPv4', 7413, 0, 0)], delivered: false };
  assert.equal(traffic(silent).bytesPerS, null);
  assert.equal(traffic(silent).why, 'no UDPv4 packet was counted, which does not tell an idle link from lost counters');
  assert.equal(traffic({ transports: ['UDPv4'], packets: 0, bytes: 0, delivered: false }).bytesPerS, null);
  // the own locator is silent and another transport carried the traffic: the panel names it
  const other = traffic({ locators: [loc('SHM', 8169, 0, 0), loc('UDPv4', 7413, 5, 500)], delivered: false }, { transport: 'SHM' });
  assert.deepEqual([other.bytesPerS, other.why], [null, 'no SHM packet was counted, only UDPv4']);
  // next to a measured pair it only lowers the coverage
  const part = traffic([silent, { locators: [loc('UDPv4', 7415, 5, 500)], delivered: false }]);
  assert.deepEqual([part.bytesPerS, part.measured, part.pairs], [50, 1, 2]);
});

test('edgeTraffic: a counter that cannot be right is not measured', () => {
  const traffic = (ms, doc) => S.edgeTraffic(edgeOf(ms.map(m => vp('A', 'B', m))), doc || statsDoc());
  for (const bytes of [-1, 0, Infinity, NaN, null, undefined, '500']) {
    const bad = { locators: [loc('UDPv4', 7413, 5, bytes)] };
    const t = traffic([bad]);
    assert.deepEqual([t.bytesPerS, t.why], [null, 'the UDPv4 counters of the document are invalid'], String(bytes));
    assert.equal(traffic([{ transports: ['UDPv4'], packets: 5, bytes }]).bytesPerS, null, String(bytes));
    const part = traffic([bad, { locators: [loc('UDPv4', 7415, 5, 500)] }]);
    assert.deepEqual([part.bytesPerS, part.measured, part.pairs], [50, 1, 2], String(bytes));
    // a pair with one good and one bad counter is not covered
    assert.equal(traffic([{ locators: [loc('UDPv4', 7413, 5, bytes), loc('UDPv4', 7415, 5, 500)] }]).bytesPerS, null, String(bytes));
  }
  for (const packets of [-1, Infinity, NaN, undefined]) assert.match(traffic([{ locators: [loc('UDPv4', 7413, packets, 500)] }]).why, /invalid/, String(packets));
  const l = { locators: [loc('UDPv4', 7413, 5, 500)] };
  for (const s of [-1, Infinity]) assert.match(traffic([l], statsDoc({ observation_seconds: s })).why, /observation time/, String(s));
  // each number is finite, the rate is not
  assert.equal(traffic([l], statsDoc({ observation_seconds: 1e-320 })).bytesPerS, null);
});

test('edgeTraffic: a partly measured bundle says how many pairs it covers', () => {
  const t = S.edgeTraffic(edgeOf([vp('A', 'B', { locators: [loc('UDPv4', 7413, 13, 1704)] }), vp('C', 'B', { available: false })]), statsDoc());
  assert.deepEqual([t.bytesPerS, t.measured, t.pairs, t.multicast], [170.4, 1, 2, false]);
});

test('edgeTraffic: a multicast locator is counted and flagged', () => {
  const multicast = a => S.edgeTraffic(edgeOf([vp('A', 'B', { locators: [loc('UDPv4', 7401, 1, 10, a)] })]), statsDoc()).multicast;
  assert.deepEqual(['239.255.0.1', '224.0.0.1', 'ff02::1', '192.168.1.5', '223.0.0.1', '240.0.0.1', 'fe80::1'].map(multicast),
    [true, true, true, false, false, false, false]);
});

test('sceneEdges: the traffic only with a document', () => {
  const sc = S.visibleScene(model, allFilter(), false, noDeco());
  assert.ok(S.sceneEdges(sc).every(e => !('traffic' in e)));
  const on = S.sceneEdges(sc, sample);
  assert.ok(on.every(e => e.traffic));
  assert.ok(on.some(e => e.traffic.bytesPerS > 0) && on.some(e => e.traffic.bytesPerS === null), 'the fixture must hold both');
  assert.deepEqual(on.map(e => e.id), S.sceneEdges(sc).map(e => e.id));
});

test('sceneEdges: warn is the table verdict of a pair of the edge, with or without traffic', () => {
  const sc = S.visibleScene(model, allFilter(), false, noDeco());
  for (const withTraffic of [true, false]) {
    const edges = S.sceneEdges(sc, sample, withTraffic);
    assert.equal(edges.some(e => 'traffic' in e), withTraffic);
    for (const e of edges) {
      const levels = e.pairs.map(p => M.pairVerdict(p.pair, sample).level);
      assert.equal(e.warn, levels.some(l => l === 'warning' || l === 'error'), e.id);
    }
    assert.equal(edges.find(e => e.source === '/talker' && e.target === '/listener_udp').warn, true);
  }
});

test('edgeWidth: 1.5 px up to 1 kB/s, 9 px from 100 MB/s, logarithmic and monotone between', () => {
  const near = (v, w) => assert.ok(Math.abs(S.edgeWidth(v) - w) < 1e-9, `${v}: ${S.edgeWidth(v)} != ${w}`);
  near(1e-3, 1.5);
  near(1e3, 1.5);
  near(1e4, 3);
  near(1e6, 6);
  near(1e8, 9);
  near(1e12, 9);
  let last = -1;
  for (let x = 0; x < 9; x += 0.1) {
    const w = S.edgeWidth(10 ** x);
    assert.ok(x < 3 || x > 8 ? w >= last : w > last, `not monotone at 10^${x}`);
    last = w;
  }
});

test('shortenCurve: the end moves back along the final direction, the rest stays', () => {
  const c = S.edgeCurve(box(0, 0), box(400, 100), 0);
  const s = S.shortenCurve(c, 15);
  assert.deepEqual(s.slice(0, 3), c.slice(0, 3));
  assert.deepEqual(s[3], { x: c[3].x - 15, y: c[3].y });
  const short = [{ x: 0, y: 0 }, { x: 1, y: 0 }, { x: 2, y: 0 }, { x: 5, y: 0 }];
  assert.deepEqual(S.shortenCurve(short, 15), short);
});

test('visibleScene: no filter draws every visible pair and every node', () => {
  const scene = S.visibleScene(model, allFilter(), false, noDeco());
  assert.equal(scene.pairs.length, M.visiblePairs(model, allFilter()).length);
  assert.equal(scene.model.nodes.size, model.nodes.size);
  assert.deepEqual([...scene.marks], []);
  assert.deepEqual(scene.ghosts, []);
});

test('visibleScene: a node filter keeps the matching nodes and their partners only', () => {
  const f = allFilter();
  f.node = '^/listener$';
  const scene = S.visibleScene(model, f, false, noDeco());
  assert.ok(scene.matched('/listener'));
  assert.ok(scene.model.nodes.has('/listener'));
  assert.ok(scene.model.nodes.has('/talker'));
  assert.ok(!scene.model.nodes.has('/bounded_pub'));
  assert.ok(scene.pairs.every(vp => vp.writerNode === '/listener' || vp.readerNode === '/listener'));
});

test('visibleScene: changes only keeps the marked pairs and prunes the nodes to them', () => {
  const full = S.visibleScene(model, allFilter(), false, noDeco());
  const vp = full.pairs.find(p => p.topic.topic === '/chatter');
  const marks = new Map([[M.keyId(M.pairKey(vp.topic, vp.pair)), { mark: '+' }]]);
  const scene = S.visibleScene(model, allFilter(), true, { marks, ghosts: [] });
  assert.equal(scene.pairs.length, 1);
  assert.equal(scene.pairs[0].topic.topic, '/chatter');
  assert.deepEqual([...scene.model.nodes.keys()].sort(), [vp.readerNode, vp.writerNode].sort());
});

test('visibleGhosts: topic, node and transport filters apply to removed pairs', () => {
  const ghosts = [
    { id: 'g1', key: { topic: '/chatter', writer_node: '/talker', reader_node: '/listener' }, pair: { transport: 'SHM' } },
    { id: 'g2', key: { topic: '/rosout', writer_node: '/talker', reader_node: '/listener' }, pair: null },
    { id: 'g3', key: { topic: '/other', writer_node: '/a', reader_node: '/b' }, pair: { transport: 'UDPv4' } },
  ];
  assert.deepEqual(S.visibleGhosts(ghosts, allFilter()).map(g => g.id), ['g1', 'g3']);   // /rosout is internal
  const f = allFilter();
  f.node = 'listener';
  assert.deepEqual(S.visibleGhosts(ghosts, f).map(g => g.id), ['g1']);
  f.node = '';
  f.transports = new Set(['UDPv4']);
  assert.deepEqual(S.visibleGhosts(ghosts, f).map(g => g.id), ['g3']);
});

test('sceneEdges: bundles carry the strongest mark, ghosts become dashed edges, parallel edges get k', () => {
  const scene = S.visibleScene(model, allFilter(), false, noDeco());
  const vp = scene.pairs.find(p => p.topic.topic === '/chatter');
  scene.marks = new Map([[M.keyId(M.pairKey(vp.topic, vp.pair)), { mark: '~' }]]);
  scene.ghosts = [{ id: 'ghost', key: { topic: '/gone', writer_node: vp.writerNode, reader_node: vp.readerNode }, pair: null },
    { id: 'orphan', key: { topic: '/gone', writer_node: '/nowhere', reader_node: vp.readerNode }, pair: null }];
  const edges = S.sceneEdges(scene);
  const marked = edges.find(e => e.pairs.includes(vp));
  assert.equal(marked.mark, '~');
  const ghost = edges.find(e => e.id === 'ghost');
  assert.equal(ghost.mark, '-');
  assert.equal(ghost.transport, 'NONE');
  assert.ok(!edges.some(e => e.id === 'orphan'));
  // ghost and the bundle share source/target: they are spread apart
  assert.notEqual(marked.k, ghost.k);
  assert.equal(marked.k + ghost.k + edges.filter(e => e.source === marked.source && e.target === marked.target && e !== marked && e !== ghost).reduce((a, e) => a + e.k, 0), 0);
  assert.ok(edges.every(e => typeof e.k === 'number'));
});

test('edgeLabel: topic and transport, count for bundles, mark in front', () => {
  const topic = { topic: '/chatter' };
  assert.equal(S.edgeLabel({ pairs: [{ topic }], transport: 'SHM', confidence: 'certain', mark: ' ' }), '/chatter · SHM');
  assert.equal(S.edgeLabel({ pairs: [{ topic }, { topic }], transport: 'UDPv4', confidence: 'likely', mark: '+' }), '+ 2 topics · UDPv4?');
  assert.equal(S.edgeLabel({ ghost: { key: { topic: '/gone' } }, pairs: [], transport: 'NONE', mark: '-' }), '- /gone · removed');
});

test('layout: one column per host, nodes in rows of maxRows, box per host', () => {
  const { pos, hostBoxes, width, height } = S.layout(model);
  assert.equal(hostBoxes.length, model.hosts.length);
  assert.equal(pos.size, model.nodes.size);
  for (const n of model.hosts[0].nodes.slice(0, S.L.maxRows)) assert.equal(pos.get(n.id).x, pos.get(model.hosts[0].nodes[0].id).x);
  assert.ok(width > hostBoxes[hostBoxes.length - 1].x + hostBoxes[hostBoxes.length - 1].w);
  assert.ok(height > S.L.top);
});

// ---------------------------------------------------------------- IPC namespaces and processes (#254)

const inside = (outer, b) => b.x >= outer.x && b.y >= outer.y && b.x + b.w <= outer.x + outer.w && b.y + b.h <= outer.y + outer.h;
const overlap = (a, b) => a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;

/** A model of one host with `[id, process, ipc]` nodes. */
const boxModel = nodes => {
  const list = nodes.map(([id, process_key, ipc]) => ({ id, name: id, process_key, ipc }));
  return { nodes: new Map(list.map(n => [n.id, n])), hosts: [{ label: 'h', nodes: list }], pairs: [],
    processes: new Map(list.filter(n => n.process_key).map(n => [n.process_key, { key: n.process_key, label: n.process_key, ipc: n.ipc }])) };
};

/** What holds for every layout: boxes around their own nodes and none other, nothing overlaps. */
function checkLayout(m) {
  const l = S.layout(m);
  const at = [...m.nodes.values()].map(n => ({ n, p: l.pos.get(n.id) }));
  at.forEach((a, i) => at.slice(i + 1).forEach(b => assert.ok(!overlap(a.p, b.p), `${a.n.id} on ${b.n.id}`)));
  for (const { n, p } of at) {
    assert.ok(l.hostBoxes.some(h => h.host.nodes.includes(n) && inside(h, p)), `${n.id} out of its host`);
    for (const b of l.processBoxes) assert.equal(inside(b, p), b.process.key === n.process_key, `${n.id} in ${b.id}`);
    for (const z of l.zoneBoxes) assert.equal(inside(z, p), z.nodes.includes(n), `${n.id} in ${z.id}`);
  }
  for (const list of [l.processBoxes, l.zoneBoxes, l.hostBoxes]) list.forEach((a, i) => list.slice(i + 1).forEach(b => assert.ok(!overlap(a, b), `${a.id} on ${b.id}`)));
  for (const b of l.processBoxes) assert.ok(l.hostBoxes.some(h => inside(h, b)) && (!l.zoneBoxes.length || l.zoneBoxes.some(z => inside(z, b)) || l.zoneBoxes.every(z => !overlap(z, b))), b.id);
  for (const z of l.zoneBoxes) assert.ok(l.hostBoxes.some(h => inside(h, z)), z.id);
  // no slack (#442): neighbours in a column are a gap apart, a zone and a host end where their content does
  const gaps = new Set([0, S.B.processPad, S.B.processTop, S.B.processPad + S.B.processTop].map(e => S.L.nodeGap + e).concat(S.B.processGap));
  for (const a of at) for (const b of at) {
    const zone = n => l.zoneBoxes.find(z => z.nodes.includes(n));
    if (a === b || a.p.x !== b.p.x || zone(a.n) !== zone(b.n) || b.p.y <= a.p.y) continue;
    if (at.some(c => c !== a && c !== b && c.p.x === a.p.x && zone(c.n) === zone(a.n) && c.p.y > a.p.y && c.p.y < b.p.y)) continue;
    assert.ok(gaps.has(b.p.y - a.p.y - S.L.nodeH), `${a.n.id} to ${b.n.id}: ${b.p.y - a.p.y - S.L.nodeH}`);
  }
  const bottomOf = nodes => Math.max(...nodes.map(n => Math.max(l.pos.get(n.id).y + S.L.nodeH,
    ...l.processBoxes.filter(b => b.nodes > 1 && b.process.key === n.process_key).map(b => b.y + b.h))));
  for (const z of l.zoneBoxes) assert.equal(z.y + z.h, bottomOf(z.nodes) + S.B.zonePad, `${z.id} is not tight`);
  for (const h of l.hostBoxes) {
    const zs = l.zoneBoxes.filter(z => z.host === h.host);
    assert.equal(h.y + h.h, (zs.length ? Math.max(...zs.map(z => z.y + z.h)) : bottomOf(h.host.nodes)) + S.L.hostPad, `${h.host.label} is not tight`);
  }
  assert.deepEqual(S.layout(m), l);
  return l;
}

const load = name => {
  const doc = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'sample', name), 'utf8'));
  M.normalizeDocument(doc);
  return doc;
};

test('layout: the boxes of the samples', () => {
  const zones = l => l.zoneBoxes.map(z => [z.id, z.nodes.map(n => n.id)]);
  const a = checkLayout(M.buildModel(load('sample.json')));
  assert.deepEqual(zones(a).map(([, ids]) => ids.includes('/listener_udp')), [false, true]);
  assert.equal(a.processBoxes.length, 5);
  // lone nodes of a column are nodeGap apart, the first is below the zone head (#442)
  for (const z of a.zoneBoxes) {
    const ys = z.nodes.map(n => a.pos.get(n.id)).filter(p => p.x === a.pos.get(z.nodes[0].id).x).map(p => p.y).sort((p, q) => p - q);
    assert.equal(ys[0], z.y + S.B.zoneHead);
    ys.slice(1).forEach((y, i) => assert.equal(y - ys[i], S.L.nodeH + S.L.nodeGap));
  }
  // both nodes are out of the tool's namespace, and not in one with each other
  const b = checkLayout(M.buildModel(load('shm_split.json')));
  assert.deepEqual(zones(b), [['local|other', ['/listener', '/talker']]]);
  assert.equal(b.processBoxes.length, 2);
  const c = checkLayout(M.buildModel(load('easy_mode.json')));
  assert.deepEqual(new Set(c.zoneBoxes.map(z => z.host.label)), new Set(['09bea98e19da']));
});

test('layout: without a participants section there are no zones, with foreign prefixes no boxes', () => {
  const l = checkLayout(boxModel([['/a', null, 'unknown'], ['/b', null, 'unknown']]));
  assert.deepEqual([l.zoneBoxes, l.processBoxes], [[], []]);
});

test('layout: a process is kept in one column, a zone in rows of maxRows, tall stacks go side by side', () => {
  const names = (k, n) => [...Array(n)].map((_, i) => `/${k}${i}`);
  // 6 nodes, then a process of 3 that the 2 rows left do not hold
  const l = checkLayout(boxModel([...names('a', 6).map(id => [id, id, 'unknown']), ...names('b', 3).map(id => [id, 'b', 'unknown'])]));
  assert.equal(new Set(names('b', 3).map(id => l.pos.get(id).x)).size, 1);
  assert.notEqual(l.pos.get('/b0').x, l.pos.get('/a0').x);
  assert.equal(l.processBoxes.find(b => b.process.key === 'b').nodes, 3);
  // a process larger than a column, between others
  checkLayout(boxModel([['/0', 'x', 'tool'], ...names('b', 20).map(id => [id, 'b', 'tool']), ['/z', 'z', 'tool']]));
  const grid = S.zoneGrid(names('b', 20).map(id => ({ id, process_key: 'b' })));
  assert.deepEqual([grid.rows, grid.cols], [S.L.maxRows, 3]);
  // exactly full columns leave no empty one
  assert.equal(S.zoneGrid(names('b', 16).map(id => ({ id, process_key: 'b' }))).cols, 2);
  const stack = checkLayout(boxModel([...names('a', 4).map(id => [id, id, 'tool']), ...names('b', 4).map(id => [id, id, 'other'])]));
  assert.equal(new Set(stack.zoneBoxes.map(z => z.x)).size, 1);
  const side = checkLayout(boxModel([...names('a', 5).map(id => [id, id, 'tool']), ...names('b', 4).map(id => [id, id, 'other']), ['/c', 'c', 'unknown']]));
  assert.deepEqual([new Set(side.zoneBoxes.map(z => z.y)).size, new Set(side.zoneBoxes.map(z => z.x)).size], [1, 3]);
});

test('layout: a process of several nodes takes room for its frame, a lone one does not (#442)', () => {
  const at = (l, id) => l.pos.get(id);
  // first in the column, in the middle, and two in a row
  const l = checkLayout(boxModel([['/a', 'p', 'tool'], ['/b', 'p', 'tool'], ['/c', 'c', 'tool'], ['/d', 'q', 'tool'], ['/e', 'q', 'tool'],
    ['/f', 'r', 'tool'], ['/g', 'r', 'tool'], ['/h', 'h', 'tool']]));
  const z = l.zoneBoxes[0];
  assert.equal(at(l, '/a').y, z.y + S.B.zoneHead + S.B.processTop);
  assert.equal(at(l, '/b').y - at(l, '/a').y, S.L.nodeH + S.B.processGap);
  assert.equal(at(l, '/c').y - at(l, '/b').y, S.L.nodeH + S.L.nodeGap + S.B.processPad);
  assert.equal(at(l, '/d').y - at(l, '/c').y, S.L.nodeH + S.L.nodeGap + S.B.processTop);
  assert.equal(at(l, '/f').y - at(l, '/e').y, S.L.nodeH + S.L.nodeGap + S.B.processPad + S.B.processTop);
  assert.deepEqual(l.processBoxes.map(b => b.nodes), [2, 1, 2, 2, 1]);
  // the label of a frame is above its first node and clear of the node above it
  const box = l.processBoxes.find(b => b.process.key === 'q');
  assert.ok(box.y >= at(l, '/c').y + S.L.nodeH);
  // a lone node's box is padding only
  const lone = l.processBoxes.find(b => b.process.key === 'c');
  assert.equal(lone.y, at(l, '/c').y - S.B.processPad);
  // a process over several columns has its frame label room in each of them
  const names = (k, n) => [...Array(n)].map((_, i) => `/${k}${i}`);
  const w = checkLayout(boxModel([...names('b', 20).map(id => [id, 'b', 'tool']), ['/z', 'z', 'tool']]));
  assert.ok(new Set(names('b', 20).filter((_, i) => i % S.L.maxRows === 0).map(id => at(w, id).y)).size === 1);
});

test('splits: counted where they cross the frame, named on the arrow, not when a measurement contradicts them', () => {
  const doc = load('shm_split.json');
  const edges = d => S.sceneEdges(S.visibleScene(M.buildModel(d), { topic: '/chatter', node: '', transports: new Set(M.TRANSPORTS), hideInternal: true }, false, { marks: new Map(), ghosts: [] }));
  const [e] = edges(doc);
  assert.equal(e.split, 1);
  assert.equal(S.edgeLabel(e), '/chatter · NONE · ✕ IPC split');
  const zone = ids => ({ nodes: ids.map(id => ({ id })) });
  assert.equal(S.splitCrossings(zone(['/talker']), [e]), 1);
  assert.equal(S.splitCrossings(zone(['/talker', '/listener']), [e]), 0);
  assert.equal(S.splitCrossings(zone([]), [e]), 0);
  for (const c of ['shm-ipc-namespace-split-but-delivered', 'shm-ipc-namespace-split-but-non-shm-traffic']) {
    const d = load('shm_split.json');
    d.topics.find(t => t.topic === '/chatter').pairs[0].warnings.push(c);
    assert.equal(edges(d)[0].split, 0);
  }
});

test('edgeCurve / edgePathD: the three shapes and the spread of parallel edges', () => {
  const a = box(30, 100), b = box(400, 300);
  const c = S.edgeCurve(a, b, 0);
  assert.deepEqual(c[0], { x: 220, y: 123 });   // leaves a's right edge at its middle
  assert.deepEqual(c[3], { x: 400, y: 323 });   // enters b's left edge
  assert.equal(S.edgePathD(c), 'M220,123 C310,123 310,323 400,323');
  assert.equal(S.edgePath(a, b, 0), S.edgePathD(c));
  assert.equal(S.edgeCurve(a, b, 1)[0].y, 123 + 14);
  const loop = S.edgeCurve(a, a, 0);
  assert.equal(loop[0].x, 220);
  assert.equal(loop[3].x, 220);
  assert.ok(loop[1].x > 220 && loop[2].x > 220);
  const same = S.edgeCurve(a, box(30, 300), 0);
  assert.equal(same[0].x, 220);
  assert.equal(same[3].x, 220);
  assert.ok(same[1].x > 220);
});

test('edgeMidpoint: the half-length point, within a pixel of a fine arc-length walk', () => {
  const fine = (c) => {
    const n = 2000;
    let prev = S.bezierAt(c, 0), total = 0;
    const seg = [];
    for (let i = 1; i <= n; i++) { const p = S.bezierAt(c, i / n); const d = Math.hypot(p.x - prev.x, p.y - prev.y); seg.push([d, p]); total += d; prev = p; }
    let r = total / 2;
    for (const [d, p] of seg) { if (r <= d) return p; r -= d; }
    return prev;
  };
  const cases = [S.edgeCurve(box(30, 100), box(400, 300), 0), S.edgeCurve(box(30, 100), box(400, 300), 2.5),
    S.edgeCurve(box(30, 100), box(30, 100), 0), S.edgeCurve(box(30, 100), box(30, 400), -1), S.edgeCurve(box(600, 100), box(30, 120), 0)];
  for (const c of cases) {
    const m = S.edgeMidpoint(c), ref = fine(c);
    assert.ok(Math.hypot(m.x - ref.x, m.y - ref.y) < 1, `${JSON.stringify(m)} vs ${JSON.stringify(ref)}`);
  }
  // a symmetric S-curve is centred exactly
  const m = S.edgeMidpoint(S.edgeCurve(box(30, 100), box(400, 300), 0));
  assert.ok(Math.abs(m.x - 310) < 1e-6 && Math.abs(m.y - 223) < 1e-6);
});

// ---------------------------------------------------------------- Discovery Servers (#86)

/** The sample with a `participants[]` of the given entries, every node's participant a client of `server`. */
function withServers(participants, server) {
  const doc = JSON.parse(JSON.stringify(sample));
  const prefixes = new Set(doc.topics.flatMap(t => [...t.writers, ...t.readers]).map(ep => ep.participant_guid_prefix));
  const host = doc.topics[0].writers[0].host;
  doc.participants = [...prefixes].map(guid_prefix => ({ guid_prefix, host_id: '010f40ec', host, host_name: '', own: false,
    discovery_protocol: 'CLIENT', name: '/', vendor: 'eProsima', metatraffic_locators: [{ kind: 'UDPv4', address: '127.0.0.1', port: 7410 }],
    discovery_server: server, shm_visibility: 'unprobed', shm_ports: [] })).concat(participants);
  M.normalizeDocument(doc);
  return doc;
}
const serverEntry = (guid_prefix, name, host = sample.topics[0].writers[0].host) => ({ guid_prefix, host_id: guid_prefix.slice(0, 11).replace(/\./g, ''), host, host_name: '', own: false,
  discovery_protocol: 'SERVER', name, vendor: 'eProsima', metatraffic_locators: [{ kind: 'UDPv4', address: '127.0.0.1', port: 11811 }],
  discovery_server: null, shm_visibility: 'unprobed', shm_ports: [] });

test('buildModel: a Discovery Server is a node of its host without endpoints, named as announced', () => {
  const doc = withServers([serverEntry('44.53.00.5f.45.50.52.4f.53.49.4d.41', '')], '44.53.00.5f.45.50.52.4f.53.49.4d.41');
  const m = M.buildModel(doc);
  const s = m.nodes.get('server 44.53.00.5f.45.50.52.4f.53.49.4d.41');
  assert.ok(s);
  assert.equal(s.name, 'Discovery Server');   // the legacy server announces no name
  assert.ok(s.server);
  assert.equal(s.pubs.length + s.subs.length, 0);
  assert.ok(m.hosts.find(h => h.label === s.host).nodes.includes(s));
  assert.deepEqual(M.serversOf(m.nodes.get('/talker')), [s.id]);
  assert.equal(M.clientParticipants(m.nodes.get('/talker')).length, 1);
  assert.equal(M.clientParticipants(s).length, 0);
});

test('sceneEdges: one unlabelled client edge per attributed node, never bundled with topics', () => {
  const doc = withServers([serverEntry('01.0f.aa.aa.01.00.00.00.00.00.00.00', 'DiscoveryServerAuto')], '01.0f.aa.aa.01.00.00.00.00.00.00.00');
  const m = M.buildModel(doc);
  const scene = S.visibleScene(m, allFilter(), false, noDeco());
  const edges = S.sceneEdges(scene);
  const client = edges.filter(e => e.client);
  assert.equal(client.length, m.nodes.size - 1);
  assert.ok(client.every(e => e.target === 'server 01.0f.aa.aa.01.00.00.00.00.00.00.00' && e.pairs.length === 0 && S.edgeLabel(e) === ''));
  assert.equal(edges.filter(e => !e.client).length, S.sceneEdges(S.visibleScene(model, allFilter(), false, noDeco())).length);
});

test('visibleScene: a node filter and changes-only keep the server of a kept client', () => {
  const doc = withServers([serverEntry('01.0f.aa.aa.01.00.00.00.00.00.00.00', 'DiscoveryServerAuto')], '01.0f.aa.aa.01.00.00.00.00.00.00.00');
  const m = M.buildModel(doc);
  const f = allFilter();
  f.node = '^/listener$';
  const scene = S.visibleScene(m, f, false, noDeco());
  assert.ok(scene.model.nodes.has('server 01.0f.aa.aa.01.00.00.00.00.00.00.00'));
  assert.ok(!scene.model.nodes.has('/bounded_pub'));
  const full = S.visibleScene(m, allFilter(), false, noDeco());
  const vp = full.pairs[0];
  const marks = new Map([[M.keyId(M.pairKey(vp.topic, vp.pair)), { mark: '+' }]]);
  const changes = S.visibleScene(m, allFilter(), true, { marks, ghosts: [] });
  assert.ok(changes.model.nodes.has('server 01.0f.aa.aa.01.00.00.00.00.00.00.00'));
  assert.equal(S.sceneEdges(changes).filter(e => e.client).length, new Set([vp.writerNode, vp.readerNode]).size);
});

test('sceneEdges: two servers and no attribution draw the servers alone (the null rule)', () => {
  const doc = withServers([serverEntry('44.53.00.5f.45.50.52.4f.53.49.4d.41', ''), serverEntry('44.53.01.5f.45.50.52.4f.53.49.4d.41', '')], null);
  const m = M.buildModel(doc);
  const edges = S.sceneEdges(S.visibleScene(m, allFilter(), false, noDeco()));
  assert.equal(edges.filter(e => e.client).length, 0);
  assert.equal([...m.nodes.values()].filter(n => n.server).length, 2);
  assert.ok(M.clientParticipants(m.nodes.get('/talker')).length === 1);   // still tagged a client
});

test('discoveryText: the observer line, silent under SIMPLE discovery and for old documents', () => {
  assert.equal(M.discoveryText(sample), '');
  assert.equal(M.discoveryText({ discovery: { observer_protocol: 'SIMPLE' } }), '');
  assert.equal(M.discoveryText({ discovery: { observer_protocol: 'SUPER_CLIENT', easy_mode: '127.0.0.1', discovery_servers: [] } }), 'observed as SUPER_CLIENT (Easy Mode, ROS2_EASY_MODE=127.0.0.1)');
  assert.equal(M.discoveryText({ discovery: { observer_protocol: 'CLIENT', easy_mode: '', discovery_servers: [{ kind: 'UDPv4', address: '10.0.0.1', port: 11811 }] } }), 'observed as CLIENT of UDPv4 10.0.0.1:11811');
});

test('discoveryText: the load, its traffic, and what is not known (#253)', () => {
  const part = bytes => ({ packets: 1, bytes, bytes_total: bytes });
  const load = {
    participants: 3, own_participants: 2, hosts: 1, processes: 1, protocols: { SIMPLE: 3 }, participant_pairs: 6, endpoints: 60,
    traffic: { window_s: 8, multicast: part(800), unicast: part(16000), to_tool: part(8), other: part(24000), participants_reporting: 3, lower_bound: false },
  };
  const text = (more, t) => M.discoveryText({ discovery_load: { ...load, ...more, ...(t ? { traffic: { ...load.traffic, ...t } } : {}) } });
  assert.equal(text(), 'discovery: 3 participants (SIMPLE) in 1 process on 1 host, 6 pairs, 60 endpoints · metatraffic 2.10 kB/s (multicast 100 B/s), to the tool 1 B/s, other 3.00 kB/s over 8.0 s');
  assert.ok(text({}, { lower_bound: true, participants_reporting: 2 }).endsWith('metatraffic at least 2.10 kB/s (multicast 100 B/s), to the tool 1 B/s, other 3.00 kB/s over 8.0 s, 2 of 3 reporting'));
  assert.equal(text({ traffic: null, processes: null, protocols: { '': 1, SERVER: 2 } }), 'discovery: 3 participants (1 type not announced, 2 SERVER), 6 pairs, 60 endpoints');
  assert.ok(M.discoveryText({ stats: { enabled: true }, discovery_load: { ...load, traffic: null } }).endsWith('metatraffic not measured: no participant reports RTPS_SENT'));
  assert.ok(!text({}, { window_s: 0 }).includes('metatraffic'));
  assert.ok(M.discoveryText({ discovery: { observer_protocol: 'CLIENT' }, discovery_load: load }).startsWith('observed as CLIENT · discovery: 3'));
  for (const bad of [null, 3, 'x']) assert.equal(M.discoveryText({ discovery_load: bad }), '');
  assert.equal(M.discoveryText({ discovery_load: {} }), 'discovery: n/a participants, n/a pairs, n/a endpoints');
  assert.ok(!M.discoveryText({ discovery_load: { traffic: { window_s: 1, multicast: {} } } }).match(/NaN|undefined/));
  const doc = { discovery_load: load };
  assert.equal(M.participantTrafficText({ discovery_traffic: load.traffic }, doc), '2.10 kB/s (multicast 100 B/s), to the tool 1 B/s, other 3.00 kB/s');
  assert.equal(M.participantTrafficText({ discovery_traffic: null }, doc), '');
  assert.equal(M.participantTrafficText({}, {}), '');
});
// ------------------------------------------------------------------ dense processes (#499)
const { denseDocument, denseNodeNames, PROCESS } = require('./dense_fixture.js');
const denseScene = (doc = denseDocument()) => {
  M.normalizeDocument(doc);
  const full = M.buildModel(doc);
  const scene = S.visibleScene(full, allFilter(), false, noDeco());
  return { model: scene.model, edges: S.sceneEdges(scene) };
};
const processKey = (model, id) => (model.nodes.get(id) || {}).process_key;
const keyOf = (model, name) => model.nodes.get(name).process_key;
/** A model of `nodeCount` nodes of one process and `edgeCount` arrows between them (a self loop first). */
const synth = (nodeCount, edgeCount, warn = 0) => {
  const nodes = new Map();
  for (let i = 0; i < nodeCount; i++) nodes.set(`n${i}`, { id: `n${i}`, process_key: 'P' });
  const edges = [];
  for (let i = 0; i < edgeCount; i++) edges.push({ id: `e${i}`, source: `n${i % nodeCount}`, target: i === 0 ? 'n0' : `n${(i * 7 + 1) % nodeCount}`, warn: i < warn, mark: ' ', pairs: [{ id: `p${i}` }] });
  return { model: { nodes, processes: new Map([['P', { key: 'P', label: 'pid 72' }]]) }, edges };
};
test('denseProcesses: more than maxRows nodes and more than denseEdges inside arrows (#499)', () => {
  assert.equal(S.D.denseEdges, 30);
  for (const [nodes, edges, dense] of [[9, 31, true], [8, 31, false], [9, 30, false], [8, 30, false], [21, 212, true]]) {
    const { model, edges: es } = synth(nodes, edges);
    assert.equal(S.denseProcesses(model, es).has('P'), dense, `${nodes} nodes, ${edges} edges`);
  }
  const { model, edges } = synth(9, 31, 5);
  assert.deepEqual(S.denseProcesses(model, edges).get('P'), { label: 'pid 72', nodes: 9, inside: 31, warn: 5, dense: true });
});
test('denseProcesses: edges leaving the process do not count, a self loop does (#499)', () => {
  const { model, edges } = synth(9, 30);   // 30 inside: not dense
  model.nodes.set('out', { id: 'out', process_key: 'Q' });
  edges.push({ id: 'x', source: 'n1', target: 'out', mark: ' ' }, { id: 'y', source: 'out', target: 'n2', mark: ' ' });
  assert.equal(S.denseProcesses(model, edges).size, 0);
  edges.push({ id: 'loop', source: 'n4', target: 'n4', mark: ' ' });
  assert.equal(S.denseProcesses(model, edges).get('P').inside, 31);
  // a node without a process (null key) never forms one
  const lone = synth(9, 40);
  for (const n of lone.model.nodes.values()) n.process_key = null;
  assert.equal(S.denseProcesses(lone.model, lone.edges).size, 0);
});
test('processInsides: every process of 2+ nodes, 0 inside arrows included, one node excluded; dense matches denseProcesses (#516)', () => {
  for (const [nodes, edges] of [[9, 31], [8, 31], [9, 30], [3, 0], [2, 1], [21, 212]]) {
    const { model, edges: es } = synth(nodes, edges);
    const all = S.processInsides(model, es);
    assert.equal(all.get('P').inside, edges);
    assert.equal(all.get('P').nodes, nodes);
    const dense = S.denseProcesses(model, es);
    assert.equal(all.get('P').dense, dense.has('P'), `${nodes} nodes, ${edges} edges`);
    if (dense.has('P')) assert.deepEqual(dense.get('P'), all.get('P'));
  }
  const one = synth(1, 0);
  assert.equal(S.processInsides(one.model, one.edges).size, 0);
});
test('matrixOf / matrixSize: a process of 2 nodes with no inside arrow works, and w is at least M.minW (#516)', () => {
  const { model, edges } = synth(2, 0);
  const m = S.matrixOf(edges, model, 'P');
  assert.deepEqual(m.cells, []);
  assert.equal(m.order.length, 2);
  const size = S.matrixSize(m);
  assert.ok(size.w >= S.M.minW && size.h > 0);
  assert.equal(size.w, S.M.minW);
});
test('drawnEdges: a non-dense process added to the folds is drawn as a matrix; without it the input is returned (#516)', () => {
  const { model, edges } = synth(3, 4);
  const dense = S.denseProcesses(model, edges);
  assert.equal(dense.size, 0);
  assert.equal(S.drawnEdges(edges, model, dense, { matrix: new Set(['P']) }), edges);
  const folds = new Map([['P', S.processInsides(model, edges).get('P')]]);
  const out = S.drawnEdges(edges, model, folds, { matrix: new Set(['P']) });
  assert.equal(out.filter(e => processKey(model, e.source) === 'P' && processKey(model, e.target) === 'P').length, 0);
});
test('denseProcesses: the synthetic dense document has one dense process (#499)', () => {
  const { model, edges } = denseScene();
  const dense = S.denseProcesses(model, edges);
  const key = keyOf(model, denseNodeNames()[0]);
  assert.deepEqual([...dense.keys()], [key]);
  assert.deepEqual(dense.get(key), { label: 'pid 72', nodes: 21, inside: 43, warn: 4, dense: true });
  assert.equal(edges.length, 46);
  assert.ok(key.endsWith(`.${PROCESS}`));
});
test('denseProcesses: sample and multi_node_process have none, so every edge is drawn (#499)', () => {
  const multi = JSON.parse(fs.readFileSync(path.join(__dirname, 'fixtures', 'multi_node_process.json'), 'utf8'));
  for (const doc of [sample, M.normalizeDocument(multi)]) {
    const scene = S.visibleScene(M.buildModel(doc), allFilter(), false, noDeco());
    const edges = S.sceneEdges(scene);
    const dense = S.denseProcesses(scene.model, edges);
    assert.equal(dense.size, 0);
    assert.equal(S.drawnEdges(edges, scene.model, dense, { expanded: new Set(), selection: null }), edges);
  }
});
test('drawnEdges: a collapsed dense process draws only the arrows that leave it (#499)', () => {
  const { model, edges } = denseScene();
  const dense = S.denseProcesses(model, edges);
  const drawn = S.drawnEdges(edges, model, dense, { expanded: new Set(), selection: null });
  assert.equal(drawn.length, 3);
  // the three arrows to the lone nodes are one frame edge each (#499)
  assert.ok(drawn.every(e => e.frame && e.dir === 'out' && e.pairs.length === 1));
  assert.equal(edges.length, 46);   // the input is untouched
});
test('drawnEdges: expanding, or `all`, draws every arrow again (#499)', () => {
  const { model, edges } = denseScene();
  const dense = S.denseProcesses(model, edges);
  assert.equal(S.drawnEdges(edges, model, dense, { expanded: new Set(dense.keys()), selection: null }).length, 46);
  assert.equal(S.drawnEdges(edges, model, dense, { all: true }).length, 46);
  assert.equal(S.drawnEdges(edges, model, dense, { expanded: new Set(['other']), selection: null }).length, 3);
});
test('drawnEdges: the selected node, edge, pair and ghost keep their arrows (#499)', () => {
  const { model, edges } = denseScene();
  const dense = S.denseProcesses(model, edges);
  const ids = sel => S.drawnEdges(edges, model, dense, { expanded: new Set(), selection: sel }).filter(e => !e.frame && keyOf(model, e.source) === keyOf(model, e.target)).map(e => e.id).sort();
  const inside = edges.filter(e => keyOf(model, e.source) === keyOf(model, e.target));
  const [a, b] = denseNodeNames();
  const touching = name => inside.filter(e => e.source === name || e.target === name).map(e => e.id).sort();
  assert.ok(touching(a).length > 2);
  assert.deepEqual(ids({ kind: 'node', id: a }), touching(a));
  // a node of another process: its arrows leave the process, nothing inside comes back
  assert.deepEqual(ids({ kind: 'node', id: '/lone_a' }), []);
  assert.deepEqual(ids({ kind: 'edge', id: inside[5].id }), [inside[5].id]);
  assert.deepEqual(ids({ kind: 'pair', id: inside[7].pairs[0].id }), [inside[7].id]);
  assert.deepEqual(ids({ kind: 'pair', id: 'none' }), []);
  // a problem keeps the arrows of its pairs
  const pid = inside[3].pairs[0].id;
  assert.deepEqual(ids({ kind: 'problem', code: 'x', ids: new Set([pid]) }), [inside[3].id]);
  assert.deepEqual(ids({ kind: 'problem', code: 'x', ids: new Set(['none']) }), []);
  // a ghost is an edge of its own: selected by id, or kept by its '-' mark
  const ghost = { id: 'ghost|1', source: a, target: b, pairs: [], mark: '-', ghost: {} };
  const plain = { id: 'ghost|2', source: b, target: a, pairs: [], mark: ' ', ghost: {} };
  const withGhosts = [...edges, ghost, plain];
  const d2 = S.denseProcesses(model, withGhosts);
  const kept = sel => S.drawnEdges(withGhosts, model, d2, { expanded: new Set(), selection: sel }).filter(e => e.ghost).map(e => e.id);
  assert.deepEqual(kept(null), ['ghost|1']);
  assert.deepEqual(kept({ kind: 'ghost', id: 'ghost|2' }), ['ghost|1', 'ghost|2']);
  assert.deepEqual(kept({ kind: 'problem', code: 'x' }), ['ghost|1']);
});
test('drawnEdges: an arrow with a change mark stays, a client edge inside counts like any (#499)', () => {
  const { model, edges } = synth(9, 40);
  const dense = S.denseProcesses(model, edges);
  const loop = edges[0];
  assert.equal(loop.source, loop.target);
  edges[3].mark = '~';
  edges[4].mark = '+';
  edges.push({ id: 'client|n1|n2', source: 'n1', target: 'n2', transport: 'NONE', client: true, mark: ' ', pairs: [] });
  assert.deepEqual(S.drawnEdges(edges, model, dense, { expanded: new Set() }).map(e => e.id), ['e3', 'e4']);
  // an arrow between two other-process nodes is outside the dense process and stays
  model.nodes.set('q1', { id: 'q1', process_key: 'Q' });
  model.nodes.set('q2', { id: 'q2', process_key: 'Q' });
  edges.push({ id: 'qq', source: 'q1', target: 'q2', mark: ' ', pairs: [] });
  assert.deepEqual(S.drawnEdges(edges, model, S.denseProcesses(model, edges), { expanded: new Set() }).map(e => e.id), ['e3', 'e4', 'qq']);
});
test('processSummary: counts, warnings and the action of a click (#499)', () => {
  const info = { label: 'pid 72', nodes: 21, inside: 212, warn: 20 };
  assert.equal(S.processSummary(info, false), 'pid 72 · 212 arrows inside hidden (20 warnings) · show');
  assert.equal(S.processSummary(info, true), 'pid 72 · 212 arrows inside (20 warnings) · hide');
  assert.equal(S.processSummary({ ...info, warn: 1 }, false), 'pid 72 · 212 arrows inside hidden (1 warning) · show');
  assert.equal(S.processSummary({ ...info, warn: 0 }, false), 'pid 72 · 212 arrows inside hidden · show');
});
test('elideMiddle: keeps ceil(keep / 2) of the head and floor(keep / 2) of the tail (#499)', () => {
  const name = '/bt_navigator_navigate_through_poses_rclcpp_node';
  assert.equal(name.length, 48);
  assert.equal(S.elideMiddle(name, 48), name);
  assert.equal(S.elideMiddle(name, 60), name);
  assert.equal(S.elideMiddle(name, 4), '/b…de');
  assert.equal(S.elideMiddle(name, 5), '/bt…de');
  assert.equal(S.elideMiddle(name, 0), '…');
  assert.equal(S.elideMiddle(name, 1), '/…');
  assert.equal(S.elideMiddle(name, 47), `${name.slice(0, 24)}…${name.slice(-23)}`);
  // names that differ only at their end stay apart
  const [a, b] = denseNodeNames();
  assert.notEqual(S.elideMiddle(a, 30), S.elideMiddle(b, 30));
});
// ------------------------------------------------------------------ frame edges (#499)
const clockScene = () => denseScene(denseDocument({ clock: true }));
test('drawnEdges: the arrows between an outside node and a folded process are one frame edge per node, direction and transport (#499)', () => {
  const { model, edges } = clockScene();
  const dense = S.denseProcesses(model, edges);
  const key = keyOf(model, denseNodeNames()[0]);
  const drawn = S.drawnEdges(edges, model, dense, { expanded: new Set(), selection: null });
  assert.equal(edges.length, 67);
  assert.equal(drawn.length, 4);
  const clock = drawn.find(e => e.pairs[0].topic.topic === '/clock');
  assert.equal(clock.id, `frame|${key}|/clock_src|in|SHM`);
  assert.deepEqual([clock.source, clock.target, clock.frame, clock.dir, clock.nodes, clock.pairs.length], ['/clock_src', `frame:${key}`, key, 'in', 21, 21]);
  assert.equal(S.edgeLabel(clock), '/clock → 21 nodes · SHM');
  assert.deepEqual(clock.names, ['/clock_src', 'pid 72 (21 nodes)']);
  // the arrows towards the lone nodes: direction out, one node each
  const outs = drawn.filter(e => e !== clock);
  assert.ok(outs.every(e => e.dir === 'out' && e.nodes === 1 && e.target.startsWith('/lone_') && e.source === `frame:${key}`));
  assert.equal(S.edgeLabel(outs[0]), '1 node → /t43 · SHM'.replace('/t43', outs[0].pairs[0].topic.topic));
  assert.equal(edges.length, 67);   // the input is untouched
  // the ids do not depend on the order
  assert.deepEqual(S.drawnEdges([...edges].reverse(), model, dense, {}).map(e => e.id).sort(), drawn.map(e => e.id).sort());
});
test('drawnEdges: frame edges separate transports, aggregate warnings and splits, and say how many topics (#499)', () => {
  const { model, edges } = clockScene();
  const dense = S.denseProcesses(model, edges);
  const key = keyOf(model, denseNodeNames()[0]);
  const cs = edges.filter(e => e.source === '/clock_src');
  cs[0].transport = 'UDPv4'; cs[1].warn = true; cs[2].split = 2; cs[3].confidence = 'likely';
  cs[4].pairs = [{ ...cs[4].pairs[0], topic: { topic: '/other' } }];
  const drawn = S.drawnEdges(edges, model, dense, {}).filter(e => e.source === '/clock_src');
  assert.deepEqual(drawn.map(e => e.transport).sort(), ['SHM', 'UDPv4']);
  const shm = drawn.find(e => e.transport === 'SHM');
  assert.equal(shm.warn, true);
  assert.equal(shm.split, 2);
  assert.equal(shm.confidence, 'likely');
  assert.equal(shm.nodes, 20);
  assert.equal(S.edgeLabel(shm), '2 topics → 20 nodes · SHM? · ✕ IPC split');
  assert.equal(S.edgeLabel({ ...shm, dir: 'out' }), '20 nodes → 2 topics · SHM? · ✕ IPC split');
  assert.ok(shm.id.startsWith(`frame|${key}|`));
  // two frame edges between the same ends are spread apart
  assert.deepEqual(drawn.map(e => e.k).sort(), [-1, 1]);
});
test('drawnEdges: the selected node of the frame draws its arrows one by one, an outside node leaves the bundle (#499)', () => {
  const { model, edges } = clockScene();
  const dense = S.denseProcesses(model, edges);
  const draw = selection => S.drawnEdges(edges, model, dense, { expanded: new Set(), selection });
  const [, , n2] = denseNodeNames();
  const sel = draw({ kind: 'node', id: n2 });
  assert.ok(sel.some(e => e.id === `/clock_src→${n2}|SHM|certain`));
  assert.equal(sel.find(e => e.frame && e.source === '/clock_src').nodes, 20);
  assert.deepEqual(draw({ kind: 'node', id: '/clock_src' }).map(e => e.id).sort(), draw(null).map(e => e.id).sort());
  // a pair and a frame edge keep their bundle as selected
  const pair = edges.find(e => e.source === '/clock_src').pairs[0];
  assert.ok(draw({ kind: 'pair', id: pair.id }).some(e => e.pairs.includes(pair) && !e.frame));
  const frame = draw(null).find(e => e.source === '/clock_src');
  assert.deepEqual(draw({ kind: 'edge', id: frame.id }).map(e => e.id).sort(), draw(null).map(e => e.id).sort());
});
test('drawnEdges: an expanded process or `all` draws every arrow, no frame edge (#499)', () => {
  const { model, edges } = clockScene();
  const dense = S.denseProcesses(model, edges);
  assert.equal(S.drawnEdges(edges, model, dense, { all: true }).length, 67);
  assert.equal(S.drawnEdges(edges, model, dense, { expanded: new Set(dense.keys()) }).length, 67);
  assert.ok(!S.drawnEdges(edges, model, dense, { all: true }).some(e => e.frame));
});
test('layout: without the argument, or an empty one, the coordinates do not change (#499)', () => {
  const { model } = clockScene();
  assert.deepEqual(S.layout(model, new Set()), S.layout(model));
});
test('layout: a column boundary at a wide process is denseGap wider, and the zone with it (#499)', () => {
  const { model } = clockScene();
  const key = keyOf(model, denseNodeNames()[0]);
  const a = S.layout(model), b = S.layout(model, new Set([key]));
  const dx = n => b.pos.get(n).x - a.pos.get(n).x;
  const xs = [...new Set([...a.pos.values()].map(p => p.x))].sort((p, q) => p - q);
  const shifts = xs.map(x => { const n = [...a.pos].find(([, p]) => p.x === x)[0]; return dx(n); });
  // the shift only grows from left to right, by denseGap at each boundary next to the dense process
  assert.ok(shifts.every((s, i) => i === 0 || (s - shifts[i - 1]) % S.L.denseGap === 0 && s >= shifts[i - 1]));
  assert.ok(shifts[shifts.length - 1] > 0);
  // inside the process, between its own columns, the same gap is added: the same width collapsed or expanded
  const own = [...model.nodes.values()].filter(n => n.process_key === key);
  const cols = [...new Set(own.map(n => b.pos.get(n.id).x))].sort((p, q) => p - q);
  assert.ok(cols.length > 1);
  assert.deepEqual(cols.slice(1).map((x, i) => x - cols[i]), cols.slice(1).map(() => S.L.nodeW + S.L.colGap + S.L.denseGap));
  assert.ok(b.width > a.width);
  assert.equal(b.width - a.width, shifts[shifts.length - 1]);
});
test('layout: a document without a dense process keeps the old column formula (#499)', () => {
  const step = S.L.nodeW + S.L.colGap;
  const { pos, hostBoxes, zoneBoxes } = S.layout(model);
  assert.ok(pos.size > 0);
  for (const h of model.hosts) {
    const hb = hostBoxes.find(b => b.host === h);
    const bases = zoneBoxes.filter(z => z.host === h).map(z => z.x + S.B.zonePad);
    if (!bases.length) bases.push(hb.x + S.L.hostPad);
    for (const n of h.nodes) {
      const x = pos.get(n.id).x;
      // x = zx + pad + c * (nodeW + colGap) for the zone of the node, with no gap added anywhere
      assert.ok(bases.some(b => x >= b && (x - b) % step === 0), `${n.id} at ${x}`);
    }
  }
});
test('drawnEdges: a frame edge carries the bytes/s of its bundled pairs, partly measured when some are not (#499)', () => {
  const { model, edges } = clockScene();
  const dense = S.denseProcesses(model, edges);
  const doc = { stats: { enabled: true }, observation_seconds: 6 };
  const clock = () => S.drawnEdges(edges, model, dense, { doc }).find(e => e.frame && e.source === '/clock_src');
  assert.equal(S.drawnEdges(edges, model, dense, {}).find(e => e.frame).traffic, undefined);
  // nothing measured: no rate, the reason of edgeTraffic
  assert.equal(clock().traffic.bytesPerS, null);
  assert.deepEqual([clock().traffic.measured, clock().traffic.pairs], [0, 21]);
  // half of the pairs measured; the writer's locator counts once, so the sum is not doubled
  const cs = edges.filter(e => e.source === '/clock_src');
  const l = { kind: 'SHM', address: '', port: 7413, packets: 10, bytes: 600 };
  cs.slice(0, 10).forEach(e => { e.pairs[0].pair.measured = { available: true, delivered: true, locators: [l] }; });
  const t = clock().traffic;
  assert.deepEqual([t.bytesPerS, t.measured, t.pairs], [100, 10, 21]);
  // the frame edge reports what edgeTraffic makes of the same pairs
  assert.deepEqual(t, S.edgeTraffic(clock(), doc));
  assert.equal(S.drawnEdges(edges, model, dense, { doc: { observation_seconds: 6 } }).find(e => e.frame).traffic.bytesPerS, null);
});
test('drawnEdges: a multicast writer is counted in full on every bundle it reaches (#508)', () => {
  const { model, edges } = clockScene();
  const dense = S.denseProcesses(model, edges);
  const doc = { stats: { enabled: true }, observation_seconds: 6 };
  const outs = S.drawnEdges(edges, model, dense, {}).filter(e => e.frame && e.dir === 'out').slice(0, 2);
  assert.equal(outs.length, 2);
  assert.notEqual(outs[0].id, outs[1].id);
  // one writer participant, one multicast locator on the wire; the second pair of a bundle repeats the key
  for (const e of outs) {
    e.transport = 'UDPv4';
    e.pairs.forEach(p => {
      p.writer.participant_guid_prefix = 'W';
      p.pair.measured = { available: true, delivered: true, locators: [loc('UDPv4', 7400, 12, 1200, '239.255.0.1')] };
    });
  }
  outs[0].pairs.push(outs[0].pairs[0]);
  for (const e of outs) {
    const t = S.edgeTraffic(e, doc);
    assert.equal(t.multicast, true);
    assert.equal(t.bytesPerS, 1200 / 6);   // in full on each bundle, once inside it
  }
});
test('drawnEdges: the arrows inside the process of the selected node are quiet, the others keep their labels (#499)', () => {
  const { model, edges } = clockScene();
  const dense = S.denseProcesses(model, edges);
  const [, , n2] = denseNodeNames();
  const inside = e => model.nodes.get(e.source).process_key === model.nodes.get(e.target).process_key;
  const sel = S.drawnEdges(edges, model, dense, { selection: { kind: 'node', id: n2 } });
  const mine = sel.filter(e => !e.frame && (e.source === n2 || e.target === n2));
  assert.ok(mine.some(inside) && mine.some(e => !inside(e)));
  assert.ok(mine.every(e => !!e.quiet === inside(e)));
  assert.ok(sel.filter(e => e.frame).every(e => !e.quiet));
  // a selected pair, problem or edge inside keeps its label
  const e0 = edges.find(inside);
  assert.ok(!S.drawnEdges(edges, model, dense, { selection: { kind: 'pair', id: e0.pairs[0].id } }).find(e => e.id === e0.id).quiet);
  assert.ok(!S.drawnEdges(edges, model, dense, { selection: { kind: 'edge', id: e0.id } }).find(e => e.id === e0.id).quiet);
  assert.ok(!edges.some(e => e.quiet));   // the input is untouched
});
// ------------------------------------------------------------------ node matrix model (#510)
/** A model of the nodes `names` of one process P plus an outside node `out`, and edges [source, target, extra]. */
const mx = (names, links) => {
  const nodes = new Map([...names, 'out'].map(n => [n, { id: n, process_key: n === 'out' ? 'Q' : 'P' }]));
  const topicVp = (t, i) => ({ id: `p${i}`, topic: { topic: t }, pair: {} });
  const edges = links.map(([s, t, extra = {}], i) => ({ id: `e${i}`, source: s, target: t, transport: 'SHM', warn: false, mark: ' ',
    pairs: extra.topics ? extra.topics.map((x, j) => topicVp(x, `${i}.${j}`)) : [topicVp(`/t${i}`, i)], ...extra, topics: undefined }));
  return { model: { nodes, processes: new Map([['P', { key: 'P', label: 'pid 1' }]]) }, edges };
};
test('matrixOf: nodes by number of distinct partners, then name; a node without partner is last (#510)', () => {
  const { model, edges } = mx(['/d', '/c', '/b', '/a', '/z'], [['/a', '/b'], ['/b', '/a'], ['/a', '/c'], ['/c', '/d'], ['/a', '/a'], ['/a', 'out']]);
  const m = S.matrixOf(edges, model, 'P');
  assert.equal(m.key, 'P');
  // /a has b, c; /b has a; /c has a, d; /d has c; /z none (the self loop and the outside arrow do not count)
  assert.deepEqual(m.order, ['/a', '/c', '/b', '/d', '/z']);
  assert.equal(m.cells.length, 5);   // a>b, b>a, a>c, c>d, a>a; the arrow to `out` is no cell
  const self = m.cells.find(c => c.s === '/a' && c.t === '/a');
  assert.deepEqual([self.row, self.col, self.id], [0, 0, 'cell|P|/a|/a']);
  assert.deepEqual(m.cells.map(c => [c.row, c.col]), [[0, 0], [0, 1], [0, 2], [1, 3], [2, 0]]);
});
test('matrixOf: ties are broken by a natural order, /node_2 before /node_10 (#510)', () => {
  const { model, edges } = mx(['/node_10', '/node_2', '/node_1'], [['/node_10', '/node_2'], ['/node_2', '/node_1'], ['/node_1', '/node_10']]);
  assert.deepEqual(S.matrixOf(edges, model, 'P').order, ['/node_1', '/node_2', '/node_10']);
});
test('matrixOf: arrows of the same two nodes are one cell; transport, warn, topics and mark are summed (#510)', () => {
  const { model, edges } = mx(['/a', '/b'], [
    ['/a', '/b', { topics: ['/y', '/x'] }],
    ['/a', '/b', { topics: ['/x'], transport: 'UDPv4', warn: true, mark: '+' }],
    ['/b', '/a', { transport: 'UDPv4', mark: '+' }]]);
  const m = S.matrixOf(edges, model, 'P');
  assert.equal(m.cells.length, 2);
  const ab = m.cells.find(c => c.s === '/a');
  assert.equal(ab.transport, 'mixed');
  assert.deepEqual(ab.transports, ['SHM', 'UDPv4']);
  assert.deepEqual(ab.topics, ['/x', '/y']);
  assert.equal(ab.pairs.length, 3);
  assert.deepEqual(ab.edges, ['e0', 'e1']);
  assert.equal(ab.warn, true);
  assert.equal(ab.mark, '~');
  const ba = m.cells.find(c => c.s === '/b');
  assert.deepEqual([ba.transport, ba.warn, ba.mark], ['UDPv4', false, '+']);
});
test('matrixOf: a ghost is a cell without topics marked -, and its edges are not touched (#510)', () => {
  const { model, edges } = mx(['/a', '/b'], [['/a', '/b', { pairs: [], mark: '-', ghost: { key: { topic: '/gone' } }, transport: undefined }]]);
  const m = S.matrixOf(edges, model, 'P');
  assert.equal(m.cells.length, 1);
  assert.deepEqual([m.cells[0].topics, m.cells[0].pairs, m.cells[0].mark, m.cells[0].transport], [[], [], '-', null]);
});
test('matrixOf: the dense document has one cell per inside arrow, 4 of them warnings (#510)', () => {
  const { model, edges } = denseScene();
  const key = keyOf(model, denseNodeNames()[0]);
  const m = S.matrixOf(edges, model, key);
  assert.equal(m.order.length, 21);
  assert.equal(m.cells.length, 43);
  assert.equal(m.cells.filter(c => c.warn).length, 4);
  assert.ok(m.cells.every(c => c.topics.length === 1 && c.transport === 'SHM'));
  assert.equal(S.matrixOf(edges, model, 'nobody').cells.length, 0);
});
test('matrixSize: labels are elided to M.labelChars; the whole is labels plus cells (#510)', () => {
  assert.deepEqual(S.M, { cell: 22, font: 11.5, labelChars: 28, pad: 8, minW: 190 });
  const long = S.matrixSize({ order: ['/' + 'x'.repeat(47), '/b'] });
  assert.equal(long.labelW, 28 * 6.5);
  assert.ok(long.w >= long.labelW + 2 * S.M.cell + S.M.pad);
  // the turned label of the first column (28 characters) ends inside the frame (#516)
  assert.ok(long.w >= long.labelW + S.M.cell / 2 + 28 * 6.5 * Math.SQRT1_2);
  // the head summary and the switch fit beside each other
  assert.ok(S.matrixSize({ order: ['/a', '/b'] }, 'x'.repeat(60)).w >= 60 * 6.5 + 15 * 6.5);
  assert.equal(long.h, long.headH + 2 * S.M.cell + S.M.pad);
  assert.ok(long.headH > 0 && long.headH < long.labelW);
  const short = S.matrixSize({ order: ['/a', '/bb'] });
  assert.equal(short.labelW, 3 * 6.5);
  assert.ok(short.w < long.w && short.h < long.h);
});
test('drawnEdges: a matrix draws no arrow inside, only the frame bundles of a folded process (#510)', () => {
  const { model, edges } = clockScene();
  const dense = S.denseProcesses(model, edges);
  const key = [...dense.keys()][0];
  const folded = S.drawnEdges(edges, model, dense, { expanded: new Set(), selection: null });
  const ids = es => es.map(e => e.id).sort();
  for (const opts of [{ matrix: new Set([key]) }, { matrix: new Set([key]), expanded: new Set([key]) }, { matrix: new Set([key]), all: true }]) {
    const drawn = S.drawnEdges(edges, model, dense, opts);
    assert.deepEqual(ids(drawn), ids(folded));
    assert.ok(drawn.every(e => e.frame));
  }
  // not even a selected pair or node, nor a mark, brings an inside arrow back
  const inner = edges.find(e => model.nodes.get(e.source).process_key === key && model.nodes.get(e.target).process_key === key);
  const marked = edges.map(e => e === inner ? { ...e, mark: '+' } : e);
  for (const selection of [{ kind: 'edge', id: inner.id }, { kind: 'pair', id: inner.pairs[0].id }, { kind: 'node', id: inner.source }]) {
    const drawn = S.drawnEdges(marked, model, dense, { matrix: new Set([key]), selection });
    assert.ok(!drawn.some(e => !e.frame && model.nodes.get(e.source).process_key === key && model.nodes.get(e.target).process_key === key));
  }
  // the clock arrows of the selected node leave the bundle, one by one, as in a folded process
  const sel = S.drawnEdges(edges, model, dense, { matrix: new Set([key]), selection: { kind: 'node', id: inner.source } });
  assert.ok(sel.some(e => !e.frame && e.source === '/clock_src' && e.target === inner.source));
  assert.equal(sel.length, folded.length + 1);   // the bundle keeps the other clock arrows
});
test('drawnEdges: without `matrix` the result is what it was (#510)', () => {
  const { model, edges } = denseScene();
  const dense = S.denseProcesses(model, edges);
  const key = [...dense.keys()][0];
  assert.deepEqual(S.drawnEdges(edges, model, dense, { matrix: new Set() }), S.drawnEdges(edges, model, dense));
  assert.equal(S.drawnEdges(edges, model, dense, { expanded: new Set([key]), matrix: new Set() }).length, 46);
});
test('processSummary: a matrix says how many node pairs talk; without a mode the text is unchanged (#510)', () => {
  const info = { label: 'pid 72', nodes: 21, inside: 43, warn: 4 };
  assert.equal(S.processSummary(info, false), 'pid 72 · 43 arrows inside hidden (4 warnings) · show');
  assert.equal(S.processSummary(info, true, 'lines'), 'pid 72 · 43 arrows inside (4 warnings) · hide');
  assert.equal(S.processSummary({ ...info, cells: 40 }, false, 'matrix'), 'pid 72 · 40 node pairs (4 warnings)');
  assert.equal(S.processSummary({ ...info, warn: 0, cells: 1 }, true, 'matrix'), 'pid 72 · 1 node pair');
});
test("layout: without matrices, or with an empty Map, the output is deepEqual to before (#510)", () => {
  const { model: dm } = clockScene();
  const wide = new Set([keyOf(dm, denseNodeNames()[0])]);
  assert.deepEqual(S.layout(dm, wide, new Map()), S.layout(dm, wide));
  assert.deepEqual(S.layout(dm, new Set(), new Map()), S.layout(dm));
  assert.deepEqual(S.layout(model, new Set(), new Map()), S.layout(model));
});
// ------------------------------------------------------------------ the output without matrices, as before #510 (#514)
// test/fixtures/scene_pre510.json is what layout() and drawnEdges() of scene.js gave at 94f924a (the
// first parent of the #510 merge) for the dense, sample and multi-node fixtures, as plain numbers and ids.
// To regenerate it from that scene.js (only if the output of the unchanged inputs is meant to change):
//   git show 94f924a:src/fastdds_transport_viz/web/scene.js > web/scene_pre510.js
//   REGEN_SCENE_SNAPSHOT=scene_pre510.js node --test web/test/scene.test.js   (from the repository root)
//   rm web/scene_pre510.js
const SNAPSHOT_FILE = path.join(__dirname, 'fixtures', 'scene_pre510.json');
/** The numbers, strings and booleans of `o`, and the ids of its pairs: the model behind it is not part of the snapshot. */
const flat = o => {
  const out = {};
  for (const [k, v] of Object.entries(o)) {
    if (['number', 'string', 'boolean'].includes(typeof v)) out[k] = v;
    else if (k === 'pairs' && Array.isArray(v)) out.pairs = v.map(p => p.id);
    else if (k === 'nodes' && Array.isArray(v)) out.nodes = v.map(n => n.id);
  }
  return out;
};
const snapshotOf = Sx => {
  const multi = M.normalizeDocument(JSON.parse(fs.readFileSync(path.join(__dirname, 'fixtures', 'multi_node_process.json'), 'utf8')));
  const out = {};
  const docs = { sample: sample, multi, dense: denseDocument(), clock: denseDocument({ clock: true }) };
  for (const [name, doc] of Object.entries(docs)) {
    M.normalizeDocument(doc);
    const scene = Sx.visibleScene(M.buildModel(doc), allFilter(), false, noDeco());
    const { model: mdl } = scene;
    const edges = Sx.sceneEdges(scene);
    const dense = Sx.denseProcesses(mdl, edges);
    const keys = [...dense.keys()];
    const layouts = { plain: Sx.layout(mdl), ...(keys.length ? { wide: Sx.layout(mdl, new Set(keys)) } : {}) };
    const l = {};
    for (const [k, v] of Object.entries(layouts)) {
      l[k] = { width: v.width, height: v.height, pos: [...v.pos].map(([id, p]) => [id, p.x, p.y, p.w, p.h]),
        hostBoxes: v.hostBoxes.map(flat), zoneBoxes: v.zoneBoxes.map(flat), processBoxes: v.processBoxes.map(flat) };
    }
    const first = mdl.nodes.keys().next().value;
    const drawn = { collapsed: Sx.drawnEdges(edges, mdl, dense, { expanded: new Set(), selection: null }) };
    if (keys.length) {
      drawn.expanded = Sx.drawnEdges(edges, mdl, dense, { expanded: new Set(keys), selection: null });
      drawn.node = Sx.drawnEdges(edges, mdl, dense, { expanded: new Set(), selection: { kind: 'node', id: first } });
    }
    out[name] = { layout: l, drawnEdges: Object.fromEntries(Object.entries(drawn).map(([k, v]) => [k, v.map(flat)])) };
  }
  return JSON.parse(JSON.stringify(out));   // as it reads back from the file: no undefined, no Map
};
if (process.env.REGEN_SCENE_SNAPSHOT) {
  fs.writeFileSync(SNAPSHOT_FILE, `${JSON.stringify(snapshotOf(require(path.resolve(__dirname, '..', process.env.REGEN_SCENE_SNAPSHOT))), null, 1)}\n`);
}
test('layout and drawnEdges without matrices equal the stored output from before #510 (#514)', () => {
  const stored = JSON.parse(fs.readFileSync(SNAPSHOT_FILE, 'utf8'));
  assert.ok(Object.keys(stored).length === 4 && stored.dense.drawnEdges.collapsed.length === 3, 'the snapshot has the four documents');
  assert.deepEqual(snapshotOf(S), stored);
});
test("layout: a matrix is one block at the right of its zone, its rows are the node boxes (#510)", () => {
  const { model: dm, edges } = clockScene();
  const key = keyOf(dm, denseNodeNames()[0]);
  const mx = S.matrixOf(edges, dm, key);
  const size = S.matrixSize(mx);
  const l = S.layout(dm, new Set(), new Map([[key, { order: mx.order, size }]]));
  const pb = l.processBoxes.find(b => b.matrix && b.process === dm.processes.get(key));
  assert.ok(pb);
  assert.equal(pb.matrix.labelW, size.labelW);
  mx.order.forEach((id, i) => {
    const p = l.pos.get(id);
    assert.equal(p.h, S.M.cell);
    assert.equal(p.y, pb.matrix.y + i * S.M.cell);
    assert.ok(p.x >= pb.x && p.x + p.w <= pb.x + pb.w && p.y + p.h <= pb.y + pb.h);
  });
  const zb = l.zoneBoxes.find(z => z.nodes.some(n => n.id === mx.order[0])) || l.hostBoxes[0];
  assert.ok(pb.x + pb.w <= zb.x + zb.w && pb.y + pb.h <= zb.y + zb.h);
  assert.ok(l.height >= pb.y + pb.h && l.width >= pb.x + pb.w);
});

// ---------------------------------------------------------------- topic junctions (#504)
const loadSample = name => {
  const doc = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'sample', name), 'utf8'));
  M.normalizeDocument(doc);
  return doc;
};
const sceneOf = (doc, over = {}) => {
  const sc = S.visibleScene(M.buildModel(doc), { ...allFilter(), hideInternal: false, ...over }, false, noDeco());
  return { sc, edges: S.sceneEdges(sc) };
};
const jpair = (topic, w, r, transport = 'UDPv4', extra = {}) => ({
  id: `${topic}|${w}|${r}|${transport}`, topic: { topic }, writerNode: w, readerNode: r,
  pair: { transport, confidence: 'certain', warnings: [], ...extra } });
const jedge = (vps, over = {}) => ({ id: vps.map(v => v.id).join('+'), source: vps[0].writerNode, target: vps[0].readerNode,
  transport: vps[0].pair.transport, confidence: 'certain', pairs: vps, warn: false, mark: ' ', split: 0, k: 0, ...over });
/** Every writer of `ws` to every reader of `rs` on one topic. */
const jtopic = (topic, ws, rs, transport = 'UDPv4') => ws.flatMap(w => rs.map(r => jpair(topic, w, r, transport)));
const jedges = ps => ps.map(p => jedge([p]));
const W2R3 = [['/a', '/x'], ['/b', '/c', '/d']];   // 2 writers x 3 readers: 5 spokes against 6 arrows
test('junctionEdges: junction.json /chatter (2 writers x 3 readers) becomes 5 spokes that carry every pair once', () => {
  const { edges } = sceneOf(loadSample('junction.json'));
  assert.equal(edges.length, 6);
  const out = S.junctionEdges(edges);
  const spokes = out.filter(e => e.junction === '/chatter');
  assert.equal(spokes.length, 5);   // one out per writer, one in per reader
  assert.equal(spokes.filter(s => s.dir === 'out').length, 2);
  assert.ok(spokes.every(s => /^junction\|\/chatter\|[^|]+\|(out|in)\|\w+$/.test(s.id)));
  assert.ok(spokes.every(s => s.source === 'junction:/chatter' || s.target === 'junction:/chatter'));
  const orig = edges.flatMap(e => e.pairs).filter(p => p.topic.topic === '/chatter');
  const ins = spokes.filter(s => s.dir === 'in').flatMap(s => s.pairs);
  const outs = spokes.filter(s => s.dir === 'out').flatMap(s => s.pairs);
  assert.equal(ins.length, orig.length);
  assert.equal(new Set(ins).size, orig.length);
  assert.deepEqual(new Set(outs), new Set(orig));
  assert.ok(!out.some(e => e.pairs.some(p => p.topic.topic === '/chatter') && !e.junction));
  assert.equal(new Set(out.map(e => e.id)).size, out.length);
  assert.equal(spokes.filter(s => s.warn).length >= 2, true);   // the warned pair marks its writer and reader spoke
});
test('junctionEdges: sample.json and services.json (internal topics hidden) have no topic that takes fewer lines', () => {
  for (const doc of [sample, loadSample('services.json')]) {
    const { edges } = sceneOf(doc, { hideInternal: true });
    assert.ok(edges.length > 0);
    assert.ok(S.junctionEdges(edges) === edges);   // the same array, not a copy
  }
});
test('junctionEdges: nothing to do returns the input array itself', () => {
  const two = jedges(jtopic('/t', ['/a'], ['/b']));
  assert.equal(S.junctionEdges(two), two);
  const e = [{ id: 'f', source: 'frame:x', target: '/b', transport: 'UDPv4', pairs: [jpair('/t', '/a', '/b'), jpair('/t', '/c', '/b')], frame: 'x' }];
  assert.equal(S.junctionEdges(e), e);
});
test('junctionEdges: a topic that does not save lines keeps its arrows (1 x 3, 3 x 1, 2 x 2, 1 x 2 on two transports)', () => {
  const cases = {
    '1 x 3': jtopic('/t', ['/a'], ['/b', '/c', '/d']),
    '3 x 1': jtopic('/t', ['/a', '/b', '/c'], ['/d']),
    '2 x 2': jtopic('/t', ['/a', '/b'], ['/c', '/d']),
    '1 x 2 on two transports': [jpair('/t', '/a', '/b', 'UDPv4'), jpair('/t', '/a', '/b', 'SHM'), jpair('/t', '/a', '/c', 'UDPv4')],
  };
  for (const [name, ps] of Object.entries(cases)) {
    const es = jedges(ps);
    assert.equal(S.junctionEdges(es), es, name);
  }
  // one that saves lines next to one that does not: only the first is replaced
  const mixed = [...jedges(jtopic('/t', ...W2R3)), ...jedges(jtopic('/u', ['/a'], ['/b', '/c', '/d']))];
  const out = S.junctionEdges(mixed);
  assert.equal(out.filter(e => e.junction === '/t').length, 5);
  assert.equal(out.filter(e => !e.junction).length, 3);
  assert.ok(out.filter(e => !e.junction).every(e => e.pairs[0].topic.topic === '/u'));
});
test('junctionEdges: warnDoc decides warn of a spoke and of the rest by the verdict (#566)', () => {
  const warnDoc = { reason_code_severities: { 'some-warning': 'warning' } };
  const ps = jtopic('/t', ['/a', '/b'], ['/x', '/y', '/z']).concat(jtopic('/u', ['/a'], ['/x']));
  ps[0].pair.problem_codes = ['some-warning'];   // /a -> /x on /t: no warning code, a warning by severity
  ps.forEach(p => { p.pair.reasons = []; });
  const out = S.junctionEdges(jedges(ps), { warnDoc });
  const spokes = out.filter(e => e.junction === '/t');
  assert.deepEqual(spokes.filter(s => s.warn).map(s => s.id).length, 2);   // its writer spoke and its reader spoke
  assert.ok(spokes.filter(s => s.warn).every(s => s.pairs.includes(ps[0])));
  assert.ok(out.filter(e => !e.junction).every(e => !e.warn));
  const plain = S.junctionEdges(jedges(ps));
  assert.ok(plain.every(e => !e.warn));   // no warnDoc: a warning code decides
});
test('junctionEdges: services.json and sample_all.json with internal topics keep every pair and unique ids', () => {
  for (const f of ['services.json', 'sample_all.json']) {
    const { edges } = sceneOf(loadSample(f));
    const out = S.junctionEdges(edges);
    assert.ok(out.some(e => e.junction), f);   // /parameter_events: 18 spokes instead of 25 arrows
    assert.deepEqual(new Set(out.flatMap(e => e.pairs)), new Set(edges.flatMap(e => e.pairs)), f);
    assert.equal(new Set(out.map(e => e.id)).size, out.length, f);
  }
});
test('junctionEdges: frame, ghost, client and quiet edges pass through untouched', () => {
  const ps = jtopic('/t', ...W2R3);
  const skip = [{ ...jedge([ps[0]]), frame: 'x' }, { ...jedge([ps[1]]), quiet: true }, { ...jedge([ps[2]]), ghost: {} },
    { ...jedge([ps[0]]), id: 'c', client: true }];
  assert.equal(S.junctionEdges(skip), skip);
  const out = S.junctionEdges([...skip, ...jedges(ps)]);
  for (const e of skip) assert.ok(out.includes(e));
  assert.equal(out.filter(e => e.junction).length, 5);
});
test('junctionEdges: one transport per spoke, parallel spokes spread symmetrically', () => {
  // 3 x 3 on UDPv4 plus /a -> /b on SHM: 10 arrows, 4 out and 4 in spokes
  const ps = [...jtopic('/t', ['/a', '/x', '/y'], ['/b', '/c', '/d']), jpair('/t', '/a', '/b', 'SHM')];
  const spokes = S.junctionEdges(jedges(ps)).filter(e => e.junction);
  assert.equal(spokes.length, 8);
  const aOut = spokes.filter(s => s.dir === 'out' && s.source === '/a');
  assert.deepEqual(aOut.map(s => s.transport).sort(), ['SHM', 'UDPv4']);
  assert.deepEqual(aOut.map(s => s.k).sort(), [-0.5, 0.5]);
  assert.deepEqual(spokes.filter(s => s.target === '/b').map(s => s.k).sort(), [-0.5, 0.5]);
  assert.deepEqual(spokes.filter(s => s.target === '/c').map(s => s.k), [0]);
});
test('junctionEdges: a node that writes and reads gets an out and an in spoke', () => {
  // writers /a /x /b, readers /b /c /d: 8 arrows, 6 spokes
  const ps = [...jtopic('/t', ['/a', '/x'], ['/b', '/c', '/d']), ...jtopic('/t', ['/b'], ['/c', '/d'])];
  const spokes = S.junctionEdges(jedges(ps)).filter(e => e.junction);
  assert.equal(spokes.length, 6);
  assert.deepEqual(spokes.filter(s => s.source === '/b' || s.target === '/b').map(s => s.dir).sort(), ['in', 'out']);
});
test('junctionEdges: a bundle of several topics keeps the pairs of the others', () => {
  const ts = jtopic('/t', ...W2R3), keep = jpair('/u', '/a', '/b', 'UDPv4', { warnings: ['w'] });
  const both = jedge([ts[0], keep], { warn: true, mark: '~', split: 0 });
  const out = S.junctionEdges([both, ...jedges(ts.slice(1))]);
  const rest = out.filter(e => !e.junction);
  assert.equal(rest.length, 1);
  assert.equal(rest[0].id, both.id);
  assert.deepEqual(rest[0].pairs, [keep]);
  assert.equal(rest[0].warn, true);
  const only = jedge([ts[0], jpair('/u', '/a', '/b', 'UDPv4')], { warn: true });
  const r2 = S.junctionEdges([only, ...jedges(ts.slice(1))]).find(e => !e.junction);
  assert.equal(r2.warn, false);
});
test('junctionEdges: warn, likely, mark and split aggregate over the pairs of a spoke', () => {
  const ps = jtopic('/t', ['/a', '/x'], ['/b', '/c', '/d']);
  const [a, b, c] = ps;   // /a -> /b, /a -> /c, /a -> /d
  b.pair.warnings = ['w'];
  const marks = new Map([[M.keyId(M.pairKey(a.topic, a.pair)), { mark: '+' }]]);
  const edges = jedges(ps);
  edges[1].confidence = 'likely';
  const out = S.junctionEdges(edges, { marks });
  const aOut = out.find(e => e.junction && e.dir === 'out' && e.source === '/a');
  assert.equal(aOut.pairs.length, 3);
  assert.equal(aOut.warn, true);
  assert.equal(aOut.confidence, 'likely');
  assert.equal(aOut.mark, '+');
  const dIn = out.find(e => e.junction && e.target === '/d');
  assert.equal(dIn.warn, false);
  assert.equal(dIn.confidence, 'certain');
});
test('junctionPoints: beside the writers, at the mean height, never inside a node box', () => {
  const doc = loadSample('junction.json');
  const { sc, edges } = sceneOf(doc);
  const spokes = S.junctionEdges(edges).filter(e => e.junction);
  const pos = S.layout(sc.model).pos;
  const pts = S.junctionPoints(spokes, pos, S.L);
  assert.equal(pts.size, 1);
  const { x } = pts.get('junction:/chatter');
  for (const b of pos.values()) assert.ok(!(x >= b.x && x <= b.x + b.w), `x ${x} lies inside a box at ${b.x}`);
  // junction.json has one host: all nodes share a column, the junction lies well right of every box
  for (const b of pos.values()) assert.ok(x >= b.x + b.w + 100);
});
test('junctionPoints: x follows the writers, writers to the left or to the right', () => {
  const ps = jtopic('/t', ['/w1', '/w2'], ['/r1', '/r2', '/r3']);
  const rects = new Map([['/w1', { x: 100, y: 0, w: 190, h: 46 }], ['/w2', { x: 100, y: 66, w: 190, h: 46 }],
    ['/r1', { x: 400, y: 0, w: 190, h: 46 }], ['/r2', { x: 400, y: 66, w: 190, h: 46 }], ['/r3', { x: 400, y: 132, w: 190, h: 46 }]]);
  const pts = S.junctionPoints(S.junctionEdges(jedges(ps)), rects, S.L);
  assert.deepEqual(pts.get('junction:/t'), { x: 290 + S.L.colGap / 2, y: (23 + 89 + 23 + 89 + 155) / 5 });
  const flipped = new Map([...rects].map(([id, b]) => [id, { ...b, x: b.x === 100 ? 400 : 100 }]));
  const p2 = S.junctionPoints(S.junctionEdges(jedges(ps)), flipped, S.L);
  assert.equal(p2.get('junction:/t').x, 400 - S.L.colGap / 2);
});
test('junctionPoints: writers and readers in one column put the junction right of every box', () => {
  const ps = jtopic('/t', ['/w1', '/w2'], ['/r1', '/r2', '/r3']);
  const rects = new Map(['/w1', '/w2', '/r1', '/r2', '/r3'].map((id, i) => [id, { x: 100, y: i * 66, w: 190, h: 46 }]));
  const { x } = S.junctionPoints(S.junctionEdges(jedges(ps)), rects, S.L).get('junction:/t');
  for (const b of rects.values()) assert.ok(x >= b.x + b.w + 100, `x ${x} clears the box ending at ${b.x + b.w}`);
});
test('junctionPoints: junctions on the same x keep 16 px apart', () => {
  const rects = new Map([['/w1', { x: 100, y: 0, w: 190, h: 46 }], ['/w2', { x: 100, y: 0, w: 190, h: 46 }],
    ['/r1', { x: 400, y: 0, w: 190, h: 46 }], ['/r2', { x: 400, y: 0, w: 190, h: 46 }], ['/r3', { x: 400, y: 0, w: 190, h: 46 }]]);
  const ps = ['/t', '/u', '/v'].flatMap(t => jtopic(t, ['/w1', '/w2'], ['/r1', '/r2', '/r3']));
  const pts = [...S.junctionPoints(S.junctionEdges(jedges(ps)), rects, S.L).values()].sort((a, b) => a.y - b.y);
  assert.equal(pts.length, 3);
  for (let i = 1; i < pts.length; i++) assert.ok(pts[i].y - pts[i - 1].y >= 16);
});

test('spreadLabels: no two edge labels of sample_all.json (internal topics shown) intersect (#566)', () => {
  const doc = loadSample('sample_all.json');
  const { sc, edges } = sceneOf(doc);
  const { pos } = S.layout(sc.model);
  const out = S.junctionEdges(edges);
  const jp = S.junctionPoints(out, pos, S.L);
  const rect = id => (id.startsWith('junction:') ? { x: jp.get(id).x, y: jp.get(id).y, w: 0, h: 0 } : pos.get(id));
  const boxes = out.map(e => {
    const mid = S.edgeMidpoint(S.edgeCurve(rect(e.source), rect(e.target), e.junction ? e.k * 1.8 : e.k));
    const w = (e.junction ? e.transport.length * 8 : S.edgeLabel(e).length * 7) + 16;   // an estimate of the text and the pill
    return { x: mid.x - w / 2, y: mid.y - 6 - 15, w, h: 19 };
  });
  const hits = bs => { let n = 0; for (let i = 0; i < bs.length; i++) for (let j = i + 1; j < bs.length; j++) {
    const a = bs[i], b = bs[j];
    if (a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h) n++;
  } return n; };
  assert.ok(hits(boxes) > 0, 'the fixture must have labels that collide');
  // the junction names are fixed obstacles: centred above the dot, about 8 px per character
  const names = [...jp].map(([id, pt]) => ({ x: pt.x - (id.length - 9) * 4 - 4, y: pt.y - 24, w: (id.length - 9) * 8 + 8, h: 20, fixed: true }));
  const all = [...boxes, ...names];
  const dy = S.spreadLabels(all);
  assert.equal(hits(all.map((b, i) => ({ ...b, y: b.y + dy[i] }))), 0);
  assert.ok(dy.slice(boxes.length).every(d => d === 0), 'a junction name does not move');
  assert.ok(dy.slice(0, boxes.length).some(d => d < 0) && dy.some(d => d > 0), 'labels move up and down');
  // the old method pushed down only: the cluster method moves less
  const down = bs => { const dys = bs.map(() => 0), placed = [];
    for (const i of bs.map((b, k) => k).sort((a, b) => bs[a].y - bs[b].y || a - b)) {
      let y = bs[i].y;
      for (let h = true; h;) { h = false; for (const q of placed) if (bs[i].x < q.x + q.w + 2 && q.x < bs[i].x + bs[i].w + 2 && y < q.y + q.h + 2 && q.y < y + bs[i].h + 2) { y = q.y + q.h + 2; h = true; } }
      dys[i] = y - bs[i].y; placed.push({ ...bs[i], y });
    } return dys; };
  const mean = ds => ds.reduce((s, d) => s + Math.abs(d), 0) / ds.length, max = ds => Math.max(...ds.map(Math.abs));
  const mine = dy.slice(0, boxes.length), old = down(boxes);
  assert.ok(mean(mine) < mean(old) * 0.75, `mean move ${mean(mine)} vs ${mean(old)}`);
  assert.ok(max(mine) <= 140, `max move ${max(mine)}`);
  assert.deepEqual(S.spreadLabels([{ x: 0, y: 0, w: 10, h: 10 }, { x: 50, y: 0, w: 10, h: 10 }]), [0, 0]);
});

test('spreadLabels: several fixed boxes never move and no label lands on one (#566)', () => {
  const fx = [{ x: 0, y: 100, w: 60, h: 20, fixed: true }, { x: 20, y: 110, w: 60, h: 20, fixed: true }];   // overlap each other
  const labels = [95, 100, 105].map(y => ({ x: 10, y, w: 50, h: 19 }));
  const all = [...labels, ...fx];
  const dy = S.spreadLabels(all);
  assert.deepEqual(dy.slice(labels.length), [0, 0], 'fixed boxes keep their y');
  const placed = all.map((b, i) => ({ ...b, y: b.y + dy[i] }));
  const hit = (a, b) => a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
  for (let i = 0; i < labels.length; i++) {
    for (const f of placed.slice(labels.length)) assert.ok(!hit(placed[i], f), `label ${i} on a fixed box`);
    for (let j = i + 1; j < labels.length; j++) assert.ok(!hit(placed[i], placed[j]), `labels ${i} and ${j}`);
  }
});

test('spreadLabels: a label is not thrown beyond two label heights from where it wants to be, even onto a fixed box (#566)', () => {
  // a fixed column 400 high: no gap near the label, so it stays at its place (overlapping) instead of going below the column
  const all = [{ x: 0, y: 100, w: 50, h: 19 }, { x: 0, y: 0, w: 60, h: 400, fixed: true }];
  const dy = S.spreadLabels(all);
  assert.equal(dy[0], 0);
  assert.equal(dy[1], 0);
});

test('spreadLabels: 2000 boxes are spread quickly (sort and sweep)', () => {
  const boxes = Array.from({ length: 2000 }, (_, i) => ({ x: (i % 10) * 30, y: (i * 7) % 3000, w: 80, h: 19, fixed: i % 50 === 0 }));
  const t0 = Date.now();
  const dy = S.spreadLabels(boxes);
  assert.ok(Date.now() - t0 < 200, `took ${Date.now() - t0} ms`);
  assert.equal(dy.length, 2000);
});

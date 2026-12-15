// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// Unit tests of web/model.js (run: node --test web/test).
'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const M = require('../model.js');
const load = name => JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'sample', name), 'utf8'));
const sample = load('sample.json');
const services = load('services.json');   // the #84 service / action capture

const allFilter = () => ({ topic: '', node: '', transports: new Set(M.TRANSPORTS), hideInternal: true });

test('humanBytes: SI prefixes and 3 significant digits', () => {
  assert.equal(M.humanBytes(23, 'B/s'), '23 B/s');
  assert.equal(M.humanBytes(1310, 'B'), '1.31 kB');
  assert.equal(M.humanBytes(63400000, 'B'), '63.4 MB');
  assert.equal(M.humanBytes(16668618752, 'B'), '16.7 GB');
  assert.equal(M.humanBytes(0, 'B'), '0 B');
  assert.equal(M.humanBytes(7.63e6, 'B'), '7.63 MB');
});

test('measuredText: every cell value', () => {
  assert.equal(M.measuredText(null), '');
  assert.equal(M.measuredText({ available: false }), '');
  assert.equal(M.measuredText({ available: true, transports: [], delivered: false }), 'none');
  assert.equal(M.measuredText({ available: true, transports: [], delivered: true }), 'none (delivered)');
  assert.equal(M.measuredText({ available: true, transports: ['SHM'], packets: 0 }), 'SHM (idle)');
  // a delivery proof without a measured packet is not idle (#149)
  assert.equal(
    M.measuredText({ available: true, transports: ['SHM'], packets: 0, delivered: true }),
    'SHM (unmeasured, delivered)');
  assert.equal(M.measuredText({ available: true, transports: ['SHM', 'UDPv4'], packets: 47, bytes: 1310 }), 'SHM+UDPv4 47 pkt 1.31 kB');
  assert.equal(M.measuredText({ available: true, transports: ['SHM'], packets: 3 }), 'SHM 3 pkt');
  // with measured.locators the addresses replace the bare kinds
  const locators = [{ kind: 'UDPv4', address: '127.0.0.1', port: 7413 }, { kind: 'SHM', address: '', port: 8169 }];
  assert.equal(
    M.measuredText({ available: true, transports: ['UDPv4', 'SHM'], locators, packets: 47, bytes: 1310 }),
    'UDPv4 127.0.0.1:7413 + SHM:8169 47 pkt 1.31 kB');
  assert.equal(
    M.measuredText({ available: true, transports: ['SHM'], locators: [locators[1]], packets: 0 }),
    'SHM:8169 (idle)');
});

test('measuredText: a pair delivered inside one process (#201)', () => {
  // nothing is sent, so nothing can be measured: the cell says why, not that a packet is missing
  assert.equal(
    M.measuredText({ available: true, transports: [], delivered: true }, ['intra-process']),
    'none (intra-process)');
  assert.equal(
    M.measuredText({ available: true, transports: ['SHM'], packets: 0, delivered: true }, ['intra-process']),
    'SHM (intra-process)');
  // without a delivery it is idle like any other pair
  assert.equal(
    M.measuredText({ available: true, transports: ['SHM'], packets: 0 }, ['intra-process']),
    'SHM (idle)');
  // and measured packets leave the reason behind (apply_stats drops it)
  assert.equal(
    M.measuredText({ available: true, transports: ['SHM'], packets: 3, delivered: true }, []),
    'SHM 3 pkt');
});

test('escapeHtml', () => {
  assert.equal(M.escapeHtml('<a href="x">&\'</a>'), '&lt;a href=&quot;x&quot;&gt;&amp;&#39;&lt;/a&gt;');
  assert.equal(M.escapeHtml(42), '42');
});

test('filterRegex: empty and invalid patterns filter nothing', () => {
  assert.equal(M.filterRegex(''), null);
  assert.equal(M.filterRegex('('), null);
  assert.ok(M.filterRegex('^/chatter$').test('/chatter'));
});

test('buildModel: nodes, hosts and pairs from the sample document', () => {
  const m = M.buildModel(sample);
  assert.ok(m.nodes.size >= 2, 'nodes');
  assert.ok(m.hosts.length >= 1, 'hosts');
  const total = sample.topics.reduce((a, t) => a + t.pairs.length, 0);
  assert.equal(m.pairs.length, total);
  for (const vp of m.pairs) {
    assert.ok(vp.writer && vp.reader, 'endpoints resolved by guid');
    assert.equal(vp.writer.guid, vp.pair.writer_guid);
    assert.ok(m.nodes.has(vp.writerNode) && m.nodes.has(vp.readerNode));
  }
  // every node belongs to exactly one host column, hosts sorted with "local" first
  const inHosts = new Set(m.hosts.flatMap(h => h.nodes.map(n => n.id)));
  assert.deepEqual([...inHosts].sort(), [...m.nodes.keys()].sort());
  if (m.hosts.some(h => h.label === 'local')) assert.equal(m.hosts[0].label, 'local');
  // publishers/subscriptions sorted by topic name
  for (const n of m.nodes.values()) {
    const names = n.pubs.map(p => p.topic.topic);
    assert.deepEqual(names, [...names].sort((a, b) => a.localeCompare(b)));
  }
});

test('buildModel: service endpoints without a node name fall back to the participant', () => {
  const doc = {
    topics: [
      { dds_topic: 'rt/chatter', topic: '/chatter', unmatched_reasons: [], pairs: [{ writer_guid: 'W', reader_guid: 'R', transport: 'SHM', confidence: 'certain', reasons: [], warnings: [] }],
        writers: [{ guid: 'W', node: '/talker', participant_guid_prefix: 'P1', host: 'local' }],
        readers: [{ guid: 'R', node: '/listener', participant_guid_prefix: 'P2', host: 'local' }] },
      { dds_topic: 'rq/add', topic: '/add', unmatched_reasons: ['no-matching-reader'], pairs: [],
        writers: [{ guid: 'S', node: '', participant_guid_prefix: 'P1', host: 'local' }, { guid: 'X', node: '', participant_guid_prefix: 'P9', host: 'host:1' }],
        readers: [] },
    ],
  };
  const m = M.buildModel(doc);
  assert.ok(m.nodes.has('/talker') && m.nodes.has('participant P9'));
  assert.equal(m.nodes.get('/talker').unmatched.length, 1, 'service writer attributed to the talker node');
  assert.equal(m.nodes.get('participant P9').host, 'host:1');
  assert.equal(m.hosts.map(h => h.label).join(','), 'local,host:1');
});

test('/bond is internal: hidden by hideInternal, shown without it (#509)', () => {
  const doc = JSON.parse(JSON.stringify(sample));
  const src = doc.topics.find(t => t.topic === '/chatter');
  const bond = JSON.parse(JSON.stringify(src));
  bond.topic = '/bond';
  bond.dds_topic = 'rt/bond';
  doc.topics.push(bond);
  const m = M.buildModel(doc);
  const f = allFilter();
  const hidden = M.visiblePairs(m, f);
  assert.ok(hidden.every(vp => vp.topic.topic !== '/bond'));
  f.hideInternal = false;
  const shown = M.visiblePairs(m, f);
  assert.ok(shown.some(vp => vp.topic.topic === '/bond'));
  assert.ok(M.isInternalTopic({ topic: '/bond' }));
});
test('visiblePairs: internal topics, transports, topic and node regexes', () => {
  const m = M.buildModel(sample);
  const f = allFilter();
  const all = M.visiblePairs(m, f);
  assert.ok(all.every(vp => !M.INTERNAL_TOPICS.has(vp.topic.topic)));
  f.hideInternal = false;
  assert.ok(M.visiblePairs(m, f).length >= all.length);
  f.hideInternal = true;
  f.transports = new Set(['NONE']);
  assert.equal(M.visiblePairs(m, f).length, all.filter(vp => vp.pair.transport === 'NONE').length);
  f.transports = new Set(M.TRANSPORTS);
  f.topic = '^/chatter$';
  const chatter = M.visiblePairs(m, f);
  assert.ok(chatter.length >= 1 && chatter.every(vp => vp.topic.topic === '/chatter'));
  f.topic = '(';   // invalid: filters nothing
  assert.equal(M.visiblePairs(m, f).length, all.length);
  f.topic = '';
  f.node = 'listener';
  const byNode = M.visiblePairs(m, f);
  assert.ok(byNode.length >= 1);
  assert.ok(byNode.every(vp => /listener/.test(vp.writerNode) || /listener/.test(vp.readerNode)));
  f.node = 'no-such-node';
  assert.equal(M.visiblePairs(m, f).length, 0);
});

test('visiblePairs: folded native-buffer companion topics count as internal', () => {
  const doc = load('sample.json');
  const chatter = doc.topics.find(t => t.topic === '/chatter');
  const companion = JSON.parse(JSON.stringify(chatter));
  companion.topic = '/chatter/_buf_cpu';
  companion.dds_topic = 'rt/chatter/_buf_cpu';
  for (const ep of [...companion.writers, ...companion.readers]) ep.buffer_parent_guid = ep.guid;
  doc.topics.push(companion);
  assert.ok(M.isFoldedBufferCompanion(companion));
  assert.ok(!M.isFoldedBufferCompanion(chatter));
  assert.ok(!M.isFoldedBufferCompanion({ topic: '/x/_buf_cpu', writers: [], readers: [] }));
  const f = allFilter();
  const count = () => M.visiblePairs(M.buildModel(doc), f).filter(vp => vp.topic.topic === '/chatter/_buf_cpu').length;
  assert.equal(count(), 0);
  f.hideInternal = false;
  assert.equal(count(), companion.pairs.length);
  delete companion.readers[0].buffer_parent_guid;   // an unmatched companion stays visible
  f.hideInternal = true;
  assert.equal(count(), companion.pairs.length);
});

test('visibleNodesModel: matching nodes stay even without pairs, partners are kept', () => {
  const m = M.buildModel(sample);
  const none = M.visibleNodesModel(m, [], '');
  assert.equal(none.model, m);
  assert.equal(none.matched('/talker'), false);
  const f = allFilter();
  f.node = 'no-such-node';
  const empty = M.visibleNodesModel(m, M.visiblePairs(m, f), f.node);
  assert.equal(empty.model.nodes.size, 0);
  assert.equal(empty.model.hosts.length, 0);
  f.node = 'talker';
  const pairs = M.visiblePairs(m, f);
  const r = M.visibleNodesModel(m, pairs, f.node);
  for (const vp of pairs) assert.ok(r.model.nodes.has(vp.writerNode) && r.model.nodes.has(vp.readerNode));
  for (const id of r.model.nodes.keys()) {
    assert.ok(r.matched(id) || pairs.some(vp => vp.writerNode === id || vp.readerNode === id));
  }
  assert.ok([...r.model.nodes.keys()].some(id => r.matched(id)));
  for (const h of r.model.hosts) assert.ok(h.nodes.length > 0);
});

test('bundle: by writer node, reader node, transport and confidence; warn flag', () => {
  const mk = (w, r, transport, confidence, warnings = []) => ({ writerNode: w, readerNode: r, pair: { transport, confidence, warnings } });
  const edges = M.bundle([
    mk('/a', '/b', 'SHM', 'certain'),
    mk('/a', '/b', 'SHM', 'certain', ['measured-transport-mismatch']),
    mk('/a', '/b', 'SHM', 'likely'),
    mk('/a', '/c', 'UDPv4', 'certain'),
  ]);
  assert.equal(edges.length, 3);
  const ab = edges.find(e => e.target === '/b' && e.confidence === 'certain');
  assert.equal(ab.pairs.length, 2);
  assert.equal(ab.warn, true);
  assert.equal(edges.find(e => e.confidence === 'likely').warn, false);
  assert.equal(edges.find(e => e.target === '/c').transport, 'UDPv4');
});

test('bundle with a document: warn is the verdict of the table, not a warning code', () => {
  const mk = (pair) => ({ writerNode: '/a', readerNode: '/b', pair: { transport: 'SHM', confidence: 'certain', warnings: [], ...pair } });
  const modern = { reason_code_severities: { 'some-warning': 'warning', 'some-error': 'error', 'some-info': 'info' } };
  // no warning code, but a problem code of severity warning: the table says warning
  assert.equal(M.bundle([mk({ problem_codes: ['some-warning'] })], modern)[0].warn, true);
  assert.equal(M.bundle([mk({ problem_codes: ['some-error'] })], modern)[0].warn, true);
  // an info code only: the table shows ok, so no warn
  assert.equal(M.bundle([mk({ warnings: ['some-info'], problem_codes: [] })], modern)[0].warn, false);
  assert.equal(M.bundle([mk({ problem_codes: [] })], modern)[0].warn, false);
  // a document of before severities: its warnings are the warnings, as without a document
  const legacy = {};
  assert.equal(M.bundle([mk({ warnings: ['measured-transport-mismatch'] })], legacy)[0].warn, true);
  assert.equal(M.bundle([mk({})], legacy)[0].warn, false);
  // the verdict of the table, also here: a NONE pair is an error without any warning, and a
  // contradicted incompatibility still warns through the code that says it was delivered
  assert.equal(M.bundle([mk({ transport: 'NONE', reasons: [] })], legacy)[0].warn, true);
  const delivered = mk({ warnings: ['qos-incompatible-reliability', 'qos-incompatible-but-delivered'], reasons: [] });
  assert.equal(M.pairVerdict(delivered.pair, legacy).level, 'warning');
  assert.equal(M.bundle([delivered], legacy)[0].warn, true);
  // no document: a warning code decides, as before
  assert.equal(M.bundle([mk({ warnings: ['x'] })])[0].warn, true);
  assert.equal(M.bundle([mk({ problem_codes: ['some-warning'] })])[0].warn, false);
});

test('participantShmText: the endpoint panel line from the `participants` entry (#125)', () => {
  assert.equal(M.participantShmText(null, 'P1'), '');
  assert.equal(M.participantShmText({ topics: [] }, 'P1'), '', 'a document written before #125');
  const doc = { participants: [
    { guid_prefix: 'P1', own: false, shm_visibility: 'visible',
      shm_ports: [{ port: 7417, lock: 'held', announced_by: 1, proof: true }, { port: 7001, lock: 'held', announced_by: 2, proof: false }] },
    { guid_prefix: 'P4', own: false, shm_visibility: 'visible',
      shm_ports: [{ port: 7000, lock: 'held', announced_by: 2, proof: false, held_twice: true }] },
    { guid_prefix: 'P2', own: false, shm_visibility: 'not-visible', shm_ports: [{ port: 7419, lock: 'absent', announced_by: 1, proof: true }] },
    { guid_prefix: 'P9', own: true, shm_visibility: 'unprobed', shm_ports: [] },
  ] };
  assert.equal(M.participantShmText(doc, 'P1'), 'visible · ports 7417 held, 7001 held (2 participants) (no proof)');
  assert.equal(M.participantShmText(doc, 'P2'), 'not-visible · ports 7419 absent');
  assert.equal(M.participantShmText(doc, 'P4'), 'visible · ports 7000 held (2 participants) (no proof) (held twice)', '#616');
  assert.equal(M.participantShmText(doc, 'P9'), "unprobed (the tool's own) · no SHM port");
  assert.equal(M.participantShmText(doc, 'P3'), '', 'a participant the document does not list');
  // the shipped split sample: the tool in a third IPC namespace, the nodes' ports absent
  const split = load('shm_split.json');
  const chatter = split.topics.find(t => t.topic === '/chatter');
  const text = M.participantShmText(split, chatter.writers[0].participant_guid_prefix);
  assert.match(text, /^not-visible · ports 7000 own \(3 participants\) \(no proof\), \d+ absent$/);
  assert.ok(split.participants.some(p => p.own && M.participantShmText(split, p.guid_prefix).startsWith("unprobed (the tool's own)")));
});

test('datasharingText: the endpoint panel row from the segment visibility (#163)', () => {
  assert.equal(M.datasharingText(null, true), '');
  assert.equal(M.datasharingText({ datasharing_history_bytes: null }, true), '', 'a document before #163');
  assert.equal(M.datasharingText({ datasharing_history_bytes: 4016 }, true), 'history 4.02 kB in /dev/shm', 'before #163: the size only');
  assert.equal(M.datasharingText({ datasharing_history_bytes: null, datasharing_segment_visibility: 'unprobed' }, true), '', 'no data-sharing on this endpoint');
  assert.equal(M.datasharingText({ datasharing_history_bytes: 4016, datasharing_segment_visibility: 'visible' }, true), 'history 4.02 kB in /dev/shm · segment visible');
  assert.equal(M.datasharingText({ datasharing_history_bytes: null, datasharing_segment_visibility: 'not-visible' }, true), 'history segment not-visible');
  assert.equal(M.datasharingText({ datasharing_history_bytes: null, datasharing_segment_visibility: 'visible' }, false), 'notification segment visible');
  assert.equal(M.datasharingText({ datasharing_history_bytes: null, datasharing_segment_visibility: 'not-visible' }, false), 'notification segment not-visible');
});

test('typeHashText: the endpoint panel row from the REP-2011 type hash (#85)', () => {
  const hash = 'RIHS01_' + '0123456789abcdef'.repeat(4);
  assert.equal(M.typeHashText(null), null);
  assert.equal(M.typeHashText({}), null, 'a document before #85, or an endpoint on Humble');
  assert.equal(M.typeHashText({ type_hash: '' }), null);
  assert.deepEqual(M.typeHashText({ type_hash: hash }), { short: '01234567', full: hash });
  assert.deepEqual(
    M.typeHashText({ type_hash: 'RIHS02_ff' }), { short: 'RIHS02_f', full: 'RIHS02_ff' },
    'a version this viewer does not know is shown as it is');
});

test('unboundedText: the members that make a type unbounded (#251)', () => {
  assert.equal(M.unboundedText(null), '');
  assert.equal(M.unboundedText({}), '', 'a document before #251');
  assert.equal(M.unboundedText({ type_bounded: null, type_unbounded_members: [] }), '');
  assert.equal(M.unboundedText({ type_bounded: true, type_unbounded_members: [] }), '');
  assert.equal(M.unboundedText({ type_bounded: false }), '');
  assert.equal(
    M.unboundedText({ type_bounded: false, type_unbounded_members: ['header.frame_id: string', 'data: uint8[]'] }),
    'header.frame_id: string, data: uint8[]');
});

test('shmText: summary line, stale count, visibility and warnings with descriptions', () => {
  assert.equal(M.shmText(null), '');
  assert.equal(M.shmText({ available: false }), '');
  const shm = { available: true, path: '/dev/shm', total_bytes: 16668618752, used_bytes: 396000000, fastdds_bytes: 63400000,
    segments: 114, stale_segments: 110, ports: 14, stale_ports: 7, datasharing_histories: 1, nodes_visible: false,
    warnings: ['shm-stale-files'] };
  const html = M.shmText(shm, { 'shm-stale-files': 'stale "files"' });
  assert.ok(html.startsWith('shared memory: /dev/shm 396 MB used of 16.7 GB · Fast DDS 63.4 MB in 114 segment(s), 14 port(s), 1 data-sharing history (117 stale) · nodes in another IPC namespace '));
  assert.ok(html.includes('<b>!shm-stale-files</b>'));
  assert.ok(html.includes('title="stale &quot;files&quot;"'), 'description escaped into the title');
  // the remedy joins the tooltip when the document carries one
  const withFix = M.shmText(shm, { 'shm-stale-files': 'stale files.' }, { 'shm-stale-files': "run 'fastdds shm clean'" });
  assert.ok(withFix.includes('title="stale files. Fix: run &#39;fastdds shm clean&#39;"'), withFix);
  shm.datasharing_histories = 2; shm.stale_segments = 0; shm.stale_ports = 0; shm.nodes_visible = true; shm.warnings = [];
  assert.equal(M.shmText(shm), 'shared memory: /dev/shm 396 MB used of 16.7 GB · Fast DDS 63.4 MB in 114 segment(s), 14 port(s), 2 data-sharing histories');
  // the readers' notification segments only when there are some
  shm.datasharing_notifications = 3;
  assert.equal(M.shmText(shm), 'shared memory: /dev/shm 396 MB used of 16.7 GB · Fast DDS 63.4 MB in 114 segment(s), 14 port(s), 2 data-sharing histories, 3 data-sharing notification(s)');
});

const overflow = () => JSON.parse(fs.readFileSync(path.join(__dirname, '..', '..', 'test', 'fixtures', 'host_overflow.json'), 'utf8'));

test('hostText: counters, unknown ones, and who lost datagrams (#252)', () => {
  assert.equal(M.hostText(undefined), '', 'a document before #252 says nothing');
  const doc = overflow();
  const host = doc.host;
  const [o] = host.overflows;
  const html = M.hostText(host, doc.reason_code_descriptions, doc.reason_code_remedies);
  assert.ok(html.startsWith(`host: the tool&#39;s network namespace over ${host.window_s.toFixed(1)} s · UDP receive-buffer drops ${host.udp.rcvbuf_errors} (IPv6 0), send-buffer errors 0 (IPv6 0), failed IP reassemblies 0 (IPv6 0) · net.core.rmem_max ${host.sysctl.rmem_max} · sockets of ${host.participants_checked} of ${host.participants_checked + host.participants_unchecked} participant(s) checked · `), html);
  assert.ok(html.includes(`<b>!udp-receive-buffer-overflow</b></span>: ${o.nodes.join(', ')} lost at least ${o.drops} datagram(s) on UDPv4 port ${o.port}`), html);
  assert.ok(html.includes('net.core.rmem_max=&lt;bytes&gt;'), 'the remedy is in the tooltip');
  host.udp.rcvbuf_errors = null;
  host.udp6.rcvbuf_errors = null;
  host.sysctl.rmem_max = null;
  o.nodes = [];
  host.other_host_participants = 2;
  host.warnings.push('ip-reassembly-failed', 'host-counters-unreadable', '<i>');
  const unknown = M.hostText(host);
  assert.ok(unknown.includes('receive-buffer drops n/a (IPv6 n/a), send'), unknown);
  assert.ok(unknown.includes('rmem_max n/a'), unknown);
  assert.ok(unknown.includes('; 2 on another host id'), unknown);
  assert.ok(unknown.includes(`participant ${o.guid_prefix} lost`), unknown);
  assert.ok(unknown.includes('!ip-reassembly-failed</b></span>: may not be DDS traffic'), unknown);
  assert.ok(unknown.includes('!host-counters-unreadable</b></span>: n/a is unknown, not 0'), unknown);
  assert.ok(unknown.includes('&lt;i&gt;') && !unknown.includes('<i>'), unknown);
  o.nodes = ['<u>'];
  assert.ok(M.hostText(host).includes('&lt;u&gt; lost'));
});

test('hostText: the interfaces that carry multicast, said with multicast-unavailable only (#252)', () => {
  const host = { sysctl: { rmem_max: 4194304 }, warnings: ['multicast-unavailable'], multicast_interfaces: 0 };
  const html = M.hostText(host, { 'multicast-unavailable': 'no flag' }, { 'multicast-unavailable': 'name <peers>' });
  assert.ok(html.includes('· net.core.rmem_max 4194304 · interfaces that carry multicast: 0 · sockets of'), html);
  assert.ok(html.includes('title="no flag Fix: name &lt;peers&gt;"><b>!multicast-unavailable</b></span>: SIMPLE discovery finds other hosts by multicast'), html);
  // a document that lost the count still says the code; a count without the code is no finding
  assert.ok(M.hostText({ warnings: ['multicast-unavailable'], multicast_interfaces: '<b>' }).includes('carry multicast: 0 ·'));
  for (const h of [{ multicast_interfaces: 0 }, { multicast_interfaces: 2, warnings: [] }, { multicast_interfaces: null }, {}, { warnings: 'multicast-unavailable' }]) {
    assert.ok(!M.hostText(h).includes('carry multicast'), JSON.stringify(h));
  }
});

test('hostText: the pairs whose datagrams leave in 8 or more IP fragments, no interface named (#252)', () => {
  const host = { sysctl: { rmem_max: 4194304 }, warnings: ['udp-fragmentation-heavy'],
    fragmentation: [
      { writer_guid: 'W1', reader_guid: 'R1', mtu: 1500, sample_bytes: 60000, ip_fragments: 41 },
      { writer_guid: 'W2', reader_guid: 'R2', mtu: 1500, sample_bytes: 4000, ip_fragments: 3 },
      { writer_guid: 'W3', reader_guid: 'R3', mtu: 9000, sample_bytes: 64000, ip_fragments: 8 }] };
  const html = M.hostText(host, { 'udp-fragmentation-heavy': 'many fragments' }, { 'udp-fragmentation-heavy': 'set <maxMessageSize>' });
  assert.ok(html.includes('· net.core.rmem_max 4194304 · UDP datagrams in many IP fragments: 2 pair(s), the most about 60000 B in 41 IP fragments at MTU 1500 · sockets of'), html);
  assert.ok(html.includes('title="many fragments Fix: set &lt;maxMessageSize&gt;"><b>!udp-fragmentation-heavy</b></span>: one lost fragment loses the whole datagram'), html);
  const odd = { fragmentation: [{ ip_fragments: 9, mtu: '<b>', sample_bytes: null }] };
  assert.ok(M.hostText(odd).includes('fragments: 1 pair(s), the most about n/a B in 9 IP fragments at MTU n/a ·'), M.hostText(odd));
  for (const f of [[], null, undefined, 'x', [null, 4, { ip_fragments: 7 }, { ip_fragments: '9' }, { ip_fragments: 8.5 }]]) {
    assert.ok(!M.hostText({ fragmentation: f }).includes('fragments:'), JSON.stringify(f));
  }
});

test('hostText, shmText, environmentCodes: a document that is none of ours (#252)', () => {
  assert.equal(M.hostText({}), 'host: the tool&#39;s network namespace over n/a s · UDP receive-buffer drops n/a, send-buffer errors n/a, failed IP reassemblies n/a · net.core.rmem_max n/a · sockets of n/a of n/a participant(s) checked');
  const said = o => M.hostText({ warnings: ['udp-receive-buffer-overflow'], overflows: o }).split('</span>')[1];
  for (const o of [{}, [null], 'x', null, [], [3]]) assert.equal(said(o), '', JSON.stringify(o));
  assert.equal(said([{}]), ': participant n/a lost at least n/a datagram(s) on n/a port n/a');
  assert.equal(said([{ nodes: 'x', guid_prefix: 'P' }]), ': participant P lost at least n/a datagram(s) on n/a port n/a');
  assert.equal(said([null, { nodes: [null, '/a'], kind: 'UDPv4', port: 1, drops: 2 }]), ': /a lost at least 2 datagram(s) on UDPv4 port 1');
  assert.ok(!M.hostText({ warnings: 'host-counters-unreadable' }).includes('!'));
  assert.ok(!M.hostText({ udp: { rcvbuf_errors: NaN }, window_s: Infinity }).match(/NaN|Infinity/));
  assert.ok(!M.shmText({ available: true, used_bytes: 1, total_bytes: 2, fastdds_bytes: 0, warnings: 'shm-stale-files' }).includes('!'));
  assert.equal(M.statsText({ enabled: true, samples: 1, warnings: 'x' }), 'statistics: 1 samples');
  assert.deepEqual(M.problemsOf({ topics: [], host: { warnings: 'ab' }, shm: { warnings: {} }, stats: null }, []).problems, []);
});

test('hostText: an IPv6 counter that went backwards is n/a, absent IPv6 is not mentioned (#252)', () => {
  const host = { udp: { rcvbuf_errors: 0, sndbuf_errors: 0 }, udp6: { rcvbuf_errors: null, sndbuf_errors: 0 }, warnings: [] };
  assert.ok(M.hostText(host).includes('drops 0, send-buffer errors 0 (IPv6 0)'), M.hostText(host));
  host.warnings = ['host-counters-unreadable'];
  assert.ok(M.hostText(host).includes('drops 0 (IPv6 n/a), send-buffer errors 0 (IPv6 0)'), M.hostText(host));
});

test('hostText, shmText: the profile above the kernel\'s maximum, and its SHM segment (#252)', () => {
  const host = { sysctl: { rmem_max: 4194304, wmem_max: 212992 }, warnings: ['socket-buffer-too-small'],
    profile: { receive_buffer_bytes: 8388608, send_buffer_bytes: 0, max_message_bytes: 65500, shm_segment_bytes: 33554432 } };
  const html = M.hostText(host, { 'socket-buffer-too-small': 'too small' }, { 'socket-buffer-too-small': 'sysctl -w' });
  assert.ok(html.includes('· net.core.rmem_max 4194304 · profile requests receive 8388608 &gt; rmem_max 4194304 · sockets of'), html);
  assert.ok(html.includes('title="too small Fix: sysctl -w"><b>!socket-buffer-too-small</b></span>: the kernel caps the request, the sockets get less'), html);
  host.profile.send_buffer_bytes = 212993;
  assert.ok(M.hostText(host).includes('profile requests receive 8388608 &gt; rmem_max 4194304, send 212993 &gt; wmem_max 212992 ·'), M.hostText(host));
  // a request of 0 is the kernel's default, an unknown maximum or a null profile says nothing
  for (const h of [{ ...host, profile: null }, { ...host, profile: { receive_buffer_bytes: 0 } }, { ...host, sysctl: { rmem_max: null } },
    { ...host, profile: { receive_buffer_bytes: '9' } }, { ...host, profile: 'x' },
    { ...host, profile: { receive_buffer_bytes: 4194304, send_buffer_bytes: 212992 } }]) {
    assert.ok(!M.hostText(h).includes('profile requests'), JSON.stringify(h));
  }
  const shm = { available: true, path: '/dev/shm', total_bytes: 1 << 30, used_bytes: 1053741824, free_bytes: 20000000, fastdds_bytes: 0, segments: 0, ports: 0, warnings: ['shm-nearly-full'] };
  assert.ok(M.shmText(shm, {}, {}, host.profile).includes('<b>!shm-nearly-full</b></span>: less is free than one SHM segment of the profile (33.6 MB)'), M.shmText(shm, {}, {}, host.profile));
  for (const p of [undefined, null, { shm_segment_bytes: null }, { shm_segment_bytes: 1 }]) {
    assert.ok(!M.shmText(shm, {}, {}, p).includes('less is free'), JSON.stringify(p));
  }
});

test('hostText: the whitelist entries no interface has, an address as it is, a name by its position (#252)', () => {
  const host = { sysctl: { rmem_max: 4194304 }, warnings: ['interface-whitelist-unknown'],
    profile: { receive_buffer_bytes: 0, send_buffer_bytes: 0, max_message_bytes: 65500, shm_segment_bytes: null,
      whitelist_entries: 3, whitelist_unknown: [{ position: 2, address: '10.9.9.9' }, { position: 3, address: null }] } };
  const html = M.hostText(host, { 'interface-whitelist-unknown': 'unknown entry' }, { 'interface-whitelist-unknown': 'correct it' });
  assert.ok(html.includes('· net.core.rmem_max 4194304 · unknown in the profile&#39;s interface whitelist: 10.9.9.9, entry 3 of 3 · sockets of'), html);
  assert.ok(html.includes('title="unknown entry Fix: correct it"><b>!interface-whitelist-unknown</b></span>: no interface here has the entry, Fast DDS leaves it out'), html);
  // an unknown total, an address to escape
  const odd = { ...host, profile: { whitelist_entries: null, whitelist_unknown: [{ position: 1, address: '<b>' }, { position: 4, address: null }] } };
  assert.ok(M.hostText(odd).includes('whitelist: &lt;b&gt;, entry 4 ·'), M.hostText(odd));
  // none, null, an earlier document or entries that are no entries: nothing said
  for (const p of [{ whitelist_unknown: [] }, { whitelist_unknown: null }, {}, null, { whitelist_unknown: 'x' },
    { whitelist_unknown: [null, 4, { position: 0, address: '1.2.3.4' }, { position: '2', address: '1.2.3.4' }] }]) {
    assert.ok(!M.hostText({ ...host, profile: p }).includes('interface whitelist'), JSON.stringify(p));
  }
});

test('problems: the overflow is a problem of the environment, as doctor has it (#252)', () => {
  const doc = overflow();
  const row = M.problemsOf(doc, M.buildModel(doc).pairs).problems.find(p => p.code === 'udp-receive-buffer-overflow');
  assert.deepEqual([row.severity, row.environment, row.pairs], ['warning', true, 0]);
});

test('discoveryHtml, problems: discovery-participants-high of the discovery load (#253)', () => {
  const load = { participants: 40, protocols: { SIMPLE: 40 }, participant_pairs: 1560, endpoints: 2000 };
  const line = 'discovery: 40 participants (SIMPLE), 1560 pairs, 2000 endpoints';
  assert.equal(M.discoveryHtml({ discovery_load: load }), line);
  const code = 'discovery-participants-high';
  const doc = { ...overflow(), discovery_load: { ...load, warnings: [code] } };
  doc.reason_code_severities = { ...doc.reason_code_severities, [code]: 'warning' };
  assert.equal(M.discoveryHtml(doc, { [code]: 'many <b>' }, { [code]: 'fewer' }),
    `${line} · <span class="code warn" title="many &lt;b&gt; Fix: fewer"><b>!${code}</b></span>: 40 or more SIMPLE participants, each discovers every other one`);
  const row = M.problemsOf(doc, M.buildModel(doc).pairs).problems.find(p => p.code === code);
  assert.deepEqual([row.severity, row.environment, row.pairs], ['warning', true, 0]);
  // discovery-traffic-dominant (#253) after it, with its own words
  const dominant = 'discovery-traffic-dominant';
  const both = { ...doc, discovery_load: { ...load, warnings: [code, dominant] } };
  both.reason_code_severities = { ...doc.reason_code_severities, [dominant]: 'info' };
  assert.ok(M.discoveryHtml(both, {}, { [dominant]: 'wait' }).endsWith(
    ` · <span class="code warn" title=" Fix: wait"><b>!${dominant}</b></span>: more metatraffic than everything else the nodes sent, 10 kB/s or more`));
  const second = M.problemsOf(both, M.buildModel(both).pairs).problems.find(p => p.code === dominant);
  assert.deepEqual([second.severity, second.environment, second.pairs], ['info', true, 0]);
  // discovery-multicast-over-wifi (#253), an information too, between the two as the tool judges them
  const wifi = 'discovery-multicast-over-wifi';
  const three = { ...both, discovery_load: { ...load, warnings: [code, wifi, dominant] } };
  three.reason_code_severities = { ...both.reason_code_severities, [wifi]: 'info' };
  assert.ok(M.discoveryHtml(three, { [wifi]: 'wireless' }, {}).includes(
    ` · <span class="code warn" title="wireless"><b>!${wifi}</b></span>: SIMPLE participants of this host use multicast discovery on a Wi-Fi interface · `));
  const third = M.problemsOf(three, M.buildModel(three).pairs).problems.find(p => p.code === wifi);
  assert.deepEqual([third.severity, third.environment, third.pairs], ['info', true, 0]);
  // a document that is none of ours, or one from before the key
  assert.equal(M.discoveryHtml({}), '');
  assert.equal(M.discoveryHtml(null), '');
  assert.equal(M.discoveryHtml({ discovery_load: { ...load, warnings: 'x' } }), line);
  assert.equal(M.discoveryHtml({ discovery_load: { ...load, warnings: ['<i>'] } }), `${line} · <span class="code warn" title=""><b>!&lt;i&gt;</b></span>`);
});

test('statsText: sample count, what the tool lost, and the document-level warning', () => {
  assert.equal(M.statsText(null), 'no statistics');
  assert.equal(M.statsText({ enabled: false }), 'no statistics');
  assert.equal(M.statsText({ enabled: true, samples: 12 }), 'statistics: 12 samples');
  // the burst from before the readers matched is not the tool falling behind: not shown
  assert.equal(M.statsText({ enabled: true, samples: 12, samples_lost_at_start: 900 }),
    'statistics: 12 samples');
  // lost and rejected are one number: what is missing
  const lost = { enabled: true, samples: 12, samples_lost: 40, samples_rejected: 2,
    warnings: ['stats-samples-lost'] };
  const html = M.statsText(lost, { 'stats-samples-lost': 'could not keep "up"' },
    { 'stats-samples-lost': 'enable statistics on fewer nodes' });
  assert.ok(html.startsWith('statistics: 12 samples, 42 lost '), html);
  assert.ok(html.includes('<b>!stats-samples-lost</b>'), html);
  assert.ok(html.includes('title="could not keep &quot;up&quot; Fix: enable statistics on fewer nodes"'), html);
  // #141: HISTORY_LATENCY is received best-effort by design, so its gaps are named apart
  // and stay out of the number that means a pair may be unmeasured
  const lat = { enabled: true, samples: 12, samples_lost: 1040, samples_lost_latency: 1000,
    samples_rejected: 2 };
  assert.equal(M.statsText(lat, {}, {}), 'statistics: 12 samples, 42 lost, 1000 latency lost');
  // #147: a loss that cost no measurement is a number without a marker
  const harmless = { enabled: true, samples: 12, samples_lost: 40, samples_rejected: 2,
    pairs_delivered_unmeasured: 0, warnings: [] };
  assert.equal(M.statsText(harmless, { 'stats-samples-lost': 'x' }, {}),
    'statistics: 12 samples, 42 lost');
  // a document written before #134 carries none of the keys
  assert.equal(M.statsText({ enabled: true, samples: 12 }, {}, {}), 'statistics: 12 samples');
});

test('codeListHtml: description, remedy line only when known, warning prefix, escaping', () => {
  const desc = { 'reader-no-shm-locator': 'no SHM <locator>', 'same-host-guid': 'same host' };
  const rem = { 'reader-no-shm-locator': 'unset FASTDDS_BUILTIN_TRANSPORTS & co', 'same-host-guid': null };
  const html = M.codeListHtml(['same-host-guid', 'reader-no-shm-locator'], desc, rem, false);
  assert.equal(html,
    '<span class="code "><b>same-host-guid</b><span class="desc">same host</span></span>' +
    '<span class="code "><b>reader-no-shm-locator</b><span class="desc">no SHM &lt;locator&gt;</span>' +
    '<span class="fix">fix: unset FASTDDS_BUILTIN_TRANSPORTS &amp; co</span></span>');
  // warnings get the ! prefix; a document without the dictionaries renders bare codes
  assert.equal(M.codeListHtml(['shm-stale-files'], undefined, undefined, true),
    '<span class="code warn"><b>!shm-stale-files</b><span class="desc"></span></span>');
  assert.equal(M.codeListHtml([], desc, rem, false), '');
  // the shipped sample carries both dictionaries with the same keys
  assert.ok(sample.reason_code_remedies, 'sample.json predates reason_code_remedies: re-capture it');
  assert.deepEqual(Object.keys(sample.reason_code_remedies).sort(), Object.keys(sample.reason_code_descriptions).sort());
});

test('split IPC sample: the lost SHM pair is NONE with its warning, description and fix', () => {
  const doc = load('shm_split.json');
  const vp = M.buildModel(doc).pairs.find(p => p.pair.warnings.includes('shm-ipc-namespace-split') && p.topic.topic === '/chatter');
  assert.ok(vp, 'split pair on /chatter');
  assert.equal(vp.pair.transport, 'NONE');
  const html = M.codeListHtml(vp.pair.warnings, doc.reason_code_descriptions, doc.reason_code_remedies, true);
  assert.match(html, /<b>!shm-ipc-namespace-split<\/b><span class="desc">The writer and the reader have the same host id/);
  assert.match(html, /<span class="fix">fix: Put both nodes in one IPC namespace/);
});

test('normalizeDocument: the rmw unknown node name falls back to the participant', () => {
  const unknown = M.UNKNOWN_NODE_NAME;
  const doc = {
    topics: [
      { dds_topic: 'rt/chatter', topic: '/chatter', unmatched_reasons: [],
        pairs: [{ writer_guid: 'W', reader_guid: 'R', writer_node: unknown, reader_node: unknown, transport: 'NONE', confidence: 'likely', reasons: [], warnings: [] }],
        writers: [{ guid: 'W', node: unknown, participant_guid_prefix: 'P1', host: 'local' }],
        readers: [{ guid: 'R', node: unknown, participant_guid_prefix: 'P2', host: 'local' }] },
    ],
  };
  assert.equal(M.normalizeDocument(doc), doc);
  assert.equal(doc.topics[0].writers[0].node, '');
  assert.equal(doc.topics[0].pairs[0].reader_node, '');
  const m = M.buildModel(doc);
  assert.deepEqual([...m.nodes.keys()].sort(), ['participant P1', 'participant P2'], 'not merged into one node');
  assert.equal(M.normalizeDocument(null), null);
  // the shipped split sample (re-taken after #112): both nodes carry their real names
  const split = M.buildModel(M.normalizeDocument(load('shm_split.json')));
  assert.ok(![...split.nodes.keys()].includes(unknown));
  assert.ok(split.nodes.has('/talker'));
  assert.ok(split.nodes.has('/listener'));
});

test('rateText / rateTitle (#143)', () => {
  assert.equal(M.rateText({ delivered_per_s: 9.96 }), '10.0');
  assert.equal(M.rateText({ delivered_per_s: 120.4 }), '120');
  assert.equal(M.rateText({ delivered_per_s: 120.4, delivered_per_s_lower_bound: true }), '\u2265120');
  assert.equal(M.rateText({ delivered_per_s: null }), '');
  assert.equal(M.rateText({}), '');
  assert.equal(M.rateText(null), '');
  assert.equal(M.rateTitle({ delivered_per_s: 10, delivered_per_s_window_s: 5 }), 'delivered samples/s over 5.0 s');
  assert.match(M.rateTitle({ delivered_per_s: 10, delivered_per_s_lower_bound: true }), /^delivered samples\/s; at least/);
  assert.equal(M.rateTitle({ delivered_per_s: null }), '');
});

test('humanSeconds / latencyText', () => {
  assert.equal(M.humanSeconds(0.00042), '420 µs');
  assert.equal(M.humanSeconds(0.0013), '1.30 ms');
  assert.equal(M.humanSeconds(2.5), '2.50 s');
  assert.equal(M.humanSeconds(15e-9), '15.0 ns');
  assert.equal(M.humanSeconds(-0.002), '-2.00 ms');
  assert.equal(M.latencyText({ latency_s: { mean: 0.00042, max: 0.0013 } }), '420 µs (max 1.30 ms)');
  assert.equal(M.latencyText({ latency_s: null }), '');
  assert.equal(M.latencyText(null), '');
});

test('lossText', () => {
  assert.equal(M.lossText(null), '');
  assert.equal(M.lossText({ reliability: null }), '');
  assert.equal(M.lossText({ reliability: { lost_packets: 0, resent_datas: 0 } }), '0');
  assert.equal(M.lossText({ reliability: { lost_packets: 3, resent_datas: 2 } }), '3 lost, 2 resent');
  assert.equal(M.lossText({ reliability: { lost_packets: 0, resent_datas: 5 } }), '5 resent');
  // the reader's participant does not publish RTPS_LOST
  assert.equal(M.lossText({ reliability: { lost_packets: null, resent_datas: 0 } }), '- lost');
  assert.equal(M.lossText({ reliability: { lost_packets: null, resent_datas: 2 } }), '- lost, 2 resent');
});

// ---- comparing two documents (the port of transport_viz diff) ---------------------------

const before = () => load('diff_before.json');
const after = () => load('diff_after.json');
// what the C++ binary printed for `transport_viz diff --all --json diff_before.json diff_after.json`
const expected = () => load('diff.json');

test('pairKey / pairState: the C++ shapes', () => {
  const t = before().topics[0];
  const p = t.pairs[0];
  assert.deepEqual(M.pairKey(t, p), { topic: '/chatter', writer_guid: p.writer_guid, reader_guid: p.reader_guid, writer_node: '/talker', reader_node: '/listener' });
  assert.deepEqual(M.pairState(p), { transport: 'SHM', confidence: 'certain', measured: [], locator: { kind: 'SHM', address: '', port: 7415 }, measured_locators: [], warnings: [] });
  assert.equal(M.pairState({ transport: 'NONE', confidence: 'likely', locator: null, warnings: ['x'] }).locator, null);
});

test('sameState: counters ignored, ports ignored only when asked', () => {
  const a = M.pairState({ transport: 'SHM', confidence: 'certain', locator: { kind: 'SHM', address: '', port: 7415, multicast: false }, warnings: [],
    measured: { transports: ['SHM'], locators: [{ kind: 'SHM', address: '', port: 7415, packets: 5, bytes: 100 }] } });
  const b = M.pairState({ transport: 'SHM', confidence: 'certain', locator: { kind: 'SHM', address: '', port: 7417, multicast: false }, warnings: [],
    measured: { transports: ['SHM'], locators: [{ kind: 'SHM', address: '', port: 7417, packets: 900, bytes: 1e6 }] } });
  assert.equal(M.sameState(a, b, false), false);
  assert.equal(M.sameState(a, b, true), true);
  const c = { ...b, locator: { kind: 'UDPv4', address: '10.0.0.2', port: 7417 } };
  assert.equal(M.sameState(a, c, true), false);
  assert.equal(M.sameState(a, { ...a, warnings: ['no-traffic-observed'] }, true), false);
  assert.equal(M.sameState(a, { ...a, measured: [] }, true), false);
});

test('diffDocuments: node key reproduces the C++ output on the fixtures exactly', () => {
  assert.deepEqual(M.diffDocuments(before(), after(), 'node'), expected().changes);
});

test('diffDocuments: GUID key sees every restarted pair, the raw DDS pair survives', () => {
  const c = M.diffDocuments(before(), after(), 'guid');
  assert.equal(c.key, 'guid');
  assert.equal(c.added_pairs.length, 5);
  assert.equal(c.removed_pairs.length, 5);
  assert.equal(c.changed_pairs.length, 0);
  assert.ok(!c.added_pairs.some(k => k.topic === 'raw_topic') && !c.removed_pairs.some(k => k.topic === 'raw_topic'));
  // sorted like the C++ std::map: by topic, then writer GUID, then reader GUID
  const ids = c.added_pairs.map(k => `${k.topic}|${k.writer_guid}|${k.reader_guid}`);
  assert.deepEqual(ids, [...ids].sort());
  // a document compared with itself: nothing, under both keys
  for (const key of ['node', 'guid']) {
    const same = M.diffDocuments(before(), before(), key);
    assert.deepEqual([same.added_pairs, same.removed_pairs, same.changed_pairs], [[], [], []]);
    assert.deepEqual(same.before, { observed_at: '2026-09-13T09:00:00Z', domain: 0 });
  }
});

test('changeText: only the fields that differ', () => {
  const c = expected().changes.changed_pairs[0];
  assert.equal(M.changeText(c.from, c.to), 'transport SHM → UDPv4, locator SHM:7415 → UDPv4 127.0.0.1:7415');
  assert.equal(M.changeText(c.to, c.to), '');
  const a = { transport: 'SHM', confidence: 'certain', measured: [], locator: null, measured_locators: [], warnings: [] };
  const b = { ...a, confidence: 'likely', measured: ['SHM'], measured_locators: [{ kind: 'SHM', address: '', port: 8169 }], warnings: ['x'] };
  assert.equal(M.changeText(a, b), 'confidence certain → likely, measured [] → [SHM], measured locators [] → [SHM:8169], warnings [] → [x]');
});

test('changesSummary: the CLI wording', () => {
  assert.equal(M.changesSummary(null), '');
  assert.equal(M.changesSummary({ added_pairs: [], removed_pairs: [], changed_pairs: [] }), 'none');
  assert.equal(M.changesSummary(expected().changes), '+2 pairs  -2 pairs  ~1 changed');
  assert.equal(M.changesSummary({ added_pairs: [1], removed_pairs: [], changed_pairs: [] }), '+1 pair');
  assert.equal(M.changesSummary({ added_pairs: [], removed_pairs: [1], changed_pairs: [1, 2] }), '-1 pair  ~2 changed');
});

test('decorations: marks keyed by the after pair, ghosts with the before pair when known', () => {
  const doc = expected();
  const withBefore = M.decorations(doc.changes, before());
  const m = M.buildModel(doc);
  const marked = M.markedPairs(m.pairs, withBefore.marks);
  assert.deepEqual(marked.map(vp => [vp.topic.topic, vp.pair.reader_node, withBefore.marks.get(M.keyId(M.pairKey(vp.topic, vp.pair))).mark]).sort(),
    [['/chatter', '/listener', '~'], ['/chatter', '/listener2', '+'], ['/new_topic', '/sink2', '+']]);
  const changed = withBefore.marks.get(M.keyId(M.pairKey(doc.topics[0], doc.topics[0].pairs[0])));
  assert.equal(changed.from.transport, 'SHM');
  assert.equal(withBefore.ghosts.length, 2);
  const old = withBefore.ghosts.find(g => g.key.topic === '/old_topic');
  assert.equal(old.pair.transport, 'UDPv4');
  assert.equal(old.topic.type, 'std_msgs/msg/String');
  assert.ok(old.id.startsWith('ghost|/old_topic|'));
  // without the before document (a CLI diff file, a live frame) the ghosts keep their key only
  const bare = M.decorations(doc.changes, null);
  assert.equal(bare.ghosts.length, 2);
  assert.equal(bare.ghosts[0].pair, null);
  assert.equal(bare.ghosts[0].key.reader_node, '/listener_udp');
  assert.deepEqual(M.decorations(null).ghosts, []);
});

test('holdChanges: marks and ghosts stay three frames, a returning pair drops its ghost', () => {
  const doc = expected();
  const empty = { key: 'guid', added_pairs: [], removed_pairs: [], changed_pairs: [] };
  let h = M.holdChanges(null, doc.changes, null, 3);
  assert.equal(h.marks.size, 3);
  assert.equal(h.ghosts.size, 2);
  h = M.holdChanges(h, empty, null, 3);
  h = M.holdChanges(h, empty, null, 3);
  assert.equal(h.marks.size, 3, 'still shown on the third frame');
  assert.equal(M.heldDecorations(h).ghosts.length, 2);
  h = M.holdChanges(h, empty, null, 3);
  assert.equal(h.marks.size, 0, 'gone on the fourth');
  assert.equal(h.ghosts.size, 0);
  // the removed pair comes back: added mark, no ghost
  const removed = doc.changes.removed_pairs[0];
  h = M.holdChanges(null, { ...empty, removed_pairs: [removed] }, null, 3);
  assert.equal(h.ghosts.size, 1);
  h = M.holdChanges(h, { ...empty, added_pairs: [removed] }, null, 3);
  assert.equal(h.ghosts.size, 0);
  assert.equal(h.marks.get(M.keyId(removed)).mark, '+');
  assert.deepEqual(M.heldDecorations(null).ghosts, []);
});

test('pruneNodes: only nodes touched by the visible pairs or ghosts', () => {
  const m = M.buildModel(expected());
  const pairs = m.pairs.filter(vp => vp.topic.topic === '/new_topic');
  const pruned = M.pruneNodes(m, pairs, ['/talker']);
  assert.deepEqual([...pruned.nodes.keys()].sort(), ['/fresh', '/sink2', '/talker']);
  assert.ok(pruned.hosts.every(h => h.nodes.length));
  assert.equal(M.pruneNodes(m, [], []).nodes.size, 0);
});

test('topicLatencyText / topicLossText: the CLI topic row cells from topics[] (#144)', () => {
  assert.equal(M.topicLatencyText({ latency_s: 0.00042 }), '420 µs');
  assert.equal(M.topicLatencyText({ latency_s: null }), '');
  assert.equal(M.topicLossText({ lost_packets: 0, resent_datas: 0 }), '0');
  assert.equal(M.topicLossText({ lost_packets: 3, resent_datas: 2 }), '3 lost, 2 resent');
  assert.equal(M.topicLossText({ lost_packets: null, resent_datas: 0 }), '- lost');
  assert.equal(M.topicLossText({ lost_packets: null, resent_datas: null }), '');
});

test('groupPairsByTopic: aggregates come from topics[], never from the visible rows (#144)', () => {
  const model = M.buildModel(sample);
  const chatter = sample.topics.find(t => t.topic === '/chatter');
  // only the SHM pair of /chatter is visible, the header still counts every endpoint and transport
  const rows = M.visiblePairs(model, { ...allFilter(), topic: '^/chatter$', transports: new Set(['SHM']) });
  assert.equal(rows.length, 1);
  const groups = M.groupPairsByTopic(rows, [], sample.topics);
  assert.equal(groups.length, 1);
  const g = groups[0];
  assert.equal(g.key, chatter.dds_topic);
  assert.equal(g.name, '/chatter');
  assert.equal(g.aggregates, true);
  assert.deepEqual([g.pubs, g.subs], [1, 2]);
  assert.deepEqual([...g.transports].sort(), ['SHM', 'UDPv4']);
  assert.equal(g.latency, M.topicLatencyText(chatter));
  assert.equal(g.latencyValue, chatter.latency_s);
  assert.deepEqual([g.loss, g.lostValue], ['0', 0]);
  assert.equal(g.reasons, '');
  assert.deepEqual(g.pairs, rows);
  // a topic with no visible pair has no group
  assert.equal(M.groupPairsByTopic([], [], sample.topics).length, 0);
});

// Inverts the #144 rule on purpose: request and reply used to keep one header each, which is
// exactly the pair of look-alike rows #84 asked to replace with one row per service.
test('groupPairsByTopic: request and reply topics of a service share one header (#84)', () => {
  const model = M.buildModel(services);
  const rows = model.pairs.filter(vp => vp.topic.group === '/add_two_ints');
  assert.equal(rows.length, 2);                       // one member pair each way
  const groups = M.groupPairsByTopic(rows, [], services.topics);
  assert.equal(groups.length, 1);
  const g = groups[0];
  assert.equal(g.key, 'service|/add_two_ints');
  assert.deepEqual([g.name, g.kind], ['/add_two_ints', 'service']);
  assert.equal(g.topic.type, 'example_interfaces/srv/AddTwoInts');
  assert.deepEqual([g.pubs, g.subs], [1, 1]);         // member pairs to the server, to the client
  assert.deepEqual(g.pairs, rows);
});

test('groupPairsByTopic: the eight topics of an action are one header, 3 out and 5 back (#84)', () => {
  const model = M.buildModel(services);
  const rows = model.pairs.filter(vp => vp.topic.group === '/fibonacci');
  assert.equal(rows.length, 8);
  const groups = M.groupPairsByTopic(rows, [], services.topics);
  assert.equal(groups.length, 1);
  const g = groups[0];
  assert.equal(g.key, 'action|/fibonacci');
  assert.deepEqual([g.name, g.kind], ['/fibonacci', 'action']);
  // cancel_goal and status carry action_msgs types every action shares: the header names
  // the action itself, from send_goal / get_result / feedback alone
  assert.equal(g.topic.type, 'example_interfaces/action/Fibonacci');
  assert.deepEqual([g.pubs, g.subs], [3, 5]);
});

test('groupPairsByTopic: a service nobody calls still gets one header, both reasons on it (#84)', () => {
  const topics = services.topics.filter(t => t.group === '/talker/get_parameters');
  assert.equal(topics.length, 2);
  const fake = topics.map((t, i) => ({ id: `x${i}`, topic: t }));
  const groups = M.groupPairsByTopic(fake, [], services.topics);
  assert.equal(groups.length, 1);
  assert.equal(groups[0].key, 'service|/talker/get_parameters');
  assert.deepEqual(groups[0].reasons.split(', ').sort(), ['no-matching-reader', 'no-matching-writer']);
  assert.deepEqual([groups[0].pubs, groups[0].subs], [0, 0]);
});

test('groupTypeOf: the member tails come off, a disagreement is joined (#84)', () => {
  const svc = [{ type: 'example_interfaces/srv/AddTwoInts_Request', direction: 'to_server' },
               { type: 'example_interfaces/srv/AddTwoInts_Response', direction: 'to_client' }];
  assert.equal(M.groupTypeOf(svc, 'service'), 'example_interfaces/srv/AddTwoInts');
  // a type that wears no tail is shown whole rather than guessed at
  assert.equal(M.groupTypeOf([{ type: 'pkg/srv/Odd' }], 'service'), 'pkg/srv/Odd');
  assert.equal(M.groupTypeOf([{ type: 'a/srv/A_Request' }, { type: 'b/srv/B_Response' }], 'service'), 'a/srv/A|b/srv/B');
  // an action ignores the boilerplate members entirely
  assert.equal(M.groupTypeOf([{ type: 'action_msgs/srv/CancelGoal_Request' },
                              { type: 'action_msgs/msg/GoalStatusArray' },
                              { type: 'pkg/action/Fib_FeedbackMessage' }], 'action'), 'pkg/action/Fib');
});

test('groupKeyOf: only a classified service or action has a group key (#84)', () => {
  assert.equal(M.groupKeyOf({ kind: 'topic', group: '/chatter' }), null);
  assert.equal(M.groupKeyOf({ kind: 'other', group: '' }), null);
  assert.equal(M.groupKeyOf({ kind: 'service', group: '' }), null);
  assert.equal(M.groupKeyOf(undefined), null);
  assert.equal(M.groupKeyOf({ kind: 'action', group: '/fibonacci' }), 'action|/fibonacci');
});

test('groupPairsByTopic: ghosts nest under their topic, orphans get a header without aggregates (#144)', () => {
  const model = M.buildModel(sample);
  const rows = M.visiblePairs(model, allFilter());
  const chatter = sample.topics.find(t => t.topic === '/chatter');
  const ghostKnown = { id: 'ghost|a', ghost: true, topic: chatter };
  const ghostByName = { id: 'ghost|b', ghost: true, topic: { topic: '/chatter', type: '' } };
  const orphan = { id: 'ghost|c', ghost: true, topic: { topic: '/gone', type: '' } };
  const groups = M.groupPairsByTopic(rows, [ghostKnown, ghostByName, orphan], sample.topics);
  const g = groups.find(x => x.name === '/chatter');
  assert.deepEqual(g.ghosts.map(x => x.id), ['ghost|a', 'ghost|b']);
  assert.equal(g.pairs.length, chatter.pairs.length);
  const o = groups.find(x => x.name === '/gone');
  assert.equal(o.aggregates, false);
  assert.deepEqual([o.pubs, o.subs, o.transports, o.latency, o.loss, o.reasons], [null, null, [], '', '', '']);
  assert.deepEqual(o.ghosts.map(x => x.id), ['ghost|c']);
  assert.equal(o.pairs.length, 0);
});

test('compareCells: numbers numerically, missing values last both ways (#144)', () => {
  assert.deepEqual([9, 10, 2].sort((a, b) => M.compareCells(a, b)), [2, 9, 10]);
  assert.deepEqual(['9 ms', '10 ms'].sort((a, b) => M.compareCells(a, b)), ['10 ms', '9 ms']);   // strings stay lexicographic
  assert.deepEqual([null, 3, '', 1, undefined].sort((a, b) => M.compareCells(a, b)), [1, 3, null, '', undefined]);
  assert.deepEqual([null, 3, 1].sort((a, b) => M.compareCells(a, b, false)), [3, 1, null]);
  assert.deepEqual(['b', 'a'].sort((a, b) => M.compareCells(a, b)), ['a', 'b']);
});

// ------------------------------------------------------------------ problems (#256)

const SAMPLES = fs.readdirSync(path.join(__dirname, '..', 'sample')).filter(n => n.endsWith('.json'));
test('no sample pair has a measured-*-traffic reason together with no-traffic-observed (#566)', () => {
  for (const name of SAMPLES) {
    const doc = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'sample', name), 'utf8'));
    for (const t of doc.topics || []) for (const p of t.pairs || []) {
      const codes = [...(p.reasons || []), ...(p.warnings || []), ...(p.problem_codes || [])];
      const measured = codes.some(c => /^measured-.*-traffic$/.test(c));
      assert.ok(!(measured && codes.includes('no-traffic-observed')), `${name} ${t.topic} ${p.writer_node}->${p.reader_node}`);
    }
  }
});

test('a sample topic counts the lost and resent packets of its pairs (#566)', () => {
  // the analyzer adds each pair's statistics to the topic once (a shared one is not counted twice),
  // so a topic total lies between its largest pair and the sum of its pairs
  for (const name of SAMPLES) {
    const doc = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'sample', name), 'utf8'));
    for (const t of doc.topics || []) for (const [topicKey, pairKey] of [['lost_packets', 'lost_packets'], ['resent_datas', 'resent_datas']]) {
      if (typeof t[topicKey] !== 'number') continue;
      const each = (t.pairs || []).map(p => p.measured?.reliability?.[pairKey] ?? 0);
      const sum = each.reduce((a, b) => a + b, 0), max = Math.max(0, ...each);
      assert.ok(t[topicKey] >= max && t[topicKey] <= sum, `${name} ${t.topic} ${topicKey} ${t[topicKey]} for pairs ${each.join(',')}`);
    }
  }
});

const doctorOf = name => JSON.parse(fs.readFileSync(path.join(__dirname, 'fixtures', 'doctor', name), 'utf8'));
const problemsIn = (doc, filter) => M.problemsOf(doc, filter ? M.visiblePairs(M.buildModel(doc), filter) : M.buildModel(doc).pairs, filter);
const brief = r => r.problems.map(p => ({ code: p.code, severity: p.severity, pairs: p.pairs, topics: p.topics }));
/** A document with severities: topics = {name: {pairs: [[code, ...], ...], unmatched: [code, ...]}}. */
const problemDoc = (topics, severities, over = {}) => ({
  schema_version: 1, reason_code_severities: severities,
  topics: Object.entries(topics).map(([name, t]) => ({
    topic: name, dds_topic: `rt${name}`, type: 'T', unmatched_reasons: t.unmatched || [],
    writers: [{ guid: `${name}w`, node: '/w', host: 'h', participant_guid_prefix: 'w' }],
    readers: [{ guid: `${name}r`, node: '/r', host: 'h', participant_guid_prefix: 'r' }],
    pairs: (t.pairs || []).map(codes => ({ writer_guid: `${name}w`, reader_guid: `${name}r`, transport: 'SHM', confidence: 'certain', reasons: codes, warnings: [], problem_codes: codes })),
  })),
  ...over,
});

test('problemsOf: the counts, severities and order of doctor --all on every sample (#256)', () => {
  const rated = [];
  for (const name of SAMPLES) {
    const doc = load(name);
    const r = problemsIn(doc);
    if (r.legacy) continue;
    rated.push(name);
    const golden = doctorOf(name);
    assert.deepEqual(brief(r), golden.problems.map(p => ({ code: p.code, severity: p.severity, pairs: p.pairs, topics: p.topics })), name);
    assert.equal(r.pairs, golden.pairs, name);
    assert.equal(r.complete, true, name);
  }
  assert.deepEqual(rated.sort(), ['diff.json', 'sample.json', 'sample_all.json', 'shm_split.json']);
});

test('problemsOf: a document without severities groups raw reasons and warnings, unrated (#256)', () => {
  for (const name of ['services.json', 'easy_mode.json']) {
    const doc = load(name);
    const r = problemsIn(doc);
    assert.equal(r.legacy, true, name);
    assert.ok(r.problems.length > 0);
    for (const p of r.problems) assert.ok(p.severity === null && ['warning', 'reason'].includes(p.kind), p.code);
    const kinds = r.problems.map(p => p.kind);
    assert.deepEqual(kinds, [...kinds].sort().reverse(), 'warnings first');
    assert.deepEqual(brief(r).map(p => p.code).sort(), [...M.problemCodes(doc).keys()].sort());
  }
  // one pair without problem_codes, or no severities, makes a document one of those
  const doc = problemDoc({ '/a': { pairs: [['x']] } }, { x: 'error' });
  assert.equal(problemsIn(doc).legacy, false);
  delete doc.topics[0].pairs[0].problem_codes;
  assert.equal(problemsIn(doc).legacy, true);
  // a code among both the reasons and the warnings of a pair is one pair's, a warning
  doc.topics[0].pairs[0].warnings = ['x'];
  assert.deepEqual(problemsIn(doc).problems.map(p => [p.code, p.kind, p.pairs]), [['x', 'warning', 1]]);
});

test('problemsOf: a code of the environment has no pair, one the document does not rate is info (#256)', () => {
  const doc = problemDoc({ '/a': { pairs: [['x', 'x', 'constructor']] }, '/b': { unmatched: ['nobody'] } },
    { x: 'warning', env: 'error', odd: 'fatal' }, { shm: { warnings: ['env'] }, stats: { warnings: ['odd', 'x'] } });
  const r = problemsIn(doc);
  assert.deepEqual(r.problems.map(p => [p.code, p.severity, p.pairs, p.topics.length, p.environment]), [
    ['odd', 'fatal', 0, 0, true],   // a severity unknown here leads, it is not dropped
    ['env', 'error', 0, 0, true],
    ['x', 'warning', 1, 1, true],
    ['constructor', 'info', 1, 1, false],
    ['nobody', 'info', 0, 1, false]]);
  assert.deepEqual([...r.problems[2].ids], ['rt/a#0']);
});

test('problemsOf: the filters apply to the counts, and the report says when something is out of view (#256)', () => {
  const doc = problemDoc({ '/a': { pairs: [['x'], ['x']] }, '/b': { pairs: [['x']] }, '/rosout': { unmatched: ['nobody'] } }, { x: 'error', nobody: 'info' });
  const all = { ...allFilter(), hideInternal: false };
  assert.deepEqual(brief(problemsIn(doc, all)), brief(problemsIn(doc)));
  assert.equal(problemsIn(doc, all).complete, true);
  let r = problemsIn(doc, allFilter());   // /rosout's unmatched reason is hidden
  assert.equal(r.complete, false);
  assert.equal(r.pairs, r.totalPairs);
  assert.deepEqual(r.problems.map(p => p.code), ['x']);
  r = problemsIn(doc, { ...all, topic: '^/a$' });
  assert.deepEqual([r.pairs, r.totalPairs, r.complete], [2, 3, false]);
  assert.deepEqual(brief(r), [{ code: 'x', severity: 'error', pairs: 2, topics: ['/a'] }]);
  r = problemsIn(doc, { ...all, node: 'nobody_has_this_name' });   // a node filter leaves the topics without pairs
  assert.deepEqual(brief(r), [{ code: 'nobody', severity: 'info', pairs: 0, topics: ['/rosout'] }]);
});

test('diffProblems / holdProblems: codes that appeared or went away, held like the changes (#256)', () => {
  const sev = { x: 'error', y: 'warning' };
  const a = problemDoc({ '/a': { pairs: [['x']] } }, sev);
  const b = problemDoc({ '/a': { pairs: [['y']] } }, sev);
  const d = M.diffProblems(a, b);
  assert.deepEqual([...d.added], ['y']);
  assert.deepEqual([...d.removed], [['x', { severity: 'error', kind: null }]]);
  const old = problemDoc({ '/a': { pairs: [['x']] } }, undefined);
  assert.equal(M.diffProblems(old, b), null);
  let h = M.holdProblems(null, null, a);
  assert.deepEqual([h.added.size, h.removed.size], [0, 0], 'the first frame marks nothing');
  h = M.holdProblems(h, a, b, 3);
  assert.deepEqual([[...h.added.keys()], [...h.removed.keys()]], [['y'], ['x']]);
  h = M.holdProblems(h, b, b, 3);
  h = M.holdProblems(h, b, b, 3);
  assert.deepEqual([[...h.added.keys()], [...h.removed.keys()]], [['y'], ['x']], 'three frames');
  assert.deepEqual([M.holdProblems(h, b, b, 3).added.size, M.holdProblems(h, b, b, 3).removed.size], [0, 0]);
  h = M.holdProblems(h, b, a, 3);   // back again: each mark is replaced by the other
  assert.deepEqual([[...h.added.keys()], [...h.removed.keys()]], [['x'], ['y']]);
  h = M.holdProblems(h, old, b, 3);   // not comparable: nothing is held over it
  assert.deepEqual([h.added.size, h.removed.size], [0, 0]);
});

// ---------------------------------------------------------------- IPC namespaces and processes (#254)

test('processKeyOf: the first 8 bytes of an eProsima prefix, nothing for another vendor', () => {
  assert.equal(M.processKeyOf('01.0f.ba.00.1a.00.45.a5.01.00.00.00'), '01.0f.ba.00.1a.00.45.a5');
  assert.equal(M.processKeyOf('01.10.ba.00.1a.00.45.a5.01.00.00.00'), null);
  assert.equal(M.processKeyOf('01.0f.ba.00'), null);
  assert.equal(M.processKeyOf(undefined), null);
});

const P = n => `01.0f.ba.00.${n}.00.00.00`;
/** A document of nodes given as [name, participant prefix, pid], and its participants. */
function processDoc(nodes, participants) {
  const ep = ([node, prefix, process], i) => ({ guid: `${prefix}|0.0.${i}.3`, participant_guid_prefix: prefix, node, host: 'h', process });
  const doc = { schema_version: 1, topics: [{ topic: '/t', dds_topic: 'rt/t', type: 'T', writers: nodes.map(ep), readers: [], pairs: [], unmatched_reasons: [] }] };
  if (participants) doc.participants = participants.map(([guid_prefix, shm_visibility, own]) => ({ guid_prefix, shm_visibility, own: !!own, shm_ports: [], host: 'h' }));
  return doc;
}

test('buildModel: processes by GUID prefix, not by pid', () => {
  const m = M.buildModel(processDoc([['/a', `${P('01')}.00.00.00.00`, '26'], ['/b', `${P('02')}.00.00.00.00`, '26'], ['/c', `${P('02')}.01.00.00.00`, '26'], ['/d', '01.10.00.00.00.00.00.00.00.00.00.00', '7']]));
  const key = id => m.nodes.get(id).process_key;
  assert.equal(key('/a'), P('01'));
  assert.notEqual(key('/a'), key('/b'));
  assert.equal(key('/b'), key('/c'));
  assert.equal(key('/d'), null);
  assert.deepEqual([...m.processes.values()].map(p => p.label), ['pid 26', 'pid 26']);
  assert.ok([...m.nodes.values()].every(n => n.ipc === 'unknown'));   // no participants section
});

test('buildModel: a process without a pid is named by its GUID bytes, a node on two is in neither', () => {
  const m = M.buildModel(processDoc([['/a', `${P('01')}.00.00.00.00`, ''], ['/b', `${P('01')}.00.00.00.00`, ''], ['/b', `${P('02')}.00.00.00.00`, '']],
    [[`${P('01')}.00.00.00.00`, 'visible'], [`${P('02')}.00.00.00.00`, 'not-visible']]));
  assert.equal(m.processes.get(P('01')).label, 'process 01.00.00.00');
  const b = m.nodes.get('/b');
  assert.deepEqual([b.processes, b.process_key, b.ipc], [[P('01'), P('02')], null, 'unknown']);
  assert.equal(m.nodes.get('/a').ipc, 'tool');
});

test('buildModel: the IPC namespace of a process is what one of its participants shows', () => {
  const at = (...states) => {
    const prefixes = states.map((_, i) => `${P('01')}.0${i}.00.00.00`);
    const m = M.buildModel(processDoc([['/a', prefixes[0], '1']], states.map(([v, own], i) => [prefixes[i], v, own])));
    return m.nodes.get('/a').ipc;
  };
  assert.equal(at(['visible']), 'tool');
  assert.equal(at(['not-visible']), 'other');
  assert.equal(at(['unprobed']), 'unknown');
  assert.equal(at(['unprobed', true]), 'tool');   // the tool's own participants
  assert.equal(at(['unprobed'], ['visible']), 'tool');
  assert.equal(at(['not-visible'], ['visible']), 'unknown');   // contradicts
});

// ---------------------------------------------------------------- decision path (#257)

const fixture = (...name) => JSON.parse(fs.readFileSync(path.join(__dirname, 'fixtures', ...name), 'utf8'));
const RULES = fixture('decision_rules.json');
const RULED = ['sample.json', 'sample_all.json', 'shm_split.json'];

test('decisionPath: the shared cases, as decision_path() of the binary walks them', () => {
  for (const c of fixture('decision_path', 'cases.json')) {
    for (const pair of [{ reasons: c.codes, warnings: [] }, { reasons: [], warnings: c.codes }, { reasons: c.codes, warnings: c.codes }]) {
      const p = M.decisionPath({ decision_rules: RULES }, pair);
      assert.deepEqual(p.asked.map(a => [a.step.id, a.outcome.id]), c.steps, c.name);
      assert.equal(p.unknown ? p.unknown.id : '', c.unknown, c.name);
      assert.equal(p.end, c.end, c.name);
      assert.deepEqual(p.rest, c.rest, c.name);
      const shown = [...p.asked.flatMap(a => a.codes), ...p.endCodes, ...p.rest];
      assert.deepEqual([...shown].sort(), [...c.codes].sort(), `${c.name}: every code once`);
    }
  }
});

test('decisionPath: every pair of the samples with the rules has a path to its transport', () => {
  const ruled = [];
  for (const name of fs.readdirSync(path.join(__dirname, '..', 'sample')).filter(n => n.endsWith('.json'))) {
    const doc = load(name);
    const pairs = (doc.topics || []).flatMap(t => t.pairs);
    if (!doc.decision_rules) {
      for (const pair of pairs) assert.equal(M.decisionPath(doc, pair), null, name);
      continue;
    }
    ruled.push(name);
    assert.deepEqual(doc.decision_rules, RULES, name);
    for (const pair of pairs) {
      const p = M.decisionPath(doc, pair);
      assert.equal(p.unknown, null, name);
      assert.equal(p.end, pair.transport, name);
    }
  }
  assert.deepEqual(ruled.sort(), RULED);
});

test('decisionPath: tables this viewer cannot read', () => {
  const pair = { reasons: ['same-host-guid'], warnings: [] };
  const at = rules => M.decisionPath({ decision_rules: rules }, pair);
  for (const rules of [undefined, null, 3, {}, { ...RULES, version: 2 }, { ...RULES, steps: 'x' }]) assert.equal(at(rules), null);
  assert.equal(M.decisionPath(null, pair), null);
  assert.equal(at({ ...RULES, start: 'nowhere' }).unknown.id, 'nowhere');
  assert.equal(at({ version: 1, start: 'a', steps: [null, { id: 'a' }] }).unknown.id, 'a');
  // a table that turns in a circle ends
  const turn = at({ version: 1, start: 'a', steps: [{ id: 'a', outcomes: [{ id: 'x', codes: [], next: 'a' }] }] });
  assert.deepEqual([turn.asked.length, turn.unknown.id, turn.end], [1, 'a', null]);
  assert.deepEqual(M.decisionPath({ decision_rules: RULES }, {}).rest, []);
  // codes that are not a list prove nothing, and are not the absence of one
  assert.equal(at({ version: 1, start: 'a', steps: [{ id: 'a', outcomes: [{ id: 'x', codes: 5, end: 'SHM' }] }] }).unknown.id, 'a');
});

// ---------------------------------------------------------------- measured path (#309)

const VERDICTS = ['confirmed', 'replaced', 'unchanged'];

test('measuredPath: the shared cases, as measured_path() of the binary walks them', () => {
  for (const c of fixture('decision_path', 'measured_cases.json')) {
    for (const pair of [{ reasons: c.codes, warnings: [] }, { reasons: [], warnings: c.codes }, { reasons: c.codes, warnings: c.codes }]) {
      const p = M.measuredPath({ decision_rules: RULES }, pair);
      assert.deepEqual(p.asked.map(a => [a.step.id, a.outcome.id]), c.steps, c.name);
      assert.equal(p.unknown ? p.unknown.id : '', c.unknown, c.name);
      assert.equal(p.end, c.end, c.name);
      assert.deepEqual(p.rest, c.rest, c.name);
      const shown = [...p.asked.flatMap(a => a.codes), ...p.endCodes, ...p.rest];
      assert.deepEqual([...shown].sort(), [...c.codes].sort(), `${c.name}: every code once`);
    }
  }
});

test('measuredPath: every pair of the samples with statistics ends, and the two paths claim every code', () => {
  let judged = 0;
  for (const name of RULED) {
    const doc = load(name);
    if (!(doc.stats && doc.stats.enabled === true)) continue;
    for (const pair of doc.topics.flatMap(t => t.pairs)) {
      const p = M.measuredPath(doc, pair);
      assert.equal(p.unknown, null, name);
      assert.ok(VERDICTS.includes(p.end), `${name}: ${p.end}`);
      assert.deepEqual(M.decisionPath(doc, pair).rest.filter(c => p.rest.includes(c)), [], name);
      judged++;
    }
  }
  assert.ok(judged > 0);
});

test('measuredPath: tables this viewer cannot read, and the predicted path does not change', () => {
  const pair = { reasons: ['different-host', 'common-udpv4-locator', 'measured-udpv4-traffic'], warnings: [] };
  const at = rules => M.measuredPath({ decision_rules: rules }, pair);
  const { measured, ...before } = RULES;   // a table of the #257 binary
  for (const rules of [undefined, null, before, { ...RULES, version: 2 }, { ...RULES, measured: 3 }, { ...RULES, measured: { ...measured, steps: 'x' } }]) {
    assert.equal(at(rules), null);
  }
  assert.equal(M.measuredPath(null, pair), null);
  assert.equal(M.measuredPath({ decision_rules: RULES }, null), null);
  assert.equal(at({ ...RULES, measured: { ...measured, start: 'nowhere' } }).unknown.id, 'nowhere');
  assert.deepEqual(M.decisionPath({ decision_rules: before }, pair), M.decisionPath({ decision_rules: RULES }, pair));
  assert.equal(at(RULES).end, 'confirmed');
  // a measured kind is an end note too: shown once, at the step that claims it first
  const p = at(RULES);
  assert.deepEqual([p.asked.find(a => a.step.id === 'traffic').codes, p.endCodes], [['measured-udpv4-traffic'], []]);
});

test('pathFacts: what the statistics measured, for the facts of the measured table', () => {
  const doc = load('sample.json');
  const vp = M.buildModel(doc).pairs.find(v => v.pair.transport === 'UDPv4' && v.pair.measured && v.pair.measured.delivered && v.pair.measured.packets);
  const facts = ['stats_writer', 'delivery', 'traffic', 'data_count'];
  for (const fact of new Set(RULES.measured.steps.flatMap(s => s.facts))) {
    const rows = M.pathFacts(fact, vp, doc);
    assert.ok(rows.length >= 1, fact);
    for (const [label, text] of rows) assert.ok(label && text && !/undefined|null|not in this document/.test(text), `${fact}: ${text}`);
    if (!facts.includes(fact)) continue;
    for (const pair of [{}, { measured: { available: false } }]) {
      const missing = M.pathFacts(fact, { pair }, doc).map(([, text]) => text);
      assert.deepEqual(missing, [fact === 'stats_writer' && pair.measured ? 'publishes no statistics' : 'not in this document'], fact);
    }
  }
  assert.deepEqual(M.pathFacts('delivery', vp, doc), [['reader', `delivered, ${vp.pair.measured.delivered_samples} latency samples`]]);
  assert.match(M.pathFacts('traffic', vp, doc)[0][1], /^to the reader: UDPv4 .* pkt/);
  assert.deepEqual(M.pathFacts('data_count', vp, doc), [['writer', `${vp.pair.measured.data_submessages} DATA sent through a transport`]]);
  // a delivery is the reader's: it is a fact also when the writer publishes no statistics
  assert.deepEqual(M.pathFacts('delivery', { pair: { measured: { available: false, delivered: true } } }, doc),
    [['reader', 'delivered']]);
  const idle = { pair: { measured: { available: true, delivered: false, transports: [], data_submessages: 0 } } };
  assert.deepEqual(['delivery', 'traffic', 'data_count'].map(f => M.pathFacts(f, idle, doc)[0][1]),
    ['no delivery measured', 'to the reader: none', '0 DATA sent through a transport']);
});

test('pathFacts: what the endpoints announce, and what the document does not have', () => {
  const doc = load('sample.json');
  const vp = M.buildModel(doc).pairs.find(v => v.pair.transport === 'UDPv4' && v.writer && v.reader);
  for (const fact of new Set(RULES.steps.flatMap(s => s.facts))) {
    const rows = M.pathFacts(fact, vp, doc);
    assert.ok(rows.length >= 2, fact);
    for (const [label, text] of rows) assert.ok(label && text && !/undefined|null|not in this document/.test(text), `${fact}: ${text}`);
    for (const [, text] of M.pathFacts(fact, { pair: vp.pair }, doc).slice(0, 2)) assert.equal(text, 'not in this document', fact);
    for (const [, text] of M.pathFacts(fact, { pair: vp.pair, writer: {}, reader: {} }, {}).slice(0, 2)) assert.equal(text, 'not in this document', fact);
  }
  assert.deepEqual(M.pathFacts('some-later-fact', vp, doc), []);
  const odd = { dds_type: 'T', type_information_hash: 5, type_information_minimal_hash: {} };
  assert.deepEqual(M.pathFacts('type', { pair: vp.pair, writer: odd, reader: odd }, doc), [['writer', 'T'], ['reader', 'T']]);
  const shm = Array.from({ length: 8 }, (_, i) => ({ kind: 'SHM', address: '', port: i }));
  const many = { ...vp, reader: { ...vp.reader, unicast_locators: shm }, writer: { ...vp.writer, unicast_locators: [] } };
  assert.deepEqual(M.pathFacts('shm_locators', many, doc), [['writer', 'none'], ['reader', 'SHM:0, SHM:1, SHM:2, SHM:3, SHM:4, SHM:5, +2 more']]);
  assert.deepEqual(M.pathFacts('shm_locators', { ...many, reader: { unicast_locators: [], multicast_locators: [shm[1]] } }, doc)[1], ['reader', 'SHM:1']);
  const udp = { kind: 'UDPv4', address: '10.0.0.2', port: 7411 };
  const net = {
    writer: { unicast_locators: [udp, shm[0]], multicast_locators: [] },
    reader: { unicast_locators: [udp, shm[0]], multicast_locators: [udp] },
    pair: { locator: { ...udp, multicast: false } },
  };
  assert.deepEqual(M.pathFacts('network_locators', net, doc).slice(0, 2), [
    ['writer', 'announces UDPv4'],
    ['reader', 'UDPv4 10.0.0.2:7411 (selected by the rules), UDPv4 10.0.0.2:7411 (multicast)']]);
  const far = Array.from({ length: 8 }, (_, i) => ({ kind: 'UDPv4', address: `10.0.0.${i}`, port: 7411 }));
  net.reader = { unicast_locators: far };
  net.pair.locator = { ...far[7], multicast: false };
  assert.match(M.pathFacts('network_locators', net, doc)[1][1], /^UDPv4 10\.0\.0\.7:7411 \(selected by the rules\), .*, \+2 more$/);
});

// ------------------------------------------------------------------ verdicts (#299)

const verdictFixture = name => JSON.parse(fs.readFileSync(path.join(__dirname, 'fixtures', 'verdict', name), 'utf8'));

test('verdicts.js has the sentences of the binary', () => {
  assert.deepEqual(require('../verdicts.js'), verdictFixture('sentences.json'));
});

test('pairVerdict: the shared cases, as pair_verdict() of the binary answers them', () => {
  const cases = verdictFixture('cases.json');
  assert.ok(cases.length >= 15);
  for (const c of cases) {
    for (const code of [...c.problem_codes, ...c.warnings]) assert.ok(Object.hasOwn(c.severities, code), code);
    const v = M.pairVerdict(c, { reason_code_severities: c.severities });
    assert.deepEqual([v.level, v.phrase, v.findings.map(f => f.code), v.notes], [c.level, c.phrase, c.findings, c.notes], c.name);
  }
});

test('pairVerdict: a document without severities, a severity and a code it does not know', () => {
  const pair = (over) => ({ transport: 'SHM', confidence: 'certain', reasons: [], warnings: [], ...over });
  const legacy = {};
  assert.equal(M.pairVerdict(pair(), legacy).level, 'ok');
  assert.equal(M.pairVerdict(pair({ confidence: 'likely' }), legacy).level, 'likely');
  assert.equal(M.pairVerdict(pair({ transport: 'NONE' }), legacy).level, 'error');
  assert.equal(M.pairVerdict(pair({ transport: 'NONE', warnings: ['x'] }), legacy).level, 'error');
  const w = M.pairVerdict(pair({ warnings: ['rtps-packets-lost'] }), legacy);
  assert.deepEqual([w.level, w.findings.map(f => f.sentence)], ['warning', ['packets between the two participants were lost']]);
  // the cause of a NONE pair may be in its reasons only; a delivery proof says it communicates
  const q = M.pairVerdict(pair({ transport: 'NONE', reasons: ['same-host-guid', 'qos-incompatible-reliability'] }), legacy);
  assert.deepEqual([q.level, q.findings.map(f => f.code)], ['error', ['qos-incompatible-reliability']]);
  for (const [reasons, warnings, codes] of [
    [['qos-incompatible-reliability'], ['rtps-packets-lost'], ['qos-incompatible-reliability', 'rtps-packets-lost']],
    [['datasharing-domain-ids-mismatch'], ['shm-ipc-namespace-split'], ['shm-ipc-namespace-split', 'datasharing-domain-ids-mismatch']],
    [['reader-no-shm-locator', 'no-common-transport'], [], ['no-common-transport', 'reader-no-shm-locator']]]) {
    assert.deepEqual(M.pairVerdict(pair({ transport: 'NONE', reasons, warnings }), legacy).findings.map(f => f.code), codes);
  }
  for (const [bad, proof] of [['qos-incompatible-reliability', 'qos-incompatible-but-delivered'], ['type-name-mismatch', 'type-name-mismatch-but-delivered'], ['shm-ipc-namespace-split', 'shm-ipc-namespace-split-but-delivered']]) {
    const d = M.pairVerdict(pair({ transport: 'NONE', reasons: [bad], warnings: [bad, proof] }), legacy);
    assert.deepEqual([d.level, d.findings.map(f => f.code)], ['warning', [proof]]);
  }
  const doc = { reason_code_severities: { a: 'fatal', b: 'error', __proto__: null }, reason_code_descriptions: { a: 'Something new. And more.', b: '' } };
  const v = M.pairVerdict(pair({ problem_codes: ['b', 'a', 'a', 'constructor'] }), doc);
  assert.deepEqual([v.level, v.findings], ['error', [
    { severity: 'fatal', code: 'a', sentence: 'Something new' }, { severity: 'error', code: 'b', sentence: 'b' }]]);
});

test('pairsVerdict: the worst decides, with how many; one phrase or none', () => {
  const p = (transport, over) => ({ transport, confidence: 'certain', reasons: [], warnings: [], problem_codes: [], ...over });
  const doc = { reason_code_severities: { w: 'warning' } };
  const text = (...pairs) => M.pairsVerdict(pairs, doc).text;
  assert.equal(M.pairsVerdict([], doc), null);
  assert.equal(text(p('SHM'), p('SHM')), 'ok: shared memory');
  assert.equal(text(p('SHM'), p('UDPv4')), 'ok');
  assert.equal(text(p('SHM', { confidence: 'likely' }), p('SHM')), 'ok?: shared memory');
  assert.equal(text(p('SHM', { problem_codes: ['w'] })), 'warning');
  assert.equal(text(p('NONE'), p('SHM', { problem_codes: ['w'] })), 'no communication: 1 of 2 pairs');
});

test('topicVerdict: topics without a match, and services and actions that go one way', () => {
  const p = (w, r, over) => ({ transport: 'SHM', confidence: 'certain', reasons: [], warnings: [], problem_codes: [], writer_guid: `${w}|1`, reader_guid: `${r}|2`, ...over });
  const doc = { reason_code_severities: {} };
  const t = (kind, direction, pairs, codes = []) => ({ kind, group: kind === 'topic' ? '' : '/g', direction, pairs, unmatched_reasons: codes });
  const text = (...members) => { const v = M.topicVerdict(members, doc); return v && v.text; };
  assert.equal(text(t('topic', '', [], ['no-matching-reader'])), 'no subscriber');
  assert.equal(text(t('topic', '', [], [])), null);
  assert.equal(text(t('topic', '', [p('a', 'b')])), 'ok: shared memory');
  const to = (c, s) => p(c, s);
  const back = (c, s) => p(s, c);
  assert.equal(text(t('service', 'to_server', [to('c', 's')]), t('service', 'to_client', [back('c', 's')])), 'ok: shared memory');
  assert.equal(text(t('service', 'to_server', [to('c', 's')])), 'no way back');
  assert.equal(text(t('service', 'to_client', [back('c', 's')])), 'no way to the server');
  // two clients, one of which gets no answer
  assert.equal(text(t('service', 'to_server', [to('c', 's'), to('d', 's')]), t('service', 'to_client', [back('c', 's')])), 'no way back');
  // of an action only the feedback and the status are there without --all; who listens to them is no client
  assert.equal(text(t('action', 'to_client', [back('c', 's')])), 'ok: shared memory');
  assert.equal(text(t('action', 'to_server', [to('c', 's')]), t('action', 'to_client', [back('e', 's')])), 'no way back');
  // what is wrong with a pair comes first
  assert.equal(text(t('service', 'to_server', [p('c', 's', { transport: 'NONE' })])), 'no communication');
});

test('topicVerdict: every table group of the samples has one, and its members', () => {
  for (const name of ['sample.json', 'services.json', 'shm_split.json', 'diff_after.json']) {
    const doc = M.normalizeDocument(load(name)) || load(name);
    for (const g of M.groupPairsByTopic(M.buildModel(doc).pairs, [], doc.topics)) {
      assert.ok(g.members.length > 0, g.name);
      const v = M.topicVerdict(g.members, doc);
      assert.ok(v.level && v.text, `${name} ${g.name}`);
      assert.equal(v.text.includes('undefined'), false);
    }
  }
});

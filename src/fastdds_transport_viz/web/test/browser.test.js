// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Browser-level tests of web/app.js (#81): the d3 graph, the filters, the panels, the
// table tab, the comparison views and drag & drop, in headless Chrome against the real
// index.html. What is drawn is compared with what model.js / scene.js say should be drawn
// (both unit-tested), so these tests assert the wiring and survive a regenerated sample.
// Run: node --test web/test  (skips when no Chrome is installed; see web/test/cdp.js).
'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const M = require('../model.js');
const S = require('../scene.js');
const VW = require('../verdict_why.js');
const cdp = require('./cdp.js');
const staticServer = require('./static_server.js');

const skip = cdp.browserSkip();
const opts = skip ? { skip } : {};

const load = name => {
  const doc = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'sample', name), 'utf8'));
  M.normalizeDocument(doc);
  return doc;
};
const sample = load('sample.json');

const filter = (over = {}) => ({ topic: '', node: '', transports: new Set(M.TRANSPORTS), hideInternal: true, ...over });
const scene = (doc, f) => S.visibleScene(M.buildModel(doc), f, false, { marks: new Map(), ghosts: [] });
/** What the graph should hold for `doc` under `f`, straight from the unit-tested model. */
const expected = (doc, f) => {
  const sc = scene(doc, f);
  // the topics that take fewer lines through a junction are spokes (#504): /parameter_events when the internal topics are shown
  return { edges: S.junctionEdges(S.sceneEdges(sc), { marks: sc.marks }).map(e => e.id).sort(), nodes: [...sc.model.nodes.keys()].sort() };
};

const EDGE_IDS = 'd3.selectAll("#graph g.edge").data().map(d => d.id).sort()';
const EDGE_MARKS = 'd3.selectAll("#graph g.edge").data().map(d => d.id + " " + d.mark).sort()';
const NODE_IDS = 'd3.selectAll("#graph g.node").data().map(d => d.n.id).sort()';
const TOPIC_NAMES = '[...document.querySelectorAll("#pairs-body tr.topic td.topic-name b")].map(b => b.textContent)';
const hidden = id => `document.getElementById(${JSON.stringify(id)}).hasAttribute("hidden")`;

/** Type into a filter box and flush the 100 ms debounce with Enter (app.js: flushFilter). */
const typeFilter = (page, id, value) => page.evaluate(`(() => {
  const input = document.getElementById(${JSON.stringify(id)});
  input.value = ${JSON.stringify(value)};
  input.dispatchEvent(new Event('input', {bubbles: true}));
  input.dispatchEvent(new KeyboardEvent('keydown', {key: 'Enter', bubbles: true}));
  return true;
})()`);

const setChecked = (page, selector, checked) => page.evaluate(`(() => {
  const box = document.querySelector(${JSON.stringify(selector)});
  box.checked = ${checked ? 'true' : 'false'};
  box.dispatchEvent(new Event('change', {bubbles: true}));
  return true;
})()`);

/** The transport checkboxes carry no id: find the one labelled `name`. */
const setTransport = (page, name, checked) => page.evaluate(`(() => {
  const label = [...document.querySelectorAll('#filter-transports label')].find(l => l.querySelector('.name').textContent === ${JSON.stringify(name)});
  if (!label) throw new Error('no transport checkbox for ' + ${JSON.stringify(name)});
  const box = label.querySelector('input');
  box.checked = ${checked ? 'true' : 'false'};
  box.dispatchEvent(new Event('change', {bubbles: true}));
  return true;
})()`);

/** Click the arrow or the box bound to `id` (the datum d3 joined, not a DOM attribute). */
const clickDatum = (page, selector, expr, id) => page.evaluate(`(() => {
  const el = d3.selectAll(${JSON.stringify(selector)}).filter(d => ${expr} === ${JSON.stringify(id)}).node();
  if (!el) throw new Error('nothing bound to ' + ${JSON.stringify(id)});
  el.dispatchEvent(new MouseEvent('click', {bubbles: true}));
  return true;
})()`);
const clickEdge = (page, id) => clickDatum(page, '#graph g.edge', 'd.id', id);
const clickNode = (page, id) => clickDatum(page, '#graph g.node', 'd.n.id', id);

const clickHeader = (page, label) => page.evaluate(`(() => {
  const th = [...document.querySelectorAll('#pairs-head th')].find(t => t.textContent.startsWith(${JSON.stringify(label)}));
  if (!th) throw new Error('no column header ' + ${JSON.stringify(label)});
  th.dispatchEvent(new MouseEvent('click', {bubbles: true}));
  return true;
})()`);

let browser = null;
let server = null;
// the detailed view, which has everything; the simple one (#299) has its own tests
const url = query => `${server.origin}/index.html${query}${query ? '&' : '?'}view=detailed`;
const simpleUrl = query => `${server.origin}/index.html${query}`;

test.before(async () => {
  if (skip) return;
  server = await staticServer.start();
  browser = await cdp.launch();
});

test.after(async () => {
  if (browser) await browser.close();
  if (server) await server.close();
});

// ------------------------------------------------------------------ graph

test('graph: the transport of an arrow label sits on a pill like the badge of the verdict card', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const pills = await page.evaluate(`[...document.querySelectorAll("#graph g.edge")].filter(g => g.querySelector("tspan.tp")).map(g => {
    const b = g.querySelector("tspan.tp").getBBox(), r = g.querySelector("rect.tpbg"), x = r.x.baseVal.value, y = r.y.baseVal.value;
    return { fill: r.getAttribute("fill"), want: g.querySelector("path.main").getAttribute("stroke"), rx: r.getAttribute("rx"),
      holds: x <= b.x && y <= b.y && x + r.width.baseVal.value >= b.x + b.width && y + r.height.baseVal.value >= b.y + b.height };
  })`);
  assert.ok(pills.length > 0, 'the fixture has labelled arrows');
  for (const p of pills) { assert.equal(p.fill, p.want.replace('--c-', '--f-')); assert.equal(p.rx, '6'); assert.ok(p.holds, 'the rect holds the text of the pill'); }
}));

test('graph: a likely pill has a dashed stroke, a certain one none, and a re-render that makes the pair certain clears it (#566)', opts, () => browser.withPage(url('?src=sample/junction.json'), async (page) => {
  // the spokes of a junction keep their <g.edge> and rect across renders (the id has no confidence)
  const doc = load('junction.json');
  const vp = M.buildModel(doc).pairs.find(x => x.topic.topic === '/chatter');
  vp.pair.confidence = 'likely';
  const PILLS = `[...document.querySelectorAll("#graph g.edge")].filter(g => g.querySelector("tspan.tp") && g.querySelector("rect.tpbg").style.display !== 'none').map(g => ({ likely: g.classList.contains('likely'), dash: g.querySelector("rect.tpbg").style.strokeDasharray }))`;
  let before = await page.render();
  await dropDocument(page, doc);
  await page.waitForRender(before, 'the document with a likely pair');
  const got = await page.evaluate(PILLS);
  assert.ok(got.some(p => p.likely), 'a likely arrow is drawn');
  assert.ok(got.some(p => !p.likely), 'a certain arrow is drawn');
  for (const p of got) assert.equal(p.dash !== '', p.likely, JSON.stringify(p));
  vp.pair.confidence = 'certain';
  before = await page.render();
  await dropDocument(page, doc);
  await page.waitForRender(before, 'the document with the pair certain');
  const after = await page.evaluate(PILLS);
  assert.ok(after.length > 0 && after.every(p => !p.likely && p.dash === ''), JSON.stringify(after));
}));

test('graph: an arrow has the warn halo when a pair of it has a verdict of warning or error', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const sc = scene(sample, filter());
  const want = S.junctionEdges(S.sceneEdges(sc, sample, false), { marks: sc.marks, warnDoc: sample })
    .filter(e => e.pairs.some(vp => M.pairWarns(vp.pair, sample))).map(e => e.id).sort();
  assert.ok(want.some(id => id.includes('/talker') && id.includes('/listener_udp')), 'the fixture warns on /talker -> /listener_udp');
  const got = await page.evaluate('[...document.querySelectorAll("#graph g.edge.warn")].map(g => d3.select(g).datum().id).sort()');
  assert.deepEqual(got, want);
}));

test('graph: the sample renders every visible arrow, node and host box', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const want = expected(sample, filter());
  assert.ok(want.edges.length > 0 && want.nodes.length >= 5, 'the fixture must draw something');
  assert.deepEqual(await page.evaluate(EDGE_IDS), want.edges);
  assert.deepEqual(await page.evaluate(NODE_IDS), want.nodes);
  assert.ok(await page.count('#graph g.host rect') > 0, 'no host box drawn');
  assert.equal(await page.evaluate('d3.selectAll("#graph g.edge text").nodes().filter(t => !t.textContent).length'), 0,
    'every arrow carries a label');
  const chips = await page.evaluate('[...document.querySelectorAll("#meta .stat")].map(e => e.textContent)');
  assert.ok(chips.includes('domain 0') && chips.includes('2 of 4 topics') && chips.includes('3 of 28 pairs'), chips.join(' | '));
}));

test('header: what is known of the machine and of discovery has a row each (#253)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  await page.send('Emulation.setDeviceMetricsOverride', { width: 1300, height: 700, deviceScaleFactor: 1, mobile: false });
  assert.match(await page.text('#shm'), /shared memory/);
  assert.equal(await page.evaluate('(() => { const e = document.getElementById("discovery"); e.textContent = ""; return getComputedStyle(e).display; })()'), 'none', 'an empty line takes no row');
  // beside each other they squeezed one another to a column of words, and the graph off the screen
  // (the three lines sit in the status chip's popover, a row each under one another)
  const boxes = await page.evaluate(`(() => {
    document.getElementById('status').open = true;
    for (const id of ['shm', 'host', 'discovery']) document.getElementById(id).textContent = 'a word '.repeat(22);
    return ['shm', 'host', 'discovery'].map(id => { const r = document.getElementById(id).getBoundingClientRect(); return { top: r.top, bottom: r.bottom, width: r.width }; });
  })()`);
  for (let i = 1; i < boxes.length; ++i) {
    assert.ok(boxes[i].top >= boxes[i - 1].bottom, JSON.stringify(boxes));
    assert.ok(boxes[i].width > 600, JSON.stringify(boxes));
  }
  assert.ok(boxes[2].bottom < 180, JSON.stringify(boxes));
}));

test('graph: the embedded sample.js draws the same graph as sample.json', opts, () => browser.withPage(url('?sample=1'), async (page) => {
  // ?sample=1: app.js shows window.TRANSPORT_VIZ_SAMPLE, the copy of sample.json that makes
  // file:// work. A stale copy would show up here and nowhere else.
  assert.deepEqual(await page.evaluate(EDGE_IDS), expected(sample, filter()).edges);
  assert.equal(await page.evaluate('document.title'), 'transport_viz viewer – sample/sample.json');
}));

// ------------------------------------------------------------------ filters

test('filters: the topic box keeps the matching pairs, an unparseable regex is marked', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  let before = await page.render();
  await typeFilter(page, 'filter-topic', '^/chatter$');
  await page.waitForRender(before, 'the topic filter to render');
  assert.deepEqual(await page.evaluate(EDGE_IDS), expected(sample, filter({ topic: '^/chatter$' })).edges);

  before = await page.render();
  await typeFilter(page, 'filter-topic', '(');
  await page.waitForRender(before, 'the invalid regex to render');
  assert.equal(await page.evaluate('document.getElementById("filter-topic").classList.contains("invalid")'), true);
  // an unparseable regex filters nothing (filterRegex returns null), it only marks the box
  assert.deepEqual(await page.evaluate(EDGE_IDS), expected(sample, filter()).edges);

  before = await page.render();
  await typeFilter(page, 'filter-topic', '');
  await page.waitForRender(before, 'the cleared filter to render');
  assert.equal(await page.evaluate('document.getElementById("filter-topic").classList.contains("invalid")'), false);
  assert.deepEqual(await page.evaluate(EDGE_IDS), expected(sample, filter()).edges);
}));

test('filters: the node box keeps the matching nodes and their partners', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const before = await page.render();
  await typeFilter(page, 'filter-node', '^/listener$');
  await page.waitForRender(before, 'the node filter to render');
  const want = expected(sample, filter({ node: '^/listener$' }));
  assert.deepEqual(await page.evaluate(NODE_IDS), want.nodes);
  assert.deepEqual(await page.evaluate(EDGE_IDS), want.edges);
  assert.ok(want.nodes.includes('/talker') && !want.nodes.includes('/bounded_pub'));
}));

test('filters: unchecking a transport drops its arrows', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const before = await page.render();
  await setTransport(page, 'SHM', false);
  await page.waitForRender(before, 'the transport filter to render');
  const want = expected(sample, filter({ transports: new Set(M.TRANSPORTS.filter(t => t !== 'SHM')) }));
  assert.deepEqual(await page.evaluate(EDGE_IDS), want.edges);
  assert.ok(want.edges.length < expected(sample, filter()).edges.length, 'the fixture must have an SHM pair');
}));

test('filters: showing the ROS internal topics grows the graph', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const before = await page.render();
  await setChecked(page, '#filter-internal', false);
  await page.waitForRender(before, 'the internal topics to render');
  const want = expected(sample, filter({ hideInternal: false }));
  assert.deepEqual(await page.evaluate(EDGE_IDS), want.edges);
  assert.ok(want.edges.length > expected(sample, filter()).edges.length);
}));

test('filters: the kept arrows follow the boxes a filter moves', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const f = filter({ node: '^/listener$' });
  const before = await page.render();
  await typeFilter(page, 'filter-node', f.node);
  await page.waitForRender(before, 'the node filter to render');
  const sc = scene(sample, f);
  const { pos } = S.layout(sc.model);
  const want = new Map(S.sceneEdges(sc).map(e => [e.id, S.edgePath(pos.get(e.source), pos.get(e.target), e.k)]));
  const { pos: was } = S.layout(scene(sample, filter()).model);
  assert.ok(S.sceneEdges(sc).some(e => was.get(e.source).y !== pos.get(e.source).y), 'the filter must move a box');
  for (const p of ['halo', 'main', 'hit']) {
    const got = await page.evaluate(`d3.selectAll("#graph g.edge").nodes().map(g => [d3.select(g).datum().id, g.querySelector("path.${p}").getAttribute("d")])`);
    assert.deepEqual(new Map(got), want, p);
  }
}));

// ------------------------------------------------------------------ panels

test('panel: an arrow shows its pairs, the background clears the selection', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const sc = scene(sample, filter());
  const edge = S.sceneEdges(sc).find(e => e.id.startsWith('/talker→/listener|'));
  const before = await page.render();
  await clickEdge(page, edge.id);
  await page.waitForRender(before, 'the edge panel');
  assert.equal(await page.text('#panel h2'), `${edge.source} → ${edge.target}`);
  assert.equal(await page.count('#panel .pair'), edge.pairs.length);
  assert.equal(await page.text('#panel .badge'), edge.transport);
  assert.equal(await page.count('#graph g.edge.selected'), 1);

  const before2 = await page.render();
  await page.click('#graph');
  await page.waitForRender(before2, 'the cleared selection');
  assert.equal(await page.count('#panel .panel-empty'), 1);
  assert.equal(await page.count('#graph g.edge.selected'), 0);
}));

test('panel: an endpoint names the members of an unbounded type, as text (#251)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const evil = '<img src=x onerror="window.pwned=1">';
  const doc = load('sample.json');
  for (const t of doc.topics.filter(t => t.topic === '/chatter')) {
    for (const ep of t.writers) Object.assign(ep, { type_bounded: false, type_unbounded_members: ['header.frame_id: string', evil] });
  }
  await dropDocument(page, doc);
  const edge = S.sceneEdges(scene(doc, filter())).find(e => e.id.startsWith('/talker→/listener|'));
  const before = await page.render();
  await clickEdge(page, edge.id);
  await page.waitForRender(before, 'the edge panel');
  const rows = await page.evaluate(`[...document.querySelectorAll('#panel dt')].filter(e => e.textContent === 'unbounded').map(e => e.nextElementSibling.textContent)`);
  assert.deepEqual(rows, [`header.frame_id: string, ${evil}`], 'the writer has the row, the reader of an older tool has none');
  assert.equal(await page.count('#panel img'), 0);
  assert.equal(await page.evaluate('window.pwned === undefined'), true);
}));

test('panel: a node shows its publishers, subscriptions and unmatched topics', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const node = M.buildModel(sample).nodes.get('/talker');
  const before = await page.render();
  await clickNode(page, '/talker');
  await page.waitForRender(before, 'the node panel');
  assert.equal(await page.text('#panel h2'), '/talker');
  const text = await page.text('#panel');
  assert.match(text, new RegExp(`Publishers \\(${node.pubs.length}\\)`));
  assert.match(text, new RegExp(`Subscriptions \\(${node.subs.length}\\)`));
  assert.match(text, new RegExp(`Unmatched topics \\(${node.unmatched.length}\\)`));
  assert.equal(await page.count('#graph g.node.selected'), 1);
}));

// ------------------------------------------------------------------ arrow width = bytes/s (#255)

const EDGE_STYLES = `d3.selectAll("#graph g.edge").nodes().map(g => {
  const path = c => g.querySelector("path." + c);
  const px = p => (p ? parseFloat(getComputedStyle(p).strokeWidth) : null);
  const d = d3.select(g).datum();
  return { id: d.id, client: !!d.client, cls: [...g.classList], main: px(path("main")), halo: px(path("halo")), outline: px(path("outline")),
    inline: path("main").style.strokeWidth + path("halo").style.strokeWidth, opacity: getComputedStyle(path("main")).opacity,
    marker: path("main").getAttribute("marker-end"), d: path("main").getAttribute("d") };
})`;
/** The widths `doc` should give, from the unit-tested scene. */
const widthsOf = (doc, f = filter()) => new Map(S.sceneEdges(scene(doc, f), doc).map(e => [e.id, e.traffic.bytesPerS === null ? null : S.edgeWidth(e.traffic.bytesPerS)]));
const near = (a, b) => Math.abs(a - b) < 0.01;

test('width: off by default, and off again after on, every arrow is as before', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const off = await page.evaluate(EDGE_STYLES);
  assert.equal(await page.evaluate('document.getElementById("width-bytes").checked'), false);
  assert.equal(await page.evaluate(hidden('legend-width')), true);
  for (const e of off) {
    assert.equal(e.main, 2.5, e.id);
    assert.equal(e.inline, '');
    assert.equal(e.outline, null);
    assert.ok(!e.cls.includes('nomeasure'));
    assert.match(e.marker, /#arrow-(?!fixed)/);
  }
  let before = await page.render();
  await setChecked(page, '#width-bytes', true);
  await page.waitForRender(before, 'the mode on');
  assert.notDeepEqual(await page.evaluate(EDGE_STYLES), off, 'the mode must change something');
  before = await page.render();
  await setChecked(page, '#width-bytes', false);
  await page.waitForRender(before, 'the mode off');
  assert.deepEqual(await page.evaluate(EDGE_STYLES), off);
  assert.equal(await page.evaluate(hidden('legend-width')), true);
  // and the panel has no bytes/s row
  before = await page.render();
  await clickEdge(page, off[0].id);
  await page.waitForRender(before, 'the edge panel');
  assert.equal(await page.count('#panel .traffic'), 0);
  assert.equal(await page.count('#graph path.outline'), 0);
}));

test('width: ?width=bytes draws the measured widths, the legend and the arrows without a measurement', opts, () => browser.withPage(url('?src=sample/sample.json&width=bytes'), async (page) => {
  const want = widthsOf(sample);
  assert.ok([...want.values()].some(w => w === null) && [...want.values()].some(w => w > 1), 'the fixture must hold both');
  const on = await page.evaluate(EDGE_STYLES);
  assert.equal(on.length, want.size);
  for (const e of on) {
    const w = want.get(e.id);
    assert.ok(near(e.main, w === null ? 2.5 : w), `${e.id}: ${e.main} px, not ${w}`);
    assert.equal(e.cls.includes('nomeasure'), w === null, e.id);
    assert.equal(e.opacity, w === null ? '0.45' : '1', e.id);
    assert.match(e.marker, /#arrow-fixed-/);
  }
  assert.equal(await page.evaluate('document.getElementById("width-bytes").checked'), true);
  assert.equal(await page.evaluate(hidden('legend-width')), false);
  const legend = await page.text('#legend-width');
  for (const t of ['10 kB/s', '1 MB/s', '100 MB/s', 'not measured', `RTPS bytes/s between the two participants, mean over ${sample.observation_seconds.toFixed(1)} s`]) assert.ok(legend.includes(t), t);
  assert.ok(!legend.includes('since the watch started'));
  assert.deepEqual(await page.evaluate('[...document.querySelectorAll("#legend-width .sw")].map(s => parseFloat(s.style.borderTopWidth))'), [3, 6, 9, 2.5]);
}));

test('width: the panel of an arrow says its bytes/s, or why there are none', opts, () => browser.withPage(url('?src=sample/sample.json&width=bytes'), async (page) => {
  const edges = S.sceneEdges(scene(sample, filter()), sample);
  const measured = edges.find(e => e.traffic.bytesPerS > 0), not = edges.find(e => e.transport === 'DATA_SHARING');
  let before = await page.render();
  await clickEdge(page, measured.id);
  await page.waitForRender(before, 'the measured arrow');
  assert.ok((await page.text('#panel .traffic')).startsWith(M.humanBytes(measured.traffic.bytesPerS, 'B/s')));
  assert.match(await page.text('#panel'), /RTPS bytes\/s between the two participants, mean over 8\.0 s, shared by all arrows between these processes/);
  before = await page.render();
  await clickEdge(page, not.id);
  await page.waitForRender(before, 'the data-sharing arrow');
  assert.equal(await page.text('#panel .traffic'), 'bytes/s not measured: data-sharing sends no RTPS data');
}));

test('width: a selected arrow keeps its width and gets an outline, until the background is clicked', opts, () => browser.withPage(url('?src=sample/sample.json&width=bytes'), async (page) => {
  const all = await page.evaluate(EDGE_STYLES);
  for (const id of [all.find(e => e.cls.includes('nomeasure')).id, all.find(e => !e.cls.includes('nomeasure')).id]) {
    const was = all.find(e => e.id === id);
    let before = await page.render();
    await clickEdge(page, id);
    await page.waitForRender(before, 'the selection');
    const sel = (await page.evaluate(EDGE_STYLES)).filter(e => e.outline !== null);
    assert.deepEqual(sel.map(e => e.id), [id]);
    assert.equal(sel[0].main, was.main);
    assert.ok(near(sel[0].outline, was.main + (was.cls.includes('warn') ? 10 : 6)));
    // the mode off takes the outline away, on again brings it back
    before = await page.render();
    await setChecked(page, '#width-bytes', false);
    await page.waitForRender(before, 'the mode off');
    assert.equal(await page.count('#graph path.outline'), 0);
    assert.equal((await page.evaluate(EDGE_STYLES)).find(e => e.id === id).main, 4.5);
    before = await page.render();
    await setChecked(page, '#width-bytes', true);
    await page.waitForRender(before, 'the mode on again');
    assert.deepEqual((await page.evaluate(EDGE_STYLES)).find(e => e.id === id), sel[0]);
    before = await page.render();
    await page.evaluate('document.getElementById("graph").dispatchEvent(new MouseEvent("click", {bubbles: true}))');
    await page.waitForRender(before, 'the cleared selection');
    assert.deepEqual(await page.evaluate(EDGE_STYLES), all);
  }
}));

test('width: a warning and a change keep a halo around the width', opts, async () => {
  const doc = JSON.parse(JSON.stringify(sample));
  const before = JSON.parse(JSON.stringify(sample));
  const edges = S.sceneEdges(scene(doc, filter()), doc).filter(e => e.traffic.bytesPerS > 0);
  const warned = edges[0], added = edges.find(e => e.source !== warned.source || e.target !== warned.target);
  const guids = e => new Set(e.pairs.map(p => p.pair.writer_guid + p.pair.reader_guid));
  for (const d of [doc, before]) for (const t of d.topics) for (const p of t.pairs) if (guids(warned).has(p.writer_guid + p.reader_guid)) p.warnings = ['x'];
  for (const t of before.topics) t.pairs = t.pairs.filter(p => !guids(added).has(p.writer_guid + p.reader_guid));
  for (const d of [doc, before]) delete d.changes;
  await browser.withPage(url('?src=sample/sample.json&width=bytes'), async (page) => {
    await page.evaluate(`(async () => {
      const dt = f => { const t = new DataTransfer(); t.items.add(new File([JSON.stringify(f)], 'x.json')); return t.files; };
      const open = (id, f) => { const i = document.getElementById(id); i.files = dt(f); i.dispatchEvent(new Event('change')); };
      const until = async ok => { while (!ok()) await new Promise(r => setTimeout(r, 20)); };
      open('file', ${JSON.stringify(before)});
      await until(() => d3.selectAll('#graph g.edge').size() < ${S.sceneEdges(scene(sample, filter())).length});
      open('file-diff', ${JSON.stringify(doc)});
      await until(() => document.querySelector('#graph g.edge.added'));
      return true;
    })()`);
    const on = await page.evaluate(EDGE_STYLES);
    const w = on.find(e => e.id === warned.id), a = on.find(e => e.id === added.id);
    assert.ok(w.cls.includes('warn') && near(w.halo, w.main + 5), JSON.stringify(w));
    assert.ok(a.cls.includes('added') && near(a.halo, a.main + 7), JSON.stringify(a));
    assert.ok(near(a.main, widthsOf(doc).get(a.id)), 'the width is of the shown document');
  });
});

test('width: disabled without statistics, whatever the URL says', opts, () => browser.withPage(url('?src=sample/services.json&width=bytes'), async (page) => {
  assert.deepEqual(await page.evaluate('[document.getElementById("width-bytes").disabled, document.getElementById("width-bytes").checked, document.getElementById("width-label").title]'),
    [true, false, 'The document has no statistics (transport_viz --stats)']);
  assert.equal(await page.evaluate(hidden('legend-width')), true);
  for (const e of await page.evaluate(EDGE_STYLES)) {
    assert.equal(e.main, e.client ? 1.5 : 2.5);
    assert.equal(e.inline, '');
  }
}));

test('width: switched on in the table, a row click does not touch the graph behind it', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const step = async (expr, what) => { const b = await page.render(); await page.evaluate(expr); await page.waitForRender(b, what); };
  await step('document.querySelector(".tab[data-view=table]").click()', 'the table');
  await step('document.getElementById("width-bytes").click()', 'the mode on');
  await step('document.querySelector("#pairs-body tr:not(.topic)").dispatchEvent(new MouseEvent("click", {bubbles: true}))', 'the row');
  assert.equal(await page.count('#panel .pair'), 1);
  await step('document.querySelector(".tab[data-view=graph]").click()', 'the graph');
  const want = widthsOf(sample);
  for (const e of await page.evaluate(EDGE_STYLES)) assert.ok(near(e.main, want.get(e.id) === null ? 2.5 : want.get(e.id)), e.id);
}));

// ------------------------------------------------------------------ table

test('table: topic header rows, collapsing and sorting', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const sc = scene(sample, filter());
  const groups = M.groupPairsByTopic(sc.pairs, [], sample.topics);
  const names = groups.map(g => g.name).sort();

  let before = await page.render();
  await page.click('.tab[data-view="table"]');
  await page.waitForRender(before, 'the table tab');
  assert.equal(await page.evaluate(hidden('table-view')), false);
  assert.equal(await page.evaluate(hidden('graph-view')), true);
  assert.equal(await page.evaluate(hidden('table-tools')), false);
  assert.deepEqual((await page.evaluate(TOPIC_NAMES)).slice().sort(), names);
  assert.equal(await page.count('#pairs-body tr:not(.topic)'), sc.pairs.length);

  // a click on a topic header folds its pairs away
  const first = groups.slice().sort((a, b) => a.name.localeCompare(b.name))[0];
  before = await page.render();
  await page.click('#pairs-body tr.topic');
  await page.waitForRender(before, 'the collapsed topic');
  assert.equal(await page.count('#pairs-body tr.topic.collapsed'), 1);
  assert.match(await page.text('#pairs-body tr.topic.collapsed'), new RegExp(`\\(${first.pairs.length} pairs?\\)`));
  assert.equal(await page.count('#pairs-body tr:not(.topic)'), sc.pairs.length - first.pairs.length);

  before = await page.render();
  await page.click('#collapse-all');
  await page.waitForRender(before, 'every topic collapsed');
  assert.equal(await page.count('#pairs-body tr:not(.topic)'), 0);
  assert.equal(await page.count('#pairs-body tr.topic'), groups.length);
  assert.equal(await page.text('#collapse-all'), 'Expand all');

  before = await page.render();
  await page.click('#collapse-all');
  await page.waitForRender(before, 'every topic expanded');
  assert.equal(await page.count('#pairs-body tr:not(.topic)'), sc.pairs.length);
  assert.equal(await page.text('#collapse-all'), 'Collapse all');

  // the Topic column starts ascending, so one click turns it around
  const ascending = await page.evaluate(TOPIC_NAMES);
  before = await page.render();
  await clickHeader(page, 'Topic');
  await page.waitForRender(before, 'the reversed sort');
  assert.deepEqual(await page.evaluate(TOPIC_NAMES), ascending.slice().reverse());
  assert.match(await page.evaluate('[...document.querySelectorAll("#pairs-head th")].map(t => t.textContent).join("|")'), /Topic ▼/);
}));

test('table: a pair row opens its card', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  let before = await page.render();
  await page.click('.tab[data-view="table"]');
  await page.waitForRender(before, 'the table tab');
  before = await page.render();
  await page.click('#pairs-body tr:not(.topic)');
  await page.waitForRender(before, 'the pair panel');
  assert.equal(await page.text('#panel h2'), 'Pair');
  assert.equal(await page.count('#panel .pair.selected'), 1);
  assert.equal(await page.count('#pairs-body tr.selected'), 1);
}));

test('table: rows stay within two lines at 1280 px with the pane open (#443)', opts, async () => {
  for (const make of [url, simpleUrl]) {
    const page = await browser.open(null);
    try {
      await page.send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false });
      await page.goto(make('?src=sample/sample.json'));
      await page.evaluate('(localStorage.removeItem("transport_viz.panel"), true)');
      let before = await page.render();
      await page.click('.tab[data-view="table"]');
      await page.waitForRender(before, 'the table tab');
      before = await page.render();
      await page.click('#pairs-body tr:not(.topic)');
      await page.waitForRender(before, 'the pair panel');
      const measure = () => page.evaluate(`(() => {
        const v = document.getElementById('table-view');
        v.scrollLeft = v.scrollWidth;
        const heights = [...document.querySelectorAll('#pairs-body tr')].map(tr => tr.getBoundingClientRect().height);
        const th = [...document.querySelectorAll('#pairs-head th')].pop().getBoundingClientRect();
        const cut = [...document.querySelectorAll('#pairs-body td')].filter(td => td.scrollWidth > td.clientWidth)
          .filter(td => td.title !== td.textContent.trim()).map(td => td.className + ': ' + td.textContent);
        return { heights, panel: document.getElementById('panel').getBoundingClientRect().width,
          reach: th.right <= v.getBoundingClientRect().right + 1, cut, rows: heights.length };
      })()`);
      let m = await measure();
      assert.equal(Math.round(m.panel), 440);
      assert.ok(m.rows > 0);
      assert.ok(Math.max(...m.heights) <= 45, m.heights.join(','));
      assert.ok(m.reach, 'the last column is reachable by scrolling');
      assert.deepEqual(m.cut, []);
      // the ROS internal topics add rows; they stay as short
      const rows = m.rows;
      before = await page.render();
      await setChecked(page, '#filter-internal', false);
      await page.waitForRender(before, 'the internal topics');
      m = await measure();
      assert.ok(m.rows > rows);
      assert.ok(Math.max(...m.heights) <= 45, m.heights.join(','));
      assert.deepEqual(m.cut, []);
      // on a wide window the last column fits the view instead of running under the pane; 1920 px
      // rather than the 1800 px of the docs shot, as the fonts of a Linux runner are wider
      await page.send('Emulation.setDeviceMetricsOverride', { width: 1920, height: 800, deviceScaleFactor: 1, mobile: false });
      await page.evaluate('new Promise(r => setTimeout(() => r(true), 300))');
      const wide = await page.evaluate(`(() => { const v = document.getElementById('table-view');
        return { sw: v.scrollWidth, cw: v.clientWidth }; })()`);
      assert.ok(wide.sw <= wide.cw, `the table fits at 1920 px: ${wide.sw} > ${wide.cw}`);
      page.checkErrors();
    } finally {
      await page.close();
    }
  }
});

test('table: a cell the diff view cuts keeps its full text as a title, ghost rows included (#443)', opts, async () => {
  const page = await browser.open(null);
  try {
    await page.send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false });
    await page.goto(url('?src=sample/diff_before.json&diff=sample/diff_after.json'));
    await page.evaluate('(localStorage.removeItem("transport_viz.panel"), true)');
    const before = await page.render();
    await page.click('.tab[data-view="table"]');
    await page.waitForRender(before, 'the table tab');
    const m = await page.evaluate(`(() => ({
      ghosts: document.querySelectorAll('#pairs-body tr.removed').length,
      heights: [...document.querySelectorAll('#pairs-body tr')].map(tr => tr.getBoundingClientRect().height),
      cut: [...document.querySelectorAll('#pairs-body td')].filter(td => td.scrollWidth > td.clientWidth)
        .filter(td => td.title !== td.textContent.trim()).map(td => td.className + ': ' + td.textContent) }))()`);
    assert.ok(m.ghosts > 0, 'the fixture must remove a pair');
    assert.ok(Math.max(...m.heights) <= 45, m.heights.join(','));
    assert.deepEqual(m.cut, []);
    page.checkErrors();
  } finally {
    await page.close();
  }
});

// ------------------------------------------------------------------ decision path (#257)

/** Open the table and click the row of the first pair that `want` keeps; its pair. */
const selectPair = async (page, doc, want, f = filter()) => {
  const vp = scene(doc, f).pairs.find(v => want(v.pair));
  let before = await page.render();
  await page.evaluate('(document.querySelector(".tab[data-view=table]").click(), true)');
  await page.waitForRender(before, 'the table');
  before = await page.render();
  await page.evaluate(`(d3.selectAll('#pairs-body tr:not(.topic)').filter(d => d.id === ${JSON.stringify(vp.id)}).node().click(), true)`);
  await page.waitForRender(before, 'the selected row');
  return vp.pair;
};
const PATH = '[...document.querySelectorAll("#panel .path > li")].map(li => li.className)';

test('decision path: the selected pair shows its answers and one end, a fact list stays open', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const pair = await selectPair(page, sample, p => p.transport === 'UDPv4' && p.reasons.includes('same-host-guid'));
  const want = M.decisionPath(sample, pair);
  assert.equal(await page.count('#panel .path'), 1);
  const items = await page.evaluate(PATH);
  assert.equal(items.filter(c => c === 'taken').length, want.asked.length);
  assert.deepEqual(items.filter(c => !['taken', 'skipped'].includes(c)), ['end']);
  assert.match(await page.text('#panel .path > li.end'), /predicted:\s*UDPv4/);
  const answers = await page.evaluate('[...document.querySelectorAll("#panel .path > li.taken > div > b")].map(b => b.textContent)');
  assert.deepEqual(answers, want.asked.map(a => a.outcome.label));
  const codes = await page.evaluate('[...document.querySelectorAll("#panel .pair.selected .code > b")].map(b => b.textContent)');
  for (const c of [...pair.reasons, ...pair.warnings]) assert.equal(codes.filter(x => x.includes(c)).length, 1, c);

  await page.evaluate('(document.querySelector("#panel .path details").open = true, true)');
  const step = await page.evaluate('document.querySelector("#panel .path details").dataset.step');
  const before = await page.render();
  await setTransport(page, 'SHM', false);
  await page.waitForRender(before, 'the same panel again');
  assert.deepEqual(await page.evaluate('[...document.querySelectorAll("#panel .path details[open]")].map(d => d.dataset.step)'), [step]);

  // the keyboard focus stays on the fact list too
  await page.evaluate('(document.querySelectorAll("#panel .path summary")[1].focus(), true)');
  const focused = 'document.activeElement.tagName === "SUMMARY" && document.activeElement.parentElement.dataset.step';
  const was = await page.evaluate(focused);
  assert.ok(was);
  const again = await page.render();
  await setTransport(page, 'SHM', true);
  await page.waitForRender(again, 'the panel once more');
  assert.equal(await page.evaluate(focused), was);
}));

test('decision path: an arrow lists its pairs without one, a document without rules says so', opts, async () => {
  await browser.withPage(url('?src=sample/sample.json'), async (page) => {
    const edge = S.sceneEdges(scene(sample, filter()), sample)[0];
    await clickEdge(page, edge.id);
    assert.ok(await page.count('#panel .pair') > 0);
    assert.equal(await page.count('#panel .path, #panel .path-none'), 0);
  });
  await browser.withPage(url('?src=sample/services.json'), async (page) => {
    const doc = load('services.json');
    const pair = await selectPair(page, doc, p => p.reasons.length > 0);
    assert.equal(await page.count('#panel .path'), 0);
    assert.match(await page.text('#panel .path-none'), /does not carry the decision rules/);
    assert.equal(await page.count('#panel .pair.selected .code'), pair.reasons.length + pair.warnings.length);
  });
});

test('decision path: an answer that is not told has no end; the strings of the rules are text', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const doc = JSON.parse(JSON.stringify(sample));
  const hostile = '<img src=x onerror="window.pwned = 1">';
  doc.decision_rules.start = 'host';
  for (const step of doc.decision_rules.steps) {
    step.question = `${step.id} ${hostile}`;
    for (const o of step.outcomes) o.label = `${o.id} ${hostile}`;
  }
  doc.decision_rules.steps[0].id = hostile;
  for (const t of doc.topics) for (const p of t.pairs) p.reasons = ['datasharing-disabled-writer'];
  await dropDocument(page, doc);
  await page.waitFor('document.title.endsWith("dropped.json")', 'the dropped document');
  await selectPair(page, doc, () => true);
  const items = await page.evaluate(PATH);
  assert.equal(items.filter(c => c === 'unknown').length, 1);
  assert.ok(!items.includes('end') && !items.includes('taken'));
  assert.match(await page.text('#panel .path'), /cannot be told from this document/);
  assert.equal(await page.evaluate('window.pwned === undefined && document.querySelectorAll("#panel img").length === 0'), true);
  assert.ok((await page.text('#panel .path')).includes(hostile));

  // ... as those of the answers taken and of the facts are
  const full = JSON.parse(JSON.stringify(sample));
  for (const step of full.decision_rules.steps) for (const o of step.outcomes) o.label += hostile;
  for (const t of full.topics) {
    for (const ep of [...t.writers, ...t.readers]) ep.dds_type = hostile;
    for (const p of t.pairs) {
      p.reasons = ['different-host', 'common-udpv4-locator', 'intra-process', 'some-later-code'];
      p.warnings = ['type-hash-mismatch'];
      p.transport = 'SHM';
    }
  }
  let shown = await page.render();
  await dropDocument(page, full);
  await page.waitForRender(shown, 'a complete path');
  await selectPair(page, full, () => true);
  assert.equal(await page.evaluate('window.pwned === undefined && document.querySelectorAll("#panel img").length === 0'), true);
  const taken = await page.evaluate('document.querySelector("#panel .path > li.taken").textContent');
  assert.ok(taken.includes(`no mismatch found${hostile}`));
  assert.equal(await page.evaluate('document.querySelector("#panel .path > li.taken dd").textContent.includes("<img")'), true);
  assert.match(taken, /!type-hash-mismatch/);
  assert.match(await page.text('#panel .path > li.end'), /predicted:\s*UDPv4[^]*intra-process/);
  assert.match(await page.text('#panel .pair.selected'), /; the document reports SHM[^]*some-later-code/);

  // no such step, or a circle: the path says that it stops
  for (const breakIt of [r => { r.start = 'nowhere'; }, r => { r.steps[0].outcomes[1].next = r.start; }]) {
    const broken = JSON.parse(JSON.stringify(sample));
    breakIt(broken.decision_rules);
    shown = await page.render();
    await dropDocument(page, broken);
    await page.waitForRender(shown, 'a broken table');
    await selectPair(page, broken, () => true);
    const end = await page.evaluate(PATH);
    assert.equal(end.filter(c => c === 'unknown').length, 1);
    assert.equal(end.at(-1), 'unknown');
  }

  doc.decision_rules = { version: 2 };
  const before = await page.render();
  await dropDocument(page, doc);
  await page.waitForRender(before, 'rules of another version');
  await selectPair(page, doc, () => true);
  assert.match(await page.text('#panel .path-none'), /cannot read the decision rules/);
}));

// ------------------------------------------------------------------ measured path (#309)

const MEASURED = '[...document.querySelectorAll("#panel .path-measured > li")].map(li => li.className)';
const RAILS = `[...document.querySelectorAll("#panel :is(.path, .path-measured) > li.taken")].map(li =>
  li.parentElement.className + " " + getComputedStyle(li).borderLeftStyle)`;
const HEADINGS = '[...document.querySelectorAll("#panel .pair.selected h3")].map(h => h.textContent)';

test('measured path: below the predicted one on a dashed rail, with its end and the codes neither claims', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const pair = await selectPair(page, sample, p => p.transport === 'UDPv4' && p.reasons.includes('same-host-guid'));
  const want = M.measuredPath(sample, pair);
  assert.deepEqual(await page.evaluate(HEADINGS), ['How to fix', 'Measured', 'Why UDPv4', 'Decision path', 'Measured', 'Endpoints']);
  const items = await page.evaluate(MEASURED);
  assert.equal(items.filter(c => c === 'taken').length, want.asked.length);
  assert.deepEqual(items.filter(c => !['taken', 'skipped'].includes(c)), ['end']);
  assert.match(await page.text('#panel .path-measured > li.end'), /confirmed:\s*UDPv4/);
  const answers = await page.evaluate('[...document.querySelectorAll("#panel .path-measured > li.taken > div > b")].map(b => b.textContent)');
  assert.deepEqual(answers, want.asked.map(a => a.outcome.label));
  // told apart without colour: the predicted rail is solid, the measured one dashed
  assert.deepEqual([...new Set(await page.evaluate(RAILS))], ['path solid', 'path-measured dashed']);
  assert.equal(await page.count('#panel .path-unmeasured'), 0);
  // the fact lists of the two paths open apart, though both have a step "datasharing"
  await page.evaluate('(document.querySelector("#panel .path-measured details[data-step=\'measured:datasharing\']").open = true, true)');
  const before = await page.render();
  await setTransport(page, 'SHM', false);
  await page.waitForRender(before, 'the same panel again');
  assert.deepEqual(await page.evaluate('[...document.querySelectorAll("#panel details[data-step][open]")].map(d => d.dataset.step)'), ['measured:datasharing']);
  assert.match(await page.text('#panel .path-measured details[open]'), /DATA sent through a transport/);
  const again = await page.render();
  await setTransport(page, 'SHM', true);
  await page.waitForRender(again, 'SHM shown again');

  // data-sharing replaced by what was measured; a code neither path knows is left over
  const doc = JSON.parse(JSON.stringify(sample));
  for (const t of doc.topics) {
    for (const p of t.pairs) {
      p.reasons = ['same-host-guid', 'datasharing-qos-enabled-both', 'datasharing-domain-ids-match', 'datasharing-data-submessages-sent', 'measured-shm-traffic', 'some-later-code'];
      p.warnings = [];
      p.transport = 'SHM';
    }
  }
  const shown = await page.render();
  await dropDocument(page, doc);
  await page.waitForRender(shown, 'the dropped document');
  await selectPair(page, doc, () => true);
  assert.match(await page.text('#panel .path > li.end'), /predicted:\s*DATA_SHARING/);
  assert.match(await page.text('#panel .path-measured > li.end'), /replaced by\s*SHM[^]*measured-shm-traffic/);
  // the steps after the replacement are not asked: a dotted rail on the dashed one
  assert.deepEqual(await page.evaluate(`[...document.querySelectorAll("#panel .path-measured > li.skipped")]
    .map(li => getComputedStyle(li).borderLeftStyle)`), ['dotted']);
  // replaced: the measured end says it, with no line of a predicted end that differs
  assert.doesNotMatch(await page.text('#panel .pair.selected'), /the predicted path ends at/);
  assert.deepEqual(await page.evaluate(HEADINGS), ['Measured', 'Why SHM', 'Decision path', 'Measured', 'Other codes', 'Endpoints']);
  const codes = await page.evaluate('[...document.querySelectorAll("#panel .pair.selected .code > b")].map(b => b.textContent)');
  for (const c of doc.topics[0].pairs[0].reasons) assert.equal(codes.filter(x => x.includes(c)).length, 1, c);
  assert.match(await page.evaluate('document.querySelector("#panel .path-measured").nextElementSibling.nextElementSibling.textContent'), /some-later-code/);
}));

test('measured path: an answer that is not told; kept against a predicted end that differs', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const doc = JSON.parse(JSON.stringify(sample));
  for (const t of doc.topics) {
    for (const p of t.pairs) {
      p.reasons = ['same-host-guid', 'datasharing-qos-enabled-both', 'datasharing-domain-ids-match', 'datasharing-confirmed-no-traffic', 'datasharing-no-delivery-observed'];
      p.warnings = [];
      p.transport = 'DATA_SHARING';
    }
  }
  await dropDocument(page, doc);
  await page.waitFor('document.title.endsWith("dropped.json")', 'the dropped document');
  await selectPair(page, doc, () => true);
  const items = await page.evaluate(MEASURED);
  assert.equal(items.filter(c => c === 'unknown').length, 1);
  assert.ok(!items.includes('end'));
  assert.match(await page.text('#panel .path-measured > li.unknown'), /Is data-sharing predicted[^]*cannot be told from this document/);
  assert.match(await page.text('#panel .pair.selected'), /Other codes[^]*datasharing-confirmed-no-traffic/);

  const odd = JSON.parse(JSON.stringify(sample));
  for (const t of odd.topics) {
    for (const p of t.pairs) {
      p.reasons = ['different-host', 'common-udpv4-locator', 'measured-shm-traffic', 'measured-transport-mismatch'];
      p.warnings = [];
      p.transport = 'SHM';
    }
  }
  const shown = await page.render();
  await dropDocument(page, odd);
  await page.waitForRender(shown, 'a document whose transport is not the predicted one');
  await selectPair(page, odd, () => true);
  assert.match(await page.text('#panel .path-measured > li.end'), /prediction kept:\s*SHM/);
  assert.match(await page.text('#panel .pair.selected'), /the predicted path ends at UDPv4; the document reports SHM/);
}));

test('measured path: not measured without statistics; the block of #257 without the measured table', opts, async () => {
  await browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
    const doc = load('shm_split.json');
    assert.notEqual(doc.stats.enabled, true);
    await setChecked(page, '#filter-internal', false);
    const pair = await selectPair(page, doc, p => p.reasons.length > 0);
    assert.equal(await page.count('#panel .path'), 1);
    assert.equal(await page.count('#panel .path-measured'), 0);
    assert.equal(await page.text('#panel .path-unmeasured'), 'Not measured');
    assert.ok(!(await page.evaluate(HEADINGS)).includes('Measured and other codes'));
    const rest = M.decisionPath(doc, pair).rest;
    assert.equal((await page.evaluate(HEADINGS)).includes('Other codes'), rest.length > 0);
  });
  await browser.withPage(url('?src=sample/sample.json'), async (page) => {
    for (const measured of [undefined, { steps: 'x' }]) {
      const doc = JSON.parse(JSON.stringify(sample));
      if (measured) doc.decision_rules.measured = measured;
      else delete doc.decision_rules.measured;
      const shown = await page.render();
      await dropDocument(page, doc);
      await page.waitForRender(shown, 'a document of the #257 binary');
      await selectPair(page, doc, p => p.transport === 'UDPv4' && p.reasons.includes('same-host-guid'));
      assert.equal(await page.count('#panel .path-measured, #panel .path-unmeasured'), 0);
      assert.deepEqual(await page.evaluate(HEADINGS), ['How to fix', 'Measured', 'Why UDPv4', 'Decision path', 'Measured and other codes', 'Endpoints']);
      assert.match(await page.text('#panel .pair.selected'), /Measured and other codes\s*measured UDPv4/);
    }
  });
});

// ------------------------------------------------------------------ comparison

test('diff: ?src and ?diff compare two documents, by node key and by guid key', opts, () => browser.withPage(url('?src=sample/diff_before.json&diff=sample/diff_after.json'), async (page) => {
  const before = load('diff_before.json');
  const after = load('diff_after.json');
  const changes = M.diffDocuments(before, after, 'node');
  const sc = S.visibleScene(M.buildModel(after), filter(), false, M.decorations(changes, before));
  assert.equal(await page.evaluate(hidden('changes-group')), false);
  assert.equal(await page.text('#changes-summary'), M.changesSummary(changes));
  // every arrow carries the mark the comparison gave it
  assert.deepEqual(await page.evaluate(EDGE_MARKS), S.sceneEdges(sc).map(e => `${e.id} ${e.mark}`).sort());
  assert.equal(await page.count('#graph g.edge.added'), S.sceneEdges(sc).filter(e => e.mark === '+').length);
  assert.equal(await page.count('#graph g.edge.changed'), S.sceneEdges(sc).filter(e => e.mark === '~').length);
  assert.ok(await page.count('#graph g.edge.added') > 0 && await page.count('#graph g.edge.changed') > 0);

  // a removed pair whose nodes are gone with it has no arrow to draw (scene.js), it is a
  // ghost row in the table
  let mark = await page.render();
  await page.click('.tab[data-view="table"]');
  await page.waitForRender(mark, 'the table tab');
  assert.ok(sc.ghosts.length > 0, 'the fixture must remove a pair');
  assert.equal(await page.count('#pairs-body tr.removed'), sc.ghosts.length);
  mark = await page.render();
  await page.click('#pairs-body tr.removed');
  await page.waitForRender(mark, 'the ghost card');
  assert.match(await page.text('#panel .change.removed'), /removed/);

  mark = await page.render();
  await page.click('.tab[data-view="graph"]');
  await page.waitForRender(mark, 'the graph tab');
  mark = await page.render();
  await page.evaluate(`(() => {
    const select = document.getElementById('diff-key');
    select.value = 'guid';
    select.dispatchEvent(new Event('change', {bubbles: true}));
    return true;
  })()`);
  await page.waitForRender(mark, 'the guid key');
  assert.equal(await page.text('#changes-summary'), M.changesSummary(M.diffDocuments(before, after, 'guid')));

  const all = await page.count('#graph g.edge');
  mark = await page.render();
  await setChecked(page, '#filter-changes', true);
  await page.waitForRender(mark, '"changes only"');
  const changed = await page.count('#graph g.edge');
  assert.ok(changed > 0 && changed < all, `"changes only" narrows the graph (${changed} of ${all})`);
  assert.equal(await page.count('#graph g.edge:not(.added):not(.changed):not(.removed)'), 0);
  // the counts of the header follow "changes only" too (#566)
  const pairsOf = async () => +(await page.text('#meta')).match(/(\d+) (?:of \d+ )?pairs/)[1];
  const narrowed = await pairsOf();
  mark = await page.render();
  await setChecked(page, '#filter-changes', false);
  await page.waitForRender(mark, '"changes only" off');
  const wide = await pairsOf();
  assert.ok(narrowed > 0 && narrowed < wide, `the pair count follows "changes only" (${narrowed} vs ${wide})`);
}));

test('diff: a document that carries its own changes shows them without a before', opts, () => browser.withPage(url('?src=sample/diff.json'), async (page) => {
  const doc = load('diff.json');
  assert.equal(await page.evaluate(hidden('changes-group')), false);
  assert.equal(await page.text('#changes-summary'), M.changesSummary(doc.changes));
  assert.equal(await page.evaluate(hidden('diff-key-label')), true, 'the key selector needs a before document');
  assert.ok(await page.count('#graph g.edge.added') > 0);
}));

// ------------------------------------------------------------------ loading

test('boxes: a process of several nodes is one frame with one label around its nodes (#442)', opts, () => browser.withPage(url('?src=test/fixtures/multi_node_process.json'), async (page) => {
  assert.equal(await page.count('#graph g.process'), 1);
  assert.deepEqual(await page.evaluate('[...d3.selectAll("#graph g.process text.head").nodes()].map(t => t.textContent)'), ['pid 4242']);
  assert.ok((await legendOf(page)).includes('process'));
  // the nodes inside say nothing of the pid again
  assert.deepEqual(await page.evaluate('d3.selectAll("#graph g.node").data().filter(d => d.n.process_key).map(d => d.n.id).sort()'), ['/listener', '/talker', '/talker_b', '/talker_c']);
  assert.equal(await page.evaluate('d3.selectAll("#graph g.node").filter(d => d.n.id.startsWith("/talker")).selectAll("text.proc").nodes().filter(t => /^(pid|process) /.test(t.textContent)).length'), 0);
  // the frame contains its three nodes and nothing else
  // getBoundingClientRect: the node groups are translated, the frame is not
  const geo = await page.evaluate(`(() => {
    const box = e => { const r = e.getBoundingClientRect(); return [r.left, r.top, r.right, r.bottom]; };
    return {
      f: box(document.querySelector('#graph g.process rect')),
      // the glyphs of the label, not its line box: getBoundingClientRect of SVG text spans the
      // font's ascent and descent, which depend on the font sans-serif resolves to (with a CJK
      // font the line box reaches 1px above the frame although the glyphs are 3px inside)
      label: (t => {
        const [l, top, r] = box(t), cs = getComputedStyle(t), c = document.createElement('canvas').getContext('2d');
        c.font = cs.fontWeight + ' ' + cs.fontSize + ' ' + cs.fontFamily;
        // measureText is in user units, the box in screen pixels: scale by the zoom
        const m = c.measureText(t.textContent), k = t.getScreenCTM().a, base = top + k * m.fontBoundingBoxAscent;
        return [l, base - k * m.actualBoundingBoxAscent, r, base + k * m.actualBoundingBoxDescent];
      })(document.querySelector('#graph g.process text.head')),
      nodes: [...document.querySelectorAll('#graph g.node')].map(g => ({ id: g.__data__.n.id, r: box(g.querySelector('rect')) })),
    };
  })()`);
  const inside = (r, f) => r[0] >= f[0] && r[1] >= f[1] && r[2] <= f[2] && r[3] <= f[3];
  const overlap = (a, b) => a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3];
  for (const n of geo.nodes) {
    assert.equal(inside(n.r, geo.f), n.id.startsWith('/talker'), `${n.id} ${n.r} against ${geo.f}`);
    assert.ok(!overlap(geo.label, n.r), `the label covers ${n.id}`);
  }
  assert.ok(inside(geo.label, geo.f), 'the label is inside the frame');
  // visible in both colour schemes: a stroke that is not the fill and not transparent
  const stroke = () => page.evaluate('getComputedStyle(document.querySelector("#graph g.process rect")).stroke');
  const scheme = value => page.send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value }] });
  await scheme('light');
  const light = await stroke();
  await scheme('dark');
  const dark = await stroke();
  assert.notEqual(light, 'none');
  assert.notEqual(dark, 'none');
  assert.notEqual(dark, light);
}));


// ------------------------------------------------------------------ dense process (#499)
const dense = require('./dense_fixture.js');
const denseDoc = () => { const d = dense.denseDocument(); M.normalizeDocument(d); return d; };
const DENSE_NAMES = new Set(dense.denseNodeNames());
const isInside = e => DENSE_NAMES.has(e.source) && DENSE_NAMES.has(e.target);
/** Open `doc` through the file box, as the diff tests do, and wait for the graph of it. */
const openDoc = (page, doc, until) => page.evaluate(`(async () => {
  const t = new DataTransfer(); t.items.add(new File([JSON.stringify(${JSON.stringify(doc)})], 'x.json'));
  const i = document.getElementById('file'); i.files = t.files; i.dispatchEvent(new Event('change', {bubbles: true}));
  while (!(${until})) await new Promise(r => setTimeout(r, 20));
  return true;
})()`);
const DENSE_READY = 'document.querySelector("#graph g.process text.summary")';
const SUMMARY = 'document.querySelector("#graph g.process text.summary").textContent';
const clickSummary = page => page.evaluate(`(document.querySelector("#graph g.process text.summary").dispatchEvent(new MouseEvent('click', {bubbles: true})), true)`);
const denseIds = async (page, inside) => (await page.evaluate(EDGE_IDS)).filter(id => {
  const [s, t] = id.split('|')[0].split('→');
  return (DENSE_NAMES.has(s) && DENSE_NAMES.has(t)) === inside;
});
const denseInfo = doc => {
  const sc = scene(doc, filter());
  const info = S.denseProcesses(sc.model, S.sceneEdges(sc)).get(dense.PROCESS) || [...S.denseProcesses(sc.model, S.sceneEdges(sc)).values()][0];
  return { sc, info, edges: S.sceneEdges(sc) };
};

test('dense: the inside arrows are summarised, only the arrows leaving the process are drawn', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  const doc = denseDoc();
  const { info, edges } = denseInfo(doc);
  const inside = edges.filter(isInside), outside = edges.filter(e => !isInside(e));
  assert.ok(inside.length > 30 && outside.length > 0, 'the fixture is dense');
  await openDoc(page, doc, DENSE_READY);
  // the arrows to the three other nodes are bundled at the frame (#499): one frame edge each
  const drawn = S.drawnEdges(edges, scene(doc, filter()).model, S.denseProcesses(scene(doc, filter()).model, edges), {});
  assert.equal(drawn.length, outside.length);
  assert.deepEqual(await page.evaluate(EDGE_IDS), drawn.map(e => e.id).sort());
  assert.equal(await page.count('#graph g.node'), 24);
  assert.equal(await page.evaluate(SUMMARY), S.processSummary(info, false));
  assert.match(await page.evaluate(SUMMARY), /arrows inside hidden \(4 warnings\)/);
  assert.equal(await page.evaluate('getComputedStyle(document.querySelector("#graph g.process text.summary")).cursor'), 'pointer');
}));

test('dense: a click on the label shows the inside arrows and says hide, a second click hides them', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  const doc = denseDoc();
  const { info, edges } = denseInfo(doc);
  await openDoc(page, doc, DENSE_READY);
  const summarised = await page.evaluate(EDGE_IDS);
  await clickSummary(page);
  await page.waitFor(`d3.selectAll("#graph g.edge").size() === ${edges.length}`, 'every arrow');
  assert.deepEqual(await page.evaluate(EDGE_IDS), edges.map(e => e.id).sort());
  assert.equal(await page.evaluate(SUMMARY), S.processSummary(info, true));
  assert.match(await page.evaluate(SUMMARY), /hide/);
  // kept over a filter change
  await setChecked(page, '#filter-internal', false);
  assert.equal(await page.count('#graph g.edge'), edges.length);
  await clickSummary(page);
  await page.waitFor(`d3.selectAll("#graph g.edge").size() === ${summarised.length}`, 'the summary again');
  assert.deepEqual(await page.evaluate(EDGE_IDS), summarised);
  assert.equal(await page.evaluate(SUMMARY), S.processSummary(info, false));
}));

test('dense: ?inside=show starts with every inside arrow drawn', opts, () => browser.withPage(url('?src=sample/sample.json&inside=show'), async (page) => {
  const doc = denseDoc();
  const { info, edges } = denseInfo(doc);
  await openDoc(page, doc, DENSE_READY);
  assert.deepEqual(await page.evaluate(EDGE_IDS), edges.map(e => e.id).sort());
  assert.equal(await page.evaluate(SUMMARY), S.processSummary(info, true));
  await clickSummary(page);
  await page.waitFor(`d3.selectAll("#graph g.edge").size() < ${edges.length}`, 'the summary');
  assert.deepEqual(await denseIds(page, true), []);
}));

test('dense: ?inside=show keeps a folded process folded and opens a process that appears later (#506)', opts, () => browser.withPage(url('?src=sample/sample.json&inside=show'), async page => {
  const one = denseDoc();
  const two = dense.denseDocument({ proc: 'dd.01', pid: '73', tag: '_2' });
  const both = JSON.parse(JSON.stringify(one));
  both.topics.push(...two.topics);
  M.normalizeDocument(both);
  await openDoc(page, one, DENSE_READY);
  const processes = await page.count('#graph g.process');
  await clickSummary(page);   // fold the first process
  await page.waitFor(`d3.selectAll("#graph g.edge").size() < ${denseInfo(one).edges.length}`, 'the summary');
  const names = new Set(dense.denseNodeNames().map(n => n + '_2'));
  const insideTwo = id => { const [s, t] = id.split('|')[0].split('\u2192'); return names.has(s) && names.has(t); };
  await openDoc(page, both, `document.querySelectorAll("#graph g.process").length > ${processes}`);
  const ids = await page.evaluate(EDGE_IDS);
  assert.deepEqual(await denseIds(page, true).then(a => a.filter(id => !insideTwo(id))), [], 'the first process stays folded');
  assert.equal(ids.filter(insideTwo).length, 43, 'the second process starts expanded');
  assert.equal(await page.count('#table-tools.kept'), 0, 'folding a process is not a folded table topic');
}));
test('dense: a node of the process floats its inside arrows, the rest is dimmed until it is deselected', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  const doc = denseDoc();
  const { edges } = denseInfo(doc);
  await openDoc(page, doc, DENSE_READY);
  const node = '/node_7';
  const mine = edges.filter(e => isInside(e) && (e.source === node || e.target === node));
  assert.ok(mine.length > 0);
  const base = await page.evaluate(EDGE_IDS);
  const before = await page.render();
  await clickNode(page, node);
  await page.waitForRender(before, 'the node selection');
  assert.deepEqual(await page.evaluate(EDGE_IDS), [...base, ...mine.map(e => e.id)].sort());
  assert.equal(await page.count('#graph .root.dim'), 1);
  assert.deepEqual(await page.evaluate('d3.selectAll("#graph g.edge.focus").data().map(d => d.id).sort()'), mine.map(e => e.id).sort());
  assert.ok(await page.count('#graph g.node.focus') >= 2);
  const before2 = await page.render();
  await page.click('#graph');
  await page.waitForRender(before2, 'the cleared selection');
  assert.deepEqual(await page.evaluate(EDGE_IDS), base);
  assert.equal(await page.count('#graph .root.dim'), 0);
}));

test('dense: a Table row of an inside pair draws its arrow, focused, with the detail pane', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  const doc = denseDoc();
  const { edges } = denseInfo(doc);
  const edge = edges.filter(isInside)[9];
  await openDoc(page, doc, DENSE_READY);
  await openTab(page, 'table');
  await clickDatum(page, '#pairs-body tr', 'd.id', edge.pairs[0].id);
  await openTab(page, 'graph');
  await page.waitFor(`d3.selectAll("#graph g.edge.focus").size() === 1`, 'the focused inside arrow');
  assert.deepEqual(await page.evaluate('d3.selectAll("#graph g.edge.focus").data().map(d => d.id)'), [edge.id]);
  assert.deepEqual(await denseIds(page, true), [edge.id]);
  assert.equal(await page.text('#panel h2'), 'Pair');
}));
test('dense: a Problems row draws the inside arrows of its pairs, selected', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  const doc = denseDoc();
  const { edges } = denseInfo(doc);
  const code = 'shm-ipc-namespace-split';
  const warned = edges.filter(e => isInside(e) && e.pairs.some(vp => vp.pair.problem_codes.includes(code))).map(e => e.id).sort();
  assert.ok(warned.length > 0);
  await openDoc(page, doc, DENSE_READY);
  await openTab(page, 'problems');
  await page.evaluate(`(${problemRow(code)}.click(), true)`);
  await openTab(page, 'graph');
  await page.waitFor(`d3.selectAll("#graph g.edge.selected").size() === ${warned.length}`, 'the selected inside arrows');
  assert.deepEqual(await page.evaluate('d3.selectAll("#graph g.edge.selected").data().map(d => d.id).sort()'), warned);
  assert.deepEqual(await denseIds(page, true), warned);
}));
test('dense: a long name is cut in the middle, with its full name as a title, and stays inside its box', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  await openDoc(page, denseDoc(), DENSE_READY);
  const rows = await page.evaluate(`[...document.querySelectorAll('#graph g.node')].map(g => {
    const t = g.querySelector('text.name').getBoundingClientRect(), r = g.querySelector('rect').getBoundingClientRect();
    const title = g.querySelector('title');
    return { id: g.__data__.n.id, shown: g.querySelector('text.name').textContent, title: title && title.textContent,
      titles: g.querySelectorAll('title').length, inside: t.left >= r.left - 1 && t.right <= r.right + 1 && t.top >= r.top - 1 && t.bottom <= r.bottom + 1 };
  })`);
  const long = dense.denseNodeNames().slice(0, 2);
  for (const r of rows) {
    assert.ok(r.inside, `${r.id} is inside its box`);
    if (long.includes(r.id)) {
      assert.ok(r.shown.includes('…') && r.shown.length < r.id.length, `${r.id} shown as ${r.shown}`);
      assert.equal(r.title, r.id);
      assert.equal(r.titles, 1);
    } else {
      assert.equal(r.shown, r.id);
      assert.equal(r.titles, 0, `${r.id} has no title`);
    }
  }
  // the name ends before the tag of its box begins
  const tagged = await page.evaluate(`[...document.querySelectorAll('#graph g.node')].filter(g => g.querySelector('text.tag').textContent).map(g => {
    const n = g.querySelector('text.name').getBoundingClientRect(), t = g.querySelector('text.tag').getBoundingClientRect();
    return { id: g.__data__.n.id, nameRight: n.right, tagLeft: t.left };
  })`);
  assert.ok(tagged.some(r => r.id === long[0]), 'a long name carries a tag');
  for (const r of tagged) assert.ok(r.nameRight <= r.tagLeft + 1, `${r.id}: name ends at ${r.nameRight}, tag starts at ${r.tagLeft}`);
  assert.notEqual(rows.find(r => r.id === long[0]).shown, rows.find(r => r.id === long[1]).shown, 'the two long names stay apart');
}));

test('dense: the sample and the multi-node process draw as before, with no summary and no title', opts, async () => {
  for (const [src, doc] of [['sample/sample.json', sample], ['test/fixtures/multi_node_process.json', load('../test/fixtures/multi_node_process.json')]]) {
    await browser.withPage(url(`?inside=lines&src=${src}`), async (page) => {
      assert.deepEqual(await page.evaluate(EDGE_IDS), expected(doc, filter()).edges, src);
      assert.equal(await page.count('#graph text.summary'), 0, src);
      assert.equal(await page.count('#graph g.node title'), 0, src);
    });
  }
});

// the arrows between an outside node and a summarised dense process: one frame edge each (#499)
const clockDoc = () => { const d = dense.denseDocument({ clock: true }); M.normalizeDocument(d); return d; };
const FRAME_IDS = 'd3.selectAll("#graph g.edge").data().filter(d => d.frame).map(d => d.id).sort()';
const CLOCK_FRAME = 'd3.selectAll("#graph g.edge").data().find(d => d.frame && d.pairs[0].topic.topic === "/clock")';
test('dense: the arrows from an outside node to the summarised frame are one frame edge, labelled, clickable', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  const doc = clockDoc();
  await openDoc(page, doc, DENSE_READY);
  // /clock (21 arrows) and the three lone arrows
  assert.equal(await page.count('#graph g.edge'), 4);
  assert.equal(await page.evaluate(`d3.selectAll("#graph g.edge").data().filter(d => d.frame).length`), 4);
  assert.equal(await page.evaluate(`${CLOCK_FRAME}.pairs.length`), 21);
  const label = await page.evaluate(`[...document.querySelectorAll('#graph g.edge')].find(g => g.__data__.id === ${CLOCK_FRAME}.id).querySelector('text').textContent`);
  assert.equal(label, '/clock → 21 nodes · SHM');
  // no label and no arrow touches a node box of the frame (1 px of room)
  const hits = await page.evaluate(`(() => {
    const boxes = [...document.querySelectorAll('#graph g.node')].filter(g => ${JSON.stringify([...DENSE_NAMES])}.includes(g.__data__.n.id))
      .map(g => g.querySelector('rect').getBoundingClientRect());
    const out = [];
    for (const g of document.querySelectorAll('#graph g.edge')) {
      const hit = r => boxes.some(b => r.left < b.right + 1 && r.right > b.left - 1 && r.top < b.bottom + 1 && r.bottom > b.top - 1);
      const t = g.querySelector('text').getBoundingClientRect();
      if (hit(t)) out.push(g.__data__.id + ' label');
      const p = g.querySelector('path.main'), m = p.getScreenCTM(), len = p.getTotalLength();
      for (let i = 0; i <= 40; i++) {
        const q = p.getPointAtLength(len * i / 40).matrixTransform(m);
        if (hit({ left: q.x, right: q.x, top: q.y, bottom: q.y })) { out.push(g.__data__.id + ' path'); break; }
      }
    }
    return out;
  })()`);
  assert.deepEqual(hits, []);
  // a click on the frame edge: its pairs in the panel, the bundle selected, the rest dimmed
  const id = await page.evaluate(`${CLOCK_FRAME}.id`);
  await clickEdge(page, id);
  await page.waitFor(`d3.selectAll("#graph g.edge.selected").size() === 1`, 'the selected frame edge');
  assert.equal(await page.count('#graph .root.dim'), 1);
  assert.equal(await page.count('#graph g.node.focus'), 22);
  assert.match(await page.text('#panel h2'), /^\/clock_src → pid 72 \(21 nodes\)$/);
  assert.equal(await page.count('#panel .pair'), 21);
  // the selection survives a redraw
  await setChecked(page, '#filter-internal', false);
  assert.equal(await page.count('#graph g.edge.selected'), 1);
  assert.equal(await page.count('#panel .pair'), 21);
}));
test('dense: a node of the frame draws its own arrow from the bundle, an outside node leaves it bundled', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  await openDoc(page, clockDoc(), DENSE_READY);
  const before = await page.render();
  await clickNode(page, '/node_7');
  await page.waitForRender(before, 'the node selection');
  const ids = await page.evaluate(EDGE_IDS);
  assert.ok(ids.includes('/clock_src→/node_7|SHM|certain'));
  assert.equal(await page.evaluate(`${CLOCK_FRAME}.pairs.length`), 20);
  assert.equal(await page.evaluate(`[...document.querySelectorAll('#graph g.edge')].find(g => g.__data__.id === ${CLOCK_FRAME}.id).querySelector('text').textContent`), '/clock → 20 nodes · SHM');
  const before2 = await page.render();
  await clickNode(page, '/clock_src');
  await page.waitForRender(before2, 'the outside node selection');
  assert.equal(await page.evaluate(`${CLOCK_FRAME}.pairs.length`), 21);
  assert.equal(await page.evaluate(FRAME_IDS).then(a => a.length), 4);
}));
// the labels of a drawn edge never sit on a node box of the dense process, but for the explicitly selected edge (#499)
const LABEL_BOXES = `(() => {
  const dense = new Set(${JSON.stringify(dense.denseNodeNames())});
  const nodes = [...document.querySelectorAll('#graph g.node')].filter(g => dense.has(g.__data__.n.id))
    .map(g => g.querySelector('rect').getBoundingClientRect());
  const out = { quiet: [], overlaps: [], labelled: [] };
  for (const g of document.querySelectorAll('#graph g.edge')) {
    const d = g.__data__, text = g.querySelector('text'), pill = g.querySelector('rect.tpbg');
    const inside = !d.frame && dense.has(d.source) && dense.has(d.target);
    if (d.quiet) out.quiet.push({ id: d.id, inside, text: text.textContent, pill: pill.style.display });
    else out.labelled.push(d.id);
    for (const el of [text, pill]) {
      if (el.style.display === 'none' || !el.getBoundingClientRect().width) continue;
      const r = el.getBoundingClientRect();
      if (nodes.some(b => r.left < b.right - 1 && r.right > b.left + 1 && r.top < b.bottom - 1 && r.bottom > b.top + 1)) { out.overlaps.push(d.id); break; }
    }
  }
  return out;
})()`;
test('dense: the inside arrows of a selected node are lines only, no label sits on a node box', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async page => {
  await openDoc(page, clockDoc(), DENSE_READY);
  const before = await page.render();
  await clickNode(page, '/node_7');
  await page.waitForRender(before, 'the node selection');
  const r = await page.evaluate(LABEL_BOXES);
  assert.ok(r.quiet.length > 0);
  assert.ok(r.quiet.every(q => q.inside && q.text === '' && q.pill === 'none'), JSON.stringify(r.quiet));
  // the arrows to and from outside nodes, and the frame edges, keep their labels
  assert.ok(r.labelled.some(id => id.startsWith('/clock_src→/node_7')));
  assert.ok(r.labelled.some(id => id.startsWith('frame|')));
  assert.deepEqual(r.overlaps, []);
  // an inside arrow selected on its own (Table row) keeps its label
  const edge = await page.evaluate('d3.selectAll("#graph g.edge").data().find(d => d.quiet).id');
  const before2 = await page.render();
  await page.evaluate(`(d3.selectAll("#graph g.edge").filter(d => d.id === ${JSON.stringify(edge)}).node().dispatchEvent(new MouseEvent('click', {bubbles: true})), true)`);
  await page.waitForRender(before2, 'the edge selection');
  const r2 = await page.evaluate(LABEL_BOXES);
  assert.ok(!r2.quiet.some(q => q.id === edge));
  assert.ok(r2.labelled.includes(edge));
}));
test('dense: ?inside=show draws every arrow of the outside node, no frame edge', opts, () => browser.withPage(url('?src=sample/sample.json&inside=show'), async (page) => {
  const doc = clockDoc();
  await openDoc(page, doc, DENSE_READY);
  assert.deepEqual(await page.evaluate(FRAME_IDS), []);
  assert.deepEqual(await page.evaluate(EDGE_IDS), expected(doc, filter()).edges);
}));
// ------------------------------------------------------------------ problems (#256)

const openTab = (page, view) => page.evaluate(`(document.querySelector('.tab[data-view="${view}"]').click(), true)`);
const PROBLEMS = `[...document.querySelectorAll('#problems-body tr')].map(tr => [tr.querySelector('.c-severity').textContent, tr.querySelector('.c-code b').textContent, parseInt(tr.querySelector('.c-pairs').textContent, 10), parseInt(tr.querySelector('.c-topics').textContent, 10)])`;
const doctorDoc = name => JSON.parse(fs.readFileSync(path.join(__dirname, 'fixtures', 'doctor', name), 'utf8'));
const doctorRows = name => doctorDoc(name).problems
  .map(p => [p.severity, p.code, p.pairs, p.topics.length]);
const problemRow = code => `[...document.querySelectorAll('#problems-body tr')].find(tr => tr.dataset.code === ${JSON.stringify(code)})`;
const SELECTED_PAIRS = `d3.selectAll('#pairs-body tr.selected').data().map(d => d.id).sort()`;
const dropDocument = (page, doc) => page.evaluate(`(() => {
  const dt = new DataTransfer();
  dt.items.add(new File([${JSON.stringify(JSON.stringify(doc))}], 'dropped.json', {type: 'application/json'}));
  document.dispatchEvent(new DragEvent('drop', {bubbles: true, cancelable: true, dataTransfer: dt}));
  return true;
})()`);

const styleOf = (sel, prop) => `getComputedStyle(document.querySelector(${JSON.stringify(sel)})).getPropertyValue(${JSON.stringify(prop)})`;
const rootVar = name => `(() => { const e = document.createElement('i'); e.style.color = 'var(${name})'; document.body.append(e); const c = getComputedStyle(e).color; e.remove(); return c; })()`;

test('problems: the pill is red with the errors, E · W, and the header says the same (#563)', opts, () => browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
  assert.equal(await page.evaluate("document.querySelector('#problems-tab .count').className"), 'count error');
  assert.equal(await page.text('#problems-tab .count'), '1');
  assert.equal(await page.evaluate(styleOf('#problems-tab .count', 'background-color')), await page.evaluate(rootVar('--warn')));
  assert.equal(await page.evaluate(styleOf('#problems-tab .count', 'color')), await page.evaluate(rootVar('--on-accent')));
  assert.match(await page.evaluate("document.getElementById('problems-tab').title"), /1 error/);
  // one error and two warnings
  const doc = load('shm_split.json');
  doc.reason_code_severities['shm-not-visible'] = 'warning';
  doc.reason_code_severities['same-host-guid'] = 'warning';
  const before = await page.render();
  await dropDocument(page, doc);
  await page.waitForRender(before, 'the dropped document');
  assert.equal(await page.text('#problems-tab .count'), '1 · 2');
  assert.equal(await page.evaluate("document.getElementById('problems-tab').getAttribute('aria-label')"), 'Problems (1 error, 2 warnings)');
  assert.match(await page.evaluate("document.getElementById('problems-tab').title"), /1 error, 2 warnings/);
  assert.equal(await page.text('#problems-summary'), '1 error · 2 warnings');
  assert.equal(await page.evaluate(shown('#problems-summary')), true);
  await openTab(page, 'table');
  assert.equal(await page.evaluate(shown('#problems-summary')), true);
  await page.click('#problems-summary');
  assert.equal(await page.evaluate('document.querySelector("#problems-tab").classList.contains("active")'), true);
  assert.equal(await page.evaluate(shown('#problems-view')), true);
  assert.equal(await page.evaluate(shown('#problems-summary')), false, 'hidden on the Problems view');
}));

test('problems: a document with only warnings has the amber pill (#563)', opts, () => browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
  const doc = load('shm_split.json');
  doc.reason_code_severities['shm-ipc-namespace-split'] = 'warning';
  const before = await page.render();
  await dropDocument(page, doc);
  await page.waitForRender(before, 'the dropped document');
  assert.equal(await page.evaluate("document.querySelector('#problems-tab .count').className"), 'count warning');
  assert.equal(await page.text('#problems-tab .count'), '1');
  assert.equal(await page.evaluate(styleOf('#problems-tab .count', 'background-color')), await page.evaluate(rootVar('--lvl-warning')));
  assert.equal(await page.evaluate(styleOf('#problems-tab .count', 'color')), await page.evaluate(rootVar('--panel')));
  assert.equal(await page.text('#problems-summary'), '1 warning');
}));

test('problems: no summary for a document without severities, and the browser is on reduced motion (#563)', opts, () => browser.withPage(url('?src=sample/services.json'), async (page) => {
  assert.equal(await page.evaluate(shown('#problems-summary')), false);
  assert.equal(await page.evaluate("document.getElementById('problems-tab').getAttribute('aria-label')"), 'Problems');
  assert.equal(await page.evaluate("matchMedia('(prefers-reduced-motion: reduce)').matches"), true);
}));

/** Add `cls` to the first `host` and read the animation of the first `sel` under it (the host itself when sel is empty). */
const animationOf = (host, cls, sel = '') => `(() => { const h = document.querySelector(${JSON.stringify(host)}); h.classList.add(...${JSON.stringify(cls)}); return getComputedStyle(${sel ? `h.querySelector(${JSON.stringify(sel)})` : 'h'}).animationName; })()`;

test('motion: on reduced motion a fresh row, edge and pill do not animate and an arrow does not transition (#563)', opts, () => browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
  await page.evaluate("(document.querySelector('.tab[data-view=\"table\"]').click(), true)");
  assert.equal(await page.evaluate(animationOf('#pairs-body tr', ['fresh'], 'td')), 'none');
  assert.equal(await page.evaluate(animationOf('g.edge', ['fresh'], 'path.halo')), 'none');
  assert.equal(await page.evaluate(animationOf('#problems-tab .count', ['flash'])), 'none');
  assert.equal(await page.evaluate("getComputedStyle(document.querySelector('g.edge path.main')).transitionDuration"), '0s');
}));

test('motion: with no preference a fresh element animates once and an arrow fades, and a comparison marks nothing fresh (#563)', opts, () => browser.withPage(url('?src=sample/shm_split.json&diff=sample/shm_split.json'), async (page) => {
  await page.send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-reduced-motion', value: 'no-preference' }] });
  assert.equal(await page.evaluate("matchMedia('(prefers-reduced-motion: reduce)').matches"), false);
  assert.equal(await page.evaluate("document.querySelectorAll('.fresh, .flash').length"), 0, 'only a live frame is fresh');
  await page.evaluate("(document.querySelector('.tab[data-view=\"table\"]').click(), true)");
  assert.notEqual(await page.evaluate(animationOf('#pairs-body tr', ['fresh'], 'td')), 'none');
  assert.notEqual(await page.evaluate(animationOf('g.edge', ['fresh'], 'path.halo')), 'none');
  assert.notEqual(await page.evaluate(animationOf('#problems-tab .count', ['flash'])), 'none');
  const dur = parseFloat(await page.evaluate("getComputedStyle(document.querySelector('g.edge path.main')).transitionDuration"));
  assert.ok(dur >= 0.1 && dur <= 0.15, `transition ${dur}s`);
}));

test('problems: the rows of doctor --all, severities behind their checkboxes', opts, () => browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
  const golden = doctorRows('shm_split.json');
  const serious = golden.filter(r => r[0] !== 'info');
  assert.ok(serious.length > 0 && serious.length < golden.length);
  await setChecked(page, '#filter-internal', false);
  assert.equal(serious.length, 1);
  assert.equal(await page.text('#problems-tab .count'), '1');
  assert.equal(await page.evaluate("document.getElementById('problems-tab').getAttribute('aria-label')"), 'Problems (1 error)');
  assert.equal(await page.evaluate(hidden('problems-tools')), true);
  await openTab(page, 'problems');
  assert.deepEqual(await page.evaluate(PROBLEMS), serious, 'info is off');
  await setChecked(page, '#problems-tools [data-level=info]', true);
  assert.deepEqual(await page.evaluate(PROBLEMS), golden);
  assert.deepEqual(await page.evaluate(`[...document.querySelectorAll('#problems-body .c-remedy')].map(td => td.textContent)`),
    doctorDoc('shm_split.json').problems.map(p => p.remedy || ''), 'a code without a remedy has none');
  assert.match(await page.text('#problems-note'), /^5 of 5 pairs in view\. The counts are those of transport_viz doctor --all/);
  // a filter changes the counts, and the note no longer claims doctor's
  await setChecked(page, '#filter-internal', true);
  assert.match(await page.text('#problems-note'), /^1 of 5 pairs in view\. The counts cover the view;/);
  await setChecked(page, '#problems-tools [data-level=error]', false);
  await setChecked(page, '#problems-tools [data-level=info]', false);
  assert.equal(await page.count('#problems-body tr'), 0);
  assert.match(await page.text('#problems-empty'), /codes not shown/);
  assert.equal(await page.text('#problems-tab .count'), '1', 'the count is of the view, not of the checkboxes');
}));

test('problems: a row selects its pairs in the graph and the table, and lists them', opts, () => browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
  const doc = load('shm_split.json');
  const code = 'shm-ipc-namespace-split';
  const ids = M.buildModel(doc).pairs.filter(vp => vp.pair.problem_codes.includes(code)).map(vp => vp.id).sort();
  await setChecked(page, '#filter-internal', false);
  await openTab(page, 'problems');
  await page.evaluate(`(${problemRow(code)}.click(), true)`);
  assert.equal(await page.evaluate(`${problemRow(code)}.getAttribute('aria-selected')`), 'true');
  assert.equal(await page.text('#panel h2'), code);
  assert.ok((await page.text('#panel')).includes(doc.reason_code_remedies[code]));
  assert.equal(await page.count('#panel .problem-pair'), ids.length);
  await openTab(page, 'table');
  assert.deepEqual(await page.evaluate(SELECTED_PAIRS), ids);
  await openTab(page, 'graph');
  const edges = S.sceneEdges(scene(doc, filter({ hideInternal: false }))).filter(e => e.pairs.some(vp => ids.includes(vp.id))).map(e => e.id).sort();
  assert.deepEqual(await page.evaluate(`d3.selectAll('#graph g.edge.selected').data().map(d => d.id).sort()`), edges);
  // the filters narrow the selection with the view
  await setChecked(page, '#filter-internal', true);
  assert.equal(await page.count('#panel .problem-pair'), 1);
  await page.evaluate(`(document.querySelector('#panel .problem-pair').click(), true)`);
  assert.equal(await page.text('#panel h2'), 'Pair');
  await openTab(page, 'problems');
  assert.equal(await page.count('#problems-body tr.selected'), 0);
}));

test('problems: the keyboard moves between the rows and selects; the environment selects nothing', opts, () => browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
  await openTab(page, 'problems');
  await setChecked(page, '#problems-tools [data-level=info]', true);
  const key = k => page.evaluate(`(document.activeElement.dispatchEvent(new KeyboardEvent('keydown', {key: ${JSON.stringify(k)}, bubbles: true, cancelable: true})), document.activeElement.dataset.code)`);
  const codes = (await page.evaluate(PROBLEMS)).map(r => r[1]);
  await page.evaluate(`(document.querySelector('#problems-body tr').focus(), true)`);
  assert.equal(await key('ArrowUp'), codes[0]);
  assert.equal(await key('ArrowDown'), codes[1]);
  await key(' ');
  assert.equal(await page.text('#panel h2'), codes[1]);
  await key('ArrowUp');
  await key('Enter');
  assert.equal(await page.text('#panel h2'), codes[0]);
  const env = 'shm-not-visible';
  assert.equal(await page.evaluate(`${problemRow(env)}.getAttribute('aria-disabled')`), 'true');
  await page.evaluate(`(${problemRow(env)}.click(), true)`);
  assert.equal(await page.text('#panel h2'), codes[0], 'the selection stays');
}));

test('problems: a document without severities says so and counts nothing as a severity', opts, () => browser.withPage(url('?src=sample/services.json'), async (page) => {
  assert.equal(await page.text('#problems-tab'), 'Problems');
  assert.equal(await page.count('#problems-tab .count'), 0);
  await openTab(page, 'problems');
  assert.match(await page.text('#problems-note'), /written before severities/);
  const rows = await page.evaluate(PROBLEMS);
  assert.ok(rows.length > 0 && rows.every(r => r[0] === 'warning' || r[0] === 'reason'), JSON.stringify(rows));
  assert.equal(await page.count('#problems-tools [data-level=error]'), 0);
}));

test('problems: a document without severities lists its warnings only until the reasons are ticked (#566)', opts, () => browser.withPage(url('?src=sample/services.json'), async (page) => {
  await openTab(page, 'problems');
  const codes = () => page.evaluate(`[...document.querySelectorAll('#problems-body tr')].map(tr => tr.dataset.code)`);
  assert.ok(!(await codes()).includes('both-shm-locators'));
  assert.equal(await page.evaluate(`document.querySelector('#problems-tools [data-level=reason]').checked`), false);
  assert.match(await page.text('#problems-note'), /Reasons are hidden; tick "reason"/);
  await setChecked(page, '#problems-tools [data-level=reason]', true);
  assert.ok((await codes()).includes('both-shm-locators'));
  const note = await page.text('#problems-note');
  assert.doesNotMatch(note, /Reasons are hidden/);
  assert.match(note, /written before severities/);
  assert.doesNotMatch(note, /The counts (cover the view|are those of)/);   // a legacy note keeps out the counts sentence
}));

test('problems: diff_before.json lists no both-shm-locators until the reasons are ticked (#566)', opts, () => browser.withPage(url('?src=sample/diff_before.json'), async (page) => {
  await openTab(page, 'problems');
  const codes = () => page.evaluate(`[...document.querySelectorAll('#problems-body tr')].map(tr => tr.dataset.code)`);
  assert.ok(!(await codes()).includes('both-shm-locators'));
  await setChecked(page, '#problems-tools [data-level=reason]', true);
  assert.ok((await codes()).includes('both-shm-locators'));
}));

test('problems: junction.json, without severities, still lists its warnings by default (#566)', opts, () => browser.withPage(url('?src=sample/junction.json'), async (page) => {
  await openTab(page, 'problems');
  const codes = await page.evaluate(`[...document.querySelectorAll('#problems-body tr')].map(tr => tr.dataset.code)`);
  assert.ok(codes.includes('rtps-packets-lost'), codes.join());
}));

test('problems: a document with severities keeps its listing (#566)', opts, () => browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
  await openTab(page, 'problems');
  assert.ok((await page.count('#problems-body tr')) > 0);
  assert.equal(await page.count('#problems-tools [data-level=reason]'), 0);
  assert.doesNotMatch(await page.text('#problems-note'), /Reasons are hidden/);
}));

test('problems: the comparison marks codes that appeared and went away; a diff file counts its changed pairs', opts, () => browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
  const before = load('shm_split.json');
  const after = structuredClone(before);
  const gone = 'shm-ipc-namespace-split';
  for (const t of after.topics) for (const p of t.pairs) p.problem_codes = p.problem_codes.map(c => (c === gone ? 'rmw-vendor-mix' : c));
  after.reason_code_severities['rmw-vendor-mix'] = 'warning';
  await page.evaluate(`(() => {
    const dt = new DataTransfer();
    dt.items.add(new File([${JSON.stringify(JSON.stringify(after))}], 'after.json'));
    const input = document.getElementById('file-diff');
    input.files = dt.files;
    input.dispatchEvent(new Event('change', {bubbles: true}));
    return true;
  })()`);
  await openTab(page, 'problems');
  await page.waitFor(`document.querySelector('#problems-body tr.removed') !== null`, 'the row of the code that went away');
  assert.equal(await page.evaluate(`${problemRow(gone)}.querySelector('.c-mark').textContent`), '-');
  assert.equal(await page.evaluate(`${problemRow('rmw-vendor-mix')}.querySelector('.c-mark').textContent`), '+');
  await page.evaluate(`(${problemRow(gone)}.click(), true)`);
  assert.equal(await page.count('#problems-body tr.selected'), 0);

  // diff.json: its `changes` name the pairs, no before document is at hand
  const diff = load('diff.json');
  const r = M.problemsOf(diff, M.buildModel(diff).pairs, null);
  const added = new Set(diff.changes.added_pairs.map(M.keyId));
  const changed = new Set(diff.changes.changed_pairs.map(M.keyId));
  const count = (p, set) => M.buildModel(diff).pairs.filter(vp => p.ids.has(vp.id) && set.has(M.keyId(M.pairKey(vp.topic, vp.pair)))).length;
  await dropDocument(page, diff);
  await setChecked(page, '#problems-tools [data-level=info]', true);
  await setChecked(page, '#filter-internal', false);
  const cells = await page.evaluate(`Object.fromEntries([...document.querySelectorAll('#problems-body tr')].map(tr => [tr.dataset.code, tr.querySelector('.c-pairs').textContent]))`);
  let seen = 0;
  for (const p of r.problems) {
    const a = count(p, added);
    const c = count(p, changed);
    seen += a + c;
    assert.equal(cells[p.code], `${p.pairs}${a ? ` +${a}` : ''}${c ? ` ~${c}` : ''}`, p.code);
  }
  assert.ok(seen > 0, 'the sample has changed pairs');
  assert.equal(await page.count('#problems-body tr.removed'), 0);
}));

test('problems: the strings of a document are text', opts, () => browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
  const evil = '<img src=x onerror="window.pwned=1">';
  const doc = load('shm_split.json');
  doc.reason_code_severities[evil] = evil;
  doc.reason_code_descriptions[evil] = evil;
  doc.reason_code_remedies[evil] = evil;
  for (const t of doc.topics) {
    t.topic += evil;
    for (const p of t.pairs) { p.problem_codes.push(evil); p.writer_host = evil; }
  }
  doc.shm.warnings.push('"><script>window.pwned=1</script>');
  await openTab(page, 'problems');
  await dropDocument(page, doc);
  await page.waitFor(`!!${problemRow(evil)}`, 'the row of the hostile code');
  await page.evaluate(`(${problemRow(evil)}.click(), true)`);
  assert.equal(await page.text('#panel h2'), evil);
  assert.equal(await page.count('#problems-view img, #problems-view script, #panel img, #problems-tools img'), 0);
  assert.equal(await page.evaluate('window.pwned === undefined'), true);
}));

// ------------------------------------------------------------------ IPC namespaces and processes (#254)

const ZONES = 'd3.selectAll("#graph g.zone").data().map(d => [d.ipc, d.nodes.map(n => n.id)])';
// a process of several nodes has a frame with its label; one of a single node has it as the second line of the node
const PROCESSES = '[...d3.selectAll("#graph g.process text").nodes(), ...d3.selectAll("#graph g.node text.proc").nodes()].map(t => t.textContent).filter(t => /^(pid|process) /.test(t)).sort()';
const legendOf = page => page.evaluate('[...document.querySelectorAll("#legend .item")].map(i => i.textContent)');

test('boxes: the sample has a frame of the tool\'s namespace, its processes, and their legend and rows', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  assert.deepEqual(await page.evaluate(ZONES), S.layout(scene(sample, filter()).model).zoneBoxes.map(z => [z.ipc, z.nodes.map(n => n.id)]));
  assert.equal(await page.count('#graph g.zone rect'), 1);
  assert.deepEqual(await page.evaluate(PROCESSES), ['pid 198', 'pid 199', 'pid 200', 'pid 201', 'pid 202']);
  assert.equal(await page.count('#graph g.process'), 0, 'a process of one node has no frame');
  assert.equal(await page.evaluate('d3.selectAll("#graph g.node text.proc").nodes().filter(t => /^pid /.test(t.textContent)).length'), 5, 'its node has the pid');
  assert.ok((await legendOf(page)).includes("the tool's IPC namespace"));
  assert.ok(!(await legendOf(page)).includes('process'), 'no frame is drawn, so the legend does not name one');
  await clickNode(page, '/talker');
  assert.match(await page.text('#panel'), /IPC namespace\s*the tool's/);
  await clickNode(page, '/listener_udp');
  assert.match(await page.text('#panel'), /IPC namespace\s*not known/);
  // a filter takes the boxes of the nodes it hides with it
  await typeFilter(page, 'filter-node', 'listener_udp$');
  assert.deepEqual(await page.evaluate(PROCESSES), ['pid 200', 'pid 201']);
  // boxes stay below the arrows and nodes
  assert.deepEqual(await page.evaluate('[...document.querySelector("#graph g.root").children].slice(0, 2).map(g => g.getAttribute("class"))'), ['hosts', 'boxes']);
}));

test('boxes: no frame around nodes whose namespaces are not the tool\'s, the split on the arrow', opts, () => browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
  assert.deepEqual(await page.evaluate(ZONES), [['other', ['/listener', '/talker']]]);
  assert.equal(await page.count('#graph g.zone rect'), 0);
  assert.deepEqual(await page.evaluate(PROCESSES), ['process 1a.00.45.a5', 'process 1a.00.ad.24']);
  assert.deepEqual(await page.evaluate('[...document.querySelectorAll("#graph g.edge text")].map(t => t.textContent)'), ['/chatter · NONE · ✕ IPC split']);
  assert.ok(!(await legendOf(page)).includes("the tool's IPC namespace"));
}));

test('boxes: pairs split at the frame are marked there and lead to their problem', opts, () => browser.withPage(url('?src=sample/shm_split.json'), async (page) => {
  const doc = load('shm_split.json');
  const prefix = doc.topics.find(t => t.topic === '/chatter').writers[0].participant_guid_prefix;
  doc.participants.find(p => p.guid_prefix === prefix).shm_visibility = 'visible';
  const splits = 'd3.selectAll("#graph g.zone.tool text.split").nodes().map(t => t.textContent)';
  await dropDocument(page, doc);
  await page.waitFor(`${splits}.length === 1`, 'the dropped document');
  assert.deepEqual(await page.evaluate(splits), ['✕ 1 pair split here']);
  await clickDatum(page, '#graph g.zone text.split', 'd.ipc', 'tool');
  assert.equal(await page.text('#panel h2'), 'shm-ipc-namespace-split');
  assert.equal(await page.count('#graph g.edge.selected'), 1);
}));

test('drop: dropping a file shows the overlay and loads the document', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  assert.equal(await page.evaluate(`(() => {
    document.dispatchEvent(new DragEvent('dragenter', {bubbles: true}));
    return document.getElementById('drop-overlay').hidden;
  })()`), false, 'the overlay appears while dragging');

  await page.evaluate(`(async () => {
    const text = await fetch('sample/shm_split.json').then(r => r.text());
    const data = new DataTransfer();
    data.items.add(new File([text], 'shm_split.json', {type: 'application/json'}));
    document.dispatchEvent(new DragEvent('drop', {bubbles: true, dataTransfer: data}));
    return true;
  })()`);
  await page.waitFor('document.title.endsWith("shm_split.json")', 'the dropped document to load');
  assert.equal(await page.evaluate('document.getElementById("drop-overlay").hidden'), true);
  assert.deepEqual(await page.evaluate(NODE_IDS), expected(load('shm_split.json'), filter()).nodes);
  const chips = await page.evaluate('[...document.querySelectorAll("#meta .stat")].map(e => e.textContent)');
  assert.ok(chips.includes('1 of 3 topics') && chips.includes('1 of 5 pairs'), chips.join(' | '));
}));

const loadError = page => page.waitFor('!document.getElementById("load-error").hidden', 'the load error');

test('loading: a ?src that does not exist says the HTTP status in the main area (#566)', opts, () => browser.withPage(url('?src=sample/nope.json'), async (page) => {
  page.allow(/Failed to load resource/);   // the browser's own 404 line
  await loadError(page);
  const text = await page.text('#load-error');
  assert.match(text, /Failed to load sample\/nope\.json: the server answered 404/);
  assert.doesNotMatch(text, /file:\/\/|Open JSON/);
  assert.equal(await page.evaluate('getComputedStyle(document.getElementById("load-error")).display !== "none"'), true);
  assert.equal(await page.evaluate('document.body.classList.contains("empty")'), true);   // Open… and Load sample stay at hand
}));

test('loading: a ?src that is not JSON says so, not that fetch failed (#566)', opts, () => browser.withPage(url('?src=test/fixtures/not_json.json'), async (page) => {
  await loadError(page);
  const text = await page.text('#load-error');
  assert.match(text, /not_json\.json: it is not valid JSON/);
  assert.doesNotMatch(text, /file:\/\/|404/);
}));

test('loading: no ?src, ?sample or ?live opens an empty state, not the sample (#566)', opts, () => browser.withPage(url(''), async (page) => {
  assert.equal(await page.evaluate('document.body.classList.contains("empty")'), true);
  assert.equal(await page.evaluate('getComputedStyle(document.getElementById("empty")).display !== "none"'), true);
  assert.equal(await page.evaluate('getComputedStyle(document.querySelector("main")).display'), 'none');
  assert.equal(await page.count('#graph g.edge'), 0);
  assert.equal(await page.evaluate('document.getElementById("load-error").hidden'), true);
  assert.equal(await page.evaluate('document.querySelector("#empty label.btn").textContent.trim()'), 'Open…');
  const before = await page.render();
  await page.click('#load-sample-empty');
  await page.waitForRender(before, 'the sample');
  assert.equal(await page.evaluate('document.body.classList.contains("empty")'), false);
  assert.deepEqual(await page.evaluate(EDGE_IDS), expected(sample, filter()).edges);
  assert.equal(await page.text('#meta .stat.sample'), 'SAMPLE');
}));

test('loading: ?sample=1 shows the sample with a SAMPLE chip that another document removes (#566)', opts, () => browser.withPage(url('?sample=1'), async (page) => {
  assert.equal(await page.evaluate('document.body.classList.contains("empty")'), false);
  assert.deepEqual(await page.evaluate(EDGE_IDS), expected(sample, filter()).edges);
  assert.equal(await page.evaluate('document.querySelector("#meta").firstElementChild.textContent'), 'SAMPLE');
  await page.goto(url('?src=sample/sample.json'));   // a document of its own is no sample
  await page.waitFor('document.querySelectorAll("#graph g.edge").length > 0', 'the graph');
  assert.equal(await page.count('#meta .stat.sample'), 0);
}));

test('loading: after an error, Load sample or another ?src hides the error and leaves the empty state (#566)', opts, () => browser.withPage(url('?src=test/fixtures/not_json.json'), async (page) => {
  await loadError(page);
  assert.equal(await page.evaluate('document.body.classList.contains("empty")'), true);
  const before = await page.render();
  await page.click('#load-sample-empty');
  await page.waitForRender(before, 'the sample');
  assert.equal(await page.evaluate('document.getElementById("load-error").hidden'), true);
  assert.equal(await page.evaluate('document.body.classList.contains("empty")'), false);
  await page.goto(url('?src=sample/nope.json'));
  page.allow(/Failed to load resource/);
  await loadError(page);
  await page.goto(url('?src=sample/sample.json'));
  await page.waitFor('document.querySelectorAll("#graph g.edge").length > 0', 'the graph');
  assert.equal(await page.evaluate('document.getElementById("load-error").hidden'), true);
  assert.equal(await page.evaluate('document.body.classList.contains("empty")'), false);
}));

test('loading: a ?src JSON that is not a document is an error in the main area, not an alert (#566)', opts, () => browser.withPage(url('?src=test/fixtures/decision_rules.json'), async (page) => {
  await loadError(page);
  const text = await page.text('#load-error');
  assert.match(text, /Failed to load test\/fixtures\/decision_rules\.json: Not a transport_viz --json document/);
  assert.equal((text.match(/decision_rules\.json/g) || []).length, 1);
  assert.equal(await page.evaluate('document.body.classList.contains("empty")'), true);
}));

test('loading: a diff whose before is not a document names the cause, not the network (#566)', opts, () => browser.withPage(url('?src=test/fixtures/decision_rules.json&diff=sample/sample.json'), async (page) => {
  await loadError(page);
  const text = await page.text('#load-error');
  assert.match(text, /the before document is not a transport_viz --json document/);
  assert.doesNotMatch(text, /request did not complete|CORS/);
}));

test('loading: a file that is not a document leaves the sample and its chip alone (#566)', opts, () => browser.withPage(url('?sample=1'), async (page) => {
  await page.waitFor('document.querySelectorAll("#graph g.edge").length > 0', 'the graph');
  await page.evaluate(`(() => {
    window.__alerts = [];
    window.alert = (m) => window.__alerts.push(String(m));
    const dt = new DataTransfer();
    dt.items.add(new File(['{"a": 1}'], 'other.json', { type: 'application/json' }));
    document.dispatchEvent(new DragEvent('drop', { dataTransfer: dt, cancelable: true }));
  })()`);
  // the file reached the loader and was turned down, once
  await page.waitFor('window.__alerts.length > 0', 'the rejection');
  assert.equal(await page.evaluate('window.__alerts.length'), 1);
  await page.click('#width-bytes');   // any re-render
  assert.equal(await page.text('#meta .stat.sample'), 'SAMPLE');
}));

test('loading: from file:// a failed ?src names file://, over HTTP it does not (#566)', opts, () => browser.withPage(
  `${require('node:url').pathToFileURL(path.join(__dirname, '..', 'index.html'))}?src=sample/sample.json&view=detailed`, async (page) => {
    page.allow(/Failed to load resource|Fetch API cannot load|Not allowed to load/);
    await loadError(page);
    assert.match(await page.text('#load-error'), /file:\/\/ page/);
  }));


// ------------------------------------------------------------------ replay (#82)

// the shipped recording (scripts/integration_test.sh record_flip), read the way replay.js reads it
const R = require('../replay.js');
const recordingFile = path.join(__dirname, '..', 'sample', 'recording.jsonl');
const recording = (() => {
  if (!fs.existsSync(recordingFile)) return null;
  const split = R.lineSplitter();
  const rec = R.createRecording('node');
  const docs = [];
  const bytes = new Uint8Array(fs.readFileSync(recordingFile));
  for (const l of [...split.push(bytes, 0), ...split.finish()]) {
    const doc = R.parseFrame(new TextDecoder().decode(l.bytes));
    if (doc) { R.addFrame(rec, doc, l.start, l.end); docs.push(doc); }
  }
  return { rec, docs };
})();
const replayOpts = skip ? { skip } : recording ? {} : { skip: 'web/sample/recording.jsonl not captured' };
const REC = 'sample/recording.jsonl';
const TL_LABEL = 'document.getElementById("tl-label").textContent';
/** Wait until the timeline says frame i (0-based) of the recording is on screen. */
const atFrame = (page, i) => page.waitFor(
  `document.title.endsWith(${JSON.stringify(` #${i + 1}`)}) && ${TL_LABEL}.includes(${JSON.stringify(`${i + 1} / ${recording.rec.frames}`)})`,
  `frame ${i + 1}`);
const chatterTransport = doc => doc.topics.find(t => t.topic === '/chatter').pairs.map(p => p.transport).join();

test('replay: a recording opens on its first frame with the timeline and a tick per change', replayOpts, () => browser.withPage(url(`?src=${REC}`), async (page) => {
  const { rec } = recording;
  await atFrame(page, 0);
  await page.waitFor('!document.getElementById("tl-status").textContent.includes("loading")', 'the whole recording');
  assert.equal(await page.evaluate(hidden('timeline')), false);
  assert.equal(await page.evaluate('document.getElementById("tl-slider").max'), String(rec.frames - 1));
  assert.equal(await page.count('#tl-ticks line'), rec.changed.filter(Boolean).length);
  assert.ok(await page.count('#tl-ticks line') > 0, 'the flip must show as a change');
  assert.match(await page.text('#tl-label'), new RegExp(`^${rec.observedAt[0]} · 1 / ${rec.frames}$`));
  assert.equal(await page.evaluate('document.getElementById("tl-prev").disabled'), true);
}));

test('replay: next, previous, the arrow keys and "change" move the frame and ?frame=', replayOpts, () => browser.withPage(url(`?src=${REC}`), async (page) => {
  const { rec, docs } = recording;
  await atFrame(page, 0);
  await page.click('#tl-next');
  await atFrame(page, 1);
  assert.match(await page.evaluate('location.search'), /[?&]frame=2(&|$)/);
  await page.evaluate('document.body.dispatchEvent(new KeyboardEvent("keydown", {key: "ArrowRight", bubbles: true})), true');
  await atFrame(page, 2);
  await page.evaluate('document.body.dispatchEvent(new KeyboardEvent("keydown", {key: "ArrowLeft", bubbles: true})), true');
  await atFrame(page, 1);
  await page.click('#tl-prev');
  await atFrame(page, 0);

  const k = R.nextChange(rec, 0, 1);
  await page.click('#tl-next-change');
  await atFrame(page, k);
  // the frame's own changes, nothing held over from the frames before
  assert.equal(await page.evaluate(hidden('changes-group')), false);
  assert.equal(await page.text('#changes-summary'), M.changesSummary(docs[k].changes));
  // the frame right after a change: its (empty) changes, no mark held over as in live mode
  const plain = rec.changed.findIndex((c, i) => i > k && !c);
  await page.evaluate(`(() => { const s = document.getElementById('tl-slider'); s.value = '${plain}'; s.dispatchEvent(new Event('change')); return true; })()`);
  await atFrame(page, plain);
  assert.equal(await page.text('#changes-summary'), M.changesSummary(docs[plain].changes));
  assert.equal(await page.count('#graph g.edge.added, #graph g.edge.changed, #graph g.edge.removed'), 0);
}));

test('replay: ?frame= opens that frame, one past the end the last', replayOpts, () => browser.withPage(url(`?src=${REC}&frame=4`), async (page) => {
  await atFrame(page, 3);
  const n = recording.rec.frames;
  await page.goto(url(`?src=${REC}&frame=${n + 5}`));
  await atFrame(page, n - 1);
}));

test('replay: a selected pair keeps its card and charts from frame to frame; a click on a chart jumps', replayOpts, () => browser.withPage(url(`?src=${REC}`), async (page) => {
  const { rec, docs } = recording;
  await page.waitFor('!document.getElementById("tl-status").textContent.includes("loading")', 'the whole recording');
  // a frame with the /chatter pair
  const first = docs.findIndex(d => chatterTransport(d));
  await page.evaluate(`(() => { const s = document.getElementById('tl-slider'); s.value = '${first}'; s.dispatchEvent(new Event('change')); return true; })()`);
  await atFrame(page, first);
  let mark = await page.render();
  await page.click('.tab[data-view="table"]');
  await page.waitForRender(mark, 'the table tab');
  mark = await page.render();
  await page.click('#pairs-body tr:not(.topic)');
  await page.waitForRender(mark, 'the pair panel');
  assert.equal(await page.count('#panel .replay-charts'), 1);
  assert.ok(await page.count('#panel .replay-charts rect') >= 2, 'the strip shows SHM and UDPv4 runs');
  assert.ok(await page.count('#panel .replay-charts path') >= 1, 'a --stats recording has a line chart');

  // the flip: the next frame with another transport still shows the same pair
  const other = docs.findIndex((d, i) => i > first && chatterTransport(d) && chatterTransport(d) !== chatterTransport(docs[first]));
  await page.evaluate(`(() => { const s = document.getElementById('tl-slider'); s.value = '${other}'; s.dispatchEvent(new Event('change')); return true; })()`);
  await atFrame(page, other);
  assert.equal(await page.text('#panel h2'), 'Pair');
  assert.match(await page.text('#panel .pair.selected'), new RegExp(chatterTransport(docs[other])));

  // a click at the right end of the strip shows the last frame
  await page.evaluate(`(() => {
    const svg = document.querySelector('#panel .replay-charts svg');
    const r = svg.getBoundingClientRect();
    svg.dispatchEvent(new MouseEvent('click', {bubbles: true, clientX: r.right - 1, clientY: r.top + 2}));
    return true;
  })()`);
  await atFrame(page, rec.frames - 1);
}));

test('replay: Compare with… leaves replay and compares the shown frame with the file', replayOpts, () => browser.withPage(url(`?src=${REC}`), async (page) => {
  await atFrame(page, 0);
  await page.click('#tl-next');
  await atFrame(page, 1);
  await page.evaluate(`(async () => {
    const text = await fetch('sample/sample.json').then(r => r.text());
    const data = new DataTransfer();
    data.items.add(new File([text], 'sample.json', {type: 'application/json'}));
    const input = document.getElementById('file-diff');
    input.files = data.files;
    input.dispatchEvent(new Event('change'));
    return true;
  })()`);
  await page.waitFor('document.title.endsWith("#2 vs sample.json")', 'the comparison');
  assert.equal(await page.evaluate(hidden('timeline')), true);
  assert.equal(await page.evaluate(hidden('diff-key-label')), false, 'a before document: the key selector');
  assert.equal(await page.count('#panel .replay-charts'), 0);
}));

test('replay: a dropped recording with foreign lines counts them, one document is no recording', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  await page.evaluate(`(async () => {
    const doc = await fetch('sample/sample.json').then(r => r.json());
    const line = (at) => JSON.stringify({...doc, observed_at: at});
    const text = ['[ros2run]: Process started', line('2026-09-22T00:00:00Z'), '{"schema_version":1,"topics":[', line('2026-09-22T00:00:02Z'), ''].join('\\n');
    const data = new DataTransfer();
    data.items.add(new File([text], 'rec.jsonl'));
    document.dispatchEvent(new DragEvent('drop', {bubbles: true, dataTransfer: data}));
    return true;
  })()`);
  await page.waitFor('document.title.endsWith("rec.jsonl #1")', 'the dropped recording');
  await page.waitFor('document.getElementById("tl-status").textContent === "2 lines skipped (not a document)"', 'the skipped lines');
  assert.match(await page.text('#tl-label'), / · 1 \/ 2$/);

  // a JSON Lines file with a single document is shown like any document
  await page.evaluate(`(async () => {
    const text = JSON.stringify(await fetch('sample/sample.json').then(r => r.json())) + '\\n';
    const data = new DataTransfer();
    data.items.add(new File([text], 'one.jsonl'));
    document.dispatchEvent(new DragEvent('drop', {bubbles: true, dataTransfer: data}));
    return true;
  })()`);
  await page.waitFor('document.title.endsWith("one.jsonl")', 'the single document');
  assert.equal(await page.evaluate(hidden('timeline')), true);
}));

// ------------------------------------------------------------------ simple and detailed (#299)

const HEADERS = '[...document.querySelectorAll("#pairs-head th")].map(t => t.textContent.replace(/ [▲▼]$/, ""))';
const shown = selector => `document.querySelector(${JSON.stringify(selector)}).getClientRects().length > 0`;
/** Each test leaves the storage of the origin as it found it: the tabs share it. */
const withSimple = (query, fn) => () => browser.withPage(simpleUrl(query), async (page) => {
  try { await fn(page); } finally { await page.evaluate('(localStorage.clear(), true)'); }
});

test('simple: the default; everything is drawn, the controls are behind More', opts, withSimple('?src=sample/sample.json', async (page) => {
  assert.equal(await page.evaluate('document.body.dataset.detail'), 'simple');
  const want = expected(sample, filter());
  assert.deepEqual(await page.evaluate(EDGE_IDS), want.edges);
  assert.deepEqual(await page.evaluate(NODE_IDS), want.nodes);
  for (const s of ['#filter-node', '#width-label']) {
    assert.equal(await page.evaluate(shown(s)), false, s);
  }
  for (const s of ['#filter-topic', '#filter-internal', '#filter-transports', '#legend', '#meta', '.tab']) assert.equal(await page.evaluate(shown(s)), true, s);
  await page.click('#more');
  for (const s of ['#filter-node', '#filter-transports', '#width-label']) assert.equal(await page.evaluate(shown(s)), true, s);
  // what is not at its default stays when More is closed
  await setTransport(page, 'TCPv6', false);
  await page.click('#more');
  assert.equal(await page.evaluate(shown('#filter-transports')), true);
  assert.equal(await page.evaluate(shown('#filter-node')), false);
  assert.equal(await page.evaluate('document.querySelectorAll("#more[aria-expanded=false]").length'), 1);
  // the discovery line has no warning to give; sample.json's shared memory is said by the same rule
  assert.equal(await page.text('#discovery'), '');
  assert.ok(sample.shm.warnings.length > 0 && (await page.text('#shm')) !== '');
  assert.equal(await page.evaluate(`${shown('#legend .sw.warn')}`), true);
  assert.equal(await page.evaluate(shown('#legend .fold')), false, 'the legend of the boxes');
}));

test('simple: ?width=bytes shows its checkbox and its legend', opts, withSimple('?src=sample/sample.json&width=bytes', async (page) => {
  assert.equal(await page.evaluate(shown('#width-label')), true);
  assert.equal(await page.evaluate(shown('#legend-width')), true);
  assert.equal(await page.evaluate(shown('#filter-node')), false);
}));

test('simple: the table has the verdict in words, the worst first when sorted by it', opts, withSimple('?src=sample/shm_split.json', async (page) => {
  const split = load('shm_split.json');
  await page.click('[data-view=table]');
  assert.deepEqual(await page.evaluate(HEADERS), ['Topic', 'Transport', 'Verdict', 'Pubs', 'Subs']);
  const cells = await page.evaluate('[...document.querySelectorAll("#pairs-body tr.topic")].map(r => [r.querySelector("b").textContent, r.children[2].textContent])');
  const of = name => M.topicVerdict(split.topics.filter(t => t.topic === name), split);
  assert.ok(cells.length > 0);
  for (const [name, text] of cells) assert.equal(text, of(name).text, name);
  assert.ok(cells.some(([, text]) => text.startsWith('no communication')), JSON.stringify(cells));
  await clickHeader(page, 'Verdict');
  assert.match(await page.evaluate('document.querySelector("#pairs-body tr.topic").children[2].textContent'), /^no communication/);
  const pair = await page.evaluate('[...document.querySelectorAll("#pairs-body tr:not(.topic)")].map(r => r.children[2].textContent)');
  assert.ok(pair.includes('no communication: the two sides use different /dev/shm (IPC namespaces)'), JSON.stringify(pair));
  // sorted by a column the other view has not: by the topic
  await page.click('#detail [data-detail=detailed]');
  assert.ok((await page.evaluate(HEADERS)).includes('Reasons'));
  assert.equal(await page.evaluate('[...document.querySelectorAll("#pairs-body .level")].length'), 0);
}));

test('simple: the panel says what is wrong and how to fix it, Details has the rest and stays open', opts, withSimple('?src=sample/shm_split.json', async (page) => {
  const split = load('shm_split.json');
  const vp = M.buildModel(split).pairs.find(x => x.pair.transport === 'NONE' && !M.isInternalTopic(x.topic));
  await page.click('[data-view=table]');
  await page.evaluate(`(() => { d3.selectAll('#pairs-body tr').filter(d => d.id === ${JSON.stringify(vp.id)}).node().click(); return true; })()`);
  const card = await page.text('#panel .pair');
  assert.match(card, /no communication/);
  const { findings } = M.pairVerdict(vp.pair, split);
  assert.ok(findings.length > 0);
  for (const f of findings) assert.ok(card.includes(f.sentence), f.sentence);
  assert.ok((await page.text('#panel .fixcard')).includes(split.reason_code_remedies[findings[0].code]));
  assert.ok(await page.count('#panel details.reason') > 0);
  assert.equal(await page.evaluate('[...document.querySelectorAll("#panel details.reason")].every(d => !d.open)'), true);
  assert.equal(await page.count('#panel .path, #panel .pair dl'), 0, 'the decision path and the endpoint details are in Detailed');
  assert.equal(await page.count('#panel .show-all'), 1);
  await page.evaluate('(() => { document.querySelector("#panel details.reason").open = true; document.querySelector("#panel details.reason summary").focus(); return true; })()');
  const before = await page.render();
  await setChecked(page, '#filter-internal', false);
  await page.waitForRender(before);
  assert.equal(await page.evaluate('document.querySelector("#panel details.reason").open'), true);
  assert.equal(await page.evaluate('document.activeElement === document.querySelector("#panel details.reason summary")'), true);
}));

test('verdict card: a sentence of why under the badge, the same in Simple and Detailed (#441)', opts, withSimple('?src=sample/sample.json', async (page) => {
  const doc = load('sample.json');
  const pick = async (id) => {
    await page.click('[data-view=table]');
    await page.evaluate(`(() => { d3.selectAll('#pairs-body tr').filter(d => d.id === ${JSON.stringify(id)}).node().click(); return true; })()`);
  };
  const want = (id) => {
    const vp = M.buildModel(doc).pairs.find(x => x.id === id);
    return VW.whyOf(vp.pair, M.pairVerdict(vp.pair, doc), doc.reason_code_descriptions).text;
  };
  const okId = 'rt/chatter#1';
  const warnId = 'rt/chatter#0';
  await pick(okId);
  const okSimple = await page.text('#panel .vcard .vwhy');
  assert.equal(okSimple, want(okId));
  assert.ok(okSimple.length > 0);
  assert.equal(await page.count('#panel .vcard .vwhy'), 1);
  await page.click('#detail [data-detail=detailed]');
  await pick(okId);
  assert.equal(await page.text('#panel .vcard .vwhy'), okSimple);
  await pick(warnId);
  const warn = await page.text('#panel .vcard .vwhy');
  assert.equal(warn, want(warnId));
  assert.notEqual(warn, okSimple);
  assert.equal(await page.evaluate('document.querySelector("#panel .vcard").nextElementSibling.classList.contains("fixcard")'), true);
  assert.equal(await page.evaluate('document.querySelector("#panel .vcard .vhead").nextElementSibling.classList.contains("vwhy")'), true);
}));

test('simple: an arrow has its verdict as a tooltip and in the panel; none in the detailed view', opts, withSimple('?src=sample/shm_split.json', async (page) => {
  const split = load('shm_split.json');
  const titles = await page.evaluate('d3.selectAll("#graph g.edge").nodes().map(g => [d3.select(g).datum().id, g.querySelector("title").textContent])');
  const edges = new Map(S.sceneEdges(scene(split, filter())).map(e => [e.id, e]));
  assert.equal(titles.length, edges.size);
  for (const [id, title] of titles) {
    const e = edges.get(id);
    const text = e.pairs.length === 1 ? M.verdictText(M.pairVerdict(e.pairs[0].pair, split)) : M.pairsVerdict(e.pairs.map(vp => vp.pair), split).text;
    assert.equal(title, `${text}\n${e.source} → ${e.target}`);
  }
  const [id, title] = titles.find(([, x]) => x.startsWith('no communication'));
  await clickEdge(page, id);
  assert.equal(title.split('\n')[0], 'no communication: the two sides use different /dev/shm (IPC namespaces)');
  assert.equal(await page.text('#panel .pair .level'), 'no communication');
  await page.click('#detail [data-detail=detailed]');
  assert.equal(await page.count('#graph g.edge title'), 0);
  assert.equal(await page.count('#panel details.more'), 0);
}));

test('simple: the marks, the ghosts and the summary of a comparison are there', opts, withSimple('?src=sample/diff_before.json&diff=sample/diff_after.json', async (page) => {
  assert.ok(await page.count('#graph g.edge.added') > 0 && await page.count('#graph g.edge.changed') > 0);
  assert.equal(await page.evaluate(shown('#changes-group')), true);
  await page.click('[data-view=table]');
  assert.deepEqual(await page.evaluate(HEADERS), ['', 'Topic', 'Transport', 'Verdict', 'Pubs', 'Subs']);
  assert.ok(await page.count('#pairs-body tr.removed') > 0);
  await page.evaluate('(() => { document.querySelector("#pairs-body tr.removed").click(); return true; })()');
  assert.match(await page.text('#panel'), /removed/);
  // the codes of a removed pair are in Details only, and it has no verdict
  assert.equal(await page.count('#panel .pair > details.more'), 1);
  assert.equal(await page.count('#panel .pair > .code, #panel .pair > dl, #panel .level'), 0);
  assert.equal(await page.evaluate('[...document.querySelectorAll("#pairs-body tr.removed")].every(r => r.children[3].innerHTML === "")'), true);
  // an arrow of a removed pair, between two nodes that are still there
  const less = load('sample.json');
  for (const x of less.topics) if (x.topic === '/bounded') x.pairs = [];
  await page.goto(simpleUrl('?src=sample/sample.json'));
  await page.evaluate(`(() => {
    const dt = new DataTransfer();
    dt.items.add(new File([${JSON.stringify(JSON.stringify(less))}], 'less.json'));
    const i = document.getElementById('file-diff');
    i.files = dt.files;
    i.dispatchEvent(new Event('change'));
    return true;
  })()`);
  await page.waitFor('document.querySelector("#graph g.edge.removed") !== null');
  const ghosts = await page.evaluate('d3.selectAll("#graph g.edge").filter(d => d.ghost).nodes().map(g => g.querySelector("title").textContent)');
  assert.ok(ghosts.length > 0 && ghosts.every(x => x.startsWith('removed\n')), JSON.stringify(ghosts));
}));

test('simple: the Problems tab and its count are the detailed view\'s', opts, withSimple('?src=sample/shm_split.json', async (page) => {
  const count = await page.text('#problems-tab .count');
  assert.match(count, /^[1-9]/);
  await page.click('[data-view=problems]');
  const rows = '[...document.querySelectorAll("#problems-body tr")].map(r => r.textContent)';
  const was = await page.evaluate(rows);
  assert.equal(await page.evaluate(shown('#problems-tools')), false);
  await page.click('#detail [data-detail=detailed]');
  assert.equal(await page.text('#problems-tab .count'), count);
  assert.deepEqual(await page.evaluate(rows), was);
  assert.equal(await page.evaluate(shown('#problems-tools')), true);
}));

test('simple: the switch goes into the URL and the storage; the URL wins, nonsense is ignored', opts, withSimple('?src=sample/sample.json', async (page) => {
  const view = () => page.evaluate('[document.body.dataset.detail, new URLSearchParams(location.search).get("view"), localStorage.getItem("transport_viz.view")]');
  assert.deepEqual(await view(), ['simple', null, null]);
  await clickEdge(page, expected(sample, filter()).edges[0]);
  const heading = await page.text('#panel h2');
  await page.click('#detail [data-detail=detailed]');
  assert.deepEqual(await view(), ['detailed', 'detailed', 'detailed']);
  assert.equal(await page.evaluate('new URLSearchParams(location.search).get("src")'), 'sample/sample.json');
  assert.equal(await page.text('#panel h2'), heading, 'the selection stays');
  assert.equal(await page.evaluate(shown('#more')), false);
  // remembered without the parameter, which wins when it is there
  await page.goto(simpleUrl('?src=sample/sample.json&x=1'));
  assert.deepEqual(await view(), ['detailed', null, 'detailed']);
  await page.goto(simpleUrl('?src=sample/sample.json&view=simple'));
  assert.deepEqual(await view(), ['simple', 'simple', 'detailed']);
  await page.goto(simpleUrl('?src=sample/sample.json&view=all'));
  assert.equal((await view())[0], 'detailed', 'an unknown view is as none');
  await page.evaluate('(localStorage.setItem("transport_viz.view", "nonsense"), true)');
  await page.goto(simpleUrl('?src=sample/sample.json&x=2'));
  assert.equal((await view())[0], 'simple');
  // the arrow keys of the switch
  await page.evaluate(`(() => {
    const b = document.querySelector('#detail [aria-checked=true]');
    b.focus();
    b.dispatchEvent(new KeyboardEvent('keydown', {key: 'ArrowRight', bubbles: true}));
    return true;
  })()`);
  assert.equal((await view())[0], 'detailed');
  assert.equal(await page.evaluate('document.activeElement.dataset.detail'), 'detailed');
}));

test('simple: without a storage the switch still works', opts, () => browser.withPage('', async (page) => {
  await page.send('Page.enable');
  await page.send('Page.addScriptToEvaluateOnNewDocument', { source: 'Object.defineProperty(window, "localStorage", { get() { throw new DOMException("denied", "SecurityError"); } });' });
  await page.goto(simpleUrl('?src=sample/sample.json'));
  assert.equal(await page.evaluate('document.body.dataset.detail'), 'simple');
  await page.click('#detail [data-detail=detailed]');
  assert.equal(await page.evaluate('document.body.dataset.detail'), 'detailed');
}));

test('simple: the strings of a document are text', opts, withSimple('?src=sample/shm_split.json', async (page) => {
  const hostile = load('shm_split.json');
  const evil = '<img src=x onerror="window.pwned=1">';
  const p = hostile.topics.flatMap(t => t.pairs)[0];
  p.problem_codes = [evil];
  hostile.reason_code_severities[evil] = 'error';
  hostile.reason_code_descriptions[evil] = evil;
  hostile.reason_code_remedies[evil] = evil;
  const before = await page.render();
  await page.evaluate(`(() => {
    const data = new DataTransfer();
    data.items.add(new File([${JSON.stringify(JSON.stringify(hostile))}], 'hostile.json'));
    document.dispatchEvent(new DragEvent('drop', {dataTransfer: data, bubbles: true}));
    return true;
  })()`);
  await page.waitForRender(before, 'the dropped document');
  await setChecked(page, '#filter-internal', false);
  await page.click('[data-view=table]');
  await page.evaluate('(() => { const r = d3.selectAll("#pairs-body tr").filter(d => !d.group && d.pair.problem_codes.some(c => c.includes("pwned"))).node(); r.click(); return true; })()');
  assert.ok((await page.text('#panel .finding')).includes(evil));
  assert.ok((await page.text('#panel .vwhy')).includes(evil), 'the fallback sentence is the description, as text');
  assert.ok((await page.text('#pairs-body')).includes(evil));
  assert.equal(await page.count('#panel img, #pairs-body img'), 0);
  assert.equal(await page.evaluate('window.pwned === undefined'), true);
}));

test('simple: the latency and the loss that were measured are in the table and on the card', opts, withSimple('?src=sample/sample.json', async (page) => {
  await page.click('[data-view=table]');
  assert.deepEqual(await page.evaluate(HEADERS), ['Topic', 'Transport', 'Verdict', 'Pubs', 'Subs', 'Latency', 'Loss']);
  const vp = M.buildModel(sample).pairs.find(x => M.latencyText(x.pair.measured) && M.lossText(x.pair.measured) && !M.isInternalTopic(x.topic));
  await page.evaluate(`(() => { d3.selectAll('#pairs-body tr').filter(d => d.id === ${JSON.stringify(vp.id)}).node().click(); return true; })()`);
  const cells = await page.evaluate('[...document.querySelectorAll("#panel .pair .measured .kv")].map(c => [c.querySelector(".k").textContent, c.querySelector(".v").textContent, c.querySelector(".s") ? c.querySelector(".s").textContent : ""])');
  const byName = Object.fromEntries(cells.map(([k, v, sub]) => [k, [v, sub]]));
  assert.deepEqual(cells.map(c => c[0]), ['Latency', 'Rate', 'Lost', 'Packets', 'Data', 'Locator']);
  assert.equal(`${byName.Latency[0]} (${byName.Latency[1]})`, M.latencyText(vp.pair.measured));
  assert.equal(byName.Lost[0], M.lossText(vp.pair.measured));
}));

test('simple: a quiet machine has no line; a note and a likely verdict are told', opts, withSimple('?src=sample/sample.json', async (page) => {
  const doc = load('sample.json');
  doc.shm.warnings = [];
  doc.host = { available: true, warnings: [] };
  const vp = M.buildModel(doc).pairs.find(x => x.topic.topic === '/bounded');
  Object.assign(vp.pair, { confidence: 'likely', warnings: ['no-traffic-observed'], problem_codes: ['no-traffic-observed'] });
  doc.reason_code_severities['no-traffic-observed'] = 'info';
  const before = await page.render();
  await dropDocument(page, doc);
  await page.waitForRender(before, 'the dropped document');
  assert.deepEqual([await page.text('#shm'), await page.text('#host')], ['', '']);
  await page.click('[data-view=table]');
  await page.evaluate(`(() => { d3.selectAll('#pairs-body tr').filter(d => d.id === ${JSON.stringify(vp.id)}).node().click(); return true; })()`);
  assert.equal(await page.text('#panel .pair .level'), 'ok?: zero-copy (data sharing)');
  const card = await page.text('#panel .pair');
  assert.ok(card.includes('(likely, not certain)'), card);
  assert.ok(card.includes('note: no packets seen while observing'), card);
}));

test('simple: the discovery line is there when it warns, with the code and its fix (#253)', opts, withSimple('?src=sample/sample.json', async (page) => {
  assert.equal(await page.text('#discovery'), '');
  const code = 'discovery-participants-high';
  const doc = load('sample.json');
  doc.discovery_load = { participants: 40, protocols: { SIMPLE: 40 }, participant_pairs: 1560, endpoints: 2000, warnings: [code] };
  doc.reason_code_severities[code] = 'warning';
  doc.reason_code_descriptions[code] = 'many <b>';
  doc.reason_code_remedies[code] = 'fewer';
  const before = await page.render();
  await dropDocument(page, doc);
  await page.waitForRender(before, 'the dropped document');
  assert.equal(await page.text('#discovery'),
    // sample.json has statistics, and this load no traffic
    `discovery: 40 participants (SIMPLE), 1560 pairs, 2000 endpoints · metatraffic not measured: no participant reports RTPS_SENT · !${code}: 40 or more SIMPLE participants, each discovers every other one`);
  assert.equal(await page.evaluate(shown('#discovery')), true);
  assert.equal(await page.evaluate('document.querySelector("#discovery .code.warn").title'), 'many <b> Fix: fewer');
  assert.equal(await page.count('#discovery b b'), 0);
  // without the warning the line of the simple view is gone again
  doc.discovery_load.warnings = [];
  const again = await page.render();
  await dropDocument(page, doc);
  await page.waitForRender(again, 'the document without the warning');
  assert.equal(await page.text('#discovery'), '');
}));

test('simple: the verdict sorts topics the worst first; another view without the column sorts by topic', opts, withSimple('?src=sample/sample.json', async (page) => {
  const doc = load('sample.json');
  const of = name => doc.topics.find(t => t.topic === name);
  // the worst one is last by name
  of('/chatter').pairs.forEach(p => Object.assign(p, { transport: 'NONE', problem_codes: [], warnings: [] }));
  const before = await page.render();
  await dropDocument(page, doc);
  await page.waitForRender(before, 'the dropped document');
  await page.click('[data-view=table]');
  const names = '[...document.querySelectorAll("#pairs-body tr.topic b")].map(b => b.textContent)';
  assert.deepEqual(await page.evaluate(names), ['/bounded', '/chatter']);
  await clickHeader(page, 'Verdict');
  assert.deepEqual(await page.evaluate(names), ['/chatter', '/bounded']);
  await page.click('#detail [data-detail=detailed]');
  assert.deepEqual(await page.evaluate(names), ['/bounded', '/chatter']);
}));

test('simple: a folded control that is not at its default is there', opts, withSimple('?src=sample/sample.json', async (page) => {
  assert.equal(await page.evaluate(shown('#node-label')), false);
  const before = await page.render();
  await typeFilter(page, 'filter-node', 'talker');
  await page.waitForRender(before);
  assert.equal(await page.evaluate(shown('#node-label')), true);
  await page.click('[data-view=table]');
  assert.equal(await page.evaluate(shown('#table-tools')), false);
  await page.evaluate('(document.querySelector("#pairs-body tr.topic").click(), true)');
  assert.equal(await page.evaluate(shown('#table-tools')), true);
  await page.click('[data-view=problems]');
  assert.equal(await page.evaluate(shown('#problems-tools')), false);
  await page.click('#more');
  await page.evaluate('(document.querySelector("#problems-tools input").click(), true)');
  await page.click('#more');
  await page.evaluate('(document.activeElement.blur(), true)');
  assert.equal(await page.evaluate(shown('#problems-tools')), true);
}));

test('simple: the arrow keys of the switch do not step a recording, and leave the keys of the browser', replayOpts, withSimple(`?src=${REC}&frame=2`, async (page) => {
  const key = extra => page.evaluate(`(() => {
    const b = document.querySelector('#detail [aria-checked=true]');
    b.focus();
    return b.dispatchEvent(new KeyboardEvent('keydown', {key: 'ArrowRight', bubbles: true, cancelable: true, ...${JSON.stringify(extra)}}));
  })()`);
  assert.equal(await key({ altKey: true }), true, 'not prevented');
  assert.equal(await page.evaluate('document.body.dataset.detail'), 'simple');
  assert.equal(await key({}), false);
  assert.equal(await page.evaluate('document.body.dataset.detail'), 'detailed');
  assert.equal(await page.evaluate('new URLSearchParams(location.search).get("frame")'), '2');
}));

// ------------------------------------------------------------------ details pane (#436)

const PANEL_W = 'parseInt(getComputedStyle(document.querySelector("main")).getPropertyValue("--panel-w"))';

test('pane: the close button clears the selection (#436)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const sc = scene(sample, filter());
  const edge = S.sceneEdges(sc).find(e => e.id.startsWith('/talker→/listener|'));
  const before = await page.render();
  await clickEdge(page, edge.id);
  await page.waitForRender(before, 'the edge panel');
  assert.equal(await page.count('#panel button.close'), 1);
  const before2 = await page.render();
  await page.click('#panel button.close');
  await page.waitForRender(before2, 'the cleared selection');
  assert.equal(await page.count('#panel .panel-empty'), 1);
  assert.equal(await page.count('#panel button.close'), 0);
  assert.equal(await page.count('#graph g.edge.selected'), 0);
}));

test('pane: the divider resizes by drag and by keys, and the width survives a reload (#436)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  await page.send('Emulation.setDeviceMetricsOverride', { width: 1300, height: 700, deviceScaleFactor: 1, mobile: false });
  await page.evaluate('localStorage.removeItem("transport_viz.panel")');
  await page.goto(url('?src=sample/sample.json'));
  assert.equal(await page.evaluate(PANEL_W), 440);
  const key = k => page.evaluate(`(() => { const b = document.getElementById("panel-resize"); b.focus(); b.dispatchEvent(new KeyboardEvent("keydown", { key: ${JSON.stringify(k)}, bubbles: true, cancelable: true })); return ${PANEL_W}; })()`);
  assert.equal(await key('ArrowLeft'), 460);
  assert.equal(await key('ArrowRight'), 440);
  assert.equal(await key('Home'), 320);
  assert.equal(await key('ArrowRight'), 320, 'clamped at the minimum');
  assert.equal(await key('End'), 780, '60% of 1300');
  assert.equal(await page.evaluate('document.getElementById("panel-resize").getAttribute("aria-valuenow")'), '780');
  // drag: the pane's width is the distance from the pointer to the right edge
  const r = await page.evaluate('(() => { const b = document.getElementById("panel-resize").getBoundingClientRect(); const m = document.querySelector("main").getBoundingClientRect(); return { x: b.left + b.width / 2, y: b.top + b.height / 2, right: m.right }; })()');
  const mouse = (type, x) => page.send('Input.dispatchMouseEvent', { type, x, y: r.y, button: 'left', buttons: type === 'mouseReleased' ? 0 : 1, clickCount: 1 });
  await mouse('mouseMoved', r.x);
  await mouse('mousePressed', r.x);
  await mouse('mouseMoved', r.right - 500);
  await mouse('mouseReleased', r.right - 500);
  assert.equal(await page.evaluate(PANEL_W), 500);
  await page.goto(url('?src=sample/sample.json'));
  assert.equal(await page.evaluate(PANEL_W), 500, 'kept after the reload');
  await page.evaluate('localStorage.removeItem("transport_viz.panel")');
}));

test('pane: a localStorage that refuses is no error (#436)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  // a patch made after load is lost with the document; patch before the page's own scripts through a new-document script
  await page.send('Page.addScriptToEvaluateOnNewDocument', { source: `Storage.prototype.getItem = Storage.prototype.setItem = function () { throw new DOMException('denied', 'SecurityError'); };` });
  await page.goto(url('?src=sample/sample.json'));
  assert.equal(await page.evaluate(PANEL_W), 440);
  assert.equal(await page.evaluate(`(() => { const b = document.getElementById("panel-resize"); b.dispatchEvent(new KeyboardEvent("keydown", { key: "ArrowLeft", bubbles: true, cancelable: true })); return ${PANEL_W}; })()`), 460);
  assert.equal(await page.count('#graph g.edge'), (await page.evaluate(EDGE_IDS)).length);
}));

// ------------------------------------------------------------------ the viewer redesign (#436)

test('chips: the counts add up to the pairs, a switch filters and leaves the URL alone (#436)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const counts = await page.evaluate('[...document.querySelectorAll("#filter-transports label")].map(l => Number(l.querySelector(".n").textContent))');
  // the counts follow the view (#566): the internal topics are hidden by default
  assert.equal(counts.reduce((a, b) => a + b, 0), sample.topics.filter(t => !M.isInternalTopic(t)).reduce((n, t) => n + t.pairs.length, 0));
  const search = await page.evaluate('location.search');
  const before = await page.render();
  await setTransport(page, 'SHM', false);
  await page.waitForRender(before, 'the transport filter');
  assert.equal(await page.evaluate('document.getElementById("filter-transports").classList.contains("kept")'), true);
  assert.equal(await page.evaluate('location.search'), search);
  const after = await page.evaluate('[...document.querySelectorAll("#filter-transports label")].map(l => Number(l.querySelector(".n").textContent))');
  assert.deepEqual(after, counts, 'a filter does not change the counts');
}));

test('menu: the items behind the dots work (#436)', opts, () => browser.withPage(url('?sample=1'), async (page) => {
  assert.equal(await page.evaluate('document.getElementById("menu").open'), false);
  assert.equal(await page.evaluate('(document.querySelector("#menu summary").click(), document.getElementById("menu").open)'), true);
  assert.equal(await page.evaluate('getComputedStyle(document.getElementById("load-sample")).display !== "none"'), true);
  const before = await page.render();
  await page.click('#load-sample');
  await page.waitForRender(before, 'the sample');
  assert.ok(await page.count('#graph g.edge') > 0);
  assert.equal(await page.evaluate('document.getElementById("tl-save").hidden'), true, 'no live stream, nothing to save');
}));

test('panel: a warning pair opens its warning row, an ok pair has no How to fix and a tip tag (#436)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const internal = await page.render();
  await setChecked(page, '#filter-internal', false);
  await page.waitForRender(internal, 'the internal topics');
  await selectPair(page, sample, p => p.warnings.length > 0, filter({ hideInternal: false }));
  assert.ok(await page.count('#panel details.reason.warn') > 0);
  assert.equal(await page.evaluate('[...document.querySelectorAll("#panel details.reason")].every(d => d.open === d.classList.contains("warn"))'), true);
  assert.equal(await page.count('#panel .fixcard'), 1);
  await selectPair(page, sample, p => p.warnings.length === 0 && p.transport === 'SHM');
  assert.equal(await page.count('#panel .fixcard'), 0);
  assert.ok(await page.count('#panel details.reason summary .tag') > 0, 'a tip tag');
}));

test('graph: a selection dims the rest, clearing it brings it back (#436)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const edge = S.sceneEdges(scene(sample, filter())).find(e => e.id.startsWith('/talker→/listener|'));
  assert.equal(await page.count('.root.dim'), 0);
  const before = await page.render();
  await clickEdge(page, edge.id);
  await page.waitForRender(before, 'the edge panel');
  assert.equal(await page.count('.root.dim'), 1);
  assert.equal(await page.count('.node.focus'), 2, 'both ends keep their look');
  assert.equal(await page.evaluate('getComputedStyle(document.querySelector(".node:not(.focus) rect")).opacity'), '0.75');
  assert.equal(await page.evaluate('getComputedStyle(document.querySelector(".edge:not(.focus) path.main")).opacity'), '0.75');
  assert.equal(await page.evaluate('getComputedStyle(document.querySelector(".node.focus rect")).opacity'), '1');
  // the faded items keep their text at full strength, so it stays AA (#566)
  const textOpacity = `[...document.querySelectorAll('.root.dim .node:not(.focus), .root.dim .edge:not(.focus), .root.dim .labelcopy:not(.focus), .root.dim .pillcopy:not(.focus)')]
    .flatMap(g => [...g.querySelectorAll('text, rect.tpbg')]).map(t => { let o = 1; for (let x = t; x && x.tagName !== 'svg'; x = x.parentElement) o *= +getComputedStyle(x).opacity; return o; })`;
  const ops = await page.evaluate(`JSON.stringify(${textOpacity})`);
  assert.ok(JSON.parse(ops).length > 0, 'faded items with text');
  assert.deepEqual([...new Set(JSON.parse(ops))], [1], 'text and pills are not faded: ' + ops);
  const before2 = await page.render();
  await page.click('#graph');
  await page.waitForRender(before2, 'the cleared selection');
  assert.equal(await page.count('.root.dim'), 0);
}));

test('theme: the dark colour scheme changes --bg (#436)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const bg = () => page.evaluate('getComputedStyle(document.documentElement).getPropertyValue("--bg").trim()');
  await page.send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'light' }] });
  const light = await bg();
  await page.send('Emulation.setEmulatedMedia', { features: [{ name: 'prefers-color-scheme', value: 'dark' }] });
  const dark = await bg();
  assert.notEqual(dark, light);
  assert.equal(dark, '#0d1117');
}));

// ------------------------------------------------------------------ fit on load (#499)
const K = 'd3.zoomTransform(document.getElementById("graph")).k';
const TX = 'JSON.stringify(d3.zoomTransform(document.getElementById("graph")))';
const small = (page, w, h) => page.send('Emulation.setDeviceMetricsOverride', { width: w, height: h, deviceScaleFactor: 1, mobile: false });
/** Every node box lies inside the graph area (the svg), with a pixel of slack for rounding. */
const BOXES_IN_VIEW = `(() => {
  const a = document.getElementById("graph").getBoundingClientRect();
  return [...document.querySelectorAll("#graph g.node rect")].every(r => {
    const b = r.getBoundingClientRect();
    return b.left >= a.left - 1 && b.right <= a.right + 1 && b.top >= a.top - 1 && b.bottom <= a.bottom + 1;
  });
})()`;
/** The labels and pills of the arrows lie inside the svg as well (the slack is FIT_SLACK of app.js). */
const LABELS_IN_VIEW = `(() => {
  const a = document.getElementById("graph").getBoundingClientRect();
  return [...document.querySelectorAll("#graph g.edge text, #graph g.edge rect")].every(r => {
    const b = r.getBoundingClientRect();
    return b.right <= a.right + 13 && b.bottom <= a.bottom + 13 && b.left >= a.left - 13;
  });
})()`;
test('fit: a graph wider than the graph area is zoomed out on load until every node is inside', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async page => {
  await small(page, 1000, 700);
  await openDoc(page, denseDoc(), DENSE_READY);
  const k = await page.evaluate(K);
  assert.ok(k < 1 && k > 0.2, `scale ${k}`);
  assert.equal(await page.evaluate(BOXES_IN_VIEW), true);
  assert.equal(await page.evaluate(LABELS_IN_VIEW), true);
}));
test('fit: a graph that fits keeps the identity transform', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async page => {
  await small(page, 1600, 1000);
  await openDoc(page, sample, 'document.querySelector("#graph g.node")');
  assert.equal(await page.evaluate(TX), '{"k":1,"x":0,"y":0}');
}));
test('fit: filters, show/hide and a resize keep the zoom the user chose', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async page => {
  await small(page, 1000, 700);
  await openDoc(page, denseDoc(), DENSE_READY);
  await page.evaluate(`(document.getElementById("graph").dispatchEvent(new WheelEvent("wheel", { deltaY: -300, clientX: 300, clientY: 300, bubbles: true, cancelable: true })), true)`);
  const chosen = await page.evaluate(TX);
  assert.notEqual(chosen, '{"k":1,"x":0,"y":0}');
  await clickSummary(page);
  await typeFilter(page, 'filter-node', 'a');
  await setChecked(page, '#filter-internal', false);
  await small(page, 900, 600);
  await new Promise(r => setTimeout(r, 300));
  assert.equal(await page.evaluate(TX), chosen);
}));

// ------------------------------------------------------------------ node matrix (#510)
const MATRIX_READY = 'document.querySelector("#graph g.process g.matrix g.cell")';
test('matrix: a dense process opens as a node matrix, no inside arrow, the frame edges of ?inside=lines', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const doc = denseDoc();
  const { sc, info, edges } = denseInfo(doc);
  await openDoc(page, doc, MATRIX_READY);
  const m = S.matrixOf(edges, sc.model, [...S.denseProcesses(sc.model, edges).keys()][0]);
  assert.equal(await page.count('#graph g.process g.matrix g.cell'), m.cells.length);
  assert.equal(await page.evaluate('document.querySelectorAll("#graph g.process g.matrix g.cell.warn").length'),
    m.cells.filter(c => c.warn).length);
  assert.equal(await page.evaluate('[...document.querySelectorAll("#graph g.process g.matrix g.cell")].map(g => g.querySelector("text").textContent).join()'),
    m.cells.map(c => c.topics.length).join());
  assert.match(await page.evaluate('document.querySelector("#graph g.process g.matrix g.cell title").textContent'), /→/);
  assert.equal(await denseIds(page, true).then(a => a.length), 0);
  assert.equal(await page.evaluate(SUMMARY.replace('text.summary', 'text.head')), S.processSummary({ ...info, cells: m.cells.length }, false, 'matrix'));
  const frame = (await page.evaluate(EDGE_IDS)).filter(id => id.startsWith('frame|'));
  assert.ok(frame.length > 0);
  assert.equal(await page.evaluate('document.querySelectorAll("#graph g.node").length'), 24 - m.order.length);
}));
test('matrix: the switch text goes to lines and back, and the choice stays over a reload of the document', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const doc = denseDoc();
  await openDoc(page, doc, MATRIX_READY);
  const click = which => page.evaluate(`document.querySelector("#graph g.process text.mode tspan.${which}").dispatchEvent(new MouseEvent("click", {bubbles: true}))`);
  assert.equal(await page.evaluate('document.querySelector("#graph g.process text.mode tspan.on").textContent'), 'matrix');
  await click('lines');
  await page.waitFor('!document.querySelector("#graph g.process g.matrix g.cell")', 'no matrix');
  assert.match(await page.evaluate(SUMMARY), /arrows inside hidden .* show$/);
  assert.equal(await page.count('#graph g.node'), 24);
  await openDoc(page, doc, DENSE_READY);
  assert.equal(await page.count('#graph g.process g.matrix g.cell'), 0);
  await click('matrix');
  await page.waitFor(MATRIX_READY, 'the matrix again');
}));

// ------------------------------------------------------------------ selecting in the matrix (#510)
const click = (page, sel) => page.evaluate(`(document.querySelector(${JSON.stringify(sel)}).dispatchEvent(new MouseEvent("click", {bubbles: true})), true)`);
const SELECTED_CELLS = 'd3.selectAll("#graph g.matrix g.cell.selected").data().map(c => c.id).sort()';
test('matrix: a cell click selects it and the panel lists all its pairs', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  await openDoc(page, denseDoc(), MATRIX_READY);
  const want = await page.evaluate('(() => { const c = d3.selectAll("#graph g.matrix g.cell").data().find(c => c.warn); return {id: c.id, n: c.pairs.length, ids: c.pairs.map(p => p.id)}; })()');
  await click(page, `#graph g.matrix g.cell[data-id="${want.id}"]`);
  await page.waitFor('document.querySelector("#panel .pair")', 'the panel');
  assert.deepEqual(await page.evaluate(SELECTED_CELLS), [want.id]);
  assert.equal(await page.count('#panel .pair'), want.n);
  assert.match(await page.text('#panel h2'), /→/);
  assert.equal((await denseIds(page, true)).length, 0);
  await page.evaluate('(document.getElementById("graph").dispatchEvent(new MouseEvent("click", {bubbles: true})), true)');
  assert.equal(await page.count('#graph g.matrix g.cell.selected'), 0);
}));
test('matrix: a Table row or a Problems row selects its cell, and no inside arrow is drawn', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  await openDoc(page, denseDoc(), MATRIX_READY);
  await page.click('.tab[data-view="table"]');
  const id = await page.evaluate('(() => { const d = d3.selectAll("#pairs-body tr:not(.topic)").data().find(d => d.id && !d.ghost); return d.id; })()');
  await page.evaluate(`(d3.selectAll("#pairs-body tr:not(.topic)").filter(d => d.id === ${JSON.stringify(id)}).node().dispatchEvent(new MouseEvent("click", {bubbles: true})), true)`);
  assert.deepEqual(await page.evaluate(`d3.selectAll("#graph g.matrix g.cell.selected").data().map(c => c.pairs.some(p => p.id === ${JSON.stringify(id)}))`), [true]);
  assert.equal((await denseIds(page, true)).length, 0);
  await page.click('.tab[data-view="problems"]');
  const code = 'shm-ipc-namespace-split';
  await page.evaluate(`(${problemRow(code)}.dispatchEvent(new MouseEvent("click", {bubbles: true})), true)`);
  const warn = await page.evaluate('d3.selectAll("#graph g.matrix g.cell.warn").size()');
  assert.ok(warn > 0);
  assert.equal(await page.evaluate('d3.selectAll("#graph g.matrix g.cell.selected.warn").size()'), warn);
  assert.equal((await denseIds(page, true)).length, 0);
}));
test('matrix: a row label selects the node: its row and column light up, its outside arrows leave the bundle', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  await openDoc(page, denseDoc(), MATRIX_READY);
  const node = await page.evaluate(`(() => {
    const order = new Set(d3.selectAll("#graph g.matrix text.rowl").data());
    return d3.selectAll("#graph g.edge").data().filter(d => d.frame).flatMap(d => d.pairs).flatMap(p => [p.writerNode, p.readerNode]).find(n => order.has(n));
  })()`);
  const bundled = await page.evaluate('d3.selectAll("#graph g.edge").data().filter(d => d.frame).length');
  await page.evaluate(`(d3.selectAll("#graph g.matrix text.rowl").filter(id => id === ${JSON.stringify(node)}).node().dispatchEvent(new MouseEvent("click", {bubbles: true})), true)`);
  await page.waitFor(`d3.selectAll("#graph g.edge").data().some(d => !d.frame && (d.source === ${JSON.stringify(node)} || d.target === ${JSON.stringify(node)}))`, 'its arrows');
  assert.equal(await page.evaluate('d3.selectAll("#graph g.matrix text.rowl.hl").size()'), 1);
  assert.equal(await page.evaluate('d3.selectAll("#graph g.matrix text.coll.hl").size()'), 1);
  assert.ok(await page.evaluate('d3.selectAll("#graph g.matrix g.cell.hl").size()') > 0);
  assert.ok(await page.evaluate(`d3.selectAll("#graph g.matrix g.cell.hl").data().every(c => c.s === ${JSON.stringify(node)} || c.t === ${JSON.stringify(node)})`));
  assert.equal((await denseIds(page, true)).length, 0);
  assert.ok(await page.evaluate('d3.selectAll("#graph g.edge").data().filter(d => d.frame).length') <= bundled);
  assert.match(await page.text('#panel h2'), /\S/);
}));
test('fit: the matrix frame lies inside the graph area on load, with the default mode', opts, () => browser.withPage(url('?src=sample/sample.json'), async page => {
  await small(page, 1000, 700);
  await openDoc(page, denseDoc(), MATRIX_READY);
  assert.equal(await page.evaluate(`(() => {
    const a = document.getElementById("graph").getBoundingClientRect();
    const b = document.querySelector("#graph g.process rect").getBoundingClientRect();
    return b.left >= a.left - 1 && b.right <= a.right + 1 && b.top >= a.top - 1 && b.bottom <= a.bottom + 1;
  })()`), true);
  assert.ok(await page.evaluate(K) < 1);
}));

// ------------------------------------------------------------------ review fixes of the matrix (#510)
test('matrix: a selected cell follows its pairs when a new document shifts the pair ids', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const doc = denseDoc();
  await openDoc(page, doc, MATRIX_READY);
  // a cell of a topic with one pair; the new document puts another pair in front of it, so that its index moves from #0 to #1
  const pick = await page.evaluate(`(() => {
    const c = d3.selectAll("#graph g.matrix g.cell").data().find(c => c.pairs.length === 1 && c.pairs[0].topic.pairs.length === 1);
    return { id: c.id, topic: c.pairs[0].topic.dds_topic, pair: c.pairs[0].id };
  })()`);
  const doc2 = JSON.parse(JSON.stringify(doc));
  const t = doc2.topics.find(x => x.dds_topic === pick.topic);
  const other = doc2.topics.find(x => x !== t && x.readers[0].node !== t.readers[0].node && x.readers[0].node !== t.writers[0].node
    && DENSE_NAMES.has(x.readers[0].node));
  const reader = { ...other.readers[0], dds_topic: t.dds_topic, ros_topic: t.topic, guid: other.readers[0].guid.replace(/04$/, '09') };
  t.readers.push(reader);
  t.pairs.unshift({ ...t.pairs[0], reader_guid: reader.guid, reader_node: reader.node });
  // a recording of the two documents: the selected cell stays while the frame steps
  const text = [{ ...doc, observed_at: '2026-09-22T00:00:00Z' }, { ...doc2, observed_at: '2026-09-22T00:00:01Z' }].map(d => JSON.stringify(d)).join('\n') + '\n';
  await page.evaluate(`(() => { const data = new DataTransfer(); data.items.add(new File([${JSON.stringify(text)}], 'cells.jsonl'));
    document.dispatchEvent(new DragEvent('drop', {bubbles: true, dataTransfer: data})); return true; })()`);
  await page.waitFor('document.title.endsWith("cells.jsonl #1")', 'the recording');
  await page.waitFor(MATRIX_READY, 'the matrix');
  await click(page, `#graph g.matrix g.cell[data-id="${pick.id}"]`);
  await page.waitFor('document.querySelector("#panel .pair")', 'the panel');
  await page.click('#tl-next');
  await page.waitFor('document.title.endsWith("cells.jsonl #2")', 'frame 2');
  assert.deepEqual(await page.evaluate('d3.selectAll("#graph g.matrix g.cell.selected").data().map(c => c.id)'), [pick.id], 'the cell stays selected');
  await page.click('.tab[data-view="table"]');
  const got = await page.evaluate(`(() => {
    const c = d3.selectAll("#graph g.matrix g.cell").data().find(c => c.id === ${JSON.stringify(pick.id)});
    return { cell: c ? c.pairs.map(p => p.id).sort() : [], rows: d3.selectAll("#pairs-body tr.selected").data().map(d => d.id).sort() };
  })()`);
  assert.equal(got.cell.length, 1);
  assert.deepEqual(got.rows, got.cell);
}));
test('matrix: the default URL of the sample and the multi-node process is lines, with a text.mode and no g.matrix or g.cell', opts, async () => {
  for (const src of ['sample/sample.json', 'test/fixtures/multi_node_process.json']) {
    await browser.withPage(url(`?src=${src}`), async (page) => {
      await page.waitFor('document.querySelector("#graph g.node")', 'the graph');
      assert.equal(await page.count('#graph g.matrix'), 0, src);
      assert.equal(await page.count('#graph g.cell'), 0, src);
      const frames = await page.count('#graph g.process');
      assert.equal(await page.count('#graph g.process text.mode'), frames, src);
      if (frames) assert.equal(await page.evaluate('document.querySelector("#graph g.process text.mode tspan.on").textContent'), '| lines', src);
      else assert.equal(src, 'sample/sample.json');
    });
  }
});
// ------------------------------------------------------------------ the switch of a non-dense process (#516)
const MULTI = 'test/fixtures/multi_node_process.json';
const PROC_STATE = `(() => ({ edges: d3.selectAll("#graph g.edge").data().map(d => d.id).sort(),
  head: [...document.querySelector("#graph g.process text.head").childNodes].filter(n => n.nodeType === 3).map(n => n.textContent).join(""),
  summary: document.querySelectorAll("#graph text.summary").length,
  cells: document.querySelectorAll("#graph g.process g.matrix g.cell").length }))()`;
const sw516 = (page, which) => page.evaluate(`document.querySelector("#graph g.process text.mode tspan.${which}").dispatchEvent(new MouseEvent("click", {bubbles: true})), true`);
test('matrix: a non-dense process switches to a matrix and back to the same lines (#516)', opts, () => browser.withPage(url(`?src=${MULTI}`), async (page) => {
  await page.waitFor('document.querySelector("#graph g.node")', 'the graph');
  const before = await page.evaluate(PROC_STATE);
  const LAYOUT = `JSON.stringify([...document.querySelectorAll("#graph g.process rect, #graph g.node")].map(e => { const b = e.tagName === "rect" ? e : e.querySelector("rect") || e; const t = e.getAttribute("transform"); return [t, b.getAttribute("x"), b.getAttribute("y")]; }))`;
  const layoutBefore = await page.evaluate(LAYOUT);
  assert.equal(before.cells, 0);
  assert.equal(before.summary, 0);
  const inner = await page.evaluate(`(() => { const names = new Set(d3.selectAll("#graph g.node").data().map(d => d.n.id));
    return d3.selectAll("#graph g.edge").data().filter(d => !d.frame && names.has(d.source) && names.has(d.target)).length; })()`);
  assert.ok(inner > 0, 'the process has arrows inside');
  await sw516(page, 'matrix');
  await page.waitFor(MATRIX_READY, 'the matrix');
  const m = await page.evaluate(PROC_STATE);
  assert.ok(m.cells > 0);
  assert.match(m.head, /^pid 4242 · \d+ nod/);
  assert.equal(m.summary, 0, 'a switched process has no show/hide summary');
  const insideNow = await page.evaluate(`(() => { const keys = new Set(d3.selectAll("#graph g.process").data().flatMap(d => d.process.nodes || []));
    const names = new Set(d3.selectAll("#graph g.matrix text.rowl").data());
    return d3.selectAll("#graph g.edge").data().filter(d => !d.frame && names.has(d.source) && names.has(d.target)).length; })()`);
  assert.equal(insideNow, 0, 'no arrow inside the matrix');
  await sw516(page, 'lines');
  await page.waitFor('!document.querySelector("#graph g.process g.matrix")', 'lines again');
  assert.deepEqual(await page.evaluate(PROC_STATE), before);
  assert.equal(await page.evaluate(LAYOUT), layoutBefore, 'the layout is the same after the round trip');
}));
// #519: an arrow label must not sit on the label of the frame it enters
test('matrix: no arrow label overlaps the label or the mode switch of a frame, in matrix and lines (#519)', opts, () => browser.withPage(url(`?src=${MULTI}`), async (page) => {
  await page.waitFor('document.querySelector("#graph g.node")', 'the graph');
  const MEASURE = `(() => {
    const box = e => { const r = e.getBoundingClientRect(); return [r.left, r.top, r.right, r.bottom]; };
    // the glyphs of the label, not its line box (see the #442 test above)
    const glyphs = t => {
      const [l, top, r] = box(t), cs = getComputedStyle(t), c = document.createElement('canvas').getContext('2d');
      c.font = cs.fontWeight + ' ' + cs.fontSize + ' ' + cs.fontFamily;
      const m = c.measureText(t.textContent), k = t.getScreenCTM().a, base = top + k * m.fontBoundingBoxAscent;
      return [l, base - k * m.actualBoundingBoxAscent, r, base + k * m.actualBoundingBoxDescent];
    };
    const frames = [...document.querySelectorAll('#graph g.process')].map(g => ({
      key: g.__data__.process.key, frame: box(g.querySelector('rect')), head: glyphs(g.querySelector('text.head')), mode: box(g.querySelector('text.mode')) }));
    const nodes = [...document.querySelectorAll('#graph g.node')].map(g => ({ id: g.__data__.n.id, r: box(g.querySelector('rect')) }));
    const arrows = [];
    for (const g of document.querySelectorAll('#graph g.edge')) {
      const d = g.__data__;
      if (d.quiet) continue;
      for (const [what, el] of [['text', g.querySelector('text')], ['pill', g.querySelector('rect.tpbg')]]) {
        if (!el || el.style.display === 'none' || !el.getBoundingClientRect().width) continue;
        arrows.push({ id: d.id, what, r: box(el), frame: d.frame || d.source.startsWith('frame:') || d.target.startsWith('frame:') });
      }
    }
    // where a label is drawn when nothing lifts it, against where it is
    const moved = [...document.querySelectorAll('#graph g.edge')].map(g => ({ id: g.__data__.id, y: +g.querySelector('text').getAttribute('y'), home: g.__data__.mid.y - 6 }))
      .filter(e => e.y !== e.home).map(e => e.id);
    return { frames, nodes, arrows, moved };
  })()`;
  const overlap = (a, b) => a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3];
  const check = async (mode) => {
    const { frames, arrows } = await page.evaluate(MEASURE);
    assert.ok(frames.length > 0 && arrows.length > 0, `${mode}: a frame and labelled arrows`);
    const hits = [];
    for (const f of frames) for (const a of arrows) for (const part of ['head', 'mode'])
      if (overlap(a.r, f[part])) hits.push(`${mode}: ${a.id} (${a.what} ${a.r.map(Math.round)}) over ${part} ${f[part].map(Math.round)}, frame ${f.frame.map(Math.round)}`);
    return hits;
  };
  // the labels of the lines may be spread (#566), but each stays near its arrow and is painted above the nodes
  const LABELS = `(() => [...document.querySelectorAll('#graph g.labeltop g.labelcopy')].map(c => {
    const e = c.__src.__data__, r = c.querySelector('text').getBoundingClientRect();
    const m = c.getScreenCTM(), nodes = [...document.querySelectorAll('#graph g.node')], top = document.querySelector('#graph g.labeltop');
    return { id: e.id, dy: Math.abs((r.top + r.bottom) / 2 - (e.mid.y * m.d + m.f)),
      above: nodes.every(n => n.compareDocumentPosition(top) & Node.DOCUMENT_POSITION_FOLLOWING) };
  }))()`;
  const labels = await page.evaluate(LABELS);
  assert.ok(labels.length > 0, 'labels in the labeltop layer');
  assert.deepEqual(labels.filter(l => l.dy > 60).map(l => l.id), [], 'every label is within 60 px of its arrow midpoint');
  assert.ok(labels.every(l => l.above), 'the label layer is painted after every node');
  const hits = await check('lines');
  await sw516(page, 'matrix');
  await page.waitFor(MATRIX_READY, 'the matrix');
  hits.push(...await check('matrix'));
  assert.deepEqual(hits, [], 'arrow labels cover the label of a frame');
  // the label of the arrow into the frame is lifted above the frame, over no node
  const m = await page.evaluate(MEASURE);
  const own = m.arrows.filter(a => a.frame && a.id.includes('/listener'));
  assert.ok(own.length > 0, 'the /listener arrow has a label');
  const frame = m.frames.find(f => f.key === own[0].id.split('|')[1]).frame;
  assert.ok(own.some(a => a.what === 'text') && own.some(a => a.what === 'pill'), 'the /listener arrow has a label and a pill');
  for (const a of own) {
    assert.ok(a.r[3] <= frame[1], `${a.what} of ${a.id} ends at ${a.r[3]}, the frame starts at ${frame[1]}`);
    for (const n of m.nodes) assert.ok(!overlap(a.r, n.r), `${a.what} of ${a.id} ${a.r.map(Math.round)} is on ${n.id} ${n.r.map(Math.round)}`);
  }
  // back to lines: no label moved
  await sw516(page, 'lines');
  await page.waitFor('!document.querySelector("#graph g.process g.matrix")', 'lines again');
  assert.deepEqual((await page.evaluate(LABELS)).filter(l => l.dy > 60 || !l.above).map(l => l.id), [], 'the labels of the lines are as near their arrows after the round trip');
}));
test('matrix: a cell of a non-dense matrix is selected by a click, and the panel lists its pairs (#516)', opts, () => browser.withPage(url(`?src=${MULTI}`), async (page) => {
  await page.waitFor('document.querySelector("#graph g.node")', 'the graph');
  await sw516(page, 'matrix');
  await page.waitFor(MATRIX_READY, 'the matrix');
  const id = await page.evaluate('d3.selectAll("#graph g.matrix g.cell").data()[0].id');
  await click(page, `#graph g.matrix g.cell[data-id="${id}"]`);
  await page.waitFor('document.querySelector("#panel .pair")', 'the panel');
  assert.deepEqual(await page.evaluate(SELECTED_CELLS), [id]);
}));
test('matrix: a frame of one node has no switch, a frame of several has one (#516)', opts, async () => {
  await browser.withPage(url(`?src=${MULTI}`), async (page) => {
    await page.waitFor('document.querySelector("#graph g.node")', 'the graph');
    const got = await page.evaluate(`d3.selectAll("#graph g.process").nodes().map(g => ({
      n: g.__data__.nodes, modes: g.querySelectorAll("text.mode").length }))`);
    assert.ok(got.length > 0);
    for (const g of got) assert.equal(g.modes, g.n > 1 ? 1 : 0);
  });
});
test('matrix: the head and the switch of a 2-node frame do not overlap, in lines and in matrix (#516)', opts, () => browser.withPage(url(`?src=${MULTI}`), async (page) => {
  await page.waitFor('document.querySelector("#graph g.node")', 'the graph');
  const boxes = () => page.evaluate(`(() => { const f = document.querySelector("#graph g.process");
    const r = e => { const b = e.getBBox(); return [b.x, b.x + b.width]; };
    return { head: r(f.querySelector("text.head")), mode: r(f.querySelector("text.mode")), frame: r(f.querySelector("rect")) }; })()`);
  const check = (b, what) => {
    assert.ok(b.head[1] <= b.mode[0], `${what}: head ${b.head} against switch ${b.mode}`);
    assert.ok(b.mode[1] <= b.frame[1], `${what}: switch inside the frame`);
  };
  check(await boxes(), 'lines');
  await sw516(page, 'matrix');
  await page.waitFor(MATRIX_READY, 'the matrix');
  check(await boxes(), 'matrix');
}));
test('matrix: the frame edges are those of ?inside=lines, and the cell title names the topics', opts, async () => {
  const doc = denseDoc();
  const FRAME = 'd3.selectAll("#graph g.edge").data().filter(d => d.frame).map(d => d.id).sort()';
  let matrixIds;
  await browser.withPage(url('?src=sample/sample.json'), async (page) => {
    await openDoc(page, doc, MATRIX_READY);
    matrixIds = await page.evaluate(FRAME);
    assert.ok(matrixIds.length > 0);
    const got = await page.evaluate(`(() => { const g = d3.selectAll("#graph g.matrix g.cell").nodes()[0];
      return { title: g.querySelector("title").textContent, topics: g.__data__.topics }; })()`);
    for (const topic of got.topics.slice(0, 12)) assert.ok(got.title.includes(topic), `${topic} in ${got.title}`);
  });
  await browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
    await openDoc(page, doc, DENSE_READY);
    assert.deepEqual(await page.evaluate(FRAME), matrixIds);
  });
});
test('matrix: a node selected by its row label dims the graph, by default and after expand and a switch back', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  await openDoc(page, denseDoc(), MATRIX_READY);
  const node = await page.evaluate('d3.selectAll("#graph g.matrix text.rowl").data()[0]');
  const dimmed = async () => {
    await page.evaluate(`(d3.selectAll("#graph g.matrix text.rowl").filter(id => id === ${JSON.stringify(node)}).node().dispatchEvent(new MouseEvent("click", {bubbles: true})), true)`);
    const r = await page.count('#graph .root.dim');
    await page.evaluate('(document.getElementById("graph").dispatchEvent(new MouseEvent("click", {bubbles: true})), true)');
    return r;
  };
  assert.equal(await dimmed(), 1);
  const sw = which => page.evaluate(`document.querySelector("#graph g.process text.mode tspan.${which}").dispatchEvent(new MouseEvent("click", {bubbles: true}))`);
  await sw('lines');
  await page.waitFor(DENSE_READY, 'lines');
  await clickSummary(page);   // expand
  await sw('matrix');
  await page.waitFor(MATRIX_READY, 'the matrix again');
  assert.equal(await dimmed(), 1);
}));
// ------------------------------------------------------------------ the fit stays put on every redraw (#507)
const IDENTITY = '{"k":1,"x":0,"y":0}';
const WHEEL = '(document.getElementById("graph").dispatchEvent(new WheelEvent("wheel", { deltaY: -300, clientX: 300, clientY: 300, bubbles: true, cancelable: true })), true)';
/** Zoom the graph with the wheel as a user does; resolves to the transform that was chosen. */
const userZoom = async (page) => {
  await page.evaluate(WHEEL);
  const chosen = await page.evaluate(TX);
  assert.notEqual(chosen, IDENTITY);
  return chosen;
};
const settle = () => new Promise(r => setTimeout(r, 300));
/** Open `doc` as the second document of "Compare…" and wait until the title says so. */
const compareDoc = (page, doc, until = 'true') => page.evaluate(`(async () => {
  const t = new DataTransfer(); t.items.add(new File([JSON.stringify(${JSON.stringify(doc)})], 'x.json'));
  const i = document.getElementById('file-diff'); i.files = t.files; i.dispatchEvent(new Event('change', {bubbles: true}));
  while (!(document.title.includes(' vs ') && ${until})) await new Promise(r => setTimeout(r, 20));
  return true;
})()`);
test('fit: a replay step keeps the zoom the user chose', replayOpts, () => browser.withPage(url(`?inside=lines&src=${REC}`), async (page) => {
  await atFrame(page, 0);
  const chosen = await userZoom(page);
  await page.click('#tl-next');
  await atFrame(page, 1);
  await settle();
  assert.equal(await page.evaluate(TX), chosen);
}));
// a node click goes through render, not setDocument: this guards the early return of fitOnce (fitPending is already
// false), not the fitPending condition of setDocument
test('fit: selecting a node keeps the zoom the user chose', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  await page.waitFor('document.querySelector("#graph g.node")', 'the graph');
  const chosen = await userZoom(page);
  const [id] = await page.evaluate(NODE_IDS);
  await clickNode(page, id);
  await page.waitFor('document.querySelector("#graph g.node.selected")', 'the node selected');
  await settle();
  assert.equal(await page.evaluate(TX), chosen);
}));
/** What is drawn lies inside the graph area (the box of the root group against the size of the svg). */
const FITS_AREA = `(() => { const svg = document.getElementById("graph"), b = svg.querySelector("g.root").getBBox();
  return b.x + b.width <= svg.clientWidth && b.y + b.height <= svg.clientHeight; })()`;
test('fit: opening another document (Open, Compare) fits it again, or resets to the identity when it fits', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  // the sample must fit the graph area and the dense document must not, whatever the fonts of the machine: set the window for each
  const roomy = () => small(page, 1600, 1000), tight = () => small(page, 1000, 700);
  const fitsArea = async what => assert.equal(await page.evaluate(FITS_AREA), true, `${what} must fit the graph area of this window for the test to mean anything`);
  await roomy();
  await page.waitFor('document.querySelector("#graph g.node")', 'the graph');
  await fitsArea('the sample');
  assert.equal(await page.evaluate(TX), IDENTITY);
  // Open: a wider graph is fitted, also over a zoom the user chose
  await tight();
  await openDoc(page, denseDoc(), DENSE_READY);
  const fitted = await page.evaluate(TX);
  assert.ok(await page.evaluate(K) < 1);
  await userZoom(page);
  await openDoc(page, denseDoc(), DENSE_READY);   // true already: wait for the fit itself
  await page.waitFor(`${TX} === ${JSON.stringify(fitted)}`, 'the same fit again');
  assert.equal(await page.evaluate(BOXES_IN_VIEW), true);
  // Open: a graph that fits is back at the identity transform
  await roomy();
  await openDoc(page, sample, 'document.querySelector("#graph g.node") && !document.querySelector("#graph g.process text.summary")');
  await fitsArea('the sample');
  assert.equal(await page.evaluate(TX), IDENTITY);
  // Compare: the same two cases
  await userZoom(page);
  await compareDoc(page, sample);
  await settle();
  await fitsArea('the sample');
  assert.equal(await page.evaluate(TX), IDENTITY);
  await openDoc(page, sample, 'document.querySelector("#graph g.node") && !document.title.includes(" vs ")');
  await tight();
  await compareDoc(page, denseDoc(), DENSE_READY);
  await page.waitFor(`${K} < 1`, 'the compared document fitted');
  assert.equal(await page.evaluate(BOXES_IN_VIEW), true);
}));
/** The header counts the topics of the document shown, whichever tab is open (only that tab is drawn). */
const HAS_TOPICS = doc => `document.getElementById("meta").textContent.includes(${JSON.stringify(`${doc.topics.length} topics`)})`;
test('fit: a document opened while the Table or the Problems tab is shown is fitted when the Graph is first shown', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  await small(page, 1000, 700);
  await page.waitFor('document.querySelector("#graph g.node")', 'the graph');
  for (const tab of ['table', 'problems']) {
    await openTab(page, 'graph');
    await openTab(page, tab);
    const was = await page.evaluate(TX);   // the sample's own fit (it leaves room for the legend, #566)
    await openDoc(page, denseDoc(), HAS_TOPICS(denseDoc()));
    assert.equal(await page.evaluate(TX), was, "not fitted while another tab is shown");
    await openTab(page, 'graph');
    await page.waitFor(`${K} < 1`, `the graph fitted after the ${tab} tab`);
    assert.equal(await page.evaluate(BOXES_IN_VIEW), true);
    // and a later redraw leaves it alone
    const fitted = await page.evaluate(TX);
    await setChecked(page, '#filter-internal', false);
    await settle();
    assert.equal(await page.evaluate(TX), fitted);
    await setChecked(page, '#filter-internal', true);
    await openDoc(page, sample, HAS_TOPICS(sample));
  }
}));
// ------------------------------------------------------------------ a matrix cell whose pairs were all removed (#514)
test('matrix: a cell of removed pairs only (mark -) lists the removed pairs as ghost cards in the panel', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const before = denseDoc();
  const gone = ['/t5', '/t9'];   // two inside arrows, each alone in its cell
  const after = denseDoc();
  after.topics = after.topics.filter(t => !gone.includes(t.topic));
  await openDoc(page, before, MATRIX_READY);
  await compareDoc(page, after, MATRIX_READY);
  await page.waitFor('document.querySelector("#graph g.matrix g.cell.del")', 'the removed cells');
  const cells = await page.evaluate('d3.selectAll("#graph g.matrix g.cell").data().filter(c => c.mark === "-").map(c => [c.id, c.pairs.length])');
  assert.equal(cells.length, gone.length);
  assert.ok(cells.every(([, n]) => n === 0), 'no live pair in a ghost-only cell');
  assert.equal(await page.count('#graph g.matrix g.cell.del'), gone.length);
  await click(page, `#graph g.matrix g.cell[data-id="${cells[0][0]}"]`);
  await page.waitFor('document.querySelector("#panel .pair")', 'the panel');
  assert.deepEqual(await page.evaluate(SELECTED_CELLS), [cells[0][0]]);
  assert.equal(await page.count('#panel .pair'), 1);
  assert.equal(await page.count('#panel .pair .change.removed'), 1);
  assert.match(await page.text('#panel .pair'), /^-\s*removed\s*\/t(5|9)\b/);
  assert.match(await page.text('#panel h2'), /→/);
  assert.match(await page.text('#panel'), /0 pair\(s\)/);
}));

// ------------------------------------------------------------------ topic junctions (#504)
const junctionUrl = () => url('?src=sample/junction.json');
test('junction: 2 writers x 3 readers is one point with 5 spokes, the topic named once, arrowheads toward the readers', opts, () => browser.withPage(junctionUrl(), async (page) => {
  assert.equal(await page.count('#graph g.junction'), 1);
  assert.equal(await page.evaluate('d3.selectAll("#graph g.junction").data()[0].id'), 'junction:/chatter');
  const ids = await page.evaluate(EDGE_IDS);
  assert.equal(ids.filter(id => id.startsWith('junction|/chatter|')).length, 5);
  assert.equal(ids.filter(id => /^\/talker_\d→\/listener_\d\|/.test(id)).length, 0, 'no direct /chatter arrow is left');
  // the topic name is printed once, at the junction; the spokes carry the transport pill only
  assert.equal(await page.evaluate('[...document.querySelectorAll("#graph text")].filter(t => t.textContent === "/chatter").length'), 1);
  assert.equal(await page.evaluate('[...document.querySelectorAll("#graph g.edge")].filter(g => g.__data__.junction).every(g => g.querySelector("tspan.tp") && !g.querySelector("tspan.topic"))'), true);
  // the arrowhead is on the reader side only: a spoke into the junction has no marker at all
  assert.equal(await page.evaluate('[...document.querySelectorAll("#graph g.edge")].filter(g => g.__data__.junction && g.__data__.dir === "out").every(g => !g.querySelector("path.main").hasAttribute("marker-end"))'), true);
  assert.equal(await page.evaluate('[...document.querySelectorAll("#graph g.edge")].filter(g => g.__data__.junction && g.__data__.dir === "in").every(g => /^url\\(#arrow-UDPv4\\)$/.test(g.querySelector("path.main").getAttribute("marker-end")))'), true);
  // the point lies in a gap: in no node box
  assert.equal(await page.evaluate('(() => { const j = d3.selectAll("#graph g.junction").data()[0]; return d3.selectAll("#graph g.node").data().some(d => j.x >= d.p.x && j.x <= d.p.x + 190); })()'), false);
  // the label is right above the dot
  assert.equal(await page.evaluate('(() => { const g = document.querySelector("#graph g.junction"); const t = g.querySelector("text").getBoundingClientRect(), c = g.querySelector("circle.dot").getBoundingClientRect(); return t.bottom <= c.top + 1 && Math.abs((t.left + t.right) / 2 - (c.left + c.right) / 2) < 2; })()'), true);
}));
test('junction: pills and the topic label clear each other and every node box', opts, () => browser.withPage(junctionUrl(), async (page) => {
  const CLEARANCE = `(() => {
    const box = el => { const b = el.getBoundingClientRect(); return { x: b.left, y: b.top, r: b.right, b: b.bottom }; };
    const hit = (a, b) => a.x < b.r && b.x < a.r && a.y < b.b && b.y < a.b;
    const spokes = [...document.querySelectorAll('#graph g.edge')].filter(g => g.__data__.junction);
    const pills = spokes.map(g => box(g.querySelector('rect.tpbg')));
    const nodes = [...document.querySelectorAll('#graph g.node rect')].map(box);
    const label = box(document.querySelector('#graph g.junction text'));
    const svg = box(document.getElementById('graph'));
    const bad = [];
    pills.forEach((p, i) => {
      pills.forEach((q, j) => { if (j > i && hit(p, q)) bad.push('pill ' + i + ' x pill ' + j); });
      nodes.forEach((n, j) => { if (hit(p, n)) bad.push('pill ' + i + ' x node ' + j); });
      if (hit(p, label)) bad.push('pill ' + i + ' x label');
    });
    nodes.forEach((n, j) => { if (hit(n, label)) bad.push('node ' + j + ' x label'); });
    if (label.x < svg.x || label.r > svg.r) bad.push('label clipped by the graph');
    // each pill lies on its own spoke: within reach of it
    const dist = (path, c) => {
      const cx = (c.x + c.r) / 2, cy = (c.y + c.b) / 2, m = path.getScreenCTM(), L = path.getTotalLength();
      let best = 1e9;
      for (let t = 0; t <= 1; t += 0.02) { const p = path.getPointAtLength(L * t); best = Math.min(best, Math.hypot(p.x * m.a + m.e - cx, p.y * m.d + m.f - cy)); }
      return best;
    };
    const paths = spokes.map(g => g.querySelector('path.main'));
    // (the pill sits just above the line, hence the 16 px reach)
    pills.forEach((c, i) => { if (dist(paths[i], c) > 16) bad.push('pill ' + i + ' is off its spoke'); });
    // no arrow is painted over a pill: the pills of the spokes are drawn in a layer after every arrow group
    const top = document.querySelector('#graph g.pilltop');
    if (!top || top.querySelectorAll('rect.tpbg').length !== spokes.length) bad.push('the pill layer is missing');
    else if ([...document.querySelectorAll('#graph g.edge')].some(g => !(g.compareDocumentPosition(top) & Node.DOCUMENT_POSITION_FOLLOWING))) bad.push('an arrow is painted over the pills');
    return { n: pills.length, bad };
  })()`;
  const r = await page.evaluate(CLEARANCE);
  assert.equal(r.n, 5);
  assert.deepEqual(r.bad, []);
  // the same with a much wider font: the layout must not depend on the metrics of the machine (CI fonts differ)
  await page.evaluate(`(() => { const s = document.createElement('style'); s.textContent = '#graph text { font-family: monospace !important; letter-spacing: 1.5px !important; }'; document.head.appendChild(s); })()`);
  await click(page, '#width-bytes');
  await click(page, '#width-bytes');
  const w = await page.evaluate(CLEARANCE);
  assert.equal(w.n, 5);
  assert.deepEqual(w.bad, []);
}));
test('junction: the warning of one pair marks the junction and the two spokes of its endpoints', opts, () => browser.withPage(junctionUrl(), async (page) => {
  assert.equal(await page.count('#graph g.junction.warn'), 1);
  const warned = await page.evaluate('[...document.querySelectorAll("#graph g.edge.warn")].map(g => g.__data__.id).sort()');
  assert.equal(warned.length, 2, warned.join(' '));
  assert.ok(warned.every(id => id.startsWith('junction|/chatter|')), warned.join(' '));
  assert.deepEqual(warned.map(id => id.split('|')[3]).sort(), ['in', 'out']);
}));
test('junction: sample.json and shm_split.json draw no junction, the arrows are the scene edges', opts, async () => {
  for (const name of ['sample.json', 'shm_split.json']) {
    await browser.withPage(url(`?src=sample/${name}`), async (page) => {
      const edges = S.sceneEdges(scene(load(name), filter()));
      assert.equal(S.junctionEdges(edges), edges, name);
      assert.equal(await page.count('#graph g.junction'), 0, name);
      assert.deepEqual(await page.evaluate(EDGE_IDS), edges.map(e => e.id).sort(), name);
    });
  }
});
test('junction: a click on the dot selects the topic, dims the rest and draws nothing again', opts, () => browser.withPage(junctionUrl(), async (page) => {
  const ids = await page.evaluate(EDGE_IDS);
  // a graph that is drawn again would lose the mark on its element
  await page.evaluate('document.querySelector("#graph g.junction").__kept = true');
  await clickDatum(page, '#graph g.junction', 'd.id', 'junction:/chatter');
  await page.waitFor('document.querySelector("#graph g.junction.selected")', 'the selected junction');
  assert.equal(await page.evaluate('!!document.querySelector("#graph g.junction").__kept'), true, 'a selection does not render the graph again');
  assert.deepEqual(await page.evaluate(EDGE_IDS), ids);
  assert.equal(await page.text('#panel h2'), '/chatter');
  assert.equal(await page.evaluate('document.querySelectorAll("#panel .pair").length'), 6);
  assert.equal(await page.evaluate('!!document.querySelector("#graph .dim")'), true);
  assert.equal(await page.count('#graph g.edge.focus'), 5);
  // a click on the background deselects
  await page.evaluate('document.getElementById("graph").dispatchEvent(new MouseEvent("click", {bubbles: true}))');
  await page.waitFor('!document.querySelector("#graph g.junction.selected")', 'the junction deselected');
}));
test('junction: a pill copy dims and highlights like its spoke and lets clicks through to the graph', opts, () => browser.withPage(junctionUrl(), async (page) => {
  const SAME = `(() => [...document.querySelectorAll('#graph g.pilltop g.pillcopy')].map(c => {
    const src = c.__src, r = c.querySelector('rect.tpbg'), s = src.querySelector('rect.tpbg');
    return { n: getComputedStyle(c).opacity + '/' + getComputedStyle(r).opacity === getComputedStyle(src).opacity + '/' + getComputedStyle(s).opacity,
      cls: c.getAttribute('class').replace('pillcopy', '').trim() === src.getAttribute('class').replace('edge', '').trim() };
  }))()`;
  const check = async (what) => {
    const r = await page.evaluate(SAME);
    assert.equal(r.length, 5, what);
    assert.ok(r.every(x => x.n && x.cls), what + ' ' + JSON.stringify(r));
  };
  await check('at rest');
  // the junction selected: the whole graph dims, the spokes stay in focus
  await clickDatum(page, '#graph g.junction', 'd.id', 'junction:/chatter');
  await page.waitFor('document.querySelector("#graph g.junction.selected")', 'the selected junction');
  assert.equal(await page.evaluate('!!document.querySelector("#graph .dim")'), true);
  await check('junction selected');
  // a spoke selected
  const spoke = await page.evaluate('d3.selectAll("#graph g.edge").data().find(d => d.junction).id');
  await clickEdge(page, spoke);
  await page.waitFor('document.querySelector("#graph g.edge.selected")', 'the selected spoke');
  await check('spoke selected');
  // the copies take no pointer events, so a click on a pill reaches what the pill covered, as before the copies
  assert.equal(await page.evaluate('getComputedStyle(document.querySelector("#graph g.pilltop rect.tpbg")).pointerEvents'), 'none');
}));
test('junction: the rows of the topic are selected in the table, the others are not', opts, () => browser.withPage(junctionUrl(), async (page) => {
  await clickDatum(page, '#graph g.junction', 'd.id', 'junction:/chatter');
  await page.waitFor('document.querySelector("#graph g.junction.selected")', 'the selected junction');
  await page.click('.tab[data-view="table"]');
  await page.waitFor('document.querySelector("#pairs-body tr")', 'the table');
  assert.equal(await page.count('#pairs-body tr.selected'), 6);
  const spokePairs = 'new Set(d3.selectAll("#graph g.edge").data().filter(d => d.junction).flatMap(d => d.pairs.map(p => p.id)))';
  assert.deepEqual(await page.evaluate(SELECTED_PAIRS), await page.evaluate(`[...${spokePairs}].sort()`));
  assert.equal(await page.evaluate(`d3.selectAll("#pairs-body tr:not(.topic):not(.selected)").data().some(d => ${spokePairs}.has(d.id))`), false);
}));
test('junction: a spoke selects its pairs, the panel names the topic and the node with the direction', opts, () => browser.withPage(junctionUrl(), async (page) => {
  const spokes = await page.evaluate('d3.selectAll("#graph g.edge").data().filter(d => d.junction).map(d => ({ id: d.id, dir: d.dir, n: d.pairs.length }))');
  const out = spokes.find(d => d.dir === 'out');
  const inn = spokes.find(d => d.dir === 'in');
  assert.equal(out.n, 3);   // a writer reaches the three readers
  assert.equal(inn.n, 2);   // a reader is reached by the two writers
  await clickEdge(page, out.id);
  await page.waitFor('document.querySelector("#graph g.edge.selected")', 'the selected spoke');
  assert.match(await page.text('#panel h2'), /^\S+ → \/chatter$/);
  assert.equal(await page.evaluate('document.querySelectorAll("#panel .pair").length'), out.n);
  await clickEdge(page, inn.id);
  await page.waitFor('document.querySelector("#graph g.edge.selected")', 'the selected spoke');
  assert.match(await page.text('#panel h2'), /^\/chatter → \S+$/);
  assert.equal(await page.evaluate('document.querySelectorAll("#panel .pair").length'), inn.n);
}));
// the marks of a warning are amber and a triangle, those of an error stay red and square
const markStyle = `(() => {
  const css = (q, p) => { const e = document.querySelector(q); return e ? getComputedStyle(e)[p] : null; };
  const probe = document.createElement('i'); document.body.append(probe);
  const color = v => { probe.style.color = 'var(' + v + ')'; return getComputedStyle(probe).color; };
  const warnEdge = d3.selectAll('#graph g.edge.warn').filter(d => d.pairs.some(vp => vp.pair.warnings.includes('no-traffic-observed'))).select('path.halo').node();
  const warnEdgeStroke = warnEdge ? getComputedStyle(warnEdge).stroke : null;
  const out = { amber: color('--lvl-warning'), red: color('--warn'),
    badgeBg: css('#panel .badge.warn', 'backgroundColor'), badgeClip: css('#panel .badge.warn', 'clipPath'),
    haloStroke: warnEdgeStroke,
    haloError: document.querySelectorAll('#graph g.edge.warn-error').length,
    sw: css('#legend .sw.warn', 'borderTopColor'), swError: css('#legend .sw.warn-error', 'borderTopColor') };
  probe.remove(); return out;
})()`;
test('warning marks: a warning pair has an amber triangle badge and an amber halo (legend: warning, error)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const internal = await page.render();
  await setChecked(page, '#filter-internal', false);
  await page.waitForRender(internal, 'the internal topics');
  await selectPair(page, sample, p => p.warnings.length > 0, filter({ hideInternal: false }));
  const m = await page.evaluate(markStyle);
  assert.notEqual(m.amber, m.red);
  assert.equal(m.badgeBg, m.amber);
  assert.match(m.badgeClip, /polygon/);
  assert.equal(m.haloStroke, m.amber);
  assert.equal(m.haloError, 0);
  assert.equal(await page.count('#panel .badge.warn.warn-error'), 0);
  assert.equal(m.sw, m.amber);
  assert.equal(m.swError, m.red);
}));
test('warning marks: an error pair keeps the red square badge and the red halo', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const doc = JSON.parse(JSON.stringify(sample));
  doc.reason_code_severities['no-traffic-observed'] = 'error';
  const shown = await page.render();
  await dropDocument(page, doc);
  await page.waitForRender(shown, 'the document with an error');
  const internal = await page.render();
  await setChecked(page, '#filter-internal', false);
  await page.waitForRender(internal, 'the internal topics');
  await selectPair(page, doc, p => p.warnings.includes('no-traffic-observed'), filter({ hideInternal: false }));
  const m = await page.evaluate(markStyle);
  assert.equal(await page.count('#panel .badge.warn.warn-error'), 1);
  assert.equal(m.badgeBg, m.red);
  assert.equal(m.badgeClip, 'none');
  assert.ok(m.haloError > 0);
  assert.equal(m.haloStroke, m.red);
}));
// the cascade of the marks: amber for a warning, red for an error, and a selection or a diff mark still wins over both
test('warning marks: cell frame, junction halo and halo colors by class; selected and diff marks win over an error', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  const got = await page.evaluate(`(() => {
    const NS = 'http://www.w3.org/2000/svg';
    const root = document.querySelector('#graph');
    const probe = document.createElement('i'); document.body.append(probe);
    const color = v => { probe.style.color = v; return getComputedStyle(probe).color; };
    const mk = (path, cls) => { // path: [[tag, class], ...] innermost last
      const els = path.map(([tag, c]) => { const e = document.createElementNS(NS, tag); if (c) e.setAttribute('class', c); return e; });
      els.forEach((e, i) => (i ? els[i - 1] : root).append(e));
      return els[els.length - 1];
    };
    const cell = cls => mk([['g', 'process'], ['g', 'matrix'], ['g', 'cell ' + cls], ['rect']]);
    const halo = (g, cls) => mk([['g', g + ' ' + cls], ['path', 'halo']]);
    const stroke = e => getComputedStyle(e).stroke;
    const out = {
      amber: color('var(--lvl-warning)'), red: color('var(--warn)'), accent: color('var(--accent)'),
      green: color('#1a7f37'), orange: color('#bf8700'), shm: color('var(--c-shm)'), ds: color('var(--c-ds)'),
      cellWarn: stroke(cell('warn')), cellError: stroke(cell('warn warn-error')),
      cellSel: stroke(cell('warn warn-error selected')), cellAdd: stroke(cell('warn warn-error add')),
      cellChg: stroke(cell('warn warn-error chg')),
      edgeWarn: stroke(halo('edge', 'warn')), edgeError: stroke(halo('edge', 'warn warn-error')),
      edgeAdded: stroke(halo('edge', 'warn warn-error added')), edgeChanged: stroke(halo('edge', 'warn warn-error changed')),
      juncWarn: getComputedStyle(mk([['g', 'junction warn'], ['circle', 'halo']])).stroke,
      juncError: getComputedStyle(mk([['g', 'junction warn warn-error'], ['circle', 'halo']])).stroke };
    probe.remove(); return out;
  })()`);
  assert.notEqual(got.amber, got.red);
  assert.equal(got.cellWarn, got.amber);
  assert.equal(got.cellError, got.red);
  assert.equal(got.cellSel, got.accent);
  assert.equal(got.cellAdd, got.green);
  assert.equal(got.cellChg, got.orange);
  assert.equal(got.edgeWarn, got.amber);
  assert.equal(got.edgeError, got.red);
  assert.equal(got.edgeAdded, got.shm);
  assert.equal(got.edgeChanged, got.ds);
  assert.equal(got.juncWarn, got.amber);
  assert.equal(got.juncError, got.red);
}));

// ------------------------------------------------------------------ zoom LOD (#505)
const SHOWN_LABELS = `[...document.querySelectorAll('#graph g.edge text, #graph g.junction text, #graph g.pilltop g.pillcopy, #graph g.labeltop g.labelcopy')]
  .filter(t => getComputedStyle(t).visibility !== 'hidden').length`;
const WHEEL_BY = dy => `(document.getElementById("graph").dispatchEvent(new WheelEvent("wheel", { deltaY: ${dy}, clientX: 300, clientY: 300, bubbles: true, cancelable: true })), true)`;
test('lod: zoomed out below LOD_LABEL_K the labels are hidden, the selected edge keeps its own, zooming back restores them', opts, () => browser.withPage(url('?inside=lines&src=sample/sample.json'), async (page) => {
  await page.waitFor('document.querySelectorAll("#graph g.edge").length > 0', 'the graph');
  const full = await page.evaluate(SHOWN_LABELS);
  assert.ok(full > 0);
  assert.equal(await page.evaluate('document.getElementById("graph").classList.contains("lod-far")'), false);
  await page.evaluate(WHEEL_BY(600));   // 2^-1.2 = 0.43
  await page.waitFor('document.getElementById("graph").classList.contains("lod-far")', 'lod-far');
  assert.ok(await page.evaluate('d3.zoomTransform(document.getElementById("graph")).k') < S.LOD_LABEL_K);
  assert.equal(await page.evaluate(SHOWN_LABELS), 0);
  await page.evaluate(`(() => { const el = d3.selectAll('#graph g.edge').filter(d => !d.junction).node();
    el.dispatchEvent(new MouseEvent('click', {bubbles: true})); return true; })()`);
  await page.waitFor('document.querySelector("#graph g.edge.selected")', 'a selected edge');
  assert.equal(await page.evaluate(`[...document.querySelectorAll('#graph g.labelcopy.selected text')].filter(t => getComputedStyle(t).visibility !== 'hidden').length`), 1);
  assert.equal(await page.evaluate(`[...document.querySelectorAll('#graph g.edge:not(.selected) text, #graph g.labelcopy:not(.selected) text')].filter(t => getComputedStyle(t).visibility !== 'hidden').length`), 0);
  await page.evaluate(WHEEL_BY(-600));
  await page.waitFor('!document.getElementById("graph").classList.contains("lod-far")', 'labels back');
  assert.equal(await page.evaluate(SHOWN_LABELS), full);
}));
test('lod: a selected or hovered spoke keeps its label and pill (the pill copy), the others stay hidden', opts, () => browser.withPage(junctionUrl(), async (page) => {
  await page.waitFor('document.querySelectorAll("#graph g.pilltop g.pillcopy").length > 0', 'the pill copies');
  await page.evaluate(WHEEL_BY(600));
  await page.waitFor('document.getElementById("graph").classList.contains("lod-far")', 'lod-far');
  const COPIES = `[...document.querySelectorAll('#graph g.pilltop g.pillcopy')].filter(c => getComputedStyle(c).visibility !== 'hidden').length`;
  assert.equal(await page.evaluate(COPIES), 0);
  // hover: the pill layer ignores the pointer, the edge group tells its copy
  await page.evaluate(`d3.selectAll('#graph g.edge').filter(d => d.junction).node().dispatchEvent(new MouseEvent('mouseenter'))`);
  assert.equal(await page.evaluate(COPIES), 1);
  await page.evaluate(`d3.selectAll('#graph g.edge').filter(d => d.junction).node().dispatchEvent(new MouseEvent('mouseleave'))`);
  assert.equal(await page.evaluate(COPIES), 0);
  await page.evaluate(`d3.selectAll('#graph g.edge').filter(d => d.junction).node().dispatchEvent(new MouseEvent('click', {bubbles: true}))`);
  await page.waitFor('document.querySelector("#graph g.edge.selected")', 'a selected spoke');
  assert.equal(await page.evaluate(COPIES), 1);
}));
test('lod: a redraw while zoomed out still measures the pills, so they are not collapsed after zooming back', opts, () => browser.withPage(junctionUrl(), async (page) => {
  await page.waitFor('document.querySelectorAll("#graph g.edge").length > 0', 'the graph');
  const WIDTHS = `[...document.querySelectorAll('#graph g.edge rect.tpbg, #graph g.pillcopy rect.tpbg')].filter(r => r.style.display !== 'none').map(r => Number(r.getAttribute('width')))`;
  const before = await page.evaluate(WIDTHS);
  assert.ok(before.length > 0 && before.every(w => w > 16));
  await page.evaluate(WHEEL_BY(600));
  await page.waitFor('document.getElementById("graph").classList.contains("lod-far")', 'lod-far');
  const r = await page.render();
  await typeFilter(page, 'filter-topic', '(');   // an unparseable regex filters nothing but redraws
  await page.waitForRender(r, 'the redraw while zoomed out');
  const near = (a) => a.length === before.length && a.every((w, i) => Math.abs(w - before[i]) < 1);   // the measure differs by sub-pixels with the zoom
  assert.ok(near(await page.evaluate(WIDTHS)));
  await page.evaluate(WHEEL_BY(-600));
  await page.waitFor('!document.getElementById("graph").classList.contains("lod-far")', 'labels back');
  assert.ok(near(await page.evaluate(WIDTHS)));
}));
test('lod: a junction keeps its name when selected or hovered while zoomed out', opts, () => browser.withPage(junctionUrl(), async (page) => {
  await page.waitFor('document.querySelectorAll("#graph g.junction").length > 0', 'the junction');
  await page.evaluate(WHEEL_BY(600));
  await page.waitFor('document.getElementById("graph").classList.contains("lod-far")', 'lod-far');
  const NAMES = `[...document.querySelectorAll('#graph g.junction text')].filter(t => getComputedStyle(t).visibility !== 'hidden').length`;
  assert.equal(await page.evaluate(NAMES), 0);
  await page.evaluate(`document.querySelector('#graph g.junction').dispatchEvent(new MouseEvent('click', {bubbles: true}))`);
  await page.waitFor('document.querySelector("#graph g.junction.selected")', 'the junction selected');
  assert.equal(await page.evaluate(NAMES), 1);
}));

test('merged: ?src= a merged document shows the hosts band and the Merged table', opts, () => browser.withPage(url('?src=fixtures/hosts/expected/a.merged.json'), async (page) => {
  const doc = JSON.parse(fs.readFileSync(path.join(__dirname, '..', '..', 'test', 'fixtures', 'hosts', 'expected', 'a.merged.json'), 'utf8'));
  await page.waitFor('document.querySelectorAll("#merged-body tr").length > 0', 'the Merged table');
  assert.equal(await page.evaluate('document.querySelectorAll("#merged-body tr").length'), doc.pairs.length);
  assert.deepEqual(await page.evaluate('[...document.querySelectorAll("#hosts .host")].map(b => b.dataset.host)'), doc.hosts.map(h => h.id));
  assert.equal(await page.evaluate(hidden('hosts')), false);
  assert.equal(await page.evaluate(hidden('merged-tab')), false);
  assert.equal(await page.evaluate(hidden('graph-view')), true);
}));

test('merged: opening a schema 1 document after a merged one hides the hosts band and the Merged tab', opts, () => browser.withPage(url('?src=fixtures/hosts/expected/a.merged.json'), async (page) => {
  const doc = JSON.parse(fs.readFileSync(path.join(__dirname, '..', '..', 'test', 'fixtures', 'hosts', 'expected', 'a.merged.json'), 'utf8'));
  await page.waitFor('document.querySelectorAll("#merged-body tr").length > 0', 'the Merged table');
  assert.equal(await page.evaluate(hidden('hosts')), false);
  await openDoc(page, doc.hosts.find(h => h.document).document, `!document.getElementById("graph-view").hasAttribute("hidden")`);
  assert.equal(await page.evaluate(hidden('hosts')), true);
  assert.equal(await page.evaluate(hidden('merged-tab')), true);
  assert.equal(await page.evaluate(hidden('merged-view')), true);
}));

test('merged: a host chip shows that host document in the existing views, and the way back to Merged', opts, () => browser.withPage(url('?src=fixtures/hosts/expected/a.merged.json'), async (page) => {
  const doc = JSON.parse(fs.readFileSync(path.join(__dirname, '..', '..', 'test', 'fixtures', 'hosts', 'expected', 'a.merged.json'), 'utf8'));
  const ROWS = 'document.querySelectorAll("#merged-body tr").length';
  await page.waitFor(`${ROWS} > 0`, 'the Merged table');
  await page.evaluate('document.querySelector("#merged-body tr").click()');
  await page.waitFor('document.querySelectorAll("#panel .mview").length >= 2', 'the views in the side panel');
  const host = doc.hosts.find(h => h.document).id;
  await page.evaluate(`document.querySelector('#hosts .host[data-host=${JSON.stringify(host)}]').click()`);
  await page.waitFor('document.getElementById("merged-view").hasAttribute("hidden") && !document.getElementById("graph-view").hasAttribute("hidden")', 'the host graph');
  assert.equal(await page.evaluate(hidden('merged-tab')), false);
  await page.evaluate('document.querySelector(".tab[data-view=table]").click()');
  await page.waitFor('document.querySelectorAll("#pairs-body tr").length > 0', 'the host table rows');
  await page.evaluate('document.getElementById("merged-tab").click()');
  await page.waitFor(`${ROWS} === ${doc.pairs.length}`, 'the Merged table again');
  await page.evaluate(`document.querySelector('#hosts .host[data-host=${JSON.stringify(host)}]').click()`);
  await page.evaluate(`document.querySelector('#hosts .host[data-host=${JSON.stringify(host)}]').click()`);
  await page.waitFor(`${ROWS} === ${doc.pairs.length}`, 'back by the same chip');
}));


// ------------------------------------------------------------------ keyboard (#566)

// a real key press first, so the browser treats the focus() that follows as keyboard focus (:focus-visible)
const keydown = async (page, selector, key) => {
  for (const type of ['rawKeyDown', 'keyUp']) await page.send('Input.dispatchKeyEvent', { type, key: 'Shift', code: 'ShiftLeft', windowsVirtualKeyCode: 16 });
  return page.evaluate(`(() => {
  const el = document.querySelector(${JSON.stringify(selector)});
  el.focus();
  el.dispatchEvent(new KeyboardEvent('keydown', {key: ${JSON.stringify(key)}, bubbles: true, cancelable: true}));
  return true;
})()`);
};

test('keyboard: the tabs are a tablist, ArrowRight moves and activates, aria-selected follows (#566)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  assert.equal(await page.evaluate('document.querySelector("nav.tabs").getAttribute("role")'), 'tablist');
  assert.equal(await page.count('.tab[role=tab]'), 4);
  assert.equal(await page.evaluate('document.querySelector(".tab[data-view=graph]").getAttribute("aria-selected")'), 'true');
  assert.equal(await page.evaluate('document.querySelector(".tab[data-view=table]").getAttribute("tabindex")'), '-1');
  const before = await page.render();
  await keydown(page, '.tab[data-view=graph]', 'ArrowRight');
  await page.waitForRender(before, 'the table tab');
  assert.equal(await page.evaluate('document.querySelector(".tab[data-view=table]").getAttribute("aria-selected")'), 'true');
  assert.equal(await page.evaluate('document.querySelector(".tab[data-view=graph]").getAttribute("aria-selected")'), 'false');
  assert.equal(await page.evaluate('document.querySelector(".tab[data-view=table]").getAttribute("tabindex")'), '0');
  assert.equal(await page.evaluate('document.activeElement.dataset.view'), 'table');
  assert.equal(await page.evaluate(hidden('table-view')), false);
  assert.equal(await page.evaluate('document.getElementById("table-view").getAttribute("aria-labelledby")'), 'table-tab');
}));

test('keyboard: a Pairs row is focusable and Enter selects it (#566)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  await page.evaluate('document.querySelector(".tab[data-view=table]").click()');
  await page.waitFor('document.querySelectorAll("#pairs-body tr:not(.topic)").length > 0', 'the rows');
  assert.equal(await page.evaluate('document.querySelector("#pairs-body tr:not(.topic)").tabIndex'), 0);
  const before = await page.render();
  await keydown(page, '#pairs-body tr:not(.topic)', 'Enter');
  await page.waitForRender(before, 'the row panel');
  assert.equal(await page.count('#panel .panel-empty'), 0);
  assert.equal(await page.count('#pairs-body tr[aria-selected=true]'), 1);
}));

test('keyboard: a graph arrow is focusable and Enter opens its panel (#566)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  assert.equal(await page.evaluate('document.querySelector("#graph g.edge").tabIndex'), 0);
  assert.equal(await page.evaluate('document.querySelector("#graph g.edge").getAttribute("role")'), 'button');
  assert.match(await page.evaluate('document.querySelector("#graph g.edge").getAttribute("aria-label")'), /: .* → /);
  assert.equal(await page.evaluate('document.querySelector("#graph g.node").tabIndex'), 0);
  const before = await page.render();
  await keydown(page, '#graph g.edge', 'Enter');
  await page.waitForRender(before, 'the edge panel');
  assert.equal(await page.count('#graph g.edge.selected'), 1);
  assert.equal(await page.count('#panel .panel-empty'), 0);
}));

test('keyboard: tabs Home/End, Space on a Pairs row, Enter on a group row toggles aria-expanded (#566)', opts, () => browser.withPage(url('?src=sample/sample.json'), async (page) => {
  let before = await page.render();
  await keydown(page, '.tab[data-view=graph]', 'End');
  await page.waitForRender(before, 'the last tab');
  const tabs = await page.evaluate('[...document.querySelectorAll(".tab")].filter(t => !t.hidden).map(t => t.dataset.view)');
  assert.equal(await page.evaluate('document.activeElement.dataset.view'), tabs[tabs.length - 1]);
  before = await page.render();
  await keydown(page, `.tab[data-view=${tabs[tabs.length - 1]}]`, 'Home');
  await page.waitForRender(before, 'the first tab');
  assert.equal(await page.evaluate('document.activeElement.dataset.view'), tabs[0]);
  await page.evaluate('document.querySelector(".tab[data-view=table]").click()');
  await page.waitFor('document.querySelectorAll("#pairs-body tr:not(.topic)").length > 0', 'the rows');
  before = await page.render();
  await keydown(page, '#pairs-body tr:not(.topic)', ' ');
  await page.waitForRender(before, 'the row panel');
  assert.equal(await page.count('#pairs-body tr[aria-selected=true]'), 1);
  // ArrowDown moves to the next row and the focus survives a re-render
  await keydown(page, '#pairs-body tr', 'ArrowDown');
  assert.equal(await page.evaluate('document.activeElement === document.querySelectorAll("#pairs-body tr")[1]'), true);
  const g = '#pairs-body tr[aria-expanded]';
  assert.ok(await page.count(g) > 0, 'the sample has a group row');
  const was = await page.evaluate(`document.querySelector(${JSON.stringify(g)}).getAttribute('aria-expanded')`);
  before = await page.render();
  await keydown(page, g, 'Enter');
  await page.waitForRender(before, 'the group toggled');
  assert.notEqual(await page.evaluate(`document.querySelector(${JSON.stringify(g)}).getAttribute('aria-expanded')`), was);
}));

/** A real mouse press on the element, so the browser focuses it the way a click does. */
const mouseClick = async (page, selector) => {
  const p = await page.evaluate(`(() => { const r = document.querySelector(${JSON.stringify(selector)}).getBoundingClientRect(); return {x: r.left + r.width / 2, y: r.top + r.height / 2}; })()`);
  for (const type of ['mousePressed', 'mouseReleased']) await page.send('Input.dispatchMouseEvent', { type, ...p, button: 'left', clickCount: 1 });
};

test('keyboard: a tab focused by the mouse leaves the arrows to the timeline; one focused by keys takes them (#566)', replayOpts, () => browser.withPage(url(`?src=${REC}`), async (page) => {
  await atFrame(page, 0);
  await mouseClick(page, '.tab[data-view=table]');
  await page.waitFor('document.querySelector(".tab[data-view=table]").getAttribute("aria-selected") === "true"', 'the table tab');
  await page.evaluate('document.activeElement.dispatchEvent(new KeyboardEvent("keydown", {key: "ArrowRight", bubbles: true, cancelable: true})), true');
  await atFrame(page, 1);
  assert.equal(await page.evaluate('document.querySelector(".tab[data-view=table]").getAttribute("aria-selected")'), 'true');
  // a keyboard-focused tab switches the tab and the frame stays
  await keydown(page, '.tab[data-view=table]', 'ArrowRight');
  await page.waitFor('document.querySelector(".tab[data-view=table]").getAttribute("aria-selected") === "false"', 'the next tab');
  assert.ok((await page.text('#tl-label')).includes(`2 / ${recording.rec.frames}`));
}));

// ------------------------------------------------------------------ narrow screens (#566)
const RECT = sel => `(() => { const r = document.querySelector(${JSON.stringify(sel)}).getBoundingClientRect(); return { left: r.left, right: r.right, top: r.top, bottom: r.bottom, width: r.width }; })()`;
for (const [w, h] of [[390, 844], [768, 1000], [1280, 800]]) {
  const narrow = w < 900;
  test(`narrow: ${w}x${h} the detail pane ${narrow ? 'is collapsed while nothing is selected and sits under the view once selected' : 'stays beside the view'}`, opts, () => browser.withPage(url('?src=sample/sample_all.json'), async page => {
    await small(page, w, h);
    await page.waitFor('document.querySelector("#graph g.node")', 'the graph');
    await setChecked(page, '#filter-internal', false);   // a tall table: the last row starts behind the panel without revealSelectedRows
    const graph = await page.evaluate(RECT('#graph-view'));
    if (narrow) {
      assert.ok(graph.width >= 0.9 * w, `graph width ${graph.width} of ${w}`);
      assert.equal(await page.evaluate(`getComputedStyle(document.getElementById("panel")).display`), 'none');
      assert.equal(await page.evaluate(`getComputedStyle(document.getElementById("panel-resize")).display`), 'none');
    } else {
      assert.ok(graph.width < 0.9 * w);
    }
    await page.click('[data-view=table]');
    await page.waitFor('document.querySelector("#pairs-body tr")', 'the table rows');
    const table = await page.evaluate(RECT('#table-view'));
    if (narrow) assert.ok(table.width >= 0.9 * w, `table width ${table.width} of ${w}`);
    assert.deepEqual((await page.evaluate(HEADERS)).filter(Boolean).slice(0, 2), ['Topic', 'Transport']);
    const rowCount = await page.evaluate(`document.querySelectorAll('#pairs-body tr:not(.topic)').length`);
    if (narrow) assert.ok(rowCount >= 20, `a tall table (${rowCount} rows)`);
    const last = await page.evaluate(`(() => { const rows = [...document.querySelectorAll('#pairs-body tr:not(.topic)')]; rows.forEach((r, i) => r.dataset.t566 = i); return rows.length - 1; })()`);
    await page.click(`#pairs-body tr[data-t566="${narrow ? last : 0}"]`);
    await page.waitFor('document.querySelector("#panel h2")', 'the panel');
    const main = await page.evaluate(RECT('#table-view'));
    if (narrow) {
      await page.waitFor(`(() => { const r = document.querySelector('#pairs-body tr[aria-selected=true]').getBoundingClientRect(), v = document.querySelector('#table-view').getBoundingClientRect(); return r.top >= v.top - 1 && r.bottom <= v.bottom + 1; })()`, 'the selected row inside the view');
    }
    const panel = await page.evaluate(RECT('#panel'));
    assert.ok(panel.width > 0 && panel.bottom > panel.top, 'the panel is visible');
    if (narrow) {
      assert.ok(panel.top < h, `panel top ${panel.top} inside the viewport ${h}`);
      assert.ok(panel.bottom <= h + 1, `panel bottom ${panel.bottom} inside the viewport ${h}`);
      assert.ok(panel.bottom - panel.top >= 0.3 * h, `panel height ${panel.bottom - panel.top} of ${h}`);
      assert.ok(main.bottom - main.top >= 0.4 * h, `view height ${main.bottom - main.top} of ${h}`);
      assert.ok(panel.top >= main.bottom - 1, `panel top ${panel.top} under the view bottom ${main.bottom}`);
      assert.ok(panel.width >= 0.9 * w);
    } else {
      assert.ok(panel.left >= main.right - 1, 'the panel is beside the view');
    }
  }));
}
test('narrow: the simple table has Transport and Verdict right after Topic', opts, withSimple('?src=sample/sample.json', async (page) => {
  await page.click('[data-view=table]');
  assert.deepEqual((await page.evaluate(HEADERS)).slice(0, 3), ['Topic', 'Transport', 'Verdict']);
}));

test('graph: edge labels do not overlap, sample_all with the internal topics shown (#566)', opts, async () => {
  const page = await browser.open(null);
  try {
    await page.send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false });
    await page.goto(url('?src=sample/sample_all.json'));
    const before = await page.render();
    await setChecked(page, '#filter-internal', false);
    await page.waitForRender(before, 'the internal topics to render');
    const n = await page.evaluate(`(() => {
      // the edge labels (the pill is the transport tspan) and the names of the junctions
      const r = [...document.querySelectorAll('g.edge text, g.junction text')].filter(t => t.textContent !== '').map(t => t.getBoundingClientRect());
      let hits = 0;
      for (let i = 0; i < r.length; i++) for (let j = i + 1; j < r.length; j++) {
        const a = r[i], b = r[j];
        if (a.left < b.right - 1 && b.left < a.right - 1 && a.top < b.bottom - 1 && b.top < a.bottom - 1) hits++;
      }
      return { labels: r.length, hits };
    })()`);
    assert.ok(n.labels > 10, 'the labels must be drawn');
    assert.equal(n.hits, 0);
  } finally { await page.close(); }
});

test('graph: the labels copied above the nodes stay visible after a re-render, sample_all.json (#566)', opts, async () => {
  const page = await browser.open(null);
  try {
    await page.send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false });
    await page.goto(url('?src=sample/sample_all.json'));
    const before = await page.render();
    await setChecked(page, '#filter-internal', false);   // a second render over the same edges
    await page.waitForRender(before, 'the internal topics to render');
    const m = await page.evaluate(`(() => {
      const copies = [...document.querySelectorAll('#graph g.labeltop g.labelcopy text, #graph g.pilltop g.pillcopy text')];
      return { copies: copies.length, hidden: copies.filter(t => getComputedStyle(t).visibility === 'hidden').map(t => t.textContent) };
    })()`);
    assert.ok(m.copies > 10, JSON.stringify(m));
    assert.deepEqual(m.hidden, []);
  } finally { await page.close(); }
});

for (const [file, want, re, internal] of [['easy_mode.json', 'a client edge', /\bclient\b.*path\.main/, false], ['sample_all.json', 'a junction dot', /circle\.dot/, true]]) {
  test(`graph: a selection fades every other shape by the same factor, on top of its own opacity, ${file} (#566)`, opts, async () => {
    const page = await browser.open(null);
    try {
      await page.goto(url(`?src=sample/${file}`));
      if (internal) {   // the ROS internal topics bring a junction that only some edges pass through
        const before = await page.render();
        await setChecked(page, '#filter-internal', false);
        await page.waitForRender(before, 'the internal topics to render');
      }
      const shapes = `[...document.querySelectorAll('#graph .node rect, #graph .edge path:not(.hit), #graph .junction circle:not(.hit)')]
        .filter(e => getComputedStyle(e).display !== 'none')`;
      const base = JSON.parse(await page.evaluate(`JSON.stringify(${shapes}.map(e => +getComputedStyle(e).opacity))`));
      // select each edge in turn until the faded rest holds the shape this sample is here for
      let after, dimmed;
      const n = await page.count('#graph g.edge');
      for (let k = 0; k < n; k++) {
        const before = await page.render();
        await page.evaluate(`document.querySelectorAll('#graph g.edge')[${k}].dispatchEvent(new MouseEvent('click', { bubbles: true }))`);
        await page.waitForRender(before, 'the edge panel');
        await new Promise(r => setTimeout(r, 300));   // past the fade transition
        after = JSON.parse(await page.evaluate(`JSON.stringify(${shapes}.map(e => ({ o: +getComputedStyle(e).opacity,
          focus: !!e.closest('.focus'), cls: (e.closest('g.node, g.edge, g.junction').getAttribute('class') || '').replace(/\\s+/g, ' ') + ' ' + e.tagName + '.' + (e.getAttribute('class') || '') })))`));
        dimmed = after.map((a, i) => ({ ...a, base: base[i] })).filter(a => !a.focus);
        if (dimmed.some(a => re.test(a.cls))) break;
      }
      assert.equal(await page.count('#graph .root.dim'), 1);
      assert.equal(after.length, base.length);
      assert.ok(dimmed.some(a => re.test(a.cls)), `${want} among the faded ones: ${JSON.stringify(dimmed.map(a => a.cls))}`);
      for (const a of dimmed) assert.ok(Math.abs(a.o - a.base * 0.75) < 0.01, `${a.cls}: ${a.o} for ${a.base} * .75`);
    } finally { await page.close(); }
  });
}

test('graph: the fit on load leaves room for the legend, services.json at 1280x800 (#566)', opts, async () => {
  const page = await browser.open(null);
  try {
    await page.send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false });
    await page.goto(url('?src=sample/services.json'));
    await page.render();
    // the fit on load: everything drawn (nodes, arrows, labels, pills) ends above the legend
    const fit = await page.evaluate(`({ drawn: document.querySelector('svg g.root').getBoundingClientRect().bottom,
      legendTop: document.querySelector('#legend').getBoundingClientRect().top })`);
    assert.ok(fit.drawn <= fit.legendTop, JSON.stringify(fit));
  } finally { await page.close(); }
});

test('graph: the edge labels of sample/services.json stay beside their arrows, above the nodes, at 1280x800 (#566)', opts, async () => {
  const page = await browser.open(null);
  try {
    await page.send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false });
    await page.goto(url('?src=sample/services.json'));
    await page.render();
    const labels = await page.evaluate(`(() => [...document.querySelectorAll('#graph g.labeltop g.labelcopy')].map(c => {
      const e = c.__src.__data__, r = c.querySelector('text').getBoundingClientRect(), m = c.getScreenCTM();
      const nodes = [...document.querySelectorAll('#graph g.node')], top = document.querySelector('#graph g.labeltop');
      return { id: e.id, dy: Math.abs((r.top + r.bottom) / 2 - (e.mid.y * m.d + m.f)),
        above: nodes.every(n => n.compareDocumentPosition(top) & Node.DOCUMENT_POSITION_FOLLOWING) };
    }))()`);
    assert.ok(labels.length >= 3, 'labels drawn');
    assert.deepEqual(labels.filter(l => l.dy > 60).map(l => l.id), [], 'every label is within 60 px of its arrow midpoint');
    assert.ok(labels.every(l => l.above), 'the labels are painted after every node');
  } finally { await page.close(); }
});

test('graph: after the fit the legend does not cover a node, sample_all.json with the internal topics shown at 1280x800 (#566)', opts, async () => {
  const page = await browser.open(null);
  try {
    await page.send('Emulation.setDeviceMetricsOverride', { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false });
    await page.goto(url('?src=sample/sample_all.json'));
    const before = await page.render();
    await setChecked(page, '#filter-internal', false);   // the internal topics shown; the fit of the load stays (fitOnce)
    await page.waitForRender(before, 'the internal topics to render');
    const m = await page.evaluate(`(() => {
      const lg = document.querySelector('#legend').getBoundingClientRect();
      const ns = [...document.querySelectorAll('g.node')].map(n => n.getBoundingClientRect());
      const low = ns.reduce((a, b) => (b.bottom > a.bottom ? b : a));
      return { nodes: ns.length, legendTop: lg.top, bottom: low.bottom, left: low.left, right: low.right, lgL: lg.left, lgR: lg.right };
    })()`);
    assert.ok(m.nodes > 0);
    const overlap = m.left < m.lgR && m.lgL < m.right && m.bottom > m.legendTop - 8;   // with room to breathe
    assert.equal(overlap, false, JSON.stringify(m));
  } finally { await page.close(); }
});

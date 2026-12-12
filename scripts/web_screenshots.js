// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Screenshots of the web viewer for the documentation and for pull requests (#436), through the
// zero-dependency CDP driver of the browser tests (headless Chrome from the PATH). Not part of CI.
//
//   node scripts/web_screenshots.js docs        # docs/images/web-viewer-{graph,table}.jpg (web/sample/sample.json) and
//                                                # web-viewer-junction.jpg (web/sample/junction.json, junction clicked)
//   node scripts/web_screenshots.js pr [OUTDIR] # light and dark, graph, table and junction (default .dev-flow/pr)
//   node scripts/web_screenshots.js junction [OUTDIR]   # only junction-{light,dark}.jpg (#504); on a viewer without
//                                                # junctions (main, FTV_WEB_ROOT) it shoots the same document as arrows
//   node scripts/web_screenshots.js dense [OUTDIR [SRC]]   # a dense process (#499): summary, node selected, ?inside=show
//                                                # (default OUTDIR .dev-flow/pr; SRC a document under web/ or a URL,
//                                                # default web/test/dense_fixture.js; files are dense-{hidden,node,shown}.jpg)
//   node scripts/web_screenshots.js dense-matrix [OUTDIR [SRC]]   # only dense-matrix.jpg and dense-matrix-node.jpg (#510)
//   node scripts/web_screenshots.js nondense [OUTDIR [SRC]]   # a process that is not dense (#516): nondense-{lines,matrix,far}.jpg;
//                                                # matrix = the frame's switch clicked. SRC is a document under web/, a URL or a file
//                                                # path; default env FTV_NONDENSE_SRC or ~/fastdds_transport_viz/build/jazzy/scale/
//                                                # nav2.viz.json; skipped with a message if missing. FTV_CLIP=1 crops to the first frame.
//   node scripts/web_screenshots.js live SRC OUT.jpg   # the viewer of a running transport_viz_web, e.g. http://localhost:8765/
//   node scripts/web_screenshots.js merged [OUTDIR]   # the merged view (#558): docs/images/web-viewer-merged{,-panel,-onesided,-stale}.jpg
//                                                # from the expected merged documents a, b and c under test/fixtures/hosts/expected/
//                                                # (a: table + band; b: a row selected; c: a one-sided row) and a with one host stale
//                                                # (a temporary file). Default OUTDIR docs/images.
//
// Set FTV_WEB_ROOT to another checkout (a `git worktree` of main) to shoot its viewer.
'use strict';
const fs = require('node:fs');
const path = require('node:path');

const REPO = path.join(__dirname, '..');
const ROOT = process.env.FTV_WEB_ROOT || REPO;
const cdp = require(path.join(ROOT, 'web/test/cdp.js'));
const staticServer = require(path.join(ROOT, 'web/test/static_server.js'));

const sleep = ms => new Promise(r => setTimeout(r, ms));

/** One shot: open url, set the viewport and the colour scheme, run `prepare`, save a JPEG. */
async function shoot(browser, url, out, {width, height, scale = 1.5, scheme = 'light', prepare, quality = 80, clip}) {
  await browser.withPage(url, async page => {
    await page.send('Emulation.setDeviceMetricsOverride', {width, height, deviceScaleFactor: scale, mobile: false});
    await page.send('Emulation.setEmulatedMedia', {features: [{name: 'prefers-color-scheme', value: scheme}]});
    await page.send('Page.reload');   // the graph is fitted to the window it is first drawn in (#499)
    await sleep(1200);
    if (prepare) await prepare(page);
    await sleep(500);
    const c = clip ? await clip(page) : null;   // {x, y, width, height} in CSS px
    const r = await page.send('Page.captureScreenshot', {format: 'jpeg', quality, ...(c ? {clip: {...c, scale: 1}} : {})});
    fs.mkdirSync(path.dirname(out), {recursive: true});
    fs.writeFileSync(out, Buffer.from(r.data, 'base64'));
    console.log(out);
  });
}

const clickEdge = page => page.evaluate(`(() => {
  const el = d3.selectAll('#graph g.edge').filter(d => [d.source, d.target].includes('/talker') &&
    [d.source, d.target].includes('/listener')).node();
  if (!el) throw new Error('no /talker - /listener edge');
  el.dispatchEvent(new MouseEvent('click', {bubbles: true})); })()`);
/** Click the topic junction of web/sample/junction.json (#504); main's viewer has none, it shows the graph as it is. */
const clickJunction = page => page.evaluate(`(() => {
  const el = document.querySelector('#graph g.junction');
  if (el) el.dispatchEvent(new MouseEvent('click', {bubbles: true})); })()`);
const openTable = page => page.evaluate(`document.querySelector('.tab[data-view=table]').click()`);

/** Select a node of a process frame (FTV_DENSE_NODE names one, else the first of a summarised process). */
const clickDenseNode = page => page.evaluate(`(() => {
  const want = ${JSON.stringify(process.env.FTV_DENSE_NODE || '')};
  const dense = new Set(d3.selectAll('#graph g.process').filter(function () { return this.querySelector('text.summary'); }).data().map(d => d.process.key));
  const el = d3.selectAll('#graph g.node').filter(d => want ? d.n.id === want : dense.has(d.n.process_key)).node();
  if (!el) throw new Error('no node in a process frame');
  el.dispatchEvent(new MouseEvent('click', {bubbles: true})); })()`);
/** Wheel the graph out to k < 0.6 (the zoom LOD hides the labels). */
const zoomOut = page => page.evaluate(`(() => {
  document.getElementById('graph').dispatchEvent(new WheelEvent('wheel', {deltaY: 600, clientX: 300, clientY: 300, bubbles: true, cancelable: true}));
  return true; })()`);
/** Select the cell with the most topics of a matrix (FTV_DENSE_CELL names a cell id instead). */
const clickMatrixCell = page => page.evaluate(`(() => {
  const want = ${JSON.stringify(process.env.FTV_DENSE_CELL || '')};
  const cells = [...document.querySelectorAll('#graph g.matrix g.cell')];
  const el = want ? cells.find(c => c.dataset.id === want)
    : cells.sort((a, b) => Number(b.querySelector('text').textContent) - Number(a.querySelector('text').textContent))[0];
  if (!el) throw new Error('no matrix cell');
  el.dispatchEvent(new MouseEvent('click', {bubbles: true})); })()`);
/** Click the half of the first process frame's switch that is not on (matrix <-> lines). */
const clickSwitch = page => page.evaluate(`(() => {
  const el = document.querySelector('#graph g.process text.mode tspan:not(.on)');
  if (!el) throw new Error('no matrix | lines switch');
  el.dispatchEvent(new MouseEvent('click', {bubbles: true})); })()`);
/** The first process frame with 40px around it, for a readable head and switch. */
const frameClip = page => page.evaluate(`(() => {
  const r = [...document.querySelectorAll('#graph g.process')].find(g => g.querySelector('text.mode')).getBoundingClientRect();
  const x = Math.max(0, r.x - 40), y = Math.max(0, r.y - 40);
  return {x, y, width: r.width + 80, height: r.height + 80}; })()`);
/** Serve one file with CORS, so that a capture outside web/ needs no copy there; resolves to {url, close}. */
const serveFile = file => new Promise(resolve => {
  const srv = require('node:http').createServer((req, res) => {
    res.writeHead(200, {'content-type': 'application/json', 'access-control-allow-origin': '*'});
    fs.createReadStream(file).pipe(res);
  }).listen(0, '127.0.0.1', () => resolve({url: `http://127.0.0.1:${srv.address().port}/doc.json`, close: () => srv.close()}));
});
/** The viewer URL of web/sample/junction.json of THIS checkout (served with CORS: ROOT may be main, without the file). */
const junctionUrl = async server => {
  const file = serveFile(path.join(REPO, 'web/sample/junction.json'));
  const f = await file;
  return {url: `${server.origin}/index.html?src=${encodeURIComponent(f.url)}&view=detailed`, close: f.close};
};
/** Click the n-th row of the Merged table. */
const clickMergedRow = n => page => page.evaluate(`(() => {
  const el = document.querySelectorAll('#merged-body tr')[${n}];
  if (!el) throw new Error('no merged row ${n}');
  el.click(); })()`);
/** Click the first Merged row whose flags column holds `flag`. */
const clickMergedFlag = flag => page => page.evaluate(`(() => {
  const el = [...document.querySelectorAll('#merged-body tr')].find(tr => tr.querySelector('td.c-flags') &&
    tr.querySelector('td.c-flags').textContent.includes(${JSON.stringify(flag)}));
  if (!el) throw new Error('no row with flag ${flag}');
  el.click(); })()`);
async function main() {
  const [mode, a, b] = process.argv.slice(2);
  const server = await staticServer.start();
  const browser = await cdp.launch();
  try {
    const sample = `${server.origin}/index.html?src=sample/sample.json&view=detailed`;
    if (mode === 'docs') {
      const img = path.join(REPO, 'docs/images');
      await shoot(browser, sample, path.join(img, 'web-viewer-graph.jpg'), {width: 1280, height: 860, prepare: clickEdge});
      await shoot(browser, sample, path.join(img, 'web-viewer-table.jpg'), {width: 1800, height: 420, scale: 1, prepare: openTable});
      const j = await junctionUrl(server);
      try {
        await shoot(browser, j.url, path.join(img, 'web-viewer-junction.jpg'), {width: 1000, height: 520, prepare: clickJunction});
      } finally { j.close(); }
    } else if (mode === 'pr') {
      const dir = a || path.join(REPO, '.dev-flow/pr');
      for (const scheme of ['light', 'dark']) {
        await shoot(browser, sample, path.join(dir, `graph-${scheme}.png`.replace('.png', '.jpg')),
          {width: 1440, height: 900, scale: 1, scheme, prepare: clickEdge});
        await shoot(browser, sample, path.join(dir, `table-${scheme}.jpg`),
          {width: 1440, height: 900, scale: 1, scheme, prepare: openTable});
      }
      const j = await junctionUrl(server);
      try {
        for (const scheme of ['light', 'dark']) {
          await shoot(browser, j.url, path.join(dir, `junction-${scheme}.jpg`),
            {width: 1440, height: 900, scale: 1, scheme, prepare: clickJunction});
        }
      } finally { j.close(); }
    } else if (mode === 'junction') {
      const dir = a || path.join(REPO, '.dev-flow/pr');
      const j = await junctionUrl(server);
      try {
        for (const scheme of ['light', 'dark']) {
          await shoot(browser, j.url, path.join(dir, `junction-${scheme}.jpg`),
            {width: 1440, height: 900, scale: 1, scheme, prepare: clickJunction});
        }
      } finally { j.close(); }
    } else if (mode === 'dense' || mode === 'dense-matrix') {
      const dir = a || path.join(REPO, '.dev-flow/pr');
      let src = b;
      let tmp = null;
      if (!src) {   // the synthetic document, served from web/ for the time of the run
        tmp = path.join(ROOT, 'web', `dense-shot-${process.pid}.json`);
        const doc = require(path.join(ROOT, 'web/test/dense_fixture.js')).denseDocument();
        require(path.join(ROOT, 'web/model.js')).normalizeDocument(doc);
        fs.writeFileSync(tmp, JSON.stringify(doc));
        src = path.basename(tmp);
      }
      try {
        const base = /^https?:/.test(src) ? src : `${server.origin}/index.html?src=${encodeURIComponent(src)}`;
        const opt = {width: 1600, height: 1000, scale: 1};
        if (mode === 'dense-matrix') {   // the matrix (#510): the default view and a cell selected
          await shoot(browser, `${base}&view=detailed`, path.join(dir, 'dense-matrix.jpg'), opt);
          await shoot(browser, `${base}&view=detailed`, path.join(dir, 'dense-matrix-node.jpg'), {...opt, prepare: clickMatrixCell});
        } else {
          await shoot(browser, `${base}&view=detailed&inside=lines`, path.join(dir, 'dense-hidden.jpg'), opt);
          await shoot(browser, `${base}&view=detailed&inside=lines`, path.join(dir, 'dense-node.jpg'), {...opt, prepare: clickDenseNode});
          await shoot(browser, `${base}&view=detailed&inside=show`, path.join(dir, 'dense-shown.jpg'), opt);
        }
      } finally {
        if (tmp) fs.rmSync(tmp, {force: true});
      }
    } else if (mode === 'nondense') {
      const dir = a || path.join(REPO, '.dev-flow/pr');
      const src = b || process.env.FTV_NONDENSE_SRC ||
        path.join(process.env.HOME || '', 'fastdds_transport_viz/build/jazzy/scale/nav2.viz.json');
      let file = null;
      if (!/^https?:/.test(src)) file = fs.existsSync(path.join(ROOT, 'web', src)) ? path.join(ROOT, 'web', src) : src;
      if (file && !fs.existsSync(file)) { console.log(`skip: ${file} not found (pass SRC or set FTV_NONDENSE_SRC)`); return; }
      const fileServer = file ? await serveFile(file) : null;
      try {
        const url = fileServer ? fileServer.url : src;
        const base = `${server.origin}/index.html?src=${encodeURIComponent(url)}`;
        const opt = {width: 1600, height: 1000, scale: 1, ...(process.env.FTV_CLIP ? {clip: frameClip} : {})};
        await shoot(browser, `${base}&view=detailed`, path.join(dir, 'nondense-lines.jpg'), opt);
        await shoot(browser, `${base}&view=detailed`, path.join(dir, 'nondense-matrix.jpg'), {...opt, prepare: clickSwitch});
        // zoomed out below the label threshold (#505): edge labels, pills and junction names are hidden
        await shoot(browser, `${base}&view=detailed`, path.join(dir, 'nondense-far.jpg'), {...opt, prepare: zoomOut});
      } finally {
        if (fileServer) fileServer.close();
      }
    } else if (mode === 'merged') {
      const dir = a || path.join(REPO, 'docs/images');
      const expected = path.join(REPO, 'src/fastdds_transport_viz/test/fixtures/hosts/expected');
      const stale = path.join(require('node:os').tmpdir(), `merged-stale-${process.pid}.json`);
      const doc = JSON.parse(fs.readFileSync(path.join(expected, 'a.merged.json'), 'utf8'));
      doc.hosts[doc.hosts.length - 1].state = 'stale';   // the last host of a stops advancing
      fs.writeFileSync(stale, JSON.stringify(doc));
      const files = {a: path.join(expected, 'a.merged.json'), b: path.join(expected, 'b.merged.json'),
        c: path.join(expected, 'c.merged.json'), stale};
      const served = {};
      try {
        for (const [k, f] of Object.entries(files)) served[k] = await serveFile(f);
        const u = k => `${server.origin}/index.html?src=${encodeURIComponent(served[k].url)}`;
        const opt = {width: 1500, height: 620, scale: 3};
        await shoot(browser, u('a'), path.join(dir, 'web-viewer-merged.jpg'), opt);
        await shoot(browser, u('b'), path.join(dir, 'web-viewer-merged-panel.jpg'), {...opt, prepare: clickMergedRow(0)});
        await shoot(browser, u('c'), path.join(dir, 'web-viewer-merged-onesided.jpg'), {...opt, prepare: clickMergedFlag('one-sided')});
        await shoot(browser, u('stale'), path.join(dir, 'web-viewer-merged-stale.jpg'), opt);
      } finally {
        for (const x of Object.values(served)) x.close();
        fs.rmSync(stale, {force: true});
      }
    } else if (mode === 'live' && a && b) {
      await shoot(browser, a, b, {width: 1000, height: 430, prepare: () => sleep(8000)});
    } else {
      throw new Error('usage: web_screenshots.js docs | pr|junction [OUTDIR] | dense|dense-matrix|nondense [OUTDIR [SRC]] | merged [OUTDIR] | live SRC OUT.jpg');
    }
  } finally {
    await browser.close();
    await server.close();
  }
}
main().catch(e => { console.error(e); process.exit(1); });

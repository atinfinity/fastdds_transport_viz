// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Screenshots of the web viewer for the documentation and for pull requests (#436), through the
// zero-dependency CDP driver of the browser tests (headless Chrome from the PATH). Not part of CI.
//
//   node scripts/web_screenshots.js docs        # docs/images/web-viewer-{graph,table}.jpg, web/sample/sample.json
//   node scripts/web_screenshots.js pr [OUTDIR] # light and dark, graph and table (default .dev-flow/pr)
//   node scripts/web_screenshots.js live SRC OUT.jpg   # the viewer of a running serve.py, e.g. http://localhost:8000/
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
async function shoot(browser, url, out, {width, height, scale = 1.5, scheme = 'light', prepare, quality = 80}) {
  await browser.withPage(url, async page => {
    await page.send('Emulation.setDeviceMetricsOverride', {width, height, deviceScaleFactor: scale, mobile: false});
    await page.send('Emulation.setEmulatedMedia', {features: [{name: 'prefers-color-scheme', value: scheme}]});
    await sleep(600);
    if (prepare) await prepare(page);
    await sleep(500);
    const r = await page.send('Page.captureScreenshot', {format: 'jpeg', quality});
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
const openTable = page => page.evaluate(`document.querySelector('.tab[data-view=table]').click()`);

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
    } else if (mode === 'pr') {
      const dir = a || path.join(REPO, '.dev-flow/pr');
      for (const scheme of ['light', 'dark']) {
        await shoot(browser, sample, path.join(dir, `graph-${scheme}.png`.replace('.png', '.jpg')),
          {width: 1440, height: 900, scale: 1, scheme, prepare: clickEdge});
        await shoot(browser, sample, path.join(dir, `table-${scheme}.jpg`),
          {width: 1440, height: 900, scale: 1, scheme, prepare: openTable});
      }
    } else if (mode === 'live' && a && b) {
      await shoot(browser, a, b, {width: 1000, height: 430, prepare: () => sleep(8000)});
    } else {
      throw new Error('usage: web_screenshots.js docs | pr [OUTDIR] | live SRC OUT.jpg');
    }
  } finally {
    await browser.close();
    await server.close();
  }
}
main().catch(e => { console.error(e); process.exit(1); });

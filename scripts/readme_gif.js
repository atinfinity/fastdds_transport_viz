// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Builds the six frames of the README GIF (docs/images/readme-before-after.gif) as PNGs:
//   node scripts/readme_gif.js <out-dir>      writes <out-dir>/frame-1.png ... frame-6.png
// The screen is one terminal that fills up (never cleared): the commands are the ones of the
// README example, the output is the real capture in docs/images/readme-{before,after}.ansi.
// Each frame goes through scripts/ansi2svg.py (fixed rows, so every frame has the same size)
// and headless Chrome (web/test/cdp.js) at SCALE x. Run by scripts/render_readme_gif.sh.
'use strict';
const { spawnSync } = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { launch } = require('../web/test/cdp.js');

const SCALE = 1.5;
const root = path.join(__dirname, '..');
const images = path.join(root, 'docs', 'images');
// the command lines of README.md, verbatim; a dim prompt line, as the output is the star
const prompt = cmd => `\x1b[2m$ ${cmd}\x1b[0m\n`;
const TALKER = 'ros2 run demo_nodes_cpp talker &> /dev/null &';
const LISTENER_UDP = 'FASTDDS_BUILTIN_TRANSPORTS=UDPv4 ros2 run demo_nodes_cpp listener &> /dev/null &';
const LIST = "ros2 transport list --topic '^/chatter$'";
const LISTENER = 'ros2 run demo_nodes_cpp listener &> /dev/null &';
const read = f => fs.readFileSync(path.join(images, f), 'utf8').replace(/\n*$/, '\n');

function frames() {
  const f = [];
  let screen = '';
  for (const add of [
    prompt(TALKER) + prompt(LISTENER_UDP),
    prompt(LIST),
    read('readme-before.ansi'),
    prompt('pkill listener') + prompt(LISTENER),
    prompt(LIST),
    read('readme-after.ansi'),
  ]) {
    screen += add;
    f.push(screen);
  }
  return f;
}

// widest visible line of any frame: every frame is drawn this wide, so all PNGs are the same size
const visibleCols = text => Math.max(...text.replace(/\x1b\[[0-9;]*m/g, '').split('\n').map(l => [...l].length));

async function main() {
  const outDir = process.argv[2];
  if (!outDir) throw new Error('usage: readme_gif.js <out-dir>');
  fs.mkdirSync(outDir, { recursive: true });
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'ftv-readme-gif-'));
  const all = frames();
  const cols = Math.max(...all.map(visibleCols));
  const rows = all[all.length - 1].replace(/\n$/, "").split("\n").length; // the last frame is the longest: nothing scrolls off
  let browser;
  try { browser = await launch(); } catch (e) { fs.rmSync(tmp, { recursive: true, force: true }); throw e; }
  try {
    const page = await browser.open();
    let n = 0;
    for (const text of all) {
      n += 1;
      const ansi = path.join(tmp, `frame-${n}.ansi`), svg = path.join(tmp, `frame-${n}.svg`);
      fs.writeFileSync(ansi, text);
      const r = spawnSync('python3', [path.join(__dirname, 'ansi2svg.py'), ansi, svg,
        '--rows', String(rows), '--min-cols', String(cols)], { stdio: 'inherit' });
      if (r.status !== 0) throw new Error('ansi2svg.py failed');
      const svgText = fs.readFileSync(svg, 'utf8');
      const [, w, h] = svgText.match(/<svg [^>]*width="(\d+)" height="(\d+)"/);
      const html = '<!doctype html><body style="margin:0;background:#1e1e1e">' +
        `<img width="${w}" height="${h}" style="display:block" src="data:image/svg+xml;base64,${Buffer.from(svgText).toString('base64')}">`;
      await page.send('Emulation.setDeviceMetricsOverride', { width: +w, height: +h, deviceScaleFactor: SCALE, mobile: false });
      await page.send('Page.navigate', { url: 'data:text/html;base64,' + Buffer.from(html).toString('base64') });
      await page.waitFor('document.readyState === "complete" && document.images[0] && document.images[0].complete',
        `frame ${n} to load`);
      const shot = await page.send('Page.captureScreenshot', { format: 'png',
        clip: { x: 0, y: 0, width: +w, height: +h, scale: 1 } });
      fs.writeFileSync(path.join(outDir, `frame-${n}.png`), Buffer.from(shot.data, 'base64'));
    }
    await page.close();
  } finally {
    await browser.close();
    fs.rmSync(tmp, { recursive: true, force: true });
  }
}
main().catch(e => { console.error(e.message); process.exit(1); });

// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Builds the frames of the README GIF (docs/images/readme-before-after.gif) as PNGs from the
// recording of a real `ros2 transport list /chatter --watch` (docs/images/readme-watch.*):
//   node scripts/readme_gif.js <out-dir>      writes <out-dir>/frame-N.png and <out-dir>/frames.txt
//   node scripts/readme_gif.js --dry-run [--rec <prefix>]    only parses: prints each frame's seconds
// --watch redraws the whole screen on every refresh (ESC[H, then each line, ESC[K at their ends),
// so the recording is cut at ESC[H: one repaint = one screen. K/J/CR are dropped; any other
// control sequence than colours (SGR) is an error rather than silently ignored. The seconds come
// from the `script` timing file (real time). frames.txt: seconds each frame is shown, one per line.
// Each frame goes through scripts/ansi2svg.py (fixed rows, so every frame has the same size)
// and headless Chrome (web/test/cdp.js) at SCALE x. Run by scripts/render_readme_gif.sh.
'use strict';
const { spawnSync } = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');

const SCALE = 1.5;
const root = path.join(__dirname, '..');
const WATCH = 'ros2 transport list /chatter --watch';
const INTRO_SECS = 1.0;
// the last screen is up only until `q` (well under a refresh); hold it this long before the GIF
// loops, the one place the GIF is not real time
const LAST_HOLD_SECS = 3.0;
// the command lines of README.md, verbatim; a dim prompt line, as the output is the star
const prompt = cmd => `\x1b[2m$ ${cmd}\x1b[0m\n`;
const INTRO = prompt('ros2 run demo_nodes_cpp talker &> /dev/null &') +
  prompt('FASTDDS_BUILTIN_TRANSPORTS=UDPv4 ros2 run demo_nodes_cpp listener &> /dev/null &') +
  prompt(WATCH);

// -> { text, secs } per distinct screen; secs = how long it stays up (the last one: until `q`)
function parseRecording(prefix) {
  const buf = fs.readFileSync(prefix + '.typescript');
  const nl = buf.indexOf(0x0a);
  if (nl < 0 || !buf.subarray(0, nl).toString('latin1').startsWith('Script started')) {
    throw new Error('typescript does not start with a "Script started" line');
  }
  const body = buf.subarray(nl + 1).toString('latin1'); // latin1: one char = one byte
  // timing: "delay bytes" per chunk of output; cumulative time at the end of each chunk
  const ends = [], times = [];
  let total = 0, t = 0;
  for (const line of fs.readFileSync(prefix + '.timing', 'utf8').split('\n')) {
    if (!line.trim()) continue;
    const m = line.match(/^(\d+(?:\.\d+)?) (\d+)$/);
    if (!m) throw new Error(`unsupported timing line: ${line}`);
    t += +m[1]; total += +m[2];
    ends.push(total); times.push(t);
  }
  if (total > body.length || !/^\r?\n?Script done/.test(body.slice(total))) {
    throw new Error(`timing covers ${total} bytes but the typescript body is ${body.length} bytes`);
  }
  const timeAt = pos => { // when the chunk holding byte `pos` was written
    const i = ends.findIndex(e => e > pos);
    if (i < 0) throw new Error(`byte ${pos} is past the timing file`);
    return times[i];
  };
  const start = body.indexOf('\x1b[?1049h');
  if (start < 0) throw new Error('no ESC[?1049h (alternate screen) in the typescript');
  let end = body.length;
  for (const m of ['\x1b[?25h', '\x1b[?1049l']) {
    const i = body.indexOf(m, start);
    if (i >= 0 && i < end) end = i;
  }
  const region = body.slice(start, end);
  const heads = [];
  for (let i = region.indexOf('\x1b[H'); i >= 0; i = region.indexOf('\x1b[H', i + 1)) heads.push(i);
  if (!heads.length) throw new Error('no ESC[H repaint in the typescript');
  const pre = region.slice(0, heads[0]).replace('\x1b[?1049h', '').replace('\x1b[?25l', '');
  if (pre.trim()) throw new Error(`unexpected output before the first repaint: ${JSON.stringify(pre)}`);
  const shots = [];
  heads.forEach((h, k) => {
    const seg = region.slice(h, k + 1 < heads.length ? heads[k + 1] : region.length);
    const text = seg.replace(/\x1b\[[HKJ]/g, '').replace(/\r/g, '')
      .replace(/\s+$/, '');
    const bad = text.match(/\x1b(?!\[[0-9;]*m)[^]{0,12}/);
    if (bad) throw new Error(`unknown control sequence ${JSON.stringify(bad[0])} in repaint ${k + 1}`);
    const screen = Buffer.from(text, 'latin1').toString('utf8');
    const at = timeAt(start + h);
    if (!shots.length || shots[shots.length - 1].text !== screen + "\n") shots.push({ text: screen + '\n', at });
  });
  const tEnd = timeAt(start + (end < body.length ? end : body.length - 1));
  const frames = shots.map((s, i) => ({ text: s.text, at: s.at, secs: (i + 1 < shots.length ? shots[i + 1].at : tEnd) - s.at }));
  if (frames.length < 4) throw new Error(`only ${frames.length} distinct screens in the recording (need >= 4)`);
  return frames;
}

// seconds (since the recording started) at which the listener was restarted: "restart <secs>"
function readRestart(prefix) {
  const m = fs.readFileSync(prefix + '.events', 'utf8').match(/^restart (\d+(?:\.\d+)?)\n?$/);
  if (!m) throw new Error(`${prefix}.events is not a single "restart <seconds>" line`);
  return +m[1];
}
const CAPTION_BEFORE = 'listener: started with FASTDDS_BUILTIN_TRANSPORTS=UDPv4';
const CAPTION_AFTER = 'listener: restarted without FASTDDS_BUILTIN_TRANSPORTS (another terminal)';
const CAPTION_H = 28; // px, the same for every frame

// widest visible line of any frame: every frame is drawn this wide, so all PNGs are the same size
const visibleCols = text => Math.max(...text.replace(/\x1b\[[0-9;]*m/g, '').split('\n').map(l => [...l].length));
const lineCount = text => text.replace(/\n$/, '').split('\n').length;

async function main() {
  const args = process.argv.slice(2);
  const dry = args.includes('--dry-run');
  const ri = args.indexOf('--rec');
  const prefix = ri >= 0 ? args[ri + 1] : path.join(root, 'docs', 'images', 'readme-watch');
  const outDir = args.filter((a, i) => !a.startsWith('--') && (ri < 0 || i !== ri + 1))[0];
  if (!dry && !outDir) throw new Error('usage: readme_gif.js [--dry-run] [--rec <prefix>] <out-dir>');
  const rec = parseRecording(prefix);
  const restart = readRestart(prefix);
  // the first screen is the shell before --watch starts: a blank title line, not the command
  const all = [{ text: INTRO, secs: INTRO_SECS, caption: CAPTION_BEFORE, title: ' ' },
    ...rec.map(f => ({ ...f, caption: f.at < restart ? CAPTION_BEFORE : CAPTION_AFTER }))];
  all[all.length - 1].secs = Math.max(all[all.length - 1].secs, LAST_HOLD_SECS);
  // all screens are drawn as tall as the longest one (only empty lines below are dropped)
  const rows = Math.max(...all.map(f => lineCount(f.text)));
  // the terminal was 80 columns; the listener command of the first screen (the README line,
  // verbatim) is 82, and is drawn unwrapped, so the frame is as wide as that line
  const cols = Math.max(80, ...all.map(f => visibleCols(f.text)));
  if (dry) {
    all.forEach((f, i) => console.log(`frame ${i + 1}: ${f.secs.toFixed(3)} s, ${lineCount(f.text)} lines, "${f.caption}"`));
    console.log(`${all.length} frames, ${all.reduce((a, f) => a + f.secs, 0).toFixed(3)} s, ${rows} rows x ${cols} cols`);
    return;
  }
  const { launch } = require('../web/test/cdp.js');
  fs.mkdirSync(outDir, { recursive: true });
  fs.writeFileSync(path.join(outDir, 'frames.txt'), all.map(f => f.secs.toFixed(3) + '\n').join(''));
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'ftv-readme-gif-'));
  let browser;
  try { browser = await launch(); } catch (e) { fs.rmSync(tmp, { recursive: true, force: true }); throw e; }
  try {
    const page = await browser.open();
    let n = 0;
    for (const { text, caption, title } of all) {
      n += 1;
      const ansi = path.join(tmp, `frame-${n}.ansi`), svg = path.join(tmp, `frame-${n}.svg`);
      fs.writeFileSync(ansi, text);
      const r = spawnSync('python3', [path.join(__dirname, 'ansi2svg.py'), ansi, svg,
        '--title', title || WATCH, '--rows', String(rows), '--min-cols', String(cols)], { stdio: 'inherit' });
      if (r.status !== 0) throw new Error('ansi2svg.py failed');
      const svgText = fs.readFileSync(svg, 'utf8');
      const [, w, h] = svgText.match(/<svg [^>]*width="(\d+)" height="(\d+)"/);
      const html = '<!doctype html><body style="margin:0;background:#1e1e1e">' +
        `<img width="${w}" height="${h}" style="display:block" src="data:image/svg+xml;base64,${Buffer.from(svgText).toString('base64')}">` +
        `<div style="height:${CAPTION_H}px;line-height:${CAPTION_H}px;padding:0 12px;background:#2c313a;color:#abb2bf;font:14px sans-serif">${caption}</div>`;
      await page.send('Emulation.setDeviceMetricsOverride', { width: +w, height: +h + CAPTION_H, deviceScaleFactor: SCALE, mobile: false });
      await page.send('Page.navigate', { url: 'data:text/html;base64,' + Buffer.from(html).toString('base64') });
      await page.waitFor('document.readyState === "complete" && document.images[0] && document.images[0].complete',
        `frame ${n} to load`);
      const shot = await page.send('Page.captureScreenshot', { format: 'png',
        clip: { x: 0, y: 0, width: +w, height: +h + CAPTION_H, scale: 1 } });
      fs.writeFileSync(path.join(outDir, `frame-${n}.png`), Buffer.from(shot.data, 'base64'));
    }
    await page.close();
  } finally {
    await browser.close();
    fs.rmSync(tmp, { recursive: true, force: true });
  }
}
main().catch(e => { console.error(e.message); process.exit(1); });

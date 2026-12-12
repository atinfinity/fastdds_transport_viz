// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Browser-level test of the viewer's live mode (#81): web/serve.py with a fake
// transport_viz (web/test/fake_transport_viz.js), whose frames the test releases one at a
// time through a step file - so the EventSource wiring, the kept selection, the held
// marks, Pause / Resume and the end-of-stream banner are asserted without a race.
//
// The live history (#218): the timeline grows with the frames and follows the newest one,
// a move on it stops on a frame while the frames keep coming, `live ▶|` / End go back,
// the charts and Save recording work on the kept frames, and ?history= bounds them.
//
// The #191 test breaks the connection under the browser: a TCP proxy in front of
// serve.py drops the SSE socket on demand, which is the only way to reach the reconnect
// banner and the recovery after it without killing a server and racing for its port.
// Run: node --test web/test  (skips when Chrome or python3 is missing).
'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const { spawn, spawnSync } = require('node:child_process');
const fs = require('node:fs');
const net = require('node:net');
const os = require('node:os');
const path = require('node:path');
const readline = require('node:readline');
const http = require('node:http');

const M = require('../model.js');
const S = require('../scene.js');
const cdp = require('./cdp.js');

const WEB = path.join(__dirname, '..');
const SAMPLE = path.join(WEB, 'sample');

function skipReason() {
  const browser = cdp.browserSkip();
  if (browser) return browser;
  if (spawnSync('python3', ['--version']).status !== 0) {
    const why = 'python3 not found (needed to run web/serve.py)';
    if (process.env.FTV_REQUIRE_BROWSER) throw new Error(`FTV_REQUIRE_BROWSER is set but ${why}`);
    return why;
  }
  return '';
}
const skip = skipReason();
const opts = skip ? { skip } : {};

const load = name => {
  const doc = JSON.parse(fs.readFileSync(path.join(SAMPLE, name), 'utf8'));
  M.normalizeDocument(doc);
  return doc;
};
const filter = () => ({ topic: '', node: '', transports: new Set(M.TRANSPORTS), hideInternal: true });
const edgeIdsOf = doc => S.sceneEdges(S.visibleScene(M.buildModel(doc), filter(), false, { marks: new Map(), ghosts: [] }))
  .map(e => e.id).sort();

const EDGE_IDS = 'd3.selectAll("#graph g.edge").data().map(d => d.id).sort()';
const SELECTED = 'd3.selectAll("#graph g.edge.selected").data().map(d => d.id)';

/** Start serve.py with the fake producer; resolves to {base, stop()}. */
async function startServer(stepFile, files = [path.join(SAMPLE, 'diff_before.json'), path.join(SAMPLE, 'diff.json')]) {
  const proc = spawn('python3', [path.join(WEB, 'serve.py'), '--port', '0',
    '--transport-viz', path.join(__dirname, 'fake_transport_viz.js'),
    ...files, '--step-file', stepFile], { stdio: ['ignore', 'pipe', 'pipe'] });
  let stderr = '';
  proc.stderr.setEncoding('utf8');
  proc.stderr.on('data', chunk => { stderr += chunk; });
  const base = await new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error(`serve.py did not start in 20 s:\n${stderr}`)), 20000);
    readline.createInterface({ input: proc.stdout }).on('line', line => {
      const m = line.match(/listening on (http:\/\/[^/]+)\//);
      if (m) { clearTimeout(timer); resolve(m[1]); }
    });
    proc.once('exit', code => { clearTimeout(timer); reject(new Error(`serve.py exited with code ${code}:\n${stderr}`)); });
  });
  return {
    base,
    // SIGTERM is enough: serve.py reaps the producer it started before it exits (#195),
    // so nothing is left holding this process's stderr pipe open.
    stop: () => new Promise(done => {
      const gone = () => { proc.stdout.destroy(); proc.stderr.destroy(); done(); };
      if (proc.exitCode !== null) return gone();
      proc.once('exit', gone);
      proc.kill();
    }),
  };
}

/**
 * A TCP proxy in front of `port`, on a free port of its own; resolves to {base, cut(),
 * stop()}. `cut()` destroys every connection the browser holds without closing the
 * listening socket, so the EventSource retry finds a server again - a lost connection
 * that serve.py never hears about, which is what the browser does when a cable, a Wi-Fi
 * link or a laptop lid interrupts it.
 */
async function startProxy(port) {
  let target = port;
  const sockets = new Set();
  const server = net.createServer(client => {
    const upstream = net.connect(target, '127.0.0.1');
    const pair = { client, upstream };
    sockets.add(pair);
    client.pipe(upstream);
    upstream.pipe(client);
    const drop = () => { sockets.delete(pair); client.destroy(); upstream.destroy(); };
    for (const s of [client, upstream]) { s.on('error', drop); s.on('close', drop); }
  });
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  const cut = () => {
    for (const { client, upstream } of sockets) { client.destroy(); upstream.destroy(); }
    sockets.clear();
  };
  return {
    base: `http://127.0.0.1:${server.address().port}`,
    cut,
    retarget: to => { target = to; cut(); },   // another server behind the same address
    // close() alone hangs while the page's keep-alive socket is open
    stop: () => new Promise(done => { cut(); server.close(() => done()); }),
  };
}

const LIVE_TEXT = 'document.getElementById("live-text").textContent';
const liveIs = text => `${LIVE_TEXT} === ${JSON.stringify(text)}`;

test('live mode: frames, kept selection, the history timeline and the end of the stream', opts, async (t) => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ftv-live-'));
  const stepFile = path.join(dir, 'step');
  const step = value => fs.writeFileSync(stepFile, String(value));
  const browser = await cdp.launch();
  const server = await startServer(stepFile);
  const page = await browser.open(`${server.base}/index.html?view=detailed&live=1`);
  try {
    await t.test('connects and renders the first frame', async () => {
      step(0);
      await page.waitFor(liveIs('live: updated frame-0 (#1)'), 'the first live frame');
      assert.equal(await page.evaluate('document.getElementById("live").hasAttribute("hidden")'), false);
      await page.waitFor('document.getElementById("meta").textContent.includes("frame-0")', 'the first frame on screen');
      assert.deepEqual(await page.evaluate(EDGE_IDS), edgeIdsOf(load('diff_before.json')));
      assert.equal(await page.evaluate('document.getElementById("timeline").hidden'), true, 'one frame has no timeline');
    });

    const id = '/teleop→/base|SHM|certain';
    await t.test('a new frame keeps the selection, draws the changes and grows the timeline', async () => {
      // an arrow that both documents have, so the selection has something to survive on
      await page.evaluate(`(() => {
        const el = d3.selectAll('#graph g.edge').filter(d => d.id === ${JSON.stringify(id)}).node();
        el.dispatchEvent(new MouseEvent('click', {bubbles: true}));
        return true;
      })()`);
      assert.deepEqual(await page.evaluate(SELECTED), [id]);

      step(1);
      await page.waitFor(liveIs('live: updated frame-1 (#2)'), 'the second live frame');
      await page.waitFor('document.getElementById("meta").textContent.includes("frame-1")', 'the second frame on screen');
      assert.deepEqual(await page.evaluate(SELECTED), [id], 'a live update keeps the selection');
      assert.deepEqual(await page.evaluate(EDGE_IDS), edgeIdsOf(load('diff.json')));
      assert.ok(await page.count('#graph g.edge.added') > 0, 'the frame\'s changes are marked');
      assert.equal(await page.evaluate('document.getElementById("timeline").hidden'), false);
      assert.equal(await page.text('#tl-label'), 'frame-1 · 2 / 2');
      assert.equal(await page.evaluate('document.getElementById("tl-live").disabled'), true, 'following already');
    });

    await t.test('the timeline follows the newest frame, the charts grow with it', async () => {
      step(2);
      await page.waitFor(liveIs('live: updated frame-2 (#3)'), 'the third live frame');
      assert.equal(await page.text('#tl-label'), 'frame-2 · 3 / 3');
      assert.equal(await page.evaluate('document.getElementById("tl-slider").value'), '2');
      assert.ok(await page.count('#panel .replay-charts') > 0, 'the pair cards carry the charts');
      assert.equal(await page.evaluate('document.getElementById("tl-status").textContent'), '', 'no frame was skipped');
    });

    await t.test('◀ stops on the previous frame while the frames keep coming', async () => {
      await page.click('#tl-prev');
      await page.waitFor(liveIs('live: viewing #2 of 3 (newest frame-2)'), 'the paused header');
      await page.waitFor('document.getElementById("meta").textContent.includes("frame-1")', 'the previous frame');
      assert.equal(await page.count('.fresh, .flash'), 0, 'a frame called back from the history lights nothing');
      assert.equal(await page.text('#live-pause'), 'Resume');
      assert.equal(await page.evaluate('document.getElementById("live").className'), 'live paused');
      assert.equal(await page.evaluate('document.getElementById("tl-live").disabled'), false);

      step(3);
      await page.waitFor(liveIs('live: viewing #2 of 4 (newest frame-3)'), 'a frame arriving while paused');
      assert.match(await page.text('#meta'), /frame-1/, 'the screen stays on the frame');
      assert.equal(await page.text('#tl-label'), 'frame-1 · 2 / 4');
      assert.deepEqual(await page.evaluate(SELECTED), [id]);
    });

    await t.test('live ▶| goes back to the newest frame and follows it', async () => {
      await page.click('#tl-live');
      await page.waitFor(liveIs('live: updated frame-3 (#4)'), 'following again');
      await page.waitFor('document.getElementById("meta").textContent.includes("frame-3")', 'the newest frame');
      assert.equal(await page.text('#live-pause'), 'Pause');
      assert.equal(await page.text('#tl-label'), 'frame-3 · 4 / 4');
    });

    await t.test('Pause stops on the frame shown, End goes back', async () => {
      await page.click('#live-pause');
      await page.waitFor(liveIs('live: viewing #4 of 4 (newest frame-3)'), 'paused');
      step(4);
      await page.waitFor(liveIs('live: viewing #4 of 5 (newest frame-4)'), 'a frame arriving while paused');
      assert.match(await page.text('#meta'), /frame-3/);
      await page.evaluate('document.body.dispatchEvent(new KeyboardEvent("keydown", {key: "End", bubbles: true})), true');
      await page.waitFor(liveIs('live: updated frame-4 (#5)'), 'End');
      await page.waitFor('document.getElementById("meta").textContent.includes("frame-4")', 'the newest frame');
    });

    await t.test('Save recording downloads the kept frames as JSON Lines', async () => {
      await page.evaluate(`(() => {
        const create = URL.createObjectURL;
        URL.createObjectURL = (blob) => { window.savedBlob = blob; return create(blob); };
        HTMLAnchorElement.prototype.click = function () { window.savedName = this.download; };
        return true;
      })()`);
      await page.click('#tl-save');
      assert.equal(await page.evaluate('window.savedName'), 'transport_viz-frame-0.jsonl');
      const text = await page.evaluate('window.savedBlob.text()');
      assert.ok(text.endsWith('\n'));
      const docs = text.trimEnd().split('\n').map(l => JSON.parse(l));
      assert.deepEqual(docs.map(d => d.observed_at), ['frame-0', 'frame-1', 'frame-2', 'frame-3', 'frame-4']);
      assert.ok(docs.every(d => d.schema_version === 1));
    });

    await t.test('the end of the stream is reported, the history stays', async () => {
      step('stop');
      await page.waitFor('/live: transport_viz exited with code 0/.test(document.getElementById("live-text").textContent)',
        'the status event');
      assert.equal(await page.evaluate('document.getElementById("live").className'), 'live ended');
      await page.click('#tl-prev');
      await page.waitFor('document.getElementById("meta").textContent.includes("frame-3")', 'a kept frame after the end');
      assert.equal(await page.text('#live-text'), 'live: transport_viz exited with code 0 · viewing #4 of 5');
    });

    page.checkErrors();
  } finally {
    await page.close();
    await browser.close();
    await server.stop();
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('live mode: ?history= drops the oldest frames, the one on screen too', opts, async (t) => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ftv-history-'));
  const stepFile = path.join(dir, 'step');
  const step = value => fs.writeFileSync(stepFile, String(value));
  const browser = await cdp.launch();
  const server = await startServer(stepFile);
  // 0.05 MB: three frames of the sample documents (15-19 KB each)
  const page = await browser.open(`${server.base}/index.html?view=detailed&live=1&history=0.05`);
  try {
    // one frame at a time: serve.py sends a client only the newest document
    step(0);
    await page.waitFor(liveIs('live: updated frame-0 (#1)'), 'the first frame');
    step(1);
    await page.waitFor(liveIs('live: updated frame-1 (#2)'), 'two frames');

    await t.test('paused on the oldest frame, it is dropped under the bound', async () => {
      await page.click('#tl-prev');
      await page.waitFor(liveIs('live: viewing #1 of 2 (newest frame-1)'), 'the oldest frame');
      await page.waitFor('document.getElementById("meta").textContent.includes("frame-0")', 'the oldest frame on screen');
      for (let k = 2; k <= 9; ++k) {
        step(k);
        await page.waitFor(`${LIVE_TEXT}.endsWith("(newest frame-${k})")`, `frame ${k}`);
      }
      const status = await page.text('#tl-status');
      assert.match(status, /history: 0\.05 MB, oldest dropped/);
      assert.match(status, /the frame on screen was dropped/);
      const kept = Number(await page.evaluate('document.getElementById("tl-slider").max')) + 1;
      assert.ok(kept >= 2 && kept <= 4, `${kept} frames kept`);
      assert.match(await page.text('#live-text'), new RegExp(`^live: viewing #1 of ${kept} `), 'still paused, on the oldest kept frame');
      const oldest = (await page.text('#tl-label')).split(' · ')[0];
      assert.notEqual(oldest, 'frame-0');
      await page.waitFor(`document.getElementById("meta").textContent.includes(${JSON.stringify(oldest)})`, 'the oldest kept frame on screen');
    });

    await t.test('live ▶| clears the note and follows again', async () => {
      await page.click('#tl-live');
      await page.waitFor(`/^live: updated frame-9 /.test(${LIVE_TEXT})`, 'following');
      assert.doesNotMatch(await page.text('#tl-status'), /the frame on screen was dropped/);
      await page.waitFor('document.getElementById("meta").textContent.includes("frame-9")', 'the newest frame');
    });

    page.checkErrors();
  } finally {
    await page.close();
    await browser.close();
    step('stop');
    await server.stop();
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

// A live frame is not a new document: the zoom the user chose stays (#507), with the history
// timeline (showNewest) and without it (?history=0, the frame goes to setDocument as it is).
for (const [name, query] of [['with the history', ''], ['without a history', '&history=0']]) {
  test(`live mode: a new frame keeps the zoom the user chose, ${name} (#507)`, opts, async () => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ftv-livefit-'));
    const stepFile = path.join(dir, 'step');
    const step = value => fs.writeFileSync(stepFile, String(value));
    const browser = await cdp.launch();
    const server = await startServer(stepFile);
    const page = await browser.open(`${server.base}/index.html?view=detailed&live=1${query}`);
    const TX = 'JSON.stringify(d3.zoomTransform(document.getElementById("graph")))';
    try {
      step(0);
      await page.waitFor(liveIs('live: updated frame-0 (#1)'), 'the first live frame');
      await page.waitFor('document.querySelector("#graph g.node")', 'the first frame on screen');
      await page.evaluate('(document.getElementById("graph").dispatchEvent(new WheelEvent("wheel", { deltaY: -300, clientX: 300, clientY: 300, bubbles: true, cancelable: true })), true)');
      const chosen = await page.evaluate(TX);
      assert.notEqual(chosen, '{"k":1,"x":0,"y":0}');
      step(1);
      await page.waitFor(liveIs('live: updated frame-1 (#2)'), 'the second live frame');
      await page.waitFor('document.getElementById("meta").textContent.includes("frame-1")', 'the second frame on screen');
      await new Promise(r => setTimeout(r, 300));
      assert.equal(await page.evaluate(TX), chosen);
    } finally {
      await page.close();
      await browser.close();
      step('stop');
      await server.stop();
      fs.rmSync(dir, { recursive: true, force: true });
    }
  });
}

test('live mode: the arrow widths are a mean since the watch started, of a kept frame too (#255)', opts, async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ftv-width-'));
  const stepFile = path.join(dir, 'step');
  const step = value => fs.writeFileSync(stepFile, String(value));
  const first = load('sample.json'), second = load('sample.json');
  first.observation_seconds = 2;
  second.observation_seconds = 4;
  const files = [first, second].map((doc, i) => { const p = path.join(dir, `${i}.json`); fs.writeFileSync(p, JSON.stringify(doc)); return p; });
  const browser = await cdp.launch();
  const server = await startServer(stepFile, files);
  const page = await browser.open(`${server.base}/index.html?view=detailed&live=1&width=bytes`);
  const unit = s => `RTPS bytes/s between the two participants, mean over ${s}`;
  const UNIT = 'document.querySelector("#legend-width .unit")?.textContent';
  const widths = doc => S.sceneEdges(S.visibleScene(M.buildModel(doc), filter(), false, { marks: new Map(), ghosts: [] }), doc)
    .map(e => [e.id, e.traffic.bytesPerS]).sort();
  const WIDTHS = 'd3.selectAll("#graph g.edge").data().map(d => [d.id, d.traffic.bytesPerS]).sort()';
  try {
    // the header announces a frame before it is drawn: wait for the drawing
    const drawn = (seconds, what) => page.waitFor(`${UNIT} === ${JSON.stringify(unit(seconds))}`, what);
    step(0);
    await drawn('2.0 s since the watch started', 'the first frame');
    step(1);
    await drawn('4.0 s since the watch started', 'the second frame');
    assert.deepEqual(await page.evaluate(WIDTHS), widths(second));
    await page.click('#tl-prev');
    await drawn('2.0 s since the watch started', 'the kept frame');
    assert.match(await page.text('#meta'), /frame-0/);
    assert.deepEqual(await page.evaluate(WIDTHS), widths(first));
    // a file opened from here is no frame of the stream
    step('stop');
    await page.waitFor('/exited with code 0/.test(document.getElementById("live-text").textContent)', 'the end of the stream');
    await page.click('#load-sample');
    await drawn('8.0 s', 'the sample');
    page.checkErrors();
  } finally {
    await page.close();
    await browser.close();
    step('stop');
    await server.stop();
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('live mode: the reconnect banner and the recovery after it', opts, async (t) => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ftv-reconnect-'));
  const stepFile = path.join(dir, 'step');
  const step = value => fs.writeFileSync(stepFile, String(value));
  const browser = await cdp.launch();
  const server = await startServer(stepFile);
  // serve.py keeps listening throughout: only the browser's connection to it is severed
  const proxy = await startProxy(Number(new URL(server.base).port));
  const page = await browser.open(`${proxy.base}/index.html?view=detailed&live=1`);
  const liveText = 'document.getElementById("live-text").textContent';
  const liveClass = 'document.getElementById("live").className';
  try {
    step(0);
    await page.waitFor(`/live: updated frame-0 \\(#1\\)/.test(${liveText})`, 'the first live frame');

    await t.test('a lost connection raises the banner', async () => {
      proxy.cut();
      await page.waitFor(`${liveClass}.includes("reconnecting")`, 'the reconnect banner');
      assert.equal(await page.text('#live-text'), 'live: connection lost, reconnecting…');
      assert.match(await page.text('#meta'), /frame-0/, 'the disconnected viewer keeps showing the last frame');
    });

    await t.test('the next document clears it, without a new frame', async () => {
      // serve.py sends the latest document to every new connection, so the viewer heals
      // itself even when the next real frame is an --interval away. 15 s: the wait covers
      // a delay the browser owns (serve.py asks for 1 s with `retry:`, Chrome's own
      // default is 3 s), on a runner that may be loaded. The document is the one already
      // kept (the same SSE id, #218): the banner goes, no frame is added.
      await page.waitFor(`${liveClass} === "live "`, 'the recovery', 15000);
      assert.equal(await page.text('#live-text'), 'live: updated frame-0 (#1)');
      assert.match(await page.text('#meta'), /frame-0/);
    });

    await t.test('the stream is live again, not merely reconnected', async () => {
      step(1);
      await page.waitFor(`/live: updated frame-1 \\(#2\\)/.test(${liveText})`, 'a frame after the recovery');
      assert.equal(await page.text('#tl-label'), 'frame-1 · 2 / 2', 'the reconnect added no frame');
      assert.deepEqual(await page.evaluate(EDGE_IDS), edgeIdsOf(load('diff.json')));
      assert.match(await page.text('#meta'), /frame-1/);
    });

    page.checkErrors();
  } finally {
    await page.close();
    await browser.close();
    await proxy.stop();
    step('stop');            // the producer exits and serve.py follows by itself
    await server.stop();
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('live mode: a problem that appears or goes away is marked for three frames (#256)', opts, async (t) => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ftv-problems-'));
  const stepFile = path.join(dir, 'step');
  const step = value => fs.writeFileSync(stepFile, String(value));
  const code = 'shm-ipc-namespace-split';
  const split = load('shm_split.json');
  const healed = structuredClone(split);
  for (const tp of healed.topics) for (const p of tp.pairs) p.problem_codes = p.problem_codes.filter(c => c !== code);
  // the split appears in the second frame and is gone from the fifth on
  const files = [healed, split, split, split, split, healed].map((doc, i) => {
    const file = path.join(dir, `frame${i}.json`);
    fs.writeFileSync(file, JSON.stringify(doc));
    return file;
  });
  const browser = await cdp.launch();
  const server = await startServer(stepFile, files);
  const page = await browser.open(`${server.base}/index.html?view=detailed&live=1`);
  const row = `[...document.querySelectorAll('#problems-body tr')].find(tr => tr.dataset.code === ${JSON.stringify(code)})`;
  const mark = `(() => { const tr = ${row}; return tr ? tr.querySelector('.c-mark').textContent : null; })()`;
  const frame = async (i) => {
    step(i);
    await page.waitFor(`document.getElementById("meta").textContent.includes("frame-${i}")`, `frame ${i} on screen`);
    return page.evaluate(mark);
  };
  try {
    await frame(0);
    await page.evaluate(`(document.querySelector('.tab[data-view="problems"]').click(), true)`);
    assert.equal(await page.evaluate(mark), null, 'the first frame marks nothing');
    assert.equal(await frame(1), '+');
    await page.evaluate(`(${row}.click(), true)`);
    assert.equal(await page.evaluate(`document.querySelector('#panel h2').textContent`), code);
    assert.equal(await frame(2), '+');
    assert.equal(await frame(3), '+');
    assert.equal(await page.evaluate(`document.querySelector('#panel h2').textContent`), code, 'the selection is kept');
    assert.equal(await frame(4), '', 'held for three frames');
    assert.equal(await frame(5), '-');
    assert.equal(await page.evaluate('document.querySelector("#panel h2")'), null, 'a problem that went away selects nothing');
    assert.equal(await frame(6), '-');
    assert.equal(await frame(7), '-');
    assert.equal(await frame(8), null);
    page.checkErrors();
  } finally {
    await page.close();
    await browser.close();
    await server.stop();
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('live mode: the newest frame lights what changed, with a class that the next frame takes away (#563)', opts, async (t) => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ftv-fresh-'));
  const stepFile = path.join(dir, 'step');
  const step = value => fs.writeFileSync(stepFile, String(value));
  const code = 'shm-ipc-namespace-split';
  const split = load('shm_split.json');
  const healed = structuredClone(split);
  for (const tp of healed.topics) for (const p of tp.pairs) p.problem_codes = p.problem_codes.filter(c => c !== code);
  const unchanged = structuredClone(load('diff.json'));
  delete unchanged.changes;
  // frame-0 and frame-1 are the same pairs but for the split, frame-2 and frame-3 a diff and the same without its changes
  const docs = [healed, split, split, load('diff_before.json'), load('diff.json'), unchanged, load('diff_before.json'), load('diff.json'), unchanged];
  const files = docs.map((doc, i) => {
    const file = path.join(dir, `frame${i}.json`);
    fs.writeFileSync(file, JSON.stringify(doc));
    return file;
  });
  const browser = await cdp.launch();
  const server = await startServer(stepFile, files);
  const page = await browser.open(`${server.base}/index.html?view=detailed&live=1`);
  const frame = async i => {
    step(i);
    await page.waitFor(`document.getElementById("meta").textContent.includes("frame-${i}")`, `frame ${i} on screen`);
  };
  const fresh = sel => page.evaluate(`document.querySelectorAll(${JSON.stringify(sel)}).length`);
  const problemRow = 'tr.fresh[data-code="shm-ipc-namespace-split"]';
  try {
    await frame(0);
    assert.equal(await fresh('.fresh, .flash'), 0, 'the first frame lights nothing');
    await frame(1);
    assert.equal(await fresh('#problems-tab .count.flash'), 1, 'the count went up');
    await page.evaluate(`(() => { const i = document.getElementById('filter-topic'); i.value = '^/nothing$'; i.dispatchEvent(new Event('input', {bubbles: true})); i.dispatchEvent(new KeyboardEvent('keydown', {key: 'Enter', bubbles: true})); return true; })()`);
    await page.waitFor(`!document.querySelector('#problems-tab .count')`, 'the filter hides the count');
    await page.evaluate(`(() => { const i = document.getElementById('filter-topic'); i.value = ''; i.dispatchEvent(new Event('input', {bubbles: true})); i.dispatchEvent(new KeyboardEvent('keydown', {key: 'Enter', bubbles: true})); return true; })()`);
    await page.waitFor(`!!document.querySelector('#problems-tab .count')`, 'the count back');
    assert.equal(await fresh('#problems-tab .count.flash'), 0, 'a filter does not flash the count again');
    await page.evaluate(`(document.querySelector('.tab[data-view="problems"]').click(), true)`);
    assert.equal(await fresh(`#problems-body ${problemRow}`), 1, 'the new problem is lit');
    await frame(2);
    assert.equal(await fresh(`#problems-body ${problemRow}`), 0, 'the next frame takes it away');
    assert.equal(await fresh('#problems-tab .count.flash'), 0);
    await frame(3);
    await page.evaluate(`(document.querySelector('.tab[data-view="graph"]').click(), true)`);
    await frame(4);
    assert.ok(await fresh('#graph g.edge.fresh') > 0, 'a changed arrow is lit');
    assert.ok(await fresh('#graph g.edge.fresh.added, #graph g.edge.fresh.changed') > 0);
    await page.evaluate(`(document.querySelector('.tab[data-view="table"]').click(), true)`);
    assert.equal(await fresh('#pairs-body tr.fresh'), 0, 'a view shown late does not play the animation again');
    await frame(5);
    await frame(6);
    await frame(7);
    assert.ok(await fresh('#pairs-body tr.fresh') > 0, 'a changed pair row is lit');
    await frame(8);
    await page.evaluate(`(document.querySelector('.tab[data-view="graph"]').click(), true)`);
    assert.equal(await page.evaluate("[...document.querySelectorAll('.fresh')].map(e => e.tagName + ' ' + e.getAttribute('class')).join('|')"), '', 'the next frame takes them away');
    page.checkErrors();
  } finally {
    await page.close();
    await browser.close();
    await server.stop();
    fs.rmSync(dir, { recursive: true, force: true });
  }
});

test('live mode: a restarted server is not compared with the stream before it (#256)', opts, async (t) => {
  const code = 'shm-ipc-namespace-split';
  const split = load('shm_split.json');
  const bare = structuredClone(split);   // what a watch prints before it discovered anything
  bare.topics = [];
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ftv-restart-'));
  const write = (name, value) => {
    const file = path.join(dir, name);
    fs.writeFileSync(file, typeof value === 'string' ? value : JSON.stringify(value));
    return file;
  };
  const files = [write('split.json', split), write('bare.json', bare)];
  const row = `[...document.querySelectorAll('#problems-body tr')].find(tr => tr.dataset.code === ${JSON.stringify(code)})`;
  const mark = `(() => { const tr = ${row}; return tr ? tr.querySelector('.c-mark').textContent : null; })()`;
  for (const paused of [false, true]) {
    await t.test(paused ? 'while paused' : 'while following', async () => {
      const steps = [path.join(dir, `old-${paused}`), path.join(dir, `new-${paused}`)];
      const browser = await cdp.launch();
      const before = await startServer(steps[0], [files[0]]);
      const after = await startServer(steps[1], [files[1]]);
      const proxy = await startProxy(Number(new URL(before.base).port));
      const page = await browser.open(`${proxy.base}/index.html?view=detailed&live=1`);
      try {
        for (let i = 0; i < 3; ++i) {   // one at a time: a new connection gets the latest frame only
          fs.writeFileSync(steps[0], String(i));
          await page.waitFor(`/live: updated frame-${i} \\(#${i + 1}\\)/.test(${LIVE_TEXT})`, 'the old stream');
        }
        await page.evaluate(`(document.querySelector('.tab[data-view="problems"]').click(), true)`);
        assert.equal(await page.evaluate(mark), '');
        if (paused) await page.evaluate(`(document.getElementById('live-pause').click(), true)`);
        fs.writeFileSync(steps[1], '0');
        proxy.retarget(Number(new URL(after.base).port));
        if (paused) {
          await page.waitFor(`${LIVE_TEXT}.includes("of 4 (newest frame-0)")`, 'the new stream', 15000);
          await page.evaluate(`(document.getElementById('live-pause').click(), true)`);
        }
        await page.waitFor(`document.getElementById("meta").textContent.includes("frame-0") && /updated frame-0 \\(#4\\)/.test(${LIVE_TEXT})`,
          'the new stream on screen', 15000);
        assert.equal(await page.evaluate(mark), null, 'no - row for what the old stream showed');
        assert.equal(await page.evaluate("document.querySelectorAll('.fresh, .flash').length"), 0, 'nothing is lit after a restart');
        page.checkErrors();
      } finally {
        await page.close();
        await browser.close();
        await proxy.stop();
        await before.stop();
        await after.stop();
      }
    });
  }
  fs.rmSync(dir, { recursive: true, force: true });
});

test('live mode: ?live=merged follows the merged document of /merged/events', opts, async () => {
  const doc = JSON.parse(fs.readFileSync(path.join(WEB, '..', 'test', 'fixtures', 'hosts', 'expected', 'a.merged.json'), 'utf8'));
  const fewer = { ...doc, pairs: doc.pairs.slice(0, 1) };
  const streams = [];
  const server = http.createServer((req, res) => {
    const rel = new URL(req.url, 'http://x').pathname.replace(/^\/+/, '');
    if (rel === 'merged/events') {
      res.writeHead(200, { 'Content-Type': 'text/event-stream', 'Cache-Control': 'no-cache' });
      res.write(`id: 1\nevent: document\ndata: ${JSON.stringify(doc)}\n\n`);
      streams.push(res);
      return;
    }
    const file = path.join(WEB, rel);
    if (!file.startsWith(WEB + path.sep) || !fs.existsSync(file) || !fs.statSync(file).isFile()) { res.writeHead(404); res.end(); return; }
    const types = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css' };
    res.writeHead(200, { 'Content-Type': types[path.extname(file)] || 'application/octet-stream' });
    fs.createReadStream(file).pipe(res);
  });
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  const browser = await cdp.launch();
  const page = await browser.open(`http://127.0.0.1:${server.address().port}/index.html?live=merged`);
  try {
    await page.waitFor(`document.querySelectorAll("#merged-body tr").length === ${doc.pairs.length}`, 'the first merged frame');
    assert.deepEqual(await page.evaluate('[...document.querySelectorAll("#hosts .host")].map(b => b.dataset.host)'), doc.hosts.map(h => h.id));
    assert.equal(await page.evaluate('document.getElementById("timeline").hasAttribute("hidden")'), true);
    for (const r of streams) r.write(`id: 2\nevent: document\ndata: ${JSON.stringify(fewer)}\n\n`);
    await page.waitFor('document.querySelectorAll("#merged-body tr").length === 1', 'the second merged frame');
  } finally {
    await page.close();
    await browser.close();
    for (const r of streams) r.destroy();
    await new Promise(done => server.close(done));
  }
});


test('live mode: ?live=merged Pause holds the newest merged frame, Resume shows it; a host document shown from a chip is redrawn', opts, async () => {
  const doc = JSON.parse(fs.readFileSync(path.join(WEB, '..', 'test', 'fixtures', 'hosts', 'expected', 'a.merged.json'), 'utf8'));
  const fewer = { ...doc, pairs: doc.pairs.slice(0, 1) };
  const hostId = doc.hosts.find(h => h.document).id;
  const emptied = { ...doc, hosts: doc.hosts.map(h => (h.id === hostId ? { ...h, document: { ...h.document, topics: [] } } : h)) };
  const streams = [];
  const server = http.createServer((req, res) => {
    const rel = new URL(req.url, 'http://x').pathname.replace(/^\/+/, '');
    if (rel === 'merged/events') {
      res.writeHead(200, { 'Content-Type': 'text/event-stream', 'Cache-Control': 'no-cache' });
      res.write(`id: 1\nevent: document\ndata: ${JSON.stringify(doc)}\n\n`);
      streams.push(res);
      return;
    }
    const file = path.join(WEB, rel);
    if (!file.startsWith(WEB + path.sep) || !fs.existsSync(file) || !fs.statSync(file).isFile()) { res.writeHead(404); res.end(); return; }
    const types = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css' };
    res.writeHead(200, { 'Content-Type': types[path.extname(file)] || 'application/octet-stream' });
    fs.createReadStream(file).pipe(res);
  });
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  const browser = await cdp.launch();
  const page = await browser.open(`http://127.0.0.1:${server.address().port}/index.html?live=merged`);
  const ROWS = 'document.querySelectorAll("#merged-body tr").length';
  const send = (id, d) => { for (const r of streams) r.write(`id: ${id}\nevent: document\ndata: ${JSON.stringify(d)}\n\n`); };
  try {
    await page.waitFor(`${ROWS} === ${doc.pairs.length}`, 'the first merged frame');
    await page.click('#live-pause');
    await page.waitFor('document.getElementById("live-pause").textContent === "Resume"', 'paused');
    send(2, fewer);
    await page.waitFor('document.getElementById("live-text").textContent.includes("newest")', 'the live header');
    await new Promise(r => setTimeout(r, 300));
    assert.equal(await page.evaluate(ROWS), doc.pairs.length, 'the second frame is held while paused');
    await page.click('#live-pause');
    await page.waitFor(`${ROWS} === 1`, 'the held frame after Resume');
    // a host document shown from a chip is redrawn when a new live frame arrives
    send(3, doc);
    await page.waitFor(`${ROWS} === ${doc.pairs.length}`, 'the full frame again');
    await page.evaluate(`document.querySelector('#hosts .host[data-host=${JSON.stringify(hostId)}]').click()`);
    await page.waitFor('!document.getElementById("graph-view").hasAttribute("hidden")', 'the host graph');
    await page.waitFor(`${EDGE_IDS}.length > 0`, 'the host edges');
    send(4, emptied);
    await page.waitFor(`${EDGE_IDS}.length === 0`, 'the host graph redrawn from the new frame');
    assert.equal(await page.evaluate('document.getElementById("graph-view").hasAttribute("hidden")'), false);
  } finally {
    await page.close();
    await browser.close();
    for (const r of streams) r.destroy();
    await new Promise(done => server.close(done));
  }
});

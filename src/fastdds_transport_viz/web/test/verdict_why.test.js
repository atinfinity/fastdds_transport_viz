// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// The sentence of why under the verdict (web/verdict_why.js): complete, ordered, short (#441).
'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const M = require('../model.js');
const W = require('../verdict_why.js');
const VERDICTS = require('../verdicts.js');

const { PROBLEM, OK, whyOf } = W;
const WEB = path.join(__dirname, '..');

function jsonFiles(dir) {
  const out = [];
  for (const f of fs.readdirSync(dir, { withFileTypes: true })) {
    const q = path.join(dir, f.name);
    if (f.isDirectory()) out.push(...jsonFiles(q));
    else if (f.name.endsWith('.json')) out.push(q);
  }
  return out;
}

function shipped() {
  const docs = [];
  for (const d of ['sample', 'test/fixtures']) {
    for (const f of jsonFiles(path.join(WEB, d))) {
      try { docs.push([f, JSON.parse(fs.readFileSync(f, 'utf8'))]); } catch (e) { /* not a document */ }
    }
  }
  return docs;
}

function pairsOf(o, into) {
  if (!o || typeof o !== 'object') return;
  if (Array.isArray(o.pairs)) for (const p of o.pairs) if (p && typeof p === 'object' && p.transport) into.push(p);
  for (const v of Object.values(o)) pairsOf(v, into);
}

function nonInfoOf(o, into) {
  if (!o || typeof o !== 'object') return;
  if (o.reason_code_severities && typeof o.reason_code_severities === 'object') {
    for (const [k, v] of Object.entries(o.reason_code_severities)) if (v !== 'info') into.add(k);
  }
  for (const v of Object.values(o)) nonInfoOf(v, into);
}

const pair = (transport, reasons, extra) => ({ transport, confidence: 'certain', reasons, warnings: [], problem_codes: reasons, ...extra });
const why = (p, doc) => whyOf(p, M.pairVerdict(p, doc || {}), (doc || {}).reason_code_descriptions);
const okWhy = (transport, reasons) => why(pair(transport, reasons)).text;

test('every problem code has a sentence', () => {
  const codes = new Set(Object.keys(VERDICTS));
  for (const [, d] of shipped()) nonInfoOf(d, codes);
  const dir = path.join(WEB, '..', 'src', 'fastdds_transport_viz', 'src');
  if (fs.existsSync(dir)) {
    const src = fs.readFileSync(path.join(dir, 'decision.cpp'), 'utf8');
    const start = src.search(/const std::map<std::string, CodeInfo> & explanations\(\)/);
    assert.ok(start >= 0, 'explanations() not found in decision.cpp');
    const open = src.indexOf('m = {', start);
    const end = src.indexOf('\n  };', open);
    assert.ok(open >= 0 && end > open, 'explanations() table not found');
    const chunks = src.slice(open, end).split(/^ {4}\{"/m).slice(1).filter((c) => /Severity::(Warning|Error)/.test(c));
    assert.ok(chunks.length >= 25, `parsed only ${chunks.length} problem codes from explanations()`);
    for (const c of chunks) codes.add(c.match(/^[a-z0-9-]+/)[0]);
  }
  assert.deepEqual([...codes].filter((c) => !(c in PROBLEM)), []);
});

test('every transport has an ok sentence, and the intra-process one', () => {
  for (const t of ['SHM', 'DATA_SHARING', 'UDPv4', 'UDPv6', 'TCPv4', 'TCPv6']) {
    const w = why(pair(t, []));
    assert.ok(w.text, t);
    assert.equal(w.from, 'ok', t);
  }
  assert.match(okWhy('SHM', ['intra-process']), /one process/);
  assert.equal(why(pair('SHM', ['both-shm-locators'])).from, 'ok');
  assert.equal(OK.length > 20, true);
});

test('every pair of every shipped document and case gets a sentence', () => {
  let n = 0;
  for (const [f, d] of shipped()) {
    const pairs = [];
    pairsOf(d, pairs);
    for (const p of pairs) {
      const w = why(p, d);
      assert.ok(w.text && w.from !== 'fallback', `${path.basename(f)} ${p.writer_guid}: ${JSON.stringify(w)}`);
      n++;
    }
  }
  assert.ok(n > 20);
  const cases = JSON.parse(fs.readFileSync(path.join(WEB, 'test', 'fixtures', 'verdict', 'cases.json'), 'utf8'));
  for (const c of cases) {
    const w = why(c, { reason_code_severities: c.severities });
    assert.ok(w.text && w.from !== 'fallback', `${c.name}: ${JSON.stringify(w)}`);
  }
});

test('the order of the rules is the precedence', () => {
  assert.match(okWhy('SHM', ['both-shm-locators', 'intra-process']), /one process/);
  assert.match(okWhy('UDPv4', ['common-udpv4-locator', 'different-host']), /different hosts/);
  assert.match(okWhy('UDPv4', ['reader-no-shm-locator', 'writer-no-shm-locator']), /neither side/);
  assert.match(okWhy('UDPv4', ['reader-no-shm-locator']), /reader does not/);
  assert.match(okWhy('UDPv4', ['writer-no-shm-locator']), /writer does not/);
  assert.match(okWhy('DATA_SHARING', ['datasharing-unverified-by-traffic']), /no traffic has confirmed/);
  assert.match(okWhy('DATA_SHARING', ['datasharing-confirmed-no-traffic']), /confirms it/);
  // the level decides first: a finding beats any ok rule
  const p = pair('UDPv4', ['reader-no-shm-locator'], { problem_codes: ['reader-no-shm-locator'] });
  const doc = { reason_code_severities: { 'reader-no-shm-locator': 'warning' } };
  assert.equal(why(p, doc).from, 'finding');
  assert.match(why(p, doc).text, /reader's participant runs without SHM/);
});

test('a code newer than the viewer falls back to its description, else nothing', () => {
  const doc = {
    reason_code_severities: { 'brand-new-code': 'error' },
    reason_code_descriptions: { 'brand-new-code': 'The new thing broke. More words follow.' },
  };
  const p = pair('NONE', [], { problem_codes: ['brand-new-code'] });
  assert.deepEqual(why(p, doc), { text: 'The new thing broke.', from: 'fallback' });
  assert.deepEqual(why(p, { reason_code_severities: doc.reason_code_severities }), { text: '', from: 'fallback' });
  // NONE without a code of its own
  assert.equal(why(pair('NONE', ['different-host'])).text, W.NONE_DEFAULT);
  // an unknown transport
  assert.equal(why(pair('FOO', [])).text, 'The data goes over FOO.');
});

test('style: one sentence, capital, one period, 110 characters at most', () => {
  const all = [...Object.entries(PROBLEM), ...OK.map((r, i) => [`ok#${i}`, r.text]), ['NONE_DEFAULT', W.NONE_DEFAULT], ['OK_DEFAULT', W.OK_DEFAULT]];
  for (const [k, t] of all) {
    assert.match(t, /^[A-Z]/, k);
    assert.ok(t.endsWith('.') && !t.slice(0, -1).includes('. '), k);
    assert.ok(t.length <= 110, `${k}: ${t.length}`);
  }
  for (const [c, t] of Object.entries(PROBLEM)) {
    if (c in VERDICTS) assert.notEqual(t, VERDICTS[c], c);
  }
});

test('no placeholder survives', () => {
  for (const t of ['SHM', 'DATA_SHARING', 'UDPv4', 'UDPv6', 'TCPv4', 'TCPv6', 'FOO']) {
    for (const reasons of [[], ['different-host'], ['writer-no-shm-locator'], [`common-${t.toLowerCase()}-locator`]]) {
      assert.ok(!why(pair(t, reasons)).text.includes('{'), t);
    }
  }
  for (const c of Object.keys(PROBLEM)) {
    const p = pair('UDPv4', [], { problem_codes: [c] });
    assert.ok(!why(p, { reason_code_severities: { [c]: 'warning' } }).text.includes('{'), c);
  }
});

test('the writer side of a no-shm warning names the cause', () => {
  const p = pair('UDPv4', ['writer-no-shm-locator'], { problem_codes: ['writer-no-shm-locator'] });
  const doc = { reason_code_severities: { 'writer-no-shm-locator': 'warning' } };
  assert.equal(why(p, doc).from, 'finding');
  assert.match(why(p, doc).text, /writer's participant runs without SHM/);
});

test('no-shm ok rules are reached', () => {
  const after = JSON.parse(fs.readFileSync(path.join(WEB, 'sample', 'diff_after.json'), 'utf8'));
  const ps = [];
  pairsOf(after, ps);
  const hit = ps.filter((p) => (p.reasons || []).includes('reader-no-shm-locator'));
  assert.ok(hit.length > 0);
  for (const p of hit) {
    const w = why(p, after);
    assert.equal(w.from, 'ok');
    assert.match(w.text, /reader does not offer/);
  }
  const cases = [
    [['writer-no-shm-locator'], /writer does not offer/],
    [['reader-no-shm-locator'], /reader does not offer/],
    [['writer-no-shm-locator', 'reader-no-shm-locator'], /neither side offers/],
  ];
  for (const [codes, re] of cases) {
    const doc = { reason_code_severities: Object.fromEntries(codes.map((c) => [c, 'info'])) };
    const w = why(pair('UDPv4', codes, { problem_codes: codes }), doc);
    assert.equal(w.from, 'ok', codes.join());
    assert.match(w.text, re);
  }
});

test('no-shm problem sentences do not repeat the finding or verdict wording', () => {
  const TITLES = require('../reason_titles.js');
  for (const c of ['reader-no-shm-locator', 'writer-no-shm-locator']) {
    const text = PROBLEM[c].toLowerCase();
    assert.ok(!text.includes(String(TITLES[c]).toLowerCase()), c);
    const v = String(VERDICTS[c]).replace('same host, but ', '').toLowerCase();
    assert.ok(!text.includes(v), c);
  }
});

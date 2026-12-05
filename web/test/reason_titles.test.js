// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// Every reason code of the shipped documents has a short title (web/reason_titles.js).
'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const TITLES = require('../reason_titles.js');
const VERDICTS = require('../verdicts.js');

function jsonFiles(dir) {
  const out = [];
  for (const f of fs.readdirSync(dir, { withFileTypes: true })) {
    const q = path.join(dir, f.name);
    if (f.isDirectory()) out.push(...jsonFiles(q));
    else if (f.name.endsWith('.json')) out.push(q);
  }
  return out;
}

function codesOf(o, into) {
  if (!o || typeof o !== 'object') return;
  if (o.reason_code_descriptions && typeof o.reason_code_descriptions === 'object') {
    for (const k of Object.keys(o.reason_code_descriptions)) into.add(k);
  }
  for (const v of Object.values(o)) codesOf(v, into);
}

test('every code of the samples and fixtures has a title', () => {
  const codes = new Set(Object.keys(VERDICTS));
  for (const d of ['sample', 'test/fixtures']) {
    for (const f of jsonFiles(path.join(__dirname, '..', d))) {
      try { codesOf(JSON.parse(fs.readFileSync(f, 'utf8')), codes); } catch (e) { /* not a document */ }
    }
  }
  assert.ok(codes.size > 50);
  const missing = [...codes].filter((c) => !(c in TITLES));
  assert.deepEqual(missing, []);
});

test('every code of the C++ description tables has a title', () => {
  // the shipped samples miss codes that only some hosts raise (type-unbounded, ...)
  const dir = path.join(__dirname, '..', '..', 'src', 'fastdds_transport_viz', 'src');
  if (!fs.existsSync(dir)) return;
  // only the table of explanations() in decision.cpp, from `m = {` to its closing `};`
  const src = fs.readFileSync(path.join(dir, 'decision.cpp'), 'utf8');
  const start = src.search(/const std::map<std::string, CodeInfo> & explanations\(\)/);
  assert.ok(start >= 0, 'explanations() not found in decision.cpp');
  const open = src.indexOf('m = {', start);
  const end = src.indexOf('\n  };', open);
  assert.ok(open >= 0 && end > open, 'explanations() table not found');
  const codes = new Set();
  for (const m of src.slice(open, end).matchAll(/^ {4}\{"([a-z0-9-]+)",\s*\{/gm)) codes.add(m[1]);
  assert.ok(codes.size >= 50, `parsed only ${codes.size} codes from explanations()`);
  codes.delete('qos'); // a decision-path node, not a reason code
  assert.deepEqual([...codes].filter((c) => !(c in TITLES)), []);
});

test('titles are short, capitalised, without a final period', () => {
  for (const [code, t] of Object.entries(TITLES)) {
    assert.ok(t.length <= 45, `${code}: ${t.length}`);
    assert.match(t, /^[A-Z]/, code);
    assert.ok(!t.endsWith('.'), code);
  }
});

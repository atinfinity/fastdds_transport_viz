// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// web/merged.js on the recorded merged documents (test/fixtures/hosts/expected/).
'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const M = require('../merged.js');

const EXPECTED = path.join(__dirname, '..', '..', 'test', 'fixtures', 'hosts', 'expected');
const load = (n) => JSON.parse(fs.readFileSync(path.join(EXPECTED, n + '.merged.json'), 'utf8'));

test('a: rows without flags, two distinct owners', () => {
  const doc = load('a');
  assert.ok(M.isMerged(doc));
  const rows = M.mergedRows(doc);
  assert.equal(rows.length, doc.pairs.length);
  assert.ok(rows.every((r) => r.flags.length === 0 && !r.warn));
  const owners = new Set(rows.flatMap((r) => [r.writerOwner, r.readerOwner]));
  assert.deepEqual([...owners].sort(), ['jetson', 'pc']);
  const first = rows[0];
  assert.equal(first.authority, 'pc');
  assert.equal(first.transport, 'SHM');
  const joined = rows.find((r) => r.authority === null);
  assert.equal(joined.transport, 'UDPv4 / UDPv4');
  assert.equal(first.writerEnd.ownership, 'assigned');
  assert.equal(first.views.length, 2);
  const band = M.hostBand(doc);
  assert.deepEqual(band.hosts.map((h) => h.id), ['pc', 'jetson']);
  assert.deepEqual(band.warnings, []);
});

test('b: ambiguous, host-id-collision, two views', () => {
  const doc = load('b');
  const rows = M.mergedRows(doc);
  assert.ok(rows.length > 0);
  assert.ok(rows.every((r) => r.flags.includes('ambiguous') && r.warn && r.views.length === 2));
  assert.equal(rows[0].writerOwner, '');
  assert.equal(rows[0].writerEnd.ownership, 'ambiguous');
  assert.deepEqual(rows[0].writerEnd.claimed_by, ['jetson-a', 'jetson-b']);
  const band = M.hostBand(doc);
  assert.equal(band.warnings.length, 1);
  assert.equal(band.warnings[0].code, 'host-id-collision');
  assert.deepEqual(band.warnings[0].hosts, ['jetson-a', 'jetson-b']);
});

test('c: one-sided is a warning even with a transport', () => {
  const rows = M.mergedRows(load('c'));
  const one = rows.filter((r) => r.flags.includes('one-sided'));
  assert.ok(one.length > 0);
  assert.ok(one.every((r) => r.warn && r.transport !== '' && r.seenBy.length === 1));
  assert.ok(rows.some((r) => !r.warn));
});

test('clock text and the no-clock case', () => {
  assert.equal(M.clockText({ offset_ns: 1200000, error_ns: 400000, rtt_ns: 1, samples: 3 }), '+1.2 ms ± 0.4 ms');
  assert.equal(M.clockText({ offset_ns: -2500000, error_ns: 100000, rtt_ns: 1, samples: 3 }), '-2.5 ms ± 0.1 ms');
  assert.equal(M.clockText(null), '');
  const doc = load('a');
  doc.hosts[0].clock = { offset_ns: 1200000, error_ns: 400000, rtt_ns: 5, samples: 4 };
  doc.hosts[1].error = 'boom';
  const hosts = M.hostBand(doc).hosts;
  assert.equal(hosts[0].clock, '+1.2 ms ± 0.4 ms');
  assert.equal(hosts[1].clock, '');
  assert.ok(hosts[0].title.includes(doc.hosts[0].key));
  assert.ok(hosts[1].title.includes('boom'));
});

test('unknown state is tolerated', () => {
  const doc = load('a');
  doc.hosts[0].state = 'rebooting';
  const chip = M.hostBand(doc).hosts[0];
  assert.equal(chip.state, 'rebooting');
  assert.equal(chip.knownState, false);
  delete doc.hosts[1].state;
  assert.equal(M.hostBand(doc).hosts[1].state, 'unknown');
});

test('isMerged is false for schema_version 1 documents; hostDocument', () => {
  const sample = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'sample', 'sample.json'), 'utf8'));
  assert.equal(M.isMerged(sample), false);
  assert.equal(M.isMerged(null), false);
  assert.deepEqual(M.mergedRows(sample), []);
  const doc = load('a');
  assert.equal(M.hostDocument(doc, 'pc'), doc.hosts[0].document);
  assert.equal(M.hostDocument(doc, 'nope'), null);
  assert.equal(M.hostDocument(sample, 'pc'), null);
});

test('node names resolve from the documents of the hosts; unknown guid gives null', () => {
  for (const c of ['a', 'b', 'c']) {
    const rows = M.mergedRows(load(c));
    assert.ok(rows.every((r) => r.writerNode === null || typeof r.writerNode === 'string'));
    assert.ok(rows.every((r) => typeof r.writer === 'string' && typeof r.reader === 'string'));
  }
  const doc = load('a');
  const ep = doc.hosts[0].document.topics.flatMap((t) => t.writers).find((w) => w.node);
  const pair = doc.pairs[0];
  pair.writer = ep.guid;
  pair.writer_owner = doc.hosts[0].id;
  pair.reader = '01.ff.ff.ff.00.00.00.00.00.00.00.00|00.00.00.04';
  const row = M.mergedRows(doc)[0];
  assert.equal(row.writerNode, ep.node);
  assert.equal(row.writer, ep.guid);
  assert.equal(row.readerNode, null);
  const all = ['a', 'b', 'c'].flatMap((c) => M.mergedRows(load(c)));
  assert.ok(all.some((r) => r.writerNode || r.readerNode));
});

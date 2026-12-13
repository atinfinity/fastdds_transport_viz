// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// Unit tests of src/adapter.ts on the documents of web/sample (run: npm test).

import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";

import { adaptDocumentMessage, type PairRow } from "../src/adapter.ts";

const sampleText = (name: string): string =>
  readFileSync(new URL(`../../web/sample/${name}`, import.meta.url), "utf8");

function rowsOf(name: string): PairRow[] {
  const result = adaptDocumentMessage({ data: sampleText(name) });
  assert.ok(result.ok, result.ok ? "" : result.error);
  return result.rows;
}

test("a document: one row per pair, with endpoints, transport and verdict", () => {
  const text = sampleText("sample.json");
  const doc = JSON.parse(text);
  const result = adaptDocumentMessage({ data: text });
  assert.ok(result.ok);
  assert.equal(result.observedAt, doc.observed_at);
  const pairs = doc.topics.reduce((n: number, t: { pairs: unknown[] }) => n + t.pairs.length, 0);
  assert.equal(result.rows.length, pairs);
  assert.equal(new Set(result.rows.map(r => r.id)).size, pairs);

  const chatter = result.rows.find(r => r.topic === "/chatter" && r.writerNode === "/talker" && r.readerNode === "/listener");
  assert.ok(chatter);
  assert.equal(chatter.transport, "SHM");
  assert.equal(chatter.level, "ok");
  assert.equal(chatter.verdict, "ok: shared memory");
  assert.deepEqual(chatter.findings, []);
  const pair = doc.topics.flatMap((t: { pairs: unknown[] }) => t.pairs)
    .find((p: { writer_guid: string; reader_guid: string }) => p.writer_guid === chatter.writerGuid && p.reader_guid === chatter.readerGuid);
  assert.ok(pair);
  assert.equal(chatter.writerHost, pair.writer_host);
  assert.equal(chatter.readerHost, pair.reader_host);
  assert.notEqual(chatter.measured, "");      // a capture with --stats
  assert.equal(chatter.internal, false);

  assert.ok(result.rows.some(r => r.internal && r.topic === "/parameter_events"));
});

test("/bond is an internal topic (#509)", () => {
  const doc = JSON.parse(sampleText("sample.json"));
  const bond = JSON.parse(JSON.stringify(doc.topics.find((t: { topic: string }) => t.topic === "/chatter")));
  bond.topic = "/bond";
  bond.dds_topic = "rt/bond";
  doc.topics.push(bond);
  const result = adaptDocumentMessage({ data: JSON.stringify(doc) });
  assert.ok(result.ok);
  const rows = result.rows.filter(r => r.topic === "/bond");
  assert.ok(rows.length > 0);
  assert.ok(rows.every(r => r.internal));
});
test("a document with warnings: the codes and the findings of the pair", () => {
  const rows = rowsOf("shm_split.json");
  const split = rows.find(r => r.topic === "/chatter");
  assert.ok(split);
  assert.equal(split.transport, "NONE");
  assert.deepEqual(split.warnings, ["shm-ipc-namespace-split"]);
  assert.equal(split.level, "error");
  assert.ok(split.findings.some(f => f.code === "shm-ipc-namespace-split" && f.sentence.length > 0));
  assert.match(split.verdict, /^no communication: /);
});

test("a document of before severities: the warnings are the findings", () => {
  const rows = rowsOf("easy_mode.json");
  assert.equal(rows.length, 1);
  for (const r of rows) assert.ok(["ok", "likely", "warning", "error"].includes(r.level));
});

test("malformed input: a clear error, never a throw", () => {
  const error = (message: unknown): string => {
    const result = adaptDocumentMessage(message);
    assert.equal(result.ok, false);
    return result.ok ? "" : result.error;
  };
  assert.match(error({ data: "{not json" }), /^malformed JSON: /);
  assert.match(error({ data: "" }), /^malformed JSON: /);
  assert.match(error(null), /no "data" string/);
  assert.match(error({ data: 42 }), /no "data" string/);
  assert.match(error({ data: "[]" }), /not a transport_viz document: the JSON is not an object/);
  assert.match(error({ data: "{}" }), /no "topics" array/);
  assert.match(error({ data: '{"topics": [null]}' }), /topics\[0\] is not an object/);
  assert.match(error({ data: '{"topics": [{"writers": [], "readers": []}]}' }), /topics\[0\] has no "pairs" array/);
  // the shape is right, but model.js cannot read the contents
  const pair = { writer_guid: "w", reader_guid: "r", transport: "SHM" };
  assert.match(
    error({ data: JSON.stringify({ topics: [{ topic: "/t", writers: [], readers: [], pairs: [pair], unmatched_reasons: [] }] }) }),
    /^not a transport_viz document: /,
  );
  assert.match(
    error({ data: JSON.stringify({ topics: [{ topic: "/t", writers: [null], readers: [], pairs: [], unmatched_reasons: [] }] }) }),
    /^not a transport_viz document: /,
  );
});

test("an empty document has no rows", () => {
  const result = adaptDocumentMessage({ data: '{"topics": []}' });
  assert.deepEqual(result, { ok: true, rows: [], observedAt: undefined });
});

const mergedText = (name: string): string =>
  readFileSync(new URL(`../../src/fastdds_transport_viz/test/fixtures/hosts/expected/${name}`, import.meta.url), "utf8");

test("a merged document names the hosts and the URL of one host, not an empty table", () => {
  const result = adaptDocumentMessage({ data: mergedText("a.merged.json") });
  assert.ok(!result.ok);
  assert.match(result.error, /hosts: pc, jetson;/);
  assert.match(result.error, /http:\/\/<merge>\/hosts\/<id>\//);
});

test("a merged document names the server it was read from", () => {
  const result = adaptDocumentMessage({ data: mergedText("a.merged.json") }, "http://merge:8765");
  assert.ok(!result.ok);
  assert.match(result.error, /URL http:\/\/merge:8765\/hosts\/<id>\//);
});

test("a merged document that has topics is still merged", () => {
  const doc = { ...JSON.parse(mergedText("a.merged.json")), topics: [] };
  const result = adaptDocumentMessage({ data: JSON.stringify(doc) });
  assert.ok(!result.ok);
  assert.match(result.error, /merged document/);
});

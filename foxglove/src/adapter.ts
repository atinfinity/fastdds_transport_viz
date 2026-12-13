// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// From a message of /transport_viz/document (std_msgs/msg/String, one `--watch --json`
// document of `transport_viz --watch --publish`, #259) to the rows of the pair table.
// Pure: no Foxglove API, no DOM. The model and the verdicts are web/model.js's own (#313).

import Model from "../../web/model.js";

/** The topic `transport_viz --watch --publish` writes to (`--ros-args -r` may rename it). */
export const DOCUMENT_TOPIC = "/transport_viz/document";

/** A finding of a pair: what is wrong with it, worst first. */
export interface Finding {
  severity: string;
  code: string;
  sentence: string;
}

/** One row of the pair table: a matched writer and reader of a topic. */
export interface PairRow {
  /** Unique in the document: `<dds_topic>#<index of the pair>`. */
  id: string;
  /** The ROS topic (or the DDS topic of a non-ROS one). */
  topic: string;
  /** /parameter_events, /rosout, /bond or a folded buffer companion: what "hide internal topics" hides. */
  internal: boolean;
  writerNode: string;
  readerNode: string;
  writerHost: string;
  readerHost: string;
  writerGuid: string;
  readerGuid: string;
  /** The predicted transport: UDPv4, UDPv6, TCPv4, TCPv6, SHM, DATA_SHARING or NONE. */
  transport: string;
  confidence: string;
  /** The measured traffic as the viewer's MEASURED cell shows it; "" when not measured. */
  measured: string;
  level: "ok" | "likely" | "warning" | "error";
  /** "ok: shared memory", "warning: <the first finding>", "no communication: ...". */
  verdict: string;
  /** The pair's `warnings` codes as the document lists them. */
  warnings: string[];
  findings: Finding[];
}

export type AdaptResult =
  | { ok: true; rows: PairRow[]; observedAt: string | undefined }
  | { ok: false; error: string };

const isObject = (v: unknown): v is Record<string, unknown> =>
  typeof v === "object" && v != null && !Array.isArray(v);

const text = (v: unknown): string => (typeof v === "string" ? v : "");

const strings = (v: unknown): string[] => (Array.isArray(v) ? v.map(String) : []);

/**
 * The text for a merged document of a merge server (`merged_schema_version`), which the panel
 * does not show: the host ids, and the URL that opens one host. `base` is `http://<merge>` unless
 * the caller knows the server.
 */
export function mergedMessage(doc: Record<string, unknown>, base = "http://<merge>"): string {
  const ids = Array.isArray(doc.hosts)
    ? doc.hosts.filter(isObject).filter(h => h.id != undefined).map(h => String(h.id))
    : [];
  return (
    "this is a merged document of several hosts, which this panel does not show: " +
    `hosts: ${ids.length > 0 ? ids.join(", ") : "(none)"}; ` +
    `open one host with the URL ${base}/hosts/<id>/`
  );
}

/** Why `doc` is not a document model.js can read, or undefined when it is one. */
function documentError(doc: unknown): string | undefined {
  if (!isObject(doc)) return "the JSON is not an object";
  if (!Array.isArray(doc.topics)) return 'the document has no "topics" array';
  for (const [i, t] of doc.topics.entries()) {
    if (!isObject(t)) return `topics[${i}] is not an object`;
    for (const key of ["writers", "readers", "pairs", "unmatched_reasons"]) {
      if (!Array.isArray(t[key])) return `topics[${i}] has no "${key}" array`;
    }
  }
  return undefined;
}

/**
 * The pair rows of one message of the document topic, `{data: string}` as std_msgs/String
 * arrives in Foxglove; or why it is not a transport_viz document. `base` is the server of a live
 * source, for the URL a merged document names.
 */
export function adaptDocumentMessage(message: unknown, base?: string): AdaptResult {
  if (!isObject(message) || typeof message.data !== "string") {
    return { ok: false, error: 'not a std_msgs/String message: no "data" string' };
  }
  let doc: unknown;
  try {
    doc = JSON.parse(message.data);
  } catch (err) {
    return { ok: false, error: `malformed JSON: ${err instanceof Error ? err.message : String(err)}` };
  }
  // judged before "topics": a merged document that has one is still merged
  if (isObject(doc) && "merged_schema_version" in doc) return { ok: false, error: mergedMessage(doc, base) };
  const error = documentError(doc);
  if (error != undefined) return { ok: false, error: `not a transport_viz document: ${error}` };

  // documentError checks the shape model.js walks, not every field: a pair whose GUID matches
  // no endpoint, or a null endpoint, still throws inside model.js. That is a bad document too.
  try {
    return adaptDocument(doc as Record<string, unknown>);
  } catch (err) {
    return {
      ok: false,
      error: `not a transport_viz document: ${err instanceof Error ? err.message : String(err)}`,
    };
  }
}

function adaptDocument(doc: Record<string, unknown>): AdaptResult {
  const document = Model.normalizeDocument(doc);
  const rows = Model.buildModel(document).pairs.map((mp): PairRow => {
    const { pair, topic } = mp;
    const verdict = Model.pairVerdict(pair, document);
    return {
      id: mp.id,
      topic: text(topic.topic) || text(topic.dds_topic),
      internal: Model.isInternalTopic(topic),
      writerNode: mp.writerNode,
      readerNode: mp.readerNode,
      writerHost: text(pair.writer_host) || text(mp.writer?.host),
      readerHost: text(pair.reader_host) || text(mp.reader?.host),
      writerGuid: text(pair.writer_guid),
      readerGuid: text(pair.reader_guid),
      transport: text(pair.transport),
      confidence: text(pair.confidence),
      measured: Model.measuredText(pair.measured, pair.reasons),
      level: verdict.level,
      verdict: Model.verdictText(verdict),
      warnings: strings(pair.warnings),
      findings: verdict.findings,
    };
  });
  return { ok: true, rows, observedAt: text(document.observed_at) || undefined };
}

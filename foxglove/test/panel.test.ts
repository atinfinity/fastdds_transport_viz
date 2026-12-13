// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// The panel of dist/extension.js in headless Chrome with a fake PanelExtensionContext
// (test/panel_page.ts). Skipped without a browser unless FTV_REQUIRE_BROWSER is set, and
// without dist/extension.js unless FOXGLOVE_REQUIRE_BUNDLE is set (CI sets both).

import assert from "node:assert/strict";
import { existsSync } from "node:fs";
import { after, before, describe, it } from "node:test";

import { adaptDocumentMessage, DOCUMENT_TOPIC, type PairRow } from "../src/adapter.ts";
import { DEFAULT_LIVE_URL } from "../src/live.ts";
import { bundle, cdp, type CdpBrowser, type CdpPage, messageEvent, openPanel, sampleText } from "./panel_page.ts";

const skip = cdp.browserSkip() ||
  (!process.env.FOXGLOVE_REQUIRE_BUNDLE && !existsSync(bundle) ? "no dist/extension.js" : "");

/** The text of a Transport pill: a likely pair carries a "?" as in the web viewer. */
const pillText = (r: PairRow): string => r.confidence === "likely" ? `${r.transport}?` : r.transport;

const sampleRows = (): PairRow[] => {
  const result = adaptDocumentMessage({ data: sampleText("sample.json") });
  assert.ok(result.ok);
  return result.rows;
};

const ROWS = 'document.querySelectorAll(".tv-table tbody tr").length';
const column = (className: string): string =>
  `[...document.querySelectorAll(".tv-table tbody td.${className}")].map(td => td.textContent)`;
const message = 'document.querySelector(".tv-message")?.textContent ?? null';

/** Click the panel's own "hide internal topics" checkbox. */
const clickToggle = (page: CdpPage) =>
  page.evaluate('document.querySelector("input.tv-hide-internal").click(), true');

describe("the Transport Viz panel", skip ? { skip } : {}, () => {
  let browser: CdpBrowser;
  before(async () => {
    browser = await cdp.launch();
  });
  after(async () => {
    await browser?.close();
  });

  async function withPanel(initialState: unknown, fn: (page: CdpPage) => Promise<void>): Promise<void> {
    const page = await openPanel(browser, initialState);
    try {
      await fn(page);
      page.checkErrors();
    } finally {
      await page.close();
    }
  }

  it("subscribes to the document topic and waits for a message", () => withPanel(undefined, async page => {
    assert.deepEqual(await page.evaluate("ctx.subscriptions"), [[{ topic: DOCUMENT_TOPIC }]]);
    assert.deepEqual(await page.evaluate("ctx.watched.slice().sort()"), ["colorScheme", "currentFrame", "didSeek", "topics"]);
    assert.equal(await page.evaluate("ctx.settings.nodes.general.fields.topic.value"), DOCUMENT_TOPIC);
    assert.equal(await page.evaluate(message), `No message on ${DOCUMENT_TOPIC} yet.`);
    assert.equal(await page.evaluate("ctx.render({})"), 1);
    assert.equal(await page.evaluate(ROWS), 0);
    assert.equal(await page.evaluate("document.querySelector('input.tv-hide-internal').checked"), true);
    // the topic source is the default: no stream, no live state, no URL field
    assert.equal(await page.evaluate("ctx.settings.nodes.general.fields.source.value"), "topic");
    assert.equal(await page.evaluate("'url' in ctx.settings.nodes.general.fields"), false);
    assert.equal(await page.evaluate("eventSources.length"), 0);
    assert.equal(await page.evaluate('document.querySelector(".tv-live").hidden'), true);
  }));

  it("shows the pairs of the sample, internal topics hidden until the toggle", () => withPanel(undefined, async page => {
    const rows = sampleRows();
    const shown = rows.filter(r => !r.internal);
    assert.ok(shown.length > 0 && shown.length < rows.length, "the sample has internal and other pairs");
    const event = messageEvent(DOCUMENT_TOPIC, sampleText("sample.json"));
    assert.equal(await page.evaluate(`ctx.render({ currentFrame: [${JSON.stringify(event)}] })`), 1);

    assert.equal(await page.evaluate(ROWS), shown.length);
    assert.deepEqual(await page.evaluate(column("tv-transport")), shown.map(pillText));
    assert.deepEqual(await page.evaluate(column("tv-topic")), shown.map(r => r.topic));
    assert.deepEqual(await page.evaluate(column("tv-endpoints")), shown.map(r => `${r.writerNode} → ${r.readerNode}`));
    assert.deepEqual(await page.evaluate(column("tv-verdict")), shown.map(r => r.verdict));
    assert.deepEqual(
      await page.evaluate('[...document.querySelectorAll(".tv-table tbody .tv-level")].map(s => s.className)'),
      shown.map(r => `tv-level ${r.level}`),
    );
    assert.deepEqual(
      await page.evaluate('[...document.querySelectorAll(".tv-table thead th")].map(th => th.textContent)'),
      ["Topic", "Writer → reader", "Transport", "Confidence", "Measured", "Verdict", "Warnings"],
    );
    assert.match(String(await page.evaluate('document.querySelector(".tv-summary").textContent')),
      new RegExp(`${shown.length} pairs \\(${rows.length - shown.length} internal hidden\\)`));

    await clickToggle(page);
    assert.equal(await page.evaluate(ROWS), rows.length);
    assert.deepEqual(await page.evaluate(column("tv-transport")), rows.map(pillText));
    assert.deepEqual(await page.evaluate("ctx.saved.at(-1)"), { source: "topic", topic: DOCUMENT_TOPIC, url: DEFAULT_LIVE_URL, hideInternal: false });
    assert.equal(await page.evaluate("ctx.settings.nodes.general.fields.hideInternal.value"), false);

    // a render tick without a message, or with the same document again, keeps the table's
    // own nodes (a text selection or a tooltip survives playback); a seek drops the document
    await page.evaluate('window.firstRow = document.querySelector(".tv-table tbody tr"), true');
    await page.evaluate('ctx.render({ currentFrame: [], colorScheme: "light", topics: [] })');
    assert.equal(await page.evaluate(ROWS), rows.length);
    assert.equal(await page.evaluate('document.querySelector(".tv-table tbody tr") === window.firstRow'), true);
    await page.evaluate(`ctx.render({ currentFrame: [${JSON.stringify(event)}] })`);
    assert.equal(await page.evaluate('document.querySelector(".tv-table tbody tr") === window.firstRow'), true);
    await page.evaluate('ctx.render({ colorScheme: "dark" })');
    assert.equal(await page.evaluate('document.querySelector(".tv-table tbody tr") === window.firstRow'), true);
    await page.evaluate("ctx.render({ didSeek: true, currentFrame: [] })");
    assert.equal(await page.evaluate(ROWS), 0);
  }));

  it("the warnings of a pair, with their findings as the title", () => withPanel(undefined, async page => {
    const event = messageEvent(DOCUMENT_TOPIC, sampleText("shm_split.json"));
    await page.evaluate(`ctx.render({ currentFrame: [${JSON.stringify(event)}] })`);
    const cell = await page.evaluate(`(() => {
      const tr = [...document.querySelectorAll(".tv-table tbody tr")].find(tr => tr.querySelector(".tv-topic").textContent === "/chatter");
      const td = tr.querySelector(".tv-warnings");
      return { text: td.textContent, title: td.title, level: tr.dataset.level };
    })()`) as { text: string; title: string; level: string };
    assert.equal(cell.text, "shm-ipc-namespace-split");
    assert.ok(cell.title.length > 0);
    assert.equal(cell.level, "error");
  }));

  it("a malformed message: the adapter's error, then the next good one", () => withPanel(undefined, async page => {
    await page.evaluate(`ctx.render({ currentFrame: [${JSON.stringify(messageEvent(DOCUMENT_TOPIC, "{not json"))}] })`);
    assert.match(String(await page.evaluate(message)), new RegExp(`^Cannot read the message on ${DOCUMENT_TOPIC}: malformed JSON: `));
    assert.equal(await page.evaluate('document.querySelector(".tv-message").classList.contains("tv-error")'), true);
    assert.equal(await page.evaluate(ROWS), 0);

    await page.evaluate(`ctx.render({ currentFrame: [${JSON.stringify(messageEvent(DOCUMENT_TOPIC, "{}"))}] })`);
    assert.match(String(await page.evaluate(message)), /not a transport_viz document: the document has no "topics" array$/);

    // the latest message of the frame wins
    const frame = [messageEvent(DOCUMENT_TOPIC, "{}"), messageEvent(DOCUMENT_TOPIC, sampleText("sample.json"))];
    await page.evaluate(`ctx.render({ currentFrame: ${JSON.stringify(frame)} })`);
    assert.equal(await page.evaluate(message), null);
    assert.equal(await page.evaluate(ROWS), sampleRows().filter(r => !r.internal).length);
  }));

  it("text from the document is text, never markup", () => withPanel(undefined, async page => {
    const evil = '<img src=x onerror="window.pwned=1">';
    const doc = {
      topics: [{
        topic: evil,
        dds_topic: "rt/evil",
        writers: [{ guid: "w", node: evil, host: "h" }],
        readers: [{ guid: "r", node: "/r", host: "h" }],
        pairs: [{ writer_guid: "w", reader_guid: "r", transport: evil, confidence: "high", warnings: [evil] }],
        unmatched_reasons: [],
      }],
    };
    await page.evaluate(`ctx.render({ currentFrame: [${JSON.stringify(messageEvent(DOCUMENT_TOPIC, JSON.stringify(doc)))}] })`);
    assert.deepEqual(await page.evaluate(column("tv-topic")), [evil]);
    assert.deepEqual(await page.evaluate(column("tv-transport")), [evil]);
    assert.deepEqual(await page.evaluate(column("tv-warnings")), [evil]);
    assert.equal(await page.evaluate('document.querySelectorAll("img").length'), 0);
    assert.equal(await page.evaluate("window.pwned ?? null"), null);
  }));

  it("the Transport pill: the fill of the web viewer, a dashed outline and a ? when likely", () => withPanel(undefined, async page => {
    const pair = (transport: string, confidence: string) =>
      ({ writer_guid: "w", reader_guid: "r", transport, confidence, warnings: [] });
    const doc = {
      topics: [{
        topic: "/t", dds_topic: "rt/t",
        writers: [{ guid: "w", node: "/w", host: "h" }],
        readers: [{ guid: "r", node: "/r", host: "h" }],
        pairs: [pair("UDPv4", "certain"), pair("SHM", "likely"), pair("FUTURE", "certain"), pair("", "certain")],
        unmatched_reasons: [],
      }],
    };
    await page.evaluate(`ctx.render({ currentFrame: [${JSON.stringify(messageEvent(DOCUMENT_TOPIC, JSON.stringify(doc)))}] })`);
    const pills = `[...document.querySelectorAll(".tv-table tbody td.tv-transport .tv-pill")].map(p => {
      const s = getComputedStyle(p);
      return [p.textContent, p.className, s.backgroundColor, s.color, s.outlineStyle];
    })`;
    const white = "rgb(255, 255, 255)";
    const expected = [
      ["UDPv4", "tv-pill", "rgb(26, 101, 156)", white, "none"],
      ["SHM?", "tv-pill likely", "rgb(29, 122, 29)", white, "dashed"],
      ["FUTURE", "tv-pill", "rgb(95, 102, 109)", white, "none"],
    ];
    for (const scheme of ["light", "dark"]) {
      await page.evaluate(`ctx.render({ colorScheme: ${JSON.stringify(scheme)} })`);
      assert.equal(await page.evaluate('document.querySelector(".tv-root").dataset.colorScheme'), scheme);
      // a pair without a transport has an empty cell, no pill
      assert.deepEqual(await page.evaluate(pills), expected, scheme);
      assert.deepEqual(await page.evaluate(column("tv-transport")), ["UDPv4", "SHM?", "FUTURE", ""], scheme);
      assert.deepEqual(await page.evaluate(column("tv-confidence")), ["certain", "likely", "certain", "certain"], scheme);
    }
  }));

  it("the topic setting: suggestions, a new subscription, the saved state", () => withPanel({ topic: "/other/doc", hideInternal: false }, async page => {
    assert.deepEqual(await page.evaluate("ctx.subscriptions"), [[{ topic: "/other/doc" }]]);
    assert.equal(await page.evaluate("document.querySelector('input.tv-hide-internal').checked"), false);
    const topics = [
      { name: "/other/doc", schemaName: "std_msgs/msg/String", datatype: "std_msgs/msg/String" },
      { name: DOCUMENT_TOPIC, schemaName: "std_msgs/msg/String", datatype: "std_msgs/msg/String" },
      { name: "/tf", schemaName: "tf2_msgs/msg/TFMessage", datatype: "tf2_msgs/msg/TFMessage" },
    ];
    const options = "ctx.settings.nodes.general.fields.topic.options.map(o => o.value)";
    assert.equal(await page.evaluate("ctx.settings.nodes.general.fields.topic.input"), "select");
    // the saved topic is an option before the data source lists it
    assert.deepEqual(await page.evaluate(options), ["/other/doc"]);
    await page.evaluate(`ctx.render({ topics: ${JSON.stringify(topics.slice(1))} })`);
    assert.deepEqual(await page.evaluate(options), ["/other/doc", DOCUMENT_TOPIC]);
    await page.evaluate(`ctx.render({ topics: ${JSON.stringify(topics)} })`);
    assert.deepEqual(await page.evaluate(options), ["/other/doc", DOCUMENT_TOPIC]);
    assert.deepEqual(await page.evaluate("ctx.settings.nodes.general.fields.topic.options.map(o => o.label)"), ["/other/doc", DOCUMENT_TOPIC]);

    // a message on another topic is not this panel's
    await page.evaluate(`ctx.render({ currentFrame: [${JSON.stringify(messageEvent(DOCUMENT_TOPIC, sampleText("sample.json")))}] })`);
    assert.equal(await page.evaluate(message), "No message on /other/doc yet.");

    await page.evaluate(`ctx.settings.actionHandler({ action: "update", payload: { path: ["general", "topic"], input: "select", value: ${JSON.stringify(DOCUMENT_TOPIC)} } })`);
    assert.deepEqual(await page.evaluate("ctx.subscriptions.at(-1)"), [{ topic: DOCUMENT_TOPIC }]);
    assert.deepEqual(await page.evaluate("ctx.saved.at(-1)"), { source: "topic", topic: DOCUMENT_TOPIC, url: DEFAULT_LIVE_URL, hideInternal: false });
    assert.equal(await page.evaluate("ctx.settings.nodes.general.fields.topic.value"), DOCUMENT_TOPIC);
    await page.evaluate(`ctx.render({ currentFrame: [${JSON.stringify(messageEvent(DOCUMENT_TOPIC, sampleText("sample.json")))}] })`);
    assert.equal(await page.evaluate(ROWS), sampleRows().length);

    await page.evaluate('ctx.settings.actionHandler({ action: "update", payload: { path: ["general", "hideInternal"], input: "boolean", value: true } })');
    assert.equal(await page.evaluate(ROWS), sampleRows().filter(r => !r.internal).length);
    assert.equal(await page.evaluate("document.querySelector('input.tv-hide-internal').checked"), true);
  }));

  it("follows the colour scheme and empties the panel on unmount", () => withPanel(undefined, async page => {
    await page.evaluate('ctx.render({ colorScheme: "dark" })');
    assert.equal(await page.evaluate('document.querySelector(".tv-root").dataset.colorScheme'), "dark");
    await page.evaluate('ctx.render({ colorScheme: "light" })');
    assert.equal(await page.evaluate('document.querySelector(".tv-root").dataset.colorScheme'), "light");
    await page.evaluate("ctx.unmount()");
    assert.equal(await page.evaluate("ctx.panelElement.childElementCount"), 0);
  }));

  const setField = (page: CdpPage, field: string, input: string, value: unknown) =>
    page.evaluate(`ctx.settings.actionHandler({ action: "update", payload: { path: ["general", ${JSON.stringify(field)}], input: ${JSON.stringify(input)}, value: ${JSON.stringify(value)} } }), true`);
  // the panel connects 500 ms after the last edit of the URL
  const URL_WAIT_MS = 800;
  const sleep = (ms: number) => new Promise(resolve => setTimeout(resolve, ms));
  const waitForSources = (page: CdpPage, n: number) =>
    cdp.poll(() => page.evaluate(`eventSources.length === ${n}`), `${n} streams`);
  const liveState = 'document.querySelector(".tv-live").dataset.state';
  const liveText = 'document.querySelector(".tv-live").textContent';
  const emit = (index: number, type: string, data?: string, readyState?: number) =>
    `eventSources[${index}].emit(${JSON.stringify(type)}, ${JSON.stringify(data ?? null)} ?? undefined, ${JSON.stringify(readyState ?? null)} ?? undefined)`;

  it("the live source: opens /events, renders its documents and ignores the timeline", () => withPanel(undefined, async page => {
    await setField(page, "source", "select", "live");
    assert.deepEqual(await page.evaluate("ctx.subscriptions.at(-1)"), []);
    assert.deepEqual(await page.evaluate("eventSources.map(es => es.url)"), [`${DEFAULT_LIVE_URL}/events`]);
    assert.deepEqual(await page.evaluate("ctx.saved.at(-1)"), { source: "live", topic: DOCUMENT_TOPIC, url: DEFAULT_LIVE_URL, hideInternal: true });
    assert.equal(await page.evaluate("ctx.settings.nodes.general.fields.source.value"), "live");
    assert.equal(await page.evaluate("ctx.settings.nodes.general.fields.url.value"), DEFAULT_LIVE_URL);
    assert.equal(await page.evaluate("ctx.settings.nodes.general.fields.topic.disabled"), true);
    assert.equal(await page.evaluate('document.querySelector(".tv-live").hidden'), false);
    assert.equal(await page.evaluate(liveState), "connecting");
    assert.equal(await page.evaluate(liveText), `connecting to ${DEFAULT_LIVE_URL}/events`);
    assert.equal(await page.evaluate(message), `No document from ${DEFAULT_LIVE_URL} yet.`);

    await page.evaluate(emit(0, "open"));
    assert.equal(await page.evaluate(liveState), "live");
    await page.evaluate(emit(0, "document", sampleText("sample.json")));
    const shown = sampleRows().filter(r => !r.internal);
    assert.equal(await page.evaluate(ROWS), shown.length);
    assert.deepEqual(await page.evaluate(column("tv-transport")), shown.map(pillText));
    assert.match(String(await page.evaluate('document.querySelector(".tv-summary").textContent')), new RegExp(`^${DEFAULT_LIVE_URL} · ${shown.length} pairs`));

    // Foxglove's timeline: a message on the topic, or a seek, changes nothing
    await page.evaluate(`ctx.render({ didSeek: true, currentFrame: [${JSON.stringify(messageEvent(DOCUMENT_TOPIC, "{}"))}] })`);
    assert.equal(await page.evaluate(ROWS), shown.length);

    // a malformed document is the adapter's error, and the next good one replaces it
    await page.evaluate(emit(0, "document", "{not json"));
    assert.match(String(await page.evaluate(message)), new RegExp(`^Cannot read the document from ${DEFAULT_LIVE_URL}: malformed JSON: `));
    await page.evaluate(emit(0, "document", sampleText("shm_split.json")));
    assert.equal(await page.evaluate(message), null);
    assert.ok(Number(await page.evaluate(ROWS)) > 0);
  }));

  it("the live source: errors show their state, and a stream that gave up is opened again", () => withPanel({ source: "live" }, async page => {
    assert.equal(await page.evaluate("eventSources.length"), 1);
    // nothing listens: Chrome stays CONNECTING and retries by itself
    await page.evaluate(emit(0, "error", undefined, 0));
    assert.equal(await page.evaluate(liveState), "error");
    assert.equal(await page.evaluate(liveText), `not connected to ${DEFAULT_LIVE_URL}/events, retrying. Is transport_viz_web running?`);
    await page.evaluate(emit(0, "open"));
    assert.equal(await page.evaluate(liveState), "live");
    await page.evaluate(emit(0, "error", undefined, 0));
    assert.equal(await page.evaluate(liveText), "connection lost, reconnecting");
    // the browser gave up, as on a refused CORS check: the panel retries
    await page.evaluate(emit(0, "error", undefined, 2));
    assert.equal(await page.evaluate(liveState), "error");
    // the data: page of the test has an opaque origin, so the hint names none
    assert.equal(await page.evaluate(liveText), `cannot read ${DEFAULT_LIVE_URL}/events; retrying in 5 s. Is transport_viz_web running?`);
    assert.equal(await page.evaluate("eventSources[0].closed"), true);
    await cdp.poll(() => page.evaluate("eventSources.length === 2"), "a new stream after the retry interval");
    assert.equal(await page.evaluate(liveState), "connecting");
    await page.evaluate(emit(1, "status", JSON.stringify({ state: "ended", message: "transport_viz exited with code 1" })));
    assert.equal(await page.evaluate(liveState), "ended");
    assert.equal(await page.evaluate(liveText), "the stream ended: transport_viz exited with code 1");
    assert.equal(await page.evaluate("eventSources[1].closed"), true);
  }));

  it("the live source: closed on a switch back, a new URL and unmount", () => withPanel({ source: "live", url: "http://localhost:9000/" }, async page => {
    assert.deepEqual(await page.evaluate("eventSources.map(es => es.url)"), ["http://localhost:9000/events"]);
    await page.evaluate(emit(0, "document", sampleText("sample.json")));
    assert.ok(Number(await page.evaluate(ROWS)) > 0);

    // a URL being typed: nothing happens until the edits stop for a while
    for (const typed of ["https://v", "https://viz.ex", "https://viz.example:8443"]) await setField(page, "url", "string", typed);
    assert.deepEqual(await page.evaluate("eventSources.map(es => [es.url, es.closed])"), [["http://localhost:9000/events", false]]);
    assert.ok(Number(await page.evaluate(ROWS)) > 0);
    await waitForSources(page, 2);
    assert.deepEqual(await page.evaluate("eventSources.map(es => [es.url, es.closed])"),
      [["http://localhost:9000/events", true], ["https://viz.example:8443/events", false]]);
    assert.equal(await page.evaluate(ROWS), 0);
    // the old stream is no longer heard
    await page.evaluate(emit(0, "document", sampleText("sample.json")));
    assert.equal(await page.evaluate(ROWS), 0);
    assert.equal(await page.evaluate(message), "No document from https://viz.example:8443 yet.");

    await setField(page, "source", "select", "topic");
    assert.equal(await page.evaluate("eventSources[1].closed"), true);
    assert.deepEqual(await page.evaluate("ctx.subscriptions.at(-1)"), [{ topic: DOCUMENT_TOPIC }]);
    assert.equal(await page.evaluate("'url' in ctx.settings.nodes.general.fields"), false);
    assert.equal(await page.evaluate('document.querySelector(".tv-live").hidden'), true);
    assert.equal(await page.evaluate(message), `No message on ${DOCUMENT_TOPIC} yet.`);
    // the topic source follows the timeline again
    await page.evaluate(`ctx.render({ currentFrame: [${JSON.stringify(messageEvent(DOCUMENT_TOPIC, sampleText("sample.json")))}] })`);
    assert.ok(Number(await page.evaluate(ROWS)) > 0);

    await setField(page, "source", "select", "live");
    assert.equal(await page.evaluate("eventSources.length"), 3);
    assert.equal(await page.evaluate("eventSources[2].closed"), false);
    // a URL edit still pending is dropped by a switch of the source, which applies at once
    await setField(page, "url", "string", "http://localhost:9100");
    await setField(page, "source", "select", "topic");
    assert.equal(await page.evaluate("eventSources[2].closed"), true);
    await setField(page, "source", "select", "live");
    assert.deepEqual(await page.evaluate("eventSources.map(es => es.url).slice(3)"), ["http://localhost:9100/events"]);
    await sleep(URL_WAIT_MS);
    assert.equal(await page.evaluate("eventSources.length"), 4);

    // and by unmount
    await setField(page, "url", "string", "http://localhost:9200");
    await page.evaluate("ctx.unmount()");
    assert.equal(await page.evaluate("eventSources[3].closed"), true);
    await sleep(URL_WAIT_MS);
    assert.equal(await page.evaluate("eventSources.length"), 4);
  }));

  it("the live source refuses a URL that is not http or https", () => withPanel({ source: "live", url: "file:///etc/passwd" }, async page => {
    assert.equal(await page.evaluate("eventSources.length"), 0);
    assert.equal(await page.evaluate(liveState), "error");
    assert.match(String(await page.evaluate(message)), /^Cannot use the server URL: not an http or https URL/);
    assert.match(String(await page.evaluate("ctx.settings.nodes.general.fields.url.error")), /^not an http or https URL/);

    for (const bad of ["javascript:alert(1)", "ws://localhost:8765", "localhost:8765"]) {
      await setField(page, "url", "string", bad);
      await cdp.poll(() => page.evaluate(`(${message} ?? "").includes(${JSON.stringify(JSON.stringify(bad))})`), `the error of ${bad}`);
      assert.equal(await page.evaluate("eventSources.length"), 0, bad);
      assert.equal(await page.evaluate(liveState), "error", bad);
    }
    await setField(page, "url", "string", "http://localhost:8765");
    await waitForSources(page, 1);
    assert.deepEqual(await page.evaluate("eventSources.map(es => es.url)"), ["http://localhost:8765/events"]);
    assert.equal(await page.evaluate("ctx.settings.nodes.general.fields.url.error ?? null"), null);
    assert.equal(await page.evaluate(liveState), "connecting");
  }));
});

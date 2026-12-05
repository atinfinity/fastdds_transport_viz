// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// The panel of dist/extension.js in headless Chrome with a fake PanelExtensionContext
// (test/panel_page.ts). Skipped without a browser unless FTV_REQUIRE_BROWSER is set, and
// without dist/extension.js unless FOXGLOVE_REQUIRE_BUNDLE is set (CI sets both).

import assert from "node:assert/strict";
import { existsSync } from "node:fs";
import { after, before, describe, it } from "node:test";

import { adaptDocumentMessage, DOCUMENT_TOPIC, type PairRow } from "../src/adapter.ts";
import { bundle, cdp, type CdpBrowser, type CdpPage, messageEvent, openPanel, sampleText } from "./panel_page.ts";

const skip = cdp.browserSkip() ||
  (!process.env.FOXGLOVE_REQUIRE_BUNDLE && !existsSync(bundle) ? "no dist/extension.js" : "");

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
  }));

  it("shows the pairs of the sample, internal topics hidden until the toggle", () => withPanel(undefined, async page => {
    const rows = sampleRows();
    const shown = rows.filter(r => !r.internal);
    assert.ok(shown.length > 0 && shown.length < rows.length, "the sample has internal and other pairs");
    const event = messageEvent(DOCUMENT_TOPIC, sampleText("sample.json"));
    assert.equal(await page.evaluate(`ctx.render({ currentFrame: [${JSON.stringify(event)}] })`), 1);

    assert.equal(await page.evaluate(ROWS), shown.length);
    assert.deepEqual(await page.evaluate(column("tv-transport")), shown.map(r => r.transport));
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
    assert.deepEqual(await page.evaluate(column("tv-transport")), rows.map(r => r.transport));
    assert.deepEqual(await page.evaluate("ctx.saved.at(-1)"), { topic: DOCUMENT_TOPIC, hideInternal: false });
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
    assert.deepEqual(await page.evaluate("ctx.saved.at(-1)"), { topic: DOCUMENT_TOPIC, hideInternal: false });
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
});

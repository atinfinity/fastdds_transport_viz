// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// The built panel in headless Chrome with a fake PanelExtensionContext, for test/panel.test.ts
// and for a screenshot. Chrome is driven by web/test/cdp.js (no dependency); the page loads
// dist/extension.js as Foxglove does, a CommonJS module, and keeps the context as `ctx`.

import { readFileSync } from "node:fs";
import { createRequire } from "node:module";

export interface CdpPage {
  send(method: string, params?: Record<string, unknown>): Promise<Record<string, unknown>>;
  evaluate(expression: string): Promise<unknown>;
  checkErrors(): void;
  close(): Promise<void>;
}

export interface CdpBrowser {
  open(url?: string): Promise<CdpPage>;
  close(): Promise<void>;
}

interface Cdp {
  browserSkip(): string;
  launch(): Promise<CdpBrowser>;
  poll<T>(predicate: () => Promise<T>, message: string): Promise<T>;
}

export const cdp = createRequire(import.meta.url)("../../web/test/cdp.js") as Cdp;

export const bundle = new URL("../dist/extension.js", import.meta.url);

export const sampleText = (name: string): string =>
  readFileSync(new URL(`../../web/sample/${name}`, import.meta.url), "utf8");

/** A std_msgs/String message event on `topic`, as Foxglove hands it to onRender. */
export const messageEvent = (topic: string, data: unknown) => ({
  topic,
  schemaName: "std_msgs/msg/String",
  receiveTime: { sec: 0, nsec: 0 },
  sizeInBytes: 0,
  message: { data },
});

/**
 * Open a tab of `browser` that runs the panel with `initialState`. In the page, `ctx` is the
 * fake context: it records `subscriptions`, `watched`, `saved` and `settings` (the latest
 * settings tree), and `ctx.render(renderState)` resolves with the number of `done()` calls.
 * `EventSource` is a fake: `eventSources` lists the streams the panel opened.
 */
export async function openPanel(browser: CdpBrowser, initialState?: unknown, width = 1100): Promise<CdpPage> {
  const page = await browser.open();
  // a standards-mode page, as Foxglove's: about:blank is in quirks mode, where a table
  // inherits neither the font nor the colour
  await page.send("Page.navigate", { url: "data:text/html,<!doctype html><meta charset=utf-8><title>panel</title>" });
  await cdp.poll(() => page.evaluate('document.compatMode === "CSS1Compat" && document.readyState === "complete"'), "a standards-mode page");
  await page.send("Emulation.setDeviceMetricsOverride", { width, height: 700, deviceScaleFactor: 1, mobile: false });
  const source = readFileSync(bundle, "utf8");
  await page.evaluate(`(() => {
    document.body.style.margin = "0";
    // an EventSource that connects nowhere: \`eventSources\` are the ones the panel opened, and
    // a test fires their events with emit(type, data)
    window.eventSources = [];
    window.EventSource = class FakeEventSource {
      constructor(url) { this.url = url; this.readyState = 0; this.closed = false; this.listeners = {}; eventSources.push(this); }
      addEventListener(type, fn) { (this.listeners[type] ??= []).push(fn); }
      close() { this.readyState = 2; this.closed = true; }
      emit(type, data, readyState) {
        if (readyState !== undefined) this.readyState = readyState;
        else if (type === "open") this.readyState = 1;
        for (const fn of this.listeners[type] ?? []) fn(data === undefined ? {} : { data });
        return true;
      }
    };
    const module = { exports: {} };
    new Function("module", "exports", "require", ${JSON.stringify(source)})(module, module.exports, name => {
      throw new Error("the bundle requires " + name);
    });
    const panels = [];
    module.exports.activate({ registerPanel: panel => panels.push(panel) });
    const panelElement = document.createElement("div");
    panelElement.style.cssText = "width: 100%; height: 100vh";
    document.body.append(panelElement);
    const ctx = {
      panelElement,
      initialState: ${JSON.stringify(initialState ?? null)} ?? undefined,
      subscriptions: [], watched: [], saved: [], settings: undefined, dones: 0,
      saveState(state) { this.saved.push(state); },
      watch(field) { this.watched.push(field); },
      subscribe(subscriptions) { this.subscriptions.push(subscriptions); },
      unsubscribeAll() { this.subscriptions.push([]); },
      subscribeAppSettings() {},
      advertise() {}, unadvertise() {}, publish() {},
      setParameter() {}, setVariable() {}, setSharedPanelState() {}, setPreviewTime() {},
      seekPlayback() {}, setDefaultPanelTitle() {},
      updatePanelSettingsEditor(settings) { this.settings = settings; },
      render(renderState) {
        return new Promise(resolve => this.onRender(renderState, () => { this.dones += 1; resolve(this.dones); }));
      },
    };
    ctx.unmount = panels[0].initPanel(ctx);
    window.ctx = ctx;
    return true;
  })()`);
  return page;
}

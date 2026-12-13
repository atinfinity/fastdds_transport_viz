// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// Unit tests of src/live.ts, the live /events source, with a fake EventSource and fake timers
// (run: npm test).

import assert from "node:assert/strict";
import { describe, it } from "node:test";

import { DEFAULT_LIVE_URL, eventsUrl, type LiveState, openLiveSource, RETRY_MS, serverOf } from "../src/live.ts";

type Listener = (event: { data?: unknown }) => void;

/** An EventSource that connects nowhere: a test fires its events. */
class FakeEventSource {
  static instances: FakeEventSource[] = [];
  readyState = 0;
  closed = false;
  readonly listeners = new Map<string, Listener[]>();
  readonly url: string;
  constructor(url: string) {
    this.url = url;
    FakeEventSource.instances.push(this);
  }
  addEventListener(type: string, listener: Listener): void {
    this.listeners.set(type, [...(this.listeners.get(type) ?? []), listener]);
  }
  close(): void {
    this.readyState = 2;
    this.closed = true;
  }
  emit(type: string, data?: string): void {
    if (type === "open") this.readyState = 1;
    for (const listener of this.listeners.get(type) ?? []) listener(data === undefined ? {} : { data });
  }
}

function harness(url = "http://localhost:8765/events") {
  FakeEventSource.instances = [];
  const documents: string[] = [];
  const states: LiveState[] = [];
  const timers = new Map<number, { fn: () => void; ms: number }>();
  let next = 0;
  const close = openLiveSource(url, {
    EventSource: FakeEventSource,
    onDocument: data => documents.push(data),
    onState: state => states.push(state),
    setTimeout: (fn, ms) => {
      timers.set(++next, { fn, ms });
      return next;
    },
    clearTimeout: handle => timers.delete(handle as number),
  });
  const runTimers = (): void => {
    const pending = [...timers.values()];
    timers.clear();
    for (const t of pending) t.fn();
  };
  return { close, documents, states, timers, runTimers, sources: FakeEventSource.instances };
}

describe("serverOf", () => {
  it("is the server of a stream, or of one host of a merge server", () => {
    assert.equal(serverOf("http://merge:8765/events"), "http://merge:8765");
    assert.equal(serverOf("http://merge:8765/hosts/pc/events"), "http://merge:8765");
    assert.equal(serverOf("http://merge:8765/merged/events"), "http://merge:8765");
    assert.equal(serverOf("http://host/viz/merged/events"), "http://host/viz");
  });
});

describe("eventsUrl", () => {
  it("the /events of a server URL", () => {
    assert.deepEqual(eventsUrl(DEFAULT_LIVE_URL), { ok: true, url: "http://localhost:8765/events" });
    assert.deepEqual(eventsUrl(" http://localhost:8765/ "), { ok: true, url: "http://localhost:8765/events" });
    assert.deepEqual(eventsUrl("https://viz.example:9000"), { ok: true, url: "https://viz.example:9000/events" });
    assert.deepEqual(eventsUrl("HTTP://LOCALHOST:80/"), { ok: true, url: "http://localhost/events" });
    assert.deepEqual(eventsUrl("http://localhost:8765/viz/"), { ok: true, url: "http://localhost:8765/viz/events" });
    assert.deepEqual(eventsUrl("http://[::1]:8765"), { ok: true, url: "http://[::1]:8765/events" });
  });

  it("refuses anything but an http or https server", () => {
    for (const bad of ["", "localhost:8765", "not a url", "ftp://localhost/", "file:///tmp/x", "javascript:alert(1)",
      "ws://localhost:8765", "data:text/plain,x"]) {
      const result = eventsUrl(bad);
      assert.equal(result.ok, false, bad);
    }
    assert.match((eventsUrl("ftp://localhost/") as { error: string }).error, /^not an http or https URL/);
    assert.match((eventsUrl("nope") as { error: string }).error, /^not a URL/);
    assert.match((eventsUrl("http://user:pw@localhost:8765") as { error: string }).error, /user name or password/);
    assert.match((eventsUrl("http://localhost:8765/?x=1") as { error: string }).error, /query or a fragment/);
    assert.match((eventsUrl("http://localhost:8765/#top") as { error: string }).error, /query or a fragment/);
  });
});

describe("openLiveSource", () => {
  it("connects, goes live and passes every document on", () => {
    const h = harness();
    assert.equal(h.sources.length, 1);
    assert.equal(h.sources[0]!.url, "http://localhost:8765/events");
    assert.deepEqual(h.states, [{ state: "connecting" }]);
    h.sources[0]!.emit("open");
    assert.deepEqual(h.states.at(-1), { state: "live" });
    h.sources[0]!.emit("document", '{"topics":[]}');
    h.sources[0]!.emit("document", '{"topics":[1]}');
    h.sources[0]!.emit("message", '{"not":"a document event"}');
    assert.deepEqual(h.documents, ['{"topics":[]}', '{"topics":[1]}']);
    h.close();
    assert.equal(h.sources[0]!.closed, true);
  });

  it("an error the browser retries, then one it gave up on: the panel retries", () => {
    const h = harness();
    const first = h.sources[0]!;
    // nothing listens: Chrome stays CONNECTING and retries by itself
    first.readyState = 0;
    first.emit("error");
    assert.deepEqual(h.states.at(-1), { state: "error", retrying: false, wasOpen: false });
    assert.equal(first.closed, false);
    assert.equal(h.timers.size, 0);
    // open, then lost
    first.emit("open");
    first.readyState = 0;
    first.emit("error");
    assert.deepEqual(h.states.at(-1), { state: "error", retrying: false, wasOpen: true });

    first.readyState = 2;
    first.emit("error");
    assert.deepEqual(h.states.at(-1), { state: "error", retrying: true, wasOpen: true });
    assert.equal(first.closed, true);
    assert.deepEqual([...h.timers.values()].map(t => t.ms), [RETRY_MS]);

    h.runTimers();
    assert.equal(h.sources.length, 2);
    assert.deepEqual(h.states.at(-1), { state: "connecting" });
    // a new stream that never opens has not "lost" its connection
    h.sources[1]!.readyState = 2;
    h.sources[1]!.emit("error");
    assert.deepEqual(h.states.at(-1), { state: "error", retrying: true, wasOpen: false });
    h.runTimers();
    assert.equal(h.sources.length, 3);
    // the old streams are no longer heard
    first.emit("document", "{}");
    h.sources[1]!.emit("document", "{}");
    assert.deepEqual(h.documents, []);
    h.sources[2]!.emit("document", "{}");
    assert.deepEqual(h.documents, ["{}"]);
    h.close();
    assert.equal(h.sources[2]!.closed, true);
  });

  it("closing cancels a pending retry", () => {
    const h = harness();
    h.sources[0]!.readyState = 2;
    h.sources[0]!.emit("error");
    assert.equal(h.timers.size, 1);
    h.close();
    assert.equal(h.timers.size, 0);
    assert.equal(h.sources.length, 1);
  });

  it("the server's ended status closes the stream for good", () => {
    const h = harness();
    h.sources[0]!.emit("status", JSON.stringify({ state: "ended", message: "transport_viz exited with 1" }));
    assert.deepEqual(h.states.at(-1), { state: "ended", message: "transport_viz exited with 1" });
    assert.equal(h.sources[0]!.closed, true);
    h.sources[0]!.emit("error");
    assert.deepEqual(h.states.at(-1), { state: "ended", message: "transport_viz exited with 1" });
    assert.equal(h.timers.size, 0);
    // a malformed status changes nothing
    const g = harness();
    g.sources[0]!.emit("status", "{not json");
    assert.deepEqual(g.states, [{ state: "connecting" }]);
    g.close();
  });
});

describe("eventsUrl of a host of a merge server", () => {
  it("opens /hosts/<id>/events with or without the last slash", () => {
    for (const input of ["http://merge:8765/hosts/pc/", "http://merge:8765/hosts/pc"]) {
      assert.deepEqual(eventsUrl(input), { ok: true, url: "http://merge:8765/hosts/pc/events" });
    }
  });
});

describe("host streams of a merge server", () => {
  for (const status of ["stale", "unreachable", "something_new"]) {
    it(`shows a ${status} status as a warning, and the next document clears it`, () => {
      const h = harness("http://m:8765/hosts/a/events");
      const es = h.sources[0]!;
      es.emit("open");
      es.emit("document", "{}");
      es.emit("status", JSON.stringify({ state: status, message: "host is down" }));
      assert.deepEqual(h.states.at(-1), { state: "warning", message: "host is down", status });
      assert.equal(es.closed, false);
      assert.equal(h.sources.length, 1);
      es.emit("document", "{}");
      assert.deepEqual(h.states.at(-1), { state: "live" });
      assert.equal(h.documents.length, 2);
    });
  }

  it("keeps retrying a 404 of a /hosts/ URL, and says why", () => {
    const h = harness("http://m:8765/hosts/a/events");
    // the browser gave up after a 404: readyState CLOSED
    h.sources[0]!.readyState = 2;
    h.sources[0]!.emit("error");
    assert.deepEqual(h.states.at(-1), { state: "error", retrying: true, wasOpen: false, host: true });
    h.runTimers();
    assert.equal(h.sources.length, 2);
    h.sources[1]!.emit("document", "{}");
    assert.deepEqual(h.states.at(-1), { state: "live" });
  });
});

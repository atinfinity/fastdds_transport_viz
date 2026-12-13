// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The live source of the panel (#313): the `/events` stream of `transport_viz_web`, read with
// an EventSource. The server sends a whole document in every "document" event (and the latest
// one on connect), so the panel needs no /latest.json polling and no diffs. No DOM, no
// Foxglove API: the EventSource and the timers come in, so a test hands in fakes.

/** The server `transport_viz_web` listens on by default. */
export const DEFAULT_LIVE_URL = "http://localhost:8765";

/** How long the panel waits before it opens a stream the browser gave up on again. */
export const RETRY_MS = 5000;

/**
 * The `/events` URL of a server URL as the setting holds it (`http://HOST[:PORT][/PATH]`), or
 * why it is not one: http or https only, no user name or password, no query or fragment.
 */
export function eventsUrl(input: string): { ok: true; url: string } | { ok: false; error: string } {
  const text = input.trim();
  let url: URL;
  try {
    url = new URL(text);
  } catch {
    return { ok: false, error: `not a URL: ${JSON.stringify(text)}` };
  }
  if (url.protocol !== "http:" && url.protocol !== "https:") {
    return { ok: false, error: `not an http or https URL: ${JSON.stringify(text)}` };
  }
  if (url.username !== "" || url.password !== "") {
    return { ok: false, error: "the URL has a user name or password" };
  }
  if (url.search !== "" || url.hash !== "") {
    return { ok: false, error: "the URL has a query or a fragment: give the server only, e.g. http://localhost:8765" };
  }
  // a server behind a path prefix keeps it: http://host/viz -> http://host/viz/events
  const path = url.pathname.replace(/\/+$/, "");
  return { ok: true, url: `${url.origin}${path}/events` };
}

export type LiveState =
  | { state: "connecting" }
  | { state: "live" }
  /**
   * `retrying`: the browser gave up (as on a refused CORS check) and the panel opens the stream
   * again in RETRY_MS; otherwise the browser reconnects by itself, as it does while nothing
   * listens. `wasOpen`: the stream was open before, so the connection was lost rather than
   * never made.
   */
  | { state: "error"; retrying: boolean; wasOpen: boolean; host?: boolean }
  /**
   * A "status" event of the merge server that is not the end (stale, unreachable, or a state
   * not known): the stream stays open and the last document stays, but is not current. The
   * next document ("live") clears it.
   */
  | { state: "warning"; message: string; status: string }
  /**
   * The server's "status" event: transport_viz exited, with the server's message. The stream
   * is closed and not opened again: the server stops too.
   */
  | { state: "ended"; message: string };

/** The part of the EventSource API the live source uses. */
export interface EventSourceLike {
  readonly readyState: number;
  addEventListener(type: string, listener: (event: { data?: unknown }) => void): void;
  close(): void;
}

export interface LiveOptions {
  EventSource: new (url: string) => EventSourceLike;
  /** The text of every "document" event: one whole `--watch --json` document. */
  onDocument(data: string): void;
  onState(state: LiveState): void;
  setTimeout?: (fn: () => void, ms: number) => unknown;
  clearTimeout?: (handle: unknown) => void;
}

const CLOSED = 2;

/**
 * The server of the stream at `url` (from eventsUrl): without `/events`, `/merged/events` or
 * `/hosts/<id>/events`.
 */
export function serverOf(url: string): string {
  const at = url.indexOf("/hosts/");
  return at >= 0 ? url.slice(0, at) : url.replace(/(\/merged)?\/events$/, "");
}

/**
 * Open the stream at `url` (from eventsUrl). Returns the function that closes it, and any
 * pending retry, for good.
 */
export function openLiveSource(url: string, options: LiveOptions): () => void {
  const setTimer = options.setTimeout ?? ((fn: () => void, ms: number) => globalThis.setTimeout(fn, ms));
  const clearTimer = options.clearTimeout ?? ((handle: unknown) => globalThis.clearTimeout(handle as number));
  let source: EventSourceLike | undefined;
  let retry: unknown;
  let closed = false;
  // a merge server answers 404 for /hosts/<id>/ until its first poll of that host
  const hostUrl = /\/hosts\/[^/]+\//.test(url);

  const open = (): void => {
    retry = undefined;
    options.onState({ state: "connecting" });
    const es = new options.EventSource(url);
    source = es;
    let wasOpen = false;
    es.addEventListener("open", () => {
      if (source !== es) return;
      wasOpen = true;
      options.onState({ state: "live" });
    });
    es.addEventListener("document", event => {
      if (source !== es || typeof event.data !== "string") return;
      wasOpen = true;
      options.onState({ state: "live" });
      options.onDocument(event.data);
    });
    es.addEventListener("status", event => {
      if (source !== es || typeof event.data !== "string") return;
      let message = "";
      try {
        const status = JSON.parse(event.data) as { state?: unknown; message?: unknown };
        message = typeof status.message === "string" ? status.message : "";
        if (status.state !== "ended") {
          const name = typeof status.state === "string" ? status.state : "unknown";
          options.onState({ state: "warning", message: message !== "" ? message : name, status: name });
          return;
        }
      } catch {
        return;
      }
      es.close();
      source = undefined;
      options.onState({ state: "ended", message });
    });
    es.addEventListener("error", () => {
      if (source !== es) return;
      // CONNECTING: the browser reconnects by itself (after 1 s once the server asked for it),
      // as Chrome does while nothing listens. CLOSED: it gave up, as it does on a refused CORS
      // check; the panel opens a new stream after a while.
      if (es.readyState === CLOSED) {
        es.close();
        source = undefined;
        retry = setTimer(() => {
          if (!closed) open();
        }, RETRY_MS);
        options.onState({ state: "error", retrying: true, wasOpen, ...(hostUrl ? { host: true } : {}) });
      } else {
        options.onState({ state: "error", retrying: false, wasOpen });
      }
    });
  };

  open();
  return () => {
    closed = true;
    if (retry !== undefined) clearTimer(retry);
    retry = undefined;
    source?.close();
    source = undefined;
  };
}

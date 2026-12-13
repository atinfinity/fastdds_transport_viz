// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The Transport Viz panel (#313): the pair table of the latest document on a topic, or of the
// live /events stream of transport_viz_web, in plain DOM. Every value of a document goes in
// through textContent or an attribute, never as HTML.

import type {
  Immutable,
  MessageEvent,
  PanelExtensionContext,
  RenderState,
  SettingsTreeAction,
  Topic,
} from "@foxglove/extension";

import { adaptDocumentMessage, DOCUMENT_TOPIC, type AdaptResult, type PairRow } from "./adapter";
import { transportFill } from "./colors";
import { DEFAULT_LIVE_URL, eventsUrl, type LiveState, openLiveSource, RETRY_MS, serverOf } from "./live";

/** How long the panel waits after an edit of the server URL before it connects. */
const URL_DEBOUNCE_MS = 500;

/** Where the documents come from: a topic of the data source, or a transport_viz_web server. */
type Source = "topic" | "live";

/** What the panel keeps in its layout (context.saveState). */
interface PanelState {
  source: Source;
  topic: string;
  /** The server of the live source, e.g. http://localhost:8765. */
  url: string;
  hideInternal: boolean;
}

function initialState(saved: unknown): PanelState {
  const s = (typeof saved === "object" && saved != null ? saved : {}) as Partial<Record<keyof PanelState, unknown>>;
  return {
    source: s.source === "live" ? "live" : "topic",
    topic: typeof s.topic === "string" && s.topic !== "" ? s.topic : DOCUMENT_TOPIC,
    url: typeof s.url === "string" && s.url !== "" ? s.url : DEFAULT_LIVE_URL,
    hideInternal: typeof s.hideInternal === "boolean" ? s.hideInternal : true,
  };
}

/**
 * The origin this page sends in its `Origin` header, the one `--allow-origin` has to list;
 * undefined when it has none a server could allow (an opaque origin is "null").
 */
function pageOrigin(): string | undefined {
  const origin = (globalThis as { location?: { origin?: unknown } }).location?.origin;
  return typeof origin === "string" && origin !== "" && origin !== "null" ? origin : undefined;
}

/** The text of the live state in the bar. */
function liveStateText(live: LiveState, events: string): string {
  switch (live.state) {
    case "connecting":
      return `connecting to ${events}`;
    case "live":
      return "live";
    case "error": {
      if (!live.retrying) {
        return live.wasOpen ? "connection lost, reconnecting" : `not connected to ${events}, retrying. Is transport_viz_web running?`;
      }
      if (live.host) {
        return `cannot read ${events}; retrying in ${RETRY_MS / 1000} s. The merge server may not have polled that host yet (HTTP 404)`;
      }
      const origin = pageOrigin();
      return `cannot read ${events}; retrying in ${RETRY_MS / 1000} s. Is transport_viz_web running` +
        (origin != undefined ? `, with --allow-origin ${origin}?` : "?");
    }
    case "warning":
      return `${live.message} (${live.status}; the document shown is not current)`;
    case "ended":
      return `the stream ended${live.message !== "" ? `: ${live.message}` : ""}`;
  }
}

// Colours by theme; the level colours follow web/style.css, lightened for a dark background.
// The transport pill fills come from src/colors.ts (the same in both themes, white text).
const STYLE = `
.tv-root { --fg: #1f2328; --muted: #656d76; --line: #d0d7de; --head: #f6f8fa;
  --ok: #1a7f37; --likely: #1f2328; --warning: #9a6700; --error: #cf222e; --on-pill: #fff;
  font: 12px/1.4 system-ui, -apple-system, "Segoe UI", sans-serif; color: var(--fg);
  height: 100%; overflow: auto; box-sizing: border-box; padding: 6px 8px; }
.tv-root[data-color-scheme="dark"] { --fg: #e6edf3; --muted: #8d96a0; --line: #3d444d; --head: #262c36;
  --ok: #3fb950; --likely: #e6edf3; --warning: #d29922; --error: #f85149; }
.tv-bar { display: flex; flex-wrap: wrap; gap: 4px 16px; align-items: center; margin-bottom: 6px; }
.tv-bar .tv-summary { color: var(--muted); }
.tv-live { font-weight: 600; }
.tv-live[hidden] { display: none; }
.tv-live[data-state="connecting"] { color: var(--muted); }
.tv-live[data-state="live"] { color: var(--ok); }
.tv-live[data-state="error"], .tv-live[data-state="warning"], .tv-live[data-state="ended"] { color: var(--error); }
.tv-bar label { display: inline-flex; gap: 4px; align-items: center; cursor: pointer; }
.tv-message { color: var(--muted); padding: 1em 0; }
.tv-message.tv-error { color: var(--error); }
.tv-table { border-collapse: collapse; width: 100%; font: inherit; color: inherit; }
.tv-table th, .tv-table td { text-align: left; vertical-align: top; padding: 3px 6px;
  border-bottom: 1px solid var(--line); }
.tv-table th { position: sticky; top: 0; background: var(--head); font-weight: 600; white-space: nowrap; }
.tv-table td.tv-transport, .tv-table td.tv-warnings { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; }
.tv-table td.tv-transport { white-space: nowrap; }
.tv-pill { display: inline-block; padding: 0 6px; border-radius: 10px; font-size: 11px; color: var(--on-pill); }
.tv-pill.likely { outline: 1px dashed var(--fg); outline-offset: 1px; }
.tv-level { font-weight: 600; }
.tv-level.ok { color: var(--ok); }
.tv-level.likely { color: var(--likely); }
.tv-level.warning { color: var(--warning); }
.tv-level.error { color: var(--error); }
`;

const COLUMNS = ["Topic", "Writer → reader", "Transport", "Confidence", "Measured", "Verdict", "Warnings"];

function el<K extends keyof HTMLElementTagNameMap>(tag: K, className?: string, text?: string): HTMLElementTagNameMap[K] {
  const node = document.createElement(tag);
  if (className != undefined) node.className = className;
  if (text != undefined) node.textContent = text;
  return node;
}

function rowElement(row: PairRow): HTMLTableRowElement {
  const tr = el("tr");
  tr.dataset.level = row.level;
  if (row.internal) tr.dataset.internal = "true";
  const cell = (className: string, text: string, title?: string): HTMLTableCellElement => {
    const td = el("td", className, text);
    if (title != undefined && title !== "") td.title = title;
    tr.append(td);
    return td;
  };
  cell("tv-topic", row.topic);
  cell("tv-endpoints", `${row.writerNode} → ${row.readerNode}`,
    [row.writerHost, row.readerHost].some(h => h !== "") ? `${row.writerHost || "?"} → ${row.readerHost || "?"}` : undefined);
  const transport = cell("tv-transport", "");
  if (row.transport !== "") {
    const likely = row.confidence === "likely";
    const pill = el("span", likely ? "tv-pill likely" : "tv-pill", likely ? `${row.transport}?` : row.transport);
    pill.style.background = transportFill(row.transport);
    transport.append(pill);
  }
  cell("tv-confidence", row.confidence);
  cell("tv-measured", row.measured);
  const verdict = cell("tv-verdict", "");
  verdict.append(el("span", `tv-level ${row.level}`, row.verdict));
  cell("tv-warnings", row.warnings.join(", "), row.findings.map(f => `${f.severity}: ${f.sentence}`).join("\n"));
  return tr;
}

/** Topics a std_msgs/String document can come on, for the topic setting's suggestions. */
function stringTopics(topics: readonly Immutable<Topic>[] | undefined): string[] {
  return (topics ?? [])
    .filter(t => /(^|\/)String$/.test(t.schemaName))
    .map(t => t.name)
    .sort();
}

export function initTransportPanel(context: PanelExtensionContext): () => void {
  const state = initialState(context.initialState);
  let result: AdaptResult | undefined;
  // the `data` string `result` was read from: a document published again unchanged is not redrawn
  let resultData: unknown;
  let topics: string[] = [];
  let colorScheme: "dark" | "light" = "light";
  // the live source: its state, its /events URL, why its URL cannot be used, its closer
  let live: LiveState | undefined;
  let liveEvents = "";
  let urlError: string | undefined;
  let closeLive: (() => void) | undefined;
  // a URL edit waiting URL_DEBOUNCE_MS for the next one
  let urlTimer: ReturnType<typeof setTimeout> | undefined;
  const cancelUrlTimer = (): void => {
    if (urlTimer !== undefined) clearTimeout(urlTimer);
    urlTimer = undefined;
  };

  const root = el("div", "tv-root");
  const style = el("style");
  style.textContent = STYLE;
  const bar = el("div", "tv-bar");
  const summary = el("span", "tv-summary");
  const liveLabel = el("span", "tv-live");
  const toggleLabel = el("label");
  const toggle = el("input");
  toggle.type = "checkbox";
  toggle.className = "tv-hide-internal";
  toggleLabel.append(toggle, document.createTextNode("Hide internal topics"));
  bar.append(summary, liveLabel, toggleLabel);
  const body = el("div", "tv-body");
  root.append(style, bar, body);
  context.panelElement.replaceChildren(root);

  const save = (): void => {
    context.saveState({ ...state });
  };

  const setResult = (next: AdaptResult | undefined, data?: unknown): void => {
    result = next;
    resultData = data;
  };

  // The live state in the bar; hidden for the topic source.
  const drawLive = (): void => {
    liveLabel.hidden = state.source !== "live";
    if (state.source !== "live") return;
    if (urlError != undefined) {
      liveLabel.dataset.state = "error";
      liveLabel.textContent = "bad server URL";
    } else if (live != undefined) {
      liveLabel.dataset.state = live.state;
      liveLabel.textContent = liveStateText(live, liveEvents);
    }
  };

  // Rebuilds the body: only when the result or the state changed, never on a plain render
  // tick, which would reset a text selection or a tooltip during playback.
  const draw = (): void => {
    root.dataset.colorScheme = colorScheme;
    toggle.checked = state.hideInternal;
    drawLive();
    const isLive = state.source === "live";
    const name = isLive ? state.url : state.topic;
    if (isLive && urlError != undefined) {
      summary.textContent = name;
      body.replaceChildren(el("div", "tv-message tv-error", `Cannot use the server URL: ${urlError}`));
      return;
    }
    if (result == undefined) {
      summary.textContent = name;
      body.replaceChildren(el("div", "tv-message tv-empty",
        isLive ? `No document from ${name} yet.` : `No message on ${name} yet.`));
      return;
    }
    if (!result.ok) {
      summary.textContent = name;
      body.replaceChildren(el("div", "tv-message tv-error",
        `${isLive ? `Cannot read the document from ${name}` : `Cannot read the message on ${name}`}: ${result.error}`));
      return;
    }
    const rows = state.hideInternal ? result.rows.filter(r => !r.internal) : result.rows;
    const hidden = result.rows.length - rows.length;
    summary.textContent = [
      name,
      `${rows.length} pair${rows.length === 1 ? "" : "s"}` + (hidden > 0 ? ` (${hidden} internal hidden)` : ""),
      result.observedAt,
    ].filter(s => s != undefined && s !== "").join(" · ");
    if (rows.length === 0) {
      body.replaceChildren(el("div", "tv-message tv-empty", "The document has no pairs to show."));
      return;
    }
    const table = el("table", "tv-table");
    const headRow = el("tr");
    for (const name of COLUMNS) headRow.append(el("th", undefined, name));
    table.append(el("thead"), el("tbody"));
    table.tHead!.append(headRow);
    table.tBodies[0]!.append(...rows.map(rowElement));
    body.replaceChildren(table);
  };

  // Starts the source of the state, after stopping the one before: the topic's subscription,
  // or the live stream, which ignores Foxglove's timeline.
  const startSource = (): void => {
    closeLive?.();
    closeLive = undefined;
    live = undefined;
    urlError = undefined;
    setResult(undefined);
    if (state.source === "topic") {
      context.subscribe([{ topic: state.topic }]);
      return;
    }
    context.unsubscribeAll();
    const target = eventsUrl(state.url);
    if (!target.ok) {
      urlError = target.error;
      return;
    }
    const EventSourceImpl = (globalThis as { EventSource?: typeof EventSource }).EventSource;
    if (EventSourceImpl == undefined) {
      urlError = "this app has no EventSource";
      return;
    }
    liveEvents = target.url;
    closeLive = openLiveSource(target.url, {
      EventSource: EventSourceImpl,
      onDocument: data => {
        // the same document again (a reconnect sends the latest on connect) is not redrawn
        if (result != undefined && data === resultData) return;
        setResult(adaptDocumentMessage({ data }, serverOf(target.url)), data);
        draw();
      },
      onState: next => {
        live = next;
        drawLive();
      },
    });
  };

  const updateSettings = (): void => {
    context.updatePanelSettingsEditor({
      nodes: {
        general: {
          label: "General",
          fields: {
            source: {
              label: "Source",
              input: "select",
              value: state.source,
              options: [
                { label: "Topic", value: "topic" },
                { label: "Live (transport_viz_web)", value: "live" },
              ],
              help: "A topic of the data source, on Foxglove's timeline; or the live /events stream of transport_viz_web",
            },
            ...(state.source === "live" ? {
              url: {
                label: "Server URL",
                input: "string",
                value: state.url,
                placeholder: DEFAULT_LIVE_URL,
                help: "The transport_viz_web server, started with --allow-origin and the origin of this app",
                ...(urlError != undefined ? { error: urlError } : {}),
              },
            } : {}),
            topic: {
              label: "Topic",
              input: "select",
              value: state.topic,
              // the saved topic is an option before it appears in the data source
              options: (topics.includes(state.topic) ? topics : [state.topic, ...topics])
                .map(name => ({ label: name, value: name })),
              help: "A std_msgs/msg/String topic of transport_viz --watch --publish",
              ...(state.source === "live" ? { disabled: true } : {}),
            },
            hideInternal: { label: "Hide internal topics", input: "boolean", value: state.hideInternal },
          },
        },
      },
      actionHandler: (action: SettingsTreeAction) => {
        if (action.action !== "update" || action.payload.path[0] !== "general") return;
        const field = action.payload.path[1];
        const value: unknown = action.payload.value;
        if (field === "source" && (value === "topic" || value === "live") && value !== state.source) {
          state.source = value;
          cancelUrlTimer();
          startSource();
        } else if (field === "url" && typeof value === "string" && value !== state.url) {
          state.url = value;
          // the field updates on every keystroke: connect once the typing stops, not to every
          // half-typed host
          if (state.source === "live") {
            cancelUrlTimer();
            urlTimer = setTimeout(() => {
              urlTimer = undefined;
              startSource();
              updateSettings();
              draw();
            }, URL_DEBOUNCE_MS);
          }
        } else if (field === "topic" && typeof value === "string" && value !== "" && value !== state.topic) {
          state.topic = value;
          if (state.source === "topic") startSource();
        } else if (field === "hideInternal" && typeof value === "boolean") {
          state.hideInternal = value;
        } else {
          return;
        }
        save();
        updateSettings();
        draw();
      },
    });
  };

  toggle.addEventListener("change", () => {
    state.hideInternal = toggle.checked;
    save();
    updateSettings();
    draw();
  });

  context.onRender = (renderState: Immutable<RenderState>, done: () => void) => {
    try {
      let changed = false;
      if (renderState.colorScheme != undefined && renderState.colorScheme !== colorScheme) {
        colorScheme = renderState.colorScheme;
        root.dataset.colorScheme = colorScheme;
      }
      if (renderState.topics != undefined) {
        const next = stringTopics(renderState.topics);
        if (next.join("\n") !== topics.join("\n")) {
          topics = next;
          updateSettings();
        }
      }
      // the live source ignores the timeline: its documents come from the stream
      if (state.source === "live") return;
      // after a seek, a document from before it may be stale: show the next one only
      if (renderState.didSeek === true && result != undefined) {
        setResult(undefined);
        changed = true;
      }
      const frame = (renderState.currentFrame ?? []) as readonly Immutable<MessageEvent>[];
      let latest: Immutable<MessageEvent> | undefined;
      for (const event of frame) if (event.topic === state.topic) latest = event;
      const data = (latest?.message as { data?: unknown } | undefined)?.data;
      const unchanged = result != undefined && typeof data === "string" && data === resultData;
      if (latest != undefined && !unchanged) {
        setResult(adaptDocumentMessage(latest.message), data);
        changed = true;
      }
      if (changed) draw();
    } finally {
      done();
    }
  };

  context.watch("currentFrame");
  context.watch("didSeek");
  context.watch("topics");
  context.watch("colorScheme");
  startSource();
  updateSettings();
  draw();

  return () => {
    cancelUrlTimer();
    closeLive?.();
    closeLive = undefined;
    context.onRender = undefined;
    context.panelElement.replaceChildren();
  };
}

// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The Transport Viz panel (#313): the pair table of the latest document on a topic, in plain
// DOM. Every value of a document goes in through textContent or an attribute, never as HTML.

import type {
  Immutable,
  MessageEvent,
  PanelExtensionContext,
  RenderState,
  SettingsTreeAction,
  Topic,
} from "@foxglove/extension";

import { adaptDocumentMessage, DOCUMENT_TOPIC, type AdaptResult, type PairRow } from "./adapter";

/** What the panel keeps in its layout (context.saveState). */
interface PanelState {
  topic: string;
  hideInternal: boolean;
}

function initialState(saved: unknown): PanelState {
  const s = (typeof saved === "object" && saved != null ? saved : {}) as Partial<Record<keyof PanelState, unknown>>;
  return {
    topic: typeof s.topic === "string" && s.topic !== "" ? s.topic : DOCUMENT_TOPIC,
    hideInternal: typeof s.hideInternal === "boolean" ? s.hideInternal : true,
  };
}

// Colours by theme; the level colours follow web/style.css, lightened for a dark background.
const STYLE = `
.tv-root { --fg: #1f2328; --muted: #656d76; --line: #d0d7de; --head: #f6f8fa;
  --ok: #1a7f37; --likely: #1f2328; --warning: #9a6700; --error: #cf222e;
  font: 12px/1.4 system-ui, -apple-system, "Segoe UI", sans-serif; color: var(--fg);
  height: 100%; overflow: auto; box-sizing: border-box; padding: 6px 8px; }
.tv-root[data-color-scheme="dark"] { --fg: #e6edf3; --muted: #8d96a0; --line: #3d444d; --head: #262c36;
  --ok: #3fb950; --likely: #e6edf3; --warning: #d29922; --error: #f85149; }
.tv-bar { display: flex; flex-wrap: wrap; gap: 4px 16px; align-items: center; margin-bottom: 6px; }
.tv-bar .tv-summary { color: var(--muted); }
.tv-bar label { display: inline-flex; gap: 4px; align-items: center; cursor: pointer; }
.tv-message { color: var(--muted); padding: 1em 0; }
.tv-message.tv-error { color: var(--error); }
.tv-table { border-collapse: collapse; width: 100%; font: inherit; color: inherit; }
.tv-table th, .tv-table td { text-align: left; vertical-align: top; padding: 3px 6px;
  border-bottom: 1px solid var(--line); }
.tv-table th { position: sticky; top: 0; background: var(--head); font-weight: 600; white-space: nowrap; }
.tv-table td.tv-transport, .tv-table td.tv-warnings { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; }
.tv-table td.tv-transport { white-space: nowrap; }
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
  cell("tv-transport", row.transport);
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

  const root = el("div", "tv-root");
  const style = el("style");
  style.textContent = STYLE;
  const bar = el("div", "tv-bar");
  const summary = el("span", "tv-summary");
  const toggleLabel = el("label");
  const toggle = el("input");
  toggle.type = "checkbox";
  toggle.className = "tv-hide-internal";
  toggleLabel.append(toggle, document.createTextNode("Hide internal topics"));
  bar.append(summary, toggleLabel);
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

  // Rebuilds the body: only when the result or the state changed, never on a plain render
  // tick, which would reset a text selection or a tooltip during playback.
  const draw = (): void => {
    root.dataset.colorScheme = colorScheme;
    toggle.checked = state.hideInternal;
    if (result == undefined) {
      summary.textContent = state.topic;
      body.replaceChildren(el("div", "tv-message tv-empty", `No message on ${state.topic} yet.`));
      return;
    }
    if (!result.ok) {
      summary.textContent = state.topic;
      body.replaceChildren(el("div", "tv-message tv-error", `Cannot read the message on ${state.topic}: ${result.error}`));
      return;
    }
    const rows = state.hideInternal ? result.rows.filter(r => !r.internal) : result.rows;
    const hidden = result.rows.length - rows.length;
    summary.textContent = [
      state.topic,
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

  const updateSettings = (): void => {
    context.updatePanelSettingsEditor({
      nodes: {
        general: {
          label: "General",
          fields: {
            topic: {
              label: "Topic",
              input: "select",
              value: state.topic,
              // the saved topic is an option before it appears in the data source
              options: (topics.includes(state.topic) ? topics : [state.topic, ...topics])
                .map(name => ({ label: name, value: name })),
              help: "A std_msgs/msg/String topic of transport_viz --watch --publish",
            },
            hideInternal: { label: "Hide internal topics", input: "boolean", value: state.hideInternal },
          },
        },
      },
      actionHandler: (action: SettingsTreeAction) => {
        if (action.action !== "update" || action.payload.path[0] !== "general") return;
        const field = action.payload.path[1];
        const value: unknown = action.payload.value;
        if (field === "topic" && typeof value === "string" && value !== "" && value !== state.topic) {
          state.topic = value;
          setResult(undefined);
          context.subscribe([{ topic: state.topic }]);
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
  context.subscribe([{ topic: state.topic }]);
  updateSettings();
  draw();

  return () => {
    context.onRender = undefined;
    context.panelElement.replaceChildren();
  };
}

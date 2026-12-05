// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The Foxglove extension of fastdds_transport_viz (#313). A placeholder panel until the pair
// table lands: it only says which topic it will read.

import type { ExtensionContext, PanelExtensionContext } from "@foxglove/extension";

import { DOCUMENT_TOPIC } from "./adapter";

function initPanel(context: PanelExtensionContext): () => void {
  const note = document.createElement("p");
  note.style.padding = "1em";
  note.textContent = `Transport Viz: the pair table of ${DOCUMENT_TOPIC} is not implemented yet.`;
  context.panelElement.replaceChildren(note);
  return () => {
    context.panelElement.replaceChildren();
  };
}

export function activate(extensionContext: ExtensionContext): void {
  extensionContext.registerPanel({ name: "Transport Viz", initPanel });
}

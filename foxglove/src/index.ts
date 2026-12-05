// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The Foxglove extension of fastdds_transport_viz (#313): one panel, the pair table of the
// documents of `transport_viz --watch --publish`.

import type { ExtensionContext } from "@foxglove/extension";

import { initTransportPanel } from "./panel";

export function activate(extensionContext: ExtensionContext): void {
  extensionContext.registerPanel({ name: "Transport Viz", initPanel: initTransportPanel });
}

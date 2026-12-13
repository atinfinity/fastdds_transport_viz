// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// Fill colours of the transport pill. A copy of the --f-* variables of web/style.css (the same in the
// light and the dark theme) mapped by name as FILLS of web/app.js does; test/colors.test.ts checks both.
// Pure module: no DOM, no imports.

export const TRANSPORT_FILLS = {
  UDPv4: "#1a659c",
  UDPv6: "#0b6e77",
  TCPv4: "#7b4fa5",
  TCPv6: "#7b4fa5",
  SHM: "#1d7a1d",
  DATA_SHARING: "#b34d00",
  NONE: "#5f666d",
} as const;

/** Text colour on the pill (--on-pill of web/style.css). */
export const ON_PILL = "#fff";

/** The fill of a transport; an unknown one (or "mixed") gets the NONE fill, as app.js does. */
export function transportFill(transport: string): string {
  return Object.hasOwn(TRANSPORT_FILLS, transport)
    ? TRANSPORT_FILLS[transport as keyof typeof TRANSPORT_FILLS]
    : TRANSPORT_FILLS.NONE;
}

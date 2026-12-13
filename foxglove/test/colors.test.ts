// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// src/colors.ts is a copy of the --f-* variables of web/style.css and the FILLS of web/app.js;
// this test fails when either changes. Needs no browser.

import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";

import { ON_PILL, TRANSPORT_FILLS, transportFill } from "../src/colors.ts";

const web = join(dirname(fileURLToPath(import.meta.url)), "..", "..", "src", "fastdds_transport_viz", "web");
const css = readFileSync(join(web, "style.css"), "utf8");
const app = readFileSync(join(web, "app.js"), "utf8");

const vars = (block: string): Record<string, string> =>
  Object.fromEntries([...block.matchAll(/(--[\w-]+)\s*:\s*([^;]+);/g)].map(m => [m[1] as string, (m[2] as string).trim()]));
const darkAt = css.indexOf("@media (prefers-color-scheme: dark)");
const rootBlock = (text: string): string => {
  const m = text.match(/:root\s*\{([^}]*)\}/);
  assert.ok(m, "a :root block");
  return m[1] as string;
};
const light = vars(rootBlock(css.slice(0, darkAt)));
const dark = { ...light, ...vars(rootBlock(css.slice(darkAt))) };

const rgb = (h: string): number[] => {
  const x = h.length === 4 ? [...h.slice(1)].map(c => c + c).join("") : h.slice(1);
  return [0, 2, 4].map(i => parseInt(x.slice(i, i + 2), 16));
};
const lum = (c: string): number => {
  const [r, g, b] = rgb(c).map(v => {
    const s = v / 255;
    return s <= 0.03928 ? s / 12.92 : ((s + 0.055) / 1.055) ** 2.4;
  });
  return 0.2126 * (r as number) + 0.7152 * (g as number) + 0.0722 * (b as number);
};
const ratio = (a: string, b: string): number => {
  const [x, y] = [lum(a), lum(b)];
  return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05);
};

/** FILLS of app.js as name -> the value of its --f-* variable in the given theme. */
const webFills = (theme: Record<string, string>): Record<string, string> => {
  const m = app.match(/const FILLS = \{([^}]*)\}/);
  assert.ok(m, "const FILLS in app.js");
  const out: Record<string, string> = {};
  for (const e of (m[1] as string).matchAll(/(\w+):\s*'var\((--f-[\w-]+)\)'/g)) {
    const value = theme[e[2] as string];
    assert.ok(value, `${e[2]} in style.css`);
    out[e[1] as string] = value;
  }
  return out;
};

describe("transport pill colours", () => {
  for (const [name, theme] of [["light", light], ["dark", dark]] as const) {
    it(`equal the web viewer's fills in the ${name} theme`, () => {
      assert.deepEqual(TRANSPORT_FILLS, webFills(theme));
    });
    it(`keep ${name} --on-pill equal to ON_PILL`, () => {
      assert.equal(theme["--on-pill"], ON_PILL);
    });
  }

  it("keep white text at WCAG AA (4.5:1)", () => {
    for (const [name, fill] of Object.entries(TRANSPORT_FILLS)) {
      assert.ok(ratio(ON_PILL, fill) >= 4.5, `${name} ${ratio(ON_PILL, fill).toFixed(2)}`);
    }
  });

  it("fall back to NONE for mixed and unknown transports", () => {
    assert.equal(transportFill("mixed"), TRANSPORT_FILLS.NONE);
    assert.equal(transportFill("toString"), TRANSPORT_FILLS.NONE);
    assert.equal(transportFill("SHM"), TRANSPORT_FILLS.SHM);
  });
});

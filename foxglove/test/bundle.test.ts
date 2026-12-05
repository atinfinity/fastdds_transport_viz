// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// The built dist/extension.js loads as Foxglove loads it, a CommonJS module that may require
// nothing but @foxglove/extension, and registers its panel. web/model.js has to be bundled
// with its verdicts.js, not left as a require(). Skipped before `npm run build`, unless
// FOXGLOVE_REQUIRE_BUNDLE is set (CI).

import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import test from "node:test";

const bundle = new URL("../dist/extension.js", import.meta.url);
const required = !!process.env.FOXGLOVE_REQUIRE_BUNDLE;

test("the bundle registers its panel and requires nothing", { skip: !required && !existsSync(bundle) && "no dist/extension.js" }, () => {
  const source = readFileSync(bundle, "utf8");
  const module = { exports: {} as { activate?: (context: unknown) => void } };
  const load = new Function("module", "exports", "require", source);
  load(module, module.exports, (name: string) => {
    throw new Error(`the bundle requires ${name}`);
  });
  assert.equal(typeof module.exports.activate, "function");
  const panels: { name: string; initPanel: unknown }[] = [];
  module.exports.activate!({ registerPanel: (panel: { name: string; initPanel: unknown }) => panels.push(panel) });
  assert.deepEqual(panels.map(p => p.name), ["Transport Viz"]);
  assert.equal(typeof panels[0]?.initPanel, "function");
});

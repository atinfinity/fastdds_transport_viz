// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// The transport hues keep WCAG AA (4.5:1) as text in both themes (#566): the chip text on its surface,
// the pill ink on the pill (also the 'likely' pill, drawn at .8 opacity over the canvas).
'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const css = fs.readFileSync(path.join(__dirname, '..', 'style.css'), 'utf8');
const vars = block => Object.fromEntries([...block.matchAll(/(--[\w-]+)\s*:\s*([^;]+);/g)].map(m => [m[1], m[2].trim()]));
const darkAt = css.indexOf('@media (prefers-color-scheme: dark)');
const light = vars(css.slice(0, darkAt).match(/:root\s*\{([^}]*)\}/)[1]);
const dark = { ...light, ...vars(css.slice(darkAt).match(/:root\s*\{([^}]*)\}/)[1]) };
const rgb = h => { const x = h.length === 4 ? h.replace(/[^#]/g, '$&$&').replace('#', '') : h.slice(1); return [0, 2, 4].map(i => parseInt(x.slice(i, i + 2), 16)); };
const lum = c => { const [r, g, b] = rgb(c).map(v => { v /= 255; return v <= 0.03928 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; }); return 0.2126 * r + 0.7152 * g + 0.0722 * b; };
const ratio = (a, b) => { const [x, y] = [lum(a), lum(b)]; return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05); };
const blend = (fg, bg, a) => '#' + rgb(fg).map((v, i) => Math.round(v * a + rgb(bg)[i] * (1 - a)).toString(16).padStart(2, '0')).join('');
const HUES = ['udpv4', 'udpv6', 'tcp', 'shm', 'ds', 'none'];

for (const [theme, v] of [['light', light], ['dark', dark]]) {
  test(`transport colours are AA in the ${theme} theme`, () => {
    for (const h of HUES) {
      assert.ok(ratio(v[`--tx-${h}`], v['--surface']) >= 4.5, `${theme} ${h} chip text ${ratio(v[`--tx-${h}`], v['--surface']).toFixed(2)}`);
      assert.ok(ratio(v['--on-pill'], v[`--c-${h}`]) >= 4.5, `${theme} ${h} pill ${ratio(v['--on-pill'], v[`--c-${h}`]).toFixed(2)}`);
      const likely = blend(v[`--c-${h}`], v['--bg'], 0.8);
      // the likely badge of the panel: the hue mixed 80% with the panel, the text at full strength (no opacity on the badge)
      const lb = blend(v[`--c-${h}`], v['--panel'], 0.8);
      assert.ok(ratio(v['--on-pill'], lb) >= 4.5, `${theme} ${h} likely badge ${ratio(v['--on-pill'], lb).toFixed(2)}`);
      assert.ok(ratio(v['--on-pill'], likely) >= 4.5, `${theme} ${h} likely pill ${ratio(v['--on-pill'], likely).toFixed(2)}`);
    }
  });
}

test('the transport badges of the table and the panel use the pill ink, not white (#566)', () => {
  const rule = css.match(/\.badge\.transport\s*\{([^}]*)\}/);
  assert.ok(rule, 'a .badge.transport rule');
  assert.equal(vars(rule[1].replace(/(^|;)\s*color/, '$1--color'))['--color'], 'var(--on-pill)');
  // every transport badge the viewer builds carries the class (their background is the --c-* hue, checked above)
  const app = fs.readFileSync(path.join(__dirname, '..', 'app.js'), 'utf8');
  const badges = app.match(/class="badge(?! transport)[^"]*"\s+style="background:/g) || [];
  assert.equal(badges.length, 0, 'a badge with a hue background must be class "badge transport": ' + badges.join());
  assert.equal((app.match(/class="badge transport[^"]*" style="background:\$\{COLORS/g) || []).length, 2);
  assert.ok(app.includes('const cls = `badge transport '), 'the panel badge');
});

test('a likely badge dims its background, not its text (#566)', () => {
  assert.ok(!/\.badge\.likely\s*\{[^}]*opacity/.test(css), '.badge.likely must not set opacity');
  const app = fs.readFileSync(path.join(__dirname, '..', 'app.js'), 'utf8');
  assert.ok(app.includes('color-mix(in srgb, ${COLORS[t]} 80%, var(--panel))'), 'the likely badge background is mixed with the panel');
});

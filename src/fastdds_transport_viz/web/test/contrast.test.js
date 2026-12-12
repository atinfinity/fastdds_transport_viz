// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// The transport hues keep WCAG AA (4.5:1) as text in both themes (#566): the chip text on its surface,
// white (--on-pill) on the --f-* fills of the badges and pills.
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
const HUES = ['udpv4', 'udpv6', 'tcp', 'shm', 'ds', 'none'];

for (const [theme, v] of [['light', light], ['dark', dark]]) {
  test(`transport colours are AA in the ${theme} theme`, () => {
    for (const h of HUES) {
      assert.ok(ratio(v[`--tx-${h}`], v['--surface']) >= 4.5, `${theme} ${h} chip text ${ratio(v[`--tx-${h}`], v['--surface']).toFixed(2)}`);
      assert.ok(ratio(v['--on-pill'], v[`--f-${h}`]) >= 4.5, `${theme} ${h} white on fill ${ratio(v['--on-pill'], v[`--f-${h}`]).toFixed(2)}`);
    }
  });
}

test('the transport badges of the table and the panel use white on the --f-* fills (#566)', () => {
  const rule = css.match(/\.badge\.transport\s*\{([^}]*)\}/);
  assert.ok(rule, 'a .badge.transport rule');
  assert.equal(vars(rule[1].replace(/(^|;)\s*color/, '$1--color'))['--color'], 'var(--on-pill)');
  assert.equal(light['--on-pill'], '#fff'); assert.equal(dark['--on-pill'], '#fff');
  // every transport badge the viewer builds carries the class (their background is the --c-* hue, checked above)
  const app = fs.readFileSync(path.join(__dirname, '..', 'app.js'), 'utf8');
  const badges = app.match(/class="badge(?! transport)[^"]*"\s+style="background:/g) || [];
  assert.equal(badges.length, 0, 'a badge with a hue background must be class "badge transport": ' + badges.join());
  assert.equal((app.match(/class="badge transport[^"]*" style="background:\$\{FILLS/g) || []).length, 2);
  assert.ok(app.includes('background:${FILLS[transport] || FILLS.NONE}'), 'the merged table chip');
  assert.ok(app.includes('const cls = `badge transport '), 'the panel badge');
});

test('a likely badge keeps the fill and text, with a dashed outline and no mixing or opacity (#566)', () => {
  assert.ok(!/\.badge\.likely\s*\{[^}]*opacity/.test(css), '.badge.likely must not set opacity');
  assert.ok(/\.badge\.likely\s*\{[^}]*outline:\s*1px dashed/.test(css), 'a dashed outline');
  const app = fs.readFileSync(path.join(__dirname, '..', 'app.js'), 'utf8');
  assert.ok(!app.includes('color-mix'), 'no colour mixing');
  assert.ok(!/style\.opacity = d\.confidence === 'likely'/.test(app), 'no opacity on the likely pill');
  assert.ok(app.includes("rect.setAttribute('fill', FILLS[d.transport])"), 'the pill rect uses the fill');
});

// text on the selected row and on the panel, and the badges of the warning and the kind (#566)
const ruleVars = sel => { const m = css.match(new RegExp(sel.replace(/\./g, '\\.') + '\\s*\\{([^}]*)\\}')); assert.ok(m, sel); return m[1]; };
for (const [theme, v] of [['light', light], ['dark', dark]]) {
  test(`warning, muted and body text are AA on the selected row and the panel, ${theme} (#566)`, () => {
    for (const bg of ['--select', '--panel']) {
      for (const fg of ['--lvl-warning', '--muted', '--fg']) {
        assert.ok(ratio(v[fg], v[bg]) >= 4.5, `${theme} ${fg} on ${bg} ${ratio(v[fg], v[bg]).toFixed(2)}`);
      }
    }
  });
  test(`the warn and kind badges are AA in the ${theme} theme (#566)`, () => {
    assert.match(ruleVars('.badge.warn'), /(^|[;\s])color:\s*var\(--panel\)/);
    assert.ok(ratio(v['--panel'], v['--lvl-warning']) >= 4.5, `${theme} warn ${ratio(v['--panel'], v['--lvl-warning']).toFixed(2)}`);
    assert.match(ruleVars('.badge.kind'), /background:\s*var\(--f-none\)/);
    assert.ok(ratio(v['--on-pill'], v['--f-none']) >= 4.5, `${theme} kind ${ratio(v['--on-pill'], v['--f-none']).toFixed(2)}`);
  });
  test(`the flag badges, the error badge and warning rows of the merged view are AA in the ${theme} theme (#566)`, () => {
    // the panel colour is the text of every badge on the warning and error hues, the error badge inheriting it from .badge.warn
    assert.match(css, /#merged-table \.badge\.flag\s*\{[^}]*color:\s*var\(--panel\)/);
    for (const bg of ['--lvl-warning', '--warn']) {
      assert.ok(ratio(v['--panel'], v[bg]) >= 4.5, `${theme} panel on ${bg} ${ratio(v['--panel'], v[bg]).toFixed(2)}`);
    }
    assert.ok(ratio(v['--lvl-warning'], v['--server-bg']) >= 4.5, `${theme} warning row ${ratio(v['--lvl-warning'], v['--server-bg']).toFixed(2)}`);
  });
}

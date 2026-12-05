# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""--watch on a small pseudo terminal: scrolling, resizing, help (#282), codes that fit (#281)."""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from _common import Base, description, node_action  # noqa: E402
from _tty import Tty, TtyBase  # noqa: E402

import launch_testing  # noqa: E402


def generate_test_description():
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker'),
        node_action('demo_nodes_cpp', 'listener', 'listener'),
    ]), {}


class TestWatchTtyScroll(TtyBase):

    KEYS = ' q quit   p '

    def position(self, lines):
        """Return (first, last, all) of the position line, or None."""
        for line in lines:
            m = re.match(r'rows (\d+)-(\d+) of (\d+)', line)
            if m:
                return tuple(int(x) for x in m.groups())
        return None

    def paused(self, rows, cols, extra=(), row=('/chatter',)):
        """Return a Tty that has painted its last own frame: what comes next are repaints."""
        self.wait_for_topic('/chatter')
        t = Tty(rows, cols, extra, topic='.', interval=2)
        self.addCleanup(t.kill)
        t.until(lambda s: self.KEYS in s[-1] and any(all(w in line for w in row) for line in s))
        t.key('p')
        t.until(lambda s: '[PAUSED]' in s[0] and s[-1].endswith('? help'))
        return t

    def test_every_row_is_reachable_in_a_small_window(self):
        # pause only once a pair is in the table: before the tool matches one, the head has no
        # pair heading and the frozen lines differ (once on Lyrical in CI)
        t = self.paused(
            16, 110, ['-v', '--all', '--explain', '--color', 'always'], row=('WRITER -> READER',))
        lines = t.screen()
        title = lines[0]
        self.assertTrue(title.startswith('transport_viz  domain '), title)
        seen = {}
        while True:
            self.assertEqual(len(lines), 16, lines)        # full, and no newline at its end
            self.assertEqual(lines[0], title)              # from the cache: nothing observed
            # the summary and its bar (#285: a terminal, with colors), without a blank line
            self.assertRegex(lines[1], r'^\d+ topics, \d+ pairs?: ')
            self.assertRegex(lines[2], r'^[A-Za-z_0-9]+ █+')
            self.assertIn('TOPIC', lines[3])
            self.assertIn('WRITER -> READER', lines[4])    # -v: the pair cells (#284)
            self.assertTrue(any(line.startswith('changes: ') for line in lines), lines)
            self.assertIn(self.KEYS, lines[-1])
            first, last, count = self.position(lines)
            for i in range(first, last + 1):
                seen[i] = lines[5 + i - first]
            if last == count:
                break
            t.key(' ')
            lines = t.until(
                lambda s: self.KEYS in s[-1] and (self.position(s) or (0, 0))[1] > last)
        self.assertEqual(sorted(seen), list(range(1, count + 1)))
        self.assertGreater(count, 16)
        self.assertTrue(any('/chatter' in row for row in seen.values()), seen)
        self.assertTrue(seen[count].startswith('Legend:'), seen[count])

        t.key('g')
        lines = t.until(lambda s: (self.position(s) or (0,))[0] == 1 and self.KEYS in s[-1])
        self.assertEqual(lines[5], seen[1])
        t.key('G')
        lines = t.until(
            lambda s: (self.position(s) or (0, 0))[1] == count and self.KEYS in s[-1])
        self.assertTrue(any(line.startswith('Legend:') for line in lines), lines)
        self.leave(t)

    def test_arrow_keys_scroll_and_are_no_letters(self):
        t = self.paused(12, 110, ['-v', '--explain'])
        for key, first in (
                ('\033[B', 2), ('\033[B', 3), ('\033[A', 2), ('\033OB', 3), ('\033OA', 2),
                ('j', 3), ('k', 2), ('\033[H', 1), ('\033[6~', 4), ('\033[5~', 1)):
            t.key(key)
            t.until(lambda s: s[-1].endswith('? help') and (
                    (self.position(s) or (0,))[0] >= first
                    if key == '\033[6~' else (self.position(s) or (0,))[0] == first))
        # a sequence that comes in two parts
        for _ in range(5):                   # a loaded host may part them for too long
            for part in ('\033', '[B'):
                t.key(part)
                time.sleep(0.01)
            t.read(0.5)
            if (self.position(t.screen()) or (0,))[0] == 2:
                break
        t.until(lambda s: s[-1].endswith('? help') and (self.position(s) or (0,))[0] == 2)
        # what has no meaning has no effect either: its letters are not keys
        before = t.out
        t.key('\033[1;5A')
        t.key('\033OP')
        t.key('\033')
        t.read(1.5)
        self.assertEqual(t.out, before)
        self.assertNotIn(b'[all]', t.out)
        self.leave(t)

    def test_a_resize_redraws(self):
        t = self.paused(12, 110, ['-v', '--explain'])
        self.assertEqual(len(t.screen()), 12)
        title = t.screen()[0]
        t.resize(18, 60)
        lines = t.until(lambda s: len(s) == 18 and self.KEYS in s[-1])
        for line in lines:
            self.assertLessEqual(len(line), 60, line)
        self.assertEqual(lines[0], title if len(title) <= 60 else title[:59] + '…')
        t.resize(5, 110)
        lines = t.until(lambda s: len(s) == 5 and self.position(s) is not None)
        self.assertEqual(lines[0], title)                  # the same frame, nothing observed
        self.assertEqual(self.position(lines)[:2], (1, 3))
        t.resize(400, 110)
        lines = t.until(lambda s: len(s) > 18 and self.KEYS in s[-1])
        self.assertIsNone(self.position(lines))            # everything fits
        self.leave(t)

    def test_codes_fit_the_window(self):                   # #281, #445
        def has_codes(lines):
            return any(line.lstrip().startswith('codes: ') for line in lines)

        def pair(lines):
            return next(line for line in lines if '/talker' in line and '-> /listener' in line)

        # a terminal: the transport and the problems only, no codes at all, a more: line
        t = self.paused(60, 100, ['-v'], row=('/talker', '-> /listener'))
        lines = t.screen()
        self.assertFalse(has_codes(lines), lines)
        self.assertNotIn('same-host-guid', '\n'.join(lines))
        t.resize(60, 80)
        lines = t.until(lambda s: self.KEYS in s[-1] and max(len(x) for x in s) <= 80)
        self.assertFalse(has_codes(lines), lines)
        self.leave(t)

        # --explain: the codes below a pair when they do not fit, in the row when they do
        t = self.paused(60, 100, ['-v', '--explain'], row=('/talker@', '-> /listener@'))
        lines = t.screen()
        self.assertTrue(has_codes(lines), lines)
        self.assertNotIn('same-host-guid', pair(lines))
        t.resize(60, 250)
        lines = t.until(lambda s: self.KEYS in s[-1] and not has_codes(s))
        self.assertIn('same-host-guid', pair(lines))
        t.resize(60, 100)
        t.until(lambda s: self.KEYS in s[-1] and has_codes(s))
        self.leave(t)

        t = self.paused(60, 100, ['-v', '--wide'], row=('/talker@', '-> /listener@'))
        lines = t.screen()
        self.assertFalse(has_codes(lines), lines)
        self.assertTrue(pair(lines).endswith('…'), lines)
        t.resize(60, 99)
        lines = t.until(lambda s: max(len(x) for x in s) == 99)
        self.assertFalse(has_codes(lines), lines)
        self.leave(t)

    def test_help(self):
        t = self.paused(24, 80, ['-v', '--explain'])
        before = t.screen()
        t.key('?')
        lines = t.until(lambda s: 'any key closes this help' in s[-1])
        self.assertEqual(lines[0], before[0])
        text = '\n'.join(lines)
        for word in ('PgDn', 'Home g, End G', 'quit', 'Marks', 'appeared'):
            self.assertIn(word, text)
        t.key('q')                                         # closes the help, does not quit
        t.until(lambda s: s == before)
        for key in ('\033', '\033[C', 'x'):                # so does a key without a meaning
            t.key('?')
            t.until(lambda s: 'any key closes this help' in s[-1])
            t.key(key)
            t.until(lambda s: s == before)
        t.key('?')
        t.until(lambda s: 'any key closes this help' in s[-1])
        t.key('\x03')                                      # Ctrl-C does quit
        self.assertEqual(t.wait(), 0, t.out.decode('utf-8', 'replace')[-1500:])

    def test_scrolled_while_frames_come(self):
        self.wait_for_topic('/chatter')
        t = Tty(16, 110, ['-v', '--all', '--explain'], topic='.')
        self.addCleanup(t.kill)
        t.until(lambda s: self.KEYS in s[-1] and self.position(s) is not None)
        t.key('G')
        t.until(lambda s: self.KEYS in s[-1] and (self.position(s) or (0,))[0] > 1)
        title = t.screen()[0]
        lines = t.until(lambda s: s[0] != title and self.KEYS in s[-1])   # a new frame
        self.assertGreater(self.position(lines)[0], 1)
        self.leave(t)


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

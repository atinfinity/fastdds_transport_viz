# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""--watch on a pseudo terminal: alternate screen, in-place painting, keys, truncation, Ctrl-C."""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(__file__))
from _common import Base, description, node_action  # noqa: E402
from _tty import Tty, TtyBase  # noqa: E402

import launch_testing  # noqa: E402


def generate_test_description():
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker'),
        node_action('demo_nodes_cpp', 'listener', 'listener'),
    ]), {}


class TestWatchTty(TtyBase):

    def test_keys_and_alternate_screen(self):
        self.wait_for_topic('/chatter')
        t = Tty(50, 200, ['--view', 'detailed'])
        out = t.read(4)
        self.assertIn('\033[?1049h', out)          # alternate screen
        self.assertIn('\033[?25l', out)            # cursor hidden
        self.assertIn('\033[H', out)               # frames painted in place
        self.assertIn('\033[K', out)
        self.assertIn('q quit   p pause   v pairs   e legend   a all   l locators   f fixes', out)
        self.assertNotIn('->', out)                # no pair rows yet
        t.key('v')
        out = t.read(2.5)
        self.assertIn('/talker@local -> /listener@local', out)
        t.key('e')
        out = t.read(2.5)
        self.assertIn('Reason codes:', out)
        t.key('a')
        out = t.read(2.5)
        self.assertIn('[all, unfolded]', out)     # -v unfolds the services of a node (#286)
        t.key('a')                                 # so a has no step that would change nothing
        t.until(lambda s: '[detailed]' in s[0] and '[all' not in s[0])
        t.key('a')
        t.until(lambda s: '  [all, unfolded]  ' in s[0])
        t.key('p')
        out = t.read(2.5)
        self.assertIn('[PAUSED]', out)
        self.assertIn('p resume', out)
        t.key('P')
        out = t.read(2.5)
        self.assertIn('p pause', out.split('[PAUSED]')[-1])
        t.key('q')
        code = t.wait()
        self.assertEqual(code, 0, t.out.decode('utf-8', 'replace')[-1500:])
        out = t.read(0.5)
        self.assertIn('\033[?1049l', out)          # back to the main screen
        self.assertIn('\033[?25h', out)

    def test_simple_view_and_the_keys_that_leave_it(self):   # #299
        self.wait_for_topic('/chatter')
        t = Tty(30, 120)
        self.addCleanup(t.kill)

        def header(lines, column):
            return any(line.startswith('   TOPIC') and column in line for line in lines)

        keys = ' q quit   p pause   d details   a all   / topic   w problems   s sort   ? help'

        def simple(lines):
            return (header(lines, 'VERDICT') and '[detailed]' not in lines[0] and
                    lines[-1] == keys)

        def detailed(lines):
            return (header(lines, 'REASON') and '[detailed]' in lines[0] and
                    'v pairs' in lines[-1])

        def pairs(lines):
            return any('/talker@local -> /listener@local' in line for line in lines)

        def rows(lines):                           # not the title, which has the --topic
            return [line for line in lines[1:] if '/chatter ' in line]

        lines = t.until(lambda s: simple(s) and any('  ok: ' in row for row in rows(s)))
        self.assertEqual(len(rows(lines)), 1, lines)
        self.assertFalse(any(line.startswith('details: ') for line in lines), lines)
        t.key('d')
        t.until(lambda s: detailed(s) and not pairs(s))
        t.key('d')
        t.until(simple)
        t.key('v')                                 # a detail key leaves it with that detail on
        t.until(lambda s: detailed(s) and pairs(s))
        t.key('d')
        t.until(simple)
        t.key('v')                                 # on, not toggled, when it comes from there
        t.until(lambda s: detailed(s) and pairs(s))
        t.key('v')
        t.until(lambda s: detailed(s) and not pairs(s))
        for title in ('  [all]  ', '  [all, unfolded]  ', '  [detailed]'):   # #286
            t.key('a')
            t.until(lambda s, title=title: title in s[0] and
                    ('[all' in title or '[all' not in s[0]))
        self.leave(t)

    def test_the_a_key_keeps_no_fold(self):   # #286
        self.wait_for_topic('/chatter')
        t = Tty(30, 120, ['--no-fold'])
        self.addCleanup(t.kill)
        t.until(lambda s: s[0].startswith('transport_viz ') and '[all' not in s[0])
        for _ in range(2):                         # off and all unfolded, never folded
            t.key('a')
            t.until(lambda s: '  [all, unfolded]' in s[0])
            t.key('a')
            t.until(lambda s: s[0].startswith('transport_viz ') and '[all' not in s[0])
        self.leave(t)

    def test_matrix(self):   # #285
        self.wait_for_topic('/chatter')
        t = Tty(30, 120, ['--matrix', 'node'])
        self.addCleanup(t.kill)

        def matrix(lines):
            return ('  [matrix node]' in lines[0] and '[detailed]' not in lines[0] and
                    lines[-1] == ' q quit   p pause   a all   / topic   w problems   ? help' and
                    any(re.fullmatch(r'from \\ to +/listener *', line) for line in lines) and
                    any(re.fullmatch(r'/talker +[A-Z_]+v?\d? 1!? *', line) for line in lines))

        lines = t.until(matrix)
        self.assertFalse(any('TOPIC' in line or '->' in line for line in lines), lines)
        for key in 'dvelf':                        # no view to change, no pairs to open
            t.key(key)
        t.key('p')
        lines = t.until(lambda s: '  [PAUSED]  [matrix node]' in s[0] and
                        s[-1] == ' q quit   p resume   a all   / topic   w problems   ? help')
        self.assertFalse(any('TOPIC' in line or '->' in line for line in lines), lines)
        self.assertTrue(any(line.startswith('/talker ') for line in lines), lines)
        t.key('?')                                 # its own keys only (#359)
        lines = t.until(lambda s: '  ?                   this help' in s)
        self.assertIn('  w                   only the pairs with a problem (--problems), or all',
                      lines)
        self.assertFalse(any(line.startswith(('  d ', '  v ', '  s ', 'Marks')) for line in lines),
                         lines)
        t.key('x')
        t.until(lambda s: s[-1] == ' q quit   p resume   a all   / topic   w problems   ? help')
        self.leave(t)

    def test_filter_and_sort_keys(self):   # #283
        self.wait_for_topic('/chatter')
        t = Tty(30, 120, ['--view', 'detailed'], topic='.')
        self.addCleanup(t.kill)
        keys = ' q quit   p pause   v pairs'
        prompt = ' topic regex: {}_   Enter applies, Esc cancels, empty shows all'

        def rows(lines):
            return [line.split()[0] for line in lines[1:] if line.startswith('   /')]

        t.until(lambda s: keys in s[-1] and {'/chatter', '/rosout'} <= set(rows(s)))
        t.key('/')                                 # the regex given, to edit
        t.until(lambda s: s[-1] == prompt.format('.'))
        t.key('\x7f')
        for c in '^/chatter$':
            t.key(c)
        t.until(lambda s: s[-1] == prompt.format('^/chatter$'))
        t.key('\r')
        # the comparison starts anew: the pairs the regex hid are no ghost rows
        lines = t.until(lambda s: '  [topic: ^/chatter$]' in s[0] and keys in s[-1] and
                        rows(s) == ['/chatter'] and
                        any('changes: first frame' in line for line in s))
        self.assertFalse(any('(removed)' in line for line in lines), lines)
        t.key('/')                                 # Esc leaves the filter as it was
        t.until(lambda s: s[-1] == prompt.format('^/chatter$'))
        t.key('x')
        t.until(lambda s: s[-1] == prompt.format('^/chatter$x'))
        t.key('\x1b')
        lines = t.until(lambda s: keys in s[-1])
        self.assertIn('  [topic: ^/chatter$]', lines[0])
        t.key('/')                                 # Esc and a key at once are two keys (#366)
        t.until(lambda s: s[-1] == prompt.format('^/chatter$'))
        t.key('\x1bw')
        t.until(lambda s: '[--problems]' in s[0] and keys in s[-1])
        t.key('w')
        t.until(lambda s: '[--problems]' not in s[0] and '[topic: ^/chatter$]' in s[0] and
                keys in s[-1])
        t.key('/')
        t.until(lambda s: s[-1] == prompt.format('^/chatter$'))
        for c in '\x7f' * 10 + '(\r':             # no regex: Enter keeps the line open
            t.key(c)
        t.until(lambda s: s[-1] == ' topic regex: (_   not a regex, Esc cancels')
        t.key('\x7f')
        t.key('\r')                                 # empty: every topic
        t.until(lambda s: '[topic' not in s[0] and keys in s[-1] and '/rosout' in rows(s))
        t.key('w')
        t.until(lambda s: s[0].endswith('  [detailed]  [--problems]'))
        t.key('w')
        t.until(lambda s: s[0].endswith('  [detailed]') and keys in s[-1])
        for key in ('transport', 'latency', 'hz', 'loss', 'bytes', 'severity'):
            t.key('s')
            t.until(lambda s, key=key: s[0].endswith('  [--sort ' + key + ']'))
        t.key('s')                                 # and back to the order by name
        t.until(lambda s: s[0].endswith('  [detailed]'))
        t.key('?')
        lines = t.until(lambda s: '  ?                   this help' in s)
        self.assertIn(
            '  s                   sort: name, transport, latency, hz, loss, bytes, severity',
            lines)
        t.key('x')                                 # any key closes the help
        t.until(lambda s: keys in s[-1])
        self.leave(t)

    def test_the_a_key_compares_anew(self):   # #366
        self.wait_for_topic('/chatter')
        t = Tty(50, 160, topic='.')
        self.addCleanup(t.kill)

        def changes(lines):
            return [line for line in lines if line.startswith('changes: ')]

        t.until(lambda s: any('/chatter ' in line for line in s[1:]) and changes(s))
        t.key('p')                                 # no frame but the ones the keys force
        t.until(lambda s: '  [PAUSED]' in s[0])
        t.key('a')                                 # the services it shows are no '+' rows
        lines = t.until(lambda s: '  [PAUSED]  [all]' in s[0] and changes(s))
        self.assertEqual(changes(lines), ['changes: first frame'], lines)
        self.assertTrue(any('services:' in line for line in lines), lines)
        self.assertFalse(any(line.startswith('+ ') for line in lines), lines)
        t.key('a')                                 # unfolding chooses nothing: compared as ever
        lines = t.until(lambda s: '  [PAUSED]  [all, unfolded]' in s[0] and changes(s))
        self.assertNotEqual(changes(lines), ['changes: first frame'], lines)
        t.key('a')                                 # and those it hides are no '-' rows
        lines = t.until(lambda s: '  [PAUSED]' in s[0] and '[all' not in s[0] and changes(s))
        self.assertEqual(changes(lines), ['changes: first frame'], lines)
        self.assertFalse(any('(removed)' in line for line in lines), lines)
        self.leave(t)

    def test_narrow_terminal_truncates_and_ctrl_c_quits(self):
        self.wait_for_topic('/chatter')
        t = Tty(20, 60, ['-v'])
        out = t.read(4)
        self.assertIn('…', out)               # lines cut to 60 columns
        for line in re.split(r'\n|\033\[H', out.replace('\r', '')):
            visible = re.sub(r'\033\[[0-9;?]*[A-Za-z]', '', line)
            self.assertLessEqual(len(visible), 60, line)
        t.key('\x03')                              # Ctrl-C in raw mode: key 3, like 'q'
        code = t.wait()
        self.assertEqual(code, 0, t.out.decode('utf-8', 'replace')[-1500:])


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

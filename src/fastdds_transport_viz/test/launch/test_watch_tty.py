# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
--watch on a pseudo terminal.

Alternate screen, in-place painting, the key bindings, scrolling, resizing,
width truncation and Ctrl-C.
"""
import fcntl
import os
import pty
import re
import select
import signal
import struct
import sys
import termios
import time

sys.path.insert(0, os.path.dirname(__file__))
from _common import Base, description, node_action  # noqa: E402

from ament_index_python.packages import get_package_prefix  # noqa: E402
import launch_testing  # noqa: E402

BINARY = os.path.join(
    get_package_prefix('fastdds_transport_viz'), 'lib', 'fastdds_transport_viz', 'transport_viz')


def generate_test_description():
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker'),
        node_action('demo_nodes_cpp', 'listener', 'listener'),
    ]), {}


class Tty:
    """transport_viz --watch with stdin/stdout on a pty of the given size."""

    def __init__(self, rows, cols, extra=(), topic='^/chatter$', interval=1):
        self.master, slave = pty.openpty()
        self.resize(rows, cols)
        self.saved = termios.tcgetattr(self.master)
        self.running = True
        self.pid = os.fork()
        if self.pid == 0:   # child
            os.setsid()
            fcntl.ioctl(slave, termios.TIOCSCTTY, 0)
            os.dup2(slave, 0)
            os.dup2(slave, 1)
            os.dup2(slave, 2)
            try:
                os.execv(BINARY, [
                    BINARY, '--watch', '--interval', str(interval), '--timeout', '1',
                    '--quiet', '0', '--topic', topic, *extra])
            finally:
                os._exit(127)
        os.close(slave)
        self.out = b''

    def read(self, seconds):
        end = time.time() + seconds
        while time.time() < end:
            r, _, _ = select.select([self.master], [], [], 0.1)
            if r:
                try:
                    self.out += os.read(self.master, 65536)
                except OSError:
                    break
        return self.out.decode('utf-8', 'replace')

    def resize(self, rows, cols):
        fcntl.ioctl(self.master, termios.TIOCSWINSZ, struct.pack('HHHH', rows, cols, 0, 0))

    def screen(self):
        """Return the last painted frame: its lines, without escape sequences."""
        frame = self.out.decode('utf-8', 'replace').split('\033[H')[-1]
        frame = re.sub(r'\033\[[0-9;?]*[A-Za-z]', '', frame)
        return frame.replace('\r', '').split('\n')

    def until(self, what, timeout=20):
        """Read until what(lines of the last frame) holds; return these lines."""
        end = time.time() + timeout
        while time.time() < end:
            self.read(0.2)
            lines = self.screen()
            if what(lines):
                return lines
        raise AssertionError('the last frame:\n' + '\n'.join(self.screen()))

    def key(self, ch):
        os.write(self.master, ch.encode())

    def wait(self, timeout=15):
        end = time.time() + timeout
        while time.time() < end:
            pid, status = os.waitpid(self.pid, os.WNOHANG)
            if pid:
                self.running = False
                return os.waitstatus_to_exitcode(status)
            self.read(0.2)
        self.kill()
        raise AssertionError('transport_viz did not exit')

    def kill(self):
        """End the process of a test that failed before it quit."""
        if self.running:
            os.kill(self.pid, signal.SIGKILL)
            os.waitpid(self.pid, 0)
            self.running = False


class TestWatchTty(Base):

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
        self.assertIn('[all]', out)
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

        def simple(lines):
            return (header(lines, 'VERDICT') and '[detailed]' not in lines[0] and
                    lines[-1] == ' q quit   p pause   d details   a all   ? help')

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

    # ---- more rows than the terminal has lines (#282) ------------------------------------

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

    def leave(self, t):
        t.key('q')
        self.assertEqual(t.wait(), 0, t.out.decode('utf-8', 'replace')[-1500:])
        t.read(0.5)
        self.assertIn(b'\033[?25h\033[?1049l', t.out)
        self.assertEqual(termios.tcgetattr(t.master), t.saved)   # raw mode is undone

    def test_every_row_is_reachable_in_a_small_window(self):
        t = self.paused(16, 110, ['-v', '--all', '--explain'])
        lines = t.screen()
        title = lines[0]
        self.assertTrue(title.startswith('transport_viz  domain '), title)
        seen = {}
        while True:
            self.assertEqual(len(lines), 16, lines)        # full, and no newline at its end
            self.assertEqual(lines[0], title)              # from the cache: nothing observed
            self.assertIn('TOPIC', lines[1])
            self.assertTrue(any(line.startswith('changes: ') for line in lines), lines)
            self.assertIn(self.KEYS, lines[-1])
            first, last, count = self.position(lines)
            for i in range(first, last + 1):
                seen[i] = lines[2 + i - first]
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
        self.assertEqual(lines[2], seen[1])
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

    def test_codes_fit_the_window(self):                   # #281
        def has_codes(lines):
            return any(line.lstrip().startswith('codes: ') for line in lines)

        def pair(lines):
            return next(line for line in lines if '/talker@' in line and '/listener@' in line)

        t = self.paused(60, 100, ['-v'], row=('/talker@', '-> /listener@'))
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

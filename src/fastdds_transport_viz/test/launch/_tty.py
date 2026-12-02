# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""transport_viz --watch on a pseudo terminal, for the test_watch_tty*.py tests."""
import fcntl
import os
import pty
import re
import select
import signal
import struct
import termios
import time

from _common import Base

from ament_index_python.packages import get_package_prefix

BINARY = os.path.join(
    get_package_prefix('fastdds_transport_viz'), 'lib', 'fastdds_transport_viz', 'transport_viz')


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


class TtyBase(Base):

    def leave(self, t):
        t.key('q')
        self.assertEqual(t.wait(), 0, t.out.decode('utf-8', 'replace')[-1500:])
        t.read(0.5)
        self.assertIn(b'\033[?25h\033[?1049l', t.out)
        self.assertEqual(termios.tcgetattr(t.master), t.saved)   # raw mode is undone

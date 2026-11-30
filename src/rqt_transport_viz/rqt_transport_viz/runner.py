# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""Run ``transport_viz --watch --json`` and emit its documents; no threads."""
import json

from python_qt_binding.QtCore import QObject
from python_qt_binding.QtCore import QProcess
from python_qt_binding.QtCore import Signal
from ros2transport.api import find_binary
from ros2transport.api import rmw_error

MAX_LINE = 64 * 1024 * 1024     # bytes of one document
MAX_STDERR = 2000               # bytes kept of what the binary said last
TERM_MS = 3000                  # for the end after SIGTERM
KILL_MS = 1000


def arguments(domain=None, stats=False, every=False, interval=2):
    """Return the arguments of transport_viz."""
    argv = ['--watch', '--json', '--interval', str(interval)]
    if domain is not None:
        argv += ['--domain', str(domain)]
    if stats:
        argv.append('--stats')
    if every:
        argv.append('--all')
    return argv


class Runner(QObject):
    """One child process, and the documents it prints."""

    # the documents of one read, oldest first, and how many lines were none
    documents = Signal(list, int)
    # why the child ended, or could not be started; not emitted by stop()
    stopped = Signal(str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self._process = None
        self._buffer = bytearray()
        self._scanned = 0
        self._stderr = b''

    @property
    def running(self):
        """Return whether there is a child."""
        return self._process is not None

    @property
    def pid(self):
        """Return the pid of the child, or 0."""
        return int(self._process.processId()) if self._process is not None else 0

    def start(self, argv):
        """Replace the child by a new one."""
        self.stop()
        error = rmw_error()
        if error:
            self.stopped.emit(error)
            return
        binary = find_binary()
        if not binary:
            self.stopped.emit('cannot find transport_viz: is the workspace sourced?')
            return
        self._buffer = bytearray()
        self._scanned = 0
        self._stderr = b''
        process = QProcess(self)
        process.setStandardInputFile(QProcess.nullDevice())
        process.readyReadStandardOutput.connect(self._read)
        process.readyReadStandardError.connect(self._read_stderr)
        process.finished.connect(self._finished)
        process.errorOccurred.connect(self._error)
        self._process = process
        process.start(binary, argv)

    def stop(self):
        """End the child, by force if it does not end by itself, and wait for it."""
        process, self._process = self._process, None
        self._buffer = bytearray()
        self._scanned = 0
        if process is None:
            return
        process.blockSignals(True)
        if process.state() != QProcess.ProcessState.NotRunning:
            process.terminate()
            if not process.waitForFinished(TERM_MS):
                process.kill()
                process.waitForFinished(KILL_MS)
        process.deleteLater()

    def _end(self, why):
        self.stop()
        self.stopped.emit(why)

    def _read(self):
        if self._process is None:
            return
        self._buffer += bytes(self._process.readAllStandardOutput())
        documents, bad = [], 0
        # only what is new can hold a line feed
        end = self._buffer.rfind(b'\n', self._scanned)
        self._scanned = len(self._buffer)
        if end >= 0:
            lines = bytes(self._buffer[:end]).split(b'\n')
            del self._buffer[:end + 1]
            self._scanned = len(self._buffer)
            for line in lines:
                if not line.strip():
                    continue
                try:
                    documents.append(json.loads(line))
                except (ValueError, RecursionError):
                    bad += 1
        too_long = len(self._buffer) > MAX_LINE
        if documents or bad:
            self.documents.emit(documents, bad)
        # a receiver may have stopped or restarted the child
        if too_long and len(self._buffer) > MAX_LINE:
            self._end(f'a document of more than {MAX_LINE} bytes: stopped')

    def _read_stderr(self):
        if self._process is not None:
            self._stderr += bytes(self._process.readAllStandardError())
            self._stderr = self._stderr[-MAX_STDERR:]

    def _finished(self, code, status):
        if self._process is None:
            return
        self._read()            # a receiver may stop the child
        if self._process is None:
            return
        self._read_stderr()
        crashed = status == QProcess.ExitStatus.CrashExit
        why = 'transport_viz crashed' if crashed else f'transport_viz exited with {code}'
        said = self._stderr.decode(errors='replace').strip()
        self._end(f'{why}: {said}' if said else why)

    def _error(self, error):
        if self._process is not None and error == QProcess.ProcessError.FailedToStart:
            self._end(f'cannot run {self._process.program()}: {self._process.errorString()}')

# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Run ``transport_viz --watch --json`` and emit its documents; no threads.

And ``transport_viz doctor`` on one of them, for its report.
"""
import json

from fastdds_transport_viz_cli.api import find_binary
from fastdds_transport_viz_cli.api import rmw_error
from python_qt_binding.QtCore import QObject
from python_qt_binding.QtCore import QProcess
from python_qt_binding.QtCore import QTimer
from python_qt_binding.QtCore import Signal

MAX_LINE = 64 * 1024 * 1024     # bytes of one document
MAX_STDERR = 2000               # bytes kept of what the binary said last
TERM_MS = 3000                  # for the end after SIGTERM
KILL_MS = 1000
# for a report: one on a document of MAX_LINE bytes took 18 s (22 MB: 6 s), a slow host is allowed
# several times that
DOCTOR_MS = 120000
# the report on a document on stdin; --all: nothing of the document is left out again
DOCTOR = ['doctor', '--json', '--all', '-']
NOT_FOUND = 'cannot find transport_viz: is the workspace sourced?'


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
            self.stopped.emit(NOT_FOUND)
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


class Doctor(QObject):
    """
    The report of ``transport_viz doctor`` on a document, one child at a time.

    The binary groups the codes, rates them and counts their pairs, as on the command line.
    """

    # the report, or None and why there is none
    reported = Signal(object, str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self._process = None
        self._out = bytearray()
        self._stderr = b''
        self._next = None       # the document that waits for the child to end
        self._timer = QTimer(self)
        self._timer.setSingleShot(True)
        self._timer.timeout.connect(self._late)

    @property
    def running(self):
        """Return whether there is a child."""
        return self._process is not None

    def report(self, document):
        """Ask for the report on a document; while one is made, only the latest waits."""
        if self._process is not None:
            self._next = document
            return
        binary = find_binary()
        if not binary:
            self.reported.emit(None, NOT_FOUND)
            return
        try:
            # the doctor reads neither NaN nor Infinity: it would only say "not valid JSON"
            data = json.dumps(document, allow_nan=False).encode()
        except ValueError:
            self.reported.emit(
                None, 'no report: the document has a NaN or an Infinity, which is no JSON')
            return
        except (TypeError, RecursionError):
            self.reported.emit(None, 'cannot write the document')
            return
        self._out = bytearray()
        self._stderr = b''
        process = QProcess(self)
        process.readyReadStandardOutput.connect(self._read)
        process.readyReadStandardError.connect(self._read_stderr)
        process.finished.connect(self._finished)
        process.errorOccurred.connect(self._error)
        self._process = process
        process.start(binary, DOCTOR)
        process.write(data)
        process.closeWriteChannel()
        # not for a child that could not be started, which is reported by now
        if self._process is process:
            self._timer.start(DOCTOR_MS)

    def stop(self):
        """End the child and forget what waits; nothing is reported."""
        self._next = None
        self._close()

    def _close(self):
        self._timer.stop()
        process, self._process = self._process, None
        if process is None:
            return
        process.blockSignals(True)
        if process.state() != QProcess.ProcessState.NotRunning:
            process.kill()
            process.waitForFinished(KILL_MS)
        process.deleteLater()

    def _end(self, document, why):
        self._close()
        self.reported.emit(document, why)
        # a receiver may have asked again
        if self._next is not None and self._process is None:
            document, self._next = self._next, None
            self.report(document)

    def _read(self):
        if self._process is None:
            return
        self._out += bytes(self._process.readAllStandardOutput())
        if len(self._out) > MAX_LINE:
            self._end(None, f'a report of more than {MAX_LINE} bytes')

    def _read_stderr(self):
        if self._process is not None:
            self._stderr += bytes(self._process.readAllStandardError())
            self._stderr = self._stderr[-MAX_STDERR:]

    def _late(self):
        if self._process is not None:
            self._end(None, f'transport_viz doctor did not end in {DOCTOR_MS / 1000:g} s: stopped')

    def _finished(self, code, status):
        if self._process is None:
            return
        self._read()
        if self._process is None:
            return
        self._read_stderr()
        said = self._stderr.decode(errors='replace').strip()
        # 0, 1 and 2 are the verdict of the report
        if status == QProcess.ExitStatus.CrashExit or code not in (0, 1, 2):
            crashed = status == QProcess.ExitStatus.CrashExit
            why = 'transport_viz doctor ' + ('crashed' if crashed else f'exited with {code}')
            self._end(None, f'{why}: {said}' if said else why)
            return
        try:
            document = json.loads(bytes(self._out))
        except (ValueError, RecursionError):
            # an older binary without doctor says so, and exits with 2
            why = 'transport_viz doctor printed no report'
            self._end(None, f'{why}: {said}' if said else why)
            return
        self._end(document, '')

    def _error(self, error):
        if self._process is not None and error == QProcess.ProcessError.FailedToStart:
            self._end(
                None, f'cannot run {self._process.program()}: {self._process.errorString()}')

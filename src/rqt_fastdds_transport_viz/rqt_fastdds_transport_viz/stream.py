# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""Read ``/events`` of a ``transport_viz_web`` and emit its documents; no threads."""
import json

from python_qt_binding.QtCore import QObject
from python_qt_binding.QtCore import QTimer
from python_qt_binding.QtCore import QUrl
from python_qt_binding.QtCore import Signal
from python_qt_binding.QtNetwork import QNetworkAccessManager
from python_qt_binding.QtNetwork import QNetworkReply
from python_qt_binding.QtNetwork import QNetworkRequest

from rqt_fastdds_transport_viz.source import Events
from rqt_fastdds_transport_viz.source import is_merged
from rqt_fastdds_transport_viz.source import merged_message
from rqt_fastdds_transport_viz.source import number

RETRY_MS = 3000                 # before a new connection, when the stream asks for nothing else
RETRY_RANGE_MS = (200, 60000)   # of what a stream may ask for
# transport_viz_web writes a line every 15 s when it has no document
SILENT_MS = 45000
CONNECTING, CONNECTED = 'connecting', 'connected'
AGAIN = 'connecting again'


class Stream(QObject):
    """
    One connection to a stream of events, made again when it is lost.

    Like the Runner, with a state: a lost connection does not stop it.
    """

    # the documents of one read, oldest first, and how many events were none
    documents = Signal(list, int)
    # why this ended: it is no stream of documents, or the stream told its end; not emitted
    # by stop()
    stopped = Signal(str)
    # CONNECTING, CONNECTED, or why there is no connection, until a new one is made
    state = Signal(str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self._manager = QNetworkAccessManager(self)
        self._url = None
        self._reply = None
        self._events = Events()
        self._connected = False
        self._warned = False    # a status said the host is not current, until the next document
        self._last = None       # the id of the last document
        self._retry_ms = RETRY_MS
        self._again = QTimer(self)
        self._again.setSingleShot(True)
        self._again.timeout.connect(self._connect)
        self._silent = QTimer(self)
        self._silent.setSingleShot(True)
        self._silent.timeout.connect(lambda: self._lost(f'nothing for {SILENT_MS / 1000:g} s'))

    @property
    def running(self):
        """Return whether there is a connection, or will be one."""
        return self._url is not None

    def start(self, url):
        """Replace the connection by one to a URL."""
        self.stop()
        self._url = url
        self._last = None
        self._retry_ms = RETRY_MS
        self._connect()
        self.state.emit(CONNECTING)

    def stop(self):
        """End the connection, and make no new one."""
        self._url = None
        self._again.stop()
        self._close()

    def _close(self):
        self._silent.stop()
        reply, self._reply = self._reply, None
        if reply is not None:
            # not blockSignals(): abort() ends the connection with a signal of the reply
            reply.readyRead.disconnect(self._read)
            reply.finished.disconnect(self._finished)
            # one that failed has ended, and Qt warns of an abort() of it
            if reply.isRunning() and reply.error() == QNetworkReply.NetworkError.NoError:
                reply.abort()
            reply.deleteLater()

    def _end(self, why):
        self.stop()
        self.stopped.emit(why)

    def _lost(self, why):
        self._close()
        self._again.start(self._retry_ms)
        self.state.emit(f'{why}; {AGAIN}')

    def _connect(self):
        request = QNetworkRequest(QUrl(self._url))
        request.setRawHeader(b'Accept', b'text/event-stream')
        request.setRawHeader(b'Cache-Control', b'no-store')
        # the same with Qt 5 as with Qt 6
        request.setAttribute(
            QNetworkRequest.Attribute.RedirectPolicyAttribute,
            QNetworkRequest.RedirectPolicy.NoLessSafeRedirectPolicy)
        self._events = Events()
        self._connected = False
        self._warned = False
        reply = self._manager.get(request)
        # bound what Qt buffers ahead of _read: unbounded, Qt keeps reading a stream that is not
        # consumed and the server never sees the client fall behind (#559)
        reply.setReadBufferSize(1 << 20)
        reply.readyRead.connect(self._read)
        reply.finished.connect(self._finished)
        self._reply = reply
        self._silent.start(SILENT_MS)

    def _is_stream(self):
        """Return whether the answer is a stream of events; if not, this ends."""
        reply = self._reply
        status = reply.attribute(QNetworkRequest.Attribute.HttpStatusCodeAttribute)
        kind = str(reply.header(QNetworkRequest.KnownHeaders.ContentTypeHeader) or '')
        if status is None:              # no answer
            return True
        if status == 200 and kind.lower().startswith('text/event-stream'):
            if not self._connected:
                self._connected = True
                self.state.emit(CONNECTED)
            return self._reply is reply     # a receiver may stop this
        if status == 404 and '/hosts/' in (self._url or ''):
            # the merge server answers so until its first poll of that host: not final
            self._lost('HTTP 404: the merge server may not have polled this host yet')
            return False
        # as a browser does: a wrong address is not asked again, and its answer is not read
        self._end(f'no stream of events: HTTP {status}'
                  + (f', {kind}' if status == 200 else ''))
        return False

    def _base(self):
        """Return the server of the URL, for the URL of a host to show."""
        url = self._url or ''
        if '/hosts/' in url:
            return url[:url.index('/hosts/')]
        url = url.rpartition('/')[0]
        return url[:-len('/merged')] if url.endswith('/merged') else url

    def _known(self, ident):
        """Return whether a document is the one before it, by the number web/serve.py gives it."""
        ident = number(ident)
        # it sends its latest document again to a new connection, as web/app.js knows
        known = ident is not None and ident == self._last
        self._last = ident if ident is not None else self._last
        return known

    def _read(self):
        if self._reply is None or not self._is_stream():
            return
        reply = self._reply
        self._silent.start(SILENT_MS)
        try:
            events = self._events.feed(bytes(self._reply.readAll()))
        except ValueError as e:
            self._end(f'{e}: stopped')
            return
        if self._events.retry is not None:
            low, high = RETRY_RANGE_MS
            self._retry_ms = min(max(self._events.retry, low), high)
        documents, bad, said, warned = [], 0, None, None
        for name, data, ident in events:
            if name == 'document' and self._known(ident):
                continue
            try:
                value = json.loads(data)
            except (ValueError, RecursionError):
                bad += name == 'document'
                continue
            if name == 'document' and is_merged(value):
                said = merged_message(value, self._base())
                break
            if name == 'document':
                documents.append(value)
                warned = None
            elif name == 'status' and isinstance(value, dict):
                state = value.get('state')
                if state == 'ended':
                    # e.g. that its transport_viz exited: the end, as for web/app.js
                    said = str(value.get('message') or state)
                    break
                message = str(value.get('message') or state or 'the server sent a status')
                # stale, unreachable, or unknown or none: the last document stays, not current
                warned = f'{message} ({state or "unknown"}; not current)'
        if documents or bad:
            self.documents.emit(documents, bad)
        if documents and self._warned and warned is None:
            self._warned = False
            self.state.emit(CONNECTED)
        if warned is not None and said is None:
            self._warned = True
            self.state.emit(warned)
        if said is not None and self._reply is reply:   # a receiver may stop this
            self._end(said)

    def _finished(self):
        if self._reply is None:
            return
        self._read()
        if self._reply is None:
            return
        failed = self._reply.error() != QNetworkReply.NetworkError.NoError
        self._lost(self._reply.errorString() if failed else 'the stream ended')

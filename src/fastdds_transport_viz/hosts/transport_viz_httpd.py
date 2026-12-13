# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
HTTP pieces shared by the web server and the hosts server: stream, SSE and JSON replies.

Standard library only. It is installed next to transport_viz_web and transport_viz_hosts,
which import it from their own directory.
"""
import ipaddress
import json
import threading


class Stream:
    """Latest document plus a condition variable for SSE subscribers."""

    def __init__(self):
        self.latest = None
        self.seq = 0
        self.ended = None          # message once the producer has stopped
        self.doc_seq = 0           # seq of the document in ``latest``
        self.status = None         # a host state to tell subscribers (dict), or None
        self.status_seq = 0        # counts the status changes
        self.listeners = 0         # subscribers inside serve_event_stream
        self.cond = threading.Condition()

    def push(self, doc):
        with self.cond:
            self.latest = doc
            self.seq += 1
            self.doc_seq = self.seq
            self.status = None
            self.status_seq += 1
            self.cond.notify_all()

    def set_status(self, status, keep_document):
        """Tell the subscribers a host state; the document stays only if ``keep_document``."""
        with self.cond:
            if not keep_document:
                self.latest = None
            self.status = status
            self.status_seq += 1
            self.seq += 1
            self.cond.notify_all()

    def snapshot(self):
        """Return (status, status_seq, latest, doc_seq) as one consistent set."""
        with self.cond:
            return self.status, self.status_seq, self.latest, self.doc_seq

    def end(self, message, drain=0):
        """Mark the stream ended; wait up to ``drain`` s until subscribers have been told."""
        with self.cond:
            self.ended = message
            self.cond.notify_all()
            self.cond.wait_for(lambda: self.listeners == 0, drain)

    def listen(self, delta):
        with self.cond:
            self.listeners += delta
            self.cond.notify_all()

    def wait(self, seen_seq, timeout):
        """Block until a newer document exists or the stream ended; return (seq, latest, ended)."""
        with self.cond:
            self.cond.wait_for(lambda: self.seq != seen_seq or self.ended is not None, timeout)
            return self.seq, self.latest, self.ended


def is_loopback(bind):
    """Return True for localhost and loopback addresses; a name that is neither is not trusted."""
    if bind.lower().rstrip('.') == 'localhost':
        return True
    try:
        return ipaddress.ip_address(bind.split('%', 1)[0]).is_loopback
    except ValueError:
        return False


def bind_warning(prog, bind):
    """Return the warning for a --bind that is not a loopback address."""
    return (f'{prog}: warning: listening on {bind}, which is not a loopback address; '
            'the server has no authentication, so anyone who can reach it reads the documents')


def send_json(handler, doc):
    """Answer 200 with ``doc`` as JSON that no cache keeps."""
    body = json.dumps(doc).encode()
    handler.send_response(200)
    handler.send_header('Content-Type', 'application/json')
    handler.send_header('Content-Length', str(len(body)))
    handler.send_header('Cache-Control', 'no-store')
    handler.end_headers()
    handler.wfile.write(body)


def send_sse(handler, event, data, event_id=None):
    """Write one Server-Sent Event, with ``id:`` when ``event_id`` is given."""
    head = f'id: {event_id}\n' if event_id is not None else ''
    handler.wfile.write(f'{head}event: {event}\ndata: {json.dumps(data)}\n\n'.encode())
    handler.wfile.flush()


def serve_event_stream(handler, stream):
    """Answer an /events request: the latest document, then every new one, until the end."""
    handler.send_response(200)
    handler.send_header('Content-Type', 'text/event-stream')
    handler.send_header('Cache-Control', 'no-store')
    handler.send_header('Connection', 'keep-alive')
    handler.end_headers()
    # Reconnect a second after a lost connection instead of the browser's default
    # (3 s in Chrome): the viewer sits next to the system it watches, and the
    # banner is worth clearing quickly.
    handler.wfile.write(b'retry: 1000\n\n')
    handler.wfile.flush()
    seen = 0
    seen_status = 0
    seen_doc = 0
    stream.listen(1)
    try:
        while True:
            seq, _, ended = stream.wait(seen, timeout=15)
            sent = False
            if seq != seen:
                seen = seq      # always advance, or wait() would return at once again
                status, status_seq, latest, doc_seq = stream.snapshot()
                if latest is not None and doc_seq != seen_doc:
                    seen_doc = doc_seq
                    # the id is the document's number in this server's stream: the
                    # viewer's history counts the documents a slow client skipped
                    # by its gaps, and a restarted server by its going down (#218)
                    send_sse(handler, 'document', latest, doc_seq)
                    sent = True
                if status is not None and status_seq != seen_status:
                    send_sse(handler, 'status', status)
                    sent = True
                seen_status = status_seq
            if not sent and ended is None:
                handler.wfile.write(b': keep-alive\n\n')   # comment line keeps proxies awake
                handler.wfile.flush()
            if ended is not None:
                send_sse(handler, 'status', {'state': 'ended', 'message': ended})
                return
    except (BrokenPipeError, ConnectionResetError):
        return   # client went away
    finally:
        stream.listen(-1)   # after the ended status is out: lets end() return

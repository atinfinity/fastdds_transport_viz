# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""A server on the loopback that answers as the tests say, e.g. as ``/events`` does; no Qt."""
import http.server
import json
import threading
import time


def head(handler, status=200, kind='text/event-stream'):
    handler.send_response(status)
    handler.send_header('Content-Type', kind)
    handler.end_headers()


def write(handler, data):
    handler.wfile.write(data)
    handler.wfile.flush()


def event(handler, name, data, number=None):
    """Write an event as web/serve.py does."""
    start = f'id: {number}\n' if number is not None else ''
    write(handler, f'{start}event: {name}\ndata: {json.dumps(data)}\n\n'.encode())


class Server:
    """
    Call ``answer(handler, n)`` for a request; ``wait()`` in it holds it.

    n is ``number()``, or else that of the request, from 0. Qt itself sends a request again
    when a connection is closed before it read the answer, so the n of the requests is not
    the n of the connections of a client (#439).
    """

    def __init__(self, answer, number=None):
        self.requests = []
        self.log = []   # TEMPORARY (#439)
        self.t0 = time.monotonic()
        self._end = threading.Event()
        outer = self

        class Handler(http.server.BaseHTTPRequestHandler):

            def log_message(self, *args):
                pass

            def do_GET(self):  # noqa: N802
                outer.requests.append(self.path)
                outer.log.append((round(time.monotonic() - outer.t0, 3), self.path,
                                  self.client_address[1], self.headers.get('Connection')))
                try:
                    answer(self, number() if number else len(outer.requests) - 1)
                except (BrokenPipeError, ConnectionResetError):
                    pass

        self._server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        self._server.daemon_threads = True
        self.url = 'http://127.0.0.1:%d' % self._server.server_address[1]
        threading.Thread(target=self._server.serve_forever, daemon=True).start()

    def wait(self, seconds=60):
        """Keep the connection of a request until the server is closed."""
        self._end.wait(seconds)

    def close(self):
        self._end.set()
        self._server.shutdown()
        self._server.server_close()

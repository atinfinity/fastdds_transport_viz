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
    # HTTP/1.1 like serve.py, and the end of the answer is the end of the connection: Qt
    # sends a request again when a connection it may keep is closed under it (#439)
    handler.send_header('Connection', 'close')
    handler.end_headers()


def write(handler, data):
    handler.wfile.write(data)
    handler.wfile.flush()


def event(handler, name, data, number=None):
    """Write an event as web/serve.py does."""
    start = f'id: {number}\n' if number is not None else ''
    write(handler, f'{start}event: {name}\ndata: {json.dumps(data)}\n\n'.encode())


class Server:
    """Call ``answer(handler, n)`` for the n-th request, from 0; ``wait()`` in it holds it."""

    def __init__(self, answer):
        self.requests = []
        self.log = []   # TEMPORARY (#439)
        self.t0 = time.monotonic()
        self._end = threading.Event()
        outer = self

        class Handler(http.server.BaseHTTPRequestHandler):

            protocol_version = 'HTTP/1.1'

            def log_message(self, *args):
                pass

            def do_GET(self):  # noqa: N802
                outer.requests.append(self.path)
                outer.log.append((round(time.monotonic() - outer.t0, 3), self.path,
                                  self.client_address[1], self.headers.get('Connection')))
                try:
                    answer(self, len(outer.requests) - 1)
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

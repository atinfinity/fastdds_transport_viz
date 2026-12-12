# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""A fake transport_viz agent for the tests of transport_viz_hosts."""
import http.server
import json
import pathlib
import socket
import threading
import time

try:
    import jsonschema
except ImportError:  # the schema check is skipped where jsonschema is not installed
    jsonschema = None

FIXTURES = pathlib.Path(__file__).resolve().parent / 'fixtures' / 'hosts'
SCHEMA = pathlib.Path(__file__).resolve().parents[3] / 'schema' / 'transport_viz_hosts.schema.json'


def check_schema(merged):
    """Validate ``merged`` against the merged schema (skipped without jsonschema)."""
    if jsonschema is None:
        return
    validator = (getattr(jsonschema, 'Draft202012Validator', None) or
                 jsonschema.validators.validator_for(
                     {'$schema': 'http://json-schema.org/draft-07/schema#'}))
    validator(json.loads(SCHEMA.read_text())).validate(merged)


def document(name, fixture):
    """Return the fixture document as the agent called ``name`` would serve it."""
    doc = json.loads((FIXTURES / fixture).read_text())
    doc['agent'] = {'name': name, 'boot_id': 'boot-' + name}
    return doc


class Agent:
    """
    A fake agent on 127.0.0.1: answers /latest.json the way serve.py does.

    ``doc`` can be replaced with ``set_document``, the clock header is shifted by ``skew_ns``
    (change it with ``set_skew``), and ``stop`` / ``start`` take the agent down and bring it
    back on the same port.
    """

    def __init__(self, doc, status=200, time_header=True, delay=0.0, skew_ns=0):
        self.doc = doc
        self.status = status
        self.time_header = time_header
        self.delay = delay
        self.skew_ns = skew_ns
        self.hits = 0
        self.connections = []
        self.server = None
        self.port = 0
        self.start()
        self.url = 'http://127.0.0.1:%d' % self.port

    def set_document(self, doc):
        self.doc = doc

    def set_skew(self, skew_ns):
        self.skew_ns = skew_ns

    def start(self):
        agent = self

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = 'HTTP/1.1'

            def setup(self):
                super().setup()
                agent.connections.append(self.connection)

            def do_GET(self):
                agent.hits += 1
                time.sleep(agent.delay)
                ok = agent.status == 200
                body = json.dumps(agent.doc).encode() if ok else b'no document yet'
                try:
                    self.send_response(agent.status)
                    self.send_header('Content-Type', 'application/json')
                    self.send_header('Content-Length', str(len(body)))
                    if agent.time_header:
                        self.send_header('X-Transport-Viz-Time-Ns',
                                         str(time.time_ns() + agent.skew_ns))
                    self.end_headers()
                    self.wfile.write(body)
                except OSError:
                    pass

            def log_message(self, *args):
                pass

        self.server = http.server.ThreadingHTTPServer(('127.0.0.1', self.port), Handler)
        self.server.daemon_threads = True
        self.port = self.server.server_address[1]
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def stop(self):
        if self.server is not None:
            self.server.shutdown()
            self.server.server_close()
            self.server = None
            for conn in self.connections:   # keep-alive connections go down too
                try:
                    conn.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass
            self.connections = []

    def close(self):
        self.stop()

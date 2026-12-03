# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The stream of a server on the loopback: its documents, a lost connection, what is none."""
import json
import pathlib
import re
import socket
import subprocess
import sys

import need_qt as qt
import pytest
from rqt_transport_viz import source
from rqt_transport_viz import stream as module
from rqt_transport_viz.stream import Stream
from sse_server import event
from sse_server import head
from sse_server import Server
from sse_server import write

assert qt.APP                   # the network needs an application

ROOT = pathlib.Path(__file__).resolve().parents[3]
SERVE = ROOT / 'web' / 'serve.py'
SAMPLE = ROOT / 'web' / 'sample' / 'sample.json'


@pytest.fixture
def serve():
    """Return a function that starts a server with an answer."""
    servers = []

    def start(answer):
        servers.append(Server(answer))
        return servers[-1]

    yield start
    for server in servers:
        server.close()


@pytest.fixture
def seen():
    """Return a stream and what it emitted."""
    s = Stream()
    s.got, s.bad, s.why, s.states = [], [], [], []
    s.documents.connect(lambda d, bad: (s.got.extend(d), s.bad.append(bad)))
    s.stopped.connect(s.why.append)
    s.state.connect(s.states.append)
    yield s
    s.stop()


def test_documents(serve, seen):
    def answer(handler, n):
        head(handler)
        write(handler, b'retry: 1000\n\n')
        event(handler, 'document', {'a': 1}, 1)
        write(handler, b': keep-alive\n\n')
        event(handler, 'document', {'b': 'あ'}, 2)
        server.wait()

    server = serve(answer)
    assert not seen.running
    seen.start(server.url + '/events')
    assert seen.running and seen.states == ['connecting']
    qt.wait_until(lambda: len(seen.got) == 2)
    assert seen.got == [{'a': 1}, {'b': 'あ'}]
    assert seen.states == ['connecting', 'connected']
    assert seen.running and not seen.why and sum(seen.bad) == 0
    assert server.requests == ['/events']


def test_an_event_that_is_no_document(serve, seen):
    def answer(handler, n):
        head(handler)
        write(handler, b'event: document\ndata: {"a"\n\nevent: other\ndata: x\n\n')
        event(handler, 'document', {'b': 2})
        server.wait()

    server = serve(answer)
    seen.start(server.url)
    qt.wait_until(lambda: seen.got)
    assert seen.got == [{'b': 2}] and sum(seen.bad) == 1


def test_a_lost_connection_is_made_again(serve, seen):
    def answer(handler, n):
        head(handler)
        write(handler, b'retry: 250\n\n')
        event(handler, 'document', {'n': n})
        if n == 2:
            server.wait()

    server = serve(answer)
    seen.start(server.url)
    qt.wait_until(lambda: len(seen.got) == 3)
    assert seen.got == [{'n': 0}, {'n': 1}, {'n': 2}]
    lost = 'the stream ended; connecting again'
    assert seen.states == ['connecting', 'connected', lost, 'connected', lost, 'connected']
    assert seen.running and not seen.why


def test_the_end_that_the_stream_tells(serve, seen):
    def answer(handler, n):
        head(handler)
        event(handler, 'document', {'n': n})
        event(handler, 'status', {'state': 'ended', 'message': 'transport_viz exited with code 1'})

    server = serve(answer)
    seen.start(server.url)
    qt.wait_until(lambda: len(seen.states) == 3)
    assert seen.states[2] == 'transport_viz exited with code 1; connecting again'
    assert seen.got == [{'n': 0}] and seen.running


def test_the_interval_is_bounded(serve, seen, monkeypatch):
    def answer(handler, n):
        head(handler)
        write(handler, b'retry: 0\n\n' if n == 0 else b'retry: 99999999\n\n')
        event(handler, 'document', {'n': n})

    monkeypatch.setattr(module, 'RETRY_RANGE_MS', (300, 400))
    server = serve(answer)
    seen.start(server.url)
    qt.wait_until(lambda: len(seen.states) == 3)
    assert seen._again.interval() == 300
    qt.wait_until(lambda: len(seen.states) == 5)
    assert seen._again.interval() == 400


def test_no_server(seen, monkeypatch):
    monkeypatch.setattr(module, 'RETRY_MS', 100)
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        port = s.getsockname()[1]
    seen.start(f'http://127.0.0.1:{port}/events')
    qt.wait_until(lambda: len(seen.states) == 4)
    assert seen.states[0] == 'connecting'
    assert all(s.endswith('; connecting again') for s in seen.states[1:])
    assert 'connected' not in seen.states
    assert seen.running and not seen.why and not seen.got
    seen.stop()
    assert not seen.running
    count = len(seen.states)
    for _ in range(40):
        qt.wait_until(lambda: True)
        qt.APP.processEvents()
    assert len(seen.states) == count


def test_a_server_that_comes_back(serve, seen, monkeypatch):
    monkeypatch.setattr(module, 'RETRY_MS', 100)
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        port = s.getsockname()[1]
    seen.start(f'http://127.0.0.1:{port}/events')
    qt.wait_until(lambda: len(seen.states) == 2)

    def answer(handler, n):
        head(handler)
        event(handler, 'document', {'back': True})
        server.wait()

    server = serve(answer)
    # the port of the server instead
    seen._url = server.url + '/events'
    qt.wait_until(lambda: seen.got)
    assert seen.got == [{'back': True}] and seen.states[-1] == 'connected'


@pytest.mark.parametrize('status, kind, why', [
    (404, 'text/html', 'no stream of events: HTTP 404'),
    (503, 'text/event-stream', 'no stream of events: HTTP 503'),
    (200, 'text/html; charset=utf-8',
     'no stream of events: HTTP 200, text/html; charset=utf-8'),
])
def test_no_stream(serve, seen, status, kind, why):
    def answer(handler, n):
        head(handler, status, kind)
        write(handler, b'event: document\ndata: {"a": 1}\n\n')

    server = serve(answer)
    seen.start(server.url)
    qt.wait_until(lambda: seen.why)
    assert seen.why == [why]
    assert not seen.running and not seen.got
    assert seen.states == ['connecting']
    assert len(server.requests) == 1


def test_a_redirect_is_followed(serve, seen):
    def answer(handler, n):
        if handler.path == '/old':
            handler.send_response(302)
            handler.send_header('Location', '/events')
            handler.end_headers()
            return
        head(handler)
        event(handler, 'document', {'a': 1})
        server.wait()

    server = serve(answer)
    seen.start(server.url + '/old')
    qt.wait_until(lambda: seen.got)
    assert server.requests == ['/old', '/events']


def test_an_event_that_is_too_long(serve, seen, monkeypatch):
    def answer(handler, n):
        head(handler)
        event(handler, 'document', {'a': 1})
        write(handler, b'data: ' + b'x' * 5000)
        server.wait()

    monkeypatch.setattr(source, 'MAX_EVENT', 1000)
    server = serve(answer)
    seen.start(server.url)
    qt.wait_until(lambda: seen.why)
    assert seen.why == ['an event of more than 1000 bytes: stopped']
    assert not seen.running


def test_a_silent_server(serve, seen, monkeypatch):
    def answer(handler, n):
        head(handler)
        event(handler, 'document', {'n': n})
        server.wait()

    monkeypatch.setattr(module, 'SILENT_MS', 300)
    server = serve(answer)
    seen.start(server.url)
    qt.wait_until(lambda: len(seen.got) == 2)
    assert seen.states[:4] == [
        'connecting', 'connected', 'nothing for 0.3 s; connecting again', 'connected']


def test_stop_ends_the_connection(serve, seen):
    over = []

    def answer(handler, n):
        head(handler)
        try:
            for i in range(2000):
                event(handler, 'document', {'i': i})
                server.wait(0.01)
        except (BrokenPipeError, ConnectionResetError):
            over.append(True)

    server = serve(answer)
    seen.start(server.url)
    qt.wait_until(lambda: seen.got)
    seen.stop()
    count = len(seen.got)
    qt.wait_until(lambda: over)
    assert len(seen.got) == count and not seen.why and not seen.running


def test_a_receiver_that_stops_it(serve, seen):
    def answer(handler, n):
        head(handler)
        event(handler, 'document', {'a': 1})
        event(handler, 'document', {'a': 2})

    server = serve(answer)
    seen.documents.connect(lambda d, bad: seen.stop())
    seen.start(server.url)
    qt.wait_until(lambda: seen.got)
    for _ in range(40):
        qt.wait_until(lambda: True)
        qt.APP.processEvents()
    assert not seen.running and len(server.requests) == 1
    assert seen.states == ['connecting', 'connected']


@pytest.mark.skipif(not (SERVE.is_file() and SAMPLE.is_file()), reason='no web/ here')
def test_transport_viz_web(tmp_path, seen):
    """The events of the real server, with a script as its transport_viz."""
    document = json.loads(SAMPLE.read_text())
    (tmp_path / 'line').write_text(json.dumps(document) + '\n')
    fake = tmp_path / 'fake_transport_viz'
    fake.write_text(
        f'#!{sys.executable}\nimport sys, time\n'
        f'line = open({str(tmp_path / "line")!r}).read()\n'
        'for _ in range(3):\n    sys.stdout.write(line)\n    sys.stdout.flush()\n'
        '    time.sleep(0.3)\nsys.exit(3)\n')
    fake.chmod(0o755)
    server = subprocess.Popen(
        [sys.executable, str(SERVE), '--port', '0', '--transport-viz', str(fake)],
        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    try:
        base = re.search(r'listening on (http://[^/]+)/', server.stdout.readline()).group(1)
        seen.start(source.events_url(base))
        qt.wait_until(lambda: len(seen.got) >= 2)
        assert seen.got[0] == seen.got[1] == document
        # its transport_viz ends, and it says so before it ends itself
        qt.wait_until(lambda: len(seen.states) >= 3)
        assert seen.states[:3] == [
            'connecting', 'connected', 'transport_viz exited with code 3; connecting again']
        assert seen.running
    finally:
        server.kill()
        server.wait()
        server.stdout.close()

# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The stream of a server on the loopback: its documents, a lost connection, what is none."""
import json
import pathlib
import re
import socket
import subprocess
import sys
import time

import need_qt as qt
import pytest
from rqt_fastdds_transport_viz import source
from rqt_fastdds_transport_viz import stream as module
from rqt_fastdds_transport_viz.stream import AGAIN
from rqt_fastdds_transport_viz.stream import CONNECTING
from rqt_fastdds_transport_viz.stream import Stream
from sse_server import event
from sse_server import head
from sse_server import Server
from sse_server import write

assert qt.APP                   # the network needs an application

ROOT = pathlib.Path(__file__).resolve().parents[3]
SERVE = ROOT / 'web' / 'serve.py'
SAMPLE = ROOT / 'web' / 'sample' / 'sample.json'


@pytest.fixture
def serve(seen):
    """Return a function that starts a server with an answer to the n-th connection of seen."""
    servers = []

    def start(answer):
        # start() connects before it says so
        servers.append(Server(answer, lambda: max(connections(seen) - 1, 0)))
        return servers[-1]

    yield start
    for server in servers:
        server.close()


def connections(stream):
    """Return how many times a stream connected; Qt may send more requests (#439)."""
    return sum(s == CONNECTING or s.endswith(AGAIN) for s in list(stream.states))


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
    assert set(server.requests) == {'/events'}      # Qt may send it again (#439)


def test_a_document_over_the_read_buffer_comes_through(serve, seen):
    big = {'a': 'x' * (2 << 20)}

    def answer(handler, n):
        head(handler)
        event(handler, 'document', big, 1)
        server.wait()

    server = serve(answer)
    seen.start(server.url + '/events')
    qt.wait_until(lambda: len(seen.got) == 1, timeout=30)
    assert seen.got == [big] and sum(seen.bad) == 0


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


@pytest.mark.parametrize('status, why', [
    ({'state': 'ended', 'message': 'transport_viz exited with code 1'},
     'transport_viz exited with code 1'),
    ({'state': 'ended'}, 'ended'),
])
def test_the_end_that_the_stream_tells(serve, seen, monkeypatch, status, why):
    def answer(handler, n):
        head(handler)
        write(handler, b'retry: 200\n\n')
        event(handler, 'document', {'n': n})
        event(handler, 'status', status)
        event(handler, 'document', {'late': n})

    server = serve(answer)
    seen.start(server.url)
    qt.wait_until(lambda: seen.why)
    # as the page of transport_viz_web: this is the end, and the reason stays
    assert seen.why == [why] and not seen.running
    assert seen.got == [{'n': 0}]
    qt.APP.processEvents()
    time.sleep(0.6)                 # more than the interval
    qt.APP.processEvents()
    assert seen.states == ['connecting', 'connected'] and seen.why == [why]


@pytest.mark.parametrize('state', ['stale', 'unreachable', 'something_new', None])
def test_a_status_that_is_not_the_end_is_a_warning(serve, seen, state):
    def answer(handler, n):
        head(handler)
        write(handler, b'retry: 200\n\n')
        event(handler, 'document', {'n': 1})
        event(handler, 'status', {'state': state, 'message': 'host is down'})
        time.sleep(0.3)
        event(handler, 'document', {'n': 2})
        server.wait()

    server = serve(answer)
    seen.start(server.url + '/hosts/a/events')
    qt.wait_until(lambda: len(seen.got) == 2)
    # the stream stays open, the document stays, and the next document clears the warning
    assert seen.got == [{'n': 1}, {'n': 2}] and not seen.why and seen.running
    assert seen.states == ['connecting', 'connected',
                           f'host is down ({state or "unknown"}; not current)', 'connected']


def test_404_of_a_host_is_asked_again(serve, seen, monkeypatch):
    monkeypatch.setattr(module, 'RETRY_MS', 200)

    def answer(handler, n):
        if n < 2:
            head(handler, 404, 'text/plain')
            write(handler, b'not found')
            return
        head(handler)
        event(handler, 'document', {'n': n})
        server.wait()

    server = serve(answer)
    seen.start(server.url + '/hosts/a/events')
    qt.wait_until(lambda: seen.got, timeout=30)
    assert seen.got and not seen.why and seen.running
    assert any('may not have polled this host yet' in s for s in seen.states)


def test_the_latest_document_again(serve, seen):
    """web/serve.py sends its latest document to every new connection, with its number."""
    def answer(handler, n):
        head(handler)
        write(handler, b'retry: 200\n\n')
        if n < 3:
            event(handler, 'document', {'n': 7}, 7)
        elif n == 3:
            event(handler, 'document', {'n': 7}, 7)
            event(handler, 'document', {'n': 8}, 8)
            write(handler, b'event: document\ndata: {"n": 8\n\n')        # the same id
        elif n == 4:
            event(handler, 'document', {'n': 1}, 1)     # a server that started again
        else:
            event(handler, 'document', {'n': 1}, 1)
            event(handler, 'document', {'none': 1})     # the id of the one before
            write(handler, b'id: x\nevent: document\ndata: {"x": 1}\n\n' * 2)
            server.wait()

    server = serve(answer)
    seen.start(server.url)
    qt.wait_until(lambda: len(seen.got) == 5)
    assert connections(seen) == 6
    assert seen.got == [{'n': 7}, {'n': 8}, {'n': 1}, {'x': 1}, {'x': 1}]
    assert sum(seen.bad) == 0
    # a start is from the start
    seen.start(server.url)
    qt.wait_until(lambda: len(seen.got) == 8)
    assert seen.got[5:] == [{'n': 1}, {'x': 1}, {'x': 1}]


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


@pytest.mark.parametrize('status', [404, 500])
def test_no_stream_that_does_not_end(serve, seen, capfd, monkeypatch, status):
    """Its answer is not read: Qt would keep all of it."""
    sent = []

    def answer(handler, n):
        head(handler, status, 'text/plain')
        try:
            while not server._end.is_set() and len(sent) < 20000:   # 1.3 GB
                handler.wfile.write(b'x' * 65536)
                sent.append(1)
        except OSError:
            pass
        sent.append(None)

    monkeypatch.setattr(module, 'RETRY_MS', 100)
    server = serve(answer)
    seen.start(server.url)
    qt.wait_until(lambda: seen.why)
    assert seen.why == [f'no stream of events: HTTP {status}'] and not seen.running
    # the connection is closed, so the server cannot write
    qt.wait_until(lambda: sent and sent[-1] is None)
    assert len(sent) < 2000
    qt.APP.processEvents()
    time.sleep(0.3)
    qt.APP.processEvents()
    assert seen.states == ['connecting'] and len(seen.why) == 1
    assert 'QNetworkReply' not in capfd.readouterr().err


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
    assert list(dict.fromkeys(server.requests)) == ['/old', '/events']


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
    assert not seen.running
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
        # the server adds who produced the documents (#552); the rest passes through as it is

        def without_agent(docs):
            agents = [got['agent'] for got in docs]
            assert all(a == agents[0] for a in agents) and set(agents[0]) == {'name', 'boot_id'}
            return [{k: v for k, v in got.items() if k != 'agent'} for got in docs]

        assert without_agent(seen.got[:2]) == [document] * 2
        # its transport_viz ends, and it says so before it ends itself: the end here too
        qt.wait_until(lambda: seen.why)
        assert seen.why == ['transport_viz exited with code 3'] and not seen.running
        # each document once, although the fake wrote the same line
        assert without_agent(seen.got) == [document] * 3
        server.wait(10)
        qt.APP.processEvents()
        assert seen.states == ['connecting', 'connected']
    finally:
        server.kill()
        server.wait()
        server.stdout.close()


@pytest.mark.parametrize(('path', 'prefix'), [
    ('/events', ''), ('/merged/events', ''), ('/viz/merged/events', '/viz')])
def test_a_merged_document_ends_the_stream_with_the_hosts(serve, seen, path, prefix):
    merged = json.loads((pathlib.Path(__file__).parent / 'fixtures' / 'a.merged.json').read_text())

    def answer(handler, n):
        head(handler)
        event(handler, 'document', merged, 1)
        server.wait()

    server = serve(answer)
    seen.start(server.url + path)
    qt.wait_until(lambda: seen.why)
    assert seen.got == [] and not seen.running
    assert 'hosts: pc, jetson' in seen.why[0]
    assert f'{server.url}{prefix}/hosts/<id>/' in seen.why[0]


def test_a_host_of_a_merge_server_is_read(serve, seen):
    def answer(handler, n):
        head(handler)
        event(handler, 'document', {'a': 1}, 1)
        server.wait()

    server = serve(answer)
    seen.start(source.events_url(server.url + '/hosts/x'))
    qt.wait_until(lambda: seen.got)
    assert seen.got == [{'a': 1}] and set(server.requests) == {'/hosts/x/events'}

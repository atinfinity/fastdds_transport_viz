# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""transport_viz_hosts as a server (no --json): API, SSE, states, clock, bind and signals."""
import copy
import http.client
import json
import pathlib
import shutil
import signal
import socket
import subprocess
import sys
import threading
import time

from hosts_agents import Agent, check_schema, document
import pytest

PKG = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = PKG / 'hosts' / 'transport_viz_hosts.py'
DEADLINE = 15.0     # generous: CI runners are loaded and the polls are 0.1 s apart


def wait_for(predicate, what, deadline=DEADLINE):
    """Poll ``predicate`` until it returns something true; fail with ``what`` otherwise."""
    end = time.monotonic() + deadline
    while True:
        value = predicate()
        if value:
            return value
        if time.monotonic() > end:
            pytest.fail('timed out waiting for ' + what)
        time.sleep(0.05)


class Server:
    """A transport_viz_hosts process serving on a free port."""

    def __init__(self, urls, *extra, bind=None, script=SCRIPT):
        args = [sys.executable, str(script), '--port', '0', '--poll', '0.1']
        if bind:
            args += ['--bind', bind]
        for url in urls:
            args += ['--agent', url]
        self.proc = subprocess.Popen(args + list(extra), stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE, text=True)
        self.errors = []
        threading.Thread(target=self._drain_stderr, daemon=True).start()
        line = []
        reader = threading.Thread(target=lambda: line.append(self.proc.stdout.readline()),
                                  daemon=True)
        reader.start()
        reader.join(DEADLINE)
        assert line and line[0], 'no listening line; stderr: %s' % ''.join(self.errors)
        self.listening = line[0].strip()
        prefix = 'transport_viz_hosts: listening on http://'
        assert self.listening.startswith(prefix), self.listening
        self.bound, port = self.listening[len(prefix):].rstrip('/').rsplit(':', 1)
        self.port = int(port)

    def _drain_stderr(self):
        for text in self.proc.stderr:
            self.errors.append(text)

    @property
    def stderr(self):
        return ''.join(self.errors)

    def get(self, path, timeout=10):
        """Return (status, headers, body bytes) of a GET to 127.0.0.1."""
        conn = http.client.HTTPConnection('127.0.0.1', self.port, timeout=timeout)
        try:
            conn.request('GET', path)
            response = conn.getresponse()
            return response.status, response, response.read()
        finally:
            conn.close()

    def merged(self):
        status, _, body = self.get('/merged.json')
        return json.loads(body) if status == 200 else None

    def host(self, host_id):
        """Return the entry of ``hosts[]`` called ``host_id`` in the current merge."""
        merged = self.merged()
        for entry in (merged or {}).get('hosts', []):
            if entry['id'] == host_id:
                return entry
        return None

    def wait_state(self, host_id, state):
        return wait_for(lambda: (self.host(host_id) or {}).get('state') == state and
                        self.host(host_id), '%s to be %s' % (host_id, state))

    def stop(self):
        if self.proc.poll() is None:
            self.proc.terminate()
            try:
                self.proc.wait(10)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                self.proc.wait()
        self.proc.stdout.close()


class Sse:
    """A reader of /merged/events that collects the raw text and the parsed events."""

    def __init__(self, server, path='/merged/events'):
        self.conn = http.client.HTTPConnection('127.0.0.1', server.port, timeout=30)
        self.conn.request('GET', path)
        self.response = self.conn.getresponse()
        self.raw = ''
        self.events = []
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        event = {}
        try:
            for line in self.response:
                text = line.decode()
                self.raw += text
                text = text.rstrip('\n')
                if text == '':
                    if 'data' in event:
                        self.events.append(event)
                    event = {}
                elif ': ' in text and not text.startswith(':'):
                    key, value = text.split(': ', 1)
                    event[key] = json.loads(value) if key == 'data' else value
        except (OSError, ValueError, http.client.HTTPException):
            pass

    def documents(self):
        return [e for e in list(self.events) if e.get('event') == 'document']

    def close(self):
        try:
            self.conn.close()
        except OSError:
            pass


@pytest.fixture
def agents():
    made = []

    def make(*args, **kwargs):
        made.append(Agent(*args, **kwargs))
        return made[-1]

    yield make
    for a in made:
        a.close()


def copy_tool(root, with_web):
    """Copy the script and its libraries to ``root``/hosts; add ``root``/web when asked."""
    hosts = root / 'hosts'
    hosts.mkdir()
    for name in ('transport_viz_hosts.py', 'transport_viz_httpd.py', 'transport_viz_merge.py'):
        shutil.copy(PKG / 'hosts' / name, hosts / name)
    if with_web:
        web = root / 'web'
        web.mkdir()
        (web / 'index.html').write_text('<html>merged</html>')
        (web / 'merged.js').write_text('var merged = 1;')
        (web / 'latest.json').write_text('{}')
        (web / 'events').write_text('x')
        (web / 'serve.py').write_text('x')
        (web / 'README.md').write_text('x')
        (web / 'types.d.ts').write_text('x')
        (web / 'test').mkdir()
        (web / 'test' / 'a.test.js').write_text('x')
    return hosts / 'transport_viz_hosts.py'


@pytest.fixture
def serve():
    made = []
    streams = []

    def make(*args, **kwargs):
        made.append(Server(*args, **kwargs))
        return made[-1]

    make.sse = lambda server, path='/merged/events': streams.append(Sse(server, path)) or \
        streams[-1]
    yield make
    for s in streams:
        s.close()
    for s in made:
        s.stop()


def advanced(doc, steps, interval_ns=200_000_000):
    """Return a copy of ``doc`` observed ``steps`` intervals later."""
    doc = copy.deepcopy(doc)
    doc['observed_at_ns'] += steps * interval_ns
    return doc


def test_merged_json_follows_the_schema(agents, serve):
    pc = agents(document('pc', 'a-pc.json'))
    jet = agents(document('jetson', 'a-jetson.json'))
    server = serve([pc.url, jet.url])
    assert server.listening == 'transport_viz_hosts: listening on http://127.0.0.1:%d/' % \
        server.port
    server.wait_state('pc', 'connected')
    server.wait_state('jetson', 'connected')
    status, response, body = server.get('/merged.json')
    assert status == 200
    assert response.getheader('Cache-Control') == 'no-store'
    assert response.getheader('Content-Type') == 'application/json'
    merged = json.loads(body)
    check_schema(merged)
    assert merged['merged_schema_version'] == 1
    assert [h['id'] for h in merged['hosts']] == ['pc', 'jetson']
    assert [p for p in merged['pairs'] if p['topic'] == '/chatter']
    assert 'clock' in merged['hosts'][0]


def test_events_stream(agents, serve):
    doc = document('pc', 'a-pc.json')
    pc = agents(doc)
    server = serve([pc.url])
    sse = serve.sse(server)
    wait_for(lambda: sse.documents(), 'the first document event')
    assert sse.raw.startswith('retry: 1000\n')
    server.wait_state('pc', 'connected')
    wait_for(lambda: any((e['data']['hosts'][0].get('document') or {}).get('observed_at_ns') ==
                         doc['observed_at_ns'] for e in sse.documents()),
             'the connected document in the stream')
    before = len(sse.documents())
    newer = advanced(doc, 1)
    pc.set_document(newer)
    wait_for(lambda: (sse.documents()[-1]['data']['hosts'][0].get('document') or {})
             .get('observed_at_ns') == newer['observed_at_ns'], 'the new document in the stream')
    ids = [int(e['id']) for e in sse.documents()]
    assert len(ids) > before
    assert ids == sorted(set(ids)) and ids[0] >= 1
    assert all(e['data']['merged_schema_version'] == 1 for e in sse.documents())


def test_no_event_without_a_change(agents, serve):
    # no time header: the clock estimate would change the merge with every round trip
    pc = agents(document('pc', 'a-pc.json'), time_header=False)
    server = serve([pc.url])
    sse = serve.sse(server)
    server.wait_state('pc', 'connected')
    wait_for(lambda: sse.documents() and
             sse.documents()[-1]['data']['hosts'][0]['state'] == 'connected', 'connected event')
    count = len(sse.documents())
    hits = pc.hits
    # about 1.5 s of polls and at least one merge round without any change
    wait_for(lambda: pc.hits >= hits + 15, 'more polls')
    time.sleep(1.2)
    assert len(sse.documents()) == count


def test_host_route(agents, serve):
    doc = document('pc', 'a-pc.json')
    pc = agents(doc)
    down = agents(document('jetson', 'a-jetson.json'), status=503)
    server = serve([pc.url, down.url])
    server.wait_state('pc', 'connected')
    status, response, body = server.get('/hosts/pc/latest.json')
    assert status == 200
    assert json.loads(body) == doc
    assert server.get('/hosts/nobody/latest.json')[0] == 404
    server.wait_state('127.0.0.1:%d' % down.port, 'unreachable')
    assert server.get('/hosts/127.0.0.1:%d/latest.json' % down.port)[0] == 503


def test_host_events_stream_per_host(agents, serve):
    pc_doc = document('pc', 'a-pc.json')
    jet_doc = document('jetson', 'a-jetson.json')
    pc = agents(pc_doc, time_header=False)
    jet = agents(jet_doc, time_header=False)
    server = serve([pc.url, jet.url])
    server.wait_state('pc', 'connected')
    server.wait_state('jetson', 'connected')
    pc_sse = serve.sse(server, '/hosts/pc/events')
    jet_sse = serve.sse(server, '/hosts/jetson/events')
    wait_for(lambda: pc_sse.documents() and jet_sse.documents(), 'the first events')
    assert pc_sse.raw.startswith('retry: 1000\n')
    assert pc_sse.documents()[0]['data'] == pc_doc    # the current document on connect
    assert jet_sse.documents()[0]['data'] == jet_doc
    newer = advanced(pc_doc, 1)
    pc.set_document(newer)
    wait_for(lambda: pc_sse.documents()[-1]['data'] == newer, 'the new pc document')
    assert json.loads(server.get('/hosts/pc/latest.json')[2]) == newer
    count = len(jet_sse.documents())
    time.sleep(1.2)
    assert len(jet_sse.documents()) == count          # only pc changed
    assert [e['data'] for e in jet_sse.documents()] == [jet_doc]
    assert len(pc_sse.documents()) == 2


def test_host_events_unknown_id_and_no_document(agents, serve):
    pc = agents(document('pc', 'a-pc.json'))
    down = agents(document('jetson', 'a-jetson.json'), status=503)
    server = serve([pc.url, down.url])
    server.wait_state('pc', 'connected')
    status, response, body = server.get('/hosts/nobody/events')
    assert status == 404
    assert b'/hosts/<id>/events' in body
    down_id = '127.0.0.1:%d' % down.port
    server.wait_state(down_id, 'unreachable')
    sse = serve.sse(server, '/hosts/%s/events' % down_id)
    assert sse.response.status == 200
    time.sleep(1.0)
    assert sse.documents() == []            # no document yet: nothing to send


def test_other_404_points_to_the_host_routes(agents, serve, tmp_path):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url], script=copy_tool(tmp_path, True))
    assert b'/hosts/<id>/events' in server.get('/events')[2]
    assert b'/hosts/<id>/latest.json' in server.get('/latest.json')[2]
    server.wait_state('pc', 'connected')
    assert b'/hosts/<id>/latest.json' in server.get('/hosts/x/latest.json')[2]


def test_stale_keeps_the_pairs(agents, serve):
    doc = document('pc', 'a-pc.json')
    pc = agents(doc)
    server = serve([pc.url])
    # three documents 0.2 s apart in observed_at_ns: the interval is 0.2 s, stale after 0.6 s
    for step in (1, 2):
        newer = advanced(doc, step)
        pc.set_document(newer)
        wait_for(lambda: ((server.host('pc') or {}).get('document') or {})
                 .get('observed_at_ns') == newer['observed_at_ns'], 'document %d' % step)
    entry = server.wait_state('pc', 'stale')
    assert 'error' not in entry
    merged = server.merged()
    check_schema(merged)
    assert [p for p in merged['pairs'] if p['topic'] == '/chatter']


def test_unreachable_drops_the_pairs_and_comes_back(agents, serve):
    doc = document('pc', 'a-pc.json')
    pc = agents(doc)
    server = serve([pc.url])
    last = doc
    for step in (1, 2):
        last = advanced(doc, step)
        pc.set_document(last)
        wait_for(lambda: ((server.host('pc') or {}).get('document') or {})
                 .get('observed_at_ns') == last['observed_at_ns'], 'document %d' % step)
    assert server.merged()['pairs']
    pc.stop()
    entry = server.wait_state('pc', 'unreachable')
    assert entry['error']
    assert 'document' not in entry
    merged = server.merged()
    check_schema(merged)
    assert merged['pairs'] == []
    pc.set_document(advanced(doc, 3))
    pc.start()
    entry = server.wait_state('pc', 'connected')
    assert 'error' not in entry
    assert server.merged()['pairs']


def test_one_document_is_never_stale(agents, serve):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url])
    server.wait_state('pc', 'connected')
    hits = pc.hits
    wait_for(lambda: pc.hits >= hits + 20, 'polls')   # about 2 s: far beyond any 3 x interval
    assert server.host('pc')['state'] == 'connected'


def test_clock_step_is_followed(agents, serve):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url], '--samples', '16', '--poll', '0.3')

    def clock():
        return (server.host('pc') or {}).get('clock')

    wait_for(lambda: clock() and clock()['samples'] == 16, 'a full window of samples')
    assert abs(clock()['offset_ns']) < 100_000_000
    step = 5_000_000_000
    start = pc.hits
    pc.set_skew(step)
    wait_for(lambda: clock() and abs(clock()['offset_ns'] - step) < 100_000_000,
             'the offset to follow the step')
    # 16 polls, plus the ones in flight when it was seen: 4 x 0.3 s of slack for a loaded runner
    assert pc.hits - start <= 16 + 4
    assert clock()['samples'] <= 16


def test_default_bind_is_loopback_without_warning(agents, serve):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url])
    server.wait_state('pc', 'connected')
    assert server.bound == '127.0.0.1'
    assert 'not a loopback' not in server.stderr


def test_non_loopback_bind_warns_once_and_starts(agents, serve):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url], bind='0.0.0.0')
    assert server.bound == '0.0.0.0'
    server.wait_state('pc', 'connected')
    assert server.stderr.count('not a loopback') == 1


@pytest.mark.parametrize('path', ['/', '/index.html', '/latest.json', '/events', '/metrics',
                                  '/nothing'])
def test_other_paths_are_404(agents, serve, tmp_path, path):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url], script=copy_tool(tmp_path, False))
    status, response, body = server.get(path)
    assert status == 404
    assert response.getheader('Content-Type').startswith('text/plain')
    assert b'viewer not installed' in body and b'/merged.json' in body


def test_viewer_is_served_when_installed(agents, serve, tmp_path):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url], script=copy_tool(tmp_path, True))
    status, response, _ = server.get('/')
    assert status == 302
    assert response.getheader('Location') == '/index.html?live=merged'
    status, response, body = server.get('/index.html')
    assert (status, body) == (200, b'<html>merged</html>')
    assert response.getheader('Content-Type') == 'text/html; charset=utf-8'
    status, response, body = server.get('/merged.js')
    assert (status, body) == (200, b'var merged = 1;')
    assert response.getheader('Content-Type').startswith('text/javascript')
    assert server.get('/nothing.js')[0] == 404
    for path in ('/latest.json', '/events', '/metrics'):
        assert server.get(path)[0] == 404
    server.wait_state('pc', 'connected')
    assert server.get('/merged.json')[0] == 200
    assert 'no viewer' not in server.stderr


@pytest.mark.parametrize('path', ['/serve.py', '/README.md', '/types.d.ts', '/test/a.test.js'])
def test_viewer_does_not_serve_what_the_install_excludes(agents, serve, tmp_path, path):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url], script=copy_tool(tmp_path, True))
    assert server.get(path)[0] == 404


@pytest.mark.parametrize('path', ['/../hosts/transport_viz_hosts.py', '/%2e%2e/hosts/x.py',
                                  '/%2e%2e%2fhosts%2ftransport_viz_hosts.py',
                                  '/..%5chosts%5cx.py', '//etc/passwd', '/sub/../index.html'])
def test_viewer_rejects_traversal(agents, serve, tmp_path, path):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url], script=copy_tool(tmp_path, True))
    assert server.get(path)[0] in (400, 404)


def test_viewer_does_not_follow_symlinks_out(agents, serve, tmp_path):
    secret = tmp_path / 'secret.txt'
    secret.write_text('secret')
    script = copy_tool(tmp_path, True)
    try:
        (tmp_path / 'web' / 'link.txt').symlink_to(secret)
    except OSError:
        pytest.skip('no symlinks')
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url], script=script)
    assert server.get('/link.txt')[0] == 404


def test_agents_down_does_not_stop_the_server(serve):
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        port = s.getsockname()[1]
    server = serve(['http://127.0.0.1:%d' % port])
    entry = server.wait_state('127.0.0.1:%d' % port, 'unreachable')
    assert entry['error']
    time.sleep(0.5)
    assert server.proc.poll() is None
    check_schema(server.merged())


@pytest.mark.skipif(not hasattr(signal, 'SIGHUP'), reason='no SIGHUP on this platform')
@pytest.mark.parametrize('name', ['SIGINT', 'SIGTERM', 'SIGHUP'])
def test_signals_exit_0(agents, serve, name):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url])
    server.wait_state('pc', 'connected')
    server.proc.send_signal(getattr(signal, name))
    assert server.proc.wait(DEADLINE) == 0


def test_port_in_use_exits_1(agents, serve):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url])
    done = subprocess.run([sys.executable, str(SCRIPT), '--agent', pc.url,
                           '--port', str(server.port)], capture_output=True, text=True,
                          timeout=30)
    assert done.returncode == 1
    assert 'cannot listen' in done.stderr


def statuses(sse):
    return [e['data'] for e in list(sse.events) if e.get('event') == 'status']


def test_host_events_report_unreachable_and_recovery(agents, serve):
    doc = document('pc', 'a-pc.json')
    pc = agents(doc)
    server = serve([pc.url])
    server.wait_state('pc', 'connected')
    old = serve.sse(server, '/hosts/pc/events')
    wait_for(lambda: old.documents(), 'the first document')
    pc.stop()
    server.wait_state('pc', 'unreachable')
    wait_for(lambda: statuses(old), 'the unreachable status on the open stream')
    assert statuses(old)[0]['state'] == 'unreachable'
    assert 'pc' in statuses(old)[0]['message']
    new = serve.sse(server, '/hosts/pc/events')
    wait_for(lambda: statuses(new), 'the status for a new subscriber')
    assert statuses(new)[0]['state'] == 'unreachable'
    time.sleep(1.0)
    assert new.documents() == []
    assert new.raw.count(': keep-alive') <= 2      # waiting, not spinning
    assert len(statuses(old)) == 1 and len(statuses(new)) == 1   # once per change
    pc.set_document(advanced(doc, 3))
    pc.start()
    wait_for(lambda: new.documents(), 'a document after recovery')
    wait_for(lambda: len(old.documents()) >= 2, 'a document after recovery on the old stream')


def test_host_events_end_on_shutdown(agents, serve):
    pc = agents(document('pc', 'a-pc.json'))
    server = serve([pc.url])
    server.wait_state('pc', 'connected')
    sse = serve.sse(server, '/hosts/pc/events')
    wait_for(lambda: sse.documents(), 'the first document')
    server.proc.send_signal(signal.SIGINT)
    wait_for(lambda: [s for s in statuses(sse) if s['state'] == 'ended'], 'the ended status')


def test_host_events_stale_keeps_the_document_and_tells_it(agents, serve):
    doc = document('pc', 'a-pc.json')
    pc = agents(doc)
    server = serve([pc.url])
    for step in (1, 2):
        newer = advanced(doc, step)
        pc.set_document(newer)
        wait_for(lambda: ((server.host('pc') or {}).get('document') or {})
                 .get('observed_at_ns') == newer['observed_at_ns'], 'document %d' % step)
    old = serve.sse(server, '/hosts/pc/events')
    server.wait_state('pc', 'stale')
    wait_for(lambda: statuses(old), 'the stale status')
    assert statuses(old)[0]['state'] == 'stale'
    assert old.documents()      # the document stays
    new = serve.sse(server, '/hosts/pc/events')
    wait_for(lambda: statuses(new), 'the stale status for a new subscriber')
    assert statuses(new)[0]['state'] == 'stale'
    assert new.documents()
    kinds = [e['event'] for e in list(new.events)]
    assert kinds.index('document') < kinds.index('status')     # the document first


def test_host_events_incompatible_sends_its_reason(agents, serve):
    doc = document('pc', 'a-pc.json')
    doc['schema_version'] = 999
    pc = agents(doc)
    server = serve([pc.url])
    server.wait_state('pc', 'incompatible')
    sse = serve.sse(server, '/hosts/pc/events')
    wait_for(lambda: statuses(sse), 'the incompatible status')
    status = statuses(sse)[0]
    assert status['state'] == 'incompatible'
    assert 'schema_version 999' in status['message']
    assert 'no new document' not in status['message']

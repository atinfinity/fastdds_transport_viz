# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""hosts/transport_viz_hosts.py against fake agents: clock, states, names and exit codes."""
import http.server
import json
import pathlib
import socket
import subprocess
import sys
import threading
import time

import pytest

try:
    import jsonschema
except ImportError:  # the schema check is skipped where jsonschema is not installed
    jsonschema = None

PKG = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = PKG / 'hosts' / 'transport_viz_hosts.py'
SCHEMA = PKG.parents[1] / 'schema' / 'transport_viz_hosts.schema.json'
FIXTURES = PKG / 'test' / 'fixtures' / 'hosts'


def check_schema(merged):
    if jsonschema is None:
        return
    validator = (getattr(jsonschema, 'Draft202012Validator', None) or
                 jsonschema.validators.validator_for(
                     {'$schema': 'http://json-schema.org/draft-07/schema#'}))
    validator(json.loads(SCHEMA.read_text())).validate(merged)


def document(name, fixture):
    doc = json.loads((FIXTURES / fixture).read_text())
    doc['agent'] = {'name': name, 'boot_id': 'boot-' + name}
    return doc


class Agent:
    """A fake agent on 127.0.0.1: answers /latest.json the way serve.py does."""

    def __init__(self, doc, status=200, time_header=True, delay=0.0, skew_ns=0):
        agent = self
        self.hits = 0

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = 'HTTP/1.1'

            def do_GET(self):
                agent.hits += 1
                time.sleep(delay)
                body = json.dumps(doc).encode() if status == 200 else b'no document yet'
                try:
                    self.send_response(status)
                    self.send_header('Content-Type', 'application/json')
                    self.send_header('Content-Length', str(len(body)))
                    if time_header:
                        self.send_header('X-Transport-Viz-Time-Ns',
                                         str(time.time_ns() + skew_ns))
                    self.end_headers()
                    self.wfile.write(body)
                except OSError:
                    pass

            def log_message(self, *args):
                pass

        self.server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        self.server.daemon_threads = True
        self.url = 'http://127.0.0.1:%d' % self.server.server_address[1]
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def close(self):
        self.server.shutdown()
        self.server.server_close()


@pytest.fixture
def agents():
    made = []

    def make(*args, **kwargs):
        made.append(Agent(*args, **kwargs))
        return made[-1]

    yield make
    for a in made:
        a.close()


def closed_port_url():
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        return 'http://127.0.0.1:%d' % s.getsockname()[1]


def run(*args, timeout=60):
    return subprocess.run([sys.executable, str(SCRIPT), *args], capture_output=True,
                          text=True, timeout=timeout)


def run_json(*urls, extra=()):
    args = []
    for u in urls:
        args += ['--agent', u]
    done = run(*args, '--json', *extra)
    merged = json.loads(done.stdout) if done.stdout.strip() else None
    return done, merged


def test_two_agents(agents):
    pc = agents(document('pc', 'a-pc.json'), skew_ns=5_000_000)
    jet = agents(document('jetson', 'a-jetson.json'))
    done, merged = run_json(pc.url, jet.url, extra=['--samples', '4'])
    assert done.returncode == 0, done.stderr
    check_schema(merged)
    assert [h['id'] for h in merged['hosts']] == ['pc', 'jetson']
    assert [h['key'] for h in merged['hosts']] == [pc.url, jet.url]
    assert all(h['state'] == 'connected' for h in merged['hosts'])
    clock = merged['hosts'][0]['clock']
    assert clock['samples'] == 4
    assert clock['error_ns'] == clock['rtt_ns'] // 2
    assert abs(clock['offset_ns'] - 5_000_000) <= clock['error_ns'] + 1_000_000
    assert pc.hits == 4 and jet.hits == 4
    assert [p for p in merged['pairs'] if p['topic'] == '/chatter']


def test_no_time_header_is_connected_without_clock(agents):
    a = agents(document('pc', 'a-pc.json'), time_header=False)
    done, merged = run_json(a.url, extra=['--samples', '2'])
    assert done.returncode == 0, done.stderr
    check_schema(merged)
    assert merged['hosts'][0]['state'] == 'connected'
    assert 'clock' not in merged['hosts'][0]


def test_503_is_unreachable_and_the_others_merge(agents):
    bad = agents(document('pc', 'a-pc.json'), status=503)
    good = agents(document('jetson', 'a-jetson.json'))
    done, merged = run_json(bad.url, good.url, extra=['--samples', '1'])
    assert done.returncode == 0
    check_schema(merged)
    assert merged['hosts'][0]['state'] == 'unreachable'
    assert '503' in merged['hosts'][0]['error']
    assert merged['hosts'][1]['state'] == 'connected'
    assert 'unreachable' in done.stderr


def test_connection_refused_and_all_down_exits_1():
    url = closed_port_url()
    done, merged = run_json(url, extra=['--samples', '1'])
    assert done.returncode == 1
    check_schema(merged)
    assert merged['hosts'][0]['state'] == 'unreachable'
    assert merged['hosts'][0]['error']
    assert merged['pairs'] == []


def test_timeout(agents):
    slow = agents(document('pc', 'a-pc.json'), delay=3.0)
    start = time.monotonic()
    done, merged = run_json(slow.url, extra=['--samples', '1', '--timeout', '0.5'])
    assert time.monotonic() - start < 3.0
    assert done.returncode == 1
    assert merged['hosts'][0]['state'] == 'unreachable'


def test_schema_version_2_is_incompatible(agents):
    doc = document('pc', 'a-pc.json')
    doc['schema_version'] = 2
    new = agents(doc)
    ok = agents(document('jetson', 'a-jetson.json'))
    done, merged = run_json(new.url, ok.url, extra=['--samples', '1'])
    assert done.returncode == 0
    check_schema(merged)
    assert merged['hosts'][0]['state'] == 'incompatible'
    assert merged['hosts'][1]['state'] == 'connected'


def test_only_incompatible_agent_exits_0(agents):
    doc = document('pc', 'a-pc.json')
    doc['schema_version'] = 2
    new = agents(doc)
    done, merged = run_json(new.url, extra=['--samples', '1'])
    assert done.returncode == 0
    check_schema(merged)
    assert merged['hosts'][0]['state'] == 'incompatible'


def test_repeated_agent_exits_2(agents):
    a = agents(document('pc', 'a-pc.json'))
    done = run('--agent', a.url, '--agent', a.url + '/', '--json')
    assert done.returncode == 2
    assert 'twice' in done.stderr
    assert done.stdout == ''
    assert a.hits == 0


def test_sampling_is_bounded_by_the_timeout(agents):
    # 16 samples at 0.3 s would take 4.8 s; the 1 s budget stops after about 4.
    # The margins are wide so that a loaded CI runner does not make this flaky.
    slow = agents(document('pc', 'a-pc.json'), delay=0.3)
    start = time.monotonic()
    done, merged = run_json(slow.url, extra=['--samples', '16', '--timeout', '1'])
    assert time.monotonic() - start < 4.5
    assert done.returncode == 0
    assert merged['hosts'][0]['state'] == 'connected'
    assert 2 <= slow.hits <= 6


def test_duplicate_names_get_suffixed_ids_and_a_warning(agents):
    a = agents(document('box', 'a-pc.json'))
    b = agents(document('box', 'a-jetson.json'))
    done, merged = run_json(a.url, b.url, extra=['--samples', '1'])
    assert done.returncode == 0
    check_schema(merged)
    ids = [h['id'] for h in merged['hosts']]
    assert len(set(ids)) == 2 and all(i.startswith('box-') for i in ids)
    assert 'named' in done.stderr and 'box' in done.stderr
    # the same agents in the other order get the same ids
    done2, merged2 = run_json(b.url, a.url, extra=['--samples', '1'])
    assert [h['id'] for h in merged2['hosts']] == ids[::-1]


def test_missing_json_exits_2(agents):
    a = agents(document('pc', 'a-pc.json'))
    done = run('--agent', a.url)
    assert done.returncode == 2
    assert '--json' in done.stderr
    assert a.hits == 0


@pytest.mark.parametrize('args', [
    [], ['--json'], ['--agent', 'https://127.0.0.1:1', '--json'],
    ['--agent', 'http://127.0.0.1:1', '--json', '--samples', '0'],
    ['--agent', 'http://127.0.0.1:1', '--json', '--timeout', '0'],
])
def test_argument_errors_exit_2(args):
    done = run(*args)
    assert done.returncode == 2
    assert done.stdout == ''


def test_help():
    done = run('--help')
    assert done.returncode == 0
    assert '--agent' in done.stdout


def test_imports_only_the_standard_library():
    import ast
    tree = ast.parse(SCRIPT.read_text())
    names = set()
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            names.update(a.name.split('.')[0] for a in node.names)
        elif isinstance(node, ast.ImportFrom):
            names.add(node.module.split('.')[0])
    assert names - set(sys.stdlib_module_names) == {'transport_viz_merge'}

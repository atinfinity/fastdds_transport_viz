# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The MCP server: protocol, tools, limits and what reaches the client, with a fake binary."""
import json
import os
import signal
import stat
import subprocess
import sys
import time

from fastdds_transport_viz_cli import mcp_server
from fastdds_transport_viz_cli.api import BINARY_ENV
from fastdds_transport_viz_cli.mcp_server import META_CAPABILITIES
from fastdds_transport_viz_cli.mcp_server import META_SERVER
from fastdds_transport_viz_cli.mcp_server import META_VERSION
from fastdds_transport_viz_cli.mcp_server import Server
from fastdds_transport_viz_cli.mcp_server import VERSION
import pytest


FAKE = """#!/usr/bin/env python3
import json, os, sys, time
args = sys.argv[1:]
with open(os.environ['FAKE_LOG'] + '.pid', 'w') as f:
    f.write(str(os.getpid()))
os.makedirs(os.environ['ROS_LOG_DIR'])
with open(os.path.join(os.environ['ROS_LOG_DIR'], 'x.log'), 'w') as f:
    f.write('x')
with open(os.environ['FAKE_LOG'], 'a') as f:
    f.write(json.dumps([args, sys.stdin.read()]) + '\\n')
print('noise on stderr', file=sys.stderr)
if 'FAKE_SLEEP' in os.environ:
    time.sleep(float(os.environ['FAKE_SLEEP']))
if 'FAKE_RAW' in os.environ:
    print(os.environ['FAKE_RAW'])
elif args[0] == '--list-codes':
    print('same-host-guid\\n    Same host.')
    print('reader-no-shm-locator\\n    No SHM.\\n    fix: Do it.')
elif args[0] == 'doctor':
    print(json.dumps({'worst': 'warning', 'pairs': 2, 'problems': [
        {'code': 'reader-no-shm-locator', 'severity': 'warning', 'pairs': 1,
         'description': 'd' * 2000, 'remedy': None, 'topics': ['/t%d' % i for i in range(12)]}
    ]}))
else:
    n = int(os.environ.get('FAKE_PAIRS', '2'))
    state = {'transport': 'SHM', 'confidence': 'certain', 'measured': [], 'locator': None,
             'measured_locators': [], 'warnings': []}
    pairs = [{'writer_node': '/w%d' % i, 'reader_node': '/r' + 'x' * 400, 'transport': 'SHM',
              'confidence': 'certain', 'reasons': ['same-host-guid'],
              'warnings': ['some-warning'] if i == 0 else [], 'measured': None}
             for i in range(n)]
    doc = {'domain': 0, 'observed_at': '2026-01-01T00:00:00Z', 'observation_seconds': 1.5,
           'discovery': {'complete': True, 'stopped_on': 'quiet'}, 'topics': [
               {'topic': '/chatter', 'kind': 'topic', 'pairs': pairs, 'unmatched_reasons': []},
               {'topic': '/lost', 'pairs': [], 'unmatched_reasons': ['no-matching-reader']}]}
    if args[0] == 'diff':
        key = {'topic': '/chatter', 'writer_node': '/w', 'reader_node': '/r'}
        doc['changes'] = {
            'key': 'node', 'before': {'observed_at': 'then', 'domain': 0}, 'added_pairs': [key],
            'changed_pairs': [{**key, 'from': state, 'to': {**state, 'transport': 'UDPv4'}}],
            'removed_pairs': [key]}
    print(json.dumps(doc))
sys.exit(int(os.environ.get('FAKE_EXIT', '0')))
"""


@pytest.fixture
def fake(tmp_path, monkeypatch):
    path = tmp_path / 'transport_viz'
    path.write_text(FAKE)
    path.chmod(path.stat().st_mode | stat.S_IXUSR)
    log = tmp_path / 'log'
    monkeypatch.setenv(BINARY_ENV, str(path))
    monkeypatch.setenv('FAKE_LOG', str(log))
    monkeypatch.delenv('RMW_IMPLEMENTATION', raising=False)
    return lambda: [json.loads(line) for line in log.read_text().splitlines()]


@pytest.fixture
def server(fake):
    server = Server(version='1.2.3')
    yield server
    server.close()


def request(method, params=None, meta=True):
    params = dict(params or {})
    if meta:
        params['_meta'] = {META_VERSION: VERSION, META_CAPABILITIES: {}}
    return {'jsonrpc': '2.0', 'id': 7, 'method': method, 'params': params}


def call(server, name, **arguments):
    answer = server.handle(request('tools/call', {'name': name, 'arguments': arguments}))
    return answer['result']


def good(server, name, **arguments):
    result = call(server, name, **arguments)
    assert result['isError'] is False, result
    assert json.loads(result['content'][0]['text']) == result['structuredContent']
    return result['structuredContent']


def gone(tmp_path):
    """Tell whether the last fake binary has ended."""
    try:
        os.kill(int((tmp_path / 'log.pid').read_text()), 0)
    except ProcessLookupError:
        return True
    return False


def bad(server, name, **arguments):
    result = call(server, name, **arguments)
    assert result['isError'] is True, result
    assert 'structuredContent' not in result
    return result['content'][0]['text']


# ---- protocol ----

def test_discover(server):
    answer = server.handle(request('server/discover'))
    assert answer['id'] == 7
    result = answer['result']
    assert result['supportedVersions'] == [VERSION]
    assert result['capabilities'] == {'tools': {}}
    assert result['resultType'] == 'complete'
    assert result['cacheScope'] == 'public' and result['ttlMs'] > 0
    assert result['_meta'][META_SERVER] == {
        'name': 'fastdds_transport_viz_cli', 'version': '1.2.3'}


def test_tools_list(server):
    result = server.handle(request('tools/list'))['result']
    assert [t['name'] for t in result['tools']] == [
        'list_pairs', 'list_hosts', 'doctor', 'explain_code', 'diff']
    assert result['cacheScope'] == 'public' and result['resultType'] == 'complete'
    for tool in result['tools']:
        assert tool['inputSchema']['additionalProperties'] is False
        assert tool['annotations']['readOnlyHint'] is True


def test_version_is_needed(server):
    for method in ('tools/list', 'server/discover'):
        assert server.handle(request(method, meta=False))['error']['code'] == -32602
    message = request('tools/list')
    del message['params']['_meta'][META_CAPABILITIES]
    assert server.handle(message)['error']['code'] == -32602
    message = request('tools/list')
    message['params']['_meta'][META_VERSION] = '1900-01-01'
    error = server.handle(message)['error']
    assert error['code'] == -32022
    assert error['data'] == {'supported': [VERSION], 'requested': '1900-01-01'}
    message['params']['_meta'][META_VERSION] = 'x' * 1000
    assert len(server.handle(message)['error']['data']['requested']) == 256
    message['params']['_meta'][META_VERSION] = ['x']
    assert server.handle(message)['error']['code'] == -32602


@pytest.mark.parametrize('asked,answered', [
    ('2025-06-18', '2025-06-18'), ('2025-11-25', '2025-11-25'), ('2024-11-05', '2025-11-25')])
def test_handshake(server, asked, answered):
    params = {'protocolVersion': asked, 'capabilities': {}, 'clientInfo': {'name': 'x'}}
    result = server.handle(request('initialize', params, meta=False))['result']
    assert result['protocolVersion'] == answered
    assert result['serverInfo']['name'] == 'fastdds_transport_viz_cli'
    assert server.handle({'jsonrpc': '2.0', 'method': 'notifications/initialized'}) is None
    result = server.handle(request('tools/list', meta=False))['result']
    assert set(result) == {'tools'}
    result = server.handle(request(
        'tools/call', {'name': 'list_pairs', 'arguments': {}}, meta=False))['result']
    assert set(result) == {'content', 'structuredContent', 'isError'}
    assert server.handle(request('ping', meta=False))['result'] == {}


def test_errors(server):
    def code(message):
        return server.handle(message)['error']['code']
    assert server.handle_line(b'{nonsense\n')['error']['code'] == -32700
    assert server.handle_line(b'\xff\n')['error']['code'] == -32700
    assert server.handle_line(b'{"jsonrpc":"2.0","id":1e999,"method":"x"}')['error']['code'] \
        == -32700
    assert 'id' not in server.handle_line(b'nonsense')
    assert server.handle(dict(request('ping', meta=False), id=1.5))['id'] == 1.5
    assert server.handle_line(b'[' * 100000)['error']['code'] == -32700
    assert server.handle_line(b'{"jsonrpc":"2.0","id":NaN,"method":"x"}')['error']['code'] \
        == -32700
    assert code([request('tools/list')]) == -32600
    assert code({'id': 1, 'method': 'tools/list'}) == -32600
    assert code({'jsonrpc': '2.0', 'id': None, 'method': 'tools/list'}) == -32600
    assert code({'jsonrpc': '2.0', 'id': 1}) == -32600
    assert code(request('resources/list')) == -32601
    assert code(request('ping')) == -32601        # not in this revision
    assert code(request('tools/call', {'name': 'rm'})) == -32602
    assert code(request('tools/call', {'name': 'doctor', 'arguments': []})) == -32602
    assert code({'jsonrpc': '2.0', 'id': 1, 'method': 'tools/list', 'params': []}) == -32602


def test_not_answered(server):
    assert server.handle({'jsonrpc': '2.0', 'id': 1, 'result': {}}) is None
    assert server.handle({'jsonrpc': '2.0', 'method': 'notifications/cancelled'}) is None
    assert server.handle({'jsonrpc': '2.0', 'method': 'tools/call'}) is None


def test_bug_in_a_tool(server, monkeypatch):
    monkeypatch.setitem(server.tools, 'doctor', lambda arguments: 1 / 0)
    answer = server.handle(request('tools/call', {'name': 'doctor'}))
    assert answer['error']['code'] == -32603


def test_an_answer_that_cannot_be_written(server):
    answer = json.loads(server.encode({'jsonrpc': '2.0', 'id': 7, 'result': float('inf')}))
    assert (answer['id'], answer['error']['code']) == (7, -32603)


# ---- arguments ----

@pytest.mark.parametrize('name,arguments,text', [
    ('explain_code', {}, "'code' is required"),
    ('explain_code', {'code': '--help; ls'}, 'must match'),
    ('explain_code', {'code': 'same-host-guid\n'}, 'must match'),
    ('doctor', {'shell': 'x'}, "unknown argument 'shell'"),
    ('doctor', {'topic_regex': ''}, '1 to 256'),
    ('doctor', {'topic_regex': 'a\0b'}, 'NUL'),
    ('doctor', {'topic_regex': '\ud800'}, 'surrogate'),
    ('doctor', {'node_regex': '--ros-args'}, 'must not be --ros-args'),
    ('list_pairs', {'document': '\ud800'}, 'surrogate'),
    ('doctor', {'all': 1}, 'type boolean'),
    ('doctor', {'limit': True}, 'type integer'),
    ('doctor', {'limit': 0}, 'at least 1'),
    ('doctor', {'offset': -1}, 'at least 0'),
    ('doctor', {'domain': 233}, 'at most 232'),
    ('doctor', {'timeout_s': '5'}, 'type number'),
    ('doctor', {'timeout_s': 1e9}, 'at most 60'),
    ('diff', {'before': 'a', 'after': 'b', 'key': 'x'}, 'one of node, guid'),
])
def test_bad_arguments(server, name, arguments, text):
    assert text in bad(server, name, **arguments)


def test_argv(server, fake):
    path = good(server, 'list_pairs', topic_regex='--json', node_regex='; ls', all=True,
                stats=True, domain=3, timeout_s=1.5)['document']
    good(server, 'list_pairs')
    good(server, 'doctor', domain=0, all=False)
    good(server, 'doctor', document=path, topic_regex='x')
    good(server, 'diff', before=path, after=path, key='guid', node_regex='n')
    assert fake() == [[argv, ''] for argv in (
        ['--json', '--topic', '--json', '--node', '; ls', '--all', '--stats', '--domain', '3',
         '--timeout', '1.5'],
        ['--json'],
        ['doctor', '--json', '--domain', '0'],
        ['doctor', '--json', '--topic', 'x', path],
        ['diff', path, path, '--json', '--changes-only', '--node', 'n', '--key', 'guid'])]


def test_document_is_not_observed(server):
    path = good(server, 'list_pairs')['document']
    assert 'timeout_s' in bad(server, 'list_pairs', document=path, timeout_s=3)
    assert 'topic_regex' in bad(server, 'list_pairs', document=path, topic_regex='x')
    assert 'stats' in bad(server, 'doctor', document=path, stats=True)


# ---- tools ----

def test_list_pairs(server):
    result = good(server, 'list_pairs')
    summary = result['summary']
    assert (summary['topics'], summary['pairs']) == (2, 2)
    assert summary['by_transport'] == {'SHM': 2}
    assert summary['warning_codes'] == {'some-warning': 1}
    assert summary['unmatched'] == [{'topic': '/lost', 'reasons': ['no-matching-reader']}]
    assert summary['discovery'] == {'complete': True, 'stopped_on': 'quiet'}
    assert summary['stats'] == {'enabled': False}
    assert result['notes'] == 'noise on stderr'
    assert result['next_offset'] is None and result['truncated'] is False
    pair = result['pairs'][0]
    assert pair['writer_node'] == '/w0' and len(pair['reader_node']) == 256
    assert 'measured' not in pair and 'kind' not in pair


def test_measured():
    measured = {
        'available': True, 'transports': ['UDPv4'], 'delivered': True,
        'latency_s': {'mean': 0.1}, 'reliability': {'lost_packets': 2}}
    pair = {
        'writer_node': '/w', 'reader_node': '/r', 'transport': 'SHM', 'confidence': 'certain',
        'reasons': [], 'warnings': [], 'measured': measured}
    topic = {'topic': '/s', 'kind': 'service', 'pairs': [pair]}
    doc = {
        'domain': 0, 'observed_at': 'now', 'observation_seconds': 1, 'topics': [topic],
        'stats': {'enabled': True}}
    row = mcp_server.pair_row(topic, pair)
    assert row['kind'] == 'service'
    assert row['measured'] == {
        'transports': ['UDPv4'], 'delivered': True, 'latency_mean_s': 0.1, 'lost_packets': 2}
    assert mcp_server.document_summary(doc)['stats'] == {
        'enabled': True, 'pairs_measured': 1, 'pairs_delivered': 1}


def test_big_document_is_paged(server, fake, monkeypatch):
    monkeypatch.setenv('FAKE_PAIRS', '2400')
    first = good(server, 'list_pairs', limit=100)
    assert first['truncated'] is True
    assert first['next_offset'] == len(first['pairs'])
    seen, offset = [], 0
    while offset is not None:
        result = good(
            server, 'list_pairs', document=first['document'], limit=100, offset=offset)
        assert len(mcp_server._dumps(result)) <= mcp_server.MAX_RESULT
        assert result['summary']['pairs'] == result['total'] == 2400
        seen += [p['writer_node'] for p in result['pairs']]
        offset = result['next_offset']
    assert seen == [f'/w{i}' for i in range(2400)]
    assert len(fake()) == 1                                     # observed once
    assert good(server, 'list_pairs', document=first['document'], offset=9999)['pairs'] == []


def test_a_row_over_the_cap_does_not_stop_paging():
    rows = ['x' * 30000, 'y']
    result = mcp_server.page({}, 'rows', rows, {}, 20)
    assert (len(result['rows']), result['next_offset']) == (1, 1)
    assert mcp_server.page({}, 'rows', rows, {'offset': 1}, 20)['next_offset'] is None


def test_json_lines_count_by_the_last(server, tmp_path):
    path = good(server, 'list_pairs')['document']
    doc = json.load(open(path))
    with open(path, 'w') as f:
        for domain in (0, 5):
            f.write(json.dumps({**doc, 'domain': domain, 'x': '\u2028'}, ensure_ascii=False))
            f.write('\n')
    assert good(server, 'list_pairs', document=path)['summary']['domain'] == 5


@pytest.mark.parametrize('code', ['0', '1', '2'])
def test_doctor(server, monkeypatch, code):
    monkeypatch.setenv('FAKE_EXIT', code)
    result = good(server, 'doctor')
    assert (result['worst'], result['pairs']) == ('warning', 2)
    assert result['counts'] == {'error': 0, 'warning': 1, 'info': 0}
    problem = result['problems'][0]
    assert len(problem['topics']) == 10 and problem['topics_total'] == 12
    assert len(problem['description']) == 1000


def test_explain_code(server, fake):
    assert good(server, 'explain_code', code='reader-no-shm-locator') == {
        'code': 'reader-no-shm-locator', 'description': 'No SHM.', 'remedy': 'Do it.'}
    assert good(server, 'explain_code', code='same-host-guid')['remedy'] is None
    assert 'close: same-host-guid' in bad(server, 'explain_code', code='same-host-gui')
    assert len(fake()) == 1


@pytest.mark.parametrize('code', ['0', '1'])
def test_diff(server, monkeypatch, code):
    path = good(server, 'list_pairs')['document']
    monkeypatch.setenv('FAKE_EXIT', code)
    result = good(server, 'diff', before=path, after=path)
    assert [c['change'] for c in result['changes']] == ['added', 'changed', 'removed']
    assert result['changes'][1]['from']['transport'] == 'SHM'
    assert result['changes'][1]['to'] == {
        'transport': 'UDPv4', 'confidence': 'certain', 'warnings': [], 'locator': None,
        'measured': [], 'measured_locators': []}
    assert result['summary']['before'] == {'observed_at': 'then', 'domain': 0}


# ---- failures ----

def test_binary_failure(server, monkeypatch):
    path = good(server, 'list_pairs')['document']
    monkeypatch.setenv('FAKE_EXIT', '3')
    for name, arguments in (
            ('list_pairs', {}), ('doctor', {}), ('explain_code', {'code': 'x'}),
            ('diff', {'before': path, 'after': path})):
        assert bad(server, name, **arguments).endswith('exited with 3: noise on stderr')
    assert os.listdir(server.snapshots) == ['1.json']           # no document of the failure
    monkeypatch.setenv(BINARY_ENV, '/no/such/binary')
    assert 'cannot run' in bad(server, 'list_pairs')
    monkeypatch.setattr(mcp_server, 'find_binary', lambda: None)
    assert 'not found' in bad(server, 'list_pairs')


def test_bad_documents(server, tmp_path, monkeypatch):
    server.allow_dirs.append(os.path.realpath(tmp_path))
    path = tmp_path / 'doc.json'
    for text in ('', 'x', '[]', '{}', '{"topics": 3}', '{"topics": [{"pairs": [{}]}]}', 'NaN'):
        path.write_text(text)
        assert 'document' in bad(server, 'list_pairs', document=str(path))
    monkeypatch.setenv('FAKE_RAW', '{"a": 1}')
    assert 'not a document' in bad(server, 'doctor')
    assert 'not a document' in bad(server, 'diff', before=str(path), after=str(path))


@pytest.mark.parametrize('where,key,value', [
    ('doc', 'domain', 'x' * 100000), ('doc', 'domain', 10 ** 1000), ('doc', 'topics', {}),
    ('doc', 'observed_at', 1), ('pair', 'transport', ['x']), ('pair', 'reasons', 'abc'),
    ('pair', 'reasons', [{}]), ('pair', 'confidence', {}), ('pair', 'writer_node', 3),
    ('pair', 'measured', {'available': True, 'transports': 'x'}),
    ('topic', 'pairs', {}), ('topic', 'kind', [])])
def test_document_with_wrong_types(server, where, key, value):
    path = good(server, 'list_pairs')['document']
    doc = json.load(open(path))
    topic = doc['topics'][0]
    {'doc': doc, 'topic': topic, 'pair': topic['pairs'][0]}[where][key] = value
    with open(path, 'w') as f:
        json.dump(doc, f)
    assert 'not a document' in bad(server, 'list_pairs', document=path)


def test_long_texts_of_a_document_are_cut(server):
    path = good(server, 'list_pairs')['document']
    doc = json.load(open(path))
    doc['observed_at'] = doc['topics'][0]['kind'] = 'x' * 100000
    for pair in doc['topics'][0]['pairs']:
        pair['transport'] = pair['confidence'] = 'x' * 100000
    with open(path, 'w') as f:
        json.dump(doc, f)
    assert len(json.dumps(good(server, 'list_pairs', document=path))) < 5000


def test_deadline(server, tmp_path, monkeypatch):
    monkeypatch.setattr(mcp_server, 'CALL_SECONDS', 0.5)
    monkeypatch.setenv('FAKE_SLEEP', '60')
    start = time.monotonic()
    assert 'did not finish within 0.5 s' in bad(server, 'explain_code', code='x')
    assert time.monotonic() - start < 10
    assert gone(tmp_path)


def test_no_room(server, monkeypatch):
    def full(**kwargs):
        raise OSError('No space left on device')
    monkeypatch.setattr(mcp_server.tempfile, 'TemporaryFile', full)
    assert 'No space left' in bad(server, 'list_pairs')
    assert os.listdir(server.snapshots) == []


def test_other_rmw(server, fake, monkeypatch):
    path = good(server, 'list_pairs')['document']
    monkeypatch.setenv('RMW_IMPLEMENTATION', 'rmw_cyclonedds_cpp')
    assert 'rmw_cyclonedds_cpp' in bad(server, 'list_pairs')
    assert 'rmw_cyclonedds_cpp' in bad(server, 'doctor')
    good(server, 'list_pairs', document=path)                   # nothing is observed
    good(server, 'doctor', document=path)


# ---- paths ----

def test_paths(server, tmp_path):
    secret = tmp_path / 'secret.json'
    secret.write_text('{}')
    link = os.path.join(server.snapshots, 'link.json')
    os.symlink(secret, link)
    sibling = server.snapshots + 'x'
    for path in (str(secret), link, '-', '/etc/passwd', sibling,
                 server.snapshots + '/../' + os.path.basename(sibling)):
        for name, arguments in (
                ('list_pairs', {'document': path}), ('doctor', {'document': path}),
                ('diff', {'before': path, 'after': path})):
            assert 'neither' in bad(server, name, **arguments)
    assert 'regular file' in bad(server, 'list_pairs', document=server.snapshots)
    os.mkfifo(os.path.join(server.snapshots, 'fifo'))
    assert 'regular file' in bad(
        server, 'list_pairs', document=os.path.join(server.snapshots, 'fifo'))
    big = os.path.join(server.snapshots, 'big.json')
    with open(big, 'w') as f:
        f.truncate(mcp_server.MAX_DOCUMENT + 1)
    assert '64 MiB' in bad(server, 'list_pairs', document=big)


def test_allow_dir(fake, tmp_path):
    server = Server([str(tmp_path)])
    try:
        saved = good(server, 'list_pairs')['document']
        path = tmp_path / 'mine.json'
        path.write_text(open(saved).read())
        assert good(server, 'list_pairs', document=str(path))['total'] == 2
    finally:
        server.close()


def test_snapshots(server, monkeypatch):
    assert stat.S_IMODE(os.stat(server.snapshots).st_mode) == 0o700
    paths = [good(server, 'list_pairs')['document'] for _ in range(mcp_server.MAX_SNAPSHOTS + 1)]
    assert 'call list_pairs again' in bad(server, 'list_pairs', document=paths[0])
    monkeypatch.setenv('FAKE_EXIT', '2')
    for _ in range(3):
        bad(server, 'list_pairs')                               # takes no place
    good(server, 'list_pairs', document=paths[1])
    assert len(os.listdir(server.snapshots)) == mcp_server.MAX_SNAPSHOTS        # and no logs
    server.close()
    assert not os.path.exists(server.snapshots)


# ---- the process ----

MAIN = ('import sys, tempfile; tempfile.tempdir = sys.argv[1]; '
        'from fastdds_transport_viz_cli.mcp_server import serve; sys.exit(serve())')


def start(tmp_path):
    snapshots = tmp_path / 'tmp'
    snapshots.mkdir()
    return snapshots, subprocess.Popen(
        [sys.executable, '-c', MAIN, str(snapshots)],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)


def test_stdio(fake, tmp_path):
    snapshots, process = start(tmp_path)
    lines = [
        json.dumps(request('server/discover')), '', 'nonsense',
        json.dumps({'jsonrpc': '2.0', 'method': 'notifications/cancelled'}),
        json.dumps(request('tools/call', {'name': 'list_pairs', 'arguments': {}}))]
    out, err = process.communicate('\n'.join(lines).encode(), timeout=60)
    assert process.returncode == 0, err
    answers = [json.loads(line) for line in out.splitlines()]
    assert [a.get('id') for a in answers] == [7, None, 7]
    assert answers[2]['result']['isError'] is False
    assert os.listdir(snapshots) == []                          # removed at the end
    assert [stdin for _, stdin in fake()] == ['']               # not the client's input


@pytest.mark.parametrize('number', [signal.SIGTERM, signal.SIGHUP])
def test_signal_during_a_call(fake, tmp_path, monkeypatch, number):
    monkeypatch.setenv('FAKE_SLEEP', '60')
    snapshots, process = start(tmp_path)
    process.stdin.write(json.dumps(request('tools/call', {'name': 'list_pairs'})).encode())
    process.stdin.write(b'\n')
    process.stdin.flush()
    for _ in range(200):
        if (tmp_path / 'log').exists():
            break
        time.sleep(0.05)
    assert (tmp_path / 'log').exists()
    process.send_signal(number)
    out, err = process.communicate(timeout=20)
    assert (process.returncode, out) == (0, b''), err
    assert os.listdir(snapshots) == []
    assert gone(tmp_path)


# ---- merged documents of several hosts ----

HOSTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fixtures', 'hosts')


@pytest.fixture
def hosts(fake):
    server = Server(allow_dirs=[HOSTS])
    yield server
    server.close()


def merged(name):
    return os.path.join(HOSTS, name + '.merged.json')


def tamper(tmp_path, name, change):
    with open(merged(name)) as f:
        doc = json.load(f)
    change(doc)
    path = tmp_path / 'broken.json'
    path.write_text(json.dumps(doc))
    return Server(allow_dirs=[str(tmp_path)]), str(path)


def test_list_hosts_normal(hosts):
    result = good(hosts, 'list_hosts', document=merged('a'), limit=100)
    assert [(h['id'], h['state'], h['has_document'], h['warnings']) for h in result['hosts']] == [
        ('pc', 'connected', True, []), ('jetson', 'connected', True, [])]
    assert result['summary']['hosts'] == 2 and result['summary']['pairs'] == result['total'] == 5
    assert result['summary']['by_flag'] == {'views-disagree': 0, 'one-sided': 0, 'ambiguous': 0}
    assert all(r['seen_by'] == ['pc', 'jetson'] and r['flags'] == [] for r in result['pairs'])
    assert {r['topic'] for r in result['pairs']} == {'/chatter', '/parameter_events'}
    assert result['warnings'] == []


def test_list_hosts_ambiguous(hosts):
    result = good(hosts, 'list_hosts', document=merged('b'), limit=100)
    assert [h['id'] for h in result['hosts']] == ['jetson-a', 'jetson-b']
    assert result['hosts'][0]['warnings'] == ['host-id-collision']
    assert result['warnings'][0]['code'] == 'host-id-collision'
    assert result['warnings'][0]['hosts'] == ['jetson-a', 'jetson-b']
    assert result['summary']['by_flag']['ambiguous'] > 0
    assert any(r['flags'] == ['ambiguous'] for r in result['pairs'])


def test_list_hosts_one_sided(hosts):
    result = good(hosts, 'list_hosts', document=merged('c'), limit=100)
    sided = [r for r in result['pairs'] if 'one-sided' in r['flags']]
    assert sided and all(r['seen_by'] == ['jetson'] for r in sided)
    assert result['summary']['by_flag']['one-sided'] == len(sided)
    assert any(r['seen_by'] == ['pc', 'jetson'] for r in result['pairs'])


def test_list_hosts_clock_and_state(hosts, tmp_path):
    def change(doc):
        doc['hosts'][0]['clock'] = {'offset_ns': -5, 'error_ns': 2, 'rtt_ns': 9, 'samples': 3}
        doc['hosts'][1].update(state='unreachable', error='timed out', document=None)
    server, path = tamper(tmp_path, 'a', change)
    try:
        first, second = good(server, 'list_hosts', document=path)['hosts']
    finally:
        server.close()
    assert (first['clock_offset_ns'], first['clock_error_ns']) == (-5, 2)
    assert (second['state'], second['has_document'], second['error']) == (
        'unreachable', False, 'timed out')


def test_list_hosts_is_paged(hosts):
    first = good(hosts, 'list_hosts', document=merged('b'), limit=3)
    assert (first['total'], len(first['pairs']), first['next_offset']) == (7, 3, 3)
    rest = good(hosts, 'list_hosts', document=merged('b'), limit=100, offset=3)
    assert len(rest['pairs']) == 4 and rest['next_offset'] is None
    every = good(hosts, 'list_hosts', document=merged('b'), limit=100)['pairs']
    assert first['pairs'] + rest['pairs'] == every


def test_list_hosts_needs_a_merged_document(hosts, server):
    path = good(server, 'list_pairs')['document']
    assert 'not a merged document' in bad(server, 'list_hosts', document=path)
    assert "'document' is required" in bad(hosts, 'list_hosts')


def test_list_hosts_refuses_other_paths(hosts, tmp_path):
    other = tmp_path / 'm.json'
    other.write_text(open(merged('a')).read())
    assert '--allow-dir' in bad(hosts, 'list_hosts', document=str(other))


def test_list_pairs_of_a_host(hosts):
    pc = good(hosts, 'list_pairs', document=merged('a'), host='pc', limit=100)
    jetson = good(hosts, 'list_pairs', document=merged('a'), host='jetson', limit=100)
    assert pc['host'] == 'pc' and jetson['host'] == 'jetson'
    with open(merged('a')) as f:
        docs = {h['id']: h['document'] for h in json.load(f)['hosts']}
    for result, name in ((pc, 'pc'), (jetson, 'jetson')):
        expected = [p for t in docs[name]['topics'] for p in t['pairs']]
        assert result['total'] == len(expected) > 0
        assert result['summary']['pairs'] == len(expected)
        assert result['summary']['observed_at'] == docs[name]['observed_at']
    # the two documents differ, so a host that is ignored would show
    assert pc['pairs'] != jetson['pairs'] or pc['summary'] != jetson['summary']


def test_host_is_not_ignored(hosts, tmp_path):
    def change(doc):
        doc['hosts'][1]['document']['topics'] = []
    server, path = tamper(tmp_path, 'a', change)
    try:
        assert good(server, 'list_pairs', document=path, host='jetson')['total'] == 0
        assert good(server, 'list_pairs', document=path, host='pc')['total'] > 0
    finally:
        server.close()


def test_list_pairs_unknown_host(hosts):
    text = bad(hosts, 'list_pairs', document=merged('a'), host='nope')
    assert "unknown host 'nope'" in text and 'pc' in text and 'jetson' in text


def test_list_pairs_of_a_merged_document_needs_a_host(hosts):
    text = bad(hosts, 'list_pairs', document=merged('b'))
    assert "needs 'host'" in text and 'jetson-a' in text and 'jetson-b' in text


def test_host_without_a_document(hosts, tmp_path):
    def change(doc):
        doc['hosts'][0].update(state='unreachable', document=None)
    server, path = tamper(tmp_path, 'a', change)
    try:
        assert 'no document' in bad(server, 'list_pairs', document=path, host='pc')
    finally:
        server.close()


def test_host_of_a_single_host_document(hosts, server):
    path = good(server, 'list_pairs')['document']
    assert 'merged' in bad(server, 'list_pairs', document=path, host='pc')
    assert "'host' needs 'document'" in bad(server, 'list_pairs', host='pc')


@pytest.mark.parametrize('change', [
    lambda d: d.update(hosts={}),
    lambda d: d.update(hosts=[1]),
    lambda d: d['hosts'].append({'id': 'x'}),
    lambda d: d['hosts'][0].update(state='gone'),
    lambda d: d['hosts'][0].update(id=7),
    lambda d: d['hosts'][0].update(document=[]),
    lambda d: d['hosts'][0].update(clock={'offset_ns': 1}),
    lambda d: d.pop('pairs'),
    lambda d: d.update(merged_schema_version=2),
])
def test_broken_hosts_are_rejected(hosts, tmp_path, change):
    server, path = tamper(tmp_path, 'a', change)
    try:
        assert bad(server, 'list_hosts', document=path)
        assert bad(server, 'list_pairs', document=path, host='pc')
    finally:
        server.close()


def test_list_hosts_is_capped(hosts, tmp_path):
    def swell(doc):
        doc['warnings'] = [
            {'code': f'w{i}', 'hosts': ['pc'] * 50, 'detail': 'd' * 5000} for i in range(500)]
        for host in doc['hosts']:
            host['error'] = 'e' * 5000
        view = {
            'host': 'h' * 1000, 'transport': 't', 'confidence': 'c',
            'problem_codes': ['p' * 500] * 100}
        for pair in doc['pairs']:
            pair['views'] = [view] * 100
            pair['seen_by'] = ['h' * 1000] * 100
    server, path = tamper(tmp_path, 'a', swell)
    try:
        for limit in (1, 100):
            result = good(server, 'list_hosts', document=path, limit=limit)
            assert len(mcp_server._dumps(result)) <= mcp_server.MAX_RESULT
            assert result['head_truncated'] is True and result['pairs']
        assert result['truncated'] is True
        assert len(result['pairs'][0]['views']) <= mcp_server.MAX_VIEWS
    finally:
        server.close()


@pytest.mark.parametrize('fill', ['\U0001F600' * 256, '\x01' * 256, 'x' * 256],
                         ids=['astral', 'control', 'ascii'])
def test_list_hosts_row_fits_by_bytes(hosts, tmp_path, fill):
    def swell(doc):
        for pair in doc['pairs'][:1]:
            pair['flags'] = ['one-sided'] * 100000
            for key in ('topic', 'writer', 'reader', 'authority'):
                pair[key] = fill
            pair['seen_by'] = [fill] * 100
            pair['views'] = [{
                'host': fill, 'transport': fill, 'confidence': fill,
                'problem_codes': [fill] * 100}] * 100
    server, path = tamper(tmp_path, 'a', swell)
    try:
        for arguments in ({'limit': 1}, {}):
            result = good(server, 'list_hosts', document=path, **arguments)
            assert len(mcp_server._dumps(result)) <= mcp_server.MAX_RESULT
            assert result['pairs']
            assert result['pairs'][0]['flags'] == ['one-sided']
    finally:
        server.close()


def test_list_hosts_path_is_the_one_of_list_pairs(hosts, tmp_path):
    link = tmp_path / 'link.json'
    link.symlink_to(merged('a'))
    server = Server(allow_dirs=[str(tmp_path), HOSTS])
    try:
        hosts_path = good(server, 'list_hosts', document=str(link))['document']
        pairs_path = good(server, 'list_pairs', document=str(link), host='pc')['document']
        assert hosts_path == pairs_path == os.path.realpath(merged('a'))
    finally:
        server.close()


def test_list_hosts_big_document_is_rejected(hosts, tmp_path):
    big = tmp_path / 'big.json'
    with open(big, 'w') as f:
        f.truncate(mcp_server.MAX_DOCUMENT + 1)
    server = Server(allow_dirs=[str(tmp_path)])
    try:
        assert '64 MiB' in bad(server, 'list_hosts', document=str(big))
    finally:
        server.close()

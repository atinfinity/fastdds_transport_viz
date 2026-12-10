# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""ros2 transport graph: a document as Mermaid or DOT, without DDS."""
import argparse
import io
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree

from fastdds_transport_viz_cli import graph
from fastdds_transport_viz_cli.verb.graph import GraphVerb
import pytest

# A name that tries to leave a label in either format, with what #280 names.
HOSTILE = ('a"]\n    x --> y\n"; }\\N\\l\\"<b>&amp;#quot;`*_|{}[]()%:;\x1b[31m\r\t\x7f\x85'
           '\u202e\u2028\ud800 日本語 é\\')

# One statement of what `ros2 transport graph` writes, per line.
_M = r'(?:[A-Za-z0-9 /_.,!?-]|#\d+;|[^\x00-\x7f])*'
MERMAID_LINES = re.compile(
    r'flowchart LR'
    rf'|    subgraph h\d+\["{_M}"\]'
    rf'|        n\d+\["{_M}"\]'
    r'|    end'
    rf'|    n\d+ (?:-->|-\.->)\|"{_M}(?:<br/>{_M})?"\| n\d+'
    r'|    linkStyle \d+ stroke:#[0-9a-f]{6}(?:,color:#[0-9a-f]{6})?')
_D = r'(?:[^"\\&\x00-\x1f\x7f]|\\\\|\\"|&amp;)*'      # no escape but \\ and \", no entity
DOT_LINES = re.compile(
    r'digraph transport \{'
    r'|    rankdir=LR;'
    r'|    node \[shape=box, style=rounded\];'
    r'|    subgraph cluster_h\d+ \{'
    rf'|        label="{_D}";'
    rf'|        n\d+ \[label="{_D}"\];'
    r'|    \}'
    rf'|    n\d+ -> n\d+ \[label="{_D}(?:\\n{_D})?", color="#[0-9a-f]{{6}}"'
    r'(?:, fontcolor="#[0-9a-f]{6}", style=dashed)?\];'
    r'|\}')
LINES = {'mermaid': MERMAID_LINES, 'dot': DOT_LINES}
SVG = '{http://www.w3.org/2000/svg}'


def endpoint(guid, node, host='alpha', participant=None):
    return {'guid': guid, 'node': node, 'host': host,
            'participant_guid_prefix': participant or guid.split('|')[0]}


def pair(writer, reader, transport='SHM', **kwargs):
    return {'writer_guid': writer, 'reader_guid': reader, 'transport': transport,
            'confidence': 'certain', 'warnings': [], **kwargs}


def topic(name, writers, readers, pairs):
    return {'topic': name, 'writers': writers, 'readers': readers, 'pairs': pairs}


def document(*topics):
    return {'schema_version': 1, 'topics': list(topics)}


def small():
    """Two hosts, three nodes; a bundle of two topics, a likely pair and a warning."""
    talker = endpoint('1|w', '/talker')
    listener = endpoint('2|r', '/listener')
    far = endpoint('3|r', '/far', host='beta')
    return document(
        topic('/chatter', [talker], [listener, far], [
            pair('1|w', '2|r'),
            pair('1|w', '3|r', 'UDPv4', warnings=['udp-b', 'udp-a'])]),
        topic('/other', [talker], [listener], [pair('1|w', '2|r', confidence='likely')]),
        topic('/back', [endpoint('2|w', '/listener')], [endpoint('1|r', '/talker')], [
            pair('2|w', '1|r', 'DATA_SHARING')]))


def hostile():
    """Every text that is drawn is HOSTILE."""
    writer = endpoint('1|w', HOSTILE + 'w', host=HOSTILE)
    reader = endpoint('2|r', '', host=HOSTILE + 'h', participant=HOSTILE)
    return document(topic(HOSTILE, [writer], [reader], [
        pair('1|w', '2|r', HOSTILE, warnings=[HOSTILE])]))


def find(*parts):
    for root in (os.environ.get('FTV_WEB_DIR'), *pathlib.Path(__file__).resolve().parents):
        path = pathlib.Path(root or '/nonexistent').joinpath(*parts)
        if path.is_file():
            return path
    pytest.skip(f"{'/'.join(parts)} is not here")


def arguments(*argv):
    parser = argparse.ArgumentParser()
    GraphVerb().add_arguments(parser, 'ros2 transport')
    return parser.parse_args(list(argv))


def run(*argv):
    return GraphVerb().main(args=arguments(*map(str, argv)))


@pytest.fixture
def saved(tmp_path):
    def write(content):
        path = tmp_path / 'document.json'
        path.write_text(content if isinstance(content, str) else json.dumps(content))
        return path
    return write


def svg(dot):
    """Return the titles of the nodes, edges and clusters and the texts that dot draws."""
    if not shutil.which('dot'):
        pytest.skip('dot of Graphviz is not installed')
    done = subprocess.run(['dot', '-Tsvg'], input=dot.encode(), capture_output=True, timeout=60)
    assert done.returncode == 0 and done.stderr == b'', done.stderr
    root = xml.etree.ElementTree.fromstring(done.stdout)
    groups = [g for g in root.iter(f'{SVG}g') if g.get('class') in ('node', 'edge', 'cluster')]
    titles = sorted((g.get('class'), g.find(f'{SVG}title').text) for g in groups)
    # dot draws a space after a space as a no-break space
    return titles, sorted(
        t.text.replace('\xa0', ' ') for g in groups for t in g.iter(f'{SVG}text'))


def test_printable_is_that_of_transport_viz():      # test_render.cpp, #280
    assert graph.printable('a\x1bb\nc\rd\te\x7ff\\g') == 'a\\x1bb\\nc\\rd\\te\\x7ff\\\\g'
    assert graph.printable('\x85\u202e\u2066\u200e\u061c\u2028\u2029') == (
        '\\u0085\\u202e\\u2066\\u200e\\u061c\\u2028\\u2029')
    assert graph.printable('日本語 é 🙂') == '日本語 é 🙂'
    assert graph.printable('\ud800') == '\\ud800'       # json.loads() gives a lone surrogate


def test_the_model():
    hosts, edges = graph.build(small())
    assert hosts == {'alpha': ['/listener', '/talker'], 'beta': ['/far']}
    talker, listener, far = ('alpha', '/talker'), ('alpha', '/listener'), ('beta', '/far')
    assert edges == {
        (listener, talker, 'DATA_SHARING'): {'topics': 1, 'likely': False, 'warnings': set()},
        (talker, listener, 'SHM'): {'topics': 2, 'likely': True, 'warnings': set()},
        (talker, far, 'UDPv4'): {'topics': 1, 'likely': False, 'warnings': {'udp-a', 'udp-b'}},
    }


def test_two_pairs_of_one_topic_are_one_topic():
    writer = endpoint('1|w', '/talker')
    readers = [endpoint('2|r', '/listener'), endpoint('2|s', '/listener')]
    _, edges = graph.build(document(
        topic('/chatter', [writer], readers, [pair('1|w', '2|r'), pair('1|w', '2|s')])))
    assert [e['topics'] for e in edges.values()] == [1]


def test_a_node_of_one_name_on_two_hosts_is_two_nodes():
    hosts, edges = graph.build(document(topic(
        '/chatter', [endpoint('1|w', '/node', 'alpha')], [endpoint('2|r', '/node', 'beta')],
        [pair('1|w', '2|r', 'UDPv4')])))
    assert hosts == {'alpha': ['/node'], 'beta': ['/node']}
    assert list(edges) == [(('alpha', '/node'), ('beta', '/node'), 'UDPv4')]


def test_an_endpoint_without_a_node_is_of_the_node_of_its_participant():
    # a service endpoint; without any node name, the participant; the rmw's unknown name is none
    named = endpoint('1|w', '/server')
    request = endpoint('1|x', '', participant='1')
    alone = endpoint('9.9|r', graph.UNKNOWN_NODE_NAME)
    hosts, _ = graph.build(document(
        topic('/chatter', [named], [], []),
        topic('/service', [request], [alone], [pair('1|x', '9.9|r')])))
    assert hosts == {'alpha': ['/server', 'participant 9.9']}


def test_a_pair_whose_endpoints_are_not_in_the_document():
    hosts, _ = graph.build(document(topic('/chatter', [], [], [
        pair('1|w', '2|r', writer_node='/talker', writer_host='alpha', reader_node=''),
        pair(None, 5)])))
    assert hosts == {'?': ['?'], 'alpha': ['/talker']}


def test_a_host_without_a_name_is_its_id():
    writer = {**endpoint('1|w', '/talker', host=''), 'host_id': '010f40ec'}
    hosts, _ = graph.build(document(topic(
        '/chatter', [writer], [endpoint('2|r', '/listener', host=None)], [pair('1|w', '2|r')])))
    assert hosts == {'010f40ec': ['/talker'], '?': ['/listener']}


def test_a_folded_buffer_companion_topic_is_not_counted():
    # <topic>/_buf_cpu of rmw_fastrtps_cpp: its counters are in the pairs of the parent
    fixture = find('src', 'fastdds_transport_viz', 'test', 'fixtures', 'buffer_companion.json')
    hosts, edges = graph.build(json.loads(fixture.read_text()))
    assert list(hosts.values()) == [['/large_array_pub', '/large_array_sub']]
    assert [(key[2], edge['topics']) for key, edge in edges.items()] == [('SHM', 1)]


def test_a_companion_topic_with_an_endpoint_of_its_own_is_counted():
    writer = endpoint('1|w', '/talker')
    folded = {**endpoint('1|x', '/talker'), 'buffer_parent_guid': '1|w'}
    reader, own = endpoint('2|r', '/listener'), endpoint('2|s', '/listener')
    _, edges = graph.build(document(
        topic('/a', [writer], [reader], [pair('1|w', '2|r')]),
        topic('/a/_buf_cpu', [folded], [own], [pair('1|x', '2|s')]),
        topic('/b/_buf_cpu', [], [], [pair('1|w', '2|r')])))
    assert [e['topics'] for e in edges.values()] == [3]


def test_filters():
    def nodes(**kwargs):
        hosts, _ = graph.build(small(), **{k: re.compile(v) for k, v in kwargs.items()})
        return sorted(name for names in hosts.values() for name in names)
    assert nodes(topic='^/back$') == ['/listener', '/talker']
    assert nodes(topic='chat') == ['/far', '/listener', '/talker']
    assert nodes(node='^/far$') == ['/far', '/talker']      # the writer or the reader
    assert nodes(topic='^/other$', node='far') == []


MERMAID = """\
flowchart LR
    subgraph h0["alpha"]
        n0["/listener"]
        n1["/talker"]
    end
    subgraph h1["beta"]
        n2["/far"]
    end
    n0 -->|"DATA_SHARING, 1 topic"| n1
    n1 -->|"SHM?, 2 topics"| n0
    n1 -.->|"UDPv4, 1 topic<br/>! udp-a, udp-b"| n2
    linkStyle 0 stroke:#ff7f0e
    linkStyle 1 stroke:#2ca02c
    linkStyle 2 stroke:#1f77b4,color:#cf222e
"""

DOT = """\
digraph transport {
    rankdir=LR;
    node [shape=box, style=rounded];
    subgraph cluster_h0 {
        label="alpha";
        n0 [label="/listener"];
        n1 [label="/talker"];
    }
    subgraph cluster_h1 {
        label="beta";
        n2 [label="/far"];
    }
    n0 -> n1 [label="DATA_SHARING, 1 topic", color="#ff7f0e"];
    n1 -> n0 [label="SHM?, 2 topics", color="#2ca02c"];
    n1 -> n2 [label="UDPv4, 1 topic\\n! udp-a, udp-b", color="#1f77b4", fontcolor="#cf222e", \
style=dashed];
}
"""


@pytest.mark.parametrize('fmt, expected', [('mermaid', MERMAID), ('dot', DOT)])
def test_the_text(fmt, expected):
    assert graph.convert(small(), fmt) == expected


def test_what_dot_draws():
    titles, texts = svg(graph.convert(small(), 'dot'))
    assert titles == [
        ('cluster', 'cluster_h0'), ('cluster', 'cluster_h1'),
        ('edge', 'n0->n1'), ('edge', 'n1->n0'), ('edge', 'n1->n2'),
        ('node', 'n0'), ('node', 'n1'), ('node', 'n2')]
    assert texts == sorted([
        'alpha', 'beta', '/listener', '/talker', '/far', 'DATA_SHARING, 1 topic',
        'SHM?, 2 topics', 'UDPv4, 1 topic', '! udp-a, udp-b'])


def test_an_escaped_name():
    assert graph.mermaid_text('/a_b-c.d, e"]#quot;`\\') == (
        '/a_b-c.d, e#34;#93;#35;quot#59;#96;#92;')
    assert graph.dot_text('a"b\\N&lt;\\') == 'a\\"b\\\\N&amp;lt;\\\\'


@pytest.mark.parametrize('fmt', graph.FORMATS)
def test_no_name_leaves_its_label(fmt):
    text = graph.convert(hostile(), fmt)
    lines = text.splitlines()
    assert all(LINES[fmt].fullmatch(line) for line in lines), text
    # as many statements as a document of plain names gives
    plain = json.loads(json.dumps(hostile()).replace(json.dumps(HOSTILE)[1:-1], 'x'))
    assert len(lines) == len(graph.convert(plain, fmt).splitlines())
    assert not re.search(r'[\x00-\x09\x0b-\x1f\x7f-\x9f\u202e\u2028\ud800]', text)
    assert '日本語 é' in text
    text.encode('utf-8')


def test_dot_draws_the_names_as_they_are_printed():
    titles, texts = svg(graph.convert(hostile(), 'dot'))
    assert titles == [
        ('cluster', 'cluster_h0'), ('cluster', 'cluster_h1'), ('edge', 'n0->n1'),
        ('node', 'n0'), ('node', 'n1')]
    name = graph.printable(HOSTILE)
    assert texts == sorted([
        name, name + 'h', name + 'w', f'participant {name}', f'{name}, 1 topic', f'! {name}'])


@pytest.mark.parametrize('fmt', graph.FORMATS)
@pytest.mark.parametrize('sample', [
    'sample.json', 'sample_all.json', 'services.json', 'shm_split.json', 'easy_mode.json',
    'diff_before.json', 'diff_after.json'])
def test_the_samples(fmt, sample, capsys):
    assert run(find('web', 'sample', sample), '--format', fmt) == 0
    captured = capsys.readouterr()
    assert captured.err == ''
    assert all(LINES[fmt].fullmatch(line) for line in captured.out.splitlines()), captured.out
    if fmt == 'dot' and shutil.which('dot'):
        svg(captured.out)


def test_a_split_of_ipc_namespaces_is_a_warning_on_the_edge(capsys):
    assert run(find('web', 'sample', 'shm_split.json'), '--node', 'talker|listener') == 0
    assert '-.->|"NONE, 2 topics<br/>! shm-ipc-namespace-split"|' in capsys.readouterr().out


def test_the_colours_are_those_of_the_viewer():
    css = find('web', 'style.css').read_text()
    # the light tokens of :root; the dark scheme overrides them further down
    css = css.split('@media (prefers-color-scheme: dark)')[0]
    css = dict(re.findall(r'--([a-z0-9-]+): (#[0-9a-f]{6});', css))
    assert graph.COLORS == {
        'UDPv4': css['c-udpv4'], 'UDPv6': css['c-udpv6'], 'TCPv4': css['c-tcp'],
        'TCPv6': css['c-tcp'], 'SHM': css['c-shm'], 'DATA_SHARING': css['c-ds'],
        'NONE': css['c-none']}
    assert graph.WARNING_COLOR == css['warn']


def many(edges):
    readers = [endpoint(f'{i}|r', f'/n{i}') for i in range(edges)]
    return document(topic('/chatter', [endpoint('w|w', '/talker')], readers, [
        pair('w|w', r['guid']) for r in readers]))


def test_a_graph_too_large_for_mermaid(saved, capsys):
    assert run(saved(many(201))) == 1
    captured = capsys.readouterr()
    assert captured.out == ''
    assert captured.err == (
        'ros2 transport graph: 201 edges, over the limit of 200: narrow it with --topic or '
        '--node, use --format dot, or raise --max-edges\n')
    assert run(saved(many(200))) == 0
    assert run(saved(many(201)), '--max-edges', 0) == 0
    assert run(saved(many(201)), '--node', '/n1$') == 0
    assert run(saved(many(201)), '--format', 'dot') == 0
    assert capsys.readouterr().err == ''


def test_a_limit_for_dot(saved, capsys):
    assert run(saved(many(3)), '--format', 'dot', '--max-edges', 2) == 1
    assert capsys.readouterr().err == (
        'ros2 transport graph: 3 edges, over the limit of 2: narrow it with --topic or --node, '
        'or raise --max-edges\n')


@pytest.mark.parametrize('content, message', [
    ('{', 'is not JSON'), ('', 'is not JSON'), ('[' * 100000, 'is not JSON'),
    ('[]', 'not a document of --json'), ('{"schema_version": 2, "topics": []}', 'not a document'),
    ('{"schema_version": 1, "topics": {}}', 'not a document'),
    (document(), 'no pair in the document, so no graph'),
    (document(5, {'pairs': 5}, {'pairs': [5]}, {'writers': 5, 'readers': [5]}), 'no pair in'),
])
def test_no_graph(saved, capsys, content, message):
    assert run(saved(content)) == 1
    captured = capsys.readouterr()
    assert captured.out == ''
    assert captured.err.startswith('ros2 transport graph: ') and message in captured.err
    assert captured.err.count('\n') == 1


def test_no_pair_that_the_filters_leave(saved, capsys):
    assert run(saved(small()), '--topic', 'nothing') == 1
    assert 'no pair that --topic and --node leave in the document' in capsys.readouterr().err


def test_bytes_that_are_no_text(tmp_path, capsys):
    (tmp_path / 'document.json').write_bytes(b'{"schema_version": 1, "topics": ["\xff"]}')
    assert run(tmp_path / 'document.json') == 1
    assert 'is not JSON' in capsys.readouterr().err


def test_values_of_another_type(saved, capsys):
    odd = pair('1|w', '2|r', transport=5, warnings=[5, None, 'code'], confidence=[])
    assert run(saved(document(topic(
        5, [endpoint('1|w', 5, host=[])], [endpoint('2|r', {}, host=5)], [odd, odd])))) == 0
    assert '-.->|"?, 1 topic<br/>! code"|' in capsys.readouterr().out


def test_no_such_document(tmp_path, capsys):
    assert run(tmp_path / 'none.json') == 1
    assert capsys.readouterr().err == (
        f"ros2 transport graph: cannot read {tmp_path / 'none.json'}: No such file or directory\n")


def test_stdin(capsys, monkeypatch):
    stdin = io.TextIOWrapper(io.BytesIO(json.dumps(small()).encode()))
    monkeypatch.setattr('sys.stdin', stdin)
    assert run('-', '--format', 'dot') == 0
    assert capsys.readouterr().out == DOT
    monkeypatch.setattr('sys.stdin', io.TextIOWrapper(io.BytesIO(b'no')))
    assert run('-') == 1
    assert 'the input is not JSON' in capsys.readouterr().err
    monkeypatch.setattr('sys.stdin', None)
    assert run('-') == 1
    assert 'stdin is closed' in capsys.readouterr().err


def test_a_reader_that_left(saved):
    # more than a pipe holds, into a pipe that nobody reads: exit 1 and no traceback
    path = saved(many(5000))
    code = ('import sys; from fastdds_transport_viz_cli.graph import run; '
            f'sys.exit(run({str(path)!r}, "dot"))')
    read_end, write_end = os.pipe()
    os.close(read_end)
    try:
        done = subprocess.run(
            [sys.executable, '-c', code], stdout=write_end, stderr=subprocess.PIPE, timeout=60,
            env={**os.environ, 'PYTHONPATH': os.pathsep.join(p for p in sys.path if p)})
    finally:
        os.close(write_end)
    assert done.returncode == 1
    assert done.stderr == b''


@pytest.mark.parametrize('argv', [
    [], ['a.json', '--format', 'svg'], ['a.json', '--topic', '('], ['a.json', '--node', '['],
    ['a.json', '--max-edges', '-1'], ['a.json', '--max-edges', 'many'], ['a.json', 'b.json'],
])
def test_usage(argv, capsys):
    with pytest.raises(SystemExit) as exit_:
        arguments(*argv)
    assert exit_.value.code == 2
    assert capsys.readouterr().err.startswith('usage:')


def example(page, fence):
    text = find('docs', page).read_text()
    return re.search(rf'```{fence}\n(.*?)```', text[text.index('## `graph`'):], re.S).group(1)


@pytest.mark.parametrize('page', ['cli.md', 'cli.ja.md'])
@pytest.mark.parametrize('fmt, fence', [('mermaid', 'mermaid'), ('dot', 'dot')])
def test_the_examples_of_the_documentation(page, fmt, fence, capsys):
    assert run(find('web', 'sample', 'sample_all.json'), '--format', fmt,
               '--topic', '^/(chatter|bounded)$') == 0
    assert example(page, fence) == capsys.readouterr().out

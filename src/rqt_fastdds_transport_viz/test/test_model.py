# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The rows and the details of a document; needs no Qt."""
import copy
import json
import pathlib

import pytest

from rqt_fastdds_transport_viz import model
from rqt_fastdds_transport_viz.model import Model
from rqt_fastdds_transport_viz.model import text

SAMPLES = pathlib.Path(__file__).resolve().parents[3] / 'web' / 'sample'

PAIR = {
    'writer_guid': 'w', 'reader_guid': 'r', 'writer_node': '/talker', 'reader_node': '/listener',
    'writer_host': 'a', 'reader_host': 'b', 'transport': 'SHM', 'confidence': 'certain',
    'locator': {'kind': 'SHM', 'address': '', 'port': 7413, 'multicast': False},
    'reasons': ['same-host-guid', 'both-shm-locators'], 'warnings': [],
    'problem_codes': ['same-host-guid', 'both-shm-locators'],
    'measured': {'available': False, 'transports': [], 'locators': []},
}


def pair(writer='w', **more):
    return {**copy.deepcopy(PAIR), 'writer_guid': writer, **more}


def topic(name='/chatter', pairs=(), **more):
    return {
        'topic': name, 'dds_topic': 'rt' + name, 'type': 'std_msgs/msg/String', 'kind': 'topic',
        'direction': '', 'unmatched_reasons': [], 'pairs': list(pairs), **more}


def document(*topics, **more):
    return {
        'schema_version': 1, 'domain': 0, 'observed_at': '2026-12-01T00:00:00Z',
        'topics': list(topics), 'stats': {'enabled': False}, 'discovery': {'complete': True},
        'reason_code_descriptions': {'same-host-guid': 'One host.', 'bad': 'It is bad.'},
        'reason_code_remedies': {'same-host-guid': None, 'bad': 'Mend it.'},
        'reason_code_severities': {
            'same-host-guid': 'info', 'both-shm-locators': 'info', 'bad': 'warning',
            'no-matching-reader': 'info', 'type-mismatch': 'error'}, **more}


def model_of(*topics, **more):
    m = Model()
    m.apply(document(*topics, **more))
    return m


BAD = {'warnings': ['bad'], 'problem_codes': ['bad', 'same-host-guid', 'both-shm-locators']}


def test_rows():
    rows = model_of(
        topic(pairs=[pair(), pair('w2'), pair('w3', transport='UDPv4', **BAD)])).rows()
    (t,) = rows.topics
    assert t.name == '/chatter'
    assert t.transports == 'SHM x2, UDPv4'
    assert t.problem
    assert [p.transport for p in t.pairs] == ['SHM', 'SHM', 'UDPv4']
    assert t.pairs[0].key == ('/chatter', 'w', 'r')
    assert t.pairs[0].name == '/talker -> /listener'
    assert (t.pairs[0].codes, t.pairs[0].problem) == ('+2', False)
    assert (t.pairs[2].codes, t.pairs[2].problem) == ('bad, +2', True)
    assert t.pairs[0].measured == ''
    assert rows.hidden == 0 and rows.filter_error is None
    assert rows.summary == (
        'domain 0 | 2026-12-01T00:00:00Z | 1 topics, 3 pairs, 1 with problems | +0 ~0 -0')


def test_what_doctor_leaves_out_is_not_a_problem():
    # a warning that a more telling code stands for is in warnings, not in problem_codes
    row = model_of(topic(pairs=[pair(
        warnings=['bad'], problem_codes=['same-host-guid'])])).rows().topics[0].pairs[0]
    assert not row.problem
    assert row.codes == '+3'


def test_an_unknown_severity_is_a_problem():
    row = model_of(topic(pairs=[pair(problem_codes=['new-code'])])).rows().topics[0].pairs[0]
    assert row.problem and row.codes == 'new-code, +2'


def test_a_document_without_severities():
    p = pair(warnings=['bad'])
    del p['problem_codes']
    m = model_of(topic(pairs=[p]), reason_code_severities=None)
    assert m.rows().topics[0].pairs[0].codes == 'bad, +2'
    assert '\nbad\n    It is bad.' in m.detail(('/chatter', 'w', 'r'))


def test_none_is_a_problem():
    (t,) = model_of(topic(pairs=[pair(transport='NONE')])).rows().topics
    assert t.pairs[0].problem and t.problem


def test_filter():
    m = model_of(
        topic('/a', [pair(), pair('w2', writer_node='/other', reader_node='/one')]),
        topic('/b', [pair('w3', reader_node='/third')]), topic('/lonely'))
    assert [t.name for t in m.rows('^/lon').topics] == ['/lonely']
    (t,) = m.rows('^/other$').topics
    assert [p.key[1] for p in t.pairs] == ['w2']
    assert [p.key[1] for p in m.rows('third').topics[0].pairs] == ['w3']
    assert len(m.rows('^/a$').topics[0].pairs) == 2
    assert m.rows('nothing').topics == []


@pytest.mark.parametrize('bad', ['(', '*', 'a{99999999999999999999}', '(' * 5000])
def test_an_invalid_filter_shows_everything(bad):
    rows = model_of(topic(pairs=[pair()])).rows(bad)
    assert len(rows.topics) == 1
    assert rows.filter_error.startswith('invalid filter: ')


def test_problems_only():
    m = model_of(
        topic('/fine', [pair()]), topic('/bad', [pair(), pair('w2', **BAD)]),
        topic('/alone', unmatched_reasons=['no-matching-reader']),
        topic('/types', unmatched_reasons=['type-mismatch']))
    rows = m.rows(problems_only=True)
    assert [t.name for t in rows.topics] == ['/bad', '/types']
    assert [p.key[1] for p in rows.topics[0].pairs] == ['w2']
    assert rows.topics[1].codes == 'type-mismatch'
    assert len(m.rows().topics) == 4
    assert '1 with problems' in rows.summary


def test_services_and_actions():
    m = model_of(
        topic('/add', kind='service', direction='to_server'),
        topic('/fib', kind='action', direction='to_client'),
        topic('raw', kind='other'), topic('/x', kind='service', direction='?'))
    assert [t.name for t in m.rows().topics] == [
        '/add [service, to server]', '/fib [action, to client]', 'raw', '/x [service]']


def test_measured():
    def shown(measured, enabled=True):
        m = model_of(topic(pairs=[pair(measured=measured)]), stats={'enabled': enabled})
        return m.rows().topics[0].pairs[0].measured, m.detail(('/chatter', 'w', 'r'))

    seen = {'available': True, 'transports': ['SHM', 'UDPv4'], 'locators': [
        {'kind': 'UDPv4', 'address': '10.0.0.1', 'port': 7411}],
        'delivered_per_s': 9.99, 'delivered_per_s_lower_bound': True,
        'latency_s': {'mean': 0.000125}, 'reliability': {'lost_packets': 3}}
    cell, words = shown(seen)
    assert cell == 'SHM+UDPv4'
    assert 'measured: SHM+UDPv4, UDPv4 10.0.0.1:7411' in words
    assert 'at least 9.99 samples/s' in words
    assert '125 us' in words
    assert '3 packets between' in words
    cell, words = shown({'available': True, 'transports': [], 'latency_s': None})
    assert cell == '-' and 'measured: no packets' in words and 'latency' not in words
    cell, words = shown({'available': False})
    assert cell == '-' and 'measured: nothing' in words
    cell, words = shown(seen, enabled=False)
    assert cell == '' and 'measured' not in words
    assert 'sent:' not in shown(seen)[1]
    _, words = shown({**seen, 'packets': 12, 'bytes': 1580.0})
    assert 'sent: 12 packets, 1580 bytes to the locators of the reader' in words


def numbers(measured, enabled=True, **more):
    m = model_of(topic(pairs=[pair(measured=measured)], **more), stats={'enabled': enabled})
    (t,) = m.rows().topics
    return t.latency, t.pairs[0].latency, t.pairs[0].hz


@pytest.mark.parametrize('seconds, words', [
    (0.00012662156338028168, '127 µs'), (2.5e-8, '25.0 ns'), (1.5e-9, '1.50 ns'), (0, '0.00 ns'),
    (0.0015, '1.50 ms'), (0.25, '250 ms'), (2, '2.00 s'), (5000, '5000 s'), (-0.002, '-2.00 ms'),
])
def test_latency_is_written_as_on_the_command_line(seconds, words):
    measured = {'available': True, 'latency_s': {'mean': seconds, 'max': 9.0}}
    assert numbers(measured, latency_s=seconds) == (words, words, '-')


@pytest.mark.parametrize('rate, least, words', [
    (9.99983549388669, False, '10.0'), (0.9999798029482996, False, '1.0'), (99.94, False, '99.9'),
    (120.4, False, '120'), (1000, True, '≥1000'), (9.9, True, '≥9.9'), (0, False, '0.0'),
    (9.9, 'yes', '9.9'),
])
def test_hz_is_written_as_on_the_command_line(rate, least, words):
    measured = {'available': True, 'delivered_per_s': rate, 'delivered_per_s_lower_bound': least}
    assert numbers(measured) == ('-', '-', words)


def test_numbers_that_were_not_measured():
    measured = {'available': True, 'latency_s': {'mean': 0.001}, 'delivered_per_s': 5.0}
    assert numbers(measured, enabled=False, latency_s=0.001) == ('', '', '')
    nothing = {'available': True, 'latency_s': None, 'delivered_per_s': None}
    assert numbers(nothing, latency_s=None) == ('-', '-', '-')
    assert numbers({'available': False}) == ('-', '-', '-')
    junk = {'latency_s': {'mean': float('inf')}, 'delivered_per_s': True}
    assert numbers(junk, latency_s='1') == ('-', '-', '-')


def changes(**more):
    return {'key': 'guid', 'added_pairs': [], 'changed_pairs': [], 'removed_pairs': [], **more}


KEY = {'topic': '/chatter', 'writer_guid': 'w', 'reader_guid': 'r',
       'writer_node': '/talker', 'reader_node': '/listener'}


def marks(m):
    return [p.change for t in m.rows().topics for p in t.pairs]


def test_an_added_pair_is_marked_for_three_frames():
    m = model_of(topic(pairs=[pair()]), changes=changes(added_pairs=[KEY]))
    assert marks(m) == ['+']
    assert '+1 ~0 -0' in m.rows().summary
    seen = []
    for _ in range(4):
        m.apply(document(topic(pairs=[pair()]), changes=changes()))
        seen.append(marks(m)[0])
    assert seen == ['+', '+', '', '']


def test_a_changed_pair_says_from_what_to_what():
    m = model_of(topic(pairs=[pair(transport='UDPv4')]), changes=changes(changed_pairs=[
        {**KEY, 'from': {'transport': 'SHM'}, 'to': {'transport': 'UDPv4'}}]))
    assert marks(m) == ['~ SHM -> UDPv4']
    assert 'change: ~ SHM -> UDPv4' in m.detail(('/chatter', 'w', 'r'))
    m.apply(document(topic(pairs=[pair()]), changes=changes(changed_pairs=[
        {**KEY, 'from': {'transport': 'SHM'}, 'to': {'transport': 'SHM'}}])))
    assert marks(m) == ['~']


def test_a_removed_pair_stays_for_three_frames_and_can_come_back():
    m = model_of(topic(pairs=[pair('other')]), changes=changes(removed_pairs=[KEY]))
    (t,) = m.rows().topics
    assert t.transports == 'SHM'
    assert [(p.name, p.change, p.transport) for p in t.pairs] == [
        ('/talker -> /listener', '', 'SHM'), ('/talker -> /listener', '-', '')]
    assert m.rows(problems_only=True).topics == []
    assert m.rows('listener').topics and not m.rows('nobody').topics
    assert m.detail(('/chatter', 'w', 'r')) == ''
    # it is back
    m.apply(document(topic(pairs=[pair()]), changes=changes(added_pairs=[KEY])))
    assert marks(m) == ['+']
    # and gone with its topic
    seen = []
    for gone in ([KEY], [], [], []):
        m.apply(document(changes=changes(removed_pairs=gone)))
        seen.append([(t.name, t.key) for t in m.rows().topics])
    assert seen == [[('/chatter', ('/chatter', None))]] * 3 + [[]]


def test_two_dds_topics_of_one_name_show_a_removed_pair_once():
    m = model_of(
        topic(dds_topic='a'), topic(dds_topic='b'), changes=changes(removed_pairs=[KEY]))
    assert marks(m) == ['-']


def test_row_limit(monkeypatch):
    monkeypatch.setattr(model, 'MAX_ROWS', 5)
    m = model_of(*[topic(f'/t{i}', [pair(), pair('w2')]) for i in range(3)])
    rows = m.rows()
    assert sum(1 + len(t.pairs) for t in rows.topics) == 5
    # the last pair of /t1, and /t2 with its two
    assert rows.hidden == 4
    assert '6 pairs' in rows.summary
    assert m.rows('/t0').hidden == 0


def test_text():
    assert text('a\nb\x1b[31m‮ c\ud800') == 'a b [31m  c '
    assert text('x' * 300) == 'x' * 255 + '…'
    assert text('x' * 256) == 'x' * 256
    assert text(None) == ''
    assert text(3) == '3'


def test_text_is_what_a_text_widget_gives_back():
    assert text('a\u00a0b\ufdd0c\u3000d') == 'a b c d'


def test_an_endpoint_without_a_node_name():
    nameless = pair('01.0f.2a.b7.c8', reader_guid='01.0f.99.00.11', writer_node='',
                    reader_node=None)
    m = model_of(topic(pairs=[nameless]))
    name = 'guid:01.0f.2a.b7..@a -> guid:01.0f.99.00..@b'
    assert m.rows().topics[0].pairs[0].name == name
    assert len(m.rows('2a.b7').topics) == len(m.rows('@b$').topics) == 1
    assert m.rows('listener').topics == []
    assert 'writer: no node name on a (01.0f.2a.b7.c8)' in m.detail(
        ('/chatter', '01.0f.2a.b7.c8', '01.0f.99.00.11'))
    # a removed pair has no host
    m.apply(document(changes=changes(removed_pairs=[
        {k: v for k, v in nameless.items() if not k.endswith('host')} | {'topic': '/chatter'}])))
    assert m.rows().topics[0].pairs[0].name == 'guid:01.0f.2a.b7.. -> guid:01.0f.99.00..'


def test_the_mark_of_a_removed_pair_is_gone_with_it():
    m = model_of(topic(pairs=[pair()]), changes=changes(added_pairs=[KEY]))
    m.apply(document(changes=changes(removed_pairs=[KEY])))
    m.apply(document(topic(pairs=[pair()]), changes=changes()))
    assert '+' not in marks(m)


def test_row_limit_of_the_removed_topics(monkeypatch):
    keys = [{**KEY, 'topic': t, 'writer_guid': w} for t in ('/x', '/y') for w in ('w', 'w2')]
    for limit, shown, hidden in ((6, 6, 0), (5, 5, 1), (3, 3, 3), (1, 1, 5)):
        monkeypatch.setattr(model, 'MAX_ROWS', limit)
        rows = model_of(changes=changes(removed_pairs=keys)).rows()
        assert sum(1 + len(t.pairs) for t in rows.topics) == shown
        assert rows.hidden == hidden


def test_detail():
    m = model_of(topic(pairs=[pair(**BAD)]))
    words = m.detail(('/chatter', 'w', 'r'))
    assert 'writer: /talker on a (w)' in words
    assert 'predicted: SHM, certain, SHM port 7413' in words
    assert 'bad [warning]\n    It is bad.\n    fix: Mend it.\n' in words
    # a remedy of null is none; the problems come first
    assert words.index('bad [warning]') < words.index('same-host-guid [info]\n    One host.\nboth')
    assert words.count('fix:') == 1
    assert m.detail(('/chatter', 'gone', 'r')) == ''
    assert m.detail(None) == ''
    assert Model().detail(('/chatter', 'w', 'r')) == ''


def test_detail_of_a_topic():
    m = model_of(topic(unmatched_reasons=['bad'], writers=[{}], readers=[]))
    words = m.detail(('rt/chatter', 'std_msgs/msg/String'))
    assert 'DDS: rt/chatter' in words
    assert 'writers: 1, readers: 0, pairs: 0' in words
    assert 'fix: Mend it.' in words


@pytest.mark.parametrize('locator, expected', [
    ({'kind': 'UDPv4', 'address': '239.0.0.1', 'port': 7400, 'multicast': True},
     'UDPv4 239.0.0.1:7400 (multicast)'),
    ({'kind': 'UDPv6', 'address': 'fe80::1', 'port': 7400, 'multicast': False},
     'UDPv6 fe80::1:7400'),
    (None, 'certain\n'), ('x', 'certain\n')])
def test_locator(locator, expected):
    m = model_of(topic(pairs=[pair(locator=locator)]))
    assert expected in m.detail(('/chatter', 'w', 'r'))


def test_incomplete_discovery():
    assert model_of(discovery={'complete': False}).rows().summary.endswith(
        '| discovery incomplete')


@pytest.mark.parametrize('bad', [None, [], 'x', {}, {'topics': None}, {'topics': {}}])
def test_not_a_document(bad):
    m = model_of(topic())
    with pytest.raises(ValueError):
        m.apply(bad)
    assert len(m.rows().topics) == 1


JUNK = [None, 0, True, 'x', [], {}, [None], [{}], [[1]], {'x': 1}, 10 ** 400, float('nan')]


@pytest.mark.parametrize('junk', JUNK)
def test_junk_is_not_followed(junk):
    """Any value in the place of any key ends in text, not in an exception."""
    full = document(
        topic(pairs=[pair(warnings=['bad'], measured={
            'available': True, 'transports': ['SHM'], 'delivered_per_s': 1.0,
            'locators': [PAIR['locator']], 'latency_s': {'mean': 1.0},
            'reliability': {'lost_packets': 1}})], unmatched_reasons=['bad']),
        stats={'enabled': True}, changes=changes(
            added_pairs=[KEY], removed_pairs=[KEY],
            changed_pairs=[{**KEY, 'from': {'transport': 'x'}, 'to': {'transport': 'y'}}]))

    def places(value):
        items = value.items() if isinstance(value, dict) else \
            enumerate(value) if isinstance(value, list) else ()
        for k, v in items:
            yield value, k
            yield from places(v)

    for i in range(len(list(places(full)))):
        doc = copy.deepcopy(full)
        container, key = list(places(doc))[i]
        container[key] = junk
        m = Model()
        try:
            m.apply(doc)
        except ValueError:
            assert key == 'topics'
            continue
        rows = m.rows('chatter')
        m.rows(problems_only=True)
        for t in rows.topics:
            m.detail(t.key)
            assert all(isinstance(cell, str) for cell in t[1:5])
            for p in t.pairs:
                m.detail(p.key)
                assert all(isinstance(cell, str) for cell in p[1:8])


def documents():
    for path in sorted(SAMPLES.glob('*.json')):
        yield path.name, json.loads(path.read_text())
    for i, line in enumerate((SAMPLES / 'recording.jsonl').read_text().splitlines()):
        yield f'recording.jsonl:{i + 1}', json.loads(line)


@pytest.mark.skipif(not SAMPLES.is_dir(), reason='no web/sample here')
def test_the_documents_of_the_repository():
    number = 0
    for name, doc in documents():
        number += 1
        m = Model()
        m.apply(doc)
        rows = m.rows()
        shown = [p for t in rows.topics for p in t.pairs if p.change != '-']
        with_stats = doc['stats']['enabled']
        assert all((p.latency != '') == (p.hz != '') == with_stats for p in shown), name
        pairs = [(t, p) for t in doc['topics'] for p in t['pairs']]
        assert len(shown) == len(pairs), name
        assert sorted(p.transport for p in shown) == sorted(p['transport'] for _, p in pairs)
        for t, p in pairs:
            words = m.detail(model.pair_key(t['topic'], p))
            assert p['writer_node'] in words, name
            for code in p['reasons'] + p['warnings']:
                assert code in words, name
                assert doc['reason_code_descriptions'][code][:60] in words, name
        for t in rows.topics:
            assert t.key[1] is None or m.detail(t.key), name
    assert number > 20


REPORT = {
    'doctor_version': 1, 'worst': 'error', 'pairs': 5, 'topics': 3, 'stats': False,
    'problems': [
        {'code': 'split', 'severity': 'error', 'description': 'It is split.',
         'remedy': 'Join it.', 'pairs': 3, 'topics': ['/a', '/b']},
        {'code': 'stale', 'severity': 'warning', 'description': 'Old files.',
         'remedy': 'Clean.', 'pairs': 0, 'topics': []},
        {'code': 'one-host', 'severity': 'info', 'description': 'One host.',
         'remedy': None, 'pairs': 5, 'topics': ['/a', '/b', '/c']},
    ]}


def test_report():
    problems, summary = model.report(REPORT)
    assert [p[:5] for p in problems] == [
        ('error', 'split', '3', '2', True),
        ('warning', 'stale', '0', '0', True),
        ('info', 'one-host', '5', '3', False),
    ]
    assert problems[0].detail.splitlines() == [
        'split [error]', '    It is split.', '    fix: Join it.', '',
        'pairs: 3, topics: 2', '    /a', '    /b']
    assert problems[2].detail.splitlines() == [
        'one-host [info]', '    One host.', '',
        'pairs: 5, topics: 3', '    /a', '    /b', '    /c']
    assert summary == 'worst: error | 1 errors, 1 warnings, 1 info | 5 pairs, 3 topics'


def test_a_report_names_a_hundred_topics_and_cuts_its_words(monkeypatch):
    problem = {
        'code': 'c' * 100, 'severity': 'fatal', 'description': 'd\n' * 2000, 'remedy': 'r' * 2000,
        'pairs': 1, 'topics': [f'/t{i}\n' + 'x' * 300 for i in range(103)] + [3]}
    (row,), summary = model.report({'problems': [problem]})
    lines = row.detail.splitlines()
    assert row.topics == '103' and lines[4] == 'pairs: 1, topics: 103'
    assert len(lines) == 5 + 100 + 1 and lines[-1] == '    3 more topics'
    assert lines[5].startswith('    /t0 xxx') and len(lines[5]) == 4 + 256
    assert len(row.code) == 80 and [len(line) for line in lines[1:3]] == [1004, 1009]
    # a severity that is not known is not taken for info
    assert row.problem and row.severity == 'fatal'
    assert summary == 'worst:  | 0 errors, 0 warnings, 0 info, 1 other | ? pairs, ? topics'
    monkeypatch.setattr(model, 'MAX_ROWS', 2)
    assert 'not shown' not in model.report({'problems': [problem] * 2}).summary
    problems, cut = model.report({'problems': [problem] * 5})
    assert len(problems) == 2
    # the counts are of all of them
    assert cut == ('worst:  | 0 errors, 0 warnings, 0 info, 5 other | ? pairs, ? topics'
                   ' | 3 more rows not shown')


@pytest.mark.parametrize('bad', [None, [], 'x', {}, {'problems': None}, {'problems': {}}])
def test_not_a_report(bad):
    with pytest.raises(ValueError):
        model.report(bad)


@pytest.mark.parametrize('junk', JUNK)
def test_junk_in_a_report_is_not_followed(junk):
    def places(value):
        items = value.items() if isinstance(value, dict) else \
            enumerate(value) if isinstance(value, list) else ()
        for k, v in items:
            yield value, k
            yield from places(v)

    for i in range(len(list(places(REPORT)))):
        doc = copy.deepcopy(REPORT)
        container, key = list(places(doc))[i]
        container[key] = junk
        try:
            problems, summary = model.report(doc)
        except ValueError:
            assert key == 'problems'
            continue
        assert isinstance(summary, str)
        for row in problems:
            assert all(isinstance(cell, str) for cell in row[:4] + row[5:])


REPORTS = SAMPLES.parent / 'test' / 'fixtures' / 'doctor'


@pytest.mark.skipif(not REPORTS.is_dir(), reason='no web/test/fixtures here')
def test_the_reports_of_the_repository():
    number = 0
    for path in sorted(REPORTS.glob('*.json')):
        doc = json.loads(path.read_text())
        if 'doctor_version' not in doc:
            continue
        number += 1
        problems, summary = model.report(doc)
        assert [(p.severity, p.code, p.pairs) for p in problems] == [
            (p['severity'], p['code'], str(p['pairs'])) for p in doc['problems']], path.name
        assert summary.startswith(f"worst: {doc['worst']} | "), path.name
        assert summary.endswith(f"{doc['pairs']} pairs, {doc['topics']} topics"), path.name
    assert number > 3

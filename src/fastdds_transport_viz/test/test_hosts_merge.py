# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
hosts/transport_viz_merge.py on the anonymized recordings of P0 (#556).

The documents in fixtures/hosts/ are merged with a fixed clock and compared with the golden
files in fixtures/hosts/expected/. Cases the recordings do not hold (an unclaimed
participant, one agent only, another schema_version, a repeated name) are made by changing a
copy of a document here.
"""
import ast
import copy
import csv
import hashlib
import importlib.util
import ipaddress
import json
import pathlib
import re
import sys

import pytest

PKG = pathlib.Path(__file__).resolve().parents[1]
HOSTS = PKG / 'hosts'
FIXTURES = PKG / 'test' / 'fixtures' / 'hosts'
EXPECTED = FIXTURES / 'expected'
NOW_NS = 1_700_000_000_000_000_000

spec = importlib.util.spec_from_file_location('transport_viz_merge',
                                              HOSTS / 'transport_viz_merge.py')
merge_lib = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = merge_lib
spec.loader.exec_module(merge_lib)

CASES = {
    'a': ['a-pc', 'a-jetson'],
    'b': ['b-jetson-a', 'b-jetson-b'],
    'c': ['c-pc', 'c-jetson'],
}


def load(stem):
    with open(FIXTURES / (stem + '.json'), encoding='utf-8') as f:
        return json.load(f)


def host(stem, document=None, **extra):
    """Return the input of merge() for one recording; the key is made from the stem."""
    document = load(stem) if document is None else document
    entry = {'key': 'http://127.0.0.1:8080/' + stem, 'name': document['agent']['name'],
             'state': 'connected', 'document': document}
    entry.update(extra)
    return entry


def merged(case):
    return merge_lib.merge([host(stem) for stem in CASES[case]], NOW_NS)


def pair_of(result, topic):
    return [p for p in result['pairs'] if p['topic'] == topic]


def owners(result):
    return {p['guid_prefix']: (p['ownership'], p['owner']) for p in result['participants']}


@pytest.mark.parametrize('case', sorted(CASES))
def test_merged_matches_golden(case):
    with open(EXPECTED / (case + '.merged.json'), encoding='utf-8') as f:
        assert merged(case) == json.load(f)


def test_hosts_follow_the_order_of_the_arguments():
    forward = merged('a')
    backward = merge_lib.merge([host(s) for s in reversed(CASES['a'])], NOW_NS)
    assert [h['id'] for h in forward['hosts']] == ['pc', 'jetson']
    assert [h['id'] for h in backward['hosts']] == ['jetson', 'pc']
    assert [h['key'] for h in backward['hosts']] == [
        h['key'] for h in reversed(forward['hosts'])]
    # everything else is sorted by its key, whatever the order of the agents
    assert [p['guid_prefix'] for p in backward['participants']] == [
        p['guid_prefix'] for p in forward['participants']]
    assert [(p['writer'], p['reader']) for p in backward['pairs']] == [
        (p['writer'], p['reader']) for p in forward['pairs']]
    assert forward['pairs'] == sorted(forward['pairs'], key=lambda p: (p['writer'], p['reader']))


def test_merged_keys():
    result = merged('a')
    assert set(result) == {'merged_schema_version', 'observed_at_ns', 'hosts', 'participants',
                           'pairs', 'warnings'}
    assert result['merged_schema_version'] == 1 and result['observed_at_ns'] == NOW_NS
    assert set(result['hosts'][0]) == {'key', 'id', 'name', 'state', 'boot_id', 'local_host_id',
                                       'domain', 'document'}
    assert set(result['participants'][0]) == {'guid_prefix', 'host_id', 'owner', 'ownership',
                                              'claimed_by', 'seen_by'}
    assert set(result['pairs'][0]) == {'domain', 'writer', 'reader', 'topic', 'seen_by', 'flags',
                                       'writer_owner', 'reader_owner', 'authority', 'views'}
    assert result['hosts'][0]['document'] == load('a-pc')


def test_a_two_hosts():
    result = merged('a')
    (chatter,) = pair_of(result, '/chatter')
    assert chatter['seen_by'] == ['pc', 'jetson']
    assert chatter['flags'] == []
    assert chatter['writer_owner'] == 'pc' and chatter['reader_owner'] == 'jetson'
    assert chatter['authority'] is None
    assert [v['transport'] for v in chatter['views']] == ['UDPv4', 'UDPv4']
    assert all(p['ownership'] == 'assigned' for p in result['participants'])
    assert all(p['flags'] == [] for p in result['pairs'])
    assert result['warnings'] == []


def test_b_two_agents_on_one_host():
    result = merged('b')
    state = owners(result)
    shared = ['01.0f.aa.bc.31.00.3c.09.00.00.00.00', '01.0f.aa.bc.90.02.b9.16.00.00.00.00',
              '01.0f.aa.bc.f4.01.ab.f0.00.00.00.00']
    for prefix in shared:
        assert state[prefix] == ('ambiguous', None)
    # the tool of each agent is seen by that agent only
    assert state['01.0f.aa.bc.b7.02.0c.33.00.00.00.00'] == ('assigned', 'jetson-a')
    assert state['01.0f.aa.bc.58.00.d6.3c.00.00.00.00'] == ('assigned', 'jetson-b')
    assert [w['code'] for w in result['warnings']] == ['host-id-collision']
    assert result['warnings'][0]['hosts'] == ['jetson-a', 'jetson-b']
    (chatter,) = pair_of(result, '/chatter')
    assert 'ambiguous' in chatter['flags']
    assert chatter['authority'] is None
    assert chatter['writer_owner'] is None and chatter['reader_owner'] is None
    assert [v['host'] for v in chatter['views']] == ['jetson-a', 'jetson-b']
    assert all(p['authority'] is None and len(p['views']) == 2 for p in result['pairs'])


def test_c_one_sided_discovery():
    result = merged('c')
    (chatter,) = pair_of(result, '/chatter')
    assert chatter['seen_by'] == ['jetson']
    assert 'one-sided' in chatter['flags']
    assert chatter['writer_owner'] == 'pc' and chatter['reader_owner'] == 'jetson'
    assert chatter['authority'] is None
    # a pair both of whose ends belong to the agent that sees it is not one-sided
    own = [p for p in result['pairs'] if p['authority'] == 'jetson']
    assert own and all('one-sided' not in p['flags'] for p in own)


def test_c_with_one_agent_has_no_one_sided():
    for stem in CASES['c']:
        result = merge_lib.merge([host(stem)], NOW_NS)
        assert result['pairs']
        assert not [p for p in result['pairs'] if 'one-sided' in p['flags']]


def test_unclaimed_participant():
    document = load('a-jetson')
    target = '01.0f.aa.bc.7c.00.6f.91.00.00.00.00'
    for p in document['participants']:
        if p['guid_prefix'] == target:
            p['host_id'] = 'deadbeef'
    result = merge_lib.merge([host('a-pc'), host('a-jetson', document)], NOW_NS)
    assert owners(result)[target] == ('unclaimed', None)
    row = next(p for p in result['participants'] if p['guid_prefix'] == target)
    assert row['claimed_by'] == [] and row['seen_by'] == ['pc', 'jetson']
    (chatter,) = pair_of(result, '/chatter')
    assert chatter['reader_owner'] is None and chatter['authority'] is None
    assert result['warnings'] == []


def test_the_host_id_is_the_one_of_the_owner():
    """With DDS Security, an agent on another host may have made up the id (#648)."""
    prefix = 'f7.1c.47.9d.3a.20.11.11.11.11.11.11'

    def agent(key, local, seen):
        document = load('a-pc')
        document.update(local_host_id=local, topics=[],
                        participants=[{'guid_prefix': prefix, 'host_id': seen}])
        return dict(host('a-pc', document), key=key, name=key)
    a = agent('a', '010faaaa', 'ff123456')
    b = agent('b', '010fbbbb', '010fbbbb')
    for hosts in ([a, b], [b, a]):
        (row,) = merge_lib.merge(hosts, NOW_NS)['participants']
        assert (row['host_id'], row['owner']) == ('010fbbbb', 'b')


def test_owner_is_not_taken_from_the_pairs():
    """writer_host and reader_host are relative to one document and do not decide."""
    documents = {s: load(s) for s in CASES['a']}
    for document in documents.values():
        for topic in document['topics']:
            for pair in topic['pairs']:
                pair['writer_host'] = pair['reader_host'] = 'local'
    changed = merge_lib.merge([host(s, d) for s, d in documents.items()], NOW_NS)
    original = merged('a')
    assert changed['participants'] == original['participants']
    authorities = [p['authority'] for p in original['pairs']]
    assert [p['authority'] for p in changed['pairs']] == authorities


def test_views_disagree_between_the_owners():
    document = load('a-jetson')
    for topic in document['topics']:
        for pair in topic['pairs']:
            if topic['topic'] == '/chatter':
                pair['transport'] = 'SHM'
    result = merge_lib.merge([host('a-pc'), host('a-jetson', document)], NOW_NS)
    (chatter,) = pair_of(result, '/chatter')
    assert chatter['flags'] == ['views-disagree']


def test_other_view_of_an_own_pair_is_not_a_disagreement():
    result = merged('a')
    own = [p for p in result['pairs'] if p['authority'] == 'pc']
    assert own and any(len({v['transport'] for v in p['views']}) > 1 for p in own)
    assert all('views-disagree' not in p['flags'] for p in own)


def test_incompatible_unreachable_and_the_rest_is_merged():
    document = load('a-jetson')
    document['schema_version'] = 2
    hosts = [host('a-pc'),
             host('a-jetson', document),
             {'key': 'http://127.0.0.1:1/', 'name': 'gone', 'state': 'unreachable',
              'document': None, 'error': 'connection refused'}]
    result = merge_lib.merge(hosts, NOW_NS)
    assert [(h['id'], h['state']) for h in result['hosts']] == [
        ('pc', 'connected'), ('jetson', 'incompatible'), ('gone', 'unreachable')]
    assert 'schema_version' in result['hosts'][1]['error']
    assert result['hosts'][1]['document'] == document
    assert result['hosts'][2]['error'] == 'connection refused'
    assert 'document' in result['hosts'][2] and result['hosts'][2]['document'] is None
    assert all(p['seen_by'] == ['pc'] for p in result['participants'])
    assert all('one-sided' not in p['flags'] for p in result['pairs'])


def test_same_name_gets_a_hash_of_the_url():
    keys = ['http://127.0.0.1:8080', 'http://127.0.0.1:8081', 'http://127.0.0.1:8082']
    ids = merge_lib.agent_ids(keys, ['pc', 'pc', 'jetson'])
    digest = [hashlib.sha256(k.encode()).hexdigest()[:6] for k in keys]
    assert ids == ['pc-' + digest[0], 'pc-' + digest[1], 'jetson']
    assert ids == merge_lib.agent_ids(keys, ['pc', 'pc', 'jetson'])
    assert merge_lib.agent_ids(keys[:2], ['pc', 'jetson']) == ['pc', 'jetson']


def test_a_clock_is_passed_through_and_shown():
    clock = {'offset_ns': 5, 'error_ns': 2, 'rtt_ns': 4, 'samples': 16}
    result = merge_lib.merge([host('a-pc', clock=clock), host('a-jetson')], NOW_NS)
    assert result['hosts'][0]['clock'] == clock
    assert 'clock' not in result['hosts'][1]


def clock_rows(count=16):
    with open(FIXTURES / 'clock_samples.csv', newline='') as f:
        rows = list(csv.DictReader(f))
    return [(int(r['rtt_ns']), int(r['offset_ns'])) for r in rows[:count]]


def feed(estimator, rows):
    for i, (rtt, offset) in enumerate(rows):
        w0 = 1_700_000_000_000_000_000 + i * 1_000_000_000
        w1 = w0 + rtt
        m0 = 50_000_000_000 + i * 1_000_000_000
        estimator.add((w0 + w1) // 2 + offset, w0, w1, m0, m0 + rtt)


def test_clock_estimator_takes_the_lowest_rtt():
    rows = clock_rows()
    assert len(rows) == 16
    estimator = merge_lib.ClockEstimator(window=16)
    assert estimator.best() is None
    feed(estimator, rows)
    rtt, offset = min(rows, key=lambda r: r[0])
    assert estimator.best() == {'offset_ns': offset, 'error_ns': rtt // 2, 'rtt_ns': rtt,
                                'samples': 16}
    assert estimator.best()['error_ns'] == estimator.best()['rtt_ns'] // 2


def test_clock_estimator_keeps_the_last_window():
    rows = clock_rows(20)
    estimator = merge_lib.ClockEstimator(window=16)
    feed(estimator, rows)
    rtt, offset = min(rows[-16:], key=lambda r: r[0])
    assert estimator.best() == {'offset_ns': offset, 'error_ns': rtt // 2, 'rtt_ns': rtt,
                                'samples': 16}


def test_clock_estimator_uses_the_monotonic_rtt():
    """A step of the wall clock between w0 and w1 does not change the round trip."""
    estimator = merge_lib.ClockEstimator()
    estimator.add(1_000_000_500, 1_000_000_000, 1_000_000_010, 7_000, 7_100)
    assert estimator.best() == {'offset_ns': 1_000_000_500 - 1_000_000_005, 'error_ns': 50,
                                'rtt_ns': 100, 'samples': 1}


def private_addresses(text):
    found = []
    for candidate in re.findall(r'(?<![\w.])\d{1,3}(?:\.\d{1,3}){3}(?![\w.])', text):
        try:
            address = ipaddress.IPv4Address(candidate)
        except ValueError:
            continue
        if any(address in ipaddress.ip_network(net)
               for net in ('10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16')):
            found.append(candidate)
    return found


def test_fixtures_hold_no_private_address():
    files = [f for f in FIXTURES.rglob('*') if f.is_file()]
    assert len(files) >= 11
    for path in files:
        assert not private_addresses(path.read_text(encoding='utf-8')), path


def test_private_address_check_notices_an_address():
    assert private_addresses('x 10.1.2.3 y 172.31.0.1 z 192.168.1.8') == [
        '10.1.2.3', '172.31.0.1', '192.168.1.8']
    assert not private_addresses('192.0.2.10 198.51.100.1 127.0.0.1 172.32.0.1 1.2.3.4.5')


def imports_of(path):
    tree = ast.parse(path.read_text(encoding='utf-8'), filename=str(path))
    names = set()
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            names.update(a.name.split('.')[0] for a in node.names)
        elif isinstance(node, ast.ImportFrom):
            assert node.level == 0 and node.module, (path, node.lineno)
            names.add(node.module.split('.')[0])
    return names


def test_hosts_import_the_standard_library_only():
    sources = sorted(HOSTS.glob('*.py'))
    assert HOSTS / 'transport_viz_merge.py' in sources
    for path in sources:
        extra = imports_of(path) - set(sys.stdlib_module_names)
        # transport_viz_hosts imports its siblings, which is installed next to it
        extra -= {'transport_viz_merge', 'transport_viz_httpd'}
        assert not extra, (path, extra)


def test_the_merge_does_not_change_its_input():
    hosts = [host(s) for s in CASES['b']]
    before = copy.deepcopy(hosts)
    merge_lib.merge(hosts, NOW_NS)
    assert hosts == before


# HostTracker with injected times (all in ns).
SEC = 1_000_000_000


def doc(observed_s, boot='boot-1'):
    return {'schema_version': 1, 'observed_at_ns': observed_s * SEC,
            'agent': {'name': 'x', 'boot_id': boot}}


def tracker_with(n, boot='boot-1'):
    """Return a tracker that got ``n`` documents 1 s apart, the last one at t = n - 1 s."""
    t = merge_lib.HostTracker('http://h:1', 'h')
    for i in range(n):
        t.success(doc(100 + i, boot), None, i * SEC)
    return t


def test_tracker_connected_while_documents_arrive():
    t = tracker_with(3)
    assert t.interval_ns() == SEC
    assert t.host(2 * SEC)['state'] == 'connected'
    assert t.host(5 * SEC)['state'] == 'connected'  # exactly 3 x interval is not over


def test_tracker_stale_keeps_document_when_get_succeeds():
    t = tracker_with(3)
    assert t.success(doc(102), None, 6 * SEC) is False  # the same document again
    entry = t.host(6 * SEC)
    assert entry['state'] == 'stale' and entry['document']['observed_at_ns'] == 102 * SEC
    assert merge_lib.merge([entry], NOW_NS)['hosts'][0]['state'] == 'stale'


def test_tracker_unreachable_drops_document_after_three_intervals():
    t = tracker_with(3)
    t.failure('timed out', 4 * SEC)
    assert t.host(4 * SEC)['state'] == 'connected'  # within 3 x interval
    t.failure('timed out', 6 * SEC)
    entry = t.host(6 * SEC)
    assert entry['state'] == 'unreachable' and 'document' not in entry
    assert entry['error'] == 'timed out'


def test_tracker_recovers_to_connected():
    t = tracker_with(3)
    t.failure('refused', 7 * SEC)
    assert t.host(7 * SEC)['state'] == 'unreachable'
    assert t.success(doc(110), None, 8 * SEC) is True
    entry = t.host(8 * SEC)
    assert entry['state'] == 'connected' and 'error' not in entry
    t.success(doc(102), None, 20 * SEC)
    t.success(doc(103), None, 20 * SEC)
    assert t.host(20 * SEC)['state'] == 'connected'


def test_tracker_one_document_never_stale_and_failure_is_immediate():
    t = tracker_with(1)
    assert t.interval_ns() is None
    assert t.host(1000 * SEC)['state'] == 'connected'
    t.failure('refused', 1001 * SEC)
    entry = t.host(1001 * SEC)
    assert entry['state'] == 'unreachable' and entry['error'] == 'refused'


def test_tracker_without_any_document_is_unreachable():
    t = merge_lib.HostTracker('http://h:1', 'h')
    assert t.host(0)['state'] == 'unreachable'
    t.failure('refused', 0)
    assert t.host(0)['error'] == 'refused'


def test_tracker_interval_is_median_of_last_eight_gaps():
    t = merge_lib.HostTracker('http://h:1', 'h')
    observed = [0, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110]
    for i, o in enumerate(observed):
        t.success(doc(o), None, i * SEC)
    assert t.interval_ns() == SEC  # the early gap of 100 s fell out of the window


def test_tracker_boot_id_change_drops_only_the_interval_history():
    t = tracker_with(3)
    t.success(doc(5000, 'boot-2'), None, 3 * SEC)
    assert t.interval_ns() is None
    assert t.host(100 * SEC)['state'] == 'connected'  # one document: no stale
    t.success(doc(5010, 'boot-2'), None, 4 * SEC)
    assert t.interval_ns() == 10 * SEC

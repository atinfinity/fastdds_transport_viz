# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The shipped sample documents must satisfy schema/transport_viz.schema.json."""
import json
import pathlib

import jsonschema
import pytest

# Draft 2020-12 where available (Jazzy+); Humble's jsonschema 3.2 validates the same
# schema with its newest draft (the schema only uses $defs, $ref, enum, type, const).
VALIDATOR = (
    getattr(jsonschema, 'Draft202012Validator', None) or
    jsonschema.validators.validator_for({'$schema': 'http://json-schema.org/draft-07/schema#'}))

PKG = pathlib.Path(__file__).resolve().parents[1]
# schema/ is at the repository root
REPO = PKG.parents[1]
SCHEMA = REPO / 'schema' / 'transport_viz.schema.json'
SAMPLES = (sorted((PKG / 'web' / 'sample').glob('*.json')) +
           sorted((PKG / 'test' / 'fixtures').glob('*.json')))


def load(path):
    with open(path) as f:
        return json.load(f)


def test_schema_itself_is_valid():
    VALIDATOR.check_schema(load(SCHEMA))


@pytest.mark.parametrize('sample', SAMPLES, ids=[s.name for s in SAMPLES])
def test_sample_matches_schema(sample):
    assert SAMPLES, 'no sample documents found'
    VALIDATOR(load(SCHEMA)).validate(load(sample))


@pytest.mark.parametrize('name', ['sample.json', 'shm_split.json'])
def test_sample_descriptions_cover_used_codes(name):
    doc = load(PKG / 'web' / 'sample' / name)
    used = set()
    for t in doc['topics']:
        used.update(t['unmatched_reasons'])
        for p in t['pairs']:
            used.update(p['reasons'])
            used.update(p['warnings'])
    assert used <= set(doc['reason_code_descriptions'])


def test_sample_remedies_share_the_keys_of_the_descriptions():
    doc = load(PKG / 'web' / 'sample' / 'sample.json')
    assert set(doc['reason_code_remedies']) == set(doc['reason_code_descriptions'])
    # a normal state has nothing to change, a reader without SHM does
    assert doc['reason_code_remedies']['same-host-guid'] is None
    assert 'FASTDDS_BUILTIN_TRANSPORTS' in doc['reason_code_remedies']['reader-no-shm-locator']


def test_split_sample_has_the_lost_shm_pair():
    doc = load(PKG / 'web' / 'sample' / 'shm_split.json')
    chatter = next(t for t in doc['topics'] if t['topic'] == '/chatter')
    [pair] = chatter['pairs']
    assert pair['transport'] == 'NONE'
    assert pair['warnings'] == ['shm-ipc-namespace-split']
    assert 'shm-port-collision' in pair['reasons']
    assert 'ipc: host' in doc['reason_code_remedies']['shm-ipc-namespace-split']


def test_samples_carry_the_severities_doctor_uses():
    # #256: the Problems tab of the web viewer reads them from the document
    for name in ('sample.json', 'sample_all.json', 'shm_split.json', 'diff.json'):
        doc = load(PKG / 'web' / 'sample' / name)
        severities = doc['reason_code_severities']
        assert set(severities) == set(doc['reason_code_descriptions']), name
        pairs = [p for t in doc['topics'] for p in t['pairs']]
        assert pairs, name
        for p in pairs:
            codes = p['problem_codes']
            assert codes == sorted(set(codes)), (name, codes)
            assert set(codes) <= {*p['reasons'], *p['warnings']}, (name, p)
            assert set(codes) <= set(severities), (name, codes)


def test_participants_fixture_uses_every_lock_and_visibility_value():
    """fixtures/participants.json (#125): every enum value of the schema at least once."""
    schema = load(SCHEMA)
    doc = load(PKG / 'test' / 'fixtures' / 'participants.json')
    locks = {p['lock'] for d in doc['participants'] for p in d['shm_ports']}
    assert locks == set(schema['$defs']['shm_port']['properties']['lock']['enum'])
    visibilities = {d['shm_visibility'] for d in doc['participants']}
    assert visibilities == set(
        schema['$defs']['participant']['properties']['shm_visibility']['enum'])
    assert doc['shm']['unknown_ports'] == []


def test_datasharing_fixture_uses_every_segment_visibility_value():
    """fixtures/datasharing.json (#163): every enum value of the schema at least once."""
    schema = load(SCHEMA)
    doc = load(PKG / 'test' / 'fixtures' / 'datasharing.json')
    endpoints = [e for t in doc['topics'] for e in t['writers'] + t['readers']]
    seen = {e['datasharing_segment_visibility'] for e in endpoints}
    assert seen == set(
        schema['$defs']['endpoint']['properties']['datasharing_segment_visibility']['enum'])
    # a writer with a history here is visible; unprobed only where data-sharing is OFF
    for e in endpoints:
        if isinstance(e['datasharing_history_bytes'], int):
            assert e['datasharing_segment_visibility'] == 'visible', e['guid']
        if e['datasharing_segment_visibility'] == 'unprobed':
            assert e['qos']['data_sharing'] == 'OFF', e['guid']


OVERFLOW = PKG / 'test' / 'fixtures' / 'host_overflow.json'


def test_the_overflow_fixture_is_captured_from_the_kernel():
    """fixtures/host_overflow.json (#252): what the schema says of `host`, and unknowns."""
    schema = load(SCHEMA)
    doc = load(OVERFLOW)
    host = doc['host']
    assert host['overflows'] and host['warnings'] == ['udp-receive-buffer-overflow']
    validator = VALIDATOR(schema)
    validator.validate(doc)
    doc['host']['udp']['rcvbuf_errors'] = None
    validator.validate(doc)
    for key, bad in (('overflows', [{}]), ('window_s', -1), ('warnings', ['Not a code'])):
        broken = {**doc, 'host': {**host, key: bad}}
        assert list(validator.iter_errors(broken)), key
    for key in host:
        broken = {**doc, 'host': {k: v for k, v in host.items() if k != key}}
        assert list(validator.iter_errors(broken)), key
    del doc['host']
    validator.validate(doc)


def test_the_host_profile_is_optional_and_nullable():
    """host.profile (#252): absent before it existed, null without a profile, each value too."""
    schema = load(SCHEMA)
    doc = load(OVERFLOW)
    validator = VALIDATOR(schema)
    host = {k: v for k, v in doc['host'].items() if k != 'profile'}
    profile = {'receive_buffer_bytes': 8388608, 'send_buffer_bytes': 0,
               'max_message_bytes': None, 'shm_segment_bytes': None}
    for value in (None, profile):
        validator.validate({**doc, 'host': {**host, 'profile': value}})
    validator.validate({**doc, 'host': host})
    for key, bad in (('receive_buffer_bytes', -1), ('shm_segment_bytes', '1')):
        broken = {**doc, 'host': {**host, 'profile': {**profile, key: bad}}}
        assert list(validator.iter_errors(broken)), key
    missing = {k: v for k, v in profile.items() if k != 'max_message_bytes'}
    assert list(validator.iter_errors({**doc, 'host': {**host, 'profile': missing}}))
    assert list(validator.iter_errors({**doc, 'host': {**host, 'profile': 4}}))


def test_participants_without_endpoints_is_optional():
    """discovery.participants_without_endpoints (#405): absent before it existed, a count."""
    validator = VALIDATOR(load(SCHEMA))
    doc = load(OVERFLOW)
    discovery = {k: v for k, v in doc['discovery'].items()
                 if k != 'participants_without_endpoints'}
    validator.validate({**doc, 'discovery': discovery})
    for value in (0, 2):
        validator.validate(
            {**doc, 'discovery': {**discovery, 'participants_without_endpoints': value}})
    for bad in (-1, '1', None):
        broken = {**doc, 'discovery': {**discovery, 'participants_without_endpoints': bad}}
        assert list(validator.iter_errors(broken)), bad


def test_min_observation_seconds_is_optional():
    """discovery.min_observation_seconds (#405): absent before it existed, 0 or the floor."""
    validator = VALIDATOR(load(SCHEMA))
    doc = load(OVERFLOW)
    discovery = {k: v for k, v in doc['discovery'].items()
                 if k != 'min_observation_seconds'}
    validator.validate({**doc, 'discovery': discovery})
    for value in (0, 3.5):
        validator.validate(
            {**doc, 'discovery': {**discovery, 'min_observation_seconds': value}})
    for bad in (-1, '3.5', None):
        broken = {**doc, 'discovery': {**discovery, 'min_observation_seconds': bad}}
        assert list(validator.iter_errors(broken)), bad


def test_the_whitelist_of_the_profile_is_optional_and_nullable():
    """host.profile.whitelist_* (#252): absent in earlier documents, null, or entries."""
    schema = load(SCHEMA)
    doc = load(OVERFLOW)
    validator = VALIDATOR(schema)
    host = {k: v for k, v in doc['host'].items() if k != 'profile'}
    profile = {'receive_buffer_bytes': 0, 'send_buffer_bytes': 0,
               'max_message_bytes': 65500, 'shm_segment_bytes': None}
    unknown = [{'position': 2, 'address': '10.9.9.9'}, {'position': 3, 'address': None}]
    for extra in ({}, {'whitelist_entries': None, 'whitelist_unknown': None},
                  {'whitelist_entries': 3, 'whitelist_unknown': unknown},
                  {'whitelist_entries': 0, 'whitelist_unknown': []}):
        validator.validate({**doc, 'host': {**host, 'profile': {**profile, **extra}}})
    for bad in ({'whitelist_entries': -1}, {'whitelist_unknown': 4},
                {'whitelist_unknown': [{'position': 0, 'address': None}]},
                {'whitelist_unknown': [{'position': 1, 'address': ''}]},
                {'whitelist_unknown': [{'position': 1}]},
                {'whitelist_unknown': [{'address': None}]}):
        broken = {**doc, 'host': {**host, 'profile': {**profile, **bad}}}
        assert list(validator.iter_errors(broken)), bad


def test_the_multicast_interfaces_of_the_host_are_optional_and_nullable():
    """host.multicast_interfaces (#252): absent in earlier documents, null, or a count."""
    schema = load(SCHEMA)
    doc = load(OVERFLOW)
    validator = VALIDATOR(schema)
    host = {k: v for k, v in doc['host'].items() if k != 'multicast_interfaces'}
    validator.validate({**doc, 'host': host})
    for value in (None, 0, 3):
        validator.validate({**doc, 'host': {**host, 'multicast_interfaces': value}})
    for bad in (-1, 1.5, '2', [], True):
        broken = {**doc, 'host': {**host, 'multicast_interfaces': bad}}
        assert list(validator.iter_errors(broken)), bad


def test_the_fragmentation_of_the_host_is_optional_and_nullable():
    """host.fragmentation (#252): absent in earlier documents, null without --stats, or rows."""
    schema = load(SCHEMA)
    doc = load(OVERFLOW)
    validator = VALIDATOR(schema)
    host = {k: v for k, v in doc['host'].items() if k != 'fragmentation'}
    row = {'writer_guid': 'W', 'reader_guid': 'R', 'mtu': 1500, 'sample_bytes': 64000,
           'ip_fragments': 44}
    validator.validate({**doc, 'host': host})
    for value in (None, [], [row], [{**row, 'sample_bytes': 65527, 'ip_fragments': 46}]):
        validator.validate({**doc, 'host': {**host, 'fragmentation': value}})
    for bad in (4, [4], [{**row, 'mtu': 67}], [{**row, 'sample_bytes': 0}],
                [{**row, 'sample_bytes': 65528}],
                [{**row, 'ip_fragments': 1}], [{**row, 'ip_fragments': 4.5}],
                [{**row, 'writer_guid': ''}],
                [{k: v for k, v in row.items() if k != 'reader_guid'}]):
        broken = {**doc, 'host': {**host, 'fragmentation': bad}}
        assert list(validator.iter_errors(broken)), bad


def test_the_discovery_load():
    """`discovery_load` and the participant keys (#253): optional, null where not known."""
    part = {'packets': 1, 'bytes': 2.0, 'bytes_total': 3.0}
    parts = {k: part for k in ('multicast', 'unicast', 'to_tool', 'other')}
    summary = {
        'participants': 2, 'own_participants': 2, 'hosts': 1, 'processes': 2,
        'per_host': [{'host_id': '010feb7d', 'participants': 2, 'processes': 2, 'endpoints': 60}],
        'protocols': {'SIMPLE': 1, '': 1}, 'endpoints': 60, 'max_endpoints_per_participant': 30,
        'participant_pairs': 0,
        'traffic': {'window_s': 8.0, **parts, 'participants_reporting': 2, 'lower_bound': True}}
    older = load(OVERFLOW)
    validator = VALIDATOR(load(SCHEMA))
    assert 'discovery_load' not in older
    doc = {**older, 'discovery_load': summary}
    doc['participants'] = [{
        **doc['participants'][0], 'endpoints': {'writers': 1, 'readers': 2},
        'metatraffic_multicast_locators': [
            {'kind': 'UDPv4', 'address': '239.255.0.1', 'port': 7400}],
        'discovery_traffic': parts}]
    validator.validate(doc)
    doc['participants'][0]['discovery_traffic'] = None
    for key in ('hosts', 'processes', 'traffic'):
        validator.validate({**doc, 'discovery_load': {**summary, key: None}})
    for key in summary:
        broken = {**doc, 'discovery_load': {k: v for k, v in summary.items() if k != key}}
        assert list(validator.iter_errors(broken)), key
    for key in summary['traffic']:
        traffic = {k: v for k, v in summary['traffic'].items() if k != key}
        broken = {**doc, 'discovery_load': {**summary, 'traffic': traffic}}
        assert list(validator.iter_errors(broken)), key
    for key in ('participants', 'endpoints', 'participant_pairs'):
        assert list(validator.iter_errors({**doc, 'discovery_load': {**summary, key: None}})), key


def test_observed_at_ns():
    """`observed_at_ns` (#319): optional, a non-negative integer, declared."""
    schema = load(SCHEMA)
    validator = VALIDATOR(schema)
    older = load(PKG / 'web' / 'sample' / 'sample.json')
    assert 'observed_at_ns' not in older and 'observed_at_ns' not in schema['required']
    doc = {**older, 'observed_at_ns': 1789290000123456789}
    validator.validate(doc)
    assert undeclared_keys(doc, schema, schema, '') == []
    for bad in (-1, 1.5, '1789290000123456789', None):
        assert list(validator.iter_errors({**doc, 'observed_at_ns': bad})), bad


def _resolve(node, schema):
    """Follow a local `$ref` to the node it names."""
    for _ in range(20):
        if not (isinstance(node, dict) and '$ref' in node):
            break
        target = schema
        for part in node['$ref'].lstrip('#/').split('/'):
            target = target[part]
        node = target
    return node


def _branches(node, schema):
    """
    Return the node and every allOf/anyOf/oneOf branch under it.

    A key any one of them declares is declared. They are unioned instead of checked one by one
    because `additionalProperties` and `allOf` do not compose in JSON Schema itself:
    changes.changed_pairs[] carries `from` and `to` in one branch and the pair key in the
    other, and neither branch alone sees both.
    """
    node = _resolve(node, schema)
    if not isinstance(node, dict):
        return []
    out = [node]
    for keyword in ('allOf', 'anyOf', 'oneOf'):
        for branch in node.get(keyword, []):
            out += _branches(branch, schema)
    return out


def undeclared_keys(doc, node, schema, path):
    """
    Return the keys of `doc` that no property of `node` declares (#199).

    A node that declares no properties at all is a free-form object (`stats.physical`,
    `stats.data_count`, ...) and has nothing to violate; one whose `additionalProperties` is a
    schema has its values walked against that schema.
    """
    found = []
    branches = _branches(node, schema)
    if isinstance(doc, dict):
        properties, additional = {}, None
        for branch in branches:
            properties.update(branch.get('properties', {}))
            if additional is None:
                additional = branch.get('additionalProperties')
        for key, value in doc.items():
            if key in properties:
                found += undeclared_keys(value, properties[key], schema, f'{path}.{key}')
            elif isinstance(additional, dict):
                found += undeclared_keys(value, additional, schema, f'{path}.*')
            elif properties:
                found.append(f'{path}.{key}')
    elif isinstance(doc, list):
        items = next((b['items'] for b in branches if 'items' in b), None)
        if items is not None:
            for entry in doc:
                found += undeclared_keys(entry, items, schema, f'{path}[]')
    return found


@pytest.mark.parametrize('sample', SAMPLES, ids=[s.name for s in SAMPLES])
def test_sample_carries_no_key_the_schema_leaves_undeclared(sample):
    """
    Every key the tool writes has to be declared (#199).

    `stats.measured_instances` was rendered by --json and parsed back by diff since #179 while
    the schema never named it, and nothing failed: $defs.stats takes additional properties, so
    validation cannot tell a field the schema documents from one it forgot. The schema stays
    permissive on purpose - a document from a newer tool must not be rejected by an older
    schema - which is why the completeness of the declarations is a test here rather than
    `additionalProperties: false` there.
    """
    schema = load(SCHEMA)
    assert undeclared_keys(load(sample), schema, schema, sample.name) == []


ADVISE_SCHEMA = REPO / 'schema' / 'transport_viz_advise.schema.json'
EXPECT_SCHEMA = REPO / 'schema' / 'transport_viz_expect.schema.json'
POLICIES = sorted((PKG / 'test' / 'fixtures' /
                   'expect').glob('*.json'))


def test_expect_and_advise_schemas_are_valid():
    VALIDATOR.check_schema(load(EXPECT_SCHEMA))
    VALIDATOR.check_schema(load(ADVISE_SCHEMA))


@pytest.mark.parametrize('policy', POLICIES, ids=[p.name for p in POLICIES])
def test_policy_matches_expect_schema(policy):
    """The policies `transport_viz check` is tested with (#249) follow the published schema."""
    assert POLICIES, 'no policy fixtures found'
    VALIDATOR(load(EXPECT_SCHEMA)).validate(load(policy))


@pytest.mark.parametrize('rule', [
    {'min_pairs': 1},                               # no selector
    {'topic': '.*'},                                # no assertion
    {'topic': '.*', 'min_pairs': 0},
    {'topic': '.*', 'max_loss': -1},
    {'topic': '.*', 'transport': ['shm']},
    {'topic': '', 'min_pairs': 1},
    {'topic': '.*', 'min_pairs': 1, 'qos': {}},     # unknown key
    {'topic': '.*', 'min_pairs': 1.5},
    {'topic': '.*', 'max_loss': 1e300},
    {'topic': '.*', 'forbid_codes': ['shm-not-visible']},    # snapshot-level
    {'topic': '.*', 'forbid_codes': ['udp-receive-buffer-overflow']},
    {'topic': '.*', 'forbid_codes': ['socket-buffer-too-small']},
    {'topic': '.*', 'forbid_codes': ['interface-whitelist-unknown']},
    {'topic': '.*', 'forbid_codes': ['udp-fragmentation-heavy']},
    {'topic': '.*', 'forbid_codes': ['multicast-unavailable']},
    {'topic': '.*', 'forbid_codes': ['discovery-participants-high']},
    {'topic': '.*', 'forbid_codes': ['discovery-traffic-dominant']},
    {'topic': '.*', 'forbid_codes': ['discovery-multicast-over-wifi']},
])
def test_expect_schema_rejects_what_check_rejects(rule):
    errors = list(VALIDATOR(load(EXPECT_SCHEMA)).iter_errors(
        {'expect_version': 1, 'rules': [rule]}))
    assert errors, rule


def test_expect_schema_agrees_with_check_on_numbers_and_schema_key():
    """1.0 is an integer for both; $schema is a string for both (test_expect has the parser)."""
    validator = VALIDATOR(load(EXPECT_SCHEMA))
    rules = [{'topic': '.*', 'max_loss': 0.0, 'min_pairs': 2.0}]
    assert not list(validator.iter_errors({'expect_version': 1.0, 'rules': rules}))
    assert list(validator.iter_errors({'expect_version': 1, '$schema': 1, 'rules': rules}))


HOSTS_SCHEMA = REPO / 'schema' / 'transport_viz_hosts.schema.json'
MERGED = sorted((PKG / 'test' / 'fixtures' / 'hosts' / 'expected').glob('*.json'))


def test_hosts_schema_is_valid():
    VALIDATOR.check_schema(load(HOSTS_SCHEMA))


@pytest.mark.parametrize('merged', MERGED, ids=[m.name for m in MERGED])
def test_merged_expected_matches_hosts_schema(merged):
    """The golden merged documents (#556) follow the published schema."""
    VALIDATOR(load(HOSTS_SCHEMA)).validate(load(merged))

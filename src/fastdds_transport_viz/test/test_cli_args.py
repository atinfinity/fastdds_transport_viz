# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
transport_viz argument handling: exits before any DDS participant is created.

Also `transport_viz diff` and `whatif`, which never create one: the two fixture documents under
web/sample/ (a profile change with every node restarted in between, see docs/how-it-works.md).
"""
import csv
import fcntl
import io
import json
import os
import pathlib
import pty
import re
import select
import signal
import struct
import subprocess
import termios
import time
from xml.etree import ElementTree

from ament_index_python.packages import get_package_prefix
import pytest
from test_json_schema import ADVISE_SCHEMA, load, SCHEMA, undeclared_keys, VALIDATOR

# Under pytest-xdist (CMakeLists.txt: -n 4) each worker runs on a ROS domain of its own, 1 to 4,
# so that the live runs of one worker do not keep the discovery of another's from going quiet.
_XDIST_WORKER = os.environ.get('PYTEST_XDIST_WORKER', '')
if _XDIST_WORKER.startswith('gw'):
    os.environ['ROS_DOMAIN_ID'] = str(1 + int(_XDIST_WORKER[2:]))
BINARY = os.path.join(get_package_prefix('fastdds_transport_viz'), 'lib', 'fastdds_transport_viz',
                      'transport_viz')
SAMPLES = pathlib.Path(__file__).resolve().parents[1] / 'web' / 'sample'
BEFORE = str(SAMPLES / 'diff_before.json')
AFTER = str(SAMPLES / 'diff_after.json')
# a Lyrical capture of /large_array with its native-buffer companion topic folded
BUFFER_COMPANION = str(pathlib.Path(__file__).resolve().parent / 'fixtures' /
                       'buffer_companion.json')
SAMPLE = str(SAMPLES / 'sample.json')
SHM_SPLIT = str(SAMPLES / 'shm_split.json')
# what `doctor --all --json` prints for each web/sample/*.json: web/test/model.test.js holds
# the viewer's Problems tab to the same files (#256)
DOCTOR_GOLDENS = sorted((SAMPLES.parent / 'test' / 'fixtures' / 'doctor').glob('*.json'))
POLICIES = pathlib.Path(__file__).resolve().parent / 'fixtures' / 'expect'
PASS = str(POLICIES / 'sample_pass.json')
FAIL = str(POLICIES / 'sample_fail.json')
# the summary line (#285) of web/sample/sample.json
SUMMARY_OF_SAMPLE = ('4 topics, 28 pairs: SHM 17, UDPv4 10, DATA_SHARING 1 | '
                     '0 errors, 3 warnings | 1 host, 5 nodes')


def run(*args):
    return subprocess.run([BINARY, *args], capture_output=True, text=True, timeout=30)


def test_help_exits_zero_with_usage():
    for flag in ('-h', '--help'):
        r = run(flag)
        assert r.returncode == 0, r
        assert r.stdout.startswith('Usage: transport_viz [options]'), r.stdout
        for opt in ('--domain', '--timeout', '--quiet', '--topic', '--node', '--all',
                    '--problems', '--transport', '--code', '--sort',
                    '--no-fold', '--explain',
                    '--locators', '--advise', '--group', '--group-all', '--stats', '--json',
                    '--csv', '--color', '--view',
                    '--wide', '--watch', '--interval', '--publish', '--list-codes', '--key',
                    '--changes-only', '--top', '--expect', '--kind', '--target', '--set'):
            assert opt in r.stdout, opt
        assert 'transport_viz diff <before.json> <after.json>' in r.stdout
        assert 'transport_viz whatif <document.json> --set <setting> [options]' in r.stdout
        assert 'transport_viz doctor [<document.json>] [options]' in r.stdout
        assert 'transport_viz check --expect <policy.json> [<document.json>]' in r.stdout
        assert 'transport_viz advise [<document.json>]' in r.stdout


def test_list_codes_prints_every_code_with_a_description():
    r = run('--list-codes')
    assert r.returncode == 0, r
    lines = r.stdout.splitlines()
    codes = [ln for ln in lines if ln and not ln.startswith(' ')]
    fixes = [ln for ln in lines if ln.startswith('    fix: ')]
    descs = [ln for ln in lines if ln.startswith('    ') and not ln.startswith('    fix: ')]
    assert len(codes) == len(descs) >= 40, (len(codes), len(descs))
    # a remedy line follows the description of the codes that have one, not of every code
    assert 25 <= len(fixes) < len(codes), (len(fixes), len(codes))
    assert 'same-host-guid' in codes and 'shm-not-visible' in codes
    assert codes == sorted(codes)
    i = lines.index('shm-stale-files')
    assert lines[i + 2].startswith("    fix: Run 'fastdds shm clean'"), lines[i:i + 3]
    i = lines.index('same-host-guid')
    assert not lines[i + 2].startswith('    fix:'), lines[i:i + 3]


def test_unknown_option_exits_2():
    r = run('--bogus')
    assert r.returncode == 2, r
    assert 'unknown option: --bogus' in r.stderr
    assert 'Usage:' in r.stdout


def test_missing_value_exits_2():
    for flag in ('--timeout', '--topic', '--node', '--domain', '--color'):
        r = run(flag)
        assert r.returncode == 2, (flag, r)
        assert f'{flag} requires a value' in r.stderr, (flag, r.stderr)


def test_invalid_regex_exits_2():
    r = run('--topic', '(')
    assert r.returncode == 2, r
    assert "--topic: invalid regex '('" in r.stderr
    r = run('--node', '[')
    assert r.returncode == 2, r
    assert "--node: invalid regex '['" in r.stderr


def test_color_modes_are_accepted_and_always_paints_without_a_terminal():
    for mode in ('auto', 'never'):
        r = run('--color', mode, '--list-codes')
        assert r.returncode == 0, (mode, r)
        assert '\033[' not in r.stdout
    # a table with no endpoints still carries the bold "shared memory:" label
    r = run('--color', 'always', '--view', 'detailed', '--timeout', '0.5', '--quiet', '0')
    assert r.returncode == 0, r
    assert (
        '\033[1mshared memory: \033[0m' in r.stdout or '(no endpoints discovered' in r.stdout
    ), r.stdout
    assert '\033[' in r.stdout


CSV_HEADER = [
    'observed_at', 'domain', 'topic', 'type', 'writer_node', 'writer_host', 'writer_guid',
    'reader_node', 'reader_host', 'reader_guid', 'transport', 'confidence', 'reasons',
    'warnings', 'measured_transports', 'packets', 'bytes', 'delivered_per_s',
    'delivered_per_s_lower_bound', 'latency_mean_s', 'latency_min_s', 'latency_max_s',
    'latency_last_s', 'lost_packets', 'resent_datas']


def test_csv_is_a_header_and_rows_and_excludes_json():
    # #83: the header also comes when nothing was discovered, and every row has its columns
    r = run('--csv', '--timeout', '0.5', '--quiet', '0')
    assert r.returncode == 0, r
    rows = list(csv.reader(io.StringIO(r.stdout)))
    assert rows[0] == CSV_HEADER, rows
    assert all(len(row) == len(CSV_HEADER) for row in rows), rows
    r = run('--csv', '--json')
    assert r.returncode == 2 and '--json and --csv are exclusive' in r.stderr, r


def test_watch_csv_prints_the_header_once():
    proc = subprocess.Popen([BINARY, '--watch', '--csv', '--interval', '0.3'],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        time.sleep(2.5)   # the first frame waits for discovery to go quiet, then 0.3 s each
    finally:
        proc.terminate()
        out, _ = proc.communicate(timeout=15)
    rows = list(csv.reader(io.StringIO(out)))
    assert rows and rows[0] == CSV_HEADER, out
    assert CSV_HEADER not in rows[1:], out
    assert '\033[' not in out, 'no terminal screen for CSV'


def test_publish_applies_to_watch_only():
    # #318: before anything is observed; a command says its own status, or refuses --watch
    for args, status in ((['--publish'], 2), (['--json', '--publish'], 2),
                         (['doctor', '--publish'], 3), (['advise', '--publish'], 3),
                         (['diff', BEFORE, AFTER, '--publish'], 2)):
        r = run(*args)
        assert r.returncode == status, (args, r)
        assert r.stderr.startswith('--publish applies to --watch only'), (args, r)
        assert r.stdout == '', (args, r)
    r = run('doctor', '--watch', '--publish')
    assert r.returncode == 3 and '--watch does not apply to doctor' in r.stderr, r


def test_explain_ros_args_and_default_timeout():
    r = run('--explain', '--timeout', '0.5', '--quiet', '0')
    assert r.returncode == 0, r
    assert "Legend: '?' after a transport" in r.stdout
    # --advise implies --explain (the legend is where the remedies of the codes in use go)
    r = run('--advise', '--timeout', '0.5', '--quiet', '0')
    assert r.returncode == 0, r
    assert "Legend: '?' after a transport" in r.stdout
    # everything after --ros-args is left to rclcpp
    r = run('--timeout', '0.5', '--quiet', '0', '--ros-args', '--log-level', 'warn')
    assert r.returncode == 0, r
    # no --timeout: the default of 6 s applies
    t0 = time.monotonic()
    r = run('--quiet', '0')
    assert r.returncode == 0, r
    assert 5.5 <= time.monotonic() - t0 <= 20


def test_unloadable_rmw_exits_1_before_discovery():
    # The CI image ships only rmw_fastrtps_cpp, so "another middleware" cannot be exercised
    # end to end here (test_rmw_check.cpp pins that verdict). An RMW that cannot be loaded
    # is stopped even earlier: rcl's own load-time check exits 1 naming it before main()
    # runs, so the binary never reaches discovery. Either way: exit 1, the name in stderr.
    env = dict(os.environ, RMW_IMPLEMENTATION='rmw_bogus_cpp')
    t0 = time.monotonic()
    r = subprocess.run([BINARY, '--timeout', '5'], capture_output=True, text=True, timeout=30,
                       env=env)
    assert r.returncode == 1, r
    assert 'rmw_bogus_cpp' in r.stderr, r.stderr
    assert time.monotonic() - t0 < 4, 'exited before the discovery timeout'
    assert r.stdout == ''


def test_fast_dds_errors_go_to_stderr():
    # Fast DDS logs an error about the value and continues with the default transports
    env = dict(os.environ, FASTDDS_BUILTIN_TRANSPORTS='bogus')
    for args in (('--json',), ('advise', '--json'), ('advise', '--kind', 'env')):
        r = subprocess.run(
            [BINARY, *args, '--timeout', '0.5', '--quiet', '0'], capture_output=True, text=True,
            timeout=30, env=env)
        assert r.returncode == 0, r
        assert "Wrong value 'bogus'" in r.stderr, (args, r.stderr)
        assert 'Wrong value' not in r.stdout, (args, r.stdout)
        if '--json' in args:
            json.loads(r.stdout)


def test_discovery_range_off_prints_a_warning():
    env = dict(os.environ, ROS_AUTOMATIC_DISCOVERY_RANGE='OFF')
    r = subprocess.run(
        [BINARY, '--timeout', '0.5', '--quiet', '0'], capture_output=True, text=True,
        timeout=30, env=env)
    assert r.returncode == 0, r
    assert 'ROS_AUTOMATIC_DISCOVERY_RANGE=OFF disables discovery' in r.stderr


def test_invalid_color_mode_exits_2():
    r = run('--color', 'pink')
    assert r.returncode == 2, r
    assert '--color expects auto, always or never' in r.stderr


# ---- transport_viz diff -----------------------------------------------------------------

def pairs_of(doc, topic_name):
    return next(t for t in doc['topics'] if t['topic'] == topic_name)['pairs']


def test_group_and_group_all_reach_the_table_and_csv_ignores_them():
    """--group lists 5 pairs of a group and counts the others, --group-all lists them all."""
    # a prediction has no measurements, which would keep the idle pairs of the sample apart
    args = ('whatif', SAMPLE, '--set', 'datasharing=off', '--color', 'never', '--wide')
    grouped = run(*args, '--group')
    everything = run(*args, '--group-all')
    assert (grouped.returncode, everything.returncode) == (1, 1), (grouped, everything)

    def groups(text):
        """(pairs a group line announces, pair rows under it, the count of its '+N more')."""
        found = []
        for line in text.splitlines():
            m = re.match(r' {7}(?:\w+ )?(\d+) pairs, ', line)
            if m:
                found.append([int(m.group(1)), 0, 0])
            elif found and re.match(r' {9}\S.* -> ', line):
                found[-1][1] += 1
            elif found and re.match(r' {9}\+(\d+) more$', line):
                found[-1][2] = int(line.split('+')[1].split()[0])
        return found

    some, every = groups(grouped.stdout), groups(everything.stdout)
    assert [g[0] for g in some] == [g[0] for g in every] and some, grouped.stdout
    assert max(g[0] for g in some) > 5, grouped.stdout
    for announced, listed, more in some:
        assert (listed, more) == (min(announced, 5), max(announced - 5, 0)), grouped.stdout
    for announced, listed, more in every:
        assert (listed, more) == (announced, 0), everything.stdout
    # the rows of -v without it, and -v is implied
    plain = run(*args, '-v')
    assert ' pairs, ' not in plain.stdout and grouped.stdout != plain.stdout
    # nothing to group in the JSON or in the CSV
    want = run('diff', SAMPLE, SAMPLE, '--json')
    for flag in ('--group', '--group-all'):
        r = run('diff', SAMPLE, SAMPLE, '--json', flag)
        assert (r.returncode, r.stdout, r.stderr) == (0, want.stdout, want.stderr), flag
        # a live run, accepted: only the exit code, as the other live runs here (Humble's Fast
        # DDS may print "Failed to delete participant" on its way out); without pairs it does
        # not show that the CSV ignores the flag, which render_csv does not read
        r = run('--csv', flag, '--timeout', '0.5', '--quiet', '0')
        assert r.returncode == 0, r
        assert next(csv.reader(io.StringIO(r.stdout))) == CSV_HEADER, r.stdout
        assert ' pairs, ' not in r.stdout


def test_diff_node_key_survives_the_restart_and_exits_1():
    r = run('diff', BEFORE, AFTER)
    assert r.returncode == 1, r
    assert 'changes: +2 pairs  -2 pairs  ~1 changed' in r.stdout, r.stdout
    assert '+  /chatter' in r.stdout and '+  /new_topic' in r.stdout, r.stdout
    assert '-  /old_topic' in r.stdout and '(removed)' in r.stdout, r.stdout
    assert '/cmd_vel' in r.stdout            # unchanged topics stay in the table ...
    assert 'raw_topic' not in r.stdout       # ... but a non-ROS topic needs --all
    assert '\033[' not in r.stdout
    # the pair rows: the changed pair marked '~', the removed one a ghost with its old label
    r = run('diff', '-v', BEFORE, AFTER)
    assert r.returncode == 1, r
    assert '~      /talker@local -> /listener@local' in r.stdout, r.stdout
    assert '-      /talker@local -> /listener_udp@host:0a0b0c0e' in r.stdout, r.stdout


def test_diff_guid_key_sees_every_restarted_pair():
    r = run('diff', '--key', 'guid', BEFORE, AFTER)
    assert r.returncode == 1, r
    assert 'changes: +5 pairs  -5 pairs' in r.stdout, r.stdout
    # the raw DDS pair kept its GUIDs, so under --all it is the one unchanged pair
    r = run('diff', '--key', 'guid', '--all', '--changes-only', BEFORE, AFTER)
    assert r.returncode == 1, r
    assert 'raw_topic' not in r.stdout, r.stdout
    r = run('diff', '--key', 'guid', '--all', BEFORE, AFTER)
    assert '   raw_topic' in r.stdout, r.stdout


def test_diff_of_a_document_with_itself_exits_0():
    for key in ('node', 'guid'):
        r = run('diff', '--key', key, BEFORE, BEFORE)
        assert r.returncode == 0, (key, r)
        assert 'changes: none' in r.stdout, r.stdout
        assert '(removed)' not in r.stdout


def test_diff_shows_folded_buffer_companion_topics_only_with_all():
    r = run('diff', '--json', BUFFER_COMPANION, BUFFER_COMPANION)
    assert r.returncode == 0, r
    doc = json.loads(r.stdout)
    assert [t['topic'] for t in doc['topics']] == ['/large_array']
    assert 'buffer-companion-folded' in doc['topics'][0]['pairs'][0]['reasons']
    r = run('diff', '--all', '--json', BUFFER_COMPANION, BUFFER_COMPANION)
    assert r.returncode == 0, r
    parent, companion = json.loads(r.stdout)['topics']
    assert companion['topic'] == '/large_array/_buf_cpu'
    assert companion['writers'][0]['buffer_parent_guid'] == parent['writers'][0]['guid']
    assert companion['readers'][0]['buffer_parent_guid'] == parent['readers'][0]['guid']
    assert 'buffer_parent_guid' not in parent['writers'][0]
    r = run('diff', BUFFER_COMPANION, BUFFER_COMPANION)
    assert r.returncode == 0, r
    assert '/large_array/_buf_cpu' not in r.stdout and '/large_array' in r.stdout


def test_diff_json_is_the_after_document_plus_changes():
    r = run('diff', '--json', BEFORE, AFTER)
    assert r.returncode == 1, r
    doc = json.loads(r.stdout)
    assert doc['schema_version'] == 1
    assert doc['observed_at'] == '2026-09-13T09:05:00Z'          # the after document ...
    assert [t['topic'] for t in doc['topics']] == ['/chatter', '/cmd_vel', '/new_topic']
    c = doc['changes']
    assert c['key'] == 'node'
    assert c['before'] == {'observed_at': '2026-09-13T09:00:00Z', 'domain': 0}
    assert sorted((p['topic'], p['reader_node']) for p in c['added_pairs']) == [
        ('/chatter', '/listener2'), ('/new_topic', '/sink2')]
    assert sorted((p['topic'], p['reader_node']) for p in c['removed_pairs']) == [
        ('/chatter', '/listener_udp'), ('/old_topic', '/sink')]
    assert len(c['changed_pairs']) == 1
    ch = c['changed_pairs'][0]
    assert (ch['topic'], ch['writer_node'], ch['reader_node']) == (
        '/chatter', '/talker', '/listener')
    assert ch['from']['transport'] == 'SHM' and ch['to']['transport'] == 'UDPv4'
    # after a restart the GUIDs differ: the key carries the after ones, `from` the before ones
    assert ch['writer_guid'] != ch['from']['writer_guid']
    assert ch['from']['writer_guid'] == pairs_of(json.load(open(BEFORE)), '/chatter')[0][
        'writer_guid']
    assert ch['writer_guid'] == pairs_of(json.load(open(AFTER)), '/chatter')[0]['writer_guid']
    # --changes-only prunes the unchanged /cmd_vel from `topics`, not from `changes`
    r = run('diff', '--json', '--changes-only', BEFORE, AFTER)
    assert r.returncode == 1, r
    pruned = json.loads(r.stdout)
    assert [t['topic'] for t in pruned['topics']] == ['/chatter', '/new_topic']
    assert pruned['changes'] == c


def test_diff_json_matches_the_shipped_diff_sample():
    """The binary reproduces web/sample/diff.json (what it printed for the fixtures with --all)."""
    # the web viewer's JavaScript port of the comparison is tested against the same file
    r = run('diff', '--all', '--json', BEFORE, AFTER)
    assert r.returncode == 1, r
    with open(SAMPLES / 'diff.json') as f:
        assert json.loads(r.stdout) == json.load(f)


def test_diff_filters_apply_to_both_documents():
    r = run('diff', '--json', '--topic', '^/chatter$', BEFORE, AFTER)
    assert r.returncode == 1, r
    c = json.loads(r.stdout)['changes']
    assert {p['topic'] for p in c['added_pairs'] + c['removed_pairs'] + c['changed_pairs']} == {
        '/chatter'}
    r = run('diff', '--json', '--node', 'teleop', BEFORE, AFTER)
    assert r.returncode == 0, r
    assert json.loads(r.stdout)['changes']['added_pairs'] == []
    r = run('diff', '--topic', '(', BEFORE, AFTER)
    assert r.returncode == 2, r


def test_problems_transport_and_code_choose_the_pairs_shown():   # #283
    def shown(*args):
        r = run('diff', '--json', SAMPLE, SAMPLE, *args)
        assert r.returncode == 0, (args, r)
        topics = json.loads(r.stdout)['topics']
        return {t['topic']: len(t['pairs']) for t in topics}, topics

    everything, _ = shown()
    assert everything == {
        '/bounded': 1, '/chatter': 2, '/parameter_events': 25, '/rosout': 0}
    shm, topics = shown('--transport', 'shm')
    assert shm == {'/chatter': 1, '/parameter_events': 16}
    fast = topics[0]['pairs'][0]['measured']['latency_s']['mean']
    assert topics[0]['latency_s'] == fast
    assert shown('--transport', 'data_sharing')[0] == {'/bounded': 1}
    # any of a list, in any case; a topic without pairs has no transport
    assert shown('--transport', 'SHM,udpv4')[0] == {'/chatter': 2, '/parameter_events': 25}
    assert shown('--transport', 'TCPv4')[0] == {}
    problems, topics = shown('--problems')
    assert problems == {'/chatter': 1, '/parameter_events': 9}
    # the topic is what is shown of it: the endpoints of the pairs, and their numbers
    chatter = topics[0]
    assert chatter['pairs'][0]['transport'] == 'UDPv4'
    assert chatter['pairs'][0]['reader_node'] == '/listener_udp'
    assert len(chatter['writers']) == 1 and len(chatter['readers']) == 1
    assert chatter['readers'][0]['node'] == '/listener_udp', chatter['readers']
    slow = chatter['pairs'][0]['measured']['latency_s']['mean']
    assert chatter['latency_s'] == slow and slow > fast
    # a code of a pair, or of a topic without pairs
    assert shown('--code', 'reader-no-shm-locator')[0] == {
        '/chatter': 1, '/parameter_events': 5}
    assert shown('--code', 'no-matching-reader')[0] == {'/rosout': 0}
    assert shown('--code', 'no-matching-reader,reader-no-shm-locator')[0] == {
        '/chatter': 1, '/parameter_events': 5, '/rosout': 0}
    # the options are ANDed, as --topic and --node are with them
    assert shown('--problems', '--transport', 'SHM')[0] == {}
    assert shown('--problems', '--code', 'no-matching-reader')[0] == {}
    assert shown('--transport', 'UDPv4', '--code', 'reader-no-shm-locator',
                 '--topic', 'chatter')[0] == {'/chatter': 1}


def test_the_foot_counts_what_the_filter_hides():   # #283
    r = run('diff', SAMPLE, SAMPLE, '--transport', 'SHM')
    assert r.returncode == 0, r
    lines = r.stdout.splitlines()
    assert lines[1].split() == ['/chatter', '1', '1', 'SHM', 'x1', '199', 'µs', '0', 'ok:',
                                'shared', 'memory'], r.stdout
    assert lines[2].split()[:5] == ['/parameter_events', '4', '4', 'SHM', 'x16'], r.stdout
    at = lines.index('changes: none')
    assert lines[at + 1] == \
        'filter: --transport SHM: 17 of 28 pairs, 0 of 1 topic without pairs', r.stdout
    # in the detailed view too, and the options as they were understood
    r = run('diff', '-v', SAMPLE, SAMPLE, '--code', 'reader-no-shm-locator', '--problems',
            '--transport', 'udpv4,NONE,UDPv4')
    assert 'filter: --problems --transport UDPv4,NONE --code reader-no-shm-locator: ' \
        '6 of 28 pairs, 0 of 1 topic without pairs\n' in r.stdout, r.stdout
    assert 'SHM' not in r.stdout.split('changes:')[0], r.stdout
    # nothing left is not "no endpoints discovered"
    for view in ('simple', 'detailed'):
        r = run('diff', '--view', view, SAMPLE, SAMPLE, '--transport', 'TCPv4')
        assert r.returncode == 0, r
        assert 'filter: --transport TCPv4: 0 of 28 pairs, 0 of 1 topic without pairs\n' \
            in r.stdout, r.stdout
        assert 'no endpoints' not in r.stdout and '/chatter' not in r.stdout, r.stdout
    # without a filter there is no such line
    assert 'filter:' not in run('diff', SAMPLE, SAMPLE).stdout


def test_the_filter_is_of_what_is_shown_not_of_what_is_compared():   # #283
    whole = json.loads(run('diff', '--json', BEFORE, AFTER).stdout)
    for args in (['--transport', 'UDPv4'], ['--transport', 'SHM'], ['--problems'],
                 ['--transport', 'TCPv6'], ['--code', 'no-matching-reader']):
        r = run('diff', '--json', BEFORE, AFTER, *args)
        assert r.returncode == 1, (args, r)
        assert json.loads(r.stdout)['changes'] == whole['changes'], args
        r = run('diff', BEFORE, AFTER, *args)
        assert r.returncode == 1, (args, r)
        assert 'changes: +2 pairs  -2 pairs  ~1 changed\nfilter: ' in r.stdout, r.stdout
    # a removed pair leaves its row if it passed in the document it is from
    r = run('diff', '-v', '--wide', BEFORE, AFTER, '--transport', 'UDPv4')
    assert '~      /talker@local -> /listener@local' in r.stdout, r.stdout
    assert '-      /talker@local -> /listener_udp@host:0a0b0c0e' in r.stdout, r.stdout
    assert '-  /old_topic' in r.stdout, r.stdout
    assert '/listener2@local' not in r.stdout and '/cmd_vel' not in r.stdout, r.stdout
    assert 'filter: --transport UDPv4: 1 of 5 pairs\n' in r.stdout, r.stdout
    r = run('diff', '-v', '--wide', BEFORE, AFTER, '--transport', 'SHM')
    assert '+      /talker@local -> /listener2@local' in r.stdout, r.stdout
    assert '(removed)' not in r.stdout and '/listener_udp' not in r.stdout, r.stdout
    assert '   /cmd_vel' in r.stdout, r.stdout
    # --changes-only is of the rows that are left
    r = run('diff', BEFORE, AFTER, '--transport', 'SHM', '--changes-only')
    assert '+  /new_topic' in r.stdout and '/cmd_vel' not in r.stdout, r.stdout
    # whatif: the prediction moves 17 pairs off shared memory, and says so with none shown
    r = run('whatif', SAMPLE, '--set', UDPV4, '--transport', 'SHM')
    assert r.returncode == 1, r
    assert 'changes: ~17 changed\nfilter: --transport SHM: 0 of 28 pairs, ' \
        '0 of 1 topic without pairs\n' in r.stdout, r.stdout
    r = run('whatif', SAMPLE, '--set', UDPV4, '--transport', 'UDPv4', '--json')
    assert r.returncode == 1, r
    doc = json.loads(r.stdout)
    assert len(doc['changes']['changed_pairs']) == 17
    assert sum(len(t['pairs']) for t in doc['topics']) == 27


def test_filter_usage_errors_exit_2():   # #283
    for args, message in (
            (['--transport', 'UDP'], "--transport: unknown transport 'UDP' (one of UDPv4, "
             'UDPv6, TCPv4, TCPv6, SHM, DATA_SHARING, NONE)'),
            (['--transport', 'SHM,'], '--transport expects a comma separated list'),
            (['--transport', ''], '--transport expects a comma separated list'),
            (['--transport'], '--transport requires a value'),
            (['--code', 'no-such-code'], "--code: unknown code 'no-such-code' (see "
             'transport_viz --list-codes)'),
            (['--code', 'shm-stale-files'], '--code: shm-stale-files is about the whole '
             'observation'),
            (['--code', ''], '--code expects a comma separated list'),
            (['--code'], '--code requires a value')):
        for command in ([], ['diff', BEFORE, AFTER], ['whatif', SAMPLE, '--set', UDPV4]):
            r = run(*command, *args)
            assert r.returncode == 2 and message in r.stderr, (command, args, r)
            assert r.stdout == '', (command, args, r)


def test_filter_on_a_live_run():   # #283
    # real DDS: only the exit status (Fast DDS may complain on stderr while it leaves)
    for args in (['--problems', '--code', 'same-host-guid'],
                 ['--transport', 'SHM,UDPv4', '--json']):
        r = run('--timeout', '0.5', '--quiet', '0', *args)
        assert r.returncode == 0, (args, r)
    r = run('--timeout', '0.5', '--quiet', '0', '--transport', 'SHM', '--csv')
    assert r.returncode == 0, r
    assert r.stdout.splitlines()[0].split(',') == CSV_HEADER, r.stdout


def topics_shown(*args, status=0):
    r = run(*args, '--json')
    assert r.returncode == status, (args, r)
    return [t['topic'] for t in json.loads(r.stdout)['topics']]


def rows_shown(*args, status=0):
    """Return the names of the rows of the table, in its order."""
    r = run(*args)
    assert r.returncode == status, (args, r)
    table = r.stdout.split('\nchanges:')[0].splitlines()[1:]
    return [line.split()[0] for line in table if line[3:4] == '/']


def test_sort_orders_the_rows():   # #283
    by_name = ['/bounded', '/chatter', '/parameter_events', '/rosout']
    for key, expected in (
            ('name', by_name),
            # UDPv4 before shared memory before data sharing; a topic without pairs is last
            ('transport', ['/chatter', '/parameter_events', '/bounded', '/rosout']),
            # the slowest first; /parameter_events has no latency and keeps its place by name
            ('latency', ['/chatter', '/bounded', '/parameter_events', '/rosout']),
            # the sample has no rates and no losses: nothing to sort by is the order by name
            ('hz', by_name),
            ('loss', by_name),
            ('bytes', ['/parameter_events', '/chatter', '/bounded', '/rosout']),
            # two warnings: 9 pairs with a problem before 1
            ('severity', ['/parameter_events', '/chatter', '/bounded', '/rosout'])):
        assert topics_shown('diff', SAMPLE, SAMPLE, '--sort', key) == expected, key
        for view in ('simple', 'detailed'):
            assert rows_shown('diff', SAMPLE, SAMPLE, '--sort', key, '--view', view) == \
                expected, (key, view)
        assert rows_shown('diff', SAMPLE, SAMPLE, '--sort', key, '-v', '--all') == expected, key
    assert topics_shown('diff', SAMPLE, SAMPLE) == by_name
    # the last --sort counts, as with every option given twice
    assert topics_shown('diff', SAMPLE, SAMPLE, '--sort', 'bytes', '--sort', 'name') == by_name
    # of what the filters leave
    assert topics_shown('diff', SAMPLE, SAMPLE, '--sort', 'severity', '--transport', 'SHM') == [
        '/chatter', '/parameter_events']
    # a prediction is sorted as it is predicted
    assert topics_shown('whatif', SAMPLE, '--set', UDPV4, '--sort', 'severity', status=1) == [
        '/parameter_events', '/chatter', '/bounded', '/rosout']


def test_top_shows_the_first_rows_and_counts_the_rest():   # #283
    r = run('diff', SAMPLE, SAMPLE, '--sort', 'transport', '--top', '2')
    assert r.returncode == 0, r
    assert 'changes: none\n+2 more rows (raise --top)\n\n' in r.stdout, r.stdout
    assert '   /bounded ' not in r.stdout and '   /rosout ' not in r.stdout, r.stdout
    assert rows_shown('diff', SAMPLE, SAMPLE, '--sort', 'transport', '--top', '2') == [
        '/chatter', '/parameter_events']
    # without --sort: the first rows by name
    assert rows_shown('diff', SAMPLE, SAMPLE, '--top', '3') == [
        '/bounded', '/chatter', '/parameter_events']
    r = run('diff', SAMPLE, SAMPLE, '--top', '3')
    assert '\n+1 more row (raise --top)\n' in r.stdout, r.stdout
    # in the detailed view too, with the pairs of the rows that are left
    r = run('diff', SAMPLE, SAMPLE, '--sort', 'severity', '-v', '--top', '1')
    assert r.returncode == 0, r
    assert 'changes: none\n+3 more rows (raise --top)\n\n' in r.stdout, r.stdout
    assert '   /chatter ' not in r.stdout and '/listener_udp@' in r.stdout, r.stdout
    # nothing is left out: no line
    for top in ('4', '5', '1000'):
        r = run('diff', SAMPLE, SAMPLE, '--top', top)
        assert r.returncode == 0 and 'raise --top' not in r.stdout, (top, r)
        assert len(rows_shown('diff', SAMPLE, SAMPLE, '--top', top)) == 4
    assert 'raise --top' not in run('diff', SAMPLE, SAMPLE).stdout
    # no row at all is asked for now and then: the foot is what there is
    r = run('diff', SAMPLE, SAMPLE, '--top', '0')
    assert r.returncode == 0, r
    assert r.stdout.startswith('changes: none\n+4 more rows (raise --top)\n'), r.stdout
    assert 'no endpoints' not in r.stdout, r.stdout
    # the rows are those the filters leave, and their line comes after
    r = run('diff', SAMPLE, SAMPLE, '--sort', 'loss', '--top', '1', '--transport', 'SHM')
    assert r.returncode == 0, r
    assert 'changes: none\n+1 more row (raise --top)\nfilter: --transport SHM: 17 of 28 ' \
        'pairs, 0 of 1 topic without pairs\n' in r.stdout, r.stdout
    # --json: the first topics, and nothing that says so
    assert topics_shown('diff', SAMPLE, SAMPLE, '--sort', 'transport', '--top', '2') == [
        '/chatter', '/parameter_events']
    assert topics_shown('diff', SAMPLE, SAMPLE, '--top', '0') == []
    assert 'raise --top' not in run('diff', SAMPLE, SAMPLE, '--top', '1', '--json').stdout


def test_sort_and_top_are_of_what_is_shown_not_of_what_is_compared():   # #283
    whole = json.loads(run('diff', '--json', BEFORE, AFTER).stdout)
    for args in (['--top', '1'], ['--top', '0'], ['--sort', 'severity'],
                 ['--sort', 'transport', '--top', '2']):
        r = run('diff', '--json', BEFORE, AFTER, *args)
        assert r.returncode == 1, (args, r)
        assert json.loads(r.stdout)['changes'] == whole['changes'], args
        r = run('diff', BEFORE, AFTER, *args)
        assert r.returncode == 1, (args, r)
        assert 'changes: +2 pairs  -2 pairs  ~1 changed\n' in r.stdout, r.stdout
    # the rows of what is gone are no rows of the table that is cut: they stay
    r = run('diff', BEFORE, AFTER, '--top', '1')
    assert '+  /chatter' in r.stdout and '-  /old_topic' in r.stdout, r.stdout
    assert '/cmd_vel' not in r.stdout and '/new_topic' not in r.stdout, r.stdout
    assert 'changes: +2 pairs  -2 pairs  ~1 changed\n+2 more rows (raise --top)\n' \
        in r.stdout, r.stdout
    # a removed pair goes with the row it is under
    r = run('diff', '-v', '--wide', BEFORE, AFTER, '--top', '1')
    assert '-      /talker@local -> /listener_udp@host:0a0b0c0e' in r.stdout, r.stdout
    # whatif says what moves with the rows cut
    r = run('whatif', SAMPLE, '--set', UDPV4, '--sort', 'severity', '--top', '2')
    assert r.returncode == 1, r
    assert 'changes: ~17 changed\n+2 more rows (raise --top)\n' in r.stdout, r.stdout
    r = run('whatif', SAMPLE, '--set', UDPV4, '--top', '1', '--json')
    assert r.returncode == 1, r
    doc = json.loads(r.stdout)
    assert len(doc['changes']['changed_pairs']) == 17 and len(doc['topics']) == 1


def test_top_leaves_what_a_row_says_of_the_rows_it_hides(tmp_path):   # #283
    # a service whose client and server did not match is two rows, each "not matched" because
    # the other one is there; the other one cut by --top is still there
    with open(SAMPLES / 'services.json') as f:
        doc = json.load(f)
    emptied = [t for t in doc['topics']
               if t['dds_topic'] in ('rq/add_two_intsRequest', 'rr/add_two_intsReply')]
    assert len(emptied) == 2, [t['dds_topic'] for t in doc['topics']]
    for t in emptied:
        t['pairs'] = []
    path = str(tmp_path / 'unmatched.json')
    with open(path, 'w') as f:
        json.dump(doc, f)

    def verdicts(*args):
        r = run('diff', path, path, '--all', '--wide', *args)
        assert r.returncode == 0, (args, r)
        table = r.stdout.split('\nchanges:')[0].splitlines()
        return [line.split('  ')[-1].strip() for line in table
                if 'SERVICE /add_two_ints ' in line]

    assert verdicts() == ['not matched', 'not matched']
    assert 'raise --top' not in run('diff', path, path, '--all', '--top', '30').stdout
    seen = set()
    for top in range(31):
        for sort in ([], ['--sort', 'severity'], ['--sort', 'transport']):
            cut = verdicts('--top', str(top), *sort)
            assert set(cut) <= {'not matched'}, (top, sort, cut)
            seen.add(len(cut))
    assert seen == {0, 1, 2}, seen      # one of the two rows alone was looked at


def test_sort_and_top_usage_errors_exit_2():   # #283
    for args, message in (
            (['--sort', 'rate'], "--sort: unknown key 'rate' (one of name, transport, latency, "
             'hz, loss, bytes, severity)'),
            (['--sort', 'Latency'], "--sort: unknown key 'Latency'"),
            (['--sort', 'name,hz'], "--sort: unknown key 'name,hz'"),
            (['--sort', ''], "--sort: unknown key ''"),
            (['--sort'], '--sort requires a value'),
            (['--top', '-1'], '--top expects a non-negative integer'),
            (['--top', 'x'], '--top expects a non-negative integer'),
            (['--top', '1.5'], '--top expects a non-negative integer'),
            (['--top', ''], '--top expects a non-negative integer'),
            (['--top'], '--top requires a value')):
        for command in ([], ['diff', BEFORE, AFTER], ['whatif', SAMPLE, '--set', UDPV4]):
            r = run(*command, *args)
            assert r.returncode == 2 and message in r.stderr, (command, args, r)
            assert r.stdout == '', (command, args, r)


def test_sort_and_top_on_a_live_run():   # #283
    # real DDS: only the exit status (Fast DDS may complain on stderr while it leaves)
    for args in (['--sort', 'latency', '--top', '3'], ['--sort', 'severity', '-v', '--all'],
                 ['--top', '0', '--json'], ['--sort', 'hz', '--stats', '--top', '1']):
        r = run('--timeout', '0.5', '--quiet', '0', *args)
        assert r.returncode == 0, (args, r)
    r = run('--timeout', '0.5', '--quiet', '0', '--sort', 'bytes', '--top', '2', '--csv')
    assert r.returncode == 0, r
    assert r.stdout.splitlines()[0].split(',') == CSV_HEADER, r.stdout


def test_diff_reads_stdin_and_json_lines():
    with open(AFTER) as f:
        after = f.read()
    r = subprocess.run([BINARY, 'diff', BEFORE, '-'], input=after, capture_output=True,
                       text=True, timeout=30)
    assert r.returncode == 1, r
    assert 'changes: +2 pairs  -2 pairs  ~1 changed' in r.stdout
    # a --watch --json log: two compact documents, the last one counts
    lines = json.dumps(json.load(open(BEFORE))) + '\n' + json.dumps(json.load(open(AFTER))) + '\n'
    r = subprocess.run([BINARY, 'diff', BEFORE, '-'], input=lines, capture_output=True,
                       text=True, timeout=30)
    assert r.returncode == 1, r
    assert '2 documents (JSON Lines), comparing the last one' in r.stderr, r.stderr
    r = subprocess.run([BINARY, 'diff', '-', '-'], capture_output=True, text=True, timeout=30)
    assert r.returncode == 2, r
    assert 'only one of the two documents can come from stdin' in r.stderr


def test_diff_colors_marks_when_asked():
    r = run('diff', '--color', 'always', BEFORE, AFTER)
    assert r.returncode == 1, r
    assert '\033[32m+\033[0m' in r.stdout, r.stdout       # green added mark
    assert '\033[2m-\033[0m' in r.stdout, r.stdout        # dim removed mark
    assert '\033[1mchanges: \033[0m' in r.stdout, r.stdout


def run_on_terminal(cols, *args):
    """Stdout of transport_viz on a terminal of `cols` columns; stdin and stderr are none."""
    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', 50, cols, 0, 0))
    proc = subprocess.Popen([BINARY, *args], stdin=subprocess.DEVNULL, stdout=slave,
                            stderr=subprocess.DEVNULL)
    os.close(slave)
    out = b''
    end = time.monotonic() + 30
    while True:
        if not select.select([master], [], [], max(0, end - time.monotonic()))[0]:
            proc.kill()
            break
        try:
            data = os.read(master, 65536)
        except OSError:      # EIO: the other side is closed
            break
        if not data:
            break
        out += data
    os.close(master)
    proc.wait(timeout=30)
    return out.decode().replace('\r\n', '\n')


def run_view(env, *args):
    values = {k: v for k, v in os.environ.items() if k != 'TRANSPORT_VIZ_VIEW'}
    if env is not None:
        values['TRANSPORT_VIZ_VIEW'] = env
    return subprocess.run(
        [BINARY, *args], capture_output=True, text=True, timeout=30, env=values)


def test_view_option_variable_and_detail_options():   # #299
    files = (SHM_SPLIT, SHM_SPLIT)
    simple = run_view(None, 'diff', *files)
    assert simple.returncode == 0 and simple.stderr == '', simple
    head = simple.stdout.splitlines()[0].split()
    assert head == ['TOPIC', 'PUBS', 'SUBS', 'TRANSPORT', 'VERDICT']
    assert 'no communication' in simple.stdout
    assert '(shm-ipc-namespace-split)' in simple.stdout
    detailed = run_view(None, 'diff', '--view', 'detailed', *files)
    assert 'TYPE' in detailed.stdout.splitlines()[0]
    assert 'VERDICT' not in detailed.stdout

    # the option wins over the variable, an empty variable is none
    for env, args, want in (
            ('', (), simple), ('simple', (), simple), ('detailed', (), detailed),
            ('detailed', ('--view', 'simple'), simple),
            ('simple', ('--view', 'detailed'), detailed),
            ('full', ('--view', 'detailed'), detailed)):
        r = run_view(env, 'diff', *args, *files)
        assert (r.returncode, r.stdout, r.stderr) == (0, want.stdout, ''), (env, args, r)

    # a value that is none of the two is named and simple is used, where there are views
    r = run_view('full', 'diff', *files)
    assert (r.returncode, r.stdout) == (0, simple.stdout), r
    assert r.stderr == \
        "transport_viz: TRANSPORT_VIZ_VIEW='full' is not simple or detailed; using simple\n"
    for args in (('diff', '--json', *files), ('diff', '-v', *files), ('doctor', SHM_SPLIT)):
        assert run_view('full', *args).stderr == '', args

    # an option that only the detailed view follows means the detailed view
    for flag in ('-v', '--explain', '--locators', '--advise', '--group', '--group-all'):
        want = run_view(None, 'diff', '--view', 'detailed', flag, *files).stdout
        assert run_view('simple', 'diff', flag, *files).stdout == want, flag
        assert 'TYPE' in want.splitlines()[0]
        r = run_view(None, 'diff', '--view', 'simple', flag, *files)
        assert (r.returncode, r.stdout) == (2, ''), r
        assert r.stderr == \
            '--view simple cannot show -v, --explain, --locators, --advise or --group\n'
        # the JSON has no views: nothing to contradict
        assert run_view(None, 'diff', '--json', '--view', 'simple', flag, *files).stdout == \
            run_view(None, 'diff', '--json', *files).stdout

    for bad in (('--view', 'full'), ('--view',)):
        r = run_view(None, *bad)
        assert r.returncode == 2 and r.stdout == '', r
    assert run_view(None, '--view', 'full').stderr == '--view expects simple or detailed\n'


def test_whatif_has_the_views_too():   # #299
    args = ('whatif', '--set', UDPV4, SAMPLE)
    simple = run_view(None, *args)
    assert simple.returncode == 1, simple
    assert 'VERDICT' in simple.stdout and 'REASON' not in simple.stdout
    detailed = run_view(None, *args, '--view', 'detailed')
    assert detailed.returncode == 1, detailed
    assert 'REASON' in detailed.stdout and 'VERDICT' not in detailed.stdout
    assert run_view('detailed', *args).stdout == detailed.stdout


def test_an_action_is_ok_without_its_services():   # #299
    # without --all only its feedback and status are shown, and both go to the client
    services = str(SAMPLES / 'services.json')
    for args in ((), ('--all',)):
        out = run_view(None, 'diff', *args, services, services).stdout
        rows = [line for line in out.splitlines() if 'ACTION /fibonacci ' in line]
        assert any('  ok: shared memory' in row for row in rows), out
        assert 'no way' not in out, out


def test_the_services_of_a_node_fold_unless_asked():   # #286
    sample = str(SAMPLES / 'sample_all.json')
    for view in ('simple', 'detailed'):
        folded = run_view(None, 'diff', '--all', '--view', view, sample, sample)
        assert folded.returncode == 0 and folded.stderr == '', folded
        rows = [line for line in folded.stdout.splitlines() if 'SERVICE ' in line]
        assert len(rows) == 5, folded.stdout
        assert all('/*  - -> /' in row for row in rows), rows
        assert all('[7 parameter / type description services]' in row for row in rows), rows
        unfolded = run_view(None, 'diff', '--all', '--no-fold', '--view', view, sample, sample)
        assert unfolded.returncode == 0, unfolded
        assert len(unfolded.stdout.splitlines()) == len(folded.stdout.splitlines()) + 30
        assert '/*' not in unfolded.stdout
        assert 'SERVICE /listener/get_parameters ' in unfolded.stdout
    verbose = run_view(None, 'diff', '--all', '-v', sample, sample).stdout
    assert '/*' not in verbose and 'SERVICE /listener/get_parameters ' in verbose
    # whatif renders the same way
    whatif = run_view(None, 'whatif', '--all', '--set', 'datasharing=off', sample).stdout
    assert 'SERVICE /listener/*  - -> /listener' in whatif, whatif
    # the documents and the CSV are not folded
    for args in (('diff', '--json'), ('whatif', '--json', '--set', 'datasharing=off')):
        both = [run(*args, '--all', *extra, sample, *(() if args[0] == 'whatif' else (sample,)))
                for extra in ((), ('--no-fold',))]
        assert both[0].stdout == both[1].stdout and '/listener/get_parameters' in both[0].stdout


def test_a_code_of_one_half_keeps_that_half_of_a_folded_service():   # #366
    # Pinned, not wanted for itself: a filter is per DDS topic and a service is two of them.
    # docs/cli.md, "A service is two topics for a filter".
    sample = str(SAMPLES / 'services.json')

    def folded(*args):
        r = run('diff', '--all', sample, sample, *args)
        assert r.returncode == 0 and r.stderr == '', r
        rows = [line.strip().split('  ')[0] for line in r.stdout.splitlines()
                if '/*  - -> /' in line]
        note = [line for line in r.stdout.splitlines() if line.startswith('filter:')]
        return rows, note

    def talker(*args):
        r = run('diff', '--json', '--all', sample, sample, *args)
        assert r.returncode == 0, r
        return [t['topic'] for t in json.loads(r.stdout)['topics']
                if t['topic'] == '/talker/get_parameters']

    everything, note = folded()
    assert len(everything) == 6 and note == [], everything
    assert 'SERVICE /talker/*' in everything, everything
    assert len(talker()) == 2
    for code, left in (('no-matching-reader', 43), ('no-matching-writer', 42)):
        rows, note = folded('--code', code)
        assert rows == everything, (code, rows)
        assert note == [
            f'filter: --code {code}: 0 of 32 pairs, {left} of 85 topics without pairs'], note
        assert len(talker('--code', code)) == 1
    rows, note = folded('--code', 'no-matching-reader,no-matching-writer')
    assert rows == everything and note == [
        'filter: --code no-matching-reader,no-matching-writer: 0 of 32 pairs, '
        '85 of 85 topics without pairs'], note
    assert len(talker('--code', 'no-matching-reader,no-matching-writer')) == 2


def test_the_notes_of_the_simple_view_count_the_rows_top_hides():   # #366
    note = 'note: 5 pairs: no packets seen while observing (no-traffic-observed)\n'
    assert note in run('diff', SAMPLE, SAMPLE).stdout
    for top in ('3', '1', '0'):
        r = run('diff', SAMPLE, SAMPLE, '--top', top)
        assert r.returncode == 0 and 'raise --top' in r.stdout, (top, r)
        assert note in r.stdout, (top, r.stdout)
    # the pairs a filter hides are not there to count
    r = run('diff', SAMPLE, SAMPLE, '--top', '1', '--transport', 'DATA_SHARING')
    assert r.returncode == 0 and 'note:' not in r.stdout, r


def test_all_lists_the_kinds_under_headings():   # #286
    sample = str(SAMPLES / 'sample_all.json')
    for view in ('simple', 'detailed'):
        for fold in ((), ('--no-fold',)):
            done = run_view(None, 'diff', '--all', *fold, '--view', view, sample, sample)
            assert done.returncode == 0 and done.stderr == '', done
            lines = done.stdout.splitlines()
            # topics: under the column header, services: after a blank line
            assert lines[1] == 'topics:', done.stdout
            at = lines.index('services:')
            assert lines[at - 1] == '', done.stdout
            names = [line[3:] for line in lines[:lines.index('changes: none')]]
            rows = [name for name in names if name.startswith(('/', 'SERVICE '))]
            topics = ['/bounded', '/chatter', '/parameter_events', '/rosout']
            assert [row.split()[0] for row in rows[:4]] == topics, done.stdout
            assert all(row.startswith('SERVICE /') for row in rows[4:]), done.stdout
            assert len(rows) == (39 if fold else 9), done.stdout
            assert [i for i, name in enumerate(names) if name.startswith('SERVICE ')][0] > at
            assert 'actions:' not in lines and 'non-ROS topics:' not in lines, done.stdout
        # the topics alone have no heading: without --all, or what a filter leaves
        for args in ((), ('--all', '--topic', '^/chatter$')):
            out = run_view(None, 'diff', *args, '--view', view, sample, sample).stdout
            assert 'topics:' not in out and '/chatter' in out, out
    # a topic that is not of ROS comes last, and the one that is gone after it
    out = run_view(None, 'diff', '--all', BEFORE, AFTER).stdout
    lines = out.splitlines()
    order = [lines.index(x) for x in ('topics:', 'non-ROS topics:', 'removed:')]
    assert order == sorted(order), out
    assert lines[order[1] + 1].startswith('   raw_topic '), out
    assert lines[order[2] + 1].startswith('-  /old_topic '), out
    assert 'topics:' not in run_view(None, 'diff', BEFORE, AFTER).stdout
    # whatif renders the same way, the documents and the CSV have no heading
    whatif = run_view(None, 'whatif', '--all', '--set', 'datasharing=off', sample).stdout
    assert '\ntopics:\n' in whatif and '\n\nservices:\n' in whatif, whatif
    for fmt in ('--json', '--csv'):
        out = run('diff', fmt, '--all', sample, sample).stdout
        assert 'topics:' not in out and 'services:' not in out


def test_the_simple_view_fits_80_columns_and_the_terminal():   # #299
    # --no-summary: the line a terminal gets on top (#285) is not fitted, and not in a pipe
    for path in (SAMPLE, SHM_SPLIT, AFTER):
        piped = run_view(None, 'diff', path, path).stdout
        # the rows (the mark column, two spaces and the topic) are not wrapped
        rest = [line for line in piped.splitlines() if not re.match(r'.  \S', line)]
        assert '  ! ' in '\n'.join(rest), piped
        assert all(len(line) <= 80 for line in rest), piped
        for cols in (60, 80, 100):
            shown = run_on_terminal(
                cols, 'diff', '--no-summary', '--color', 'never', path, path)
            assert '  ! ' in shown and 'fix: ' in shown, shown
            # at 60 and 80 the rows do not fit even with the shortest TOPIC
            assert all(len(x) <= cols for x in shown.splitlines()
                       if not x.startswith(('details:', 'changes:', '?:')) and
                       (cols == 100 or not re.match(r'.  \S', x))), shown
        # --wide: no wrapping, and one line for each problem and each fix
        wide = run_on_terminal(
            60, 'diff', '--no-summary', '--wide', '--color', 'never', path, path)
        assert wide == run_view(None, 'diff', '--wide', path, path).stdout
        assert ' '.join(wide.split()) == ' '.join(piped.split())


def test_warnings_come_first_without_a_terminal_too():   # #281
    r = run('diff', '-v', SHM_SPLIT, SHM_SPLIT)
    assert r.returncode == 0, r
    rows = [line for line in r.stdout.splitlines() if '!shm-ipc-namespace-split' in line]
    assert len(rows) == 5, r.stdout      # two topics and three of their pairs
    for row in rows:
        assert '  !shm-ipc-namespace-split,same-host-guid,' in row, row
    # nothing is shortened, whatever the options or the environment say
    for flags in (['--wide'], ['--color', 'never']):
        assert run('diff', '-v', *flags, SHM_SPLIT, SHM_SPLIT).stdout == r.stdout
    narrow = subprocess.run([BINARY, 'diff', '-v', SHM_SPLIT, SHM_SPLIT], capture_output=True,
                            text=True, timeout=30, env=dict(os.environ, COLUMNS='80'))
    assert narrow.stdout == r.stdout


def test_rows_fit_the_terminal_unless_wide():   # #281
    piped = run('diff', '--view', 'detailed', SHM_SPLIT, SHM_SPLIT).stdout
    # --no-summary: a terminal has a line on top that a pipe has not (#285)
    args = ('diff', '--view', 'detailed', '--color', 'never', '--no-summary', SHM_SPLIT,
            SHM_SPLIT)
    # on a terminal (#445): the transport and the problems only, one line a row, a more: line
    for cols in (100, 145, 1000):
        shown = run_on_terminal(cols, 'diff', '-v', *args[1:])
        rows = shown.split('\nchanges:')[0].splitlines()
        assert all(len(row) <= cols for row in shown.splitlines()), shown
        assert sum('  !shm-ipc-namespace-split' in row for row in rows) == 5, rows
        assert 'codes:' not in '\n'.join(rows) and ',+' not in '\n'.join(rows), rows
        assert 'more: --wide' in shown and '--explain' in shown, shown
        assert 'more:' not in piped
    # --wide: the rows in full, as in a pipe; --explain: the codes below the pair and the legend
    assert run_on_terminal(145, 'diff', '--wide', *args[1:]) == piped
    assert run_on_terminal(100, 'diff', '--wide', *args[1:]) == piped
    explained = run_on_terminal(100, 'diff', '-v', '--explain', *args[1:])
    lines = explained.split('\nchanges:')[0].splitlines()
    pair = next(i for i, line in enumerate(lines) if '/talker@local -> /listener@local' in line)
    assert lines[pair].endswith('  !shm-ipc-namespace-split'), lines
    assert lines[pair + 1].lstrip().startswith('codes: same-host-guid,'), lines
    assert 'Reason codes:' in explained and 'more:' not in explained, explained
    assert run_on_terminal(100, 'diff', '-v', '--wide', *args[1:]) == \
        run('diff', '-v', SHM_SPLIT, SHM_SPLIT).stdout


def test_summary_line_on_a_terminal_or_when_asked():   # #285
    args = ('diff', SAMPLE, SAMPLE, '--color', 'never')
    piped = run(*args)
    asked = run(*args, '--summary')
    assert (piped.returncode, asked.returncode) == (0, 0), (piped, asked)
    # what the line counts, from the documents the other commands print
    doc = json.loads(run('diff', SAMPLE, SAMPLE, '--json').stdout)
    pairs = [p for t in doc['topics'] for p in t['pairs']]
    count = {}
    for p in pairs:
        count[p['transport']] = count.get(p['transport'], 0) + 1
    assert set(count) == {'SHM', 'UDPv4', 'DATA_SHARING'}, count
    transports = ', '.join(f'{t} {n}' for t, n in sorted(count.items(), key=lambda x: -x[1]))
    problems = json.loads(run('doctor', SAMPLE, '--json').stdout)['problems']
    errors = sum(p['severity'] == 'error' for p in problems)
    warnings = sum(p['severity'] == 'warning' for p in problems)
    assert (errors, warnings) == (0, 3), problems
    ends = [e for t in doc['topics'] for e in t['writers'] + t['readers']]
    assert all(e['node'] for e in ends)
    hosts, nodes = ({e[key] for e in ends} for key in ('host', 'node'))
    summary = (f'{len(doc["topics"])} topics, {len(pairs)} pairs: {transports} | '
               f'{errors} errors, {warnings} warnings | {len(hosts)} host, {len(nodes)} nodes')
    assert summary == SUMMARY_OF_SAMPLE
    # a pipe has no line more than before; --summary puts it on top, a blank line under it
    assert not piped.stdout.startswith(summary)
    assert asked.stdout == summary + '\n\n' + piped.stdout
    assert run(*args, '--no-summary').stdout == piped.stdout
    # a terminal has it unless --no-summary; of the two options the last one counts
    # (the detailed view with --wide: its rows are those of a pipe)
    detailed = run(*args, '--view', 'detailed').stdout
    on_terminal = run_on_terminal(1000, *args, '--view', 'detailed', '--wide')
    assert on_terminal == summary + '\n\n' + detailed
    assert run_on_terminal(
        1000, *args, '--view', 'detailed', '--wide', '--no-summary') == detailed
    assert run_on_terminal(
        1000, *args, '--view', 'detailed', '--wide', '--no-summary', '--summary') == on_terminal
    # the simple view; 80 columns break the line at the ' | ' that would not fit
    narrow = summary.rsplit(' | ', 1)
    assert len(narrow[0]) <= 80 < len(summary), summary
    assert run_on_terminal(80, *args).startswith('\n'.join(narrow) + '\n\n   TOPIC')
    assert run(*args, '--summary', '--no-summary').stdout == piped.stdout
    # with the colors the bar of the shares, the widest for the most pairs
    colored = run('diff', SAMPLE, SAMPLE, '--color', 'always', '--summary').stdout.splitlines()
    assert re.sub(r'\033\[\d+m', '', colored[0]) == summary, colored[0]
    bar = re.sub(r'\033\[\d+m', '', colored[1])
    assert re.fullmatch(r'SHM █+  UDPv4 █+  DATA_SHARING █', bar), bar
    assert sum(c == '█' for c in bar) == 24 + 14 + 1 and colored[2] == '', colored[:3]
    assert '\033[32mSHM ' in colored[1], colored[1]
    # both views, -v, whatif; and the view filters change what it counts
    for flags in (['--view', 'detailed'], ['-v'], ['--group']):
        r = run(*args, '--summary', *flags)
        assert r.stdout == summary + '\n\n' + run(*args, *flags).stdout, flags
    r = run('whatif', SAMPLE, '--set', 'datasharing=off', '--summary', '--color', 'never')
    # under the lines that say what was predicted, on top of the table
    assert r.returncode == 1, r
    assert '\n\n4 topics, 28 pairs: SHM 18, UDPv4 10 | 0 errors, 3 warnings | 1 host, 5 nodes' \
        '\n\n   TOPIC ' in r.stdout, r.stdout
    r = run(*args, '--summary', '--topic', '^/chatter$')
    assert r.stdout.startswith('1 topic, '), r.stdout
    # a document of all topics: the services are counted only with --all, as DDS topics
    everything = str(SAMPLES / 'sample_all.json')
    first = [run('diff', everything, everything, '--summary', *more).stdout.split(',')[0]
             for more in ([], ['--all'])]
    assert first[0] == '4 topics' and re.fullmatch(r'\d+ topics', first[1]), first
    assert int(first[1].split()[0]) > 4, first
    assert run(*args, '--summary', '--topic', '^/nothing$').stdout == \
        run(*args, '--topic', '^/nothing$').stdout       # no topic, no summary
    # nothing to put it on
    want = run('diff', SAMPLE, SAMPLE, '--json').stdout
    for flag in ('--summary', '--no-summary'):
        assert run('diff', SAMPLE, SAMPLE, '--json', flag).stdout == want, flag
        for command in (['doctor'], ['check', '--expect', PASS], ['advise']):
            r = run(*command, SAMPLE, flag)
            assert r.returncode == 3 and f'{flag} does not apply to {command[0]}' in r.stderr, r
        # live runs, accepted: only the exit code (see the --group test); under a network
        # without nodes they have no topic, so no summary either
        for more in ([], ['--csv'], ['--json'], ['-v']):
            r = run(flag, *more, '--timeout', '0.5', '--quiet', '0')
            assert r.returncode == 0, (flag, more, r)


# --matrix (#285) of web/sample/sample.json: one host, five nodes, a process each
MATRIX_HOST_OF_SAMPLE = """\
from \\ to     6dfc8fe8f981
6dfc8fe8f981  SHM 17, UDPv4 10!, DATA_SHARING 1
"""
MATRIX_NODE_OF_SAMPLE = """\
from \\ to      /bounded_sub           /listener  /listener_udp  /bounded_pub  /talker
/talker        SHM 1                  SHM 2      UDPv4 2!       SHM 1         SHM 1
/bounded_pub   SHM 1, DATA_SHARING 1  SHM 1      UDPv4 1!       SHM 1         SHM 1
/bounded_sub   SHM 1                  SHM 1      UDPv4 1!       SHM 1         SHM 1
/listener      SHM 1                  SHM 1      UDPv4 1!       SHM 1         SHM 1
/listener_udp  UDPv4 1!               UDPv4 1!   UDPv4 1!       UDPv4 1!      UDPv4 1!
"""


def matrix_of(*args, status=0):
    r = run(*args, '--color', 'never')
    assert r.returncode == status and r.stderr == '', r
    return r.stdout


def test_matrix_counts_the_pairs_between_hosts_nodes_or_processes():   # #285
    changes = '\nchanges: none\n'
    assert matrix_of('diff', SAMPLE, SAMPLE, '--matrix', 'host') == \
        MATRIX_HOST_OF_SAMPLE + changes
    assert matrix_of('diff', SAMPLE, SAMPLE, '--matrix', 'node') == \
        MATRIX_NODE_OF_SAMPLE + changes
    # a process is host(pid) where the document has the pids: a node each in the sample
    process = matrix_of('diff', SAMPLE, SAMPLE, '--matrix', 'process').splitlines()
    assert process[1].split()[:2] == ['6dfc8fe8f981(201)', 'SHM'], process
    assert len(process) == 1 + 5 + 2, process
    # two hosts; one pid on each of them
    easy = str(SAMPLES / 'easy_mode.json')
    assert matrix_of('diff', easy, easy, '--matrix', 'host').splitlines()[:2] == [
        'from \\ to     4cf78910653d', '09bea98e19da  TCPv4 1']
    assert matrix_of('diff', easy, easy, '--matrix', 'process').splitlines()[1] == \
        '09bea98e19da(26)  TCPv4 1'
    # without the pids: the process part of the GUID prefix
    services = str(SAMPLES / 'services.json')
    head = matrix_of('diff', services, services, '--matrix', 'process').splitlines()[0]
    assert re.fullmatch(r'from \\ to( +local\([0-9a-f]{2}\.00\.[0-9a-f.]{5}\))+', head), head
    # every pair is in a cell: as many as the summary line counts
    summary = matrix_of('diff', SAMPLE, SAMPLE, '--matrix', 'host', '--summary')
    assert summary == SUMMARY_OF_SAMPLE + '\n\n' + MATRIX_HOST_OF_SAMPLE + changes
    # the after document of diff, the prediction of whatif
    after = matrix_of('diff', BEFORE, AFTER, '--matrix', 'node', status=1)
    assert after.endswith('\nchanges: +2 pairs  -2 pairs  ~1 changed\n'), after
    r = run('whatif', SAMPLE, '--set', 'datasharing=off', '--matrix', 'host', '--color', 'never')
    assert r.returncode == 1 and r.stdout.endswith(
        '\n\nfrom \\ to     6dfc8fe8f981\n6dfc8fe8f981  SHM 18, UDPv4 10!\n\n'
        'changes: ~1 changed\n'), r
    # the colors of the table: '!' red for an error, yellow for a warning
    colored = run('diff', SAMPLE, SAMPLE, '--matrix', 'host', '--color', 'always').stdout
    assert '10\033[33m!\033[0m' in colored, colored
    assert re.sub(r'\033\[\d+m', '', colored) == MATRIX_HOST_OF_SAMPLE + changes


def test_matrix_of_the_pairs_the_filters_leave():   # #285
    problems = matrix_of('diff', SAMPLE, SAMPLE, '--matrix', 'node', '--problems')
    lines = problems.splitlines()
    assert lines[0].split()[3] == '/listener_udp', lines
    assert lines[-1] == 'filter: --problems: 10 of 28 pairs, 0 of 1 topic without pairs', lines
    assert 'SHM' not in problems
    chatter = matrix_of('diff', SAMPLE, SAMPLE, '--matrix', 'node', '--topic', '^/chatter$')
    assert chatter.splitlines()[:2] == [
        'from \\ to  /listener  /listener_udp', '/talker    SHM 1      UDPv4 1!'], chatter
    nothing = matrix_of('diff', SAMPLE, SAMPLE, '--matrix', 'node', '--topic', '^/nothing$')
    assert not nothing.startswith('from'), nothing


def test_matrix_on_a_terminal_folds_the_columns_that_do_not_fit():   # #285
    args = ('diff', SAMPLE, SAMPLE, '--color', 'never', '--no-summary')
    wide = run_on_terminal(200, *args, '--matrix', 'node')
    assert wide == MATRIX_NODE_OF_SAMPLE + '\nchanges: none\n', wide
    narrow = run_on_terminal(60, *args, '--matrix', 'node').splitlines()
    assert len(narrow) == 1 + 5 + 3, narrow       # the rows stay
    assert all(len(line) <= 60 for line in narrow[:6]), narrow
    assert re.search(r' \+[2-4] more$', narrow[0]), narrow
    assert narrow[-1] == '+N more: the nodes with the fewest pairs (--matrix-all shows them all)'
    # --matrix-all, also before --matrix, and --wide keep every column; hosts are not folded
    for more in (['--matrix-all', 'node'], ['--matrix-all', 'process', '--matrix', 'node'],
                 ['--matrix', 'node', '--wide']):
        assert run_on_terminal(60, *args, *more) == wide, more
    assert run_on_terminal(30, *args, '--matrix', 'host') == \
        MATRIX_HOST_OF_SAMPLE + '\nchanges: none\n'


def test_matrix_usage():   # #285
    for flag in ('--matrix', '--matrix-all'):
        r = run('diff', SAMPLE, SAMPLE, flag, 'topic')
        assert r.returncode == 2 and f'{flag} expects host, node or process' in r.stderr, r
        for other in (['--sort', 'name'], ['--top', '3'], ['--view', 'simple'], ['-v'],
                      ['--verbose'], ['--explain'], ['--locators'], ['--advise'], ['--group'],
                      ['--group-all']):
            r = run('diff', SAMPLE, SAMPLE, flag, 'node', *other)
            assert r.returncode == 2, (flag, other, r)
            assert f'{other[0]} does not apply to --matrix' in r.stderr, (flag, other, r)
        for command in (['doctor'], ['check', '--expect', PASS], ['advise']):
            r = run(*command, SAMPLE, flag, 'host')
            assert r.returncode == 3 and f'{flag} does not apply to {command[0]}' in r.stderr, r
        # $TRANSPORT_VIZ_VIEW is not an option: the matrix leaves it
        for view in ('simple', 'detailed'):
            r = run_view(view, 'diff', SAMPLE, SAMPLE, flag, 'host', '--color', 'never')
            assert r.stdout == MATRIX_HOST_OF_SAMPLE + '\nchanges: none\n', r
        # what has no table ignores it
        # (diff has no --csv: it refuses it as without --matrix)
        for out, status in (('--json', 0), ('--csv', 2)):
            r = run('diff', SAMPLE, SAMPLE, out, flag, 'node')
            plain = run('diff', SAMPLE, SAMPLE, out)
            assert (r.returncode, r.stdout, r.stderr) == \
                (plain.returncode, plain.stdout, plain.stderr), out
            assert r.returncode == status, (out, r)
        # ... and takes what it takes without it
        r = run('diff', SAMPLE, SAMPLE, '--json', flag, 'node', '--sort', 'hz', '--top', '1')
        assert r.returncode == 0, r
        assert r.stdout == run(
            'diff', SAMPLE, SAMPLE, '--json', '--sort', 'hz', '--top', '1').stdout
        r = run(flag, 'host', '--timeout', '0.5', '--quiet', '0')
        assert r.returncode == 0, r
    help_text = run('--help').stdout
    assert '  --matrix <axis>' in help_text and '  --matrix-all <axis>' in help_text


def test_wide_is_ignored_where_there_is_no_table():
    assert run('--wide', '--list-codes').stdout == run('--list-codes').stdout
    assert run('diff', '--wide', '--json', BEFORE, AFTER).stdout == \
        run('diff', '--json', BEFORE, AFTER).stdout
    for flags in (['--wide'], ['--wide', '--csv'], ['--wide', '--json']):
        r = run(*flags, '--timeout', '0.5', '--quiet', '0')
        assert r.returncode == 0, (flags, r)


def test_diff_errors_exit_2(tmp_path):
    r = run('diff', BEFORE)
    assert r.returncode == 2 and 'diff needs two documents' in r.stderr, r
    r = run('diff', BEFORE, str(tmp_path / 'missing.json'))
    assert r.returncode == 2 and 'cannot read' in r.stderr, r
    bad = tmp_path / 'bad.json'
    bad.write_text('not json at all')
    r = run('diff', BEFORE, str(bad))
    assert r.returncode == 2 and 'not valid JSON' in r.stderr, r
    bad.write_text('{"schema_version": 2}')
    r = run('diff', BEFORE, str(bad))
    assert r.returncode == 2 and 'schema_version 2 is not supported' in r.stderr, r
    for flag in (['--domain', '1'], ['--timeout', '1'], ['--watch'], ['--interval', '1'],
                 ['--csv']):
        r = run('diff', *flag, BEFORE, AFTER)
        assert r.returncode == 2 and 'does not apply to diff' in r.stderr, (flag, r)
    r = run('--key', 'guid')
    assert r.returncode == 2 and "applies to 'transport_viz diff' only" in r.stderr, r
    r = run('diff', '--key', 'name', BEFORE, AFTER)
    assert r.returncode == 2 and '--key expects node or guid' in r.stderr, r
    r = run('bogus')
    assert r.returncode == 2 and 'unknown command: bogus' in r.stderr, r
    # a domain mismatch is a warning, not an error
    other = tmp_path / 'other_domain.json'
    doc = json.load(open(BEFORE))
    doc['domain'] = 7
    other.write_text(json.dumps(doc))
    r = run('diff', BEFORE, str(other))
    assert r.returncode == 0, r
    assert 'different domains (0 and 7)' in r.stderr, r.stderr


UDPV4 = 'builtin_transports=UDPv4'


def test_whatif_marks_the_pairs_that_move_and_exits_1():   # #250
    r = run('whatif', SAMPLE, '--set', UDPV4 + '@node=^/listener$', '-v', '--explain')
    assert r.returncode == 1, r
    assert r.stderr == '', r.stderr
    lines = r.stdout.splitlines()
    assert lines[0] == (f'what-if on {SAMPLE} (observed 2026-09-22T04:01:17Z, domain 0): '
                        'predicted, not observed')
    assert lines[1] == f'  {UDPV4}@node=^/listener$: 4 endpoints of 1 participant'
    assert lines[2] == 'measurements of the document are left out'
    moved = [ln for ln in lines if ln.startswith('~') and '/talker@' in ln and 'UDPv4?' in ln
             and '-> /listener@' in ln]
    assert len(moved) >= 1 and all('whatif-setting' in ln for ln in moved), r.stdout
    # the pair the setting does not touch is as without it
    other = [ln for ln in lines if '/talker@' in ln and '-> /listener_udp@' in ln]
    assert other and not any(ln.startswith('~') or 'whatif-setting' in ln for ln in other), other
    assert '\nchanges: ~' in r.stdout
    assert '\n  whatif-setting\n' in r.stdout


def test_whatif_without_an_effect_exits_0():
    r = run('whatif', SAMPLE, '--set', 'reliability=RELIABLE')
    assert r.returncode == 0, r
    assert 'whatif-setting' not in r.stdout, r.stdout
    assert '\nchanges: ' in r.stdout, r.stdout
    # a setting out of sight of the view filters is applied, and moves nothing that is shown
    r = run('whatif', SAMPLE, '--set', UDPV4, '--topic', '^/bounded$')
    assert r.returncode == 0, r
    assert '/chatter' not in r.stdout, r.stdout


def test_whatif_settings_apply_in_order():
    both = ['--set', 'reliability=BEST_EFFORT@topic=^/chatter$@role=writer', '--set',
            'reliability=RELIABLE@topic=^/chatter$']
    assert run('whatif', SAMPLE, *both[:2]).returncode == 1
    assert run('whatif', SAMPLE, *both).returncode == 0
    r = run('whatif', SAMPLE, *both[2:], *both[:2])
    assert r.returncode == 1 and 'qos-incompatible-reliability' in r.stdout, r


def test_whatif_changes_only_drops_the_other_topics():
    args = ['whatif', SAMPLE, '--set', UDPV4, '--changes-only']
    r = run(*args)
    assert r.returncode == 1 and '/chatter ' in r.stdout and '/bounded ' not in r.stdout, r
    r = run(*args, '--json')
    assert r.returncode == 1, r
    assert {t['topic'] for t in json.loads(r.stdout)['topics']} == {
        '/chatter', '/parameter_events'}


def test_whatif_json_is_a_document_for_the_other_commands(tmp_path):
    r = run('whatif', SAMPLE, '--set', UDPV4, '--json')
    assert r.returncode == 1, r
    assert r.stderr.startswith('what-if on '), r.stderr
    doc = json.loads(r.stdout)
    VALIDATOR(load(SCHEMA)).validate(doc)
    assert not undeclared_keys(doc, load(SCHEMA), load(SCHEMA), '')
    assert doc['schema_version'] == 1 and doc['stats']['enabled'] is False
    assert doc['changes']['key'] == 'guid'
    assert doc['changes']['before'] == {
        'observed_at': load(pathlib.Path(SAMPLE))['observed_at'], 'domain': 0}
    assert not doc['changes']['added_pairs'] and not doc['changes']['removed_pairs']
    moved = {(c['writer_guid'], c['reader_guid']) for c in doc['changes']['changed_pairs']}
    assert moved
    for topic in doc['topics']:
        for p in topic['pairs']:
            hit = (p['writer_guid'], p['reader_guid']) in moved
            assert ('whatif-setting' in p['reasons']) == hit, p
            assert not hit or (p['transport'], p['confidence']) == ('UDPv4', 'likely'), p
            assert p['measured']['available'] is False, p
    assert 'whatif-setting' in doc['reason_code_descriptions']

    text = r.stdout
    for args, want in ((['doctor', '-'], (0, 1, 2)), (['advise', '-'], (0,)),
                       (['whatif', '-', '--set', 'reliability=RELIABLE'], (0,)),
                       (['diff', SAMPLE, '-'], (1,))):
        r = subprocess.run([BINARY, *args], input=text, capture_output=True, text=True,
                           timeout=30)
        assert r.returncode in want, (args, r)
    policy = tmp_path / 'policy.json'
    policy.write_text(json.dumps({'expect_version': 1, 'rules': [
        {'topic': '^/chatter$', 'transport': ['UDPv4']}]}))
    r = subprocess.run([BINARY, 'check', '--expect', str(policy), '-'], input=text,
                       capture_output=True, text=True, timeout=30)
    assert r.returncode == 0, r
    r = run('check', '--expect', str(policy), SAMPLE)
    assert r.returncode == 1, r


def test_whatif_reads_stdin_and_json_lines():
    doc = load(pathlib.Path(SAMPLE))
    lines = json.dumps(load(pathlib.Path(AFTER))) + '\n' + json.dumps(doc) + '\n'
    r = subprocess.run([BINARY, 'whatif', '-', '--set', UDPV4], input=lines,
                       capture_output=True, text=True, timeout=30)
    assert r.returncode == 1, r
    assert '2 documents (JSON Lines), predicting from the last one' in r.stderr, r.stderr
    assert r.stdout.startswith('what-if on stdin (observed ' + doc['observed_at']), r.stdout


def test_observed_at_ns_is_the_observed_at_in_ns():   # #319
    r = run('--json', '--timeout', '0.5', '--quiet', '0')
    assert r.returncode == 0, r
    doc = json.loads(r.stdout)
    ns = doc['observed_at_ns']
    assert isinstance(ns, int) and ns >= 0, doc
    second = time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime(ns // 10 ** 9))
    assert second == doc['observed_at'], (ns, doc['observed_at'])
    assert abs(ns - time.time_ns()) < 60 * 10 ** 9


def test_diff_and_whatif_keep_observed_at_ns(tmp_path):   # #319
    ns_before, ns_after = 1789290000123456789, 1789290300987654321
    before, after = tmp_path / 'before.json', tmp_path / 'after.json'
    before.write_text(json.dumps({**load(pathlib.Path(BEFORE)), 'observed_at_ns': ns_before}))
    after.write_text(json.dumps({**load(pathlib.Path(AFTER)), 'observed_at_ns': ns_after}))
    r = run('diff', '--json', str(before), str(after))
    assert r.returncode == 1, r
    doc = json.loads(r.stdout)
    assert doc['observed_at_ns'] == ns_after     # the after document's, exactly
    assert doc['changes']['before'] == {'observed_at': '2026-09-13T09:00:00Z', 'domain': 0}
    sample = tmp_path / 'sample.json'
    sample.write_text(json.dumps({**load(pathlib.Path(SAMPLE)), 'observed_at_ns': ns_after}))
    r = run('whatif', str(sample), '--set', UDPV4, '--json')
    assert r.returncode == 1, r
    assert json.loads(r.stdout)['observed_at_ns'] == ns_after
    # a document of before #319 gives none
    r = run('diff', '--json', BEFORE, AFTER)
    assert 'observed_at_ns' not in json.loads(r.stdout)
    after.write_text(json.dumps({**load(pathlib.Path(AFTER)), 'observed_at_ns': -1}))
    r = run('diff', '--json', BEFORE, str(after))
    assert r.returncode == 2 and 'observed_at_ns' in r.stderr, r


def test_whatif_warns_when_this_version_decides_otherwise(tmp_path):
    doc = load(pathlib.Path(SAMPLE))
    pair = next(p for t in doc['topics'] if t['topic'] == '/chatter' for p in t['pairs']
                if p['transport'] == 'SHM')
    pair['transport'] = 'UDPv4'
    path = tmp_path / 'other.json'
    path.write_text(json.dumps(doc))
    r = run('whatif', str(path), '--set', 'reliability=RELIABLE')
    assert r.returncode == 0, r      # the comparison is between two predictions
    assert 'warning: this version predicts 1 pair of' in r.stderr, r.stderr
    assert 'first: /chatter ' in r.stderr and 'stored UDPv4, now SHM' in r.stderr, r.stderr


def test_whatif_errors_exit_2(tmp_path):
    for args, message in (
            ([], 'whatif needs one document'),
            ([SAMPLE, SAMPLE, '--set', UDPV4], 'whatif needs one document'),
            ([SAMPLE], 'whatif needs at least one --set KEY=VALUE'),
            ([SAMPLE, '--set'], '--set requires a value'),
            ([SAMPLE, '--set', 'x'], '--set x: expected KEY=VALUE[@topic=REGEX]'),
            ([SAMPLE, '--set', 'foo=1'], '--set foo=1: unknown key (reliability, durability, '
                                         'datasharing, builtin_transports)'),
            ([SAMPLE, '--set', 'durability=FOO'], '--set durability=FOO: expected VOLATILE, '),
            ([SAMPLE, '--set', 'ipc=shared'], '--set ipc=shared: not simulated: '),
            ([SAMPLE, '--set', 'datasharing=on'], '--set datasharing=on: not simulated: '),
            ([SAMPLE, '--set', 'builtin_transports=SHM'], 'not simulated: '),
            ([SAMPLE, '--set', 'datasharing=off@topic=['], "invalid regex '['"),
            ([SAMPLE, '--set', UDPV4 + '@topic=x'], 'a transport is set per participant'),
            ([SAMPLE, '--set', 'datasharing=off@node=^/nobody$'], 'selects no endpoint'),
            ([str(SAMPLES / 'easy_mode.json'), '--set', UDPV4], 'cannot tell what it would'),
            ([str(tmp_path / 'missing.json'), '--set', UDPV4], 'cannot read'),
            ([SAMPLE, '--set', UDPV4, '--stats'], '--stats does not apply to whatif'),
            ([SAMPLE, '--set', UDPV4, '--key', 'guid'], "applies to 'transport_viz diff' only")):
        r = run('whatif', *args)
        assert r.returncode == 2 and message in r.stderr, (args, r)
        assert 'what-if on' not in r.stdout, (args, r)
    for flag in (['--domain', '1'], ['--timeout', '1'], ['--quiet', '1'], ['--watch'],
                 ['--interval', '1'], ['--csv']):
        r = run('whatif', SAMPLE, '--set', UDPV4, *flag)
        assert r.returncode == 2 and 'does not apply to whatif' in r.stderr, (flag, r)
    # --set belongs to whatif
    for args, status in (([], 2), (['diff', BEFORE, AFTER], 2), (['doctor', SAMPLE], 3),
                         (['check', '--expect', PASS, SAMPLE], 3), (['advise', SAMPLE], 3)):
        r = run(*args, '--set', UDPV4)
        assert r.returncode == status, (args, r)
        assert "--set applies to 'transport_viz whatif' only" in r.stderr, (args, r)


def test_doctor_usage_errors_exit_3():
    for flag in (['--watch'], ['--interval', '1'], ['--csv'], ['--wide'], ['--view', 'simple'],
                 ['-v'], ['--verbose'], ['--no-fold'], ['--problems'],
                 ['--transport', 'SHM'], ['--code', 'same-host-guid'], ['--code', 'bogus'],
                 ['--explain'], ['--locators'], ['--advise'], ['--group'], ['--group-all'],
                 ['--list-codes']):
        r = run('doctor', *flag)
        assert r.returncode == 3 and 'does not apply to doctor' in r.stderr, (flag, r)
    for value in ('-1', 'x', '1.5', ''):
        r = run('doctor', '--top', value)
        assert r.returncode == 3 and '--top expects a non-negative integer' in r.stderr, (value, r)
    r = run('doctor', '--top')
    assert r.returncode == 3 and '--top requires a value' in r.stderr, r
    r = run('doctor', '--bogus')
    assert r.returncode == 3 and 'unknown option: --bogus' in r.stderr, r
    r = run('doctor', '--json', '--csv')
    assert r.returncode == 3, r
    # --top of doctor is of its codes; the rows of a table are sorted, a report is not (#283)
    r = run('doctor', '--sort', 'name', '--top', '3')
    assert r.returncode == 3 and '--sort does not apply to doctor' in r.stderr, r
    # with a document nothing is observed (#256)
    r = run('doctor', SAMPLE, SAMPLE)
    assert r.returncode == 3 and 'doctor takes at most one document' in r.stderr, r
    for flag in (['--domain', '1'], ['--timeout', '1'], ['--quiet', '1'], ['--stats']):
        r = run('doctor', *flag, SAMPLE)
        assert r.returncode == 3, (flag, r)
        assert 'does not apply to doctor on a document' in r.stderr, (flag, r)
    r = run('doctor', '--topic', '(', SAMPLE)
    assert r.returncode == 3 and 'invalid regex' in r.stderr, r
    for domain in ('233', '-1', 'x'):
        r = run('doctor', '--domain', domain)
        assert r.returncode == 3 and '--domain expects' in r.stderr, (domain, r)


def test_doctor_on_a_document_exits_by_its_worst_problem(tmp_path):
    for document, status, worst in ((str(SAMPLES / 'easy_mode.json'), 0, 'info'),
                                    (SAMPLE, 1, 'warning'), (SHM_SPLIT, 2, 'error')):
        r = run('doctor', '--json', document)
        assert r.returncode == status, (document, r)
        report = json.loads(r.stdout)
        assert report['doctor_version'] == 1 and report['worst'] == worst, (document, report)
        assert run('doctor', document).returncode == status, document
    # stats is whether the document was observed with them
    assert json.loads(run('doctor', '--json', SAMPLE).stdout)['stats'] is True
    assert report['stats'] is False
    # the view filters and --top apply as to what is observed
    r = run('doctor', '--topic', '^/nothing$', '--json', SHM_SPLIT)
    assert json.loads(r.stdout)['pairs'] == 0, r
    r = run('doctor', '--top', '0', SHM_SPLIT)
    assert r.returncode == 2 and 'fix:' not in r.stdout, r
    with open(SHM_SPLIT) as f:
        text = f.read()
    r = subprocess.run([BINARY, 'doctor', '--color', 'always', '-'], input=text,
                       capture_output=True, text=True, timeout=30)
    assert r.returncode == 2 and 'shm-ipc-namespace-split' in r.stdout, r
    assert '\033[31m' in r.stdout, r.stdout
    # a document that cannot be read is no verdict
    for document in (tmp_path / 'missing.json', tmp_path / 'bad.json'):
        (tmp_path / 'bad.json').write_text('{"schema_version": 1')
        r = run('doctor', str(document))
        assert r.returncode == 3 and r.stdout == '', r
        assert 'transport_viz doctor: ' in r.stderr, r


def test_doctor_on_a_document_warns_about_incomplete_discovery(tmp_path):
    with open(SAMPLE) as f:
        doc = json.load(f)
    assert run('doctor', SAMPLE).stderr == ''
    doc['discovery']['complete'] = False
    saved = tmp_path / 'saved.json'
    saved.write_text(json.dumps(doc))
    r = run('doctor', str(saved))
    assert r.returncode == 1, r     # the verdict is that of what was seen
    assert 'warning: discovery was still in progress' in r.stderr, r
    assert 'pairs may be missing from the report' in r.stderr, r


def test_doctor_that_cannot_write_its_output_exits_3():
    for args in ([SAMPLE], ['--json', SAMPLE], ['--timeout', '0.5', '--quiet', '0']):
        with open('/dev/full', 'w') as full:
            r = subprocess.run([BINARY, 'doctor', *args], stdout=full, stderr=subprocess.PIPE,
                               text=True, timeout=30)
        assert r.returncode == 3 and 'cannot write the output' in r.stderr, (args, r)


@pytest.mark.parametrize('signum', [signal.SIGINT, signal.SIGTERM])
def test_doctor_interrupted_is_no_verdict(signum):
    proc = subprocess.Popen([BINARY, 'doctor', '--timeout', '20', '--quiet', '0'],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    # once its handlers are in place, as for check below
    deadline = time.monotonic() + 15
    caught = 0
    while not caught >> (signum - 1) & 1 and time.monotonic() < deadline:
        time.sleep(0.1)
        status = pathlib.Path(f'/proc/{proc.pid}/status').read_text()
        caught = int(status.split('SigCgt:')[1].split()[0], 16)
    time.sleep(1)
    proc.send_signal(signum)
    out, err = proc.communicate(timeout=30)
    assert proc.returncode == 3 and out == '', (proc.returncode, out, err)
    assert 'interrupted' in err, err


def test_doctor_and_advise_name_who_lost_datagrams():
    document = POLICIES.parent / 'host_overflow.json'
    host = load(document)['host']
    o = host['overflows'][0]
    line = (f"{', '.join(o['nodes'])} lost at least {o['drops']} datagram(s) on {o['kind']} "
            f"port {o['port']} (over {host['window_s']:.1f} s)\n")
    r = run('doctor', str(document))
    assert r.returncode == 1 and ' ' * 9 + line in r.stdout, r
    report = json.loads(run('doctor', '--json', str(document)).stdout)
    problem = {p['code']: p for p in report['problems']}['udp-receive-buffer-overflow']
    assert problem['overflows'] == host['overflows']
    assert problem['window_s'] == host['window_s']
    assert all('overflows' not in p for p in report['problems'] if p is not problem), report
    # advise has the sysctl of the document to go by: the line is beside its command
    r = run('advise', str(document))
    assert r.returncode == 0 and '    lost:   ' + line in r.stdout, r
    doc = advise_json(str(document))
    assert all(p['code'] != 'udp-receive-buffer-overflow' for p in doc['prose']), doc
    action, = [a for a in doc['actions'] if 'udp-receive-buffer-overflow' in a['codes']]
    assert action['kind'] == 'command'
    assert action['content'] == f"sysctl -w net.core.rmem_max={2 * host['sysctl']['rmem_max']}\n"
    assert action['scope'] == {'topics': [], 'nodes': o['nodes'], 'side': None}
    assert action['overflows'] == host['overflows']
    assert action['window_s'] == host['window_s']
    assert all('overflows' not in a for a in doc['actions'] if a is not action), doc
    # a document without the sysctl keeps the prose, and who lost what with it
    old = load(document)
    del old['host']['sysctl']
    return old, line


def test_advise_keeps_the_overflow_as_prose_without_the_sysctl(tmp_path):
    old, line = test_doctor_and_advise_name_who_lost_datagrams()
    path = tmp_path / 'old.json'
    path.write_text(json.dumps(old))
    r = run('advise', str(path))
    assert r.returncode == 0 and ' ' * 8 + line in r.stdout, r
    doc = advise_json(str(path))
    assert all('udp-receive-buffer-overflow' not in a['codes'] for a in doc['actions']), doc
    prose = {p['code']: p for p in doc['prose']}['udp-receive-buffer-overflow']
    assert prose['overflows'] == old['host']['overflows']
    assert prose['window_s'] == old['host']['window_s']
    assert 'net.core.rmem_max of this host is not known' in prose['withheld']


ADVISE_GOLDEN = POLICIES.parent / 'advise' / 'host'


def test_advise_of_a_saved_document_matches_the_shipped_output():
    """
    The three host findings of #252 from a saved document, as text and as JSON.

    host.json is host_overflow.json with a profile that asks for 8 MiB of each buffer and one
    fragmentation row put into its `host`, and without the codes of its pairs that have an
    artifact of their own.
    """
    document = str(ADVISE_GOLDEN.with_suffix('.json'))
    r = run('advise', '--target', 'jazzy', document)
    assert r.returncode == 0 and r.stderr == '', r
    assert r.stdout == ADVISE_GOLDEN.with_suffix('.txt').read_text()
    doc = advise_json('--target', 'jazzy', document)
    assert doc == load(ADVISE_GOLDEN.with_suffix('.advise.json'))
    assert doc['prose'] == []
    kinds = [(a['kind'], a['codes']) for a in doc['actions']]
    assert kinds == [
        ('xml', ['udp-fragmentation-heavy']), ('env', ['udp-fragmentation-heavy']),
        ('command', ['socket-buffer-too-small', 'udp-receive-buffer-overflow'])]


def test_advise_values_come_from_the_document(tmp_path):
    doc = load(ADVISE_GOLDEN.with_suffix('.json'))
    host = doc['host']
    host['fragmentation'][0]['mtu'] = 9000
    host['profile']['receive_buffer_bytes'] = 6291457
    host['profile']['send_buffer_bytes'] = 0
    host['sysctl']['rmem_max'] = 2621440
    path = tmp_path / 'document.json'
    path.write_text(json.dumps(doc))
    r = run('advise', '--kind', 'command', str(path))
    assert r.returncode == 0, r
    # the request is above twice the maximum (5 MiB); nothing is capped on the send side
    assert [x for x in r.stdout.splitlines() if not x.startswith('#')] == [
        'sysctl -w net.core.rmem_max=6291457'], r
    for target, variable in (
            ('humble', 'FASTRTPS'), ('jazzy', 'FASTRTPS'), ('lyrical', 'FASTDDS')):
        r = run('advise', '--target', target, '--kind', 'xml', str(path))
        assert r.returncode == 0, r
        assert '<value>8972</value>' in r.stdout, r
        assert 'maxMessageSize' not in r.stdout, r
        assert f'Use: {variable}_DEFAULT_PROFILES_FILE=' in r.stdout, r
    # without the row there is nothing to compute a size from: the remedy stays prose
    host['fragmentation'] = None
    path.write_text(json.dumps(doc))
    out = advise_json(str(path))
    assert all(a['kind'] != 'xml' for a in out['actions']), out
    prose = {p['code']: p for p in out['prose']}['udp-fragmentation-heavy']
    assert prose['remedy'] and prose['withheld']


def test_every_sample_has_a_doctor_golden():
    names = [p.name for p in DOCTOR_GOLDENS]
    assert names == sorted(p.name for p in SAMPLES.glob('*.json')), names


@pytest.mark.parametrize('golden', DOCTOR_GOLDENS, ids=lambda p: p.stem)
def test_doctor_json_matches_the_shipped_reports(golden):
    r = run('doctor', '--all', '--json', str(SAMPLES / golden.name))
    report = json.loads(golden.read_text())
    assert r.returncode == {'error': 2, 'warning': 1}.get(report['worst'], 0), r
    assert json.loads(r.stdout) == report


def test_doctor_json_is_a_document_of_its_own():
    # whatever runs on the host decides the verdict; an empty graph is 0 (no codes at all)
    r = run('doctor', '--json', '--timeout', '0.5', '--quiet', '0', '--top', '0')
    assert r.returncode in (0, 1, 2), r
    doc = json.loads(r.stdout)
    assert set(doc) == {'doctor_version', 'worst', 'pairs', 'topics', 'stats', 'problems'}, doc
    assert doc['doctor_version'] == 1 and doc['stats'] is False
    assert doc['worst'] in ('none', 'info', 'warning', 'error')
    assert r.returncode == {'none': 0, 'info': 0, 'warning': 1, 'error': 2}[doc['worst']]
    r = run('doctor', '--timeout', '0.5', '--quiet', '0', '--color', 'never')
    assert r.returncode in (0, 1, 2), r
    assert r.stdout.startswith('transport_viz doctor: '), r.stdout
    assert r.stdout.endswith('measurement not enabled (run with --stats)\n'), r.stdout


def test_check_usage_errors_exit_3(tmp_path):
    for flag in (['--watch'], ['--interval', '1'], ['--csv'], ['--wide'], ['--view', 'simple'],
                 ['-v'], ['--verbose'], ['--no-fold'], ['--problems'],
                 ['--transport', 'SHM'], ['--code', 'same-host-guid'], ['--code', 'bogus'],
                 ['--explain'], ['--locators'], ['--advise'], ['--group'], ['--group-all'],
                 ['--list-codes']):
        r = run('check', '--expect', PASS, *flag, SAMPLE)
        assert r.returncode == 3 and 'does not apply to check' in r.stderr, (flag, r)
    r = run('check', SAMPLE)
    assert r.returncode == 3 and 'check needs a policy' in r.stderr, r
    r = run('check', '--expect')
    assert r.returncode == 3 and '--expect requires a value' in r.stderr, r
    r = run('check', '--expect', PASS, SAMPLE, SAMPLE)
    assert r.returncode == 3 and 'at most one document' in r.stderr, r
    for flag in (['--domain', '1'], ['--timeout', '1'], ['--quiet', '1'], ['--stats']):
        r = run('check', '--expect', PASS, *flag, SAMPLE)
        assert r.returncode == 3 and 'does not apply to check on a document' in r.stderr, (flag, r)
    for flag in (['--top', '3'], ['--key', 'guid'], ['--changes-only'], ['--bogus']):
        r = run('check', '--expect', PASS, *flag, SAMPLE)
        assert r.returncode == 3, (flag, r)
    for flag in (['--sort', 'name'], ['--sort', 'bogus'], ['--top', '3']):
        r = run('check', '--expect', PASS, *flag, SAMPLE)
        assert r.returncode == 3 and flag[0] + ' does not apply to check' in r.stderr, (flag, r)
    r = run('check', '--expect', PASS, '--topic', '(', SAMPLE)
    assert r.returncode == 3 and 'invalid regex' in r.stderr, r
    # --expect belongs to check
    r = run('--expect', PASS)
    assert r.returncode == 2 and "applies to 'transport_viz check' only" in r.stderr, r
    r = run('doctor', '--expect', PASS)
    assert r.returncode == 3 and "applies to 'transport_viz check' only" in r.stderr, r
    r = run('diff', '--expect', PASS, BEFORE, AFTER)
    assert r.returncode == 2, r
    # an unreadable or invalid policy or document fails before anything is observed
    r = run('check', '--expect', str(tmp_path / 'missing.json'))
    assert r.returncode == 3 and 'cannot read' in r.stderr, r
    bad = tmp_path / 'bad.json'
    bad.write_text('{"expect_version": 1, "rules": [{"topic": ".*", "forbid_codes": ["nope"]}]}')
    r = run('check', '--expect', str(bad))
    assert r.returncode == 3 and 'rules[0].forbid_codes: unknown code "nope"' in r.stderr, r
    r = run('check', '--expect', PASS, str(tmp_path / 'missing.json'))
    assert r.returncode == 3 and 'transport_viz check: cannot read' in r.stderr, r
    r = run('check', '--expect', PASS, str(bad))
    assert r.returncode == 3 and 'transport_viz check: ' in r.stderr, r


def test_check_on_a_document_exits_0_when_every_rule_holds(tmp_path):
    r = run('check', '--expect', PASS, SAMPLE)
    assert r.returncode == 0, r
    assert r.stdout.startswith('transport_viz check: no violations (4 rules, '), r.stdout
    # the folded native-buffer companion topic is out of the default view, as in list
    policy = tmp_path / 'companion.json'
    policy.write_text('{"expect_version": 1, "rules": [{"topic": "_buf_", "min_pairs": 1}]}')
    r = run('check', '--expect', str(policy), BUFFER_COMPANION)
    assert r.returncode == 1 and 'no-match' in r.stdout, r
    r = run('check', '--expect', str(policy), '--all', BUFFER_COMPANION)
    assert r.returncode == 0, r
    r = run('check', '--expect', PASS, '--json', SAMPLE)
    assert r.returncode == 0, r
    doc = json.loads(r.stdout)
    assert set(doc) == {'check_version', 'domain_id', 'ok', 'rules_total', 'pairs',
                        'violations', 'discovery_complete'}, doc
    assert doc['discovery_complete'] is True
    assert doc['check_version'] == 1 and doc['ok'] is True and doc['violations'] == []
    assert doc['rules_total'] == 4 and doc['domain_id'] == json.load(open(SAMPLE))['domain']


def test_check_on_a_document_exits_1_on_a_violation():
    r = run('check', '--expect', FAIL, SAMPLE)
    assert r.returncode == 1, r
    lines = r.stdout.splitlines()
    assert lines[0].startswith('transport_viz check: 4 violations (4 rules, '), r.stdout
    assert ('rule 1 (topic ^/chatter$) /chatter /talker -> /listener_udp: transport expected '
            'one of SHM, DATA_SHARING, got UDPv4') in lines, r.stdout
    assert any(line.startswith('rule 2 (topic ^/bounded$) /bounded /bounded_pub -> '
                               '/bounded_sub: max-latency expected <= 100 us, got ')
               for line in lines), r.stdout
    assert ('rule 3 (topic .*) /rosout: forbidden-code expected not no-matching-reader, got '
            'no-matching-reader') in lines, r.stdout
    assert ('rule 4 (node ^/controller_server$): no-match expected at least one pair, got '
            'no pair') in lines, r.stdout
    r = run('check', '--expect', FAIL, '--json', SAMPLE)
    assert r.returncode == 1, r
    doc = json.loads(r.stdout)
    assert doc['ok'] is False
    assert [(v['rule'], v['kind']) for v in doc['violations']] == [
        (1, 'transport'), (2, 'max-latency'), (3, 'forbidden-code'), (4, 'no-match')]
    assert doc['violations'][3]['topic'] is None and doc['violations'][3]['writer_guid'] is None
    # the view filters apply to the document before the rules: no /chatter, no /rosout
    r = run('check', '--expect', FAIL, '--topic', '^/bounded$', '--json', SAMPLE)
    assert [(v['rule'], v['kind']) for v in json.loads(r.stdout)['violations']] == [
        (1, 'no-match'), (2, 'max-latency'), (4, 'no-match')]


def test_check_reads_the_document_from_stdin_and_paints_when_asked():
    with open(SAMPLE) as f:
        text = f.read()
    r = subprocess.run([BINARY, 'check', '--expect', FAIL, '--color', 'always', '-'], input=text,
                       capture_output=True, text=True, timeout=30)
    assert r.returncode == 1, r
    assert ': \033[31mtransport\033[0m expected' in r.stdout, r.stdout


def test_check_without_stats_reports_latency_and_loss_as_not_measured(tmp_path):
    policy = tmp_path / 'latency.json'
    policy.write_text('{"expect_version": 1, "rules": [{"topic": "^/chatter$", '
                      '"max_latency_us": 1000, "max_loss": 0}]}')
    r = run('check', '--expect', str(policy), '--json', BEFORE)
    assert r.returncode == 1, r
    kinds = {v['kind'] for v in json.loads(r.stdout)['violations']}
    assert kinds == {'not-measured'}, r.stdout


def test_check_live_exits_by_its_verdict():
    # whatever runs on the host: a rule on a node nobody runs selects no pair
    r = run('check', '--expect', FAIL, '--json', '--timeout', '0.5', '--quiet', '0')
    assert r.returncode == 1, r
    doc = json.loads(r.stdout)
    assert doc['ok'] is False
    assert (4, 'no-match') in [(v['rule'], v['kind']) for v in doc['violations']]


@pytest.mark.parametrize('signum', [signal.SIGINT, signal.SIGTERM])
def test_check_interrupted_is_no_verdict(signum, tmp_path):
    # the pairs not yet seen could break a rule, or be the ones it needs
    proc = subprocess.Popen([BINARY, 'check', '--expect', PASS, '--timeout', '20', '--quiet',
                             '0'], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    # once its handlers are in place (SigCgt, the mask of caught signals), and a little later
    deadline = time.monotonic() + 15
    caught = 0
    while not caught >> (signum - 1) & 1 and time.monotonic() < deadline:
        time.sleep(0.1)
        status = pathlib.Path(f'/proc/{proc.pid}/status').read_text()
        caught = int(status.split('SigCgt:')[1].split()[0], 16)
    time.sleep(1)
    proc.send_signal(signum)
    out, err = proc.communicate(timeout=30)
    assert proc.returncode == 3 and out == '', (proc.returncode, out, err)
    assert 'interrupted' in err, err


def test_check_that_cannot_write_its_output_exits_3():
    for args in ([SAMPLE], ['--json', SAMPLE], ['--timeout', '0.5', '--quiet', '0']):
        with open('/dev/full', 'w') as full:
            r = subprocess.run([BINARY, 'check', '--expect', PASS, *args], stdout=full,
                               stderr=subprocess.PIPE, text=True, timeout=30)
        assert r.returncode == 3 and 'cannot write the output' in r.stderr, (args, r)


def test_check_rejects_a_bad_domain_and_a_second_policy():
    for domain in ('233', '-1', '1x', '', '99999999999'):
        r = run('check', '--expect', PASS, '--domain', domain)
        assert r.returncode == 3 and '--domain expects' in r.stderr, (domain, r)
    r = subprocess.run([BINARY, 'check', '--expect', PASS], capture_output=True, text=True,
                       timeout=30, env={**os.environ, 'ROS_DOMAIN_ID': '300'})  # domain-range: ok
    assert r.returncode == 3 and 'ROS_DOMAIN_ID=300' in r.stderr, r  # domain-range: ok
    r = run('check', '--expect', FAIL, '--expect', PASS, SAMPLE)
    assert r.returncode == 3 and '--expect given more than once' in r.stderr, r


def test_check_names_the_policy_it_cannot_use(tmp_path):
    r = run('check', '--expect', str(tmp_path), SAMPLE)
    assert r.returncode == 3 and f'transport_viz check: {tmp_path}: ' in r.stderr, r
    policy = tmp_path / 'policy.json'
    for rule, message in (('"max_latency_us": 1e400', 'not a JSON document'),
                          ('"max_loss": 0, "max_loss": 9', 'duplicate key "max_loss"'),
                          ('"forbid_codes": ["shm-not-visible"]', 'snapshot-level')):
        policy.write_text('{"expect_version": 1, "rules": [{"topic": ".*", %s}]}' % rule)
        r = run('check', '--expect', str(policy), SAMPLE)
        assert r.returncode == 3, r
        assert f'transport_viz check: {policy}: ' in r.stderr and message in r.stderr, r


def test_check_warns_about_a_document_with_incomplete_discovery(tmp_path):
    with open(SAMPLE) as f:
        doc = json.load(f)
    r = run('check', '--expect', PASS, SAMPLE)
    assert r.stderr == '', r
    doc['discovery']['complete'] = False
    doc['discovery']['announced_not_discovered'] = 2
    saved = tmp_path / 'saved.json'
    saved.write_text(json.dumps(doc))
    r = run('check', '--expect', PASS, '--json', str(saved))
    assert r.returncode == 0, r     # the verdict is that of the rules
    assert 'warning: discovery was still in progress' in r.stderr, r
    assert '2 announced endpoints' in r.stderr, r
    assert json.loads(r.stdout)['discovery_complete'] is False
    # an endpoint was announced by name only: nothing to count, and stdin has no file name
    doc['discovery']['announced_not_discovered'] = 0
    r = subprocess.run([BINARY, 'check', '--expect', PASS, '-'], input=json.dumps(doc),
                       capture_output=True, text=True, timeout=30)
    assert r.returncode == 0, r
    assert r.stderr == ('warning: discovery was still in progress when the document on stdin '
                        'was observed; pairs may be missing from the check\n'), r


def test_a_directory_as_the_document_is_named(tmp_path):
    for args, status in ((['diff', str(tmp_path), AFTER], 2),
                         (['diff', BEFORE, str(tmp_path)], 2),
                         (['check', '--expect', PASS, str(tmp_path)], 3),
                         (['doctor', str(tmp_path)], 3),
                         (['advise', str(tmp_path)], 3)):
        r = run(*args)
        assert r.returncode == status, r
        assert r.stdout == '' and f'transport_viz {args[0]}: {tmp_path}: ' in r.stderr, r


def advise_document(tmp_path, reasons, topic='/chatter', reader_node='/listener', **qos):
    """Copy SAMPLE with other reasons (and QoS, by side) on one pair of it."""
    with open(SAMPLE) as f:
        doc = json.load(f)
    t = next(t for t in doc['topics'] if t['topic'] == topic)
    pair = next(p for p in t['pairs'] if p['reader_node'] == reader_node)
    pair['reasons'] = reasons
    for e in t['writers'] + t['readers']:
        if e['guid'] == pair['writer_guid']:
            e['qos'].update(qos.get('writer', {}))
        if e['guid'] == pair['reader_guid']:
            e['qos'].update(qos.get('reader', {}))
    path = tmp_path / 'document.json'
    path.write_text(json.dumps(doc))
    return str(path)


def advise_json(*args):
    r = run('advise', '--json', *args)
    assert r.returncode == 0, r
    doc = json.loads(r.stdout)
    schema = load(ADVISE_SCHEMA)
    VALIDATOR(schema).validate(doc)
    assert undeclared_keys(doc, schema, schema, 'advise') == []
    return doc


def test_advise_usage_errors_exit_3(tmp_path):
    for flag in (['--watch'], ['--interval', '1'], ['--csv'], ['--wide'], ['--view', 'simple'],
                 ['-v'], ['--verbose'], ['--no-fold'], ['--problems'],
                 ['--transport', 'SHM'], ['--code', 'same-host-guid'], ['--code', 'bogus'],
                 ['--explain'], ['--locators'], ['--advise'], ['--group'], ['--group-all'],
                 ['--list-codes']):
        r = run('advise', *flag, SAMPLE)
        assert r.returncode == 3 and 'does not apply to advise' in r.stderr, (flag, r)
    for flag in (['--domain', '1'], ['--timeout', '1'], ['--quiet', '1'], ['--stats']):
        r = run('advise', *flag, SAMPLE)
        assert r.returncode == 3, (flag, r)
        assert 'does not apply to advise on a document' in r.stderr, (flag, r)
    for flag in (['--top', '3'], ['--key', 'guid'], ['--changes-only'], ['--bogus'],
                 ['--expect', PASS], ['--kind'], ['--target'], ['--topic', '(']):
        r = run('advise', SAMPLE, *flag)
        assert r.returncode == 3, (flag, r)
    for flag in (['--sort', 'name'], ['--sort', 'bogus'], ['--top', '3']):
        r = run('advise', SAMPLE, *flag)
        assert r.returncode == 3 and flag[0] + ' does not apply to advise' in r.stderr, (flag, r)
    r = run('advise', '--kind', 'yaml', SAMPLE)
    assert r.returncode == 3 and '--kind expects xml, env, container, command or code' in r.stderr
    r = run('advise', '--target', 'foxy', SAMPLE)
    assert r.returncode == 3 and '--target expects humble' in r.stderr, r
    r = run('advise', '--json', '--kind', 'xml', SAMPLE)
    assert r.returncode == 3 and 'exclusive' in r.stderr, r
    r = run('advise', SAMPLE, SAMPLE)
    assert r.returncode == 3 and 'at most one document' in r.stderr, r
    r = run('advise', str(tmp_path / 'missing.json'))
    assert r.returncode == 3 and 'transport_viz advise: cannot read' in r.stderr, r
    for domain in ('233', '-1', '1x', ''):
        r = run('advise', '--domain', domain)
        assert r.returncode == 3 and '--domain expects' in r.stderr, (domain, r)
    # --kind and --target belong to advise
    for command, status in (([], 2), (['doctor'], 3), (['check', '--expect', PASS], 3),
                            (['diff', BEFORE, AFTER], 2)):
        for flag in (['--kind', 'xml'], ['--target', 'jazzy']):
            r = run(*command, *flag)
            assert r.returncode == status, (command, flag, r)
            assert "applies to 'transport_viz advise' only" in r.stderr, (command, flag, r)


def test_remedies_name_the_profiles_variable_per_distribution(tmp_path):
    """A remedy that names the profiles file names the variable of each distribution (#329)."""
    codes = ['stats-writer-instance-limit-suspected', 'rtps-sent-absent']
    r = run('doctor', advise_document(tmp_path, codes), '--json')
    problems = json.loads(r.stdout)['problems']
    remedies = [p['remedy'] for p in problems if p['code'] in codes]
    assert len(remedies) == len(codes), problems
    for remedy in remedies:
        assert 'FASTRTPS_DEFAULT_PROFILES_FILE on Humble and Jazzy' in remedy, remedy
        assert 'FASTDDS_DEFAULT_PROFILES_FILE on Kilted and later' in remedy, remedy


def test_advise_on_a_document():
    r = run('advise', '--target', 'jazzy', SAMPLE)
    assert r.returncode == 0 and r.stderr == '', r
    assert r.stdout.startswith('transport_viz advise: 4 actions, 0 codes without one'), r.stdout
    assert ' (target jazzy)\n' in r.stdout, r.stdout
    assert '\n        # unset FASTDDS_BUILTIN_TRANSPORTS\n' in r.stdout, r.stdout
    doc = advise_json('--target', 'jazzy', SAMPLE)
    assert set(doc) == {'advise_version', 'target', 'actions', 'prose'}
    assert sorted(a['kind'] for a in doc['actions']) == ['command', 'env', 'env', 'xml']
    assert doc['target'] == 'jazzy'
    # the other distributions read another variable
    assert 'FASTRTPS_DEFAULT_PROFILES_FILE' in json.dumps(doc)
    later = json.dumps(advise_json('--target', 'lyrical', SAMPLE))
    assert 'FASTDDS_DEFAULT_PROFILES_FILE' in later
    assert 'FASTRTPS_DEFAULT_PROFILES_FILE=' not in later
    # the view filters: what is hidden gets no action
    doc = advise_json('--topic', '^/nothing$', SAMPLE)
    assert [a['kind'] for a in doc['actions']] == ['command'], doc
    split = advise_json(str(SAMPLES / 'shm_split.json'))
    assert [a['content'] for a in split['actions']] == [
        '--ipc host\n', 'ipc: host\n', 'export FASTDDS_BUILTIN_TRANSPORTS=UDPv4\n']
    for sample in sorted(SAMPLES.glob('*.json')):
        if 'topics' in load(sample):
            advise_json(str(sample))


def test_advise_withholds_shm_on_a_host_with_a_split(tmp_path):
    """A split proven by a port collision: the participants are not probed, nor is the pair's."""
    path = advise_document(tmp_path, ['shm-ipc-namespace-split', 'shm-port-collision'])
    doc = load(pathlib.Path(path))
    split = next(p for t in doc['topics'] for p in t['pairs']
                 if 'shm-port-collision' in p['reasons'])
    processes = {split[side][:23] for side in ('writer_guid', 'reader_guid')}
    other = next(p for t in doc['topics'] for p in t['pairs']
                 if p['transport'] == 'SHM' and not processes & {
                     p['writer_guid'][:23], p['reader_guid'][:23]})
    other['transport'] = 'UDPv4'
    other['reasons'] = ['same-host-guid', 'reader-no-shm-locator']
    for p in doc['participants']:
        p['shm_visibility'] = 'unprobed'
    pathlib.Path(path).write_text(json.dumps(doc))
    for args in ([], ['--kind', 'env'], ['--kind', 'xml'],
                 ['--node', f'^{other["reader_node"]}$']):
        r = run('advise', '--target', 'jazzy', *args, path)
        assert r.returncode == 0, r
        assert 'unset FASTDDS_BUILTIN_TRANSPORTS' not in r.stdout, (args, r.stdout)
        assert '<type>SHM</type>' not in r.stdout, (args, r.stdout)
    withheld = [p for p in advise_json(path)['prose'] if p['code'] == 'reader-no-shm-locator']
    assert withheld and all(p['remedy'] is None and p['withheld'] for p in withheld), withheld


def test_advise_defaults_the_target_to_the_sourced_distribution():
    for distro in ('humble', 'jazzy', 'kilted', 'lyrical', 'rolling'):
        r = subprocess.run([BINARY, 'advise', '--json', SAMPLE], capture_output=True, text=True,
                           timeout=30, env={**os.environ, 'ROS_DISTRO': distro})
        assert r.returncode == 0 and json.loads(r.stdout)['target'] == distro, r


def test_advise_kind_is_raw():
    r = run('advise', '--kind', 'xml', '--node', '^/listener_udp$', '--topic', '^/chatter$',
            SAMPLE)
    assert r.returncode == 0 and r.stderr == '', r
    assert ElementTree.fromstring(r.stdout).tag.endswith('dds'), r.stdout
    r = run('advise', '--kind', 'container', SAMPLE)
    assert r.returncode == 0 and r.stdout == '', r
    assert r.stderr == 'transport_viz advise: no container action for what was observed\n', r
    for sample in sorted(SAMPLES.glob('*.json')):
        if 'topics' not in load(sample):
            continue
        for kind in ('env', 'command'):
            r = run('advise', '--kind', kind, str(sample))
            assert r.returncode == 0, r
            shell = subprocess.run(['bash', '-n'], input=r.stdout, capture_output=True, text=True,
                                   timeout=30)
            assert shell.returncode == 0 and shell.stderr == '', (sample, shell)


def test_advise_reads_stdin_and_paints_when_asked():
    with open(SAMPLE) as f:
        text = f.read()
    r = subprocess.run([BINARY, 'advise', '--color', 'always', '-'], input=text,
                       capture_output=True, text=True, timeout=30)
    assert r.returncode == 0 and '\033[1menv\033[0m' in r.stdout, r


def test_advise_rclpy_snippets_do_what_they_say(tmp_path):
    from rclpy.qos import DurabilityPolicy, QoSProfile, ReliabilityPolicy
    for code, attribute, values, qos_of in (
            ('qos-incompatible-reliability', 'reliability',
             [ReliabilityPolicy.RELIABLE, ReliabilityPolicy.BEST_EFFORT],
             {'writer': {'reliability': 'BEST_EFFORT'}, 'reader': {'reliability': 'RELIABLE'}}),
            ('qos-incompatible-durability', 'durability',
             [DurabilityPolicy.TRANSIENT_LOCAL, DurabilityPolicy.VOLATILE],
             {'writer': {'durability': 'VOLATILE'},
              'reader': {'durability': 'TRANSIENT_LOCAL'}})):
        doc = advise_json('--topic', '^/chatter$', '--node', '^/listener$',
                          advise_document(tmp_path, [code], **qos_of))
        snippets = [a for a in doc['actions']
                    if a['kind'] == 'code' and not a['content'].startswith('//')]
        assert [a['option'] for a in snippets] == [1, 2], doc
        for action, value in zip(snippets, values):
            qos = QoSProfile(depth=3)
            exec(action['content'], {'qos': qos})
            assert getattr(qos, attribute) == value, action


def test_advise_statistics_profile_is_there(tmp_path):
    document = advise_document(tmp_path, ['stats-writer-instance-limit-suspected'])
    # for Humble itself there is no statistics action, but its package has the file
    target = 'jazzy' if os.environ['ROS_DISTRO'] == 'humble' else os.environ['ROS_DISTRO']
    doc = advise_json('--target', target, '--topic', '^/chatter$', '--node', '^/listener$',
                      document)
    [line] = [a['content'] for a in doc['actions'] if a['kind'] == 'env' and
              'stats-writer-instance-limit-suspected' in a['codes']]
    env = {k: v for k, v in os.environ.items() if 'DEFAULT_PROFILES_FILE' not in k}
    r = subprocess.run(['bash', '-c', line + 'printenv FASTRTPS_DEFAULT_PROFILES_FILE || '
                        'printenv FASTDDS_DEFAULT_PROFILES_FILE'],
                       capture_output=True, text=True, timeout=60, env=env)
    assert r.returncode == 0, r
    ElementTree.parse(r.stdout.strip())


def test_advise_live_has_nothing_to_say_about_a_node_nobody_runs():
    doc = advise_json('--timeout', '0.5', '--quiet', '0', '--node', '^/nobody$')
    assert not [a for a in doc['actions'] if a['scope']['nodes']], doc


@pytest.mark.parametrize('signum', [signal.SIGINT, signal.SIGTERM])
def test_advise_interrupted_prints_nothing(signum):
    # what was not seen yet could make an action harmful
    proc = subprocess.Popen([BINARY, 'advise', '--timeout', '20', '--quiet', '0'],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    deadline = time.monotonic() + 15
    caught = 0
    while not caught >> (signum - 1) & 1 and time.monotonic() < deadline:
        time.sleep(0.1)
        status = pathlib.Path(f'/proc/{proc.pid}/status').read_text()
        caught = int(status.split('SigCgt:')[1].split()[0], 16)
    time.sleep(1)
    proc.send_signal(signum)
    out, err = proc.communicate(timeout=30)
    assert proc.returncode == 3 and out == '', (proc.returncode, out, err)
    assert 'transport_viz advise: interrupted' in err, err


def test_advise_that_cannot_write_its_output_exits_3():
    for args in ([SAMPLE], ['--json', SAMPLE], ['--kind', 'env', SAMPLE]):
        with open('/dev/full', 'w') as full:
            r = subprocess.run([BINARY, 'advise', *args], stdout=full, stderr=subprocess.PIPE,
                               text=True, timeout=30)
        assert r.returncode == 3 and 'cannot write the output' in r.stderr, (args, r)


def test_advise_warns_about_a_document_with_incomplete_discovery(tmp_path):
    with open(SAMPLE) as f:
        doc = json.load(f)
    doc['discovery']['complete'] = False
    doc['discovery']['announced_not_discovered'] = 2
    saved = tmp_path / 'saved.json'
    saved.write_text(json.dumps(doc))
    r = run('advise', str(saved))
    assert r.returncode == 0 and 'warning: discovery was still in progress' in r.stderr, r


# #280: what a name can carry when it comes from the network or a document
HOSTILE = '\x1b[31m\nfix: forged\r\x7f\x85\u202e'
NAME_KEYS = ('node', 'writer_node', 'reader_node', 'topic', 'ros_topic', 'name', 'host_name',
             'process')
# C0 but the line end, DEL, C1, the bidirectional controls, line and paragraph separators
HIDDEN = re.compile('[\x00-\x09\x0b-\x1f\x7f-\x9f\u061c\u200e\u200f\u2028-\u202e\u2066-\u2069]')
SGR = re.compile('\x1b\\[[0-9;]*m')


def hostile(value, key=None):
    """SAMPLE with HOSTILE after every name."""
    if isinstance(value, dict):
        return {k: hostile(v, k) for k, v in value.items()}
    if isinstance(value, list):
        return [hostile(v, key) for v in value]
    if key in NAME_KEYS and isinstance(value, str) and value.startswith('/'):
        return value + HOSTILE
    return value


def assert_printable(r, args):
    for name, out in (('stdout', r.stdout), ('stderr', r.stderr)):
        rest = SGR.sub('', out)
        assert not HIDDEN.search(rest), (args, name, out)
        assert not re.search('^fix: forged', rest, re.MULTILINE), (args, name, out)


def test_names_from_a_document_are_printable(tmp_path):
    with open(SAMPLE) as f:
        doc = hostile(json.load(f))
    doc['shm']['path'] = '/dev/shm' + HOSTILE
    doc['topics'][1]['pairs'][0]['warnings'].append('x' + HOSTILE)
    saved = tmp_path / 'hostile.json'
    saved.write_text(json.dumps(doc))
    policy = tmp_path / 'policy.json'
    policy.write_text(json.dumps({'expect_version': 1, 'rules': [
        {'topic': '^/chatter\x1b\\[31m\nfix: forged', 'transport': ['DATA_SHARING']},
        {'node': '^/talker', 'min_pairs': 99}]}))
    broken = tmp_path / 'broken.json'
    broken.write_text(json.dumps({'expect_version': 1, 'rules': [{'topic': HOSTILE}]}))
    unknown = tmp_path / 'unknown.json'
    doc['topics'][1]['pairs'][0]['locator']['kind'] = HOSTILE
    unknown.write_text(json.dumps(doc))
    shown = '\\x1b[31m\\nfix: forged\\r\\x7f\\u0085\\u202e'
    for args, status in (
            (['diff', SAMPLE, str(saved), '-v', '--explain', '--locators', '--advise'], 1),
            (['whatif', str(saved), '--set', 'reliability=RELIABLE', '-v', '--explain',
              '--locators', '--advise'], 0),
            (['whatif', str(saved), '--set', 'reliability=RELIABLE', '--view', 'simple'], 0),
            (['doctor', '--all', str(saved)], 1),
            (['advise', str(saved)], 0),
            (['check', '--expect', str(policy), str(saved)], 1),
            (['check', '--expect', str(broken), str(saved)], 3),
            (['doctor', str(unknown)], 3)):
        for color in ('never', 'always'):
            r = run(*args, '--color', color)
            assert r.returncode == status, (args, color, r)
            assert_printable(r, args)
            assert shown in r.stdout + r.stderr, (args, color, r)


def test_topic_matching_nothing_says_so_on_stderr_only():
    """A --topic that keeps no topic leaves a note on stderr; stdout and status stay (#600)."""
    plain = run('--json', '--timeout', '0.5', '--quiet', '0')
    r = run('--json', '--topic', '^/no_such_topic_600$', '--timeout', '0.5', '--quiet', '0')
    assert r.returncode == plain.returncode == 0, r
    assert ("note: no topic matches '^/no_such_topic_600$' "
            '(services, actions and raw DDS topics need --all)') in r.stderr
    assert json.loads(r.stdout)['topics'] == []
    assert 'no topic matches' not in plain.stderr
    # with --all the hint about services is left out
    r = run('--json', '--all', '--topic', '^/no_such_topic_600$',
            '--timeout', '0.5', '--quiet', '0')
    assert "note: no topic matches '^/no_such_topic_600$'\n" in r.stderr
    # with --node the note is not printed
    r = run('--json', '--node', '^/no_such_node_600$', '--topic', '^/no_such_topic_600$',
            '--timeout', '0.5', '--quiet', '0')
    assert 'no topic matches' not in r.stderr, r


def test_topic_note_is_not_printed_for_saved_documents():
    r = run('diff', BEFORE, AFTER, '--topic', '^/no_such_topic_600$')
    assert 'no topic matches' not in r.stderr, r

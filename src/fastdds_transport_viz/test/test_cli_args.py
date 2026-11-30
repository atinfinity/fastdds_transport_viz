# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
transport_viz argument handling: exits before any DDS participant is created.

Also `transport_viz diff`, which never creates one: the two fixture documents under
web/sample/ (a profile change with every node restarted in between, see docs/how-it-works.md).
"""
import csv
import io
import json
import os
import pathlib
import signal
import subprocess
import time

from ament_index_python.packages import get_package_prefix
import pytest

BINARY = os.path.join(get_package_prefix('fastdds_transport_viz'), 'lib', 'fastdds_transport_viz',
                      'transport_viz')
SAMPLES = pathlib.Path(__file__).resolve().parents[3] / 'web' / 'sample'
BEFORE = str(SAMPLES / 'diff_before.json')
AFTER = str(SAMPLES / 'diff_after.json')
# a Lyrical capture of /large_array with its native-buffer companion topic folded
BUFFER_COMPANION = str(pathlib.Path(__file__).resolve().parent / 'fixtures' /
                       'buffer_companion.json')
SAMPLE = str(SAMPLES / 'sample.json')
POLICIES = pathlib.Path(__file__).resolve().parent / 'fixtures' / 'expect'
PASS = str(POLICIES / 'sample_pass.json')
FAIL = str(POLICIES / 'sample_fail.json')


def run(*args):
    return subprocess.run([BINARY, *args], capture_output=True, text=True, timeout=30)


def test_help_exits_zero_with_usage():
    for flag in ('-h', '--help'):
        r = run(flag)
        assert r.returncode == 0, r
        assert r.stdout.startswith('Usage: transport_viz [options]'), r.stdout
        for opt in ('--domain', '--timeout', '--quiet', '--topic', '--node', '--all', '--explain',
                    '--locators', '--advise', '--stats', '--json', '--csv', '--color', '--watch',
                    '--interval', '--list-codes', '--key', '--changes-only', '--top',
                    '--expect'):
            assert opt in r.stdout, opt
        assert 'transport_viz diff <before.json> <after.json>' in r.stdout
        assert 'transport_viz doctor [options]' in r.stdout
        assert 'transport_viz check --expect <policy.json> [<document.json>]' in r.stdout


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
    r = run('--color', 'always', '--timeout', '0.5', '--quiet', '0')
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
    # no --timeout: the default of 3 s applies
    t0 = time.monotonic()
    r = run('--quiet', '0')
    assert r.returncode == 0, r
    assert 2.5 <= time.monotonic() - t0 <= 15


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


def test_doctor_usage_errors_exit_3():
    for flag in (['--watch'], ['--interval', '1'], ['--csv'], ['-v'], ['--verbose'],
                 ['--explain'], ['--locators'], ['--advise'], ['--list-codes']):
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
    # --top belongs to doctor
    r = run('--top', '3')
    assert r.returncode == 2 and "applies to 'transport_viz doctor' only" in r.stderr, r
    r = run('diff', '--top', '3', BEFORE, AFTER)
    assert r.returncode == 2, r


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
    for flag in (['--watch'], ['--interval', '1'], ['--csv'], ['-v'], ['--verbose'],
                 ['--explain'], ['--locators'], ['--advise'], ['--list-codes']):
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
                       timeout=30, env={**os.environ, 'ROS_DOMAIN_ID': '300'})
    assert r.returncode == 3 and 'ROS_DOMAIN_ID=300' in r.stderr, r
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
                         (['check', '--expect', PASS, str(tmp_path)], 3)):
        r = run(*args)
        assert r.returncode == status, r
        assert r.stdout == '' and f'transport_viz {args[0]}: {tmp_path}: ' in r.stderr, r

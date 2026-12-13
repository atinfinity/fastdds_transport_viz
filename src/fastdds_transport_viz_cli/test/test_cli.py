# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""Argument translation, binary lookup and `ros2 transport` end to end with a fake binary."""
import argparse
import json
import os
import re
import stat
import subprocess

from fastdds_transport_viz_cli.api import add_advise_arguments
from fastdds_transport_viz_cli.api import add_check_arguments
from fastdds_transport_viz_cli.api import add_diff_arguments
from fastdds_transport_viz_cli.api import add_doctor_arguments
from fastdds_transport_viz_cli.api import add_list_arguments
from fastdds_transport_viz_cli.api import add_whatif_arguments
from fastdds_transport_viz_cli.api import advise_argv
from fastdds_transport_viz_cli.api import BINARY_ENV
from fastdds_transport_viz_cli.api import check_argv
from fastdds_transport_viz_cli.api import diff_argv
from fastdds_transport_viz_cli.api import doctor_argv
from fastdds_transport_viz_cli.api import find_binary
from fastdds_transport_viz_cli.api import list_argv
from fastdds_transport_viz_cli.api import rmw_error
from fastdds_transport_viz_cli.api import whatif_argv
from fastdds_transport_viz_cli.verb.advise import AdviseVerb
from fastdds_transport_viz_cli.verb.check import CheckVerb
from fastdds_transport_viz_cli.verb.diff import DiffVerb
from fastdds_transport_viz_cli.verb.doctor import DoctorVerb
from fastdds_transport_viz_cli.verb.list import ListVerb
from fastdds_transport_viz_cli.verb.whatif import WhatIfVerb
import pytest


FAKE = """#!/usr/bin/env python3
import json, sys
print(json.dumps(sys.argv[1:]))
sys.exit(3)
"""


@pytest.fixture
def fake_binary(tmp_path):
    path = tmp_path / 'transport_viz'
    path.write_text(FAKE)
    path.chmod(path.stat().st_mode | stat.S_IXUSR)
    return str(path)


def parse(argv):
    parser = argparse.ArgumentParser()
    add_list_arguments(parser)
    return parser.parse_args(argv)


def parse_diff(argv):
    parser = argparse.ArgumentParser()
    add_diff_arguments(parser)
    return parser.parse_args(argv)


def parse_whatif(argv):
    parser = argparse.ArgumentParser()
    add_whatif_arguments(parser)
    return parser.parse_args(argv)


def parse_check(argv):
    parser = argparse.ArgumentParser()
    add_check_arguments(parser)
    return parser.parse_args(argv)


def parse_advise(argv):
    parser = argparse.ArgumentParser()
    add_advise_arguments(parser)
    return parser.parse_args(argv)


def parse_doctor(argv):
    parser = argparse.ArgumentParser()
    add_doctor_arguments(parser)
    return parser.parse_args(argv)


def test_list_argv_empty():
    assert list_argv(parse([])) == []


def test_list_argv_all_options():
    args = parse(['--domain', '7', '--timeout', '2.5', '--quiet', '0', '--topic', '^/ch',
                  '--node', 'talker', '--all', '-v', '--explain', '--locators', '--advise',
                  '--group', '--group-all', '--json', '--stats', '--color', 'never', '--watch',
                  '--interval', '1'])
    assert list_argv(args) == [
        '--domain', '7', '--timeout', '2.5', '--quiet', '0', '--topic', '^/ch',
        '--node', 'talker', '--all', '-v', '--explain', '--locators', '--advise', '--group',
        '--group-all', '--json',
        '--stats', '--color', 'never', '--watch', '--interval', '1']
    # --csv is forwarded as is; the binary refuses it next to --json (#83)
    assert list_argv(parse(['--csv', '--watch'])) == ['--csv', '--watch']
    assert list_argv(parse(['--watch', '--publish'])) == ['--watch', '--publish']   # #318
    assert list_argv(parse(['--wide'])) == ['--wide']
    assert list_argv(parse(['--all', '--no-fold'])) == ['--all', '--no-fold']   # #286
    assert list_argv(parse(['--view', 'detailed'])) == ['--view', 'detailed']
    # #283; the binary checks the names
    assert list_argv(parse(['--code', 'a,b', '--transport', 'UDPv4,NONE', '--problems'])) == [
        '--problems', '--transport', 'UDPv4,NONE', '--code', 'a,b']
    # #285: the one given last, as the binary reads the two
    assert list_argv(parse(['--summary', '-v'])) == ['-v', '--summary']
    assert list_argv(parse(['--no-summary'])) == ['--no-summary']
    assert list_argv(parse(['--summary', '--no-summary'])) == ['--no-summary']
    assert list_argv(parse(['--no-summary', '--summary'])) == ['--summary']
    # #285: --matrix and --matrix-all, the axis given last; --matrix-all sticks, as in the binary
    assert list_argv(parse(['--matrix', 'node', '--stats'])) == ['--stats', '--matrix', 'node']
    assert list_argv(parse(['--matrix', 'node', '--matrix', 'host'])) == ['--matrix', 'host']
    assert list_argv(parse(['--matrix-all', 'node', '--matrix', 'process'])) == [
        '--matrix-all', 'process']
    assert list_argv(parse(['--matrix', 'host', '--matrix-all', 'node', '--summary'])) == [
        '--summary', '--matrix-all', 'node']
    for rejected in (['--matrix', 'topic'], ['--matrix-all', 'Host'], ['--matrix']):
        with pytest.raises(SystemExit):
            parse(rejected)
    # #283: --sort and --top
    assert list_argv(parse(['--top', '5', '--watch', '--sort', 'latency', '--problems'])) == [
        '--problems', '--sort', 'latency', '--top', '5', '--watch']
    assert list_argv(parse(['--top', '0'])) == ['--top', '0']
    assert list_argv(parse(['--sort', 'anything'])) == ['--sort', 'anything']
    with pytest.raises(SystemExit):
        parse(['--top', 'x'])


def test_color_rejects_unknown():
    with pytest.raises(SystemExit):
        parse(['--color', 'sometimes'])


def test_view_rejects_unknown():
    with pytest.raises(SystemExit):
        parse(['--view', 'full'])


def test_find_binary_override(fake_binary, monkeypatch):
    monkeypatch.setenv(BINARY_ENV, fake_binary)
    assert find_binary() == fake_binary


DIFF_ONLY = {'--key', '--changes-only'}
WHATIF_ONLY = {'--set'}
DOCTOR_ONLY = set()      # --top is of `list` too since #283, with another meaning
CHECK_ONLY = {'--expect'}
ADVISE_ONLY = {'--kind', '--target'}


def binary_help_options():
    binary = find_binary()
    if binary is None:
        pytest.skip('transport_viz not built')
    out = subprocess.run([binary, '--help'], capture_output=True, text=True, check=True).stdout
    return set(re.findall(r'^\s+(?:-\w, )?(--[\w-]+)', out, re.MULTILINE))


def mirrored_options(add_arguments):
    parser = argparse.ArgumentParser()
    add_arguments(parser)
    mirrored = {s for a in parser._actions for s in a.option_strings if s.startswith('--')}
    return mirrored - {'--help'}      # argparse's own


def test_options_match_binary_help():
    """Every option of `transport_viz --help` is mirrored by `list` (except the commands' own)."""
    assert binary_help_options() - {'--list-codes', '--help'} - DIFF_ONLY - WHATIF_ONLY - \
        DOCTOR_ONLY - CHECK_ONLY - ADVISE_ONLY == \
        mirrored_options(add_list_arguments)


def test_doctor_options_match_binary_help():
    """`doctor` mirrors `list` without the table and watch options; --top is its own."""
    assert DOCTOR_ONLY <= binary_help_options()
    expected = mirrored_options(add_list_arguments) - {
        '--problems', '--transport', '--code', '--sort', '--no-fold', '--verbose', '--explain',
        '--locators', '--advise', '--group', '--group-all', '--summary', '--no-summary',
        '--matrix', '--matrix-all', '--csv', '--view', '--wide', '--watch',
        '--interval', '--publish'} | DOCTOR_ONLY
    assert mirrored_options(add_doctor_arguments) == expected


def test_check_options_match_binary_help():
    """`check` mirrors `doctor` without --top, plus --expect."""
    assert CHECK_ONLY <= binary_help_options()
    expected = mirrored_options(add_doctor_arguments) - {'--top'} | CHECK_ONLY
    assert mirrored_options(add_check_arguments) == expected


def test_advise_options_match_binary_help():
    """`advise` mirrors `doctor` without --top, plus its own."""
    assert ADVISE_ONLY <= binary_help_options()
    expected = mirrored_options(add_doctor_arguments) - {'--top'} | ADVISE_ONLY
    assert mirrored_options(add_advise_arguments) == expected


def test_advise_argv():
    assert advise_argv(parse_advise([])) == ['advise']
    args = parse_advise(['--kind', 'xml', '--target', 'humble', '--stats', '--timeout', '5',
                         '--topic', '^/a'])
    assert advise_argv(args) == [
        'advise', '--timeout', '5', '--topic', '^/a', '--stats', '--kind', 'xml',
        '--target', 'humble']
    assert advise_argv(parse_advise(['doc.json', '--json'])) == ['advise', '--json', 'doc.json']
    assert advise_argv(parse_advise(['-'])) == ['advise', '-']
    for rejected in (['--watch'], ['--csv'], ['--wide'], ['-v'], ['--no-fold'],
                     ['a.json', 'b.json'], ['--problems'], ['--code', 'same-host-guid'],
                     ['--view', 'simple'], ['--sort', 'name'], ['--top', '3'], ['--top', 'x'],
                     ['--topi', 'x'], ['--matrix', 'host'], ['--matrix-all', 'node'],
                     ['--kind', 'yaml'], ['--target', 'foxy']):
        with pytest.raises(SystemExit):
            parse_advise(rejected)


def test_ros2_transport_advise_forwards_arguments(fake_binary):
    proc = run_ros2(['advise', 'doc.json', '--kind', 'env'],
                    {**os.environ, BINARY_ENV: fake_binary})
    assert proc.returncode == 3, proc
    assert json.loads(proc.stdout) == ['advise', '--kind', 'env', 'doc.json']


def test_advise_failures_exit_3(monkeypatch, capsys):
    monkeypatch.setenv('RMW_IMPLEMENTATION', 'rmw_cyclonedds_cpp')
    assert AdviseVerb().main(args=parse_advise([])) == 3
    assert 'needs rmw_fastrtps_cpp' in capsys.readouterr().err
    # a saved document is read without DDS, whatever the RMW: the binary is reached
    monkeypatch.setenv(BINARY_ENV, '/nonexistent/transport_viz')
    assert AdviseVerb().main(args=parse_advise(['doc.json'])) == 3
    assert 'cannot run' in capsys.readouterr().err


def test_check_argv():
    assert check_argv(parse_check(['--expect', 'p.json'])) == ['check', '--expect', 'p.json']
    args = parse_check(['--expect', 'p.json', '--json', '--stats', '--timeout', '5', '--topic',
                        '^/s', '--node', 'n', '--all', '--color', 'never', '--domain', '2',
                        '--quiet', '0.5'])
    assert check_argv(args) == [
        'check', '--expect', 'p.json', '--domain', '2', '--timeout', '5', '--quiet', '0.5',
        '--topic', '^/s', '--node', 'n', '--all', '--json', '--stats', '--color', 'never']
    # the document goes last
    assert check_argv(parse_check(['doc.json', '--expect', 'p.json', '--json'])) == [
        'check', '--expect', 'p.json', '--json', 'doc.json']
    assert check_argv(parse_check(['--expect', 'p.json', '-'])) == [
        'check', '--expect', 'p.json', '-']
    # a second policy reaches the binary, which refuses it (exit 3)
    assert check_argv(parse_check(['--expect', 'p.json', '--expect', 'q.json'])) == [
        'check', '--expect', 'p.json', '--expect', 'q.json']
    for rejected in ([], ['doc.json'], ['--expect', 'p', '-v'], ['--expect', 'p', '--csv'],
                     ['--expect', 'p', '--watch'], ['--expect', 'p', '--wide'],
                     ['--expect', 'p', '--view', 'simple'], ['--expect', 'p', '--no-fold'],
                     ['--expect', 'p', '--problems'], ['--expect', 'p', '--transport', 'SHM'],
                     ['--expect', 'p', '--sort', 'name'], ['--expect', 'p', '--top', '3'],
                     ['--expect', 'p', '--top', 'x'], ['--expect', 'p', '--topi', 'x'],
                     ['--expect', 'p', '--matrix', 'host'],
                     ['--expect', 'p', '--matrix-all', 'node'],
                     ['--expect', 'p', 'a.json', 'b.json']):
        with pytest.raises(SystemExit):
            parse_check(rejected)


def test_doctor_argv():
    assert doctor_argv(parse_doctor([])) == ['doctor']
    args = parse_doctor(['--top', '3', '--json', '--stats', '--timeout', '5', '--topic', '^/s',
                         '--node', 'n', '--all', '--color', 'never', '--domain', '2',
                         '--quiet', '0.5'])
    assert doctor_argv(args) == [
        'doctor', '--domain', '2', '--timeout', '5', '--quiet', '0.5', '--topic', '^/s',
        '--node', 'n', '--all', '--json', '--stats', '--color', 'never', '--top', '3']
    # the document goes last
    assert doctor_argv(parse_doctor(['doc.json', '--top', '3'])) == [
        'doctor', '--top', '3', 'doc.json']
    assert doctor_argv(parse_doctor(['-'])) == ['doctor', '-']
    for rejected in (['-v'], ['--no-fold'], ['--explain'], ['--locators'], ['--advise'],
                     ['--group'], ['--group-all'], ['--summary'], ['--no-summary'],
                     ['--csv'], ['--watch'], ['--interval', '1'], ['--publish'], ['--wide'],
                     ['--top', 'x'],
                     ['--view', 'simple'], ['a.json', 'b.json'], ['--problems'],
                     ['--transport', 'SHM'], ['--code', 'same-host-guid'], ['--sort', 'name'],
                     ['--matrix', 'host'], ['--matrix-all', 'node']):
        with pytest.raises(SystemExit):
            parse_doctor(rejected)


def test_diff_options_match_binary_help():
    """`diff` mirrors its own two options plus the view/rendering options of `list`."""
    binary_opts = binary_help_options()
    assert DIFF_ONLY <= binary_opts
    expected = mirrored_options(add_list_arguments) - {
        '--domain', '--timeout', '--quiet', '--watch', '--interval', '--publish',
        '--csv'} | DIFF_ONLY
    assert mirrored_options(add_diff_arguments) == expected


def test_diff_argv_positionals_first_then_options():
    args = parse_diff(['before.json', 'after.json'])
    assert diff_argv(args) == ['diff', 'before.json', 'after.json']
    args = parse_diff(['--key', 'guid', '--changes-only', '--json', '--color', 'never',
                       '--topic', '^/ch', '-v', '--view', 'detailed', '--wide', '--no-fold',
                       '--problems', '--transport', 'SHM', '--code', 'same-host-guid',
                       '--top', '5', '--sort', 'severity', 'a.json', '-'])
    assert diff_argv(args) == [
        'diff', 'a.json', '-', '--topic', '^/ch', '--problems', '--transport', 'SHM', '--code',
        'same-host-guid', '--sort', 'severity', '--top', '5', '--no-fold', '-v', '--json',
        '--color',
        'never', '--view', 'detailed', '--wide', '--key', 'guid', '--changes-only']
    assert diff_argv(parse_diff(['a.json', 'b.json', '--summary', '-v'])) == [
        'diff', 'a.json', 'b.json', '-v', '--summary']     # #285
    assert diff_argv(parse_diff(['a.json', 'b.json', '--matrix-all', 'process', '--json'])) == [
        'diff', 'a.json', 'b.json', '--json', '--matrix-all', 'process']     # #285
    with pytest.raises(SystemExit):
        parse_diff(['--key', 'name', 'a', 'b'])
    with pytest.raises(SystemExit):
        parse_diff(['only_one.json'])


def test_whatif_options_match_binary_help():
    """`whatif` mirrors `diff` without --key and --stats, plus --set."""
    assert WHATIF_ONLY <= binary_help_options()
    expected = mirrored_options(add_diff_arguments) - {'--key', '--stats'} | WHATIF_ONLY
    assert mirrored_options(add_whatif_arguments) == expected


def test_whatif_argv_keeps_the_order_of_the_settings():
    args = parse_whatif(['--set', 'datasharing=off', '--json', 'a.json', '--set',
                         'reliability=BEST_EFFORT@topic=^/scan$@role=reader', '--changes-only',
                         '--topic', '^/ch', '-v', '--view', 'detailed', '--transport', 'NONE',
                         '--sort', 'transport', '--top', '3'])
    assert whatif_argv(args) == [
        'whatif', 'a.json', '--set', 'datasharing=off', '--set',
        'reliability=BEST_EFFORT@topic=^/scan$@role=reader', '--topic', '^/ch', '--transport',
        'NONE', '--sort', 'transport', '--top', '3', '-v', '--json',
        '--view', 'detailed', '--changes-only']
    assert whatif_argv(parse_whatif(['a.json', '--set', 'datasharing=off', '--no-summary'])) == [
        'whatif', 'a.json', '--set', 'datasharing=off', '--no-summary']     # #285
    assert whatif_argv(parse_whatif(['a.json', '--set', 'datasharing=off', '--matrix', 'host'])) \
        == ['whatif', 'a.json', '--set', 'datasharing=off', '--matrix', 'host']     # #285
    for rejected in (['a.json'], ['--set', 'datasharing=off'], ['a', 'b', '--set', 'x=y'],
                     ['a', '--set', 'x=y', '--key', 'guid'], ['a', '--set', 'x=y', '--stats']):
        with pytest.raises(SystemExit):
            parse_whatif(rejected)


def run_ros2(args, env_extra):
    env = dict(os.environ, **env_extra)
    return subprocess.run(['ros2', 'transport', *args], capture_output=True, text=True,
                          env=env, timeout=60)


def test_ros2_transport_list_forwards_arguments(fake_binary):
    proc = run_ros2(['list', '-v', '--stats', '--timeout', '2'], {BINARY_ENV: fake_binary})
    assert proc.returncode == 3, proc.stderr           # the fake's exit code passes through
    # options are emitted in the binary's documented order, not the typed order
    assert json.loads(proc.stdout) == ['--timeout', '2', '-v', '--stats']


def parse_list_verb(argv):
    parser = argparse.ArgumentParser()
    ListVerb().add_arguments(parser, 'transport')
    return parser.parse_args(argv)


def test_list_topic_names_become_an_exact_topic_regex():
    assert list_argv(parse_list_verb(['/chatter'])) == ['--topic', '^/chatter$']
    assert list_argv(parse_list_verb(['chatter'])) == ['--topic', '^/chatter$']
    assert list_argv(parse_list_verb(['/a', 'b'])) == ['--topic', '^(?:/a|/b)$']
    assert list_argv(parse_list_verb(['--domain', '7', '/chatter', '-v'])) \
        == ['--domain', '7', '--topic', '^/chatter$', '-v']
    assert list_argv(parse_list_verb(['--topic', '^/ch'])) == ['--topic', '^/ch']
    assert list_argv(parse_list_verb([])) == []
    regex = list_argv(parse_list_verb(['/a.b']))[1]
    assert re.search(regex, '/a.b') and not re.search(regex, '/axb')


def test_ros2_transport_list_forwards_topic_names(fake_binary):
    proc = run_ros2(['list', '/chatter', '-v'], {BINARY_ENV: fake_binary})
    assert proc.returncode == 3, proc.stderr
    assert json.loads(proc.stdout) == ['--topic', '^/chatter$', '-v']


def test_list_topic_names_and_topic_option_are_exclusive(monkeypatch, capsys):
    monkeypatch.setenv(BINARY_ENV, '/nonexistent/transport_viz')
    monkeypatch.delenv('RMW_IMPLEMENTATION', raising=False)
    assert ListVerb().main(args=parse_list_verb(['/chatter', '--topic', 'x'])) == 2
    assert 'not both' in capsys.readouterr().err
    assert ListVerb().main(args=parse_list_verb([''])) == 2
    assert 'empty' in capsys.readouterr().err


def test_doctor_keeps_a_slash_name_as_the_document():
    assert doctor_argv(parse_doctor(['/chatter'])) == ['doctor', '/chatter']


def test_ros2_transport_diff_forwards_arguments(fake_binary, tmp_path):
    before = tmp_path / 'before.json'
    after = tmp_path / 'after.json'
    before.write_text('{}')
    after.write_text('{}')
    proc = run_ros2(['diff', str(before), str(after), '--changes-only', '--key', 'node'],
                    {BINARY_ENV: fake_binary})
    assert proc.returncode == 3, proc.stderr           # the fake's exit code passes through
    assert json.loads(proc.stdout) == ['diff', str(before), str(after), '--key', 'node',
                                       '--changes-only']


def test_diff_reports_a_missing_file_before_the_binary(tmp_path, capsys, monkeypatch):
    monkeypatch.setenv(BINARY_ENV, '/nonexistent/transport_viz')
    present = tmp_path / 'present.json'
    present.write_text('{}')
    rc = DiffVerb().main(args=parse_diff([str(present), str(tmp_path / 'absent.json')]))
    assert rc == 2
    err = capsys.readouterr().err
    assert 'no such file' in err and 'absent.json' in err
    # '-' (stdin) is not a file to check: the binary is reached (and here cannot run)
    rc = DiffVerb().main(args=parse_diff(['-', str(present)]))
    assert rc == 1
    assert 'cannot run' in capsys.readouterr().err


def test_ros2_transport_whatif_forwards_arguments(fake_binary, tmp_path):
    document = tmp_path / 'a.json'
    document.write_text('{}')
    proc = run_ros2(['whatif', str(document), '--set', 'datasharing=off@node=^/a$', '--all'],
                    {**os.environ, BINARY_ENV: fake_binary})
    assert proc.returncode == 3, proc
    assert json.loads(proc.stdout) == ['whatif', str(document), '--set',
                                       'datasharing=off@node=^/a$', '--all']


def test_whatif_reports_a_missing_file_before_the_binary(tmp_path, capsys, monkeypatch):
    monkeypatch.setenv(BINARY_ENV, str(tmp_path / 'never_run'))
    rc = WhatIfVerb().main(
        args=parse_whatif([str(tmp_path / 'absent.json'), '--set', 'datasharing=off']))
    assert rc == 2
    assert 'no such file' in capsys.readouterr().err


def test_ros2_transport_doctor_forwards_arguments(fake_binary):
    proc = run_ros2(['doctor', '--top', '5', '--stats'], {BINARY_ENV: fake_binary})
    assert proc.returncode == 3, proc.stderr           # the fake's exit code passes through
    assert json.loads(proc.stdout) == ['doctor', '--stats', '--top', '5']
    proc = run_ros2(['doctor', 'doc.json', '--json'], {BINARY_ENV: fake_binary})
    assert json.loads(proc.stdout) == ['doctor', '--json', 'doc.json']


def test_doctor_failures_exit_3(monkeypatch, capsys):
    monkeypatch.setenv('RMW_IMPLEMENTATION', 'rmw_cyclonedds_cpp')
    assert DoctorVerb().main(args=parse_doctor([])) == 3
    assert capsys.readouterr().err.startswith('ros2 transport: RMW is rmw_cyclonedds_cpp;')
    # a saved document is read without DDS, whatever the RMW: the binary is reached
    monkeypatch.setenv(BINARY_ENV, '/nonexistent/transport_viz')
    assert DoctorVerb().main(args=parse_doctor(['doc.json'])) == 3
    assert 'cannot run' in capsys.readouterr().err
    monkeypatch.delenv('RMW_IMPLEMENTATION')
    monkeypatch.setenv(BINARY_ENV, '/nonexistent/transport_viz')
    assert DoctorVerb().main(args=parse_doctor([])) == 3
    assert 'cannot run' in capsys.readouterr().err


def test_ros2_transport_check_forwards_arguments(fake_binary):
    proc = run_ros2(['check', 'doc.json', '--expect', 'p.json', '--json'],
                    {BINARY_ENV: fake_binary})
    assert proc.returncode == 3, proc.stderr           # the fake's exit code passes through
    assert json.loads(proc.stdout) == ['check', '--expect', 'p.json', '--json', 'doc.json']


def test_check_failures_exit_3(monkeypatch, capsys):
    monkeypatch.setenv('RMW_IMPLEMENTATION', 'rmw_cyclonedds_cpp')
    assert CheckVerb().main(args=parse_check(['--expect', 'p.json'])) == 3
    assert capsys.readouterr().err.startswith('ros2 transport: RMW is rmw_cyclonedds_cpp;')
    # a saved document is checked without DDS, whatever the RMW: the binary is reached
    monkeypatch.setenv(BINARY_ENV, '/nonexistent/transport_viz')
    assert CheckVerb().main(args=parse_check(['--expect', 'p.json', 'doc.json'])) == 3
    assert 'cannot run' in capsys.readouterr().err
    monkeypatch.delenv('RMW_IMPLEMENTATION')
    assert CheckVerb().main(args=parse_check(['--expect', 'p.json'])) == 3
    assert 'cannot run' in capsys.readouterr().err


def test_ros2_transport_codes(fake_binary):
    proc = run_ros2(['codes'], {BINARY_ENV: fake_binary})
    assert proc.returncode == 3, proc.stderr
    assert json.loads(proc.stdout) == ['--list-codes']


def test_ros2_transport_without_verb_prints_help():
    proc = run_ros2([], {})
    assert proc.returncode == 0, proc.stderr
    assert 'list' in proc.stdout and 'codes' in proc.stdout and 'diff' in proc.stdout
    assert 'doctor' in proc.stdout and 'check' in proc.stdout and 'advise' in proc.stdout


def test_rmw_error_only_for_another_middleware(monkeypatch):
    for ok in ('rmw_fastrtps_cpp', 'rmw_fastrtps_dynamic_cpp'):
        monkeypatch.setenv('RMW_IMPLEMENTATION', ok)
        assert rmw_error() is None, ok
    monkeypatch.delenv('RMW_IMPLEMENTATION', raising=False)
    assert rmw_error() is None, 'unset: the binary asks the RMW layer'
    monkeypatch.setenv('RMW_IMPLEMENTATION', 'rmw_cyclonedds_cpp')
    msg = rmw_error()
    assert msg.startswith('ros2 transport: RMW is rmw_cyclonedds_cpp;'), msg
    assert 'RMW_IMPLEMENTATION=rmw_fastrtps_cpp' in msg


def test_other_rmw_stops_list_before_the_binary(monkeypatch, capsys):
    # In-process: `ros2 transport` itself imports rclpy, whose rcl load-time check exits 1
    # for an RMW that is not installed (the CI image has only rmw_fastrtps_cpp), so the
    # verb's own check is reached only for an installed other middleware; call it directly.
    monkeypatch.setenv('RMW_IMPLEMENTATION', 'rmw_cyclonedds_cpp')
    monkeypatch.setenv(BINARY_ENV, '/nonexistent/transport_viz')
    rc = ListVerb().main(args=parse([]))
    assert rc == 1
    err = capsys.readouterr().err
    assert err.startswith('ros2 transport: RMW is rmw_cyclonedds_cpp;'), err
    assert 'not found' not in err, 'stopped before the binary was even looked up'


def test_missing_binary_is_reported():
    proc = run_ros2(['list'], {BINARY_ENV: '/nonexistent/transport_viz'})
    assert proc.returncode == 1
    assert 'cannot run' in proc.stderr

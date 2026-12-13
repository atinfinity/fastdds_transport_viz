# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The child process: its documents, its end, and that none is left behind."""
import json
import pathlib
import sys
import time

from fastdds_transport_viz_cli.api import find_binary
import need_qt as qt
import pytest
from rqt_fastdds_transport_viz import model
from rqt_fastdds_transport_viz import runner as module
from rqt_fastdds_transport_viz.runner import arguments
from rqt_fastdds_transport_viz.runner import Doctor
from rqt_fastdds_transport_viz.runner import Runner

assert qt.APP                   # QProcess needs an application


@pytest.fixture
def child(tmp_path, monkeypatch):
    """Return a function that makes the runner start a script instead of transport_viz."""
    def use(source):
        path = tmp_path / 'fake_transport_viz'
        path.write_text(
            f'#!{sys.executable}\nimport json, os, signal, sys, time\n'
            'def out(x):\n    sys.stdout.write(x)\n    sys.stdout.flush()\n' + source)
        path.chmod(0o755)
        monkeypatch.setenv('TRANSPORT_VIZ_BINARY', str(path))

    monkeypatch.setenv('RMW_IMPLEMENTATION', 'rmw_fastrtps_cpp')
    return use


@pytest.fixture
def seen():
    """Return a runner and what it emitted."""
    r = Runner()
    r.got, r.bad, r.why = [], [], []
    r.documents.connect(lambda d, bad: (r.got.extend(d), r.bad.append(bad)))
    r.stopped.connect(r.why.append)
    yield r
    r.stop()


def test_arguments():
    assert arguments() == ['--watch', '--json', '--interval', '2']
    assert arguments(0, True, True, 5) == [
        '--watch', '--json', '--interval', '5', '--domain', '0', '--stats', '--all']


def test_documents(child, seen):
    child('out(json.dumps(sys.argv[1:]) + "\\n" + \'{"a"\')\ntime.sleep(0.2)\n'
          'out(":1}\\n\\n{\\"b\\":2}\\n[")\ntime.sleep(60)')
    seen.start(['--watch'])
    qt.wait_until(lambda: len(seen.got) == 3)
    assert seen.got == [['--watch'], {'a': 1}, {'b': 2}]
    assert seen.running and not seen.why and sum(seen.bad) == 0


def test_a_character_over_two_reads(child, seen):
    child('b = sys.stdout.buffer\nb.write(b\'"\\xe3\\x81\'); b.flush(); time.sleep(0.2)\n'
          'b.write(b\'\\x82"\\n\'); b.flush(); time.sleep(60)')
    seen.start([])
    qt.wait_until(lambda: seen.got)
    assert seen.got == ['\u3042']


def test_lines_that_are_no_document(child, seen):
    child('out("no\\n{}\\n" + "[" * 100000 + "\\n\\xff\\n{}\\n")\ntime.sleep(60)')
    seen.start([])
    qt.wait_until(lambda: len(seen.got) == 2)
    assert sum(seen.bad) == 3
    assert seen.running


def test_the_end_says_why(child, seen):
    child('sys.stderr.write("x" * 5000 + " cannot join")\nsys.exit(3)')
    seen.start([])
    qt.wait_until(lambda: seen.why)
    (why,) = seen.why
    assert why.startswith('transport_viz exited with 3: xxx')
    assert why.endswith('cannot join') and len(why) < 2100
    assert not seen.running


def test_the_last_document_of_a_child_that_ends(child, seen):
    child('out("{}\\n")')
    seen.start([])
    qt.wait_until(lambda: seen.why)
    assert seen.got == [{}]
    assert seen.why == ['transport_viz exited with 0']


def test_a_crash(child, seen):
    child('os.kill(os.getpid(), signal.SIGKILL)')
    seen.start([])
    qt.wait_until(lambda: seen.why)
    assert seen.why == ['transport_viz crashed']


def test_not_executable(child, seen, tmp_path):
    child('')
    (tmp_path / 'fake_transport_viz').chmod(0o644)
    seen.start([])
    qt.wait_until(lambda: seen.why)
    assert len(seen.why) == 1
    assert not seen.running


def test_an_rmw_the_binary_does_not_start_on(child, seen, monkeypatch):
    child('')
    monkeypatch.setenv('RMW_IMPLEMENTATION', 'rmw_cyclonedds_cpp')
    seen.start([])
    assert 'rmw_cyclonedds_cpp' in seen.why[0]
    assert not seen.running


def test_no_binary(seen, monkeypatch):
    monkeypatch.setattr(module, 'rmw_error', lambda: None)
    monkeypatch.setattr(module, 'find_binary', lambda: None)
    seen.start([])
    assert 'cannot find transport_viz' in seen.why[0]


def test_stop(child, seen):
    child('out("{}\\n")\ntime.sleep(60)')
    seen.start([])
    qt.wait_until(lambda: seen.got)
    pid = seen.pid
    seen.stop()
    assert qt.gone(pid)
    assert not seen.running and seen.pid == 0
    qt.APP.processEvents()
    assert seen.why == []
    seen.stop()


def test_stop_by_force(child, seen, monkeypatch):
    monkeypatch.setattr(module, 'TERM_MS', 300)
    child('signal.signal(signal.SIGTERM, signal.SIG_IGN)\nout("{}\\n")\ntime.sleep(60)')
    seen.start([])
    qt.wait_until(lambda: seen.got)
    pid = seen.pid
    begin = time.monotonic()
    seen.stop()
    assert qt.gone(pid)
    assert time.monotonic() - begin < 2


def test_a_start_replaces_the_child(child, seen):
    child('out(json.dumps(sys.argv[1]) + "\\n" + "[")\ntime.sleep(60)')
    seen.start(['one'])
    qt.wait_until(lambda: seen.got)
    pid = seen.pid
    seen.start(['two'])
    assert qt.gone(pid)
    # and the half line of the first is not put before the second
    qt.wait_until(lambda: len(seen.got) == 2)
    assert seen.got == ['one', 'two'] and sum(seen.bad) == 0


def test_a_receiver_may_stop_the_child(child, seen):
    child('out("{}\\n")\nsys.exit(1)')
    seen.documents.connect(lambda *_: seen.stop())
    seen.start([])
    qt.wait_until(lambda: seen.got)
    for _ in range(20):
        qt.APP.processEvents()
    assert seen.why == [] and not seen.running


def test_a_line_without_an_end(child, seen, monkeypatch):
    monkeypatch.setattr(module, 'MAX_LINE', 100000)
    child('out("{}\\n")\nwhile True:\n    out("x" * 10000)')
    seen.start([])
    qt.wait_until(lambda: seen.why)
    assert 'more than 100000 bytes' in seen.why[0]
    assert not seen.running and seen.got == [{}]


def test_no_input(child, seen):
    child('out(json.dumps(sys.stdin.read()) + "\\n")\ntime.sleep(60)')
    seen.start([])
    qt.wait_until(lambda: seen.got)
    assert seen.got == ['']


@pytest.fixture
def doctor():
    """Return a doctor and what it reported."""
    d = Doctor()
    d.got = []
    d.reported.connect(lambda report, why: d.got.append((report, why)))
    yield d
    d.stop()


# the child says what it was given
ECHO = 'out(json.dumps({"argv": sys.argv[1:], "document": json.load(sys.stdin)}))\n'


def test_doctor(child, doctor):
    child(ECHO)
    doctor.report({'topics': [], 'name': '\u3042\x00'})
    assert doctor.running
    qt.wait_until(lambda: doctor.got)
    assert doctor.got == [({
        'argv': ['doctor', '--json', '--all', '-'],
        'document': {'topics': [], 'name': '\u3042\x00'}}, '')]
    assert not doctor.running


@pytest.mark.parametrize('code', [1, 2])
def test_the_verdict_of_doctor_is_no_failure(child, doctor, code):
    child(f'out("[]")\nsys.stderr.write("a note")\nsys.exit({code})')
    doctor.report({})
    qt.wait_until(lambda: doctor.got)
    assert doctor.got == [([], '')]


def test_doctor_says_why_there_is_no_report(child, doctor):
    child('out("{}")\nsys.stderr.write("x" * 5000 + " not valid JSON")\nsys.exit(3)')
    doctor.report({})
    qt.wait_until(lambda: doctor.got)
    ((report, why),) = doctor.got
    assert report is None and why.startswith('transport_viz doctor exited with 3: xxx')
    assert why.endswith('not valid JSON') and len(why) < 2100


def test_doctor_that_prints_no_report(child, doctor):
    child('out("{")')
    doctor.report({})
    qt.wait_until(lambda: doctor.got)
    assert doctor.got == [(None, 'transport_viz doctor printed no report')]


def test_doctor_that_prints_no_report_says_what_the_child_said(child, doctor):
    # as a binary without doctor does
    child('out("Usage: transport_viz [options]")\n'
          'sys.stderr.write("unknown command: doctor\\n")\nsys.exit(2)')
    doctor.report({})
    qt.wait_until(lambda: doctor.got)
    assert doctor.got == [
        (None, 'transport_viz doctor printed no report: unknown command: doctor')]


def test_what_doctor_keeps_of_stderr_is_bounded(child, doctor, tmp_path):
    child('for _ in range(300):\n    sys.stderr.write("x" * 10000)\n    sys.stderr.flush()\n'
          f'open({str(tmp_path / "said")!r}, "w").close()\n'
          'time.sleep(1)\nsys.stderr.write(" the end")\nsys.exit(3)')
    doctor.report({})
    # all of it was read, and the child has not ended
    qt.wait_until(lambda: (tmp_path / 'said').exists())
    for _ in range(20):
        qt.APP.processEvents()
        time.sleep(0.005)
    assert doctor.running and doctor.got == []
    assert len(doctor._stderr) == module.MAX_STDERR
    qt.wait_until(lambda: doctor.got)
    ((report, why),) = doctor.got
    assert report is None and why.startswith('transport_viz doctor exited with 3: xxx')
    assert why.endswith('x the end') and len(why) < 2100


@pytest.mark.parametrize('value', [float('nan'), float('inf'), -float('inf')])
def test_doctor_is_not_given_what_is_no_json(child, doctor, tmp_path, value):
    child(f'open({str(tmp_path / "ran")!r}, "w").close()\n' + ECHO)
    doctor.report({'topics': [{'latency_s': value}]})
    assert doctor.got == [
        (None, 'no report: the document has a NaN or an Infinity, which is no JSON')]
    assert not doctor.running and not (tmp_path / 'ran').exists()
    # and the next one is reported
    doctor.report({'topics': [1.5]})
    qt.wait_until(lambda: len(doctor.got) == 2)
    assert doctor.got[1][0]['document'] == {'topics': [1.5]}


def test_doctor_does_not_write_what_is_no_document(child, doctor):
    child(ECHO)
    doctor.report({'x': object()})
    assert doctor.got == [(None, 'cannot write the document')]


def test_doctor_that_does_not_end(child, doctor, monkeypatch, tmp_path):
    monkeypatch.setattr(module, 'DOCTOR_MS', 300)
    child(f'n = len(sys.stdin.read())\nif n < 10:\n'
          f'    open({str(tmp_path / "pid")!r}, "w").write(str(os.getpid()))\n'
          '    time.sleep(60)\nout(json.dumps(n))')
    doctor.report({})
    doctor.report({'waits': True})
    qt.wait_until(lambda: len(doctor.got) == 2)
    assert doctor.got == [(None, 'transport_viz doctor did not end in 0.3 s: stopped'), (15, '')]
    assert qt.gone(int((tmp_path / 'pid').read_text())) and not doctor.running
    # the time of a report that came is over
    time.sleep(0.4)
    for _ in range(20):
        qt.APP.processEvents()
    assert len(doctor.got) == 2


def test_the_time_of_doctor():
    assert module.DOCTOR_MS == 120000


def test_doctor_that_crashes(child, doctor):
    child('os.kill(os.getpid(), signal.SIGKILL)')
    doctor.report({})
    qt.wait_until(lambda: doctor.got)
    assert doctor.got == [(None, 'transport_viz doctor crashed')]


def test_doctor_that_does_not_read(child, doctor):
    child('out("[1]")')
    doctor.report({'topics': ['x' * 1000] * 5000})
    qt.wait_until(lambda: doctor.got)
    assert doctor.got == [([1], '')]


def test_doctor_without_a_binary(child, doctor, monkeypatch, tmp_path):
    monkeypatch.setattr(module, 'find_binary', lambda: None)
    doctor.report({})
    assert doctor.got == [(None, 'cannot find transport_viz: is the workspace sourced?')]
    monkeypatch.undo()
    child('')
    (tmp_path / 'fake_transport_viz').chmod(0o644)
    doctor.report({})
    qt.wait_until(lambda: len(doctor.got) == 2)
    assert doctor.got[1][0] is None and doctor.got[1][1].startswith('cannot run ')
    assert not doctor.running


def test_only_the_latest_document_waits_for_doctor(child, doctor):
    child('time.sleep(0.3)\n' + ECHO)
    for number in range(4):
        doctor.report({'number': number})
    qt.wait_until(lambda: len(doctor.got) == 2)
    for _ in range(20):
        qt.APP.processEvents()
    assert [report['document']['number'] for report, _ in doctor.got] == [0, 3]
    assert not doctor.running


def test_a_receiver_may_ask_doctor_again(child, doctor):
    child(ECHO)
    doctor.reported.connect(
        lambda report, _: report['document'] < 2 and doctor.report(report['document'] + 1))
    doctor.report(0)
    qt.wait_until(lambda: len(doctor.got) == 3)
    assert [report['document'] for report, _ in doctor.got] == [0, 1, 2]


def test_a_report_without_an_end(child, doctor, monkeypatch):
    monkeypatch.setattr(module, 'MAX_LINE', 100000)
    child('while True:\n    out("x" * 10000)')
    doctor.report({})
    qt.wait_until(lambda: doctor.got)
    assert doctor.got == [(None, 'a report of more than 100000 bytes')]
    assert not doctor.running


def test_doctor_stop(child, doctor, tmp_path):
    child(f'open({str(tmp_path / "pid")!r}, "w").write(str(os.getpid()))\ntime.sleep(60)')
    doctor.report({})
    doctor.report({'waits': True})
    qt.wait_until(lambda: (tmp_path / 'pid').exists() and (tmp_path / 'pid').read_text())
    pid = int((tmp_path / 'pid').read_text())
    doctor.stop()
    assert qt.gone(pid) and not doctor.running
    for _ in range(20):
        qt.APP.processEvents()
    assert doctor.got == []
    doctor.stop()


SAMPLE = pathlib.Path(__file__).resolve().parents[3] / 'web' / 'sample' / 'sample.json'


@pytest.mark.skipif(
    not (SAMPLE.is_file() and find_binary()), reason='no transport_viz or no web/sample here')
def test_the_doctor_of_the_binary(doctor):
    """What the real ``transport_viz doctor`` says of a document on its stdin."""
    doctor.report(json.loads(SAMPLE.read_text()))
    qt.wait_until(lambda: doctor.got)
    ((report, why),) = doctor.got
    assert why == ''
    problems, summary = model.report(report)
    assert summary == 'worst: warning | 0 errors, 3 warnings, 12 info | 28 pairs, 4 topics'
    assert [(p.severity, p.code, p.pairs, p.topics) for p in problems[:3]] == [
        ('warning', 'reader-no-shm-locator', '6', '2'),
        ('warning', 'writer-no-shm-locator', '5', '1'),
        ('warning', 'shm-stale-files', '0', '0')]
    lines = problems[0].detail.splitlines()
    assert lines[0] == 'reader-no-shm-locator [warning]'
    assert lines[2].startswith('    fix: Enable SHM on the reader')
    assert lines[4:] == ['pairs: 6, topics: 2', '    /chatter', '    /parameter_events']

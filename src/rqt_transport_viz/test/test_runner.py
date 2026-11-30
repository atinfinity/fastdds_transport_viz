# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The child process: its documents, its end, and that none is left behind."""
import sys
import time

import need_qt as qt
import pytest
from rqt_transport_viz import runner as module
from rqt_transport_viz.runner import arguments
from rqt_transport_viz.runner import Runner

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

# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""`ros2 transport bag`: what it writes is read back with rosbag2; no DDS."""
import argparse
import json
import os
import pathlib
import signal
import subprocess
import sys
import time

import pytest
from rclpy.serialization import deserialize_message
from ros2transport import bag
from ros2transport.verb.bag import BagVerb
from ros2transport.verb.bag import seconds
import rosbag2_py
from std_msgs.msg import String

T0 = 1790005520                 # 2026-09-21T15:45:20Z
NS = 10 ** 9


def line(second=0, **kwargs):
    at = f'2026-09-21T15:45:{20 + second}Z'
    return json.dumps({'schema_version': 1, 'observed_at': at, 'topics': [], **kwargs})


def arguments(*argv):
    parser = argparse.ArgumentParser()
    BagVerb().add_arguments(parser, 'ros2 transport')
    return parser.parse_args(list(argv))


@pytest.fixture(autouse=True)
def handlers():
    """Restore the handlers that the verb sets."""
    numbers = (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)
    before = [signal.getsignal(n) for n in numbers]
    yield
    for number, handler in zip(numbers, before):
        signal.signal(number, handler)


def run(*argv):
    return BagVerb().main(args=arguments(*map(str, argv)))


def read(directory):
    reader = rosbag2_py.SequentialReader()
    reader.open(rosbag2_py.StorageOptions(uri=str(directory)),
                rosbag2_py.ConverterOptions('cdr', 'cdr'))
    topics = {t.name: t.type for t in reader.get_all_topics_and_types()}
    messages = []
    while reader.has_next():
        topic, data, stamp = reader.read_next()
        messages.append((topic, deserialize_message(data, String).data, stamp))
    return topics, messages


@pytest.fixture
def recording(tmp_path):
    def write(*lines):
        path = tmp_path / 'rec.jsonl'
        path.write_text('\n'.join(lines))
        return path
    return write


def sample():
    for root in (os.environ.get('FTV_WEB_DIR'), *pathlib.Path(__file__).resolve().parents):
        path = pathlib.Path(root or '/nonexistent') / 'web' / 'sample' / 'recording.jsonl'
        if path.is_file():
            return path
    pytest.skip('web/sample/recording.jsonl is not here')


@pytest.mark.parametrize('observed_at, stamp', [
    ('2026-09-21T15:45:20Z', T0 * NS),
    ('2026-09-21T17:45:20+02:00', T0 * NS),
    ('2026-09-21T15:45:20.250000Z', T0 * NS + NS // 4),
    ('1969-12-31T23:59:59Z', -NS),
    ('2026-09-21T15:45:20', None),      # whose time?
    ('yesterday', None), ('', None), (5, None), (None, None),
])
def test_the_stamp_is_observed_at(observed_at, stamp):
    assert bag.document_stamp(line(observed_at=observed_at)) == stamp


@pytest.mark.parametrize('observed_at_ns, stamp', [
    (T0 * NS + 123456789, T0 * NS + 123456789),
    (0, 0), (bag.MAX_STAMP, bag.MAX_STAMP),
    # anything else is not a time in ns: the observed_at counts
    (None, T0 * NS), (str(T0 * NS + 1), T0 * NS), (True, T0 * NS), (-1, T0 * NS),
    (bag.MAX_STAMP + 1, T0 * NS), (float(T0 * NS), T0 * NS),
])
def test_the_stamp_is_observed_at_ns_where_it_is_there(observed_at_ns, stamp):   # #319
    assert bag.document_stamp(line(observed_at_ns=observed_at_ns)) == stamp


@pytest.mark.parametrize('not_a_document', [
    '[ros2run]: Interrupt', '{"schema_version": 1', '[]', '1', 'null', '{}', '[' * 100000,
    line(schema_version=2), line(topics=None), line(topics={}),
    json.dumps({'schema_version': 1, 'topics': []}),
])
def test_no_document(not_a_document):
    assert bag.document_stamp(not_a_document) is None


def test_the_order_of_documents_of_one_second_is_kept():
    stamps = bag.Stamps()
    assert [stamps.place(s * NS) for s in (5, 5, 5, 6)] == [5 * NS, 5 * NS + 1, 5 * NS + 2, 6 * NS]
    assert stamps.backwards == 0


def test_a_stamp_1_ns_later_stays_after_equal_ones():   # #319
    stamps = bag.Stamps()
    assert [stamps.place(s) for s in (5, 5, 6, 9)] == [5, 6, 7, 9]
    assert stamps.backwards == 0


def test_a_clock_that_went_back_is_counted_and_not_hidden():
    stamps = bag.Stamps()
    assert [stamps.place(s * NS) for s in (5, 3, 4)] == [5 * NS, 3 * NS, 4 * NS]
    assert stamps.backwards == 1


def test_a_stamp_a_bag_cannot_have():
    stamps = bag.Stamps(-10 * NS)
    assert [stamps.place(s * NS) for s in (5, 2 ** 40, 11)] == [None, None, NS]


def test_seconds():
    assert seconds('1.5') == 1500000000
    assert seconds('-0.25') == -250000000
    for value in ('nan', 'inf', '-inf', 'x', ''):
        with pytest.raises(argparse.ArgumentTypeError):
            seconds(value)


def test_the_sample_recording(tmp_path, capsys):
    lines = sample().read_text().splitlines()
    assert run(sample(), '-o', tmp_path / 'bag') == 0
    topics, messages = read(tmp_path / 'bag')
    assert topics == {'/transport_viz/document': 'std_msgs/msg/String'}
    assert [m[1] for m in messages] == lines
    assert [m[2] for m in messages] == [(T0 + i) * NS for i in range(25)]
    captured = capsys.readouterr()
    assert captured.out == ''
    assert (f"documents written to {tmp_path / 'bag'}: 25 "
            '(2026-09-21T15:45:20Z .. 2026-09-21T15:45:44Z)') in captured.err
    assert 'skipped' not in captured.err


def test_options(tmp_path, recording):
    path = recording(line(0, note='é'))
    assert run(path, '-o', tmp_path / 'bag', '--topic', '/a/b', '--time-offset', '-1.5',
               '--storage', 'sqlite3') == 0
    topics, messages = read(tmp_path / 'bag')
    assert topics == {'/a/b': 'std_msgs/msg/String'}
    assert messages == [('/a/b', line(0, note='é'), (T0 - 2) * NS + NS // 2)]


def test_other_lines_are_skipped_and_counted(tmp_path, recording, capsys):
    path = recording('[ros2run]: x', line(0), '', line(1), line(2)[:-5])
    assert run(path, '-o', tmp_path / 'bag') == 0
    assert [m[1] for m in read(tmp_path / 'bag')[1]] == [line(0), line(1)]
    assert 'lines skipped (not a document): 2' in capsys.readouterr().err


def test_bytes_that_are_no_text(tmp_path, capsys):
    path = tmp_path / 'rec.jsonl'
    path.write_bytes(
        line(0).encode() + b'\n\xff\xfe\n' + line(1)[:-1].encode() + b', "\xff": 1}\n')
    assert run(path, '-o', tmp_path / 'bag') == 0
    assert 'lines skipped (not a document): 2' in capsys.readouterr().err
    assert len(read(tmp_path / 'bag')[1]) == 1


def test_documents_of_one_second_in_the_order_of_their_ns(tmp_path, recording, capsys):   # #319
    # documents of before #319 (whole seconds) before those of after it
    lines = (line(0), line(0, observed_at_ns=T0 * NS + 250000000),
             line(0, observed_at_ns=T0 * NS + 750000000), line(1),
             line(1, observed_at_ns=(T0 + 1) * NS + 1))
    assert run(recording(*lines), '-o', tmp_path / 'bag') == 0
    assert 'older than' not in capsys.readouterr().err
    assert read(tmp_path / 'bag')[1] == [
        ('/transport_viz/document', lines[0], T0 * NS),
        ('/transport_viz/document', lines[1], T0 * NS + 250000000),
        ('/transport_viz/document', lines[2], T0 * NS + 750000000),
        ('/transport_viz/document', lines[3], (T0 + 1) * NS),
        ('/transport_viz/document', lines[4], (T0 + 1) * NS + 1)]


def test_documents_older_than_the_one_before(tmp_path, recording, capsys):
    assert run(recording(line(5), line(3)), '-o', tmp_path / 'bag') == 0
    assert 'documents older than the one before them: 1' in capsys.readouterr().err
    assert len(read(tmp_path / 'bag')[1]) == 2


def test_no_bag_without_a_document(tmp_path, recording, capsys):
    path = recording('nothing')
    assert run(path, '-o', tmp_path / 'bag') == 1
    assert f'no document in {path}' in capsys.readouterr().err
    assert not (tmp_path / 'bag').exists()


def test_no_such_recording(tmp_path, capsys):
    assert run(tmp_path / 'no', '-o', tmp_path / 'bag') == 1
    assert f"cannot read {tmp_path / 'no'}: No such file" in capsys.readouterr().err


def test_an_existing_directory_is_left_alone(tmp_path, recording, capsys):
    (tmp_path / 'bag').mkdir()
    assert run(recording(line()), '-o', tmp_path / 'bag') == 1
    assert 'already exists' in capsys.readouterr().err
    assert list((tmp_path / 'bag').iterdir()) == []


@pytest.mark.parametrize('option, value', [
    ('--storage', 'no_such_storage'), ('--storage-preset-profile', 'no_such_preset')])
def test_a_storage_rosbag2_refuses(tmp_path, recording, capsys, option, value):
    assert run(recording(line()), '-o', tmp_path / 'bag', option, value) == 1
    err = capsys.readouterr().err
    assert 'cannot open the bag with' in err
    assert value in err
    assert not (tmp_path / 'bag').exists()


def test_a_bad_topic(tmp_path, recording, capsys):
    assert run(recording(line()), '-o', tmp_path / 'bag', '--topic', 'a b') == 1
    assert '--topic a b: ' in capsys.readouterr().err
    assert not (tmp_path / 'bag').exists()


def test_without_rosbag2(tmp_path, recording, capsys, monkeypatch):
    monkeypatch.setitem(sys.modules, 'rosbag2_py', None)
    assert run(recording(line()), '-o', tmp_path / 'bag') == 1
    assert 'rosbag2 is not installed' in capsys.readouterr().err


def test_times_a_bag_cannot_have(tmp_path, recording, capsys):
    path = recording(line(0), line(1))
    assert run(path, '-o', tmp_path / 'bag', '--time-offset=-9e9') == 1
    err = capsys.readouterr().err
    assert 'a time that a bag cannot have): 2' in err
    assert 'no document' not in err and 'not a document' not in err
    assert not (tmp_path / 'bag').exists()


def test_a_recording_that_is_no_regular_file(tmp_path, capsys):
    os.mkfifo(tmp_path / 'fifo')
    child = subprocess.Popen(['sh', '-c', f"echo '{line(0)}' > {tmp_path / 'fifo'}"])
    assert run(tmp_path / 'fifo', '-o', tmp_path / 'bag') == 0
    assert child.wait(timeout=60) == 0
    assert len(read(tmp_path / 'bag')[1]) == 1
    assert run(tmp_path, '-o', tmp_path / 'other') == 1
    assert f'cannot read {tmp_path}: Is a directory' in capsys.readouterr().err


def test_a_slash_after_the_directory(tmp_path, recording):
    assert run(recording(line()), '-o', f"{tmp_path / 'bag'}/") == 0
    names = sorted(p.name for p in (tmp_path / 'bag').iterdir())
    assert names[-1] == 'metadata.yaml'
    assert 'bag' in names[0]


def test_stdin_is_closed(tmp_path, capsys, monkeypatch):
    monkeypatch.setattr(sys, 'stdin', None)
    assert run('-', '-o', tmp_path / 'bag') == 1
    assert 'stdin is closed' in capsys.readouterr().err


@pytest.mark.parametrize('kept, message', [
    (1, 'has 1 of 2 documents'), (0, 'cannot be read back')])
def test_a_bag_that_rosbag2_did_not_complete(
        tmp_path, recording, capsys, monkeypatch, kept, message):
    close, written = bag.Writer.close, bag.Writer.write

    def broken_close(self):
        close(self)
        if not kept and os.path.isdir(self._directory):
            for path in pathlib.Path(self._directory).iterdir():
                path.write_bytes(b'')

    def lossy_write(self, text, stamp):
        if not kept or stamp == T0 * NS:
            written(self, text, stamp)

    monkeypatch.setattr(bag.Writer, 'close', broken_close)
    monkeypatch.setattr(bag.Writer, 'write', lossy_write)
    assert run(recording(line(0), line(1)), '-o', tmp_path / 'bag') == 1
    err = capsys.readouterr().err
    assert message in err
    assert 'documents written' not in err


def test_a_signal_while_the_bag_is_opened(tmp_path, recording, capsys, monkeypatch):
    opened = bag.Writer._open

    def interrupted_open(self):
        os.kill(os.getpid(), signal.SIGTERM)
        opened(self)

    monkeypatch.setattr(bag.Writer, '_open', interrupted_open)
    assert run(recording(line(0), line(1)), '-o', tmp_path / 'bag') == 1
    assert [m[1] for m in read(tmp_path / 'bag')[1]] == [line(0)]
    assert 'interrupted: the rest' in capsys.readouterr().err


def test_an_ignored_signal_stays_ignored():
    signal.signal(signal.SIGHUP, signal.SIG_IGN)
    interrupt = bag.Interrupt()
    interrupt.install()
    assert signal.getsignal(signal.SIGHUP) == signal.SIG_IGN
    assert list(interrupt.lines([b'a', b'b'])) == [b'a', b'b']
    os.kill(os.getpid(), signal.SIGTERM)
    assert interrupt.asked and list(interrupt.lines([b'a'])) == []


def test_a_signal_while_a_fifo_has_no_writer(tmp_path):
    os.mkfifo(tmp_path / 'fifo')
    child = subprocess.Popen(
        [sys.executable, '-c', SCRIPT.replace("'-'", 'sys.argv[2]'),
         str(tmp_path / 'bag'), str(tmp_path / 'fifo')], stderr=subprocess.PIPE, text=True)
    try:
        # the handler is set when SIGTERM is among the caught signals
        end = time.monotonic() + 60
        mask = 1 << (signal.SIGTERM - 1)
        while True:
            status = pathlib.Path(f'/proc/{child.pid}/status').read_text()
            if int(status.split('SigCgt:')[1].split()[0], 16) & mask:
                break
            assert time.monotonic() < end and child.poll() is None
            time.sleep(0.05)
        child.send_signal(signal.SIGTERM)
        _, err = child.communicate(timeout=60)
    finally:
        child.kill()
        child.wait()
    assert child.returncode == 1
    assert 'interrupted before there was a document' in err


SCRIPT = ('import sys; from ros2transport.bag import run; '
          "sys.exit(run('-', sys.argv[1], '/d', '', '', 0))")


def start(directory):
    return subprocess.Popen(
        [sys.executable, '-c', SCRIPT, str(directory)], stdin=subprocess.PIPE,
        stderr=subprocess.PIPE, text=True)


def test_stdin(tmp_path):
    child = start(tmp_path / 'bag')
    _, err = child.communicate(line(0) + '\n' + line(1) + '\n', timeout=60)
    assert child.returncode == 0, err
    assert [m[1] for m in read(tmp_path / 'bag')[1]] == [line(0), line(1)]


@pytest.mark.parametrize('number', [signal.SIGINT, signal.SIGTERM])
def test_a_signal_completes_the_bag(tmp_path, number):
    child = start(tmp_path / 'bag')
    try:
        child.stdin.write(line(0) + '\n')
        child.stdin.flush()
        end = time.monotonic() + 60
        # the directory appears while the bag is opened; a line may still be on its way
        while not (tmp_path / 'bag').exists():
            assert time.monotonic() < end and child.poll() is None
            time.sleep(0.05)
        time.sleep(1)
        child.send_signal(number)
        err = child.stderr.read()
        assert child.wait(timeout=60) == 0, err
    finally:
        child.kill()
        child.stdin.close()
        child.stderr.close()
        child.wait()
    assert 'documents written' in err and 'bag: 1 (' in err
    assert [m[1] for m in read(tmp_path / 'bag')[1]] == [line(0)]


# --changes-only (#316)

def pair(**kwargs):
    measured = {
        'bytes': 908.0, 'packets': 6, 'delivered_per_s': 1.0, 'transports': ['SHM'],
        'locators': [{'address': '', 'bytes': 908.0, 'kind': 'SHM', 'packets': 6, 'port': 7413}],
        **kwargs.pop('measured', {})}
    return {
        'writer_guid': 'w1', 'reader_guid': 'r1', 'writer_node': '/talker',
        'reader_node': '/listener', 'transport': 'SHM', 'confidence': 'certain',
        'locator': {'address': '', 'kind': 'SHM', 'multicast': False, 'port': 7413},
        'reasons': ['both-shm-locators'], 'warnings': [], 'measured': measured, **kwargs}


def frame(second, *pairs, topic='/chatter', **kwargs):
    return line(second, topics=[{'topic': topic, 'pairs': list(pairs)}], **kwargs)


class Kept:
    """A writer that keeps what it is given."""

    def __init__(self):
        self.lines = []

    def write(self, text, stamp):
        self.lines.append(text)


def kept(*lines, changes_only=True):
    writer = Kept()
    done = bag.convert([text.encode() for text in lines], writer, changes_only=changes_only)
    assert done['written'] == len(writer.lines)
    assert done['unchanged'] == len(lines) - len(writer.lines)
    return writer.lines


def test_changes_only_of_the_sample_recording(tmp_path, capsys):
    # its pair goes at :25 and :35 and is back a second later: the `changes` of the documents
    lines = sample().read_text().splitlines()
    changed = [i for i, text in enumerate(lines) if any(
        json.loads(text)['changes'][k] for k in ('added_pairs', 'changed_pairs', 'removed_pairs'))]
    assert changed == [5, 6, 15, 16]
    assert run(sample(), '-o', tmp_path / 'bag', '--changes-only') == 0
    messages = read(tmp_path / 'bag')[1]
    assert [m[1] for m in messages] == [lines[i] for i in [0] + changed]
    assert [m[2] for m in messages] == [(T0 + i) * NS for i in [0] + changed]
    err = capsys.readouterr().err
    assert 'documents not written (the same pairs as the one written before): 20' in err
    assert (f"documents written to {tmp_path / 'bag'}: 5 "
            '(2026-09-21T15:45:20Z .. 2026-09-21T15:45:36Z)') in err


def test_without_changes_only_every_document_is_written(tmp_path, recording, capsys):
    assert arguments('r', '-o', 'b').changes_only is False
    lines = (frame(0, pair()), frame(1, pair()))
    assert kept(*lines, changes_only=False) == list(lines)
    assert run(recording(*lines), '-o', tmp_path / 'bag') == 0
    assert len(read(tmp_path / 'bag')[1]) == 2
    assert 'not written' not in capsys.readouterr().err


@pytest.mark.parametrize('after', [
    pair(transport='UDPv4'),
    pair(confidence='likely'),
    pair(warnings=['measured-transport-mismatch']),
    pair(locator={'address': '', 'kind': 'SHM', 'multicast': False, 'port': 7414}),
    pair(locator=None),
    pair(measured={'transports': ['SHM', 'UDPv4']}),
    pair(measured={'transports': []}),
    pair(measured={'locators': []}),
    pair(measured={'locators': [
        {'address': '10.0.0.1', 'bytes': 908.0, 'kind': 'UDPv4', 'packets': 6, 'port': 7413}]}),
    pair(reader_guid='r2'),         # the reader was started again
    pair(writer_guid='w2'),
])
def test_a_changed_pair_is_written(after):
    lines = [frame(0, pair()), frame(1, after), frame(2, after)]
    assert kept(*lines) == lines[:2]


@pytest.mark.parametrize('after', [
    pair(measured={'bytes': 1816.0, 'packets': 12, 'delivered_per_s': 2.5}),
    pair(measured={'locators': [
        {'address': '', 'bytes': 9999.0, 'kind': 'SHM', 'packets': 77, 'port': 7413}]}),
    pair(reasons=['same-host-guid']),       # why, not what: not in what --watch compares
    pair(writer_node='/talker2'),           # a name that was resolved later
    pair(locator={'address': '', 'kind': 'SHM', 'multicast': True, 'port': 7413}),
])
def test_what_differs_in_every_document_is_no_change(after):
    lines = [frame(0, pair()), frame(1, after, observed_at_ns=(T0 + 1) * NS + 5, stats={'a': 1})]
    assert kept(*lines) == lines[:1]


def test_pairs_that_come_and_go_are_written():
    one, other = pair(), pair(reader_guid='r2')
    lines = [frame(0), frame(1), frame(2, one), frame(3, one), frame(4, one, other),
             frame(5, other, one), frame(6, other), frame(7), frame(8, one),
             frame(9, one, topic='/other')]
    assert kept(*lines) == [lines[i] for i in (0, 2, 4, 6, 7, 8, 9)]


def test_the_first_document_is_written_also_without_pairs():
    lines = [line(0), line(1), line(2, topics=[{'topic': '/t', 'pairs': []}]),
             line(3, topics=[{'topic': '/t'}])]
    assert kept(*lines) == lines[:1]


def test_a_change_is_against_the_document_written_before():
    # the middle document has a time a bag cannot have: the third is compared with the first
    lines = [frame(5, pair()),
             frame(0, pair(transport='UDPv4'), observed_at='1969-01-01T00:00:00Z'),
             frame(6, pair())]
    writer = Kept()
    done = bag.convert([text.encode() for text in lines], writer, changes_only=True)
    assert writer.lines == lines[:1]
    assert (done['written'], done['out_of_range'], done['unchanged']) == (1, 1, 1)


def test_the_same_two_in_the_other_order_are_a_change():
    # as --watch compares them: the lists of PairState in their order
    shm = {'address': '', 'bytes': 908.0, 'kind': 'SHM', 'packets': 6, 'port': 7413}
    udp = {'address': '10.0.0.1', 'bytes': 1.0, 'kind': 'UDPv4', 'packets': 1, 'port': 7413}
    for measured in ({'transports': ['SHM', 'UDPv4']}, {'locators': [shm, udp]}):
        other = {k: list(reversed(v)) for k, v in measured.items()}
        lines = [frame(0, pair()), frame(1, pair(measured=measured)),
                 frame(2, pair(measured=other)), frame(3, pair(measured=other))]
        assert kept(*lines) == lines[:3]


def test_a_line_that_is_no_document_does_not_reset_the_comparison():
    lines = [frame(0, pair()), 'no json', json.dumps({'schema_version': 2}), frame(1, pair())]
    writer = Kept()
    done = bag.convert([text.encode() for text in lines], writer, changes_only=True)
    assert writer.lines == lines[:1]
    assert (done['written'], done['skipped'], done['unchanged']) == (1, 2, 1)


@pytest.mark.parametrize('topics', [
    [5], [{'topic': '/t', 'pairs': 5}], [{'topic': '/t', 'pairs': [5]}],
    [{'topic': '/t', 'pairs': [{'writer_guid': 'w1'}]}],
    [{'topic': '/t', 'pairs': [pair(), pair(transport='UDPv4')]}],      # which of the two?
    [{'topic': '/t', 'pairs': [dict(pair(), measured=5)]}],
])
def test_pairs_that_are_not_of_the_schema_are_written(topics):
    assert bag.pair_states({'topics': topics}) is None
    lines = [line(0, topics=topics), line(1, topics=topics), line(2), line(3)]
    assert kept(*lines) == lines[:3]

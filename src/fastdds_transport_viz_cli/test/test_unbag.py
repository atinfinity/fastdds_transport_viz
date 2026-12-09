# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""`ros2 transport unbag`: the bags of `ros2 transport bag` and of rosbag2 read back; no DDS."""
import argparse
import errno
import importlib.util
import json
import os
import pathlib
import shutil
import signal
import subprocess
import sys

from ament_index_python import has_resource
from fastdds_transport_viz_cli import unbag
from fastdds_transport_viz_cli.verb.bag import BagVerb
from fastdds_transport_viz_cli.verb.unbag import UnbagVerb
import pytest
from rclpy.serialization import serialize_message
import rosbag2_py
from std_msgs.msg import String
from std_msgs.msg import UInt32

T0 = 1790005520                 # 2026-09-21T15:45:20Z
NS = 10 ** 9
TOPIC = '/transport_viz/document'


def line(second=0, **kwargs):
    at = f'2026-09-21T15:45:{20 + second}Z'
    return json.dumps({'schema_version': 1, 'observed_at': at, 'topics': [], **kwargs})


def arguments(verb, *argv):
    parser = argparse.ArgumentParser()
    verb.add_arguments(parser, 'ros2 transport')
    return parser.parse_args(list(map(str, argv)))


def run(*argv):
    return UnbagVerb().main(args=arguments(UnbagVerb(), *argv))


def to_bag(*argv):
    assert BagVerb().main(args=arguments(BagVerb(), *argv)) == 0


def make(directory, *messages, types=None):
    """Write (topic, message, stamp) into a bag, as any tool of rosbag2 may have."""
    types = types or {TOPIC: 'String'}
    writer = rosbag2_py.SequentialWriter()
    writer.open(rosbag2_py.StorageOptions(uri=str(directory)),
                rosbag2_py.ConverterOptions('cdr', 'cdr'))
    for name, of_type in types.items():
        meta = {'name': name, 'type': f'std_msgs/msg/{of_type}', 'serialization_format': 'cdr'}
        try:
            topic = rosbag2_py.TopicMetadata(**meta)            # Humble
        except TypeError:
            topic = rosbag2_py.TopicMetadata(id=0, **meta)
        writer.create_topic(topic)
    for topic, message, stamp in messages:
        writer.write(topic, serialize_message(message), stamp)
    if hasattr(writer, 'close'):
        writer.close()
    del writer
    return directory


def documents(directory, *lines):
    return make(directory, *(
        (TOPIC, String(data=text), (T0 + i) * NS) for i, text in enumerate(lines)))


def sample():
    for root in pathlib.Path(__file__).resolve().parents:
        path = root / 'web' / 'sample' / 'recording.jsonl'
        if path.is_file():
            return path
    pytest.skip('web/sample/recording.jsonl is not here')


def test_the_sample_recording_comes_back_as_it_was(tmp_path, capsys):
    to_bag(sample(), '-o', tmp_path / 'bag')
    capsys.readouterr()
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 0
    assert (tmp_path / 'rec.jsonl').read_bytes() == sample().read_bytes()
    captured = capsys.readouterr()
    assert captured.out == ''
    assert (f"ros2 transport unbag: documents written to {tmp_path / 'rec.jsonl'}: 25 "
            '(2026-09-21T15:45:20Z .. 2026-09-21T15:45:44Z)') in captured.err
    assert 'skipped' not in captured.err


def test_the_numbers_and_the_time_of_the_bag_are_not_read(tmp_path, capsys):
    to_bag(sample(), '-o', tmp_path / 'bag', '--numeric', '--time-offset', '3600')
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 0
    assert (tmp_path / 'rec.jsonl').read_bytes() == sample().read_bytes()
    # the times are of the documents, not of the bag
    assert '25 (2026-09-21T15:45:20Z .. 2026-09-21T15:45:44Z)' in capsys.readouterr().err


def test_a_bag_of_changes_only_has_fewer_documents(tmp_path, capsys):
    to_bag(sample(), '-o', tmp_path / 'bag', '--changes-only')
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 0
    written = (tmp_path / 'rec.jsonl').read_text().splitlines()
    lines = sample().read_text().splitlines()
    assert 0 < len(written) < len(lines)
    assert [text for text in lines if text in written] == written


def test_stdout(tmp_path, capsys):
    documents(tmp_path / 'bag', line(0, note='é'), line(1))
    assert run(tmp_path / 'bag', '-o', '-') == 0
    captured = capsys.readouterr()
    assert captured.out == line(0, note='é') + '\n' + line(1) + '\n'
    assert 'documents written to stdout: 2' in captured.err


SCRIPT = """
import argparse, sys
from fastdds_transport_viz_cli.verb.unbag import UnbagVerb
parser = argparse.ArgumentParser()
UnbagVerb().add_arguments(parser, 'ros2 transport')
sys.exit(UnbagVerb().main(args=parser.parse_args([sys.argv[1], '-o', '-'])))
"""


def test_stdout_has_the_documents_only(tmp_path):
    # rosbag2 logs what it opens
    to_bag(sample(), '-o', tmp_path / 'bag')
    done = subprocess.run(
        [sys.executable, '-c', SCRIPT, str(tmp_path / 'bag')], capture_output=True, timeout=60)
    assert done.returncode == 0, done.stderr
    assert done.stdout == sample().read_bytes()


def test_a_reader_of_stdout_that_leaves(tmp_path):
    documents(tmp_path / 'bag', *(line(i % 40, note='x' * 4096) for i in range(200)))
    child = subprocess.Popen(
        [sys.executable, '-c', SCRIPT, str(tmp_path / 'bag')], stdout=subprocess.PIPE,
        stderr=subprocess.PIPE)
    child.stdout.readline()
    child.stdout.close()
    err = child.stderr.read().decode()
    child.stderr.close()
    assert child.wait(timeout=60) == 1
    assert 'Traceback' not in err and 'BrokenPipe' not in err
    assert 'documents written' not in err


def test_another_topic(tmp_path, capsys):
    make(tmp_path / 'bag', ('/a/b', String(data=line(0)), 5), ('/c', String(data=line(1)), 6),
         types={'/a/b': 'String', '/c': 'String'})
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl', '--topic', '/a/b') == 0
    assert (tmp_path / 'rec.jsonl').read_text() == line(0) + '\n'


def test_the_order_is_that_of_the_times_in_the_bag(tmp_path, capsys):
    # neither the order in which they were written nor that of the documents' own times
    make(tmp_path / 'bag', (TOPIC, String(data=line(4)), 3), (TOPIC, String(data=line(5)), 1),
         (TOPIC, String(data=line(3)), 2))
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 0
    assert (tmp_path / 'rec.jsonl').read_text().splitlines() == [line(5), line(3), line(4)]
    assert '3 (2026-09-21T15:45:23Z .. 2026-09-21T15:45:25Z)' in capsys.readouterr().err


def test_messages_that_are_no_document_are_skipped_and_counted(tmp_path, capsys):
    # the last but one has a line end in a string, which no JSON has
    documents(tmp_path / 'bag', 'hello', line(0), '', line(1)[:-5], line(2, schema_version=2),
              line(3)[:-1] + ', "note": "a\nb"}', line(1))
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 0
    assert (tmp_path / 'rec.jsonl').read_text() == line(0) + '\n' + line(1) + '\n'
    assert 'messages skipped (not a document): 5' in capsys.readouterr().err


def test_a_document_over_several_lines_is_one_line(tmp_path, capsys):
    document = {'schema_version': 1, 'observed_at': '2026-09-21T15:45:20Z', 'topics': [],
                'note': 'a\nb c'}
    pretty = json.dumps(document, indent=2, ensure_ascii=False)
    documents(tmp_path / 'bag', pretty.replace('\n', '\r\n') + '\n', pretty)
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 0
    written = (tmp_path / 'rec.jsonl').read_bytes().split(b'\n')
    assert len(written) == 3 and written[2] == b''
    assert [json.loads(text) for text in written[:2]] == [document, document]
    assert 'skipped' not in capsys.readouterr().err


def test_stdout_of_a_file_of_sqlite3_has_the_documents_only(tmp_path):
    # the sqlite3 storage of Humble prints "closing." on stdout
    to_bag(sample(), '-o', tmp_path / 'bag', '--storage', 'sqlite3')
    (file,) = (tmp_path / 'bag').glob('*.db3')
    done = subprocess.run(
        [sys.executable, '-c', SCRIPT, str(file)], capture_output=True, timeout=60)
    assert done.returncode == 0, done.stderr
    assert done.stdout == sample().read_bytes()


def test_stdout_of_what_is_no_bag_is_empty(tmp_path):
    done = subprocess.run(
        [sys.executable, '-c', SCRIPT, str(sample())], capture_output=True, timeout=60)
    assert done.returncode == 1
    assert done.stdout == b''
    assert b'ros2 transport unbag: cannot open the bag' in done.stderr


def test_stdout_is_given_back(tmp_path, capfd):
    documents(tmp_path / 'bag', line(0))
    assert run(tmp_path / 'bag', '-o', '-') == 0
    os.write(1, b'after\n')
    assert capfd.readouterr().out == line(0) + '\nafter\n'


def test_a_stdout_that_is_full(tmp_path):
    documents(tmp_path / 'bag', line(0))
    with open('/dev/full', 'wb') as full:
        done = subprocess.run(
            [sys.executable, '-c', SCRIPT, str(tmp_path / 'bag')], stdout=full,
            stderr=subprocess.PIPE, timeout=60)
    assert done.returncode == 1
    err = done.stderr.decode()
    assert 'ros2 transport unbag: cannot write stdout: No space left on device' in err
    assert 'Traceback' not in err and 'Exception ignored' not in err
    assert 'documents written' not in err


def test_a_write_that_fails_names_the_file(tmp_path):
    output = unbag.Output(str(tmp_path / 'rec.jsonl'))
    output._stream = open('/dev/full', 'wb')
    with pytest.raises(unbag.BagError) as raised:
        for _ in range(100):
            output.write('x' * 4096)
        output.close()
    assert str(raised.value) == (
        f"cannot write {tmp_path / 'rec.jsonl'}: No space left on device")


def convert_bag(tmp_path, source, **options):
    """Write the bag again with ``ros2 bag convert``, e.g. compressed."""
    lines = ['output_bags:', f"- uri: {tmp_path / 'converted'}", '  all: true',
             '  all_topics: true']      # Humble, and Jazzy and later
    lines += [f'  {name}: {value}' for name, value in options.items()]
    (tmp_path / 'convert.yaml').write_text('\n'.join(lines) + '\n')
    done = subprocess.run(
        ['ros2', 'bag', 'convert', '-i', str(source), '-o', str(tmp_path / 'convert.yaml')],
        capture_output=True, text=True, timeout=120)
    assert done.returncode == 0, done.stderr
    return tmp_path / 'converted'


@pytest.mark.parametrize('mode', ['message', 'file'])
def test_a_compressed_bag(tmp_path, capsys, mode):
    if shutil.which('ros2') is None or importlib.util.find_spec('ros2bag') is None:
        pytest.skip('ros2 bag is not installed')
    if not has_resource('packages', 'rosbag2_compression_zstd'):
        pytest.skip('rosbag2_compression_zstd is not installed')
    to_bag(sample(), '-o', tmp_path / 'bag')
    compressed = convert_bag(
        tmp_path, tmp_path / 'bag', compression_mode=mode, compression_format='zstd')
    assert f'compression_mode: {mode.upper()}' in (compressed / 'metadata.yaml').read_text()
    assert run(compressed, '-o', tmp_path / 'rec.jsonl') == 0
    assert (tmp_path / 'rec.jsonl').read_bytes() == sample().read_bytes()
    assert 'documents written' in capsys.readouterr().err


@pytest.mark.parametrize('number', [signal.SIGINT, signal.SIGTERM])
def test_a_signal_says_that_the_recording_is_not_whole(tmp_path, capsys, monkeypatch, number):
    class Reader:
        whole = False

        def __init__(self, bag, topic):
            pass

        def __iter__(self):
            yield line(0)
            os.kill(os.getpid(), number)
            yield line(1)

    before = signal.getsignal(number)
    monkeypatch.setattr(unbag, 'Reader', Reader)
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 1
    assert signal.getsignal(number) == before
    assert (tmp_path / 'rec.jsonl').read_text() == line(0) + '\n'
    assert capsys.readouterr().err == (
        'ros2 transport unbag: interrupted\n'
        f"ros2 transport unbag: {tmp_path / 'rec.jsonl'} does not have all of the bag\n")


def kill_at_the_write(monkeypatch, count):
    """Send SIGTERM after the write of the document of this count, before the next read."""
    write, written = unbag.Output.write, []

    def killing(self, text):
        write(self, text)
        written.append(text)
        if len(written) == count:
            os.kill(os.getpid(), signal.SIGTERM)

    monkeypatch.setattr(unbag.Output, 'write', killing)


def test_a_signal_after_the_last_message_leaves_a_whole_recording(tmp_path, capsys, monkeypatch):
    documents(tmp_path / 'bag', line(0), line(1))
    before = signal.getsignal(signal.SIGTERM)
    kill_at_the_write(monkeypatch, 2)
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 0
    assert signal.getsignal(signal.SIGTERM) == before
    assert (tmp_path / 'rec.jsonl').read_text() == line(0) + '\n' + line(1) + '\n'
    err = capsys.readouterr().err
    assert 'interrupted' not in err and 'does not have all' not in err
    assert f"documents written to {tmp_path / 'rec.jsonl'}: 2 " in err


def test_a_signal_before_the_last_message_of_a_bag(tmp_path, capsys, monkeypatch):
    documents(tmp_path / 'bag', line(0), line(1))
    kill_at_the_write(monkeypatch, 1)
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 1
    assert (tmp_path / 'rec.jsonl').read_text() == line(0) + '\n'
    err = capsys.readouterr().err
    assert 'ros2 transport unbag: interrupted\n' in err
    assert f"{tmp_path / 'rec.jsonl'} does not have all of the bag\n" in err


def test_stdout_is_given_back_after_any_exception(tmp_path, capfd, monkeypatch):
    class Reader:
        whole = False

        def __init__(self, bag, topic):
            pass

        def __iter__(self):
            yield line(0)
            raise RuntimeError('unexpected')

    before = signal.getsignal(signal.SIGTERM)
    monkeypatch.setattr(unbag, 'Reader', Reader)
    with pytest.raises(RuntimeError, match='unexpected'):
        run(tmp_path / 'bag', '-o', '-')
    assert signal.getsignal(signal.SIGTERM) == before
    os.write(1, b'after\n')
    captured = capfd.readouterr()
    assert captured.out == line(0) + '\nafter\n'
    assert 'after' not in captured.err


def test_a_file_that_fails_to_close(tmp_path, capsys, monkeypatch):
    class Stream:

        def __init__(self, *args):
            self._file = open(*args)

        def write(self, data):
            return self._file.write(data)

        def flush(self):
            self._file.flush()

        def close(self):
            self._file.close()
            raise OSError(errno.EIO, os.strerror(errno.EIO))

    documents(tmp_path / 'bag', line(0))
    monkeypatch.setattr(unbag, 'open', Stream, raising=False)
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 1
    err = capsys.readouterr().err
    assert (f"ros2 transport unbag: cannot write {tmp_path / 'rec.jsonl'}: "
            'Input/output error\n') in err
    assert 'documents written' not in err


def test_no_recording_without_a_document(tmp_path, capsys):
    documents(tmp_path / 'bag', 'nothing')
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 1
    err = capsys.readouterr().err
    assert 'messages skipped (not a document): 1' in err
    assert f"no document on {TOPIC} in {tmp_path / 'bag'}" in err
    assert not (tmp_path / 'rec.jsonl').exists()


def test_a_topic_without_a_message(tmp_path, capsys):
    make(tmp_path / 'bag', ('/n', UInt32(data=1), 5), types={TOPIC: 'String', '/n': 'UInt32'})
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 1
    assert f"no document on {TOPIC} in {tmp_path / 'bag'}" in capsys.readouterr().err
    assert not (tmp_path / 'rec.jsonl').exists()


def test_a_bag_without_the_topic(tmp_path, capsys):
    make(tmp_path / 'bag', ('/b', String(data=line(0)), 5),
         types={'/b': 'String', '/a': 'String', '/n': 'UInt32'})
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 1
    assert (f"ros2 transport unbag: {tmp_path / 'bag'} has no topic {TOPIC} (--topic), "
            'its topics of std_msgs/msg/String: /a, /b\n') in capsys.readouterr().err
    assert not (tmp_path / 'rec.jsonl').exists()


def test_a_bag_without_a_topic_of_strings(tmp_path, capsys):
    make(tmp_path / 'bag', ('/n', UInt32(data=1), 5), types={'/n': 'UInt32'})
    assert run(tmp_path / 'bag', '-o', '-') == 1
    captured = capsys.readouterr()
    assert (f"{tmp_path / 'bag'} has no topic {TOPIC} (--topic), "
            'it has no topic of std_msgs/msg/String\n') in captured.err
    assert captured.out == ''


def test_a_topic_of_another_type(tmp_path, capsys):
    to_bag(sample(), '-o', tmp_path / 'bag', '--numeric')
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl',
               '--topic', '/transport_viz/warnings') == 1
    assert (f"/transport_viz/warnings of {tmp_path / 'bag'} is of std_msgs/msg/UInt32, "
            'not std_msgs/msg/String') in capsys.readouterr().err
    assert not (tmp_path / 'rec.jsonl').exists()


def test_no_such_bag(tmp_path, capsys):
    assert run(tmp_path / 'no', '-o', tmp_path / 'rec.jsonl') == 1
    assert f"cannot read {tmp_path / 'no'}: No such file" in capsys.readouterr().err


@pytest.mark.parametrize('what', ['directory', 'recording'])
def test_what_is_no_bag(tmp_path, capsys, what):
    path = tmp_path / 'x'
    if what == 'directory':
        path.mkdir()
    else:
        path.write_text(line(0) + '\n')
    assert run(path, '-o', tmp_path / 'rec.jsonl') == 1
    assert f'ros2 transport unbag: cannot open the bag {path}: ' in capsys.readouterr().err
    assert not (tmp_path / 'rec.jsonl').exists()


def test_a_file_of_the_bag_and_a_slash_after_the_directory(tmp_path):
    to_bag(sample(), '-o', tmp_path / 'bag')
    (file,) = [p for p in (tmp_path / 'bag').iterdir() if p.name != 'metadata.yaml']
    assert run(file, '-o', tmp_path / 'a.jsonl') == 0
    assert run(f"{tmp_path / 'bag'}/", '-o', tmp_path / 'b.jsonl') == 0
    assert (tmp_path / 'a.jsonl').read_bytes() == sample().read_bytes()
    assert (tmp_path / 'b.jsonl').read_bytes() == sample().read_bytes()


def test_an_existing_recording_is_left_alone(tmp_path, capsys):
    documents(tmp_path / 'bag', line(0))
    (tmp_path / 'rec.jsonl').write_text('mine')
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 1
    assert f"{tmp_path / 'rec.jsonl'} already exists" in capsys.readouterr().err
    assert (tmp_path / 'rec.jsonl').read_text() == 'mine'


def test_a_recording_that_cannot_be_written(tmp_path, capsys):
    documents(tmp_path / 'bag', line(0))
    assert run(tmp_path / 'bag', '-o', tmp_path / 'no' / 'rec.jsonl') == 1
    assert (f"cannot write {tmp_path / 'no' / 'rec.jsonl'}: No such file"
            in capsys.readouterr().err)


def test_without_rosbag2(tmp_path, capsys, monkeypatch):
    documents(tmp_path / 'bag', line(0))
    monkeypatch.setitem(sys.modules, 'rosbag2_py', None)
    assert run(tmp_path / 'bag', '-o', tmp_path / 'rec.jsonl') == 1
    assert 'rosbag2 is not installed' in capsys.readouterr().err


def test_arguments(capsys):
    args = arguments(UnbagVerb(), 'bag', '-o', '-')
    assert (args.bag, args.output, args.topic) == ('bag', '-', TOPIC)
    for argv in (['bag'], ['-o', 'x'], ['bag', '-o', 'x', '--numeric']):
        with pytest.raises(SystemExit) as raised:
            arguments(UnbagVerb(), *argv)
        assert raised.value.code == 2

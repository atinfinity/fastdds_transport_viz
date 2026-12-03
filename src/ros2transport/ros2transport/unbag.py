# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Write the documents of a rosbag2 bag back as a recording, the other way of ``bag`` (#317).

The messages of one topic of ``std_msgs/msg/String`` are written as JSON Lines, one document per
line and in the order of the bag, which is what the web viewer replays. A line is the ``data`` of
its message as it is: the time of the message in the bag is not used, the document has its own.
The other topics of the bag are not read. rosbag2 is imported only here and in ``bag``.
"""
import os
import sys

from ros2transport.bag import _iso
from ros2transport.bag import BagError
from ros2transport.bag import document_stamp

STRING = 'std_msgs/msg/String'


class Reader:
    """The messages of the document topic of a bag."""

    def __init__(self, bag, topic):
        try:
            import rosbag2_py
            from rclpy.serialization import deserialize_message
            from std_msgs.msg import String
        except ImportError as error:
            distro = os.environ.get('ROS_DISTRO', '<distro>')
            raise BagError(
                f'rosbag2 is not installed ({error}): apt install '
                f'ros-{distro}-rosbag2-py ros-{distro}-rosbag2-storage-default-plugins')
        if not os.path.exists(bag):
            raise BagError(f'cannot read {bag}: No such file or directory')
        reader = rosbag2_py.SequentialReader()
        try:
            reader.open(
                rosbag2_py.StorageOptions(uri=bag),
                rosbag2_py.ConverterOptions('cdr', 'cdr'))
            types = {t.name: t.type for t in reader.get_all_topics_and_types()}
        except (RuntimeError, ValueError) as error:
            raise BagError(f'cannot open the bag {bag}: {error}')
        if topic not in types:
            strings = sorted(name for name, of_type in types.items() if of_type == STRING)
            has = f"its topics of {STRING}: {', '.join(strings)}" if strings else (
                f'it has no topic of {STRING}')
            raise BagError(f'{bag} has no topic {topic} (--topic), {has}')
        if types[topic] != STRING:
            raise BagError(f'{topic} of {bag} is of {types[topic]}, not {STRING}')
        reader.set_filter(rosbag2_py.StorageFilter(topics=[topic]))
        self._reader = reader
        # on Lyrical the old name warns
        self._read = getattr(reader, 'read_next_ext', None) or reader.read_next
        self._deserialize, self._string = deserialize_message, String

    def __iter__(self):
        """Yield the text of each message."""
        try:
            while self._reader.has_next():
                yield self._deserialize(self._read()[1], self._string).data
        except BagError:
            raise
        except Exception as error:      # what a broken bag makes rosbag2 raise differs
            raise BagError(f'cannot read the bag: {error}')


class Output:
    """The recording, a file that appears with the first document, or stdout."""

    def __init__(self, path):
        self._path = path
        self._stream = None

    def write(self, line):
        """Write one document as a line."""
        if self._stream is None:
            if self._path == '-':
                if sys.stdout is None:
                    raise BagError('stdout is closed')
                self._stream = sys.stdout.buffer
            else:
                try:
                    self._stream = open(self._path, 'xb')
                except OSError as error:
                    raise BagError(f'cannot write {self._path}: {error.strerror}')
        self._stream.write(line.encode('utf-8') + b'\n')

    def close(self):
        """Complete the recording."""
        stream, self._stream = self._stream, None
        if stream is None:
            return
        if self._path == '-':
            stream.flush()
        else:
            stream.close()


def convert(messages, output):
    """Write the documents of ``messages`` (str) and return what happened, as a dict."""
    done = {'written': 0, 'skipped': 0, 'first': None, 'last': None}
    for data in messages:
        # a document over several lines is one line again: no JSON has a line end in a string
        line = ' '.join(data.replace('\r', '\n').split('\n')).strip()
        try:
            line.encode('utf-8')
            stamp = document_stamp(line)
        except UnicodeEncodeError:      # half of a surrogate pair, which no file has
            stamp = None
        if stamp is None:
            done['skipped'] += 1
            continue
        output.write(line)
        done['written'] += 1
        done['first'] = stamp if done['first'] is None else min(done['first'], stamp)
        done['last'] = stamp if done['last'] is None else max(done['last'], stamp)
    return done


def _say(message):
    print(f'ros2 transport unbag: {message}', file=sys.stderr)


def _silence_stdout():
    # as python does for SIGPIPE: nothing more is written, and the exit does not complain
    try:
        os.dup2(os.open(os.devnull, os.O_WRONLY), sys.stdout.fileno())
    except (OSError, ValueError, AttributeError):
        pass


def run(bag, path, topic):
    """Convert a bag into a recording at ``path``, or stdout for '-', and return the status."""
    where = 'stdout' if path == '-' else path
    if path != '-' and os.path.lexists(path):
        _say(f'{path} already exists')
        return 1
    bag = bag.rstrip('/') or bag
    output = Output(path)
    done, failed = None, None
    try:
        try:
            done = convert(Reader(bag, topic), output)
        finally:
            output.close()
    except BrokenPipeError:
        _silence_stdout()
        return 1
    except (BagError, OSError) as error:
        failed = error
    except KeyboardInterrupt:
        failed = 'interrupted'
    if failed is not None:
        _say(failed)
        if os.path.lexists(path) and path != '-':
            _say(f'{path} does not have all of the bag')
        return 1
    if done['skipped']:
        _say(f"messages skipped (not a document): {done['skipped']}")
    if not done['written']:
        _say(f'no document on {topic} in {bag}')
        return 1
    _say(f"documents written to {where}: {done['written']} "
         f"({_iso(done['first'])} .. {_iso(done['last'])})")
    return 0

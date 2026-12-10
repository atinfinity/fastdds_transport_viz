# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Write the documents of a rosbag2 bag back as a recording, the other way of ``bag`` (#317).

The messages of one topic of ``std_msgs/msg/String`` are written as JSON Lines, one document per
line and in the order of the times in the bag, which is what the web viewer replays. A line is
the ``data`` of its message as it is: its time in the bag is not written, the document has its
own.
The other topics of the bag are not read. rosbag2 is imported only here and in ``bag``.

A bag that its metadata calls compressed is read with the reader of rosbag2 for those, which
leaves the decompressed files of a bag compressed by file beside the compressed ones.
"""
import contextlib
import ctypes
import os
import sys

from fastdds_transport_viz_cli.bag import _iso
from fastdds_transport_viz_cli.bag import BagError
from fastdds_transport_viz_cli.bag import document_stamp
from fastdds_transport_viz_cli.bag import Interrupt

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
        try:
            compressed = bool(rosbag2_py.Info().read_metadata(bag, '').compression_format)
        except Exception:       # what is no bag: opening it says so
            compressed = False
        # the plain reader does not decompress, and the other takes compressed bags only
        name = 'SequentialCompressionReader' if compressed else 'SequentialReader'
        reader = getattr(rosbag2_py, name)()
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
        self.whole = False      # whether the last message was read

    def __iter__(self):
        """Yield the text of each message."""
        try:
            while self._reader.has_next():
                data = self._deserialize(self._read()[1], self._string).data
                # known before the message is written: a signal after the last one ends nothing
                self.whole = not self._reader.has_next()
                yield data
            self.whole = True
        except Exception as error:      # what a broken bag makes rosbag2 raise differs
            raise BagError(f'cannot read the bag: {error}')


class Output:
    """The recording, a file that appears with the first document, or stdout."""

    def __init__(self, path):
        self._path = path
        self.name = 'stdout' if path == '-' else path
        self._stream = None
        self._stdout = None     # the descriptor of stdout, while it is given to stderr

    def take_stdout(self):
        """
        Keep stdout for the documents: what rosbag2 prints there goes to stderr.

        The sqlite3 storage of Humble prints ``closing.`` on stdout. Nothing is taken from a
        stdout that is no file descriptor, which rosbag2 does not write to either.
        """
        if self._path != '-':
            return
        if sys.stdout is None:
            raise BagError('stdout is closed')
        try:
            sys.stdout.flush()
            fd = sys.stdout.fileno()
            self._stream = os.fdopen(os.dup(fd), 'wb')
        except (OSError, ValueError):       # io.UnsupportedOperation is both
            self._stream = sys.stdout.buffer
            return
        self._stdout = fd
        with contextlib.suppress(OSError):
            os.dup2(2, fd)

    def write(self, line):
        """Write one document as a line."""
        try:
            if self._stream is None:
                self._stream = open(self._path, 'xb')
            self._stream.write(line.encode('utf-8') + b'\n')
        except BrokenPipeError:
            raise
        except OSError as error:
            raise BagError(f'cannot write {self.name}: {error.strerror}')

    def close(self):
        """Complete the recording and give stdout back."""
        stream, self._stream = self._stream, None
        fd, self._stdout = self._stdout, None
        if stream is None:
            return
        error = None
        try:
            stream.flush()
        except OSError as raised:
            error = raised
        finally:
            if fd is not None:
                # what the storage printed is still in the buffer of C, for a pipe or a file
                with contextlib.suppress(Exception):
                    ctypes.CDLL(None).fflush(None)
                os.dup2(stream.fileno(), fd)
            if fd is not None or self._path != '-':
                try:
                    stream.close()
                except OSError as raised:
                    # after a flush that failed this is what it could not write, once more
                    error = error or raised
        if isinstance(error, BrokenPipeError):
            raise error
        if error is not None:
            raise BagError(f'cannot write {self.name}: {error.strerror}')


def convert(messages, output):
    """Write the documents of ``messages`` (str) and return what happened, as a dict."""
    done = {'written': 0, 'skipped': 0, 'first': None, 'last': None}
    for data in messages:
        stamp = document_stamp(data)
        if stamp is None:
            done['skipped'] += 1
            continue
        # a document over several lines is one line again: what is a document has its line
        # ends between its values, a string of JSON has none
        output.write(' '.join(data.replace('\r', '\n').split('\n')).strip())
        done['written'] += 1
        done['first'] = stamp if done['first'] is None else min(done['first'], stamp)
        done['last'] = stamp if done['last'] is None else max(done['last'], stamp)
    return done


def _say(message):
    print(f'ros2 transport unbag: {message}', file=sys.stderr)


def run(bag, path, topic):
    """Convert a bag into a recording at ``path``, or stdout for '-', and return the status."""
    if path != '-' and os.path.lexists(path):
        _say(f'{path} already exists')
        return 1
    bag = bag.rstrip('/') or bag
    output = Output(path)
    # an interrupted conversion still says that the recording is not whole
    interrupt = Interrupt()
    interrupt.install()
    done, failed, left = None, None, False
    reader, whole = None, False
    try:
        output.take_stdout()
        reader = Reader(bag, topic)
        done = convert(interrupt.lines(reader), output)
    except BrokenPipeError:     # the reader of stdout left, e.g. head
        left = True
    except BagError as error:
        failed = str(error)     # not the error: its traceback keeps the reader of the bag
    finally:
        interrupt.restore()
        if reader is not None:
            whole, reader = reader.whole, None
        # the reader is gone, with what its storage prints when it closes. Any other exception
        # goes on from here, and stdout is given back for it as well
        try:
            output.close()
        except BrokenPipeError:
            left = True
        except BagError as error:
            failed = failed or str(error)
    if left:
        return 1
    # a signal after the last message of the bag was read ended nothing
    if failed is None and interrupt.asked and not whole:
        failed = 'interrupted'
    if failed is not None:
        _say(failed)
        if path != '-' and os.path.lexists(path):
            _say(f'{path} does not have all of the bag')
        return 1
    if done['skipped']:
        _say(f"messages skipped (not a document): {done['skipped']}")
    if not done['written']:
        _say(f'no document on {topic} in {bag}')
        return 1
    _say(f"documents written to {output.name}: {done['written']} "
         f"({_iso(done['first'])} .. {_iso(done['last'])})")
    return 0

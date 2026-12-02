# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Write a recording of ``transport_viz --watch --json`` into a rosbag2 bag.

One topic of ``std_msgs/msg/String`` whose ``data`` is a line of the recording, stamped with the
``observed_at_ns`` of its document, or its ``observed_at`` where it has none (before #319). Nothing
is observed or published. rosbag2 is imported only when there is something to write: no other verb
needs it.
"""
import contextlib
import datetime
import json
import os
import signal
import sys

DEFAULT_TOPIC = '/transport_viz/document'
EPOCH = datetime.datetime(1970, 1, 1, tzinfo=datetime.timezone.utc)
NS = 10 ** 9
MAX_STAMP = 2 ** 63 - 1


class BagError(Exception):
    """A message for the user."""


def document_stamp(line):
    """Return the time of a line's document in ns, or None if the line is no document."""
    try:
        document = json.loads(line)
        if not isinstance(document, dict) or document.get('schema_version') != 1:
            return None
        if not isinstance(document.get('topics'), list):
            return None
        ns = document.get('observed_at_ns')
        if type(ns) is int and 0 <= ns <= MAX_STAMP:   # not a bool
            return ns
        # fromisoformat() takes the Z from Python 3.11 only
        at = datetime.datetime.fromisoformat(document['observed_at'].replace('Z', '+00:00'))
        if at.tzinfo is None:
            return None
        return (at - EPOCH) // datetime.timedelta(microseconds=1) * 1000
    except (ValueError, KeyError, TypeError, AttributeError, OverflowError, RecursionError):
        return None


class Stamps:
    """The bag times of the documents, in the order of the recording."""

    def __init__(self, offset_ns=0):
        self._offset = offset_ns
        self._last = None
        self._last_stamp = None
        self.backwards = 0      # documents older than the one before them

    def place(self, stamp):
        """Return the bag time of the next document, or None if a bag cannot have it."""
        at = stamp + self._offset
        if self._last is not None:
            if stamp == self._last_stamp:
                at = self._last + 1     # whole seconds without observed_at_ns: keep the order
            elif stamp < self._last_stamp:
                self.backwards += 1
            else:
                at = max(at, self._last + 1)   # past the +1 of equal ns stamps before it
        if not 0 <= at <= MAX_STAMP:
            return None
        self._last, self._last_stamp = at, stamp
        return at


class Writer:
    """A bag of one topic; its directory appears with the first document."""

    def __init__(self, directory, topic, storage, preset):
        try:
            import rosbag2_py
            from rclpy.exceptions import InvalidTopicNameException
            from rclpy.serialization import serialize_message
            from rclpy.validate_full_topic_name import validate_full_topic_name
            from std_msgs.msg import String
        except ImportError as error:
            distro = os.environ.get('ROS_DISTRO', '<distro>')
            raise BagError(
                f'rosbag2 is not installed ({error}): apt install '
                f'ros-{distro}-rosbag2-py ros-{distro}-rosbag2-storage-default-plugins')
        try:
            validate_full_topic_name(topic)
        except InvalidTopicNameException as error:
            raise BagError(f'--topic {topic}: {error}')
        self._rosbag2 = rosbag2_py
        self._serialize, self._string = serialize_message, String
        self._directory, self._topic = directory, topic
        self._storage, self._preset = storage, preset
        self._writer = None

    def _open(self):
        writer = self._rosbag2.SequentialWriter()
        existed = os.path.isdir(self._directory)
        try:
            writer.open(
                self._rosbag2.StorageOptions(
                    uri=self._directory, storage_id=self._storage,
                    storage_preset_profile=self._preset),
                self._rosbag2.ConverterOptions('cdr', 'cdr'))
        except (RuntimeError, ValueError) as error:
            writer = None       # it may hold the directory
            if not existed:
                with contextlib.suppress(OSError):
                    os.rmdir(self._directory)       # only if empty
            chosen = [f'{name} {value!r}' for name, value in (
                ('storage', self._storage), ('preset', self._preset)) if value]
            what = f" with {' and '.join(chosen)}" if chosen else ''
            raise BagError(f'cannot open the bag{what}: {error}')
        meta = {'name': self._topic, 'type': 'std_msgs/msg/String', 'serialization_format': 'cdr'}
        try:
            topic = self._rosbag2.TopicMetadata(**meta)         # Humble
        except TypeError:
            topic = self._rosbag2.TopicMetadata(id=0, **meta)
        writer.create_topic(topic)
        self._writer = writer

    def write(self, line, stamp):
        """Write one document."""
        try:
            if self._writer is None:
                self._open()
            self._writer.write(self._topic, self._serialize(self._string(data=line)), stamp)
        except RuntimeError as error:
            raise BagError(f'cannot write to the bag: {error}')

    def close(self):
        """Close the bag, which completes its files."""
        writer, self._writer = self._writer, None
        if hasattr(writer, 'close'):    # Humble has none: its destructor does it
            writer.close()

    def count(self):
        """
        Return how many messages the closed bag has.

        rosbag2 does not report every failure to write: on a full disk it goes on (mcap).
        """
        reader = self._rosbag2.SequentialReader()
        reader.open(
            self._rosbag2.StorageOptions(uri=self._directory, storage_id=self._storage),
            self._rosbag2.ConverterOptions('cdr', 'cdr'))
        # on Lyrical the old name warns
        read = getattr(reader, 'read_next_ext', None) or reader.read_next
        count = 0
        while reader.has_next():
            read()
            count += 1
        return count


def _iso(stamp):
    return datetime.datetime.fromtimestamp(
        stamp // NS, datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')


class Interrupt:
    """
    Signals that end the reading, and nothing else.

    A signal that arrives while rosbag2 opens or writes the bag takes effect at the next line, so
    that what is written is what is counted.
    """

    NUMBERS = (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)

    def __init__(self):
        self.asked = False
        self._reading = False
        self._before = {}

    def install(self):
        """Set the handlers, except of the signals that are ignored (nohup)."""
        for number in self.NUMBERS:
            before = signal.getsignal(number)
            if before != signal.SIG_IGN:
                self._before[number] = before
                signal.signal(number, self._handle)

    def ignore(self):
        """Let no signal end what follows."""
        for number in self._before:
            signal.signal(number, signal.SIG_IGN)

    def restore(self):
        """Set the handlers that were there."""
        for number, before in self._before.items():
            signal.signal(number, before)

    def _handle(self, signum, frame):
        self.asked = True
        if self._reading:
            self._reading = False
            raise KeyboardInterrupt

    @contextlib.contextmanager
    def reading(self):
        """Raise KeyboardInterrupt for a signal, also for an earlier one."""
        try:
            self._reading = True
            if self.asked:
                raise KeyboardInterrupt
            yield
        finally:
            self._reading = False

    def lines(self, stream):
        """Yield the lines of a stream until its end or a signal."""
        stream = iter(stream)
        while True:
            try:
                with self.reading():
                    line = next(stream, None)
            except KeyboardInterrupt:
                return
            if line is None:
                return
            yield line


def convert(lines, writer, offset_ns=0):
    """Write the documents of ``lines`` (bytes) and return what happened, as a dict."""
    stamps = Stamps(offset_ns)
    done = {'written': 0, 'skipped': 0, 'out_of_range': 0, 'first': None, 'last': None}
    for raw in lines:
        try:
            line = raw.decode('utf-8').strip()
        except UnicodeDecodeError:
            done['skipped'] += 1
            continue
        if not line:
            continue
        stamp = document_stamp(line)
        if stamp is None:
            done['skipped'] += 1
            continue
        at = stamps.place(stamp)
        if at is None:
            done['out_of_range'] += 1
            continue
        writer.write(line, at)
        done['written'] += 1
        done['first'] = at if done['first'] is None else done['first']
        done['last'] = at
    done['backwards'] = stamps.backwards
    return done


def _say(message):
    print(f'ros2 transport bag: {message}', file=sys.stderr)


@contextlib.contextmanager
def _open_recording(recording, interrupt):
    if recording == '-':
        if sys.stdin is None:
            raise BagError('stdin is closed')
        yield sys.stdin.buffer
        return
    try:
        with interrupt.reading():       # a FIFO waits for its writer
            stream = open(recording, 'rb')
    except OSError as error:
        raise BagError(f'cannot read {recording}: {error.strerror}')
    with stream:
        yield stream


def run(recording, directory, topic, storage, preset, offset_ns):
    """Convert a recording, or stdin for '-', and return the exit status."""
    live = recording == '-'
    directory = directory.rstrip('/') or directory      # rosbag2 names the files after it
    if os.path.lexists(directory):
        _say(f'{directory} already exists')
        return 1
    # an interrupted conversion still completes the files of the bag
    interrupt = Interrupt()
    interrupt.install()
    writer = None
    try:
        with _open_recording(recording, interrupt) as stream:
            writer = Writer(directory, topic, storage, preset)
            done = convert(interrupt.lines(stream), writer, offset_ns)
    except (BagError, OSError) as error:
        _say(error)
        return 1
    except KeyboardInterrupt:
        _say('interrupted before there was a document')
        return 1
    finally:
        interrupt.ignore()
        if writer is not None:
            writer.close()
        interrupt.restore()
    if done['skipped']:
        _say(f"lines skipped (not a document): {done['skipped']}")
    if done['out_of_range']:
        _say(f"documents skipped (a time that a bag cannot have): {done['out_of_range']}")
    if done['backwards']:
        _say(f"documents older than the one before them: {done['backwards']}")
    if not done['written']:
        if interrupt.asked:
            _say('interrupted before there was a document')
        elif not done['out_of_range']:
            _say(f"no document in {'the input' if live else recording}")
        return 1
    try:
        in_bag = writer.count()
    except Exception as error:      # what a broken bag makes rosbag2 raise differs
        _say(f'{directory} cannot be read back, is the disk full? {error}')
        return 1
    if in_bag != done['written']:
        _say(f"{directory} has {in_bag} of {done['written']} documents, is the disk full?")
        return 1
    _say(f"documents written to {directory}: {done['written']} "
         f"({_iso(done['first'])} .. {_iso(done['last'])})")
    if interrupt.asked and not live:
        _say('interrupted: the rest of the recording is not in the bag')
        return 1
    return 0

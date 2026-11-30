# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Write a recording of ``transport_viz --watch --json`` into a rosbag2 bag.

One topic of ``std_msgs/msg/String`` whose ``data`` is a line of the recording, stamped with the
``observed_at`` of its document. Nothing is observed or published. rosbag2 is imported only when
there is something to write: no other verb needs it.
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
    """Return the ``observed_at`` of a line in ns, or None if the line is no document."""
    try:
        document = json.loads(line)
        if not isinstance(document, dict) or document.get('schema_version') != 1:
            return None
        if not isinstance(document.get('topics'), list):
            return None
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
                at = self._last + 1     # observed_at has whole seconds: keep the order
            elif stamp < self._last_stamp:
                self.backwards += 1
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


def _iso(stamp):
    return datetime.datetime.fromtimestamp(
        stamp // NS, datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')


def convert(lines, writer, offset_ns=0):
    """Write the documents of ``lines`` (bytes) and return what happened, as a dict."""
    stamps = Stamps(offset_ns)
    done = {'written': 0, 'skipped': 0, 'first': None, 'last': None, 'interrupted': False}
    try:
        for raw in lines:
            line = raw.decode('utf-8', 'replace').strip()
            if not line:
                continue
            stamp = document_stamp(line)
            at = None if stamp is None else stamps.place(stamp)
            if at is None:
                done['skipped'] += 1
                continue
            writer.write(line, at)
            done['written'] += 1
            done['first'] = at if done['first'] is None else done['first']
            done['last'] = at
    except KeyboardInterrupt:
        done['interrupted'] = True
    done['backwards'] = stamps.backwards
    return done


def _interrupt(signum, frame):
    raise KeyboardInterrupt


def _say(message):
    print(f'ros2 transport bag: {message}', file=sys.stderr)


def run(recording, directory, topic, storage, preset, offset_ns):
    """Convert a recording, or stdin for '-', and return the exit status."""
    live = recording == '-'
    if not live and not os.path.isfile(recording):
        _say(f'no such file: {recording}')
        return 1
    if os.path.lexists(directory):
        _say(f'{directory} already exists')
        return 1
    # an interrupted conversion still completes the files of the bag
    for number in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
        signal.signal(number, _interrupt)
    writer = None
    try:
        writer = Writer(directory, topic, storage, preset)
        if live:
            done = convert(sys.stdin.buffer, writer, offset_ns)
        else:
            with open(recording, 'rb') as stream:
                done = convert(stream, writer, offset_ns)
    except (BagError, OSError) as error:
        _say(error)
        return 1
    except KeyboardInterrupt:       # before there was anything to write
        _say('interrupted')
        return 1
    finally:
        for number in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
            signal.signal(number, signal.SIG_IGN)
        if writer is not None:
            writer.close()
    if done['skipped']:
        _say(f"{done['skipped']} lines skipped (not a document)")
    if done['backwards']:
        _say(f"{done['backwards']} documents are older than the one before them")
    if not done['written']:
        _say(f"no document in {'the input' if live else recording}")
        return 1
    _say(f"wrote {done['written']} documents to {directory} "
         f"({_iso(done['first'])} .. {_iso(done['last'])})")
    if done['interrupted'] and not live:
        _say('interrupted: the rest of the recording is not in the bag')
        return 1
    return 0

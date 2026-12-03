# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Write a recording of ``transport_viz --watch --json`` into a rosbag2 bag.

One topic of ``std_msgs/msg/String`` whose ``data`` is a line of the recording, stamped with the
``observed_at_ns`` of its document, or its ``observed_at`` where it has none (before #319). Nothing
is observed or published. rosbag2 is imported only when there is something to write: no other verb
needs it.

With ``changes_only`` a document is written only when its pairs differ from those of the document
written before it (#316): a pair that came or went, or one whose ``PairState`` differs, which is
what ``--watch`` marks with ``+``, ``-`` and ``~``. The counters and rates of a pair differ in
every document and do not count.

With ``numeric`` every document also gives one number on each topic of ``NUMBERS``, beside the
document topic, for a tool that plots numbers and not text (#316): the pairs of each transport,
the pairs with a warning, and what was measured. ``changes_only`` leaves out none of them.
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
# the transports of a pair, as to_string(Transport) of the tool writes them (model.cpp)
TRANSPORTS = ('SHM', 'DATA_SHARING', 'UDPv4', 'UDPv6', 'TCPv4', 'TCPv6', 'NONE')
# the numeric topics, below the namespace of the document topic, and the std_msgs type of each
COUNTS = ('pairs/total', *(f'pairs/{name.lower()}' for name in TRANSPORTS), 'warnings')
MEASURED = ('delivered_per_s', 'bytes')
NUMBERS = {**dict.fromkeys(COUNTS, 'UInt32'), **dict.fromkeys(MEASURED, 'Float64')}
MAX_COUNT = 2 ** 32 - 1


class BagError(Exception):
    """A message for the user."""


def parse_document(line):
    """Return the document of a line and its time in ns, or None if the line is no document."""
    try:
        document = json.loads(line)
        if not isinstance(document, dict) or document.get('schema_version') != 1:
            return None
        if not isinstance(document.get('topics'), list):
            return None
        ns = document.get('observed_at_ns')
        if type(ns) is int and 0 <= ns <= MAX_STAMP:   # not a bool
            return document, ns
        # fromisoformat() takes the Z from Python 3.11 only
        at = datetime.datetime.fromisoformat(document['observed_at'].replace('Z', '+00:00'))
        if at.tzinfo is None:
            return None
        return document, (at - EPOCH) // datetime.timedelta(microseconds=1) * 1000
    except (ValueError, KeyError, TypeError, AttributeError, OverflowError, RecursionError):
        return None


def document_stamp(line):
    """Return the time of a line's document in ns, or None if the line is no document."""
    parsed = parse_document(line)
    return None if parsed is None else parsed[1]


def _identity(locator):
    # without the counters of a measured locator, which grow in every document
    if not isinstance(locator, dict):
        return None
    return locator.get('kind'), locator.get('address'), locator.get('port')


def pair_states(document):
    """
    Return the pairs of a document with the part of each whose change counts, or None.

    The key and the state are the PairKey and the PairState of the tool (decision.cpp), which
    ``--watch`` compares for its ``+``, ``-`` and ``~``: the transport, the confidence, the
    measured transports, the locators and the warnings. None is for a document whose pairs are
    not those of the schema: it is equal to no other document.
    """
    states = {}
    try:
        for topic in document['topics']:
            for pair in topic.get('pairs') or ():
                measured = pair.get('measured') or {}
                key = json.dumps([topic.get('topic'), pair['writer_guid'], pair['reader_guid']])
                if key in states:
                    return None
                states[key] = [
                    pair.get('transport'), pair.get('confidence'), measured.get('transports'),
                    _identity(pair.get('locator')),
                    [_identity(locator) for locator in measured.get('locators') or ()],
                    pair.get('warnings')]
    except (KeyError, TypeError, AttributeError):
        return None
    return states


def _number(value):
    try:
        return float(value) if type(value) in (int, float) else None    # not a bool
    except OverflowError:       # an int that no float is
        return None


def numbers(document):
    """
    Return the numbers of a document for the topics of ``NUMBERS``, by the name of each.

    The counts are of the pairs in the document: all of them, those of each transport and those
    with a warning. ``delivered_per_s`` is the sum of the rates of the pairs that have one, and
    ``bytes`` what the ``measured`` column counts, once per counter: Fast DDS counts per
    participant of a writer and locator, and every pair between the same two shares the number.
    The two are missing for a document without statistics, which has nothing to add up. What is
    not as in the schema is not counted.
    """
    counts = dict.fromkeys(COUNTS, 0)
    rate, sent, measured = 0.0, {}, False
    stats = document.get('stats')
    if isinstance(stats, dict) and stats.get('enabled') is True:
        measured = True
    topics = document.get('topics')
    for topic in topics if isinstance(topics, list) else ():
        pairs = topic.get('pairs') if isinstance(topic, dict) else None
        for pair in pairs if isinstance(pairs, list) else ():
            if not isinstance(pair, dict):
                continue
            counts['pairs/total'] += 1
            transport = pair.get('transport')
            if isinstance(transport, str) and transport in TRANSPORTS:
                counts[f'pairs/{transport.lower()}'] += 1
            if pair.get('warnings'):
                counts['warnings'] += 1
            of_pair = pair.get('measured')
            if not isinstance(of_pair, dict) or of_pair.get('available') is not True:
                continue
            measured = True
            rate += _number(of_pair.get('delivered_per_s')) or 0.0
            participant = str(pair.get('writer_guid')).split('|')[0]
            locators = of_pair.get('locators')
            for locator in locators if isinstance(locators, list) else ():
                amount = _number(locator.get('bytes')) if isinstance(locator, dict) else None
                if amount is not None:
                    sent[json.dumps([participant, _identity(locator)])] = amount
    result = {name: min(count, MAX_COUNT) for name, count in counts.items()}
    if measured:
        result['delivered_per_s'] = float(rate)
        result['bytes'] = float(sum(sent.values()))
    return result


def numeric_topics(topic):
    """Return the topic of each name of ``NUMBERS`` beside the document topic."""
    namespace = topic.rsplit('/', 1)[0]
    return {name: f'{namespace}/{name}' for name in NUMBERS}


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
    """A bag of the document topic and the numeric ones; it appears with the first document."""

    def __init__(self, directory, topic, storage, preset, numeric=False):
        try:
            import rosbag2_py
            from rclpy.exceptions import InvalidTopicNameException
            from rclpy.serialization import serialize_message
            from rclpy.validate_full_topic_name import validate_full_topic_name
            import std_msgs.msg
        except ImportError as error:
            distro = os.environ.get('ROS_DISTRO', '<distro>')
            raise BagError(
                f'rosbag2 is not installed ({error}): apt install '
                f'ros-{distro}-rosbag2-py ros-{distro}-rosbag2-storage-default-plugins')
        try:
            validate_full_topic_name(topic)
        except InvalidTopicNameException as error:
            raise BagError(f'--topic {topic}: {error}')
        # name: (topic, type), the namespace of a valid topic gives valid ones
        self._numbers = {
            name: (of_name, getattr(std_msgs.msg, NUMBERS[name]))
            for name, of_name in (numeric_topics(topic).items() if numeric else ())}
        if topic in [of_name for of_name, _ in self._numbers.values()]:
            raise BagError(f'--topic {topic}: with --numeric this is the topic of a number')
        self._rosbag2 = rosbag2_py
        self._serialize, self._string = serialize_message, std_msgs.msg.String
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
        types = [(self._topic, 'String')]
        types += [(of_name, NUMBERS[name]) for name, (of_name, _) in self._numbers.items()]
        for name, of_type in types:
            meta = {'name': name, 'type': f'std_msgs/msg/{of_type}', 'serialization_format': 'cdr'}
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

    def write_numbers(self, values, stamp):
        """Write the numbers of one document and return how many messages that is."""
        written = 0
        try:
            if self._writer is None:
                self._open()
            for name, (topic, message) in self._numbers.items():
                if name in values:
                    self._writer.write(topic, self._serialize(message(data=values[name])), stamp)
                    written += 1
        except RuntimeError as error:
            raise BagError(f'cannot write to the bag: {error}')
        return written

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


def convert(lines, writer, offset_ns=0, changes_only=False, numeric=False):
    """Write the documents of ``lines`` (bytes) and return what happened, as a dict."""
    stamps = Stamps(offset_ns)
    done = {'written': 0, 'skipped': 0, 'out_of_range': 0, 'unchanged': 0, 'numbers': 0,
            'first': None, 'last': None}
    states = None       # of the document written last
    for raw in lines:
        try:
            line = raw.decode('utf-8').strip()
        except UnicodeDecodeError:
            done['skipped'] += 1
            continue
        if not line:
            continue
        parsed = parse_document(line)
        if parsed is None:
            done['skipped'] += 1
            continue
        at = stamps.place(parsed[1])
        if at is None:
            done['out_of_range'] += 1
            continue
        unchanged = False
        if changes_only:
            before, states = states, pair_states(parsed[0])
            unchanged = bool(done['written']) and states is not None and states == before
        if unchanged:
            done['unchanged'] += 1
        else:
            writer.write(line, at)
            done['written'] += 1
            done['first'] = at if done['first'] is None else done['first']
            done['last'] = at
        if numeric:     # of every document, also of one that changes_only leaves out
            done['numbers'] += writer.write_numbers(numbers(parsed[0]), at)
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


def run(recording, directory, topic, storage, preset, offset_ns, changes_only=False,
        numeric=False):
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
            writer = Writer(directory, topic, storage, preset, numeric)
            done = convert(interrupt.lines(stream), writer, offset_ns, changes_only, numeric)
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
    if done['unchanged']:
        _say('documents not written (the same pairs as the one written before): '
             f"{done['unchanged']}")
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
    expected = done['written'] + done['numbers']
    if in_bag != expected:
        what = 'messages' if numeric else 'documents'
        _say(f'{directory} has {in_bag} of {expected} {what}, is the disk full?')
        return 1
    _say(f"documents written to {directory}: {done['written']} "
         f"({_iso(done['first'])} .. {_iso(done['last'])})")
    if numeric:
        _say(f"numbers written to the topics beside {topic}: {done['numbers']}")
    if interrupt.asked and not live:
        _say('interrupted: the rest of the recording is not in the bag')
        return 1
    return 0

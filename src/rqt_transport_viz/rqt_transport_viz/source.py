# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
The sources other than a child: a file of documents, the events of a stream (no Qt here).

A file is one ``--json`` document or a recording, the JSON Lines of ``--watch --json`` or of
``transport_viz_web --record``. The events are the Server-Sent Events of ``/events`` of a
``transport_viz_web``.
"""
import collections
import json
import os
import urllib.parse

MAX_FILE = 256 * 1024 * 1024    # bytes of a file
MAX_EVENT = 64 * 1024 * 1024    # bytes of one event of a stream

# the lines that are documents, not parsed, and how many other lines there are
Recording = collections.namedtuple('Recording', 'frames bad')


def is_url(location):
    """Return whether a source is the URL of a stream, and not a file."""
    return location.lower().startswith(('http://', 'https://'))


def events_url(location):
    """Return the URL of the events of the ``transport_viz_web`` at a URL, as its page does."""
    return urllib.parse.urljoin(location, 'events')


def _is_document(value):
    return isinstance(value, dict) and isinstance(value.get('topics'), list)


def load(path):
    """Return the Recording of a file; OSError or ValueError with why there is none."""
    path = os.path.expanduser(path)
    size = os.path.getsize(path)
    if size > MAX_FILE:
        raise ValueError(f'a file of more than {MAX_FILE} bytes')
    with open(path, 'rb') as f:
        data = f.read(MAX_FILE + 1)
    if len(data) > MAX_FILE:            # it grew
        raise ValueError(f'a file of more than {MAX_FILE} bytes')
    try:
        # one document, which --json prints on many lines
        if _is_document(json.loads(data)):
            return Recording([data], 0)
        lines = []
    except (ValueError, RecursionError):
        lines = [line for line in data.split(b'\n') if line.strip()]
    frames = []
    for line in lines:
        try:
            if _is_document(json.loads(line)):
                frames.append(line)
        except (ValueError, RecursionError):
            pass
    if not frames:
        raise ValueError('no transport_viz --json document')
    return Recording(frames, len(lines) - len(frames))


def frame(recording, index):
    """Return a document of a Recording."""
    return json.loads(recording.frames[index])


class Events:
    """The events of the bytes of a ``text/event-stream``, as they arrive."""

    def __init__(self):
        self.retry = None       # the milliseconds before a new connection that the stream asks for
        self._buffer = bytearray()
        self._name = ''
        self._data = []
        self._size = 0          # of _data

    def feed(self, data):
        """Return the (name, data) of the events that end in ``data``; ValueError: too long."""
        self._buffer += data
        end = self._buffer.rfind(b'\n', len(self._buffer) - len(data))
        events = []
        if end >= 0:
            lines = bytes(self._buffer[:end]).split(b'\n')
            del self._buffer[:end + 1]
            for line in lines:
                line = line[:-1] if line.endswith(b'\r') else line
                if not line:
                    if self._data:
                        events.append((self._name or 'message', b'\n'.join(self._data)))
                    self._name, self._data, self._size = '', [], 0
                    continue
                field, _, value = line.partition(b':')
                value = value[1:] if value.startswith(b' ') else value
                if field == b'data':
                    self._data.append(value)
                    self._size += len(value) + 1
                elif field == b'event':
                    self._name = value.decode(errors='replace')
                elif field == b'retry' and value.isdigit():
                    self.retry = int(value)
        if len(self._buffer) + self._size > MAX_EVENT:
            raise ValueError(f'an event of more than {MAX_EVENT} bytes')
        return events

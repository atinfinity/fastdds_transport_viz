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
import re
import stat
import urllib.parse

MAX_FILE = 256 * 1024 * 1024    # bytes of a file
MAX_EVENT = 64 * 1024 * 1024    # bytes of one event of a stream
MAX_DIGITS = 9                  # of a number of a stream

# the lines that are documents, not parsed, and how many other lines there are
Recording = collections.namedtuple('Recording', 'frames bad')


def is_url(location):
    """Return whether a source is the URL of a stream, and not a file."""
    return location.lower().startswith(('http://', 'https://'))


def events_url(location):
    """
    Return the URL of the events of the ``transport_viz_web`` at a URL, as its page does.

    A host of a merge server, ``/hosts/<id>/`` with or without the last ``/``, gives
    ``/hosts/<id>/events``.
    """
    parts = urllib.parse.urlsplit(location)
    if re.search(r'/hosts/[^/]+$', parts.path):
        location = urllib.parse.urlunsplit(parts._replace(path=parts.path + '/'))
    return urllib.parse.urljoin(location, 'events')


def shown(url):
    """Return a URL to show: without its user and password."""
    try:
        parts = urllib.parse.urlsplit(url)
        return urllib.parse.urlunsplit(parts._replace(netloc=parts.netloc.rpartition('@')[2]))
    except ValueError:
        return url.rpartition('@')[2]


def number(value):
    """Return the int of the digits of a stream, or None."""
    return int(value) if value.isascii() and value.isdigit() and len(value) <= MAX_DIGITS else None


def is_merged(value):
    """Return whether a value is a merged document of a merge server; it is judged first."""
    return isinstance(value, dict) and 'merged_schema_version' in value


def merged_message(value, base='http://<merge>'):
    """Return why a merged document is not shown, with the hosts to open one by one."""
    hosts = value.get('hosts') if isinstance(value, dict) else None
    ids = [str(h['id']) for h in hosts if isinstance(h, dict) and 'id' in h] \
        if isinstance(hosts, list) else []
    return ('this is a merged document of several hosts, which this panel does not show: '
            f'hosts: {", ".join(ids) if ids else "(none)"}; '
            f'open one host with the URL {base}/hosts/<id>/')


def _is_document(value):
    return isinstance(value, dict) and isinstance(value.get('topics'), list)


def _parse(data):
    """Return the JSON value of bytes, or None when they are none."""
    try:
        return json.loads(data)
    except (ValueError, RecursionError):
        return None


def load(path):
    """Return the Recording of a file; OSError or ValueError with why there is none."""
    path = os.path.expanduser(path)
    status = os.stat(path)
    if not stat.S_ISREG(status.st_mode):    # the read of a FIFO does not end
        raise ValueError('not a regular file')
    if status.st_size > MAX_FILE:
        raise ValueError(f'a file of more than {MAX_FILE} bytes')
    with open(path, 'rb') as f:
        data = f.read(MAX_FILE + 1)
    if len(data) > MAX_FILE:            # it grew
        raise ValueError(f'a file of more than {MAX_FILE} bytes')
    whole = _parse(data)
    if is_merged(whole):
        raise ValueError(merged_message(whole))
    # one document, which --json prints on many lines
    if _is_document(whole):
        return Recording([data], 0)
    lines = [] if whole is not None else [line for line in data.split(b'\n') if line.strip()]
    frames = []
    for line in lines:
        value = _parse(line)
        if is_merged(value):
            raise ValueError(merged_message(value))
        if _is_document(value):
            frames.append(line)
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
        self._id = ''           # the last one told, also of the events after it

    def feed(self, data):
        """
        Return the (name, data, id) of the events that end in ``data``; ValueError: too long.

        The id is the last one that the stream told, '' when it told none.
        """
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
                        events.append(
                            (self._name or 'message', b'\n'.join(self._data), self._id))
                    self._name, self._data, self._size = '', [], 0
                    continue
                field, _, value = line.partition(b':')
                value = value[1:] if value.startswith(b' ') else value
                if field == b'data':
                    self._data.append(value)
                    self._size += len(value) + 1
                elif field == b'event':
                    self._name = value.decode(errors='replace')
                elif field == b'id' and b'\0' not in value:
                    self._id = value.decode(errors='replace')
                elif field == b'retry':
                    retry = number(value.decode(errors='replace'))
                    self.retry = self.retry if retry is None else retry
        if len(self._buffer) + self._size > MAX_EVENT:
            raise ValueError(f'an event of more than {MAX_EVENT} bytes')
        return events

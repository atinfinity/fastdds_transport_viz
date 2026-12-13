# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""A file of documents and the events of a stream; needs no Qt."""
import json
import os

import pytest
from rqt_fastdds_transport_viz import source as module
from rqt_fastdds_transport_viz.source import Events
from rqt_fastdds_transport_viz.source import events_url
from rqt_fastdds_transport_viz.source import frame
from rqt_fastdds_transport_viz.source import is_url
from rqt_fastdds_transport_viz.source import load
import test_model as docs

needs_samples = pytest.mark.skipif(not docs.SAMPLES.is_dir(), reason='no web/sample here')


def test_a_url_or_a_file():
    assert is_url('http://robot:8765') and is_url('HTTPS://robot/')
    assert not is_url('/tmp/http://x.json') and not is_url('recording.jsonl')
    assert not is_url('file:///tmp/x.json') and not is_url('')


def test_the_url_of_the_events():
    for location in ('http://robot:8765', 'http://robot:8765/', 'http://robot:8765/events',
                     'http://robot:8765/index.html?live=1'):
        assert events_url(location) == 'http://robot:8765/events'
    assert events_url('https://robot/viz/') == 'https://robot/viz/events'


@needs_samples
def test_a_document():
    recording = load(str(docs.SAMPLES / 'sample.json'))
    assert len(recording.frames) == 1 and recording.bad == 0
    assert frame(recording, 0) == json.loads((docs.SAMPLES / 'sample.json').read_text())


@needs_samples
def test_a_recording():
    recording = load(str(docs.SAMPLES / 'recording.jsonl'))
    assert len(recording.frames) == 25 and recording.bad == 0
    assert frame(recording, 0)['observed_at'] == '2026-09-21T15:45:20Z'
    assert frame(recording, 24)['observed_at'] == '2026-09-21T15:45:44Z'


def test_lines_that_are_no_document(tmp_path):
    path = tmp_path / 'r.jsonl'
    one, two = docs.document(docs.topic('/a')), docs.document(docs.topic('/b'))
    path.write_text(
        f'{json.dumps(one)}\n\nnot JSON\n{{"x": 1}}\n[]\n  \r\n{json.dumps(two)}\r\n{{"topics":')
    recording = load(str(path))
    assert [frame(recording, i) for i in range(len(recording.frames))] == [one, two]
    assert recording.bad == 4


def test_a_recording_of_one_line(tmp_path):
    path = tmp_path / 'r.jsonl'
    path.write_text(json.dumps(docs.document()) + '\n')
    assert load(str(path)) == ([json.dumps(docs.document()).encode() + b'\n'], 0)


@pytest.mark.parametrize('content', ['', '\n\n', '{"x": 1}', '[1, 2]', 'no\nJSON\n', '﻿{}'])
def test_no_document(tmp_path, content):
    path = tmp_path / 'x.json'
    path.write_text(content)
    with pytest.raises(ValueError, match='no transport_viz --json document'):
        load(str(path))


def test_no_file(tmp_path):
    with pytest.raises(OSError):
        load(str(tmp_path / 'none.json'))


def test_a_file_that_is_too_large(tmp_path, monkeypatch):
    path = tmp_path / 'x.json'
    path.write_text(json.dumps(docs.document()))
    monkeypatch.setattr(module, 'MAX_FILE', path.stat().st_size)
    assert len(load(str(path)).frames) == 1
    monkeypatch.setattr(module, 'MAX_FILE', path.stat().st_size - 1)
    with pytest.raises(ValueError, match=r'a file of more than \d+ bytes'):
        load(str(path))


def test_what_is_no_regular_file(tmp_path):
    with pytest.raises(ValueError, match='not a regular file'):
        load(str(tmp_path))
    # the read of one that nothing writes to would not end
    os.mkfifo(tmp_path / 'fifo')
    with pytest.raises(ValueError, match='not a regular file'):
        load(str(tmp_path / 'fifo'))


def test_the_home_directory(tmp_path, monkeypatch):
    (tmp_path / 'x.json').write_text(json.dumps(docs.document()))
    monkeypatch.setenv('HOME', str(tmp_path))
    assert len(load('~/x.json').frames) == 1


# what web/serve.py writes: the interval, two documents, a line of nothing, the end
STREAM = (b'retry: 1000\n\n'
          b'id: 1\nevent: document\ndata: {"a": 1}\n\n'
          b': keep-alive\n\n'
          b'id: 2\nevent: document\ndata: {"b": "\xe3\x81\x82"}\n\n'
          b'event: status\ndata: {"state": "ended", "message": "over"}\n\n')
# the id is the last one told
EVENTS = [('document', b'{"a": 1}', '1'), ('document', b'{"b": "\xe3\x81\x82"}', '2'),
          ('status', b'{"state": "ended", "message": "over"}', '2')]


@pytest.mark.parametrize('size', [1, 2, 7, len(STREAM)])
def test_events(size):
    events = Events()
    assert events.retry is None
    got = []
    for i in range(0, len(STREAM), size):
        got += events.feed(STREAM[i:i + size])
    assert got == EVENTS
    assert events.retry == 1000


def test_events_as_the_format_allows():
    events = Events()
    assert events.feed(b'data:one\r\ndata: two\r\n\r\nevent: none\n\nretry: soon\n\n') == [
        ('message', b'one\ntwo', '')]
    assert events.retry is None
    # not before its empty line
    assert events.feed(b'event: x\ndata: 1\n') == []
    assert events.feed(b'\n') == [('x', b'1', '')]
    # an id is any text without a NUL, and an empty one takes it back
    assert events.feed(b'id: a b\ndata: 1\n\nid: n\0\ndata: 2\n\nid\ndata: 3\n\n') == [
        ('message', b'1', 'a b'), ('message', b'2', 'a b'), ('message', b'3', '')]


def test_the_interval_of_a_stream():
    events = Events()
    events.feed(b'retry: 250\n\n')
    assert events.retry == 250
    # no number, or more digits than an interval has (int() refuses 4300 of them)
    for value in (b'-1', b'1.5', b'\xc2\xb2', b'9' * 5000):
        events.feed(b'retry: ' + value + b'\n\n')
        assert events.retry == 250


@pytest.mark.parametrize('url, text', [
    ('http://robot:8765/events', 'http://robot:8765/events'),
    ('http://me:secret@robot:8765/events?a=1', 'http://robot:8765/events?a=1'),
    ('https://me@robot/viz/events', 'https://robot/viz/events'),
    ('http://me:a@b@[::1]:8765/events', 'http://[::1]:8765/events'),
    ('http://me:secret@[::1/events', '[::1/events'),
])
def test_a_url_is_shown_without_its_password(url, text):
    assert module.shown(url) == text


def test_an_event_that_is_too_long(monkeypatch):
    monkeypatch.setattr(module, 'MAX_EVENT', 100)
    events = Events()
    assert events.feed(b'data: ' + b'x' * 80 + b'\n\n') == [('message', b'x' * 80, '')]
    assert events.feed(b'data: ' + b'x' * 80) == []
    with pytest.raises(ValueError, match='an event of more than 100 bytes'):
        events.feed(b'x' * 20)
    # also one of many lines
    events = Events()
    events.feed(b'data: ' + b'x' * 60 + b'\n')
    with pytest.raises(ValueError):
        events.feed(b'data: ' + b'x' * 60 + b'\n')


def test_a_host_of_a_merge_server():
    for location in ('http://merge:8765/hosts/pc/', 'http://merge:8765/hosts/pc'):
        assert events_url(location) == 'http://merge:8765/hosts/pc/events'
    assert events_url('http://merge/viz/hosts/pc') == 'http://merge/viz/hosts/pc/events'
    assert events_url('http://merge:8765/hosts/pc/events') == 'http://merge:8765/hosts/pc/events'


MERGED = os.path.join(os.path.dirname(__file__), 'fixtures', 'a.merged.json')


def test_a_merged_document_is_no_empty_view():
    with pytest.raises(ValueError, match=r'hosts: pc, jetson;.*http://<merge>/hosts/<id>/'):
        load(MERGED)


def test_a_merged_document_with_topics_is_still_merged(tmp_path):
    value = json.loads(open(MERGED).read())
    value['topics'] = []
    path = tmp_path / 'm.json'
    path.write_text(json.dumps(value))
    with pytest.raises(ValueError, match='merged document'):
        load(str(path))
    path.write_text(json.dumps(value, indent=None) + '\n' + json.dumps(value) + '\n')
    with pytest.raises(ValueError, match='merged document'):
        load(str(path))

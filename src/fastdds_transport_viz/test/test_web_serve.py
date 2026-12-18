# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""web/serve.py with a fake transport_viz: framing, /latest.json, SSE, /metrics, CORS, shutdown."""
import argparse
import calendar
import http.client
import http.server
import importlib.util
import json
import os
import pathlib
import re
import signal
import socket
import subprocess
import sys
import textwrap
import threading
import time
import urllib.request

import pytest

PKG = pathlib.Path(__file__).resolve().parents[1]
SERVE = PKG / 'web' / 'serve.py'
SAMPLE = PKG / 'web' / 'sample' / 'sample.json'
RECORDING = PKG / 'web' / 'sample' / 'recording.jsonl'

FAKE = textwrap.dedent("""\
    #!/usr/bin/env python3
    import json, sys, time
    assert sys.argv[1:3] == ['--watch', '--json'], sys.argv
    doc = json.load(open(sys.argv[3]))
    for i in range(3):
        doc['observed_at'] = f'frame-{i}'
        print(json.dumps(doc), flush=True)
        time.sleep(0.2)
    print('garbage that is not json', flush=True)
    sys.exit(0)
""")

# A producer that keeps running and stops writing: the real transport_viz would die of
# SIGPIPE on its next frame, which is what hid the missing cleanup in #195. It records its
# pid, and the signal it is asked to stop with, in the files given after the document.
FAKE_FOREVER = textwrap.dedent("""\
    #!/usr/bin/env python3
    import json, os, signal, sys, time
    assert sys.argv[1:3] == ['--watch', '--json'], sys.argv
    doc = json.load(open(sys.argv[3]))
    pid_file, marker = sys.argv[4], sys.argv[5]

    def bye(signum, frame):
        open(marker, 'w').write(str(signum))
        sys.exit(0)

    signal.signal(signal.SIGTERM, bye)
    doc['observed_at'] = 'frame-0'
    print(json.dumps(doc), flush=True)
    # written aside and renamed: the test polls for the file and must never read it empty
    with open(pid_file + '.tmp', 'w') as f:
        f.write(str(os.getpid()))
    os.replace(pid_file + '.tmp', pid_file)
    while True:
        time.sleep(0.05)
""")


# Holds its document back until the file given after it exists, then keeps running: /metrics
# is scraped before the first document and after it.
FAKE_GATED = textwrap.dedent("""\
    #!/usr/bin/env python3
    import json, os, sys, time
    assert sys.argv[1:3] == ['--watch', '--json'], sys.argv
    doc = json.load(open(sys.argv[3]))
    while not os.path.exists(sys.argv[4]):
        time.sleep(0.05)
    print(json.dumps(doc), flush=True)
    while True:
        time.sleep(0.05)
""")


def alive(pid):
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    return True


def start(tmp_path, src=FAKE, extra=(), doc=SAMPLE):
    fake = tmp_path / 'fake_transport_viz.py'
    fake.write_text(src)
    fake.chmod(0o755)
    proc = subprocess.Popen(
        [sys.executable, str(SERVE), '--port', '0', '--transport-viz', str(fake),
         str(doc), *extra],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    line = proc.stdout.readline()
    m = re.search(r'listening on (http://[^/]+)/', line)
    assert m, line
    return proc, m.group(1)


def test_latest_and_events_then_shutdown(tmp_path):
    proc, base = start(tmp_path)
    try:
        # SSE: first event is a document, later ones follow, then a status event
        with urllib.request.urlopen(f'{base}/events', timeout=10) as resp:
            assert resp.headers['Content-Type'].startswith('text/event-stream')
            events = []
            event = {}
            retry = None
            for raw in resp:
                line = raw.decode().rstrip('\n')
                if line.startswith('retry: '):
                    retry = int(line[7:])
                elif line.startswith('id: '):
                    event['id'] = int(line[4:])
                elif line.startswith('event: '):
                    event['event'] = line[7:]
                elif line.startswith('data: '):
                    event['data'] = json.loads(line[6:])
                elif line == '' and event:
                    events.append(event)
                    event = {}
                    if events[-1]['event'] == 'status':
                        break
        # the stream asks the browser to reconnect after a second, not after its own
        # default of three (#191)
        assert retry == 1000, events
        docs = [e['data'] for e in events if e['event'] == 'document']
        assert docs, events
        assert docs[0]['schema_version'] == 1
        assert docs[-1]['observed_at'] == 'frame-2'
        assert events[-1]['data']['state'] == 'ended'
        assert 'exited with code 0' in events[-1]['data']['message']
        # every document carries its number in the stream, the unparsable line has none;
        # the viewer drops a repeated id and counts the gaps as skipped frames (#218)
        ids = [e['id'] for e in events if e['event'] == 'document']
        assert ids == sorted(set(ids)), events
        assert ids[-1] == 3, ids
        assert 'id' not in events[-1], events
        # producer finished => server shuts down by itself
        assert proc.wait(timeout=10) == 0
    finally:
        if proc.poll() is None:
            proc.kill()


def test_latest_json(tmp_path):
    proc, base = start(tmp_path)
    try:
        deadline = time.time() + 5
        doc = None
        while time.time() < deadline:
            try:
                with urllib.request.urlopen(f'{base}/latest.json', timeout=5) as resp:
                    doc = json.load(resp)
                    break
            except urllib.error.HTTPError as e:   # 503 until the first document arrives
                assert e.code == 503
                time.sleep(0.05)
        assert doc and doc['schema_version'] == 1
        with urllib.request.urlopen(f'{base}/', timeout=5) as resp:   # redirect to the live viewer
            assert resp.url.endswith('/index.html?live=1')
            assert b'<title>fastdds_transport_viz viewer</title>' in resp.read()
    finally:
        proc.kill()
        proc.wait()


@pytest.mark.parametrize('signame', ['SIGTERM', 'SIGHUP', 'SIGINT'])
def test_signal_reaps_transport_viz(tmp_path, signame):
    # every one of them has to stop the server and run the cleanup, or transport_viz outlives
    # the server that started it (#195); none may raise from the handler (#559)
    signum = getattr(signal, signame, None)
    if signum is None:
        pytest.skip(f'{signame} is not available on this platform')
    pid_file = tmp_path / 'child.pid'
    marker = tmp_path / 'child.signal'
    proc, _ = start(tmp_path, src=FAKE_FOREVER, extra=[str(pid_file), str(marker)])
    child = None
    try:
        deadline = time.time() + 10
        while time.time() < deadline and not pid_file.is_file():
            time.sleep(0.05)
        child = int(pid_file.read_text())
        assert alive(child)
        proc.send_signal(signum)
        assert proc.wait(timeout=10) == 0
        deadline = time.time() + 5
        while time.time() < deadline and alive(child):
            time.sleep(0.05)
        assert not alive(child), f'transport_viz ({child}) outlived transport_viz_web'
        # reaped with SIGTERM, not killed: the child ran its own shutdown
        assert marker.read_text() == str(int(signal.SIGTERM))
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
        if child is not None and alive(child):
            os.kill(child, signal.SIGKILL)


def test_record_writes_every_line_as_it_came(tmp_path):
    # --record keeps what `transport_viz --watch --json > FILE` would have: every line,
    # the unparsable one included, in order (#82)
    rec = tmp_path / 'rec.jsonl'
    proc, _ = start(tmp_path, extra=['--record', str(rec)])
    try:
        assert proc.wait(timeout=10) == 0
        stderr = proc.stderr.read()
    finally:
        if proc.poll() is None:
            proc.kill()
    assert f'recording to {rec}' in stderr
    lines = rec.read_text().splitlines()
    assert len(lines) == 4, lines
    observed = [json.loads(line)['observed_at'] for line in lines[:3]]
    assert observed == ['frame-0', 'frame-1', 'frame-2']
    assert lines[3] == 'garbage that is not json'


def test_record_to_an_unwritable_path_fails_before_starting(tmp_path):
    proc = subprocess.run(
        [sys.executable, str(SERVE), '--port', '0', '--transport-viz', '/bin/false',
         '--record', str(tmp_path / 'missing' / 'rec.jsonl')],
        capture_output=True, text=True, timeout=10)
    assert proc.returncode == 1
    assert 'cannot write the recording' in proc.stderr
    assert 'listening' not in proc.stdout


SAMPLE_LINE = re.compile(r'^([a-zA-Z_:][a-zA-Z0-9_:]*)(?:\{(.*)\})? (\S+)$')
LABEL = re.compile(r'([a-zA-Z_][a-zA-Z0-9_]*)="((?:[^"\\]|\\.)*)",?')


def parse_metrics(text):
    """Check the Prometheus text format and return {(name, labels): value}."""
    assert text.endswith('\n'), text
    helped, typed, series = set(), {}, {}
    for line in text.splitlines():
        if line.startswith('# HELP '):
            helped.add(line.split(' ')[2])
        elif line.startswith('# TYPE '):
            _, _, name, kind = line.split(' ')
            assert kind in ('gauge', 'counter'), line
            assert name not in typed, f'{name} typed twice'
            typed[name] = kind
        else:
            m = SAMPLE_LINE.match(line)
            assert m, line
            name, body, value = m.groups()
            assert name in helped and name in typed, f'{name} without HELP/TYPE before it'
            labels = []
            rest = body or ''
            while rest:
                lm = LABEL.match(rest)
                assert lm, (line, rest)
                raw = lm.group(2)
                labels.append((lm.group(1), re.sub(
                    r'\\(.)', lambda e: '\n' if e.group(1) == 'n' else e.group(1), raw)))
                rest = rest[lm.end():]
            key = (name, tuple(sorted(labels)))
            assert key not in series, f'duplicate series {key}'
            series[key] = float(value)
    return series


def scrape(base):
    with urllib.request.urlopen(f'{base}/metrics', timeout=5) as resp:
        assert resp.status == 200
        assert resp.headers['Content-Type'].startswith('text/plain; version=0.0.4')
        return parse_metrics(resp.read().decode())


def values(series, name):
    return {dict(labels).get('stat') or dict(labels).get('transport') or
            dict(labels).get('code') or '': v
            for (n, labels), v in series.items() if n == name}


def test_metrics_before_and_after_the_first_document(tmp_path):
    # #83: a measured document (the recording's last frame) with a node name that needs
    # escaping, a second pair of the same nodes (only the GUIDs tell the two apart) and a
    # warning; scraped before transport_viz printed anything, and after
    doc = json.loads(RECORDING.read_text().splitlines()[-1])
    topic = next(t for t in doc['topics'] if t['pairs'] and t['pairs'][0]['measured']['available'])
    pair = topic['pairs'][0]
    pair['writer_node'] = '/odd"\\name\nx'
    pair['warnings'] = ['split-but-non-shm-traffic']
    twin = json.loads(json.dumps(pair))
    twin['reader_guid'] = twin['reader_guid'][:-1] + 'f'
    twin['measured']['latency_s'] = None
    topic['pairs'].append(twin)
    doc['shm'].update(available=True, used_bytes=40, stale_ports=2)
    doc_file = tmp_path / 'doc.json'
    doc_file.write_text(json.dumps(doc))
    gate = tmp_path / 'go'
    proc, base = start(tmp_path, src=FAKE_GATED, extra=[str(gate)], doc=doc_file)
    try:
        before = scrape(base)
        assert before == {('transport_viz_up', ()): 1.0,
                          ('transport_viz_documents_total', ()): 0.0}, before
        gate.write_text('')
        deadline = time.time() + 5
        while time.time() < deadline:
            series = scrape(base)
            if series[('transport_viz_documents_total', ())] == 1:
                break
            time.sleep(0.05)
        assert series[('transport_viz_documents_total', ())] == 1
        assert series[('transport_viz_stats_enabled', ())] == 1
        assert values(series, 'transport_viz_info') == {'': 1.0}
        info = next(dict(k[1]) for k in series if k[0] == 'transport_viz_info')
        assert info == {'domain': str(doc['domain']), 'schema_version': '1'}
        # the pair labels: the escaped node name reads back as it was
        latency = [dict(k[1]) for k in series if k[0] == 'transport_viz_pair_latency_seconds']
        assert {lb['stat'] for lb in latency} == {'mean', 'min', 'max', 'last'}
        assert {lb['writer_node'] for lb in latency} == {'/odd"\\name\nx'}
        assert set(latency[0]) == {'topic', 'writer_node', 'reader_node', 'writer_host',
                                   'reader_host', 'writer_guid', 'reader_guid', 'stat'}
        assert latency[0]['reader_guid'] == pair['reader_guid']   # the twin has no latency
        m = pair['measured']
        assert sorted(values(series, 'transport_viz_pair_latency_seconds').values()) == \
            sorted(m['latency_s'][k] for k in ('mean', 'min', 'max', 'last'))
        # both pairs: the value series, the predicted and measured transports, the warning
        for name in ('transport_viz_pair_packets', 'transport_viz_pair_bytes',
                     'transport_viz_pair_transport', 'transport_viz_pair_warning',
                     'transport_viz_pair_measured_transport'):
            assert len([k for k in series if k[0] == name]) == 2 * (
                len(m['transports']) if name.endswith('measured_transport') else 1), name
        assert values(series, 'transport_viz_pair_transport') == {pair['transport']: 1.0}
        assert values(series, 'transport_viz_pair_warning') == {'split-but-non-shm-traffic': 1.0}
        assert set(values(series, 'transport_viz_pair_packets').values()) == {m['packets']}
        # /dev/shm of this host, under the label the pairs give it
        shm = {k[0]: (dict(k[1]), v) for k, v in series.items() if k[0].startswith(
            'transport_viz_shm_')}
        assert len(shm) == 8, shm
        assert shm['transport_viz_shm_used_bytes'][1] == 40
        assert shm['transport_viz_shm_stale_ports'][1] == 2
        assert shm['transport_viz_shm_used_bytes'][0]['host'] == pair['reader_host']
        ts = series[('transport_viz_last_document_timestamp_seconds', ())]
        assert ts == calendar.timegm(time.strptime(doc['observed_at'], '%Y-%m-%dT%H:%M:%SZ'))
        assert series[('transport_viz_up', ())] == 1
    finally:
        proc.kill()
        proc.wait()


def test_metrics_of_a_name_that_is_no_utf8(tmp_path):
    # #280: a "\udc00" escape in the JSON is a lone surrogate, which has no UTF-8; the
    # scrape still answers, with "?" in its place
    doc = json.loads(SAMPLE.read_text())
    pair = next(p for t in doc['topics'] for p in t['pairs'])
    pair['writer_node'] = '/a\udc00b'
    doc_file = tmp_path / 'doc.json'
    doc_file.write_text(json.dumps(doc))
    gate = tmp_path / 'go'
    gate.write_text('')
    proc, base = start(tmp_path, src=FAKE_GATED, extra=[str(gate)], doc=doc_file)
    try:
        deadline = time.time() + 5
        while time.time() < deadline:
            series = scrape(base)
            if series[('transport_viz_documents_total', ())] == 1:
                break
            time.sleep(0.05)
        assert series[('transport_viz_documents_total', ())] == 1
        nodes = {dict(k[1]).get('writer_node') for k in series
                 if k[0] == 'transport_viz_pair_transport'}
        assert '/a?b' in nodes, nodes
    finally:
        proc.kill()
        proc.wait()


def test_metrics_without_statistics_and_after_the_end(tmp_path):
    # a document observed without --stats: no measured series at all; then the stream ends
    proc, base = start(tmp_path, doc=PKG / 'web' / 'sample' / 'diff_after.json')
    try:
        deadline = time.time() + 10
        series = {}
        while time.time() < deadline:
            try:
                series = scrape(base)
            except (urllib.error.URLError, ConnectionError):
                break   # the server went down after the producer exited
            if series[('transport_viz_up', ())] == 0:
                break
            time.sleep(0.05)
        assert series[('transport_viz_up', ())] == 0, series
        assert series[('transport_viz_documents_total', ())] == 3
        assert series[('transport_viz_stats_enabled', ())] == 0
        names = {k[0] for k in series}
        assert 'transport_viz_pair_transport' in names
        assert not {n for n in names if n.startswith('transport_viz_pair_') and
                    n not in ('transport_viz_pair_transport', 'transport_viz_pair_warning')}, names
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait()


# --allow-origin (#313): a page of a listed origin, e.g. the Foxglove app, reads the documents

FOXGLOVE = 'https://app.foxglove.dev'
LOCAL = 'http://localhost:8080'


def request(base, path, origin=None, method='GET'):
    """Status, headers and (but for the event stream) the body of one request."""
    conn = http.client.HTTPConnection(base[len('http://'):], timeout=5)
    try:
        conn.request(method, path, headers={'Origin': origin} if origin else {})
        resp = conn.getresponse()
        if path == '/events' and method == 'GET' and resp.status == 200:
            # the headers, then up to the first document: the stream does not end by itself
            body = b''
            while b'event: document' not in body:
                line = resp.fp.readline()
                assert line, body
                body += line
        else:
            body = resp.read()
        return resp.status, resp.headers, body
    finally:
        conn.close()


def cors(headers):
    return {k: v for k, v in headers.items()
            if k.lower().startswith('access-control-') or k.lower() == 'vary'}


def start_cors(tmp_path, *origins, gated=False):
    gate = tmp_path / 'go'
    if not gated:
        gate.write_text('')
    extra = [str(gate)]
    for value in origins:
        extra += ['--allow-origin', value]
    proc, base = start(tmp_path, src=FAKE_GATED, extra=extra)
    return proc, base, gate


def wait_latest(base, origin=None):
    deadline = time.time() + 5
    while True:
        status, headers, body = request(base, '/latest.json', origin)
        if status == 200 or time.time() > deadline:
            return status, headers, body
        time.sleep(0.05)


def test_no_cors_headers_without_allow_origin(tmp_path):
    proc, base, _ = start_cors(tmp_path)
    try:
        status, headers, body = wait_latest(base, FOXGLOVE)
        assert status == 200 and json.loads(body)['schema_version'] == 1
        assert cors(headers) == {}, headers
        status, headers, body = request(base, '/events', FOXGLOVE)
        assert status == 200 and b'event: document' in body
        assert cors(headers) == {}, headers
        # no preflight either: the base class does not know OPTIONS
        assert request(base, '/events', FOXGLOVE, 'OPTIONS')[0] == 501
    finally:
        proc.kill()
        proc.wait()


def test_allow_origin_echoes_a_listed_origin(tmp_path):
    # repeated, the second in upper case: it is matched as a browser serializes the Origin
    proc, base, gate = start_cors(tmp_path, FOXGLOVE, 'HTTP://LocalHost:8080', gated=True)
    try:
        assert f'allowing the origins {FOXGLOVE} {LOCAL}' in _stderr_line(proc, 'allowing')
        # before the first document: the 503 is readable by the page too
        status, headers, _ = request(base, '/latest.json', FOXGLOVE)
        assert status == 503
        assert cors(headers) == {'Access-Control-Allow-Origin': FOXGLOVE, 'Vary': 'Origin'}
        gate.write_text('')
        for allowed in (FOXGLOVE, LOCAL):
            status, headers, body = wait_latest(base, allowed)
            assert status == 200 and json.loads(body)['schema_version'] == 1
            # the origin echoed, never *, and no credentials
            assert cors(headers) == {'Access-Control-Allow-Origin': allowed, 'Vary': 'Origin'}
            status, headers, body = request(base, '/events', allowed)
            assert status == 200 and b'event: document' in body
            assert headers['Content-Type'].startswith('text/event-stream')
            assert cors(headers) == {'Access-Control-Allow-Origin': allowed, 'Vary': 'Origin'}
        # another origin, a near miss, or none: no ACAO, but the Vary that keeps caches apart
        for other in ('https://evil.example', FOXGLOVE + '/', FOXGLOVE + ':8443',
                      'http://app.foxglove.dev', 'null', None):
            for path in ('/latest.json', '/events'):
                status, headers, _ = request(base, path, other)
                assert status == 200
                assert cors(headers) == {'Vary': 'Origin'}, (other, path, headers)
        # the static files and the metrics stay same-origin
        for path in ('/index.html', '/metrics'):
            status, headers, _ = request(base, path, FOXGLOVE)
            assert status == 200 and cors(headers) == {}, (path, headers)
    finally:
        proc.kill()
        proc.wait()


def _stderr_line(proc, needle):
    for line in proc.stderr:
        if needle in line:
            return line
    return ''


def test_allow_origin_preflight(tmp_path):
    # an EventSource that reconnects sends Last-Event-ID, which needs a preflight
    proc, base, _ = start_cors(tmp_path, FOXGLOVE)
    try:
        for path in ('/events', '/latest.json'):
            status, headers, body = request(base, path, FOXGLOVE, 'OPTIONS')
            assert status == 204 and body == b''
            assert cors(headers) == {'Access-Control-Allow-Origin': FOXGLOVE, 'Vary': 'Origin',
                                     'Access-Control-Allow-Methods': 'GET',
                                     'Access-Control-Allow-Headers': 'Last-Event-ID',
                                     'Access-Control-Max-Age': '600'}, headers
            status, headers, _ = request(base, path, 'https://evil.example', 'OPTIONS')
            assert status == 204 and cors(headers) == {'Vary': 'Origin'}, headers
        assert request(base, '/metrics', FOXGLOVE, 'OPTIONS')[0] == 501
    finally:
        proc.kill()
        proc.wait()


@pytest.mark.parametrize('value', ['*', 'null', FOXGLOVE + '/', 'app.foxglove.dev',
                                   FOXGLOVE + '/path', FOXGLOVE + '?q', 'https://user@x.example',
                                   'http://localhost:99999', 'http://localhost:', ''])
def test_allow_origin_rejects_a_wildcard_or_a_malformed_value(tmp_path, value):
    proc = subprocess.run(
        [sys.executable, str(SERVE), '--port', '0', '--transport-viz', '/bin/false',
         '--allow-origin', FOXGLOVE, '--allow-origin', value],
        capture_output=True, text=True, timeout=10)
    assert proc.returncode == 2, proc.stderr
    assert 'argument --allow-origin' in proc.stderr
    assert ('not allowed' if value in ('*', 'null') else 'SCHEME://HOST[:PORT]') in proc.stderr
    assert 'listening' not in proc.stdout


def load_serve():
    spec = importlib.util.spec_from_file_location('serve', SERVE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@pytest.mark.parametrize('value, expected', [
    (FOXGLOVE, FOXGLOVE),
    ('HTTP://LocalHost:8080', LOCAL),
    (FOXGLOVE + ':443', FOXGLOVE),            # a browser leaves the default port out
    ('http://localhost:80', 'http://localhost'),
    ('https://localhost:80', 'https://localhost:80'),
    ('https://Bücher.example', 'https://xn--bcher-kva.example'),   # punycode, as sent
    ('http://127.0.0.1:8765', 'http://127.0.0.1:8765'),
    ('http://[0:0::1]:8765', 'http://[::1]:8765'),   # compressed, as sent
])
def test_allow_origin_is_written_as_a_browser_sends_it(value, expected):
    assert load_serve().origin(value) == expected


@pytest.mark.parametrize('value, reason', [
    ('http://127.1', 'four decimal numbers'),
    ('http://0x7f.0.0.1', 'four decimal numbers'),
    ('http://010.0.0.1', 'four decimal numbers'),
    ('http://example.0', 'four decimal numbers'),
    ('http://[::ffff:127.0.0.1]', 'IPv6 address'),
    ('http://[fe80::1%251]', 'SCHEME://HOST'),
    ('http://[v1.x]', 'SCHEME://HOST'),                 # brackets hold IPv6 only
    ('http://ex%41mple.com', 'SCHEME://HOST'),
    ('http://localhost\\@app.foxglove.dev', 'SCHEME://HOST'),   # \\ is / to a browser
    ('http://app.foxglove.dev\\', 'SCHEME://HOST'),
    ('http://ex\x00ample.com', 'SCHEME://HOST'),
    ('http://ex\tample.com', 'SCHEME://HOST'),          # urlsplit would drop the tab
    ('file://a', 'only http and https'),
    ('ws://localhost:8080', 'only http and https'),
    # IDNA 2003 (Python) and UTS #46 (browsers) encode these differently
    ('https://straße.example', 'xn-- form'),
    ('https://σς.example', 'xn-- form'),
    ('https://a\u200db.example', 'xn-- form'),
    ('https://a\u200cb.example', 'xn-- form'),
    ('https://a..example', 'not a valid host name'),
    ('https://' + 'a' * 64 + '.example', 'not a valid host name'),
])
def test_allow_origin_rejects_a_host_no_browser_sends(value, reason):
    serve = load_serve()
    with pytest.raises(argparse.ArgumentTypeError, match=reason):
        serve.origin(value)


def test_allow_origin_answers_a_malformed_request(tmp_path):
    # a request the server rejects before it parses the path (no self.path yet) still gets
    # its error page; http.server sends it without a status line, as to an HTTP/0.9 client
    proc, base, _ = start_cors(tmp_path, FOXGLOVE)
    try:
        for request_line, code in ((b'GARBAGE', 400), (b'GET /events HTTP/9.9', 505)):
            reply = raw_request(base, request_line + b'\r\n\r\n')
            assert f'Error code: {code}'.encode() in reply, (request_line, reply)
            # no status line: the version was not understood
            assert reply.startswith(b'<!DOCTYPE HTML') and b'HTTP/1.' not in reply, reply
        # and the server is still up
        assert wait_latest(base, FOXGLOVE)[0] == 200
    finally:
        stderr = stop(proc)
    assert 'Traceback' not in stderr, stderr


def stop(proc):
    """Stop the server the way Ctrl-C does and return its stderr."""
    # SIGTERM, not a kill: the server reaps the fake transport_viz, which holds the stderr
    # pipe open and would keep a read of it waiting
    proc.send_signal(signal.SIGTERM)
    try:
        return proc.communicate(timeout=10)[1]
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait()
        raise


def raw_request(base, data):
    """Send bytes to the server and return all it answers until it closes."""
    host, port = base[len('http://'):].rsplit(':', 1)
    with socket.create_connection((host, int(port)), timeout=5) as sock:
        sock.sendall(data)
        reply = b''
        while True:
            chunk = sock.recv(65536)
            if not chunk:
                return reply
            reply += chunk


def too_many_headers(path):
    # http.client stops at 100 headers: the server answers 431 after it has the path,
    # before it has the headers
    lines = [f'GET {path} HTTP/1.1', f'Origin: {FOXGLOVE}', 'Host: x']
    lines += [f'X-Filler-{i}: {i}' for i in range(101)]
    return ('\r\n'.join(lines) + '\r\n\r\n').encode()


def test_allow_origin_answers_too_many_headers(tmp_path):
    proc, base, _ = start_cors(tmp_path, FOXGLOVE)
    try:
        reply = raw_request(base, too_many_headers('/events'))
        head = reply.split(b'\r\n\r\n', 1)[0].decode()
        assert head.startswith('HTTP/1.0 431 '), reply
        # the path is known, the Origin is not: Vary, but no echo
        assert 'Vary: Origin' in head and 'Access-Control-Allow-Origin' not in head, head
        assert wait_latest(base, FOXGLOVE)[0] == 200
    finally:
        stderr = stop(proc)
    assert 'Traceback' not in stderr, stderr


def serve_in_process(protocol_version='HTTP/1.1', override=True):
    """Run the handler of serve.py in this process; return (server, base)."""
    serve = load_serve()
    stream = serve.Stream()
    stream.push(json.loads(SAMPLE.read_text()))
    handler = serve.make_handler(str(PKG / 'web'), stream, False, [FOXGLOVE])

    class Handler(handler):
        pass

    # serve.py speaks HTTP/1.0 and closes after each answer; 1.1 keeps the connection open
    Handler.protocol_version = protocol_version
    if not override:
        Handler.handle_one_request = http.server.BaseHTTPRequestHandler.handle_one_request
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, f'http://127.0.0.1:{server.server_address[1]}'


def second_answer_after_a_listed_origin(override):
    server, base = serve_in_process(override=override)
    try:
        first = (f'GET /latest.json HTTP/1.1\r\nHost: x\r\nOrigin: {FOXGLOVE}\r\n'
                 '\r\n').encode()
        reply = raw_request(base, first + too_many_headers('/events'))
    finally:
        server.shutdown()
        server.server_close()
    head, rest = reply.split(b'HTTP/1.1 431 ', 1)
    assert head.startswith(b'HTTP/1.1 200 '), reply[:300]
    assert f'Access-Control-Allow-Origin: {FOXGLOVE}'.encode() in head, head[:300]
    return rest.split(b'\r\n\r\n', 1)[0].decode()


def test_allow_origin_does_not_carry_over_to_the_next_request():
    # a listed Origin, then on the same kept-alive connection a request answered 431 before
    # its headers are parsed: the second answer depends on its own request, not the first
    second = second_answer_after_a_listed_origin(override=True)
    assert 'Vary: Origin' in second and 'Access-Control-Allow-Origin' not in second, second
    # the check bites: without clearing the request state, the first Origin is echoed
    stale = second_answer_after_a_listed_origin(override=False)
    assert f'Access-Control-Allow-Origin: {FOXGLOVE}' in stale, stale


# Multi-host P1 (#552): the clock header, the agent object and the non-loopback warning.
def _first_event_data(base):
    conn = http.client.HTTPConnection(base[len('http://'):], timeout=5)
    try:
        conn.request('GET', '/events')
        resp = conn.getresponse()
        assert resp.status == 200
        while True:
            line = resp.fp.readline().decode()
            assert line
            if line.startswith('data: '):
                return json.loads(line[6:])
    finally:
        conn.close()


def _wait_doc(base):
    deadline = time.time() + 5
    while time.time() < deadline:
        status, headers, body = request(base, '/latest.json')
        if status == 200:
            return headers, json.loads(body)
        time.sleep(0.05)
    raise AssertionError('no document')


def test_time_header_on_latest_json_only(tmp_path):
    gate = tmp_path / 'gate'
    proc, base = start(tmp_path, FAKE_GATED, extra=(str(gate),))
    try:
        before = time.time_ns()
        status, headers, _ = request(base, '/latest.json')
        after = time.time_ns()
        assert status == 503
        assert before <= int(headers['X-Transport-Viz-Time-Ns']) <= after
        gate.write_text('')
        deadline = time.time() + 5
        while time.time() < deadline:
            before = time.time_ns()
            status, headers, _ = request(base, '/latest.json')
            after = time.time_ns()
            if status == 200:
                break
            time.sleep(0.05)
        assert status == 200
        assert before <= int(headers['X-Transport-Viz-Time-Ns']) <= after
        for path in ('/metrics', '/events', '/index.html'):
            _, headers, _ = request(base, path)
            assert 'X-Transport-Viz-Time-Ns' not in headers, path
    finally:
        proc.kill()
        proc.wait()


def test_agent_object_in_latest_and_events(tmp_path):
    runs = []
    for i in range(2):
        extra = (str(tmp_path / f'pid{i}'), str(tmp_path / f'm{i}'))
        proc, base = start(tmp_path, FAKE_FOREVER, extra=extra)
        try:
            _, latest = _wait_doc(base)
            event = _first_event_data(base)
            again = _wait_doc(base)[1]
        finally:
            proc.kill()
            proc.wait()
        agent = latest['agent']
        assert set(agent) == {'name', 'boot_id'}
        assert agent['name'] == socket.gethostname() and agent['boot_id']
        assert event['agent'] == agent == again['agent']
        runs.append(agent['boot_id'])
    assert runs[0] != runs[1]


def test_agent_name_overwrites_and_record_is_untouched(tmp_path):
    doc = tmp_path / 'with_agent.json'
    old = {'name': 'old', 'boot_id': 'old'}
    doc.write_text(json.dumps({**json.loads(SAMPLE.read_text()), 'agent': old}))
    record = tmp_path / 'rec.jsonl'
    proc, base = start(tmp_path, FAKE_FOREVER, doc=doc, extra=(
        str(tmp_path / 'pid'), str(tmp_path / 'marker'),
        '--agent-name', 'robot1', '--record', str(record)))
    try:
        agent = _wait_doc(base)[1]['agent']
        assert agent['name'] == 'robot1' and agent['boot_id'] != 'old'
    finally:
        proc.kill()
        proc.wait()
    # the recording is what transport_viz printed, the agent it had included
    recorded = [json.loads(line) for line in record.read_text().splitlines()]
    assert recorded and all(d['agent'] == old for d in recorded)


def test_recording_has_no_agent_of_its_own(tmp_path):
    record = tmp_path / 'rec.jsonl'
    proc, base = start(tmp_path, FAKE, extra=('--record', str(record)))
    try:
        proc.wait(timeout=10)
    finally:
        proc.kill()
        proc.wait()
    recorded = [json.loads(line) for line in record.read_text().splitlines()
                if line.startswith('{')]
    assert len(recorded) == 3 and all('agent' not in d for d in recorded)


def test_empty_agent_name_is_rejected(tmp_path):
    fake = tmp_path / 'fake.py'
    fake.write_text(FAKE)
    fake.chmod(0o755)
    result = subprocess.run([sys.executable, str(SERVE), '--port', '0', '--agent-name', '',
                             '--transport-viz', str(fake), str(SAMPLE)],
                            capture_output=True, text=True, timeout=10)
    assert result.returncode == 2 and '--agent-name' in result.stderr


def test_agent_validates_against_schema(tmp_path):
    schema = json.loads((PKG.parents[1] / 'schema' / 'transport_viz.schema.json').read_text())
    agent = schema['properties']['agent']
    assert agent['required'] == ['name', 'boot_id']
    assert 'agent' not in schema['required']
    assert schema['properties']['schema_version'] == {'const': 1}
    jsonschema = pytest.importorskip('jsonschema')
    doc = json.loads(SAMPLE.read_text())
    jsonschema.validate(doc, schema)
    jsonschema.validate({**doc, 'agent': {'name': 'h', 'boot_id': 'ab'}}, schema)
    proc, base = start(tmp_path, FAKE_FOREVER, extra=(str(tmp_path / 'p'), str(tmp_path / 'm')))
    try:
        served = _wait_doc(base)[1]
    finally:
        proc.kill()
        proc.wait()
    assert 'agent' in served
    jsonschema.validate(served, schema)
    with pytest.raises(jsonschema.ValidationError):
        jsonschema.validate({**doc, 'agent': {'name': 'h'}}, schema)


@pytest.mark.parametrize('bind', ['127.0.0.1', 'localhost'])
def test_loopback_bind_has_no_warning(tmp_path, bind):
    fake = tmp_path / 'fake_transport_viz.py'
    fake.write_text(FAKE_FOREVER)
    fake.chmod(0o755)
    proc = subprocess.Popen([sys.executable, str(SERVE), '--port', '0', '--bind', bind,
                             '--transport-viz', str(fake), str(SAMPLE),
                             str(tmp_path / 'p'), str(tmp_path / 'm')],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        assert 'listening on' in proc.stdout.readline()
        assert 'metrics:' in _stderr_line(proc, 'metrics:')
        proc.terminate()
        assert 'not a loopback' not in proc.stderr.read()
    finally:
        proc.kill()
        proc.wait()


def test_non_loopback_bind_warns_once_and_starts(tmp_path):
    extra = (str(tmp_path / 'p'), str(tmp_path / 'm'), '--bind', '0.0.0.0')
    proc, base = start(tmp_path, FAKE_FOREVER, extra=extra)
    try:
        assert 'not a loopback' in _stderr_line(proc, 'warning')
        assert _wait_doc(base.replace('0.0.0.0', '127.0.0.1'))[1]['schema_version'] == 1
        proc.terminate()
        assert proc.stderr.read().count('not a loopback') == 0
    finally:
        proc.kill()
        proc.wait()


def test_is_loopback():
    spec = importlib.util.spec_from_file_location('transport_viz_web_serve', SERVE)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    for bind in ('127.0.0.1', '127.1.2.3', '::1', 'localhost', 'LOCALHOST'):
        assert module.is_loopback(bind), bind
    for bind in ('0.0.0.0', '::', '192.168.1.8', 'robot1.local', ''):
        assert not module.is_loopback(bind), bind

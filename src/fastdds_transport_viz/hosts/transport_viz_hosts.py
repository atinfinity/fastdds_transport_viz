#!/usr/bin/env python3
# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Fetch the documents of several transport_viz agents and merge them (#556, #558).

``transport_viz_hosts --agent URL [--agent URL ...] --json`` asks every agent (the
``transport_viz_web`` of each host) for ``/latest.json`` and prints one merged document. Per
agent it uses one connection and ``--samples`` GETs: the sample with the smallest round trip
gives the clock offset, the body of the last one is the document. The agents are asked in
parallel. Exit status: 0 if at least one agent answered with a document (connected or
incompatible), 1 if none did, 2 for bad arguments.

Without ``--json`` it stays up and serves the merge over HTTP (default 127.0.0.1:8766): one
thread per agent polls ``/latest.json`` every ``--poll`` seconds over a keep-alive connection
and keeps its clock estimate across polls, one thread merges when an agent's document
changed or once a second. ``/merged.json``, ``/merged/events`` (Server-Sent Events, pushed
only when the merge changed apart from ``observed_at_ns``), ``/hosts/<id>/latest.json`` (the
document of one agent, unchanged) and ``/hosts/<id>/events`` (the same document as Server-Sent
Events: the current one on connect, then one per change of that agent only) are served.
When the web viewer is installed (``web/``
next to the source tree, or ``share/<pkg>/web`` of the install) ``/`` redirects to it and its
files are served read-only; everything else answers 404. There is no authentication: keep
the default loopback bind unless the network is trusted.
"""
import argparse
import http.client
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
import signal
import sys
import threading
import time
import urllib.parse

# The merge library is installed next to this script (and sits next to it in the source tree),
# so the directory of the script itself is the one place to look, symlink-install included.
sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import transport_viz_httpd as tvh  # noqa: E402
import transport_viz_merge as tvm  # noqa: E402

TIME_HEADER = 'X-Transport-Viz-Time-Ns'
DEFAULT_SAMPLES = 16
DEFAULT_TIMEOUT = 5.0
DEFAULT_PORT = 8766
DEFAULT_POLL = 1.0
MERGE_PERIOD = 1.0
CONTENT_TYPES = {
    '.html': 'text/html; charset=utf-8',
    '.js': 'text/javascript; charset=utf-8',
    '.css': 'text/css; charset=utf-8',
    '.json': 'application/json',
    '.svg': 'image/svg+xml',
    '.png': 'image/png',
    '.ico': 'image/x-icon',
    '.map': 'application/json',
    '.ts': 'text/plain; charset=utf-8',
}
NOT_SERVED = ('serve.py', 'README.md', 'test')  # what the install of web/ excludes (CMake)
NO_VIEWER = 'viewer not installed (FTV_INSTALL_WEB=OFF); /merged.json is available\n'


def find_web_dir():
    """Return the directory of the web viewer (it has index.html), or None."""
    here = os.path.dirname(os.path.realpath(__file__))
    for candidate in (os.path.join(here, '..', 'web'),
                      os.path.join(here, '..', '..', 'share', 'fastdds_transport_viz', 'web')):
        if os.path.isfile(os.path.join(candidate, 'index.html')):
            return os.path.realpath(candidate)
    return None


def static_file(web_dir, path):
    """Return the real path of the file ``path`` names under ``web_dir``, or None."""
    name = urllib.parse.unquote(path)
    if '\0' in name or '\\' in name or not name.startswith('/'):
        return None
    parts = name.split('/')[1:]
    if any(p in ('', '.', '..') for p in parts):
        return None
    if parts[0] in NOT_SERVED or parts[-1].endswith('.d.ts'):
        return None
    full = os.path.realpath(os.path.join(web_dir, *parts))
    if os.path.commonpath([web_dir, full]) != web_dir or not os.path.isfile(full):
        return None
    return full


def parse_agent(url):
    """Return (host, port) of an ``http://host[:port]`` URL, or raise ValueError."""
    parts = urllib.parse.urlsplit(url)
    if parts.scheme != 'http' or not parts.hostname:
        raise ValueError('only http://HOST[:PORT] is supported: %r' % url)
    return parts.hostname, parts.port or 80


def sample_once(conn, estimator):
    """
    GET /latest.json once on ``conn``, feed the clock sample to ``estimator``, return the body.

    Raises OSError, http.client.HTTPException or ValueError when the request or the body fails.
    """
    w0, m0 = time.time_ns(), time.monotonic_ns()
    conn.request('GET', '/latest.json')
    response = conn.getresponse()
    w1, m1 = time.time_ns(), time.monotonic_ns()
    body = response.read()
    if response.status != 200:
        raise OSError('HTTP %d %s' % (response.status, response.reason))
    stamp = response.getheader(TIME_HEADER)
    if stamp is not None:
        try:
            estimator.add(int(stamp), w0, w1, m0, m1)
        except ValueError:
            pass
    return json.loads(body.decode('utf-8'))


def fetch(url, samples, timeout):
    """
    Fetch /latest.json ``samples`` times over one connection and return a host dict.

    The dict is what ``transport_viz_merge.merge`` takes: ``key``, ``name``, ``state`` and,
    when an agent answered, ``document`` and ``clock`` (absent without the time header).
    """
    host, port = parse_agent(url)
    name = '%s:%d' % (host, port)
    estimator = tvm.ClockEstimator(max(samples, 1))
    document = None
    first = time.monotonic()
    conn = http.client.HTTPConnection(host, port, timeout=timeout)
    try:
        for i in range(max(samples, 1)):
            if i and time.monotonic() - first > timeout:
                break  # the whole sampling is bounded by the timeout too
            document = sample_once(conn, estimator)
    except (OSError, http.client.HTTPException, ValueError) as e:
        return {'key': url, 'name': name, 'state': 'unreachable',
                'error': '%s: %s' % (type(e).__name__, e) if str(e) else type(e).__name__}
    finally:
        conn.close()
    if not isinstance(document, dict):
        return {'key': url, 'name': name, 'state': 'unreachable',
                'error': 'the document is not a JSON object'}
    agent = document.get('agent')
    if isinstance(agent, dict) and agent.get('name'):
        name = str(agent['name'])
    return {'key': url, 'name': name, 'state': 'connected', 'document': document,
            'clock': estimator.best()}


def fetch_all(urls, samples, timeout):
    """Fetch every agent in its own thread; the result keeps the order of ``urls``."""
    results = [None] * len(urls)

    def work(i, url):
        results[i] = fetch(url, samples, timeout)

    threads = [threading.Thread(target=work, args=(i, u), daemon=True)
               for i, u in enumerate(urls)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    return results


class Hub:
    """The trackers of all agents, the latest merge and the stream of merged documents."""

    def __init__(self, urls, samples, poll, timeout):
        """Prepare one tracker and one clock estimator per URL."""
        self.urls = urls
        self.samples = samples
        self.poll = poll
        self.timeout = timeout
        self.trackers = []
        for url in urls:
            host, port = parse_agent(url)
            self.trackers.append(tvm.HostTracker(url, '%s:%d' % (host, port)))
        self.lock = threading.Lock()
        self.changed = threading.Event()
        self.stop = threading.Event()
        self.stream = tvh.Stream()
        self.host_streams = {url: tvh.Stream() for url in urls}   # one per agent, by URL
        self._host_last = {}    # URL -> the document last pushed to its stream
        self._host_state = {}   # URL -> connected / stale / unreachable, as last told
        self.current = None     # the latest merge, refreshed every round
        self._last_pushed = None

    def poll_agent(self, i):
        """Poll one agent until stopped: GET /latest.json, track it, wake the merger."""
        url, tracker = self.urls[i], self.trackers[i]
        host, port = parse_agent(url)
        estimator = tvm.ClockEstimator(self.samples)
        conn = None
        while not self.stop.is_set():
            try:
                if conn is None:
                    conn = http.client.HTTPConnection(host, port, timeout=self.timeout)
                document = sample_once(conn, estimator)
                if not isinstance(document, dict):
                    raise ValueError('the document is not a JSON object')
                with self.lock:
                    agent = document.get('agent')
                    if isinstance(agent, dict) and agent.get('name'):
                        tracker.name = str(agent['name'])
                    tracker.success(document, estimator.best(), time.monotonic_ns())
            except (OSError, http.client.HTTPException, ValueError) as e:
                if conn is not None:
                    conn.close()
                conn = None     # the next round connects anew
                text = '%s: %s' % (type(e).__name__, e) if str(e) else type(e).__name__
                with self.lock:
                    tracker.failure(text, time.monotonic_ns())
            self.changed.set()
            self.stop.wait(self.poll)
        if conn is not None:
            conn.close()

    def merge_once(self):
        """Merge the trackers now; push to the stream when the result changed."""
        with self.lock:
            hosts = [t.host(time.monotonic_ns()) for t in self.trackers]
        merged = tvm.merge(hosts, time.time_ns())
        compare = {k: v for k, v in merged.items() if k != 'observed_at_ns'}
        with self.lock:
            self.current = merged
            push = compare != self._last_pushed
            self._last_pushed = compare
        if push:
            self.stream.push(merged)
        self.push_hosts(merged)

    def push_hosts(self, merged):
        """Push the document of every agent whose document changed to its own stream."""
        for entry in merged['hosts']:
            stream = self.host_streams.get(entry['key'])
            if stream is None:
                continue
            key, state = entry['key'], entry['state']
            document = entry.get('document')
            if state == 'connected' and document is not None:
                changed = document != self._host_last.get(key)
                if self._host_state.get(key) != 'connected' or changed:
                    self._host_state[key] = 'connected'
                    self._host_last[key] = document
                    stream.push(document)
            elif self._host_state.get(key) != state:
                # a state change: tell the subscribers once, keep the stream open
                self._host_state[key] = state
                if state == 'unreachable':
                    message = 'the agent of host %s is unreachable: %s' % (
                        entry['id'], entry.get('error') or 'no document yet')
                elif state == 'incompatible':
                    message = 'the agent of host %s is incompatible: %s' % (
                        entry['id'], entry.get('error') or 'unknown reason')
                else:
                    message = 'the agent of host %s has sent no new document for a while' % \
                        entry['id']
                stream.set_status({'state': state, 'message': message},
                                  keep_document=document is not None)

    def host_stream(self, host_id):
        """Return the stream of the agent whose id is ``host_id``, or None if unknown."""
        with self.lock:
            merged = self.current
        for entry in (merged or {}).get('hosts', []):
            if entry['id'] == host_id:
                return self.host_streams.get(entry['key'])
        return None

    def merge_loop(self):
        """Merge when an agent updated or every ``MERGE_PERIOD`` seconds, until stopped."""
        while not self.stop.is_set():
            self.changed.clear()    # a wake-up during the merge is kept for the next round
            self.merge_once()
            self.changed.wait(MERGE_PERIOD)

    def start(self):
        """Start the poller threads and the merge thread (all daemon threads)."""
        for i in range(len(self.urls)):
            threading.Thread(target=self.poll_agent, args=(i,), daemon=True).start()
        threading.Thread(target=self.merge_loop, daemon=True).start()

    def host_document(self, host_id):
        """Return (status, document) for /hosts/<id>/latest.json."""
        with self.lock:
            merged = self.current
        for entry in (merged or {}).get('hosts', []):
            if entry['id'] == host_id:
                if 'document' in entry:
                    return 200, entry['document']
                return 503, None
        return 404, None


def make_handler(hub, web_dir=None):
    """Return the request handler class serving ``hub`` (and ``web_dir`` when given)."""

    class Handler(BaseHTTPRequestHandler):

        def do_GET(self):
            path = urllib.parse.urlsplit(self.path).path
            if path == '/merged.json':
                with hub.lock:
                    merged = hub.current
                if merged is None:
                    self.reply(503, 'no merged document yet\n')
                else:
                    tvh.send_json(self, merged)
            elif path == '/merged/events':
                tvh.serve_event_stream(self, hub.stream)
            elif path.startswith('/hosts/') and path.endswith('/events'):
                host_id = urllib.parse.unquote(path[len('/hosts/'):-len('/events')])
                stream = hub.host_stream(host_id)
                if stream is None:
                    self.reply(404, 'unknown host id; see /hosts/<id>/events\n')
                else:
                    tvh.serve_event_stream(self, stream)
            elif path.startswith('/hosts/') and path.endswith('/latest.json'):
                host_id = urllib.parse.unquote(path[len('/hosts/'):-len('/latest.json')])
                status, document = hub.host_document(host_id)
                if status == 200:
                    tvh.send_json(self, document)
                elif status == 503:
                    self.reply(503, 'no document yet\n')
                else:
                    self.reply(404, 'unknown host id; see /hosts/<id>/latest.json\n')
            elif web_dir is None:
                self.reply(404, NO_VIEWER)
            elif path == '/':
                self.send_response(302)
                self.send_header('Location', '/index.html?live=merged')
                self.send_header('Content-Length', '0')
                self.end_headers()
            elif path == '/latest.json':
                self.reply(404, 'not available on the merge server; use /hosts/<id>/latest.json\n')
            elif path == '/events':
                self.reply(404, 'not available on the merge server; use /hosts/<id>/events '
                                'or /merged/events\n')
            elif path == '/metrics':
                self.reply(404, 'not available on the merge server\n')
            else:
                self.send_static(path)

        def send_static(self, path):
            full = static_file(web_dir, path)
            if full is None:
                self.reply(404, 'not found\n')
                return
            try:
                with open(full, 'rb') as f:
                    body = f.read()
            except OSError:
                self.reply(404, 'not found\n')
                return
            ctype = CONTENT_TYPES.get(os.path.splitext(full)[1].lower(),
                                      'application/octet-stream')
            self.send_response(200)
            self.send_header('Content-Type', ctype)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            self.wfile.write(body)

        def reply(self, status, text):
            body = text.encode()
            self.send_response(status)
            self.send_header('Content-Type', 'text/plain; charset=utf-8')
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *args):
            pass

    return Handler


def serve(args):
    """Poll the agents and serve the merge until interrupted; return the exit status."""
    hub = Hub(args.agent, args.samples, args.poll, args.timeout)
    web_dir = find_web_dir()
    # SIGTERM and SIGHUP take the Ctrl-C path, so that they end the process with status 0,
    # also when one arrives before the server runs.
    for name in ('SIGTERM', 'SIGHUP'):
        signum = getattr(signal, name, None)
        if signum is not None:
            signal.signal(signum, signal.default_int_handler)
    server = None
    try:
        if not tvh.is_loopback(args.bind):
            sys.stderr.write(tvh.bind_warning('transport_viz_hosts', args.bind) + '\n')
        try:
            server = ThreadingHTTPServer((args.bind, args.port), make_handler(hub, web_dir))
        except OSError as e:
            sys.stderr.write('transport_viz_hosts: cannot listen on %s:%d: %s\n'
                             % (args.bind, args.port, e))
            return 1
        server.daemon_threads = True
        if web_dir is None:
            sys.stderr.write('transport_viz_hosts: no viewer is served; the API only\n')
        host, port = server.server_address[:2]
        print('transport_viz_hosts: listening on http://%s:%d/'
              % ('[%s]' % host if ':' in host else host, port), flush=True)
        hub.start()
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        hub.stop.set()
        # the handler threads are daemons: let them send ``ended`` before the process exits
        deadline = time.monotonic() + 2     # one deadline for all the streams
        for stream in [hub.stream] + list(hub.host_streams.values()):
            stream.end('transport_viz_hosts stopped',
                       drain=max(0.0, deadline - time.monotonic()))
        if server is not None:
            server.server_close()
    return 0


def build_parser():
    """Return the argument parser."""
    parser = argparse.ArgumentParser(
        prog='transport_viz_hosts',
        description='Merge the documents of several transport_viz agents (transport_viz_web '
                    'of each host) into one.')
    parser.add_argument('--agent', action='append', default=[], metavar='URL',
                        help='http://HOST[:PORT] of an agent; repeat for every host')
    parser.add_argument('--json', action='store_true',
                        help='print the merged document once and exit; without it the tool '
                             'keeps running and serves the merge over HTTP')
    parser.add_argument('--bind', default='127.0.0.1', metavar='ADDR',
                        help='address to listen on (default %(default)s); the server has no '
                             'authentication')
    parser.add_argument('--port', type=int, default=DEFAULT_PORT, metavar='N',
                        help='port to listen on, 0 for a free one (default %(default)s)')
    parser.add_argument('--poll', type=float, default=DEFAULT_POLL, metavar='SEC',
                        help='seconds between the GETs of one agent when serving '
                             '(default %(default)s)')
    parser.add_argument('--samples', type=int, default=DEFAULT_SAMPLES, metavar='N',
                        help='GETs per agent for the clock estimate; when serving, the number '
                             'of recent GETs the estimate looks at (default %(default)s)')
    parser.add_argument('--timeout', type=float, default=DEFAULT_TIMEOUT, metavar='SEC',
                        help='socket timeout of one request; no new sample is taken once '
                             'this long has passed since the first request '
                             '(default %(default)s)')
    return parser


def main(argv=None):
    """Run the tool and return the exit status."""
    parser = build_parser()
    args = parser.parse_args(argv)
    if not args.agent:
        parser.error('at least one --agent URL is required')
    if args.samples < 1:
        parser.error('--samples must be at least 1')
    if args.timeout <= 0:
        parser.error('--timeout must be positive')
    if args.poll <= 0:
        parser.error('--poll must be positive')
    if not 0 <= args.port <= 65535:
        parser.error('--port must be between 0 and 65535')
    seen = set()
    for url in args.agent:
        key = url[:-1] if url.endswith('/') else url
        if key in seen:
            parser.error('--agent given twice: %s' % url)
        seen.add(key)
        try:
            parse_agent(url)
        except ValueError as e:
            parser.error(str(e))
    if not args.json:
        return serve(args)
    hosts = fetch_all(args.agent, args.samples, args.timeout)
    merged = tvm.merge(hosts, time.time_ns())
    ids = {}
    for entry in merged['hosts']:
        ids.setdefault(entry['name'], []).append(entry)
    for name, entries in sorted(ids.items()):
        if len(entries) > 1:
            sys.stderr.write('warning: %d agents are named %r; their ids are %s\n'
                             % (len(entries), name, ', '.join(e['id'] for e in entries)))
    for entry in merged['hosts']:
        if entry['state'] != 'connected':
            sys.stderr.write('warning: %s (%s): %s%s\n' % (
                entry['id'], entry['key'], entry['state'],
                ': ' + entry['error'] if entry.get('error') else ''))
    json.dump(merged, sys.stdout, indent=2)
    sys.stdout.write('\n')
    answered = any(e['state'] in ('connected', 'incompatible') for e in merged['hosts'])
    return 0 if answered else 1


if __name__ == '__main__':
    sys.exit(main())

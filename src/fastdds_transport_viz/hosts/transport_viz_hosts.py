#!/usr/bin/env python3
# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Fetch the documents of several transport_viz agents and merge them (#556).

``transport_viz_hosts --agent URL [--agent URL ...] --json`` asks every agent (the
``transport_viz_web`` of each host) for ``/latest.json`` and prints one merged document. Per
agent it uses one connection and ``--samples`` GETs: the sample with the smallest round trip
gives the clock offset, the body of the last one is the document. The agents are asked in
parallel. Exit status: 0 if at least one agent answered with a document (connected or
incompatible), 1 if none did, 2 for bad arguments.
"""
import argparse
import http.client
import json
import os
import sys
import threading
import time
import urllib.parse

# The merge library is installed next to this script (and sits next to it in the source tree),
# so the directory of the script itself is the one place to look, symlink-install included.
sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import transport_viz_merge as tvm  # noqa: E402

TIME_HEADER = 'X-Transport-Viz-Time-Ns'
DEFAULT_SAMPLES = 16
DEFAULT_TIMEOUT = 5.0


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


def build_parser():
    """Return the argument parser."""
    parser = argparse.ArgumentParser(
        prog='transport_viz_hosts',
        description='Merge the documents of several transport_viz agents (transport_viz_web '
                    'of each host) into one.')
    parser.add_argument('--agent', action='append', default=[], metavar='URL',
                        help='http://HOST[:PORT] of an agent; repeat for every host')
    parser.add_argument('--json', action='store_true',
                        help='print the merged document once and exit (required for now)')
    parser.add_argument('--samples', type=int, default=DEFAULT_SAMPLES, metavar='N',
                        help='GETs per agent for the clock estimate (default %(default)s)')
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
    if not args.json:
        parser.error('--json is required: only the single merged document is available yet')
    if args.samples < 1:
        parser.error('--samples must be at least 1')
    if args.timeout <= 0:
        parser.error('--timeout must be positive')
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

#!/usr/bin/env python3
"""Transport report of real ROS 2 stacks from `transport_viz --json` documents (#496); no ROS.

    python3 scripts/stack_report.py [--csv FILE] DOC.viz.json[.gz]...

DOC is what scripts/scale_measure.py saves as <label>.viz.json (gzip is read too). The stack
is the file name without `.viz.json[.gz]`. Per stack two rows are printed as a Markdown table,
and written to FILE as CSV with --csv: one over the pairs of all topic kinds, one over those of
`kind == topic` only. The definitions:

  participants  the distinct participants among the writers and readers of the topics of the row
  pairs         the topics[].pairs[] whose transport is not NONE
  unintended    transport UDPv4 or UDPv6 and no `different-host` among the reasons: the
                writer and the reader are on one host and still use UDP
  top reasons   reasons of the unintended pairs, most frequent first, at most 5 as code:count
  top problems  the same for problem_codes

Exit status: 0, 1 if a document cannot be read, 2 for a usage error.
"""
import argparse
import collections
import csv
import gzip
import json
import os
import sys

UDP = ('UDPv4', 'UDPv6')
TOP = 5
SUFFIXES = ('.viz.json.gz', '.viz.json', '.json.gz', '.json')
COLUMNS = ['stack', 'scope', 'participants', 'topics', 'pairs', 'unintended_udp',
           'unintended_udp_percent', 'top_reasons', 'top_problem_codes']


def load(path):
    """The JSON document of a plain or gzipped file."""
    opener = gzip.open if path.endswith('.gz') else open
    with opener(path, 'rt', encoding='utf-8') as f:
        return json.load(f)


def stack_name(path):
    """The file name without its `.viz.json[.gz]` suffix."""
    name = os.path.basename(path)
    for suffix in SUFFIXES:
        if name.endswith(suffix):
            return name[:-len(suffix)]
    return name


def is_unintended(pair):
    """Same host, yet UDP: a UDP transport without `different-host` among the reasons."""
    return pair.get('transport') in UDP and 'different-host' not in (pair.get('reasons') or [])


def top(counter):
    """`code:count` of the most frequent codes, at most TOP, ties in name order."""
    ranked = sorted(counter.items(), key=lambda kv: (-kv[1], kv[0]))[:TOP]
    return ' '.join(f'{code}:{count}' for code, count in ranked)


def summarize(stack, document, kind):
    """The row of one stack over all kinds (kind None) or one topic kind."""
    pairs = unintended = 0
    topics, participants = set(), set()
    reasons, problems = collections.Counter(), collections.Counter()
    for topic in document.get('topics') or []:
        if kind is not None and topic.get('kind') != kind:
            continue
        for side in ('writers', 'readers'):
            participants.update(e['participant_guid_prefix'] for e in topic.get(side) or []
                                if e.get('participant_guid_prefix'))
        for pair in topic.get('pairs') or []:
            if pair.get('transport') in (None, 'NONE'):
                continue
            pairs += 1
            topics.add(topic.get('topic'))
            if is_unintended(pair):
                unintended += 1
                reasons.update(pair.get('reasons') or [])
                problems.update(pair.get('problem_codes') or [])
    return {
        'stack': stack,
        'scope': 'all kinds' if kind is None else f'kind {kind}',
        'participants': len(participants),
        'topics': len(topics),
        'pairs': pairs,
        'unintended_udp': unintended,
        'unintended_udp_percent': f'{100.0 * unintended / pairs:.1f}' if pairs else '',
        'top_reasons': top(reasons),
        'top_problem_codes': top(problems),
    }


def rows_of(stack, document):
    """The two rows of a stack: all kinds, then `kind == topic`."""
    return [summarize(stack, document, None), summarize(stack, document, 'topic')]


def markdown(rows):
    """The rows as a Markdown table."""
    lines = ['| ' + ' | '.join(COLUMNS) + ' |', '|' + '---|' * len(COLUMNS)]
    for row in rows:
        cells = [str(row[c]).replace('|', '\\|') for c in COLUMNS]
        lines.append('| ' + ' | '.join(cells) + ' |')
    return '\n'.join(lines) + '\n'


def write_csv(path, rows):
    """The rows as CSV."""
    with open(path, 'w', newline='', encoding='utf-8') as f:
        writer = csv.DictWriter(f, fieldnames=COLUMNS)
        writer.writeheader()
        writer.writerows(rows)


def main(argv):
    """Print the report; return the exit status."""
    ap = argparse.ArgumentParser(prog='stack_report.py', description=__doc__.split('\n')[0])
    ap.add_argument('docs', nargs='+', metavar='DOC', help='.viz.json or .viz.json.gz')
    ap.add_argument('--csv', metavar='FILE', help='also write the rows as CSV')
    try:
        args = ap.parse_args(argv[1:])
    except SystemExit as e:
        return int(e.code or 0)
    rows = []
    for path in args.docs:
        try:
            document = load(path)
        except (OSError, ValueError) as e:
            print(f'{path}: {e}', file=sys.stderr)
            return 1
        if not isinstance(document, dict):
            print(f'{path}: not a transport_viz document (a JSON object)', file=sys.stderr)
            return 1
        rows += rows_of(stack_name(path), document)
    sys.stdout.write(markdown(rows))
    if args.csv:
        write_csv(args.csv, rows)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))

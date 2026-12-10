#!/usr/bin/env python3
"""Prediction accuracy of transport_viz from `--json --stats` documents (#500); no ROS.
    python3 scripts/accuracy_report.py [--csv FILE] [--baseline] DOC.viz.json[.gz]...
DOC is one run with `--stats` (gzip is read too); its name without `.viz.json[.gz]` is the
configuration. The prediction is rebuilt from the document: the `transport` of a pair, except
that a pair with the warning `datasharing-not-used` was predicted DATA_SHARING (the judgement
of the measurement overwrote it). The measurement is `measured.transports`. Per pair:
  match         the prediction is among the measured transports, or `datasharing-confirmed-*`
                (`measured-locator-mismatch` still has the right kind: counted, own column)
  mismatch      `measured-transport-mismatch`, `datasharing-not-used`, or the measured
                transports do not hold the prediction
  unverifiable  nothing to compare: no measurement, intra-process, no traffic, an ambiguous
                data-sharing pair, incompatible QoS or type, a split SHM namespace
Pairs whose transport is NONE are not counted. The headline unit is the participant pair: the
statistics are kept per participant, so the pairs of one (writer, reader) GUID prefix pair
(rosout, parameter_events, ...) are one observation. It is a mismatch if any of its pairs
is one, else a match if any is, else unverifiable. The rate is match / (match + mismatch);
a rate by pairs is printed next to it. Unverifiable ones are listed by reason code.
--baseline: for DOC `X.viz.json[.gz]` the run without `--stats` is `X.nostats.viz.json[.gz]`
next to it; its transports must equal the rebuilt predictions, joined by topic, writer node and
reader node (GUIDs differ between runs). Files named `*.nostats.*` in the arguments are
skipped. Any difference is listed and gives exit status 1.
Exit status: 0, 1 if a document cannot be read or a baseline differs, 2 for a usage error.
"""
import argparse
import collections
import csv
import gzip
import json
import os
import sys

SUFFIXES = ('.viz.json.gz', '.viz.json', '.json.gz', '.json')
BASELINE_TAG = '.nostats'
MATCH, MISMATCH, UNVERIFIABLE = 'match', 'mismatch', 'unverifiable'
DATA_SHARING = 'DATA_SHARING'
# Warnings that say nothing was measured for the pair, in the order the reason is chosen.
NO_TRAFFIC_WARNINGS = ('stats-writer-instance-limit-suspected', 'no-traffic-observed',
                       'delivered-without-measured-traffic', 'stats-not-enabled-on-writer')
# Reasons and warnings of pairs that never match in Fast DDS or whose SHM namespace is split.
UNMATCHED_CODES = ('qos-incompatible', 'type-name-mismatch', 'type-information-mismatch',
                   'shm-ipc-namespace-split')
COLUMNS = ['config', 'pp_match', 'pp_mismatch', 'pp_unverifiable', 'pp_match_percent',
           'pairs_match', 'pairs_mismatch', 'pairs_unverifiable', 'pairs_match_percent',
           'locator_mismatch']
TOTAL = 'TOTAL'


def load(path):
    """The JSON document of a plain or gzipped file."""
    opener = gzip.open if path.endswith('.gz') else open
    with opener(path, 'rt', encoding='utf-8') as f:
        return json.load(f)


def split_suffix(path):
    """(directory, name, suffix) of a file name; the suffix is `.viz.json[.gz]`-like."""
    directory, name = os.path.split(path)
    for suffix in SUFFIXES:
        if name.endswith(suffix):
            return directory, name[:-len(suffix)], suffix
    return directory, name, ''


def config_name(path):
    """The file name without its `.viz.json[.gz]` suffix."""
    return split_suffix(path)[1]


def baseline_path(path):
    """`X.nostats.viz.json[.gz]` next to `X.viz.json[.gz]`."""
    directory, name, suffix = split_suffix(path)
    return os.path.join(directory, name + BASELINE_TAG + suffix)


def prefix_of(guid):
    """The participant GUID prefix of `<prefix>|<entity id>`."""
    return (guid or '').split('|')[0]


def predicted_transport(pair):
    """The transport predicted before the measurement was applied."""
    if 'datasharing-not-used' in (pair.get('warnings') or []):
        return DATA_SHARING
    return pair.get('transport')


def classify(pair):
    """(verdict, code, predicted, measured) of one pair; code names the unverifiable
    reason, the mismatch or the match."""
    reasons = pair.get('reasons') or []
    warnings = pair.get('warnings') or []
    codes = reasons + warnings
    predicted = predicted_transport(pair)
    measured = pair.get('measured') or {}
    transports = list(measured.get('transports') or [])

    def verdict(kind, code):
        return kind, code, predicted, transports

    if not measured.get('available'):
        return verdict(UNVERIFIABLE, 'measured-unavailable')
    for code in UNMATCHED_CODES:
        if any(c == code or c.startswith(code + '-') for c in codes):
            return verdict(UNVERIFIABLE, code)
    if 'intra-process' in reasons:
        return verdict(UNVERIFIABLE, 'intra-process')
    if 'datasharing-not-used' in warnings:
        return verdict(MISMATCH, 'datasharing-not-used')
    for code in codes:
        if code.startswith('datasharing-confirmed-'):
            return verdict(MATCH, code)
    for code in codes:
        if (code.startswith('datasharing-ambiguous-') or
                code in ('datasharing-no-delivery-observed', 'datasharing-unverified-by-traffic')):
            return verdict(UNVERIFIABLE, code)
    if 'measured-transport-mismatch' in warnings:
        return verdict(MISMATCH, 'measured-transport-mismatch')
    if not transports:
        for code in NO_TRAFFIC_WARNINGS:
            if code in warnings:
                return verdict(UNVERIFIABLE, code)
        return verdict(UNVERIFIABLE, 'no-measured-transport')
    if predicted in transports:
        return verdict(MATCH, 'measured')
    return verdict(MISMATCH, 'transport-not-measured')


def pairs_of(document):
    """(topic, pair) of every pair whose transport is not NONE."""
    for topic in document.get('topics') or []:
        for pair in topic.get('pairs') or []:
            if pair.get('transport') in (None, 'NONE'):
                continue
            yield topic, pair


def percent(match, mismatch):
    """match / (match + mismatch) in percent, empty without a verifiable one."""
    total = match + mismatch
    return f'{100.0 * match / total:.1f}' if total else ''


def analyze(config, document):
    """The row, the mismatching pairs and the unverifiable reasons of one document."""
    by_pp = collections.defaultdict(list)       # (writer prefix, reader prefix) -> [verdict]
    counts = collections.Counter()
    locator_mismatch = 0
    mismatches = []
    unverifiable = collections.Counter()       # code -> pairs
    for topic, pair in pairs_of(document):
        kind, code, predicted, transports = classify(pair)
        counts[kind] += 1
        key = (prefix_of(pair.get('writer_guid')), prefix_of(pair.get('reader_guid')))
        by_pp[key].append(kind)
        if 'measured-locator-mismatch' in (pair.get('warnings') or []):
            locator_mismatch += 1
        if kind == UNVERIFIABLE:
            unverifiable[code] += 1
        elif kind == MISMATCH:
            mismatches.append({
                'config': config, 'topic': topic.get('topic'),
                'writer_node': pair.get('writer_node'), 'reader_node': pair.get('reader_node'),
                'predicted': predicted, 'measured': ','.join(transports) or '-',
                'warnings': ' '.join(pair.get('warnings') or []),
            })
    pp = collections.Counter()
    for entries in by_pp.values():
        kinds = set(entries)
        if MISMATCH in kinds:
            pp[MISMATCH] += 1
        elif MATCH in kinds:
            pp[MATCH] += 1
        else:
            pp[UNVERIFIABLE] += 1
    row = {
        'config': config,
        'pp_match': pp[MATCH], 'pp_mismatch': pp[MISMATCH], 'pp_unverifiable': pp[UNVERIFIABLE],
        'pp_match_percent': percent(pp[MATCH], pp[MISMATCH]),
        'pairs_match': counts[MATCH], 'pairs_mismatch': counts[MISMATCH],
        'pairs_unverifiable': counts[UNVERIFIABLE],
        'pairs_match_percent': percent(counts[MATCH], counts[MISMATCH]),
        'locator_mismatch': locator_mismatch,
    }
    return row, mismatches, unverifiable


def total_row(rows):
    """The sum of the rows."""
    total = {'config': TOTAL}
    for column in COLUMNS[1:]:
        if not column.endswith('_percent'):
            total[column] = sum(r[column] for r in rows)
    total['pp_match_percent'] = percent(total['pp_match'], total['pp_mismatch'])
    total['pairs_match_percent'] = percent(total['pairs_match'], total['pairs_mismatch'])
    return total


def predictions_by_key(document):
    """(topic, writer node, reader node) -> sorted rebuilt predictions."""
    keys = collections.defaultdict(list)
    for topic, pair in pairs_of(document):
        keys[(topic.get('topic'), pair.get('writer_node'), pair.get('reader_node'))].append(
            predicted_transport(pair))
    return {k: sorted(v) for k, v in keys.items()}


def transports_by_key(document):
    """(topic, writer node, reader node) -> sorted `transport` of a run without `--stats`."""
    keys = collections.defaultdict(list)
    for topic, pair in pairs_of(document):
        keys[(topic.get('topic'), pair.get('writer_node'), pair.get('reader_node'))].append(
            pair.get('transport'))
    return {k: sorted(v) for k, v in keys.items()}


def baseline_differences(config, document, baseline):
    """The keys whose rebuilt predictions differ from the transports of the baseline run."""
    predicted = predictions_by_key(document)
    plain = transports_by_key(baseline)
    out = []
    for key in sorted(set(predicted) | set(plain), key=str):
        if predicted.get(key) != plain.get(key):
            out.append({'config': config, 'topic': key[0], 'writer_node': key[1],
                        'reader_node': key[2],
                        'rebuilt': ','.join(predicted.get(key) or ['-']),
                        'baseline': ','.join(plain.get(key) or ['-'])})
    return out, len(set(predicted) | set(plain))


def cell(value):
    """A Markdown table cell."""
    return str(value).replace('|', '\\|')


def table(columns, rows):
    """Rows (dicts) as a Markdown table."""
    lines = ['| ' + ' | '.join(columns) + ' |', '|' + '---|' * len(columns)]
    for row in rows:
        lines.append('| ' + ' | '.join(cell(row[c]) for c in columns) + ' |')
    return '\n'.join(lines) + '\n'


def write_csv(path, rows):
    """The rows as CSV."""
    with open(path, 'w', newline='', encoding='utf-8') as f:
        writer = csv.DictWriter(f, fieldnames=COLUMNS)
        writer.writeheader()
        writer.writerows(rows)


def report(rows, mismatches, unverifiable, differences, checked):
    """The whole Markdown report."""
    out = ['## Accuracy by configuration\n', table(COLUMNS, rows)]
    out.append('\n## Mismatches\n')
    if mismatches:
        out.append(table(['config', 'topic', 'writer_node', 'reader_node', 'predicted',
                          'measured', 'warnings'], mismatches))
    else:
        out.append('None.\n')
    out.append('\n## Unverifiable pairs by reason\n')
    if unverifiable:
        out.append(table(['config', 'reason', 'pairs'], unverifiable))
    else:
        out.append('None.\n')
    if checked is not None:
        out.append('\n## Baseline differences\n')
        if differences:
            out.append(table(['config', 'topic', 'writer_node', 'reader_node', 'rebuilt',
                              'baseline'], differences))
        else:
            out.append(f'None; {checked} keys compared.\n')
    return ''.join(out)


def read_document(path):
    """The document of a file, or None after a message on stderr."""
    try:
        document = load(path)
    except (OSError, ValueError) as e:
        print(f'{path}: {e}', file=sys.stderr)
        return None
    if not isinstance(document, dict):
        print(f'{path}: not a transport_viz document (a JSON object)', file=sys.stderr)
        return None
    return document


def main(argv):
    """Print the report; return the exit status."""
    ap = argparse.ArgumentParser(prog='accuracy_report.py', description=__doc__.split('\n')[0])
    ap.add_argument('docs', nargs='+', metavar='DOC', help='.viz.json or .viz.json.gz')
    ap.add_argument('--csv', metavar='FILE', help='also write the table as CSV')
    ap.add_argument('--baseline', action='store_true',
                    help='compare with the X.nostats.viz.json[.gz] run next to each DOC')
    try:
        args = ap.parse_args(argv[1:])
    except SystemExit as e:
        return int(e.code or 0)
    rows, mismatches, unverifiable, differences = [], [], [], []
    checked = 0 if args.baseline else None
    for path in args.docs:
        config = config_name(path)
        if config.endswith(BASELINE_TAG):
            continue
        document = read_document(path)
        if document is None:
            return 1
        row, mism, unver = analyze(config, document)
        rows.append(row)
        mismatches += mism
        unverifiable += [{'config': config, 'reason': code, 'pairs': n}
                         for code, n in sorted(unver.items(), key=lambda kv: (-kv[1], kv[0]))]
        if args.baseline:
            baseline = read_document(baseline_path(path))
            if baseline is None:
                return 1
            diff, n = baseline_differences(config, document, baseline)
            differences += diff
            checked += n
    if rows:
        rows.append(total_row(rows))
    sys.stdout.write(report(rows, mismatches, unverifiable, differences, checked))
    if args.csv:
        write_csv(args.csv, rows)
    return 1 if differences else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))

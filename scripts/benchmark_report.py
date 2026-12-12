#!/usr/bin/env python3
"""Transport benchmark tables (UDPv4 / SHM / data-sharing / +loan) from the raw JSON of
scripts/transport_benchmark.py; no ROS, stdlib only.
    python3 scripts/benchmark_report.py DOC.json[.gz]
DOC (plain or gzipped) is one JSON object:
  {"schema": 1, "distro": "jazzy",
   "environment": {...},      free-form: host, kernel, governor, image digest, cpus, hz, ...
   "cells": [{
     "size": 1024,            payload bytes
     "column": "udpv4",       udpv4 | shm | ds | ds_loan
     "expected_transport": "UDPv4",
     "observed_transport": "UDPv4",   from the tool snapshot; null if never observed
     "supported": true,       false: the column is n/a for this size (e.g. loan unavailable)
     "note": "",              why unsupported, shown in a footnote
     "repeats": [{
       "sent": 900, "received": 900,   messages in the window
       "cpu_pub_s": 0.41, "cpu_sub_s": 0.52,   CPU seconds in the window, all threads
       "window_s": 30.0,
       "latencies_ns": [123456, ...]}]}]}  every received sample of the window
Three tables (p50, p99, CPU), rows are sizes. A missing, unsupported or repeat-less cell is n/a.
  p50 / p99  of the latencies of all repeats pooled (linear interpolation), in us or ms
  CPU        (cpu_pub_s + cpu_sub_s) / received in microseconds per message, as
             median(min-max) over the repeats
  ratios     UDPv4 / SHM and UDPv4 / DS of p50, p99 and CPU (medians); CPU prints
             "no difference" when the min-max ranges overlap
  *          marks a cell whose received/sent over all repeats is below 99%
  †          marks a cell with a repeat whose `other_cores` (busy cores of the rest of the
             host during the window) exceeds BUSY_CORES
Exit status: 0, 1 if the document cannot be read, 2 for a usage error.
"""
import argparse
import gzip
import json
import statistics
import sys
COLUMNS = [('udpv4', 'UDPv4'), ('shm', 'SHM'), ('ds', 'data-sharing'),
           ('ds_loan', 'data-sharing + loan')]
RATIOS = [('udpv4', 'shm', 'UDPv4 ÷ SHM'), ('udpv4', 'ds', 'UDPv4 ÷ DS')]
MIN_DELIVERY = 0.99
BUSY_CORES = 2.0
NA = 'n/a'
NO_DIFFERENCE = 'no difference'
def load(path):
    """The JSON document of a plain or gzipped file."""
    opener = gzip.open if path.endswith('.gz') else open
    with opener(path, 'rt', encoding='utf-8') as f:
        return json.load(f)
def percentile(values, q):
    """The q-th percentile (0-100) by linear interpolation; None for no values."""
    data = sorted(values)
    if not data:
        return None
    pos = (len(data) - 1) * q / 100.0
    lo = int(pos)
    hi = min(lo + 1, len(data) - 1)
    return data[lo] + (data[hi] - data[lo]) * (pos - lo)
def pool(repeats):
    """All latency samples (ns) of the repeats in one list."""
    return [x for r in repeats for x in r.get('latencies_ns') or []]
def cpu_us_per_msg(repeat):
    """CPU microseconds of pub and sub per received message; None if nothing was received."""
    received = repeat.get('received') or 0
    if received <= 0:
        return None
    return (repeat['cpu_pub_s'] + repeat['cpu_sub_s']) * 1e6 / received
def median_range(values):
    """(median, min, max) of the values; None for no values."""
    if not values:
        return None
    return statistics.median(values), min(values), max(values)
def overlap(a, b):
    """True if the (median, min, max) ranges a and b share a point."""
    return a[1] <= b[2] and b[1] <= a[2]
def delivery(repeats):
    """Received / sent over all repeats; None if nothing was sent."""
    sent = sum(r.get('sent') or 0 for r in repeats)
    if sent <= 0:
        return None
    return sum(r.get('received') or 0 for r in repeats) / sent
def busy_repeats(cell):
    """1-based numbers of the repeats whose other_cores exceeds BUSY_CORES."""
    return [i for i, r in enumerate(cell.get('repeats') or [], 1)
            if (r.get('other_cores') or 0) > BUSY_CORES]
def stats(cell):
    """The numbers of one cell, or None if it has no data (missing, unsupported)."""
    if not cell or not cell.get('supported', True) or not cell.get('repeats'):
        return None
    repeats = cell['repeats']
    lat = pool(repeats)
    return {
        'p50': percentile(lat, 50),
        'p99': percentile(lat, 99),
        'cpu': median_range([c for c in map(cpu_us_per_msg, repeats) if c is not None]),
        'delivery': delivery(repeats),
    }
def ratio(a, b):
    """a / b; None if either is missing or b is 0."""
    if a is None or b is None or b == 0:
        return None
    return a / b
def fmt_ns(ns):
    """Nanoseconds as us below 1 ms, else ms."""
    if ns is None:
        return NA
    us = ns / 1000.0
    if us < 100:
        return f'{us:.1f} µs'
    if us < 1000:
        return f'{us:.0f} µs'
    return f'{us / 1000.0:.2f} ms'
def fmt_us(us):
    """Microseconds with 3 significant digits at most."""
    return f'{us:.1f}' if us < 100 else f'{us:.0f}'
def fmt_cpu(cpu):
    """`median(min-max)`; n/a for no data."""
    if cpu is None:
        return NA
    med, lo, hi = cpu
    return f'{fmt_us(med)} ({fmt_us(lo)}-{fmt_us(hi)})'
def fmt_ratio(x):
    return NA if x is None else f'{x:.2f}x'
def size_label(size):
    """1024 -> `1 KiB`, 4194304 -> `4 MiB`."""
    if size >= 1 << 20 and size % (1 << 20) == 0:
        return f'{size >> 20} MiB'
    if size >= 1 << 10 and size % (1 << 10) == 0:
        return f'{size >> 10} KiB'
    return f'{size} B'
def cpu_ratio(a, b):
    """The CPU ratio text: `no difference` when the ranges overlap."""
    if a is None or b is None:
        return NA
    if overlap(a, b):
        return NO_DIFFERENCE
    return fmt_ratio(ratio(a[0], b[0]))
def index(document):
    """{(size, column): cell}; a later cell of the same key wins."""
    return {(c['size'], c['column']): c for c in document.get('cells') or []}
METRICS = [('p50', 'Latency p50 (µs or ms)'), ('p99', 'Latency p99 (µs or ms)'),
           ('cpu', 'CPU per message (pub+sub) (µs/msg, median (min-max))')]
def metric_text(metric, s):
    """The printed value of one metric of one cell's stats."""
    return fmt_cpu(s['cpu']) if metric == 'cpu' else fmt_ns(s[metric])
def metric_ratio(metric, sa, sb):
    """UDPv4 / other for one metric; CPU says `no difference` when the ranges overlap."""
    if sa is None or sb is None:
        return NA
    if metric == 'cpu':
        return cpu_ratio(sa['cpu'], sb['cpu'])
    return fmt_ratio(ratio(sa[metric], sb[metric]))
def header():
    return ['Size'] + [label for _, label in COLUMNS] + [label for _, _, label in RATIOS]
def tables_and_notes(document):
    """({metric: rows of strings}, footnote lines)."""
    cells = index(document)
    sizes = sorted({size for size, _ in cells})
    tables = {m: [] for m, _ in METRICS}
    lost, notes, mismatch, busy = [], [], [], []
    for size in sizes:
        st = {}
        rows = {m: [size_label(size)] for m, _ in METRICS}
        for col, label in COLUMNS:
            cell = cells.get((size, col))
            s = st[col] = stats(cell)
            if s is None:
                for m, _ in METRICS:
                    rows[m].append(NA)
                if cell and cell.get('note'):
                    notes.append(f'{label} at {size_label(size)}: {cell["note"]}')
                continue
            mark = ''
            if s['delivery'] is not None and s['delivery'] < MIN_DELIVERY:
                mark = ' *'
                lost.append(f'{label} at {size_label(size)}: {100 * s["delivery"]:.1f}%')
            bad = busy_repeats(cell)
            if bad:
                mark += ' †'
                busy.append(f'{label} at {size_label(size)} (' + ', '.join(f'r{i}' for i in bad) + ')')
            for m, _ in METRICS:
                rows[m].append(metric_text(m, s) + mark)
            exp, obs = cell.get('expected_transport'), cell.get('observed_transport')
            if exp != obs:
                mismatch.append(f'{label} at {size_label(size)}: expected {exp}, observed {obs}')
        for a, b, _ in RATIOS:
            for m, _ in METRICS:
                rows[m].append(metric_ratio(m, st[a], st[b]))
        for m, _ in METRICS:
            tables[m].append(rows[m])
    footnotes = []
    if lost:
        footnotes.append('\\* received/sent below 99%: ' + '; '.join(lost))
    if busy:
        footnotes.append(f'† host busy during a repeat (other cores > {BUSY_CORES:g}): '
                         + '; '.join(busy))
    if mismatch:
        footnotes.append('Transport mismatch (not the intended transport): ' + '; '.join(mismatch))
    if notes:
        footnotes.append('n/a: ' + '; '.join(notes))
    return tables, footnotes
def markdown(document):
    """The three tables and the footnotes as Markdown."""
    tables, footnotes = tables_and_notes(document)
    head = header()
    parts = []
    for m, title in METRICS:
        lines = [f'### {title}', '', '| ' + ' | '.join(head) + ' |', '|' + '---|' * len(head)]
        lines += ['| ' + ' | '.join(r) + ' |' for r in tables[m]]
        parts.append('\n'.join(lines) + '\n')
    out = '\n'.join(parts)
    for note in footnotes:
        out += '\n' + note + '\n'
    return out
def main(argv):
    """Print the table; return the exit status."""
    ap = argparse.ArgumentParser(prog='benchmark_report.py', description=__doc__.split('\n')[0])
    ap.add_argument('doc', metavar='DOC', help='.json or .json.gz of transport_benchmark.py')
    try:
        args = ap.parse_args(argv[1:])
    except SystemExit as e:
        return int(e.code or 0)
    try:
        document = load(args.doc)
    except (OSError, ValueError) as e:
        print(f'{args.doc}: {e}', file=sys.stderr)
        return 1
    if not isinstance(document, dict):
        print(f'{args.doc}: not a benchmark document (a JSON object)', file=sys.stderr)
        return 1
    sys.stdout.write(markdown(document))
    return 0
if __name__ == '__main__':
    sys.exit(main(sys.argv))

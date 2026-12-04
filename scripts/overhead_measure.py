#!/usr/bin/env python3
# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Measure what observing costs (#261); about 14 minutes, not part of CI.

Runs inside one container, next to a built and sourced workspace:

  matrix     one publisher and one subscription (rate_load, reliable, depth 10) per cell of
             rate, size and transport, in the variants
               A  FASTDDS_STATISTICS not set
               B  statistics on (the documented topics and the installed statistics.xml)
               C  B, and transport_viz --watch --stats matched
               D  as C with RTPS_SENT_TOPIC and RTPS_LOST_TOPIC only (one cell)
             fresh processes every time, the variants rotated in every repeat
  tool       transport_viz one-shot and --watch without --stats
  web        transport_viz_web --stats --interval 1 with one client
  net        bytes the container sends with and without transport_viz --watch
             (--skip-net where the network namespace is not the container's own)

CPU from /proc/<pid>/task/*/schedstat (/proc/<pid>/stat where the kernel
keeps none; a thread that ends inside a window is not counted), memory from
/proc/<pid>/status, the rest of the host from /proc/stat. Every number is the median and the
min-max of the repeats. Nothing is judged: the exit code is 1 only when a process dies or a
pair delivers nothing. Writes <out>/overhead.json and prints Markdown tables.
"""

import argparse
import datetime
import json
import os
import platform
import re
import signal
import statistics
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request

ALIASES = ('RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;'
           'DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;'
           'NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC')
REDUCED = 'RTPS_SENT_TOPIC;RTPS_LOST_TOPIC'

CELLS = [
    # (name, hz, bytes, FASTDDS_BUILTIN_TRANSPORTS or None, variants)
    ('SHM 100 Hz x 100 B', 100, 100, None, 'ABC'),
    ('SHM 1000 Hz x 100 B', 1000, 100, None, 'ABCD'),
    ('SHM 1000 Hz x 10 kB', 1000, 10000, None, 'ABC'),
    ('SHM 100 Hz x 100 kB', 100, 100000, None, 'ABC'),
    ('UDPv4 1000 Hz x 100 B', 1000, 100, 'UDPv4', 'ABC'),
]
REFERENCE = CELLS[1]   # the load of the tool and web parts
TOPIC = '/overhead'


# -- pure parts (test_overhead_measure.py) ---------------------------------------------------

def stat_cpu_s(text, ticks):
    """Return user + system seconds of a /proc/<pid>/stat line."""
    fields = text[text.rindex(')') + 1:].split()   # the command name may hold spaces
    return (int(fields[11]) + int(fields[12])) / ticks


def schedstat_cpu_s(texts):
    """Return the seconds on a CPU of the /proc/<pid>/task/*/schedstat of one process."""
    return sum(int(t.split()[0]) for t in texts) / 1e9


def status_mb(text):
    """Return {'VmRSS': MB, 'VmHWM': MB} of /proc/<pid>/status."""
    found = re.findall(r'^(VmRSS|VmHWM):\s+(\d+) kB', text, re.M)
    return {key: round(int(value) / 1024, 1) for key, value in found}


def busy_s(text, ticks):
    """Return the busy seconds of all CPUs, of /proc/stat (guest time is in user)."""
    fields = [int(x) for x in text.splitlines()[0].split()[1:9]]
    return (sum(fields) - fields[3] - fields[4]) / ticks


def net_tx(text):
    """Return {'bytes': n, 'packets': n} sent on every interface, of /proc/net/dev."""
    total = {'bytes': 0, 'packets': 0}
    for line in text.splitlines()[2:]:
        fields = line.split(':', 1)[1].split()
        total['bytes'] += int(fields[8])
        total['packets'] += int(fields[9])
    return total


def exit_lines(text):
    """Return what rate_load printed on exit."""
    out = {}
    m = re.search(r'published (\d+) .*received (\d+) ', text)
    if m:
        out['published'], out['received'] = int(m.group(1)), int(m.group(2))
    m = re.search(r'latency of \d+: p50 ([\d.]+) us, p99 ([\d.]+) us, max ([\d.]+) us', text)
    if m:
        out['p50_us'], out['p99_us'], out['max_us'] = (float(x) for x in m.groups())
    return out


def spread(values):
    """Return (median, min, max), or None without a value."""
    values = [v for v in values if v is not None]
    return (statistics.median(values), min(values), max(values)) if values else None


def overlap(a, b):
    """Return whether two spreads overlap: the repeats do not tell them apart."""
    return a[1] <= b[2] and b[1] <= a[2]


def fmt(x):
    return f'{x:.0f}' if abs(x) >= 100 else f'{x:.1f}'


def cell_text(value, base=None):
    """Return 'median (min-max)', with '~' when it is not told apart from `base`."""
    if value is None:
        return 'n/a'
    mark = '~ ' if base is not None and overlap(value, base) else ''
    return f'{mark}{fmt(value[0])} ({fmt(value[1])}-{fmt(value[2])})'


# -- processes -------------------------------------------------------------------------------

TICKS = os.sysconf('SC_CLK_TCK')


def read(path):
    with open(path) as f:
        return f.read()


def children(pid):
    """The child pids of pid. /proc/<pid>/task/<pid>/children needs CONFIG_PROC_CHILDREN, which
    some kernels lack (an L4T kernel of a Jetson, #261); then the ppid field of /proc/*/stat."""
    try:
        return [int(c) for c in read(f'/proc/{pid}/task/{pid}/children').split()]
    except FileNotFoundError:
        found = []
        for entry in os.listdir('/proc'):
            if not entry.isdigit():
                continue
            try:
                stat = read(f'/proc/{entry}/stat')
            except OSError:
                continue
            # the comm field is in parentheses and may hold spaces: ppid is the second after it
            if int(stat[stat.rindex(')') + 2:].split()[1]) == pid:
                found.append(int(entry))
        return found


def has_schedstat():
    try:
        return schedstat_cpu_s([read('/proc/self/schedstat')]) > 0   # 0 0 0 without sched_info
    except OSError:
        return False


SCHEDSTAT = has_schedstat()   # one source for a whole run: the two are not to be subtracted


def cpu_s(pid):
    if not SCHEDSTAT:
        return stat_cpu_s(read(f'/proc/{pid}/stat'), TICKS)
    texts = []
    for t in os.listdir(f'/proc/{pid}/task'):
        try:
            texts.append(read(f'/proc/{pid}/task/{t}/schedstat'))
        except OSError:
            pass   # the thread ended
    return schedstat_cpu_s(texts)


def memory(pid):
    return status_mb(read(f'/proc/{pid}/status'))


def install():
    for prefix in os.environ.get('AMENT_PREFIX_PATH', '').split(':'):
        if os.path.isfile(f'{prefix}/lib/fastdds_transport_viz/rate_load'):
            return prefix
    sys.exit('overhead_measure: fastdds_transport_viz is not in AMENT_PREFIX_PATH '
             '(build it and source its setup.bash)')


class Proc:
    """A child with its stderr (and stdout) kept in files."""

    def __init__(self, args, env):
        self.out, self.err = tempfile.TemporaryFile(), tempfile.TemporaryFile()
        self.args = args
        self.p = subprocess.Popen(args, stdout=self.out, stderr=self.err, env=env)
        self.pid = self.p.pid

    def alive(self):
        if self.p.poll() is not None:
            self.err.seek(0)
            raise RuntimeError(f'{" ".join(self.args)} exited with {self.p.returncode}: '
                               f'{self.err.read().decode(errors="replace")[-500:]}')

    def stop(self):
        if self.p.poll() is None:
            self.p.send_signal(signal.SIGINT)
            try:
                self.p.wait(15)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait()
        self.out.seek(0)
        self.err.seek(0)
        return self.out.read().decode(errors='replace'), self.err.read().decode(errors='replace')


class Bench:

    def __init__(self, prefix, repeats, window, settle):
        self.lib = f'{prefix}/lib/fastdds_transport_viz'
        # canonical: through the symlink of --symlink-install Fast DDS 3.x would parse the
        # file twice, once for each of the two variables below (#329)
        self.profile = os.path.realpath(
            f'{prefix}/share/fastdds_transport_viz/config/statistics.xml')
        self.repeats, self.window, self.settle = repeats, window, settle
        self.env = {k: v for k, v in os.environ.items()
                    if k not in ('FASTDDS_STATISTICS', 'FASTRTPS_DEFAULT_PROFILES_FILE',
                                 'FASTDDS_DEFAULT_PROFILES_FILE', 'FASTDDS_BUILTIN_TRANSPORTS')}
        self.env.setdefault('ROS_DOMAIN_ID', '61')
        self.running = []

    def start(self, args, env=None):
        proc = Proc(args, env or self.env)
        self.running.append(proc)
        return proc

    def stop(self, proc):
        self.running.remove(proc)
        return proc.stop()

    def stop_all(self):
        for proc in list(self.running):
            self.stop(proc)

    def load(self, cell, variant):
        _, hz, size, transports, _ = cell
        env = dict(self.env)
        if transports:
            env['FASTDDS_BUILTIN_TRANSPORTS'] = transports
        if variant != 'A':
            env['FASTDDS_STATISTICS'] = REDUCED if variant == 'D' else ALIASES
            # Fast DDS 2.x reads the first one, 3.x the second, and Rolling's rmw_fastrtps
            # stops reading the first one for 3.x after 9.6.2 (ros2/rmw_fastrtps#986, #329)
            env['FASTRTPS_DEFAULT_PROFILES_FILE'] = self.profile
            env['FASTDDS_DEFAULT_PROFILES_FILE'] = self.profile
        common = ['--topic', TOPIC, '--size', str(size)]
        sub = self.start([f'{self.lib}/rate_load', 'sub'] + common, env)
        pub = self.start([f'{self.lib}/rate_load', 'pub', '--hz', str(hz)] + common, env)
        return pub, sub

    def tool(self, *args):
        return self.start([f'{self.lib}/transport_viz', *args])

    def measure(self, procs, seconds):
        """CPU (% of one core), memory and the rest of the host over a window."""
        for p in procs.values():
            p.alive()
        t0, host0 = time.monotonic(), busy_s(read('/proc/stat'), TICKS)
        cpu0 = {n: cpu_s(p.pid) for n, p in procs.items()}
        time.sleep(seconds)
        for p in procs.values():
            p.alive()
        cpu1 = {n: cpu_s(p.pid) for n, p in procs.items()}
        wall, host1 = time.monotonic() - t0, busy_s(read('/proc/stat'), TICKS)
        out = {'wall_s': round(wall, 3)}
        for n, p in procs.items():
            out[n] = {'cpu_percent': round((cpu1[n] - cpu0[n]) / wall * 100, 2), **memory(p.pid)}
        own = sum(cpu1.values()) - sum(cpu0.values())
        # ticks against nanoseconds: an idle host can come out a little below 0
        out['other_cores'] = max(0.0, round((host1 - host0 - own) / wall, 2))
        out['loadavg'] = float(read('/proc/loadavg').split()[0])
        return out

    def run_cell(self, cell, variant):
        pub, sub = self.load(cell, variant)
        procs = {'pub': pub, 'sub': sub}
        if variant in 'CD':
            procs['tool'] = self.tool('--watch', '--stats', '--interval', '1', '--json')
        time.sleep(self.settle)
        for p in (pub, sub):
            p.p.send_signal(signal.SIGUSR1)
        out = self.measure(procs, self.window)
        # the publisher first, so that nothing it sent is missing at the subscription
        out['pub'].update(exit_lines(self.stop(pub)[1]))
        time.sleep(0.2)
        out['sub'].update(exit_lines(self.stop(sub)[1]))
        if not out['pub'].get('published') or not out['sub'].get('received'):
            raise RuntimeError(f'{cell[0]} {variant}: nothing was delivered')
        if 'tool' in procs:
            out['tool'].update(self.last_frame(self.stop(procs['tool'])[0]))
        return out

    @staticmethod
    def last_frame(text):
        """Return what the tool measured on the pair: a cell may not have run on its transport."""
        for line in reversed(text.splitlines()):
            try:
                doc = json.loads(line)
            except ValueError:
                continue   # cut by the signal
            for topic in doc.get('topics', []):
                if topic['topic'] == TOPIC and topic['pairs']:
                    m = topic['pairs'][0].get('measured') or {}
                    return {'frames': len(text.splitlines()),
                            'transports': m.get('transports'),
                            'hz': m.get('delivered_per_s'),
                            'lost_packets': (m.get('reliability') or {}).get('lost_packets')}
        return {'frames': len(text.splitlines())}

    def matrix(self, cells):
        result = []
        for cell in cells:
            runs = {v: [] for v in cell[4]}
            for r in range(self.repeats):
                k = r % len(cell[4])
                for v in cell[4][k:] + cell[4][:k]:
                    print(f'== {cell[0]}, {v}, repeat {r + 1}', file=sys.stderr, flush=True)
                    runs[v].append(self.run_cell(cell, v))
            result.append({'cell': cell[0], 'hz': cell[1], 'bytes': cell[2], 'runs': runs})
        return result

    def tool_alone(self):
        print('== the tool, one-shot and --watch', file=sys.stderr, flush=True)
        self.load(REFERENCE, 'B')
        time.sleep(self.settle)
        oneshot = []
        for _ in range(self.repeats):
            start = time.monotonic()
            with tempfile.TemporaryFile() as sink:
                p = subprocess.Popen([f'{self.lib}/transport_viz'], stdout=sink, stderr=sink,
                                     env=self.env)
                _, status, usage = os.wait4(p.pid, 0)
            if status != 0:
                raise RuntimeError(f'transport_viz exited with status {status}')
            oneshot.append({'wall_s': round(time.monotonic() - start, 2),
                            'cpu_s': round(usage.ru_utime + usage.ru_stime, 3),
                            'rss_mb': round(usage.ru_maxrss / 1024, 1)})
        tool = self.tool('--watch', '--interval', '1')
        time.sleep(self.settle)
        watch = [self.measure({'tool': tool}, self.window) for _ in range(self.repeats)]
        self.stop_all()
        return {'oneshot': oneshot, 'watch': watch}

    def web(self):
        print('== transport_viz_web', file=sys.stderr, flush=True)
        self.load(REFERENCE, 'B')
        server = self.start([f'{self.lib}/transport_viz_web', '--port', '8799', '--stats',
                             '--interval', '1'])
        time.sleep(self.settle)
        got = {'bytes': 0}

        def client():
            with urllib.request.urlopen('http://127.0.0.1:8799/events', timeout=30) as r:
                for line in r:
                    got['bytes'] += len(line)
        threading.Thread(target=client, daemon=True).start()
        time.sleep(2)
        kids = children(server.pid)
        if len(kids) != 1:
            raise RuntimeError(f'transport_viz_web has {len(kids)} children')

        class Child:
            pid = kids[0]

            @staticmethod
            def alive():
                os.kill(Child.pid, 0)
        runs = []
        for _ in range(self.repeats):
            before = got['bytes']
            m = self.measure({'serve': server, 'transport_viz': Child}, self.window)
            m['stream_bytes_per_s'] = round((got['bytes'] - before) / m['wall_s'])
            if got['bytes'] == before:
                raise RuntimeError('transport_viz_web streamed nothing')
            runs.append(m)
        self.stop_all()
        return runs

    def net(self):
        """Bytes sent by this network namespace: without the tool, its join, and after it."""
        print('== discovery traffic', file=sys.stderr, flush=True)

        def delta(seconds):
            before, t0 = net_tx(read('/proc/net/dev')), time.monotonic()
            time.sleep(seconds)
            after, wall = net_tx(read('/proc/net/dev')), time.monotonic() - t0
            return {'seconds': round(wall, 2), **{k: after[k] - before[k] for k in after}}
        runs = []
        for _ in range(self.repeats):
            self.load(('', 100, 100, None, ''), 'A')
            time.sleep(self.settle + 5)   # the announcements of a start are not the steady rate
            without = delta(20)
            tool = self.tool('--watch', '--interval', '1')
            join = delta(5)
            steady = delta(20)
            tool.alive()
            runs.append({'without': without, 'join': join, 'steady': steady})
            self.stop_all()
        return runs


def to_tool(bench):
    """Traffic the nodes say they sent to the tool by unicast (#253), statistics on."""
    bench.load(('', 100, 100, None, ''), 'B')
    time.sleep(bench.settle)
    tool = bench.tool('--stats', '--json')
    try:
        tool.p.wait(60)
    except subprocess.TimeoutExpired:
        pass
    text = bench.stop(tool)[0]
    bench.stop_all()
    doc = json.loads(text)
    return {'discovery_load': doc.get('discovery_load'),
            'observation_seconds': doc.get('observation_seconds')}


# -- report ----------------------------------------------------------------------------------

def per_message_us(run, side):
    n = run['pub']['published'] if side == 'pub' else run['sub']['received']
    return run[side]['cpu_percent'] / 100 * run['wall_s'] / n * 1e6


def delivered(run):
    return run['sub']['received'] / run['pub']['published'] * 100


def matrix_rows(matrix):
    metrics = [
        lambda r: r['pub']['cpu_percent'], lambda r: r['sub']['cpu_percent'],
        lambda r: per_message_us(r, 'pub') + per_message_us(r, 'sub'),
        lambda r: r['sub'].get('p50_us'), lambda r: r['sub'].get('p99_us'),
        lambda r: r['pub']['VmRSS'], lambda r: r['sub']['VmRSS'],
    ]
    rows = []
    for c in matrix:
        base = [spread([f(r) for r in c['runs']['A']]) for f in metrics]
        for v, runs in c['runs'].items():
            texts = [cell_text(spread([f(r) for r in runs]), None if v == 'A' else b)
                     for f, b in zip(metrics, base)]
            # as many of the messages as were delivered at least; no difference to tell apart
            texts.insert(5, f'{min(delivered(r) for r in runs):.2f}')
            if v in 'CD':
                kinds = sorted({'+'.join(r['tool'].get('transports') or ['?']) for r in runs})
                texts += [cell_text(spread([r['tool'][k] for r in runs]))
                          for k in ('cpu_percent', 'VmRSS')] + [', '.join(kinds)]
            else:
                texts += ['', '', '']
            rows.append([c['cell'], v] + texts)
    return rows


def table(header, rows):
    return '\n'.join('| ' + ' | '.join(r) + ' |'
                     for r in [header, ['---'] * len(header)] + rows)


def report(result):
    out = [table(['Cell', 'Variant', 'pub CPU %', 'sub CPU %', 'CPU us/message', 'p50 us',
                  'p99 us', 'delivered % (min)', 'pub RSS MB', 'sub RSS MB', 'tool CPU %',
                  'tool RSS MB', 'measured'], matrix_rows(result['matrix']))]
    rows = []
    if 'tool' in result:
        one, watch = result['tool']['oneshot'], result['tool']['watch']
        rows.append(['one-shot: wall s / CPU s / peak RSS MB'] + [
            cell_text(spread([r[k] for r in one])) for k in ('wall_s', 'cpu_s', 'rss_mb')])
        rows.append(['--watch: CPU % / RSS MB'] + [
            cell_text(spread([r['tool'][k] for r in watch])) for k in ('cpu_percent', 'VmRSS')] +
            [''])
    if 'web' in result:
        for name in ('serve', 'transport_viz'):
            rows.append([f'web, {name}: CPU % / RSS MB / stream B/s'] + [
                cell_text(spread([r[name][k] for r in result['web']]))
                for k in ('cpu_percent', 'VmRSS')] + [
                cell_text(spread([r['stream_bytes_per_s'] for r in result['web']]))])
    for k in ('bytes', 'packets'):
        if 'net' in result:
            def rate(phase):
                return spread([r[phase][k] / r[phase]['seconds'] for r in result['net']])
            rows.append([f'net, {k}: without /s, join in 5 s above it, with the tool /s',
                         cell_text(rate('without')),
                         cell_text(spread([
                             r['join'][k] - r['without'][k] / r['without']['seconds'] *
                             r['join']['seconds'] for r in result['net']])),
                         cell_text(rate('steady'))])
    if rows:
        out.append(table(['What', '1', '2', '3'], rows))
    return '\n\n'.join(out)


def host_info():
    def first(pattern, path):
        try:
            m = re.search(pattern, read(path), re.M)
            return m.group(1).strip() if m else None
        except OSError:
            return None
    distro = os.environ.get('ROS_DISTRO', '')
    fastdds = subprocess.run(
        ['dpkg-query', '-W', '-f', '${Version}', f'ros-{distro}-fastrtps'],
        capture_output=True, text=True).stdout or subprocess.run(
        ['dpkg-query', '-W', '-f', '${Version}', f'ros-{distro}-fastdds'],
        capture_output=True, text=True).stdout
    return {
        'arch': platform.machine(), 'kernel': platform.release(), 'cpus': os.cpu_count(),
        'cpu_model': first(r'^model name\s*:\s*(.*)$', '/proc/cpuinfo'),
        'governor': first(r'(.*)',
                          '/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor'),
        'ros_distro': distro, 'fastdds': fastdds,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--out', required=True, help='directory of overhead.json')
    ap.add_argument('--repeats', type=int, default=3)
    ap.add_argument('--window', type=float, default=8, help='seconds of a measurement')
    ap.add_argument('--settle', type=float, default=4, help='seconds before it')
    ap.add_argument('--cells', default='', help='indices of the cells (1-5), e.g. 1,2')
    ap.add_argument('--skip-net', action='store_true',
                    help="the network namespace is not the container's own")
    ap.add_argument('--matrix-only', action='store_true')
    ap.add_argument('--date', default=datetime.date.today().isoformat())
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    cells = [CELLS[int(i) - 1] for i in args.cells.split(',')] if args.cells else CELLS
    bench = Bench(install(), args.repeats, args.window, args.settle)
    result = {'date': args.date, 'host': host_info(), 'repeats': args.repeats,
              'window_s': args.window, 'settle_s': args.settle}
    try:
        result['loadavg_before'] = read('/proc/loadavg').split()[:3]
        result['matrix'] = bench.matrix(cells)
        if not args.matrix_only:
            result['tool'] = bench.tool_alone()
            result['web'] = bench.web()
            if not args.skip_net:
                result['net'] = bench.net()
            result['to_tool'] = to_tool(bench)
    except RuntimeError as e:
        print(f'overhead_measure: {e}', file=sys.stderr)
        return 1
    finally:
        bench.stop_all()
        with open(os.path.join(args.out, 'overhead.json'), 'w') as f:
            json.dump(result, f, indent=1)
    runs = [r for c in result['matrix'] for v in c['runs'].values() for r in v]
    result['other_cores'] = spread([r['other_cores'] for r in runs])
    result['loadavg'] = spread([r['loadavg'] for r in runs])
    with open(os.path.join(args.out, 'overhead.json'), 'w') as f:
        json.dump(result, f, indent=1)
    print(json.dumps({k: result[k] for k in ('date', 'host', 'other_cores', 'loadavg')}))
    print()
    print(report(result))
    return 0


if __name__ == '__main__':
    sys.exit(main())

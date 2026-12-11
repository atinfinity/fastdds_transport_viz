#!/usr/bin/env python3
# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Transport benchmark: latency and CPU of UDPv4, SHM, data-sharing (DS) and DS with loaned
messages at 1 KiB / 64 KiB / 1 MiB / 4 MiB; about 50 minutes with the defaults, not part of CI.
Runs inside one container with fastdds_transport_viz built and sourced, from the repository root:
  docker run --rm --init --shm-size=1g -v $PWD:/ws -w /ws fastdds_transport_viz:jazzy \\
      python3 scripts/transport_benchmark.py --out docs/data/benchmark
It builds tools/bench (the bench_load node) into build/bench and install/bench, runs every
cell (a column of UDPv4 / SHM / DS / DS+loan at a size) round-robin over the repeats, each with a
fresh subscriber and publisher process pinned to their own cores, 30 Hz, reliable, KEEP_LAST 10:
settle -> transport_viz snapshot (the transport of the pair must be the expected one, else the
run stops) -> SIGUSR1 -> window. Writes <out>/<distro>.json.gz (the schema of
benchmark_report.py) and prints its table.
"""
import argparse
import ctypes
import datetime
import gzip
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import benchmark_report as report  # noqa: E402
import overhead_measure as om  # noqa: E402

ROOT = os.path.dirname(HERE)
TOPIC = '/bench'
SIZES = {'1k': 1024, '64k': 65536, '1m': 1048576, '4m': 4194304}
# column -> (expected transport as transport_viz names it, the label of the cell's env)
COLUMNS = {'udpv4': 'UDPv4', 'shm': 'SHM', 'ds': 'DATA_SHARING', 'ds_loan': 'DATA_SHARING'}
MIN_SHM_FREE = 256 * 1024 * 1024
DS_PROFILE = os.path.join(ROOT, 'src', 'fastdds_transport_viz', 'config', 'datasharing_auto.xml')
CLEAN = ('FASTDDS_STATISTICS', 'FASTRTPS_DEFAULT_PROFILES_FILE', 'FASTDDS_DEFAULT_PROFILES_FILE',
         'FASTDDS_BUILTIN_TRANSPORTS', 'RMW_FASTRTPS_USE_QOS_FROM_XML',
         'ROS_DISABLE_LOANED_MESSAGES')


class Failure(Exception):
    """A cell that cannot be trusted: the run stops."""


# -- pure parts ------------------------------------------------------------------------------

def parse_cells(text):
    """Return [(column, size_key)] of 'udpv4:1k,shm:4m'; all of them (by size) for ''."""
    if not text:
        return [(c, s) for s in SIZES for c in COLUMNS]
    out = []
    for item in text.split(','):
        column, _, size = item.strip().partition(':')
        if column not in COLUMNS or size not in SIZES:
            raise ValueError(f'bad cell {item!r}: COLUMN:SIZE with COLUMN in '
                             f'{"/".join(COLUMNS)} and SIZE in {"/".join(SIZES)}')
        out.append((column, size))
    return out


def result_line(text):
    """Return the fields of the bench_load RESULT line of a stderr text, or {}."""
    m = re.search(r'bench_load RESULT mode=(\w+) .*sent=(\d+) received=(\d+) '
                  r'elapsed_s=([\d.]+) loan=(\d)', text)
    if not m:
        return {}
    return {'mode': m.group(1), 'sent': int(m.group(2)), 'received': int(m.group(3)),
            'elapsed_s': float(m.group(4)), 'loan': int(m.group(5))}


def observed_transport(text, topic=TOPIC):
    """Return the transport of the first pair of the topic in the last JSON frame, or None."""
    for line in reversed(text.splitlines()):
        try:
            doc = json.loads(line)
        except ValueError:
            continue   # cut by the signal
        for t in doc.get('topics', []):
            if t.get('topic') == topic and t.get('pairs'):
                return t['pairs'][0].get('transport')
    return None


def read_samples(path):
    """Return the latencies (ns) of a --dump file."""
    with open(path) as f:
        return [int(x) for x in f.read().split()]


# -- processes -------------------------------------------------------------------------------

def _die_with_parent():
    ctypes.CDLL(None).prctl(1, signal.SIGKILL)   # PR_SET_PDEATHSIG: no orphan after a SIGKILL


class Child(om.Proc):
    """om.Proc pinned to a CPU, and killed with this process."""

    def __init__(self, args, env, cpu=None):
        def prepare():
            _die_with_parent()
            if cpu is not None:
                os.sched_setaffinity(0, {cpu})
        self.out, self.err = tempfile.TemporaryFile(), tempfile.TemporaryFile()
        self.args = args
        self.p = subprocess.Popen(args, stdout=self.out, stderr=self.err, env=env,
                                  preexec_fn=prepare)
        self.pid = self.p.pid


class Runner:

    def __init__(self, args, lib, bench_lib):
        self.a = args
        self.lib, self.bench_lib = lib, bench_lib
        self.running = []
        self.base = {k: v for k, v in os.environ.items() if k not in CLEAN}
        self.base.setdefault('ROS_DOMAIN_ID', '62')
        self.cpus = [int(c) for c in args.cpus.split(',')] if args.cpus else [None, None]

    def start(self, argv, env, cpu=None):
        proc = Child(argv, env, cpu)
        self.running.append(proc)
        return proc

    def stop(self, proc):
        if proc in self.running:
            self.running.remove(proc)
        return proc.stop()

    def stop_all(self):
        for proc in list(self.running):
            try:
                self.stop(proc)
            except Exception:   # nothing may stop the others from being stopped
                pass

    def env(self, column):
        env = dict(self.base)
        if column == 'udpv4':
            env['FASTDDS_BUILTIN_TRANSPORTS'] = 'UDPv4'
        elif column in ('ds', 'ds_loan'):
            profile = os.path.realpath(DS_PROFILE)   # canonical: Fast DDS 3.x reads it twice
            env['FASTRTPS_DEFAULT_PROFILES_FILE'] = profile
            env['FASTDDS_DEFAULT_PROFILES_FILE'] = profile
            env['RMW_FASTRTPS_USE_QOS_FROM_XML'] = '1'
            if column == 'ds_loan':
                env['ROS_DISABLE_LOANED_MESSAGES'] = '0'
        return env

    def snapshot(self):
        """transport_viz --watch --json for a few seconds: the last frame's transport."""
        tool = self.start([f'{self.lib}/transport_viz', '--watch', '--interval', '1', '--json'],
                          self.base)
        return tool

    def run(self, column, size_key, dump):
        """One repeat of one cell; returns the repeat dict and the observed transport."""
        a = self.a
        env = self.env(column)
        common = ['--topic', TOPIC, '--size', size_key]
        sub = self.start([f'{self.bench_lib}/bench_load', 'sub', *common, '--dump', dump],
                         env, self.cpus[1])
        pub_args = [f'{self.bench_lib}/bench_load', 'pub', *common, '--hz', str(a.hz)]
        if column == 'ds_loan':
            pub_args.append('--loan')
        pub = self.start(pub_args, env, self.cpus[0])
        tool = self.snapshot()
        try:
            time.sleep(a.settle)
            pub.alive()
            sub.alive()
            tool.alive()
            if os.path.exists(dump):
                os.unlink(dump)   # never read the samples of the previous cell
            if column == 'ds_loan':
                pub.err.seek(0)
                if b'can_loan_messages() is false' in pub.err.read():
                    return None, None
            observed = observed_transport(self.stop(tool)[0])
            expected = a.expect_override or COLUMNS[column]
            if observed != expected:
                raise Failure(f'{column}:{size_key}: the tool saw {observed}, expected '
                              f'{expected}')
            for p in (pub, sub):
                p.p.send_signal(signal.SIGUSR1)
            pids = {'pub': pub.pid, 'sub': sub.pid}
            t0, host0 = time.monotonic(), om.busy_s(om.read('/proc/stat'), om.TICKS)
            cpu0 = {n: om.cpu_s(p) for n, p in pids.items()}
            time.sleep(a.window)
            pub.alive()
            sub.alive()
            cpu1 = {n: om.cpu_s(p) for n, p in pids.items()}
            wall = time.monotonic() - t0
            host1 = om.busy_s(om.read('/proc/stat'), om.TICKS)
            load = float(om.read('/proc/loadavg').split()[0])
            # the publisher first, so that nothing it sent is missing at the subscription
            pub_err = self.stop(pub)[1]
            pub_out = result_line(pub_err)
            time.sleep(0.5)
            sub_err = self.stop(sub)[1]
            sub_out = result_line(sub_err)
            if column in ('ds', 'ds_loan'):
                for text in (sub_err, pub_err):
                    if 'Failed to create segment' in text:
                        raise Failure(f'{column}:{size_key}: "Failed to create segment" '
                                      '(/dev/shm too small?)')
            if sub.p.returncode not in (0, None) and not os.path.exists(dump):
                raise Failure(f'{column}:{size_key}: bench_load sub could not write the samples')
            if not pub_out or not sub_out:
                raise Failure(f'{column}:{size_key}: no RESULT line from bench_load')
            if column == 'ds_loan' and not pub_out['loan']:
                return None, None
            own = sum(cpu1.values()) - sum(cpu0.values())
            return {
                'sent': pub_out['sent'], 'received': sub_out['received'],
                'cpu_pub_s': round(cpu1['pub'] - cpu0['pub'], 4),
                'cpu_sub_s': round(cpu1['sub'] - cpu0['sub'], 4),
                'window_s': round(wall, 3),
                'latencies_ns': read_samples(dump),
                'observed_transport': observed,
                'other_cores': max(0.0, round((host1 - host0 - own) / wall, 2)),
                'loadavg': load,
            }, observed
        finally:
            self.stop_all()


def build_bench(args):
    """Build tools/bench into build/bench and install/bench; return its environment."""
    install = os.path.join(ROOT, 'install', 'bench')
    if not args.no_build:
        print('== building tools/bench', file=sys.stderr, flush=True)
        subprocess.run(['colcon', 'build', '--base-paths', 'tools/bench',
                        '--build-base', 'build/bench', '--install-base', 'install/bench',
                        '--cmake-args', '-DCMAKE_BUILD_TYPE=Release'], cwd=ROOT, check=True)
    setup = os.path.join(install, 'setup.bash')
    if not os.path.isfile(setup):
        sys.exit(f'transport_benchmark: {setup} is missing (run without --no-build)')
    out = subprocess.run(['bash', '-c', f'source {setup} >/dev/null && env -0'],
                         capture_output=True, check=True).stdout.decode()
    for item in out.split('\0'):
        key, sep, value = item.partition('=')
        if sep:
            os.environ[key] = value
    for prefix in os.environ.get('AMENT_PREFIX_PATH', '').split(':'):
        if os.path.isfile(f'{prefix}/lib/ftv_bench/bench_load'):
            return f'{prefix}/lib/ftv_bench'
    sys.exit('transport_benchmark: bench_load is not in AMENT_PREFIX_PATH after the build')


def environment(args):
    info = om.host_info()
    info.update({
        'hz': args.hz, 'window_s': args.window, 'settle_s': args.settle,
        'repeats': args.repeats, 'pin_cpus': args.cpus or None, 'qos': 'reliable, KEEP_LAST 10',
        'image': args.image or os.environ.get('BENCH_IMAGE'),
        'ros_domain_id': os.environ.get('ROS_DOMAIN_ID', '62'),
        'dev_shm_free_mb': round(shutil.disk_usage('/dev/shm').free / 1048576),
        'loadavg_before': om.read('/proc/loadavg').split()[:3],
        'date': args.date,
    })
    return info


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--out', required=True, help='directory of <distro>.json.gz')
    ap.add_argument('--repeats', type=int, default=5)
    ap.add_argument('--window', type=float, default=30, help='seconds of a measurement')
    ap.add_argument('--settle', type=float, default=5, help='seconds before it')
    ap.add_argument('--hz', type=float, default=30)
    ap.add_argument('--cells', default='',
                    help='COLUMN:SIZE list, e.g. udpv4:1k,shm:4m (columns udpv4 shm ds ds_loan, '
                         'sizes 1k 64k 1m 4m); default all 16')
    ap.add_argument('--cpus', default='2,3', help='CPUs of the publisher and the subscriber; '
                    'empty for no pinning')
    ap.add_argument('--no-build', action='store_true', help='use the existing install/bench')
    ap.add_argument('--image', default='', help='image digest to record (or $BENCH_IMAGE); pass it, or the record has none')
    ap.add_argument('--expect-override', default='',
                    help='expect this transport (UDPv4, SHM, DATA_SHARING) in every cell: '
                         'to see the verification fail')
    ap.add_argument('--date', default=datetime.date.today().isoformat())
    args = ap.parse_args()
    try:
        cells = parse_cells(args.cells)
    except ValueError as e:
        ap.error(str(e))
    if args.cpus:
        cpus = args.cpus.split(',')
        if len(cpus) != 2 or not all(c.isdigit() for c in cpus):
            ap.error('--cpus takes two CPU numbers: publisher,subscriber')
        missing = {int(c) for c in cpus} - os.sched_getaffinity(0)
        if missing:
            sys.exit(f'transport_benchmark: CPUs {sorted(missing)} are not available here')
    free = shutil.disk_usage('/dev/shm').free
    if free < MIN_SHM_FREE:
        sys.exit(f'transport_benchmark: /dev/shm has {free // 1048576} MB free, need '
                 f'{MIN_SHM_FREE // 1048576} (docker run --shm-size=1g)')
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))
    lib = f'{om.install()}/lib/fastdds_transport_viz'
    bench_lib = build_bench(args)
    runner = Runner(args, lib, bench_lib)
    distro = os.environ.get('ROS_DISTRO', 'unknown')
    doc = {'schema': 1, 'distro': distro, 'environment': environment(args), 'cells': []}
    by_key = {}
    for column, size_key in cells:
        cell = {'size': SIZES[size_key], 'column': column,
                'expected_transport': args.expect_override or COLUMNS[column],
                'observed_transport': None, 'supported': True, 'note': '', 'repeats': []}
        by_key[(column, size_key)] = cell
        doc['cells'].append(cell)
    os.makedirs(args.out, exist_ok=True)
    path = os.path.join(args.out, f'{distro}.json.gz')
    failed = None
    try:
        with tempfile.TemporaryDirectory() as tmp:
            for r in range(args.repeats):
                for column, size_key in cells:
                    cell = by_key[(column, size_key)]
                    if not cell['supported']:
                        continue
                    print(f'== {column}:{size_key}, repeat {r + 1}/{args.repeats}',
                          file=sys.stderr, flush=True)
                    rep, observed = runner.run(column, size_key,
                                               os.path.join(tmp, 'latency.txt'))
                    if rep is None:
                        cell['supported'] = False
                        cell['note'] = ('loaned messages are not available: '
                                        'can_loan_messages() is false')
                        cell['repeats'] = []
                        continue
                    cell['observed_transport'] = observed
                    cell['repeats'].append(rep)
    except Failure as e:
        failed = str(e)
    except KeyboardInterrupt:
        failed = 'interrupted'
    except Exception as e:   # a dead child, an unreadable dump: keep the repeats already taken
        failed = f'{type(e).__name__}: {e}'
    finally:
        runner.stop_all()
    if failed:
        path = os.path.join(args.out, f'{distro}.failed.json.gz')
        doc['failure'] = failed
    with gzip.GzipFile(path, 'wb', mtime=0) as f:
        f.write(json.dumps(doc, separators=(',', ':')).encode())
    print(f'wrote {path}', file=sys.stderr)
    if failed:
        print(f'transport_benchmark: {failed}', file=sys.stderr)
        return 1
    sys.stdout.write(report.markdown(report.load(path)))
    return 0


if __name__ == '__main__':
    sys.exit(main())

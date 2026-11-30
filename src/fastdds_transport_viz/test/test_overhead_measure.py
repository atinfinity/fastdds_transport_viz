# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
The parsing and the report of scripts/overhead_measure.py (#261).

The script is not installed; it is loaded from the source tree, like test_scale_measure.py, and
the test is skipped without it.
"""

import importlib.util
import pathlib

import pytest

SCRIPT = pathlib.Path(__file__).resolve().parents[3] / 'scripts' / 'overhead_measure.py'


@pytest.fixture(scope='module')
def overhead():
    if not SCRIPT.is_file():
        pytest.skip(f'{SCRIPT} is not in this tree')
    spec = importlib.util.spec_from_file_location('overhead_measure', SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def test_cpu_time_of_a_process_whose_name_has_spaces(overhead):
    stat = '42 (a (b) c) S 1 42 42 0 -1 4194304 1 0 0 0 250 50 7 8 20 0 3 0 1 2 3'
    assert overhead.stat_cpu_s(stat, 100) == pytest.approx(3.0)


def test_cpu_time_is_the_sum_of_the_threads(overhead):
    assert overhead.schedstat_cpu_s(['1500000000 10 3\n', '500000000 9 1\n']) == pytest.approx(2.0)


def test_memory(overhead):
    text = 'Name:\tx\nVmPeak:\t 9 kB\nVmHWM:\t    2048 kB\nVmRSS:\t    1536 kB\n'
    assert overhead.status_mb(text) == {'VmHWM': 2.0, 'VmRSS': 1.5}


def test_busy_time_leaves_idle_iowait_and_guest_out(overhead):
    text = 'cpu  100 0 50 1000 30 5 5 0 70 0\ncpu0 1 1 1 1 1 1 1 1 1 1\n'
    assert overhead.busy_s(text, 100) == pytest.approx(1.6)


def test_bytes_sent_on_every_interface(overhead):
    text = ('Inter-|   Receive                |  Transmit\n'
            ' face |bytes packets errs drop fifo frame compressed multicast|bytes packets errs\n'
            '    lo: 10 1 0 0 0 0 0 0 200 2 0 0 0 0 0 0\n'
            '  eth0:5 1 0 0 0 0 0 0 3000 30 0 0 0 0 0 0\n')
    assert overhead.net_tx(text) == {'bytes': 3200, 'packets': 32}


def test_exit_lines_of_rate_load(overhead):
    text = ('rate_load sub /overhead: published 0 (0.0/s), received 800 (100.0/s) in 8.0 s\n'
            'rate_load sub /overhead: latency of 800: p50 80.5 us, p99 120.0 us, max 1300.2 us\n')
    assert overhead.exit_lines(text) == {
        'published': 0, 'received': 800, 'p50_us': 80.5, 'p99_us': 120.0, 'max_us': 1300.2}
    assert overhead.exit_lines('terminate called') == {}


def test_spread(overhead):
    assert overhead.spread([3.0, None, 1.0, 2.0]) == (2.0, 1.0, 3.0)
    assert overhead.spread([None]) is None


def test_what_the_repeats_do_not_tell_apart_is_marked(overhead):
    base = (10.0, 9.0, 11.0)
    assert overhead.cell_text((12.0, 10.5, 13.0), base) == '~ 12.0 (10.5-13.0)'
    assert overhead.cell_text((12.0, 11.5, 13.0), base) == '12.0 (11.5-13.0)'
    assert overhead.cell_text((8.0, 7.0, 8.5), base) == '8.0 (7.0-8.5)'
    assert overhead.cell_text((150.4, 120.0, 180.0)) == '150 (120-180)'
    assert overhead.cell_text(None, base) == 'n/a'


def test_the_matrix_rows(overhead):
    def run(cpu, received=800, **tool):
        side = {'cpu_percent': cpu, 'VmRSS': 30.0}
        out = {'wall_s': 8.0, 'pub': {**side, 'published': 800, 'received': 0},
               'sub': {**side, 'published': 0, 'received': received, 'p50_us': 80.0,
                       'p99_us': 120.0}}
        if tool:
            out['tool'] = tool
        return out

    rows = overhead.matrix_rows([{'cell': 'c', 'runs': {
        'A': [run(10.0), run(10.2)],
        'C': [run(20.0, 796, cpu_percent=5.0, VmRSS=40.0, transports=['SHM']),
              run(20.2, 800, cpu_percent=5.0, VmRSS=40.0)]}}])
    assert rows[0][:4] == ['c', 'A', '10.1 (10.0-10.2)', '10.1 (10.0-10.2)']
    assert rows[0][4] == '2020 (2000-2040)'     # 2 x 10.1 % of 8 s over 800 messages
    assert rows[1][2] == '20.1 (20.0-20.2)'     # told apart from A
    assert rows[1][5] == '~ 80.0 (80.0-80.0)'   # the latency is not
    assert rows[1][7] == '99.50'                # the worst delivery of the repeats
    assert rows[1][-1] == '?, SHM'              # one repeat could not tell the transport
    assert len(rows[0]) == len(rows[1]) == 13

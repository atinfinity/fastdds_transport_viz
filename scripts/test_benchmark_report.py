#!/usr/bin/env python3
"""Tests of benchmark_report.py; no ROS. They write to a temporary directory only.
    python3 scripts/test_benchmark_report.py
"""
import contextlib
import gzip
import io
import json
import os
import sys
import tempfile
import unittest
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import benchmark_report as br  # noqa: E402
import transport_benchmark as tb  # noqa: E402
EXPECTED = {'udpv4': 'UDPv4', 'shm': 'SHM', 'ds': 'DS', 'ds_loan': 'DS'}
def repeat(sent=100, received=100, pub=0.001, sub=0.001, lat=(1000, 2000, 3000)):
    return {'sent': sent, 'received': received, 'cpu_pub_s': pub, 'cpu_sub_s': sub,
            'window_s': 30.0, 'latencies_ns': list(lat)}
def cell(size, column, repeats, **kw):
    c = {'size': size, 'column': column, 'expected_transport': EXPECTED[column],
         'observed_transport': EXPECTED[column], 'supported': True, 'note': '',
         'repeats': repeats}
    c.update(kw)
    return c
def doc(*cells):
    return {'schema': 1, 'distro': 'jazzy', 'environment': {}, 'cells': list(cells)}
class BenchmarkReport(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = tmp.name
    def write(self, name, document):
        path = os.path.join(self.dir, name)
        opener = gzip.open if name.endswith('.gz') else open
        with opener(path, 'wt', encoding='utf-8') as f:
            json.dump(document, f)
        return path
    def test_percentile(self):
        self.assertIsNone(br.percentile([], 50))
        self.assertEqual(br.percentile([7], 50), 7)
        self.assertEqual(br.percentile([7], 99), 7)
        self.assertEqual(br.percentile([3, 1, 2], 0), 1)
        self.assertEqual(br.percentile([3, 1, 2], 100), 3)
        self.assertEqual(br.percentile([3, 1, 2], 50), 2)
        self.assertEqual(br.percentile([1, 2, 3, 4], 50), 2.5)
        self.assertAlmostEqual(br.percentile(list(range(101)), 99), 99)
    def test_pool(self):
        self.assertEqual(br.pool([repeat(lat=(1, 2)), repeat(lat=(3,)), {}]), [1, 2, 3])
    def test_cpu_us_per_msg(self):
        self.assertAlmostEqual(br.cpu_us_per_msg(repeat(received=100, pub=0.003, sub=0.001)), 40)
        self.assertIsNone(br.cpu_us_per_msg(repeat(received=0)))
    def test_median_range_and_overlap(self):
        self.assertIsNone(br.median_range([]))
        self.assertEqual(br.median_range([5, 1, 3]), (3, 1, 5))
        self.assertTrue(br.overlap((3, 1, 5), (7, 5, 9)))
        self.assertFalse(br.overlap((3, 1, 4), (7, 5, 9)))
    def test_ratio(self):
        self.assertEqual(br.ratio(6, 3), 2)
        self.assertIsNone(br.ratio(None, 3))
        self.assertIsNone(br.ratio(6, 0))
    def test_delivery(self):
        self.assertEqual(br.delivery([repeat(100, 100), repeat(100, 98)]), 0.99)
        self.assertIsNone(br.delivery([repeat(0, 0)]))
    def test_formats(self):
        self.assertEqual(br.fmt_ns(12_345), '12.3 µs')
        self.assertEqual(br.fmt_ns(250_000), '250 µs')
        self.assertEqual(br.fmt_ns(1_500_000), '1.50 ms')
        self.assertEqual(br.fmt_ns(None), 'n/a')
        self.assertEqual(br.fmt_cpu((40, 38, 45)), '40.0 (38.0-45.0)')
        self.assertEqual(br.fmt_cpu(None), 'n/a')
        self.assertEqual(br.size_label(1024), '1 KiB')
        self.assertEqual(br.size_label(4 * 1024 * 1024), '4 MiB')
        self.assertEqual(br.size_label(100), '100 B')
    def test_table_fixed_input(self):
        # udpv4: p50 2000 ns, cpu 40 us/msg; shm: p50 1000 ns, cpu 20 us/msg
        d = doc(cell(1024, 'udpv4', [repeat(pub=0.003, sub=0.001)]),
                cell(1024, 'shm', [repeat(lat=(500, 1000, 1500), pub=0.001, sub=0.001)]),
                cell(1024, 'ds', [repeat(lat=(250, 500, 750), pub=0.001, sub=0.0005)]))
        head = ('| Size | UDPv4 | SHM | data-sharing | data-sharing + loan'
                ' | UDPv4 ÷ SHM | UDPv4 ÷ DS |')
        sep = '|---|---|---|---|---|---|---|'
        self.assertEqual(br.markdown(d), '\n'.join([
            '### Latency p50 (µs or ms)', '', head, sep,
            '| 1 KiB | 2.0 µs | 1.0 µs | 0.5 µs | n/a | 2.00x | 4.00x |', '',
            '### Latency p99 (µs or ms)', '', head, sep,
            '| 1 KiB | 3.0 µs | 1.5 µs | 0.7 µs | n/a | 2.00x | 4.00x |', '',
            '### CPU per message (pub+sub) (µs/msg, median (min-max))', '', head, sep,
            '| 1 KiB | 40.0 (40.0-40.0) | 20.0 (20.0-20.0) | 15.0 (15.0-15.0) | n/a'
            ' | 2.00x | 2.67x |', '']))
    def test_na_for_missing_and_unsupported(self):
        d = doc(cell(1024, 'udpv4', [repeat()]),
                cell(1024, 'ds_loan', [], supported=False, note='loan unavailable'))
        text = br.markdown(d)
        self.assertEqual(text.count('| 1 KiB | 2.0 µs | n/a | n/a | n/a | n/a | n/a |'), 1)
        self.assertEqual(text.count('### '), 3)
        self.assertIn('n/a: data-sharing + loan at 1 KiB: loan unavailable', text)
        self.assertNotIn('*', text)
    def test_loss_footnote(self):
        d = doc(cell(1048576, 'udpv4', [repeat(sent=100, received=90)]),
                cell(1048576, 'shm', [repeat()]))
        text = br.markdown(d)
        self.assertIn('| 1 MiB | 2.0 µs * | 2.0 µs |', text)
        self.assertIn('| 1 MiB | 22.2 (22.2-22.2) * |', text)
        self.assertEqual(text.count('received/sent below 99%'), 1)
        self.assertTrue(text.index('\\* received') > text.rindex('| 1 MiB'))
        self.assertIn('\\* received/sent below 99%: UDPv4 at 1 MiB: 90.0%', text)
        self.assertNotIn('SHM at 1 MiB: ', text)
        ok = br.markdown(doc(cell(1024, 'udpv4', [repeat(100, 99)])))
        self.assertNotIn('below 99%', ok)
    def test_busy_marker(self):
        busy = dict(repeat(), other_cores=3.5)
        calm = dict(repeat(), other_cores=0.5)
        d = doc(cell(1048576, 'udpv4', [calm, busy, busy]), cell(1048576, 'shm', [calm]))
        text = br.markdown(d)
        self.assertIn('| 1 MiB | 2.0 µs † | 2.0 µs |', text)
        self.assertIn('† host busy during a repeat (other cores > 2): UDPv4 at 1 MiB (r2, r3)',
                      text)
        self.assertNotIn('SHM at 1 MiB (', text)

    def test_busy_and_loss_markers(self):
        d = doc(cell(1024, 'udpv4', [dict(repeat(sent=100, received=90), other_cores=4.0)]))
        text = br.markdown(d)
        self.assertIn('| 1 KiB | 2.0 µs * † |', text)
        self.assertIn('received/sent below 99%', text)
        self.assertIn('† host busy', text)

    def test_no_busy_marker(self):
        d = doc(cell(1024, 'udpv4', [dict(repeat(), other_cores=2.0), repeat()]))
        text = br.markdown(d)
        self.assertNotIn('†', text)

    def test_cpu_overlap_is_no_difference(self):
        udp = [repeat(pub=0.0009, sub=0.0009), repeat(pub=0.0012, sub=0.0012)]
        shm = [repeat(pub=0.0010, sub=0.0010), repeat(pub=0.0011, sub=0.0011)]
        text = br.markdown(doc(cell(1024, 'udpv4', udp), cell(1024, 'shm', shm)))
        rows = [ln for ln in text.splitlines() if ln.startswith('| 1 KiB')]
        self.assertEqual(len(rows), 3)
        self.assertTrue(rows[0].endswith('| 1.00x | n/a |'))   # latency ratios still printed
        self.assertTrue(rows[2].endswith('| no difference | n/a |'))
    def test_transport_mismatch_noted(self):
        d = doc(cell(1024, 'shm', [repeat()], observed_transport='UDPv4'))
        self.assertIn('expected SHM, observed UDPv4', br.markdown(d))
    def test_main_reads_json_and_gz(self):
        d = doc(cell(1024, 'udpv4', [repeat()]))
        outs = []
        for name in ('a.json', 'a.json.gz'):
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                self.assertEqual(br.main(['x', self.write(name, d)]), 0)
            outs.append(buf.getvalue())
        self.assertEqual(outs[0], outs[1])
        self.assertEqual(outs[0], br.markdown(d))
    def test_main_errors(self):
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(br.main(['x', os.path.join(self.dir, 'none.json')]), 1)
            self.assertEqual(br.main(['x', self.write('l.json', [1])]), 1)
            self.assertEqual(br.main(['x']), 2)


class TransportBenchmarkParsing(unittest.TestCase):
    def test_parse_cells(self):
        self.assertEqual(tb.parse_cells("udpv4:1k,shm:4m"), [("udpv4", "1k"), ("shm", "4m")])
        self.assertEqual(len(tb.parse_cells("")), 16)
        with self.assertRaises(ValueError):
            tb.parse_cells("udp:1k")
        with self.assertRaises(ValueError):
            tb.parse_cells("shm:2k")

    def test_result_line(self):
        text = "x\nbench_load RESULT mode=pub topic=/t size=1k sent=10 received=0 elapsed_s=1.500 loan=1\n"
        self.assertEqual(tb.result_line(text), {"mode": "pub", "sent": 10, "received": 0,
                                                "elapsed_s": 1.5, "loan": 1})
        self.assertEqual(tb.result_line("nothing"), {})

    def test_observed_transport(self):
        def frame(transport, topic=tb.TOPIC):
            return json.dumps({"topics": [{"topic": topic, "pairs": [{"transport": transport}]}]})
        self.assertEqual(tb.observed_transport(frame("UDPv4") + "\n" + frame("SHM")), "SHM")
        self.assertEqual(tb.observed_transport(frame("SHM") + "\n{cut"), "SHM")
        self.assertIsNone(tb.observed_transport(frame("SHM", "/other")))
        self.assertIsNone(tb.observed_transport(""))


if __name__ == '__main__':
    unittest.main()

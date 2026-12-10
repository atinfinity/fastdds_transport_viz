#!/usr/bin/env python3
"""Tests of stack_report.py; no ROS. They write to a temporary directory only.
    python3 scripts/test_stack_report.py
"""
import contextlib
import csv
import gzip
import io
import json
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import stack_report  # noqa: E402


def pair(transport, reasons=(), problems=()):
    return {'transport': transport, 'reasons': list(reasons), 'problem_codes': list(problems)}


DOC = {
    'topics': [
        {'topic': '/a', 'kind': 'topic',
         'writers': [{'participant_guid_prefix': 'p1'}],
         'readers': [{'participant_guid_prefix': 'p2'}], 'pairs': [
            pair('UDPv4', ['reader-no-shm-locator'], ['p1']),        # unintended
            pair('UDPv6', ['shm-ipc-namespace-split', 'reader-no-shm-locator']),  # unintended
            pair('UDPv4', ['common-udpv4-locator', 'different-host']),  # other host
            pair('SHM', ['both-shm-locators']),
            pair('NONE', ['intra-process']),
        ]},
        {'topic': '/b', 'kind': 'topic', 'pairs': [pair('TCPv4', ['x']), pair('SHM')]},
        {'topic': '/s', 'kind': 'service', 'pairs': [pair('UDPv4', ['reader-no-shm-locator'])]},
        {'topic': '/e', 'kind': 'topic', 'pairs': []},
    ],
}


class StackReport(unittest.TestCase):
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

    def test_is_unintended(self):
        self.assertTrue(stack_report.is_unintended(pair('UDPv4')))
        self.assertFalse(stack_report.is_unintended(pair('UDPv4', ['different-host'])))
        self.assertFalse(stack_report.is_unintended(pair('SHM')))
        self.assertFalse(stack_report.is_unintended(pair('NONE')))

    def test_all_kinds_row(self):
        row = stack_report.summarize('s', DOC, None)
        self.assertEqual(row['pairs'], 7)         # the NONE pair is out
        self.assertEqual(row['unintended_udp'], 3)
        self.assertEqual(row['unintended_udp_percent'], '42.9')
        self.assertEqual(row['participants'], 2)
        self.assertEqual(row['topics'], 3)
        self.assertEqual(row['top_reasons'],
                         'reader-no-shm-locator:3 shm-ipc-namespace-split:1')
        self.assertEqual(row['top_problem_codes'], 'p1:1')

    def test_topic_kind_row(self):
        row = stack_report.summarize('s', DOC, 'topic')
        self.assertEqual(row['pairs'], 6)
        self.assertEqual(row['unintended_udp'], 2)
        self.assertEqual(row['unintended_udp_percent'], '33.3')

    def test_top_is_limited_and_ordered(self):
        counter = {f'c{i}': 1 for i in range(8)}
        counter['z'] = 3
        self.assertEqual(stack_report.top(counter), 'z:3 c0:1 c1:1 c2:1 c3:1')

    def test_empty_document(self):
        row = stack_report.summarize('s', {}, None)
        self.assertEqual((row['pairs'], row['unintended_udp_percent']), (0, ''))

    def test_stack_name(self):
        self.assertEqual(stack_report.stack_name('d/nav2.viz.json'), 'nav2')
        self.assertEqual(stack_report.stack_name('d/moveit.viz.json.gz'), 'moveit')

    def run_main(self, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
            status = stack_report.main(['stack_report.py', *args])
        return status, out.getvalue()

    def test_main_plain_and_gzip_with_csv(self):
        plain = self.write('nav2.viz.json', DOC)
        packed = self.write('moveit.viz.json.gz', DOC)
        csv_path = os.path.join(self.dir, 'out.csv')
        status, out = self.run_main('--csv', csv_path, plain, packed)
        self.assertEqual(status, 0)
        self.assertEqual(len(out.strip().splitlines()), 2 + 4)   # header, rule, 2 rows per stack
        self.assertIn('| moveit | kind topic |', out)
        with open(csv_path, newline='', encoding='utf-8') as f:
            rows = list(csv.DictReader(f))
        self.assertEqual([r['stack'] for r in rows], ['nav2', 'nav2', 'moveit', 'moveit'])
        self.assertEqual(rows[0]['unintended_udp'], '3')

    def test_main_unreadable(self):
        bad = os.path.join(self.dir, 'bad.viz.json')
        with open(bad, 'w', encoding='utf-8') as f:
            f.write('{')
        self.assertEqual(self.run_main(bad)[0], 1)
        self.assertEqual(self.run_main(os.path.join(self.dir, 'missing.viz.json'))[0], 1)
        array = os.path.join(self.dir, 'array.viz.json')
        with open(array, 'w', encoding='utf-8') as f:
            f.write('[]')
        self.assertEqual(self.run_main(array)[0], 1)

    def test_an_endpoint_without_a_participant_is_not_counted(self):
        doc = {'topics': [{'topic': '/t', 'kind': 'topic',
                           'writers': [{'participant_guid_prefix': 'a'}, {}],
                           'readers': [{'participant_guid_prefix': None}],
                           'pairs': [{'transport': 'SHM', 'reasons': []}]}]}
        self.assertEqual(stack_report.summarize('s', doc, None)['participants'], 1)


if __name__ == '__main__':
    unittest.main()

#!/usr/bin/env python3
"""Tests of accuracy_report.py (#500); no ROS. They write to a temporary directory only.
    python3 scripts/test_accuracy_report.py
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
import accuracy_report  # noqa: E402


def pair(transport, writer='a', reader='b', reasons=(), warnings=(), measured=('SHM',),
         available=True, wnode='/w', rnode='/r'):
    """A pair of participant prefixes `writer` and `reader`, measured over `measured`."""
    return {
        'transport': transport, 'reasons': list(reasons), 'warnings': list(warnings),
        'writer_guid': f'{writer}|00.00.01.03', 'reader_guid': f'{reader}|00.00.02.04',
        'writer_node': wnode, 'reader_node': rnode,
        'measured': {'available': available, 'transports': list(measured)},
    }


def doc(*pairs, topic='/t'):
    return {'topics': [{'topic': topic, 'pairs': list(pairs)}]}


class Classify(unittest.TestCase):
    def kind(self, p):
        return accuracy_report.classify(p)[:2]

    def test_match(self):
        self.assertEqual(self.kind(pair('SHM')), ('match', 'measured'))
        self.assertEqual(self.kind(pair('UDPv4', measured=('UDPv4', 'SHM'))), ('match', 'measured'))

    def test_mismatch(self):
        p = pair('UDPv4', measured=('SHM',), warnings=['measured-transport-mismatch'])
        self.assertEqual(self.kind(p), ('mismatch', 'measured-transport-mismatch'))
        self.assertEqual(self.kind(pair('UDPv4', measured=('SHM',)))[0], 'mismatch')

    def test_datasharing_not_used_is_restored(self):
        # judge_measured overwrote `transport` with what was measured
        p = pair('SHM', warnings=['datasharing-not-used'], measured=('SHM',))
        kind, code, predicted, measured = accuracy_report.classify(p)
        self.assertEqual((kind, code), ('mismatch', 'datasharing-not-used'))
        self.assertEqual((predicted, measured), ('DATA_SHARING', ['SHM']))
        self.assertEqual(accuracy_report.predicted_transport(pair('SHM')), 'SHM')

    def test_datasharing_confirmed(self):
        for code in ('datasharing-confirmed-no-traffic',
                     'datasharing-confirmed-no-data-submessages'):
            self.assertEqual(self.kind(pair('DATA_SHARING', reasons=[code], measured=())),
                             ('match', code))

    def test_datasharing_ambiguous(self):
        for code in ('datasharing-ambiguous-mixed-readers',
                     'datasharing-ambiguous-participant-traffic',
                     'datasharing-no-delivery-observed'):
            self.assertEqual(self.kind(pair('DATA_SHARING', reasons=[code])),
                             ('unverifiable', code))

    def test_unverifiable(self):
        cases = [
            (pair('SHM', available=False, measured=()), 'measured-unavailable'),
            (pair('SHM', reasons=['intra-process'], warnings=['no-traffic-observed'],
                  measured=()), 'intra-process'),
            (pair('SHM', warnings=['no-traffic-observed'], measured=()), 'no-traffic-observed'),
            (pair('SHM', warnings=['delivered-without-measured-traffic'], measured=()),
             'delivered-without-measured-traffic'),
            (pair('SHM', warnings=['stats-writer-instance-limit-suspected'], measured=()),
             'stats-writer-instance-limit-suspected'),
            (pair('UDPv4', warnings=['qos-incompatible', 'qos-incompatible-but-delivered']),
             'qos-incompatible'),
            (pair('UDPv4', reasons=['qos-incompatible-reliability'], measured=()),
             'qos-incompatible'),
            (pair('UDPv4', reasons=['type-name-mismatch']), 'type-name-mismatch'),
            (pair('SHM', warnings=['shm-ipc-namespace-split'], measured=('SHM',)),
             'shm-ipc-namespace-split'),
            (pair('SHM', measured=()), 'no-measured-transport'),
        ]
        for p, code in cases:
            self.assertEqual(self.kind(p), ('unverifiable', code), code)
        self.assertEqual(self.kind({'transport': 'SHM'}), ('unverifiable', 'measured-unavailable'))

    def test_locator_mismatch_is_a_match(self):
        p = pair('UDPv4', measured=('UDPv4',), warnings=['measured-locator-mismatch'])
        self.assertEqual(self.kind(p)[0], 'match')


class Analyze(unittest.TestCase):
    def test_none_pairs_are_skipped(self):
        row, mism, unver = accuracy_report.analyze('c', doc(pair('NONE'), pair('SHM')))
        self.assertEqual(row['pairs_match'], 1)
        self.assertEqual(row['pp_match'], 1)

    def test_participant_pairs_deduplicate(self):
        # three pairs of one participant pair: one match among them and one mismatch -> mismatch
        d = {'topics': [
            {'topic': '/rosout', 'pairs': [pair('SHM'), pair('UDPv4', measured=('SHM',))]},
            {'topic': '/events', 'pairs': [pair('SHM')]},
            {'topic': '/x', 'pairs': [pair('SHM', writer='c', reader='d'),
                                      pair('SHM', writer='c', reader='d')]},
            {'topic': '/u', 'pairs': [pair('SHM', writer='e', reader='f', measured=()),
                                      pair('SHM', writer='e', reader='f', measured=(),
                                           warnings=['no-traffic-observed'])]},
        ]}
        row, mism, unver = accuracy_report.analyze('c', d)
        self.assertEqual((row['pp_match'], row['pp_mismatch'], row['pp_unverifiable']), (1, 1, 1))
        self.assertEqual((row['pairs_match'], row['pairs_mismatch'], row['pairs_unverifiable']),
                         (4, 1, 2))
        self.assertEqual(row['pp_match_percent'], '50.0')
        self.assertEqual(row['pairs_match_percent'], '80.0')
        self.assertEqual(len(mism), 1)
        self.assertEqual(mism[0]['topic'], '/rosout')
        self.assertEqual(mism[0]['predicted'], 'UDPv4')
        self.assertEqual(mism[0]['measured'], 'SHM')
        self.assertEqual(unver, {'no-measured-transport': 1, 'no-traffic-observed': 1})

    def test_mismatch_not_hidden_by_unverifiable(self):
        d = doc(pair('SHM', measured=()), pair('UDPv4', measured=('SHM',)))
        row, _, _ = accuracy_report.analyze('c', d)
        self.assertEqual((row['pp_match'], row['pp_mismatch'], row['pp_unverifiable']), (0, 1, 0))

    def test_locator_mismatch_counted(self):
        d = doc(pair('UDPv4', measured=('UDPv4',), warnings=['measured-locator-mismatch']))
        row, _, _ = accuracy_report.analyze('c', d)
        self.assertEqual((row['pairs_match'], row['locator_mismatch']), (1, 1))

    def test_no_verifiable_has_empty_percent(self):
        row, _, _ = accuracy_report.analyze('c', doc(pair('SHM', measured=())))
        self.assertEqual((row['pp_match_percent'], row['pairs_match_percent']), ('', ''))

    def test_total_row(self):
        a, _, _ = accuracy_report.analyze('a', doc(pair('SHM')))
        b, _, _ = accuracy_report.analyze('b', doc(pair('UDPv4', measured=('SHM',))))
        total = accuracy_report.total_row([a, b])
        self.assertEqual((total['config'], total['pp_match'], total['pp_mismatch']),
                         ('TOTAL', 1, 1))
        self.assertEqual(total['pp_match_percent'], '50.0')


class Baseline(unittest.TestCase):
    def test_equal_when_joined_by_nodes(self):
        stats = doc(pair('SHM', warnings=['datasharing-not-used'], writer='a', reader='b'))
        plain = doc(pair('DATA_SHARING', writer='x', reader='y'))   # other GUIDs
        diff, n = accuracy_report.baseline_differences('c', stats, plain)
        self.assertEqual((diff, n), ([], 1))

    def test_differences(self):
        stats = doc(pair('SHM'), pair('UDPv4', rnode='/other'))
        plain = doc(pair('UDPv4'))
        diff, n = accuracy_report.baseline_differences('c', stats, plain)
        self.assertEqual(n, 2)
        self.assertEqual(sorted((d['reader_node'], d['rebuilt'], d['baseline']) for d in diff),
                         [('/other', 'UDPv4', '-'), ('/r', 'SHM', 'UDPv4')])


class Cli(unittest.TestCase):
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

    def run_main(self, *args):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            status = accuracy_report.main(['accuracy_report.py', *args])
        return status, out.getvalue(), err.getvalue()

    def test_report_gz_and_plain(self):
        a = self.write('one.viz.json.gz', doc(pair('SHM')))
        b = self.write('two.viz.json', doc(pair('UDPv4', measured=('SHM',),
                                                warnings=['measured-transport-mismatch'])))
        status, out, _ = self.run_main(a, b)
        self.assertEqual(status, 0)
        self.assertIn('| one | 1 | 0 | 0 | 100.0 |', out)
        self.assertIn('| two | 0 | 1 | 0 | 0.0 |', out)
        self.assertIn('| TOTAL | 1 | 1 | 0 | 50.0 |', out)
        self.assertIn('| two | /t | /w | /r | UDPv4 | SHM | measured-transport-mismatch |', out)

    def test_csv(self):
        a = self.write('one.viz.json.gz', doc(pair('SHM')))
        target = os.path.join(self.dir, 'out.csv')
        status, _, _ = self.run_main('--csv', target, a)
        self.assertEqual(status, 0)
        with open(target, newline='', encoding='utf-8') as f:
            rows = list(csv.DictReader(f))
        self.assertEqual([r['config'] for r in rows], ['one', 'TOTAL'])
        self.assertEqual(rows[0]['pp_match'], '1')

    def test_baseline_ok_and_skips_nostats_arguments(self):
        a = self.write('one.viz.json.gz', doc(pair('SHM', warnings=['datasharing-not-used'])))
        b = self.write('one.nostats.viz.json.gz', doc(pair('DATA_SHARING', measured=())))
        status, out, _ = self.run_main('--baseline', a, b)
        self.assertEqual(status, 0)
        self.assertIn('None; 1 keys compared.', out)
        self.assertNotIn('nostats', out)

    def test_baseline_difference_exits_1(self):
        a = self.write('one.viz.json.gz', doc(pair('SHM')))
        self.write('one.nostats.viz.json.gz', doc(pair('UDPv4', measured=())))
        status, out, _ = self.run_main('--baseline', a)
        self.assertEqual(status, 1)
        self.assertIn('| one | /t | /w | /r | SHM | UDPv4 |', out)

    def test_baseline_missing_exits_1(self):
        a = self.write('one.viz.json.gz', doc(pair('SHM')))
        status, _, err = self.run_main('--baseline', a)
        self.assertEqual(status, 1)
        self.assertIn('one.nostats.viz.json.gz', err)

    def test_unreadable_documents_exit_1(self):
        status, _, err = self.run_main(os.path.join(self.dir, 'missing.viz.json'))
        self.assertEqual(status, 1)
        self.assertIn('missing.viz.json', err)
        bad = os.path.join(self.dir, 'bad.viz.json')
        with open(bad, 'w', encoding='utf-8') as f:
            f.write('{')
        self.assertEqual(self.run_main(bad)[0], 1)
        self.assertEqual(self.run_main(self.write('list.viz.json', [1]))[0], 1)

    def test_usage_error_exits_2(self):
        self.assertEqual(self.run_main()[0], 2)
        self.assertEqual(self.run_main('--nope', 'x')[0], 2)


if __name__ == '__main__':
    unittest.main()

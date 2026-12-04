#!/usr/bin/env python3
"""Tests of date_forthcoming.py; no ROS. They write to temporary copies only.

    python3 scripts/test_date_forthcoming.py
"""
import contextlib
import glob
import io
import os
import shutil
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import date_forthcoming  # noqa: E402

CHANGELOG = (b'^^^^^^^^^^^^^^^^^^^^^^^^^\n'
             b'Changelog for package pkg\n'
             b'^^^^^^^^^^^^^^^^^^^^^^^^^\n'
             b'\n'
             b'Forthcoming\n'
             b'-----------\n'
             b'* A new thing (#1), with ``--an-option`` and caf\xc3\xa9.\n'
             b'  A second line.\n'
             b'\n'
             b'2.1.0 (2026-01-02)\n'
             b'------------------\n'
             b'* An old thing.\n')
DATED = CHANGELOG.replace(b'Forthcoming\n-----------\n',
                          b'2.2.0 (2026-12-04)\n------------------\n')


class Content(unittest.TestCase):

    def date(self, content, version='2.2.0', date='2026-12-04'):
        return date_forthcoming.date_forthcoming(content, version, date)

    def refused(self, content, part, version='2.2.0'):
        with self.assertRaises(date_forthcoming.Refused) as raised:
            self.date(content, version)
        self.assertIn(part, str(raised.exception))

    def test_the_heading_and_its_underline(self):
        self.assertEqual(self.date(CHANGELOG), (DATED, 'dated'))

    def test_the_underline_has_the_length_of_the_heading(self):
        content, _ = self.date(CHANGELOG, '10.20.30')
        lines = content.split(b'\n')
        self.assertEqual(lines[4], b'10.20.30 (2026-12-04)')
        self.assertEqual(lines[5], b'-' * len(lines[4]))

    def test_again_is_unchanged(self):
        self.assertEqual(self.date(DATED), (DATED, 'unchanged'))

    def test_another_date_changes_the_date_only(self):
        content, done = self.date(DATED, date='2026-12-24')
        self.assertEqual(done, 'date updated')
        self.assertEqual(content, DATED.replace(b'2.2.0 (2026-12-04)', b'2.2.0 (2026-12-24)'))

    def test_the_line_endings_are_kept(self):
        crlf = CHANGELOG.replace(b'\n', b'\r\n')
        self.assertEqual(self.date(crlf)[0], DATED.replace(b'\n', b'\r\n'))

    def test_the_last_section_without_a_final_newline(self):
        content = CHANGELOG[:CHANGELOG.index(b'2.1.0')].rstrip(b'\n')
        self.assertEqual(self.date(content)[0],
                         content.replace(b'Forthcoming\n-----------',
                                         b'2.2.0 (2026-12-04)\n------------------'))

    def test_no_forthcoming(self):
        released = CHANGELOG.replace(b'Forthcoming\n-----------\n* A new thing (#1), with '
                                     b'``--an-option`` and caf\xc3\xa9.\n  A second line.\n\n', b'')
        self.refused(released, "no `Forthcoming` section: the top section is '2.1.0 (2026-01-02)'")
        self.refused(b'^^^\nxyz\n^^^\n', 'the file has no section at all')
        self.refused(b'', 'the file has no section at all')

    def test_forthcoming_under_another_section_is_not_the_top_one(self):
        content = CHANGELOG.replace(b'Forthcoming\n-----------\n',
                                    b'3.0.0 (2026-11-11)\n------------------\n* x\n\n'
                                    b'Forthcoming\n-----------\n')
        self.refused(content, "the top section is '3.0.0 (2026-11-11)'")

    def test_forthcoming_without_entries(self):
        for body in (b'', b'\n', b'\n\n   \n'):
            with self.subTest(body=body):
                self.refused(b'Forthcoming\n-----------\n' + body
                             + b'2.1.0 (2026-01-02)\n------------------\n* An old thing.\n',
                             'the `Forthcoming` section has no entries')
        self.refused(b'Forthcoming\n-----------\n', 'the `Forthcoming` section has no entries')
        self.refused(b'2.2.0 (2026-12-04)\n------------------\n\n',
                     'the `2.2.0 (2026-12-04)` section has no entries')

    def test_the_version_has_a_section_already(self):
        self.refused(CHANGELOG, '2.1.0 has a section already, under the top one (line 10)',
                     version='2.1.0')

    def test_another_version_at_the_top_is_not_taken_for_this_one(self):
        self.refused(DATED, "the top section is '2.2.0 (2026-12-04)'", version='2.2.1')
        self.refused(DATED, "the top section is '2.2.0 (2026-12-04)'", version='12.2.0')

    def test_dashes_in_an_entry_are_no_heading(self):
        content = CHANGELOG.replace(b'  A second line.\n', b'  A second line.\n  ------\n\n-\n')
        self.assertEqual(self.date(content)[1], 'dated')


class Main(unittest.TestCase):

    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = directory.name

    def write(self, name, content):
        path = os.path.join(self.directory, name)
        with open(path, 'wb') as file:
            file.write(content)
        return path

    def read(self, path):
        with open(path, 'rb') as file:
            return file.read()

    def run_main(self, *args, actions=False):
        out, err = io.StringIO(), io.StringIO()
        environ = dict(os.environ, GITHUB_ACTIONS='true' if actions else '')
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err), \
                mock.patch.dict(os.environ, environ):
            status = date_forthcoming.main(['date_forthcoming.py', *args])
        return status, out.getvalue(), err.getvalue()

    def test_the_three_changelogs_of_the_repository(self):
        """Copies of the real files: only the heading and its underline differ."""
        sources = sorted(glob.glob(os.path.join(HERE, '..', 'src', '*', 'CHANGELOG.rst')))
        self.assertEqual([os.path.basename(os.path.dirname(source)) for source in sources],
                         ['fastdds_transport_viz', 'ros2transport', 'rqt_transport_viz'])
        copies = []
        for source in sources:
            package = os.path.basename(os.path.dirname(source))
            copies.append(shutil.copyfile(source, os.path.join(self.directory, package + '.rst')))
        before = [self.read(source) for source in sources]
        version = '99.0.0'   # one that no file has: the test holds after a release too
        tops = [date_forthcoming.split_eol(content.splitlines(keepends=True)[
            date_forthcoming.sections(content.splitlines(keepends=True))[0]])[0]
            for content in before]
        if any(top != b'Forthcoming' for top in tops):
            # right after a release, until the next entry is written: nothing to date
            status, _, err = self.run_main(version, '2026-12-04', *copies)
            self.assertEqual(status, 1)
            self.assertIn('no `Forthcoming` section', err)
            self.assertEqual([self.read(copy) for copy in copies], before)
            return
        status, out, err = self.run_main(version, '2026-12-04', *copies)
        self.assertEqual((status, err), (0, ''))
        self.assertEqual(out.count(': dated as 99.0.0 (2026-12-04)'), 3)
        for source, copy, old in zip(sources, copies, before):
            with self.subTest(source=source):
                self.assertEqual(self.read(source), old)   # the real file is not touched
                old_lines = old.split(b'\n')
                new_lines = self.read(copy).split(b'\n')
                self.assertEqual(len(new_lines), len(old_lines))
                changed = [index for index, pair in enumerate(zip(old_lines, new_lines))
                           if pair[0] != pair[1]]
                self.assertEqual(len(changed), 2)
                first, second = changed
                self.assertEqual(second, first + 1)
                self.assertEqual((old_lines[first], old_lines[second]),
                                 (b'Forthcoming', b'-----------'))
                self.assertEqual((new_lines[first], new_lines[second]),
                                 (b'99.0.0 (2026-12-04)', b'-------------------'))
        dated = [self.read(copy) for copy in copies]
        status, out, _ = self.run_main(version, '2026-12-04', *copies)
        self.assertEqual(status, 0)
        self.assertEqual(out.count('unchanged'), 3)
        self.assertEqual([self.read(copy) for copy in copies], dated)

    def test_dated_then_unchanged_then_the_date_updated(self):
        path = self.write('a.rst', CHANGELOG)
        self.assertEqual(self.run_main('2.2.0', '2026-12-04', path),
                         (0, f'{path}: dated as 2.2.0 (2026-12-04)\n', ''))
        self.assertEqual(self.read(path), DATED)
        self.assertEqual(self.run_main('2.2.0', '2026-12-04', path),
                         (0, f'{path}: unchanged, 2.2.0 (2026-12-04) already\n', ''))
        self.assertEqual(self.read(path), DATED)
        self.assertEqual(self.run_main('2.2.0', '2026-12-05', path),
                         (0, f'{path}: date updated as 2.2.0 (2026-12-05)\n', ''))
        self.assertEqual(self.read(path),
                         DATED.replace(b'2.2.0 (2026-12-04)', b'2.2.0 (2026-12-05)'))

    def test_an_unchanged_file_is_not_written(self):
        path = self.write('a.rst', DATED)
        os.chmod(path, 0o444)
        self.assertEqual(self.run_main('2.2.0', '2026-12-04', path)[0], 0)

    def test_all_or_nothing(self):
        good = self.write('good.rst', CHANGELOG)
        empty = self.write('empty.rst', CHANGELOG.replace(
            b'* A new thing (#1), with ``--an-option`` and caf\xc3\xa9.\n  A second line.\n', b''))
        missing = self.write('missing.rst', CHANGELOG[CHANGELOG.index(b'2.1.0'):])
        absent = os.path.join(self.directory, 'absent.rst')
        for bad in (empty, missing, absent):
            for paths in ((good, bad), (bad, good)):
                with self.subTest(paths=paths):
                    status, out, err = self.run_main('2.2.0', '2026-12-04', *paths)
                    self.assertEqual((status, out), (1, ''))
                    self.assertIn(f'date_forthcoming: {bad}: ', err)
                    self.assertIn('1 of 2 files refused, none written', err)
                    self.assertEqual(self.read(good), CHANGELOG)
        status, _, err = self.run_main('2.2.0', '2026-12-04', good, empty, missing)
        self.assertEqual(status, 1)
        self.assertIn(f'{empty}: the `Forthcoming` section has no entries', err)
        self.assertIn(f"{missing}: no `Forthcoming` section: the top section is "
                      "'2.1.0 (2026-01-02)'", err)
        self.assertIn('2 of 3 files refused', err)
        self.assertEqual(self.read(good), CHANGELOG)

    def test_an_error_annotation_in_github_actions(self):
        missing = self.write('missing.rst', CHANGELOG[CHANGELOG.index(b'2.1.0'):])
        status, out, _ = self.run_main('2.2.0', '2026-12-04', missing, actions=True)
        self.assertEqual(status, 1)
        self.assertEqual(out, f"::error file={missing},title=CHANGELOG not dated::{missing}: "
                              "no `Forthcoming` section: the top section is "
                              "'2.1.0 (2026-01-02)'\n")

    def test_a_bad_version_or_date_writes_nothing(self):
        path = self.write('a.rst', CHANGELOG)
        for version in ('2.2', 'v2.2.0', '2.2.0.1', '2.2.0-rc1', '02.2.0', '2.2.x', '', '2.2.0\n'):
            with self.subTest(version=version):
                status, _, err = self.run_main(version, '2026-12-04', path)
                self.assertEqual(status, 2)
                self.assertIn('is not X.Y.Z', err)
        for date in ('2026-12-4', '04-12-2026', '2026/12/04', '2026-02-30', '2026-13-01',
                     '20261204', 'today', '', '2026-12-04\n'):
            with self.subTest(date=date):
                status, _, err = self.run_main('2.2.0', date, path)
                self.assertEqual(status, 2)
                self.assertIn('is not a YYYY-MM-DD day', err)
        self.assertEqual(self.read(path), CHANGELOG)

    def test_usage(self):
        path = self.write('a.rst', CHANGELOG)
        for args in ((), ('2.2.0',), ('2.2.0', '2026-12-04'), ('--help', '2026-12-04', path)):
            with self.subTest(args=args):
                status, _, err = self.run_main(*args)
                self.assertEqual(status, 2)
                self.assertIn('date_forthcoming.py VERSION DATE FILE...', err)
        self.assertEqual(self.read(path), CHANGELOG)


if __name__ == '__main__':
    unittest.main()

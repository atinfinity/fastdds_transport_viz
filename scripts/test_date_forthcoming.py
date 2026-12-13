#!/usr/bin/env python3
"""Tests of date_forthcoming.py; no ROS. They write to temporary copies only.

    python3 scripts/test_date_forthcoming.py
"""
import contextlib
import glob
import io
import os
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

    def refused(self, content, part, version='2.2.0', kind=date_forthcoming.Refused):
        with self.assertRaises(kind) as raised:
            self.date(content, version)
        self.assertIn(part, str(raised.exception))

    def skipped(self, content, part, version='2.2.0'):
        self.refused(content, part, version, kind=date_forthcoming.Skipped)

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
        self.skipped(released, "no `Forthcoming` section: the top section is '2.1.0 (2026-01-02)'")
        self.skipped(released, "the top section is '2.1.0 (2026-01-02)'", version='2.10.0')
        self.skipped(released, "the top section is '2.1.0 (2026-01-02)'", version='10.0.0')
        self.refused(b'^^^\nxyz\n^^^\n', 'the file has no section at all')
        self.refused(b'', 'the file has no section at all')

    def test_forthcoming_under_another_section_is_not_the_top_one(self):
        content = CHANGELOG.replace(b'Forthcoming\n-----------\n',
                                    b'3.0.0 (2026-11-11)\n------------------\n* x\n\n'
                                    b'Forthcoming\n-----------\n')
        self.refused(content, "the top section is '3.0.0 (2026-11-11)', neither `Forthcoming` "
                              "nor a version before 2.2.0")

    def test_a_top_section_that_is_no_older_version_is_refused(self):
        for title in (b'2.3.0 (2026-11-11)', b'Unreleased', b'2.1.0', b'v2.1.0 (2026-01-02)'):
            with self.subTest(title=title):
                self.refused(title + b'\n' + b'-' * len(title) + b'\n* x\n',
                             f"the top section is '{title.decode()}', neither")

    def test_forthcoming_without_entries(self):
        for body in (b'', b'\n', b'\n\n   \n'):
            with self.subTest(body=body):
                self.skipped(b'Forthcoming\n-----------\n' + body
                             + b'2.1.0 (2026-01-02)\n------------------\n* An old thing.\n',
                             'the `Forthcoming` section has no entries')
        self.skipped(b'Forthcoming\n-----------\n', 'the `Forthcoming` section has no entries')
        self.refused(b'2.2.0 (2026-12-04)\n------------------\n\n',
                     'the `2.2.0 (2026-12-04)` section has no entries')

    def test_the_version_has_a_section_already(self):
        self.refused(CHANGELOG, '2.1.0 has a section already, under the top one (line 10)',
                     version='2.1.0')

    def test_another_version_at_the_top_is_not_taken_for_this_one(self):
        self.skipped(DATED, "the top section is '2.2.0 (2026-12-04)'", version='2.2.1')
        self.skipped(DATED, "the top section is '2.2.0 (2026-12-04)'", version='12.2.0')
        self.refused(DATED, "the top section is '2.2.0 (2026-12-04)', neither", version='2.1.1')

    def test_dashes_in_an_entry_are_no_heading(self):
        content = CHANGELOG.replace(b'  A second line.\n', b'  A second line.\n  ------\n\n-\n')
        self.assertEqual(self.date(content)[1], 'dated')


class Main(unittest.TestCase):

    EMPTY = CHANGELOG.replace(
        b'* A new thing (#1), with ``--an-option`` and caf\xc3\xa9.\n  A second line.\n', b'')
    RELEASED = CHANGELOG[CHANGELOG.index(b'2.1.0'):]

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

    def check_files(self, contents, version='99.0.0', date='2026-12-04'):
        """main() on copies of the contents does what date_forthcoming() says of each.

        Whatever the state of the files: a skipped one gets a section `No changes` on top, a
        dated one differs in its heading and underline only, and with one refused, or all
        skipped, none is written.
        Returns what was expected of each: 'dated', 'skipped' or 'refused'.
        """
        new_title = f'{version} ({date})'.encode()
        expected = []
        for content in contents:
            try:
                expected.append(date_forthcoming.date_forthcoming(content, version, date)[1])
            except date_forthcoming.Skipped:
                expected.append('skipped')
            except date_forthcoming.Refused:
                expected.append('refused')
        copies = [self.write(f'{index}.rst', content) for index, content in enumerate(contents)]
        status, out, err = self.run_main(version, date, *copies)
        after = [self.read(copy) for copy in copies]
        if 'refused' in expected or 'dated' not in expected:
            self.assertEqual((status, out), (1, ''))
            self.assertIn('none written', err)
            self.assertEqual(after, list(contents))
            return expected
        self.assertEqual((status, err), (0, ''))
        for copy, old, new, done in zip(copies, contents, after, expected):
            with self.subTest(copy=copy, done=done):
                if done == 'skipped':
                    self.assertIn(f'{copy}: no changes as {version} ({date})\n', out)
                    self.assertEqual(new, date_forthcoming.no_changes(old, version, date))
                    self.assertIn(new_title + (b'\r\n' if b'\r\n' in old else b'\n'), new)
                    self.assertIn(b'* No changes.', new)
                    continue
                self.assertEqual(done, 'dated')
                self.assertIn(f'{copy}: dated as {version} ({date})\n', out)
                old_lines, new_lines = old.split(b'\n'), new.split(b'\n')
                self.assertEqual(len(new_lines), len(old_lines))
                changed = [index for index, pair in enumerate(zip(old_lines, new_lines))
                           if pair[0] != pair[1]]
                self.assertEqual(len(changed), 2)
                first, second = changed
                self.assertEqual(second, first + 1)
                self.assertEqual((old_lines[first].rstrip(b'\r'), old_lines[second].rstrip(b'\r')),
                                 (b'Forthcoming', b'-----------'))
                self.assertEqual((new_lines[first].rstrip(b'\r'), new_lines[second].rstrip(b'\r')),
                                 (new_title, b'-' * len(new_title)))
        # again: nothing changes
        status, out, _ = self.run_main(version, date, *copies)
        self.assertEqual(status, 0)
        self.assertEqual(out.count(': unchanged, '), len(copies))
        self.assertEqual([self.read(copy) for copy in copies], after)
        return expected

    def test_the_three_changelogs_of_the_repository(self):
        """Copies of the real files, in whatever state a pull request leaves them.

        The version is one that no file has, so this holds after a release too, when the top
        sections are versions, and with an empty `Forthcoming`.
        """
        sources = sorted(glob.glob(os.path.join(HERE, '..', 'src', '*', 'CHANGELOG.rst')))
        self.assertEqual([os.path.basename(os.path.dirname(source)) for source in sources],
                         ['fastdds_transport_viz', 'fastdds_transport_viz_cli', 'rqt_fastdds_transport_viz'])
        before = [self.read(source) for source in sources]
        expected = self.check_files(before)
        # the script has nothing to refuse in them: each is dated or gets `No changes`
        self.assertNotIn('refused', expected)
        self.assertEqual([self.read(source) for source in sources], before)   # not touched

    def test_the_states_the_changelogs_go_through(self):
        empty_on_top = b'Forthcoming\n-----------\n\n' + self.RELEASED
        for name, contents, expected in (
                ('before a release', (CHANGELOG, CHANGELOG, CHANGELOG), ['dated'] * 3),
                ('one empty Forthcoming on top', (CHANGELOG, empty_on_top, CHANGELOG),
                 ['dated', 'skipped', 'dated']),
                ('one without a change', (self.RELEASED, CHANGELOG, self.EMPTY),
                 ['skipped', 'dated', 'skipped']),
                ('right after a release', (self.RELEASED,) * 3, ['skipped'] * 3),
                ('every Forthcoming empty', (empty_on_top, self.EMPTY, empty_on_top),
                 ['skipped'] * 3),
                ('after a release, one empty Forthcoming', (self.RELEASED, empty_on_top),
                 ['skipped'] * 2),
                ('one broken', (CHANGELOG, b'^^^\nxyz\n^^^\n', empty_on_top),
                 ['dated', 'refused', 'skipped']),
                ('CRLF', (CHANGELOG.replace(b'\n', b'\r\n'), empty_on_top),
                 ['dated', 'skipped'])):
            with self.subTest(name=name):
                self.assertEqual(self.check_files(contents, '2.2.0'), expected)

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

    def test_a_package_without_a_change_gets_a_section_no_changes(self):
        good = self.write('good.rst', CHANGELOG)
        empty = self.write('empty.rst', self.EMPTY)
        released = self.write('released.rst', self.RELEASED)
        status, out, err = self.run_main('2.2.0', '2026-12-04', empty, good, released)
        self.assertEqual((status, err), (0, ''))
        self.assertEqual(out, f'{good}: dated as 2.2.0 (2026-12-04)\n'
                              f'{empty}: no changes as 2.2.0 (2026-12-04)\n'
                              f'{released}: no changes as 2.2.0 (2026-12-04)\n')
        section = b'2.2.0 (2026-12-04)\n------------------\n* No changes.\n\n'
        self.assertEqual(self.read(good), DATED)
        self.assertEqual(self.read(empty), self.EMPTY.replace(
            b'Forthcoming\n-----------\n', section[:-1]))
        self.assertEqual(self.read(released), section + self.RELEASED)
        # again: nothing changes; with another date: the date only
        status, out, _ = self.run_main('2.2.0', '2026-12-04', empty, good, released)
        self.assertEqual((status, out.count(': unchanged, ')), (0, 3))
        status, out, _ = self.run_main('2.2.0', '2026-12-05', empty, good, released)
        self.assertEqual((status, out.count(': date updated as ')), (0, 3))
        self.assertEqual(self.read(released),
                         (section + self.RELEASED).replace(b'2026-12-04', b'2026-12-05'))

    def test_no_changes_without_a_final_newline_or_with_crlf(self):
        content = b'Forthcoming\r\n-----------\r\n'
        self.assertEqual(date_forthcoming.no_changes(content, '2.2.0', '2026-12-04'),
                         b'2.2.0 (2026-12-04)\r\n------------------\r\n* No changes.\r\n')
        content = b'Forthcoming\n-----------\n2.1.0 (2026-01-02)\n------------------\n* x\n'
        self.assertEqual(date_forthcoming.no_changes(content, '2.2.0', '2026-12-04'),
                         b'2.2.0 (2026-12-04)\n------------------\n* No changes.\n\n'
                         b'2.1.0 (2026-01-02)\n------------------\n* x\n')

    def test_a_notice_annotation_in_github_actions(self):
        good = self.write('good.rst', CHANGELOG)
        released = self.write('released.rst', self.RELEASED)
        status, out, _ = self.run_main('2.2.0', '2026-12-04', good, released, actions=True)
        self.assertEqual(status, 0)
        self.assertIn(f'::notice file={released},title=CHANGELOG no changes::{released}: 2.2.0 '
                      'has no entry here, dated as `No changes`: no `Forthcoming` section: the '
                      "top section is '2.1.0 (2026-01-02)'\n", out)
        self.assertNotIn('::error', out)

    def test_nothing_to_date_in_any_file_is_an_error(self):
        empty = self.write('empty.rst', self.EMPTY)
        released = self.write('released.rst', self.RELEASED)
        for paths in ((empty,), (released,), (empty, released)):
            with self.subTest(paths=paths):
                status, out, err = self.run_main('2.2.0', '2026-12-04', *paths)
                self.assertEqual((status, out), (1, ''))
                self.assertIn('no file has anything to date as 2.2.0', err)
                for path in paths:
                    self.assertIn(f'date_forthcoming: {path}: ', err)
        status, out, _ = self.run_main('2.2.0', '2026-12-04', empty, released, actions=True)
        self.assertEqual(status, 1)
        self.assertEqual(out, '::error title=CHANGELOG not dated::no file has anything to date '
                              'as 2.2.0: none has a `Forthcoming` section with entries\n')
        self.assertEqual(self.read(empty), self.EMPTY)
        self.assertEqual(self.read(released), self.RELEASED)

    def test_all_or_nothing(self):
        good = self.write('good.rst', CHANGELOG)
        skipped = self.write('skipped.rst', self.RELEASED)
        newer = self.write('newer.rst', CHANGELOG.replace(
            b'Forthcoming\n-----------', b'3.0.0 (2026-11-11)\n------------------'))
        twice = self.write('twice.rst', CHANGELOG.replace(b'2.1.0 (2026-01-02)',
                                                          b'2.2.0 (2026-01-02)'))
        broken = self.write('broken.rst', b'^^^\nxyz\n^^^\n')
        absent = os.path.join(self.directory, 'absent.rst')
        for bad in (newer, twice, broken, absent):
            for paths in ((good, skipped, bad), (bad, skipped, good)):
                with self.subTest(paths=paths):
                    status, out, err = self.run_main('2.2.0', '2026-12-04', *paths)
                    self.assertEqual((status, out), (1, ''))
                    self.assertIn(f'date_forthcoming: {bad}: ', err)
                    self.assertIn('1 of 3 files refused, none written', err)
                    self.assertEqual(self.read(good), CHANGELOG)
        status, _, err = self.run_main('2.2.0', '2026-12-04', good, newer, twice)
        self.assertEqual(status, 1)
        self.assertIn(f"{newer}: the top section is '3.0.0 (2026-11-11)', neither", err)
        self.assertIn(f'{twice}: 2.2.0 has a section already, under the top one (line 10)', err)
        self.assertIn('2 of 3 files refused', err)
        self.assertEqual(self.read(good), CHANGELOG)

    def test_an_error_annotation_in_github_actions(self):
        broken = self.write('broken.rst', b'^^^\nxyz\n^^^\n')
        status, out, _ = self.run_main('2.2.0', '2026-12-04', broken, actions=True)
        self.assertEqual(status, 1)
        self.assertEqual(out, f'::error file={broken},title=CHANGELOG not dated::{broken}: '
                              'no `Forthcoming` section: the file has no section at all\n')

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

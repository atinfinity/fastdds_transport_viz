#!/usr/bin/env python3
"""Tests of check_versions.py; no ROS. They write to a temporary tree only.
    python3 scripts/test_check_versions.py
"""
import contextlib
import io
import os
import shutil
import sys
import tempfile
import unittest
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check_versions  # noqa: E402
ROOT = os.path.join(HERE, '..')
FILES = ['.release-please-manifest.json', 'foxglove/package.json',
         'foxglove/package-lock.json']
for _package in check_versions.PACKAGES:
    FILES += [f'src/{_package}/package.xml', f'src/{_package}/CHANGELOG.rst']
for _package in check_versions.SETUP_PY:
    FILES.append(f'src/{_package}/setup.py')


class CheckVersions(unittest.TestCase):

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = tmp.name
        for path in FILES:
            os.makedirs(os.path.dirname(os.path.join(self.root, path)), exist_ok=True)
            shutil.copy(os.path.join(ROOT, path), os.path.join(self.root, path))

    def run_main(self, *args):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            status = check_versions.main(['check_versions.py', *args])
        return status, out.getvalue(), err.getvalue()

    def edit(self, path, old, new, count=1):
        full = os.path.join(self.root, path)
        with open(full, encoding='utf-8') as file:
            text = file.read()
        self.assertIn(old, text)
        with open(full, 'w', encoding='utf-8') as file:
            file.write(text.replace(old, new, count))

    def test_the_repository_agrees(self):
        status, out, err = self.run_main()
        self.assertEqual((status, err), (0, ''))
        self.assertIn('all ', out)

    def test_one_file_off_fails_and_is_named(self):
        version = check_versions.versions(self.root)[0][1]
        for path, old in (
                ('src/fastdds_transport_viz_cli/package.xml', f'<version>{version}</version>'),
                ('src/rqt_fastdds_transport_viz/setup.py', f"version='{version}'"),
                ('src/rqt_fastdds_transport_viz/CHANGELOG.rst', f'{version} ('),
                ('.release-please-manifest.json', f'"{version}"'),
                ('foxglove/package.json', f'"version": "{version}"')):
            with self.subTest(path=path):
                self.edit(path, old, old.replace(version, '9.9.9'))
                status, _, err = self.run_main(self.root)
                self.assertEqual(status, 1)
                self.assertIn(f'check_versions: {path}', err)
                self.edit(path, old.replace(version, '9.9.9'), old)
                self.assertEqual(self.run_main(self.root)[0], 0)

    def test_forthcoming_above_the_dated_section_is_skipped(self):
        path = 'src/fastdds_transport_viz_cli/CHANGELOG.rst'
        version = check_versions.versions(self.root)[0][1]
        self.edit(path, f'{version} (', f'Forthcoming\n-----------\n* x\n\n{version} (')
        self.assertEqual(self.run_main(self.root)[0], 0)

    def test_a_changelog_one_release_behind_fails(self):
        path = 'src/rqt_fastdds_transport_viz/CHANGELOG.rst'
        version = check_versions.versions(self.root)[0][1]
        full = os.path.join(self.root, path)
        with open(full, encoding='utf-8') as file:
            lines = file.read().splitlines(keepends=True)
        # Drop the whole section of the current version, whatever its entries: in a release where
        # the package has changes (2.8.1), more than `* No changes.` stands under its title.
        start = next(i for i, line in enumerate(lines) if line.startswith(version + ' ('))
        end = next((i for i in range(start + 2, len(lines) - 1)
                    if lines[i][:1].isdigit() and set(lines[i + 1].strip()) == {'-'}), len(lines))
        with open(full, 'w', encoding='utf-8') as file:
            file.write(''.join(lines[:start] + lines[end:]))
        status, _, err = self.run_main(self.root)
        self.assertEqual(status, 1)
        self.assertIn(path, err)

    def test_the_underline_has_to_be_as_long_as_the_title_and_crlf_is_read(self):
        path = 'src/fastdds_transport_viz_cli/CHANGELOG.rst'
        version = check_versions.versions(self.root)[0][1]
        self.edit(path, f'{version} (', 'Unreleased\n-\n* x\n\n' + f'{version} (')
        self.assertEqual(self.run_main(self.root)[0], 0)
        full = os.path.join(self.root, path)
        with open(full, encoding='utf-8', newline='') as file:
            text = file.read()
        with open(full, 'w', encoding='utf-8', newline='') as file:
            file.write(text.replace('\n', '\r\n'))
        status, out, err = self.run_main(self.root)
        self.assertEqual((status, err), (0, ''))
        self.assertIn('all ', out)
    def test_an_undated_top_section_is_refused(self):
        path = 'src/fastdds_transport_viz_cli/CHANGELOG.rst'
        version = check_versions.versions(self.root)[0][1]
        self.edit(path, f'{version} (', 'Unreleased\n----------\n* x\n\n' + f'{version} (')
        status, _, err = self.run_main(self.root)
        self.assertEqual(status, 2)
        self.assertIn("the newest section is 'Unreleased'", err)

    def test_a_missing_file_is_a_usage_error(self):
        os.remove(os.path.join(self.root, 'src/fastdds_transport_viz_cli/setup.py'))
        status, _, err = self.run_main(self.root)
        self.assertEqual(status, 2)
        self.assertIn('src/fastdds_transport_viz_cli/setup.py', err)

    def test_usage(self):
        self.assertEqual(self.run_main('--help')[0], 2)


if __name__ == '__main__':
    unittest.main()

#!/usr/bin/env python3
"""Tests of check_commit_subjects.py; no ROS, only git.

    python3 scripts/test_check_commit_subjects.py
"""
import contextlib
import io
import os
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_commit_subjects  # noqa: E402


class CheckSubject(unittest.TestCase):

    def test_fits(self):
        for subject in (
                'feat: an rqt panel with the transport of each pair (#258)',
                'fix(list,watch): the notes under --top (#366)',
                'docs(bag): review of #372',
                'test(stats): three measured frames',
                'ci: eight CTest tests at a time',
                'build(deps): bump actions/setup-node from 5 to 7 in the actions group',
                'refactor: x', 'perf: x', 'style: x', 'chore: x',
                'feat!: the JSON document has no top-level array',
                'feat(json)!: the JSON document has no top-level array',
                'fix(web-viewer): a scope with a hyphen',
                'fix: a colon later: in the description',
                'Revert "feat: x"',
                'Revert "fix(list,watch): the notes under --top (#366)"',
                'Revert "Revert "feat: x""',
                'Revert "feat: say "hi""'):
            with self.subTest(subject=subject):
                self.assertIsNone(check_commit_subjects.check_subject(subject))

    def test_every_type_is_tried(self):
        for kind in check_commit_subjects.TYPES:
            self.assertIsNone(check_commit_subjects.check_subject(f'{kind}: x'))
        self.assertEqual(len(check_commit_subjects.TYPES), 10)

    def test_does_not_fit(self):
        for subject, part in (
                ('whatif: predict what a setting would change',
                 "'whatif' is not one of the types"),
                ('test_stats: three measured frames', "'test_stats' is not one of the types"),
                ('revert: the last one', "'revert' is not one of the types"),
                ('docs, test: the ports of one document', 'does not start with'),
                ('Discovery load: what there is to discover', 'does not start with'),
                ('Bump the actions group with 6 updates', 'does not start with'),
                ('Revert "whatif: x"', "the reverted subject: 'whatif' is not one of the types"),
                ('Revert "Fix the build"', 'the reverted subject: does not start with'),
                ('Revert "feat: x" again', 'does not start with'),
                ('Reapply "feat: x"', "reword it with the type of that commit"),
                ('Revert "Reapply "feat: x""',
                 "the reverted subject: git's own subject of a reapplied commit"),
                ('Revert "fixup! feat: x"', 'the reverted subject: a fixup of another commit'),
                ('Revert "Merge pull request #1 from a/b"',
                 'the reverted subject: does not start with'),
                ('Revert ""', 'the reverted subject: does not start with'),
                ('Revert the last one', 'does not start with'),
                ('', 'does not start with'),
                ('fix!(scope): the mark before the scope', 'does not start with'),
                ('fix(a)(b): two scopes', 'does not start with'),
                ('fix (scope): a space before the scope', 'does not start with'),
                ('fix : a space before the colon', 'does not start with'),
                ('Fix: upper case', "lower case: 'fix'"),
                ('FEAT(x): upper case', "lower case: 'feat'"),
                ('fix(): no scope in the parentheses', 'the scope is empty'),
                ('fix(the list): x', 'the scope has a space'),
                ('fix:', 'no description'),
                ('fix: ', 'no description'),
                ('fix(scope)!:   ', 'no description'),
                ('fix:no space', 'one space'),
                ('fix:  two spaces', 'one space'),
                ('fixup! fix: the notes under --top', 'a fixup of another commit'),
                ('squash! fix: the notes under --top', 'a fixup of another commit'),
                ('amend! fix: the notes under --top', 'a fixup of another commit')):
            with self.subTest(subject=subject):
                reason = check_commit_subjects.check_subject(subject)
                self.assertIsNotNone(reason)
                self.assertIn(part, reason)


class Range(unittest.TestCase):
    """main() on a repository made here: main, and a branch with a merge of main in it."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.cwd = os.getcwd()
        self.addCleanup(os.chdir, self.cwd)
        os.chdir(self.tmp.name)
        self.git('init', '-q', '-b', 'main')
        self.commit('Initial commit')            # before the range: never looked at
        self.git('checkout', '-q', '-b', 'topic')

    def git(self, *args):
        env = {
            'PATH': os.environ['PATH'], 'HOME': self.tmp.name,
            'GIT_CONFIG_GLOBAL': os.devnull, 'GIT_CONFIG_SYSTEM': os.devnull,
            'GIT_AUTHOR_NAME': 't', 'GIT_AUTHOR_EMAIL': 't@example.com',
            'GIT_COMMITTER_NAME': 't', 'GIT_COMMITTER_EMAIL': 't@example.com'}
        return subprocess.run(
            ['git', *args], check=True, capture_output=True, text=True, env=env).stdout

    def commit(self, subject, body=''):
        self.git('commit', '-q', '--allow-empty', '-m', subject, *(['-m', body] if body else []))

    def run_main(self, revision_range):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            status = check_commit_subjects.main(['check_commit_subjects.py', revision_range])
        return status, out.getvalue(), err.getvalue()

    def test_all_fit(self):
        self.commit('feat(list): a column')
        self.commit('fix!: the exit status', 'BREAKING CHANGE: 3, not 1')
        status, out, _ = self.run_main('main..topic')
        self.assertEqual(status, 0)
        self.assertEqual(
            out, 'check_commit_subjects: 2 commits of main..topic, 0 not conventional\n')

    def test_each_commit_is_checked_and_named(self):
        self.commit('feat(list): a column')
        self.commit('whatif: a prediction')
        self.commit('Fix the build')
        status, out, _ = self.run_main('main..topic')
        self.assertEqual(status, 1)
        lines = out.splitlines()
        self.assertRegex(lines[0], r'^[0-9a-f]{7,} whatif: a prediction$')
        self.assertIn("'whatif' is not one of the types", lines[1])
        self.assertRegex(lines[2], r'^[0-9a-f]{7,} Fix the build$')
        self.assertIn('does not start with', lines[3])
        self.assertEqual(
            lines[4], 'check_commit_subjects: 3 commits of main..topic, 2 not conventional')
        self.assertIn('CONTRIBUTING.md', lines[5])
        self.assertNotIn('feat(list)', out)

    def test_a_merge_commit_is_skipped_and_what_it_brings_is_not_in_the_range(self):
        self.commit('fix: one')
        self.git('checkout', '-q', 'main')
        self.commit('Not conventional, but on main already')
        self.git('checkout', '-q', 'topic')
        self.git('merge', '-q', '--no-ff', '-m', "Merge branch 'main' into topic", 'main')
        self.assertEqual(self.git('rev-list', '--merges', '--count', 'main..topic').strip(), '1')
        status, out, _ = self.run_main('main..topic')
        self.assertEqual(status, 0)
        self.assertIn('1 commits of main..topic, 0 not conventional', out)

    def test_only_the_subject_counts(self):
        self.commit('Fix the build', 'fix: this is the body')
        self.assertEqual(self.run_main('main..topic')[0], 1)

    def test_the_parents_of_a_merge_commit_as_the_range(self):
        # What the job gives: the checkout is the merge of the branch into main as it is now.
        self.commit('fix: one')
        self.git('checkout', '-q', 'main')
        self.commit('Not conventional, on main after the branch started')
        self.git('checkout', '-q', '--detach', 'main')
        self.git('merge', '-q', '--no-ff', '-m', 'Merge topic into main', 'topic')
        status, out, _ = self.run_main('HEAD^1..HEAD^2')
        self.assertEqual(status, 0)
        self.assertIn('1 commits of HEAD^1..HEAD^2, 0 not conventional', out)
        self.git('checkout', '-q', 'topic')
        self.commit('Fix two')
        self.git('checkout', '-q', '--detach', 'main')
        self.git('merge', '-q', '--no-ff', '-m', 'Merge topic into main', 'topic')
        status, out, _ = self.run_main('HEAD^1..HEAD^2')
        self.assertEqual(status, 1)
        self.assertIn(' Fix two\n', out)
        self.assertIn('2 commits of HEAD^1..HEAD^2, 1 not conventional', out)

    def test_a_revert_made_by_git(self):
        with open('file', 'w') as file:
            file.write('x\n')
        self.git('add', 'file')
        self.git('commit', '-q', '-m', 'feat(list): a column')
        self.git('revert', '--no-edit', 'HEAD')
        self.assertEqual(self.git('log', '-1', '--format=%s').strip(),
                         'Revert "feat(list): a column"')
        status, out, _ = self.run_main('main..topic')
        self.assertEqual(status, 0)
        self.assertIn('2 commits of main..topic, 0 not conventional', out)

    def test_a_revert_of_a_subject_that_does_not_fit(self):
        with open('file', 'w') as file:
            file.write('x\n')
        self.git('add', 'file')
        self.git('commit', '-q', '-m', 'Add a column')
        self.git('revert', '--no-edit', 'HEAD')
        status, out, _ = self.run_main('main..topic')
        self.assertEqual(status, 1)
        self.assertIn(' Revert "Add a column"\n', out)
        self.assertIn('the reverted subject: does not start with', out)
        self.assertIn('2 commits of main..topic, 2 not conventional', out)

    def test_a_revert_of_a_revert_made_by_git(self):
        with open('file', 'w') as file:
            file.write('x\n')
        self.git('add', 'file')
        self.git('commit', '-q', '-m', 'feat(list): a column')
        self.git('revert', '--no-edit', 'HEAD')
        self.git('revert', '--no-edit', 'HEAD')
        subject = self.git('log', '-1', '--format=%s').strip()
        status, out, _ = self.run_main('main..topic')
        if subject.startswith('Reapply '):      # git 2.43 and later
            self.assertEqual(status, 1)
            self.assertIn("reword it with the type of that commit", out)
            self.assertIn('3 commits of main..topic, 1 not conventional', out)
        else:
            self.assertEqual(subject, 'Revert "Revert "feat(list): a column""')
            self.assertEqual(status, 0)

    def test_output_of_git_that_is_not_utf8(self):
        # git itself turns a subject into the log's encoding, UTF-8 unless the repository says so.
        self.git('config', 'i18n.logOutputEncoding', 'ISO-8859-1')
        self.commit('fix: caf\u00e9')
        self.commit('caf\u00e9 fixed')
        status, out, _ = self.run_main('main..topic')
        self.assertEqual(status, 1)
        self.assertNotIn('fix: caf', out)
        self.assertIn(' caf\ufffd fixed\n', out)
        self.assertIn('2 commits of main..topic, 1 not conventional', out)

    def test_an_empty_range_passes(self):
        status, out, _ = self.run_main('main..topic')
        self.assertEqual(status, 0)
        self.assertIn('0 commits', out)

    def test_an_unknown_revision_is_an_error_of_its_own(self):
        status, out, err = self.run_main('main..no-such-branch')
        self.assertEqual(status, 2)
        self.assertEqual(out, '')
        self.assertIn('git log failed', err)

    def test_usage(self):
        for argv in (['x'], ['x', 'a', 'b'], ['x', '--all']):
            err = io.StringIO()
            with contextlib.redirect_stderr(err):
                self.assertEqual(check_commit_subjects.main(argv), 2)
            self.assertIn('check_commit_subjects.py <range>', err.getvalue())


if __name__ == '__main__':
    unittest.main()

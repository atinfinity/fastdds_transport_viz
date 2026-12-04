#!/usr/bin/env python3
"""Check that the commit subjects of a git range follow Conventional Commits (#326).

    python3 check_commit_subjects.py <range>        e.g. origin/main..HEAD

release-please takes the next version from the subjects, and pull requests are merged with a
merge commit, so every commit of a pull request reaches main: each one is checked, the merge
commits excepted. A subject is

    <type>[(<scope>)][!]: <description>

with one of the types below; `!` marks a breaking change (a `BREAKING CHANGE:` footer in the
body does too, which is not looked at here). git's own subject of a revert, `Revert "<subject>"`,
fits when the subject in the quotes does; release-please skips it, so it makes no release and does
not take back the bump of the commit it reverts. A revert of a revert is `Reapply "<subject>"`
from git 2.43 on, which does not fit: it is reworded with the type of the commit it brings back.
Every subject that does not fit is printed with
the reason. Exit status: 0 if all fit, 1 if one does not, 2 for a usage or git error.
"""
import re
import subprocess
import sys

TYPES = ('feat', 'fix', 'docs', 'test', 'ci', 'build', 'refactor', 'perf', 'style', 'chore')

HEAD = re.compile(r'^(?P<type>[^\s():!]+)(?P<scope>\([^()]*\))?(?P<bang>!)?:(?P<rest>.*)$')
AUTOSQUASH = re.compile(r'^(fixup|squash|amend)! ')
REVERT = re.compile(r'^Revert "(?P<subject>.*)"$')
REAPPLY = re.compile(r'^Reapply "')


def check_subject(subject):
    """Why the subject does not fit, or None if it does."""
    if AUTOSQUASH.match(subject):
        return 'a fixup of another commit: squash it into that one (git rebase --autosquash)'
    revert = REVERT.match(subject)
    if revert:
        reason = check_subject(revert['subject'])
        return f'the reverted subject: {reason}' if reason else None
    if REAPPLY.match(subject):
        return ("git's own subject of a reapplied commit: reword it with the type of that commit,"
                " for example 'feat: reapply ...'")
    head = HEAD.match(subject)
    if not head:
        return "does not start with '<type>: ' or '<type>(<scope>): '"
    kind = head['type']
    if kind not in TYPES:
        if kind.lower() in TYPES:
            return f"the type is written in lower case: '{kind.lower()}'"
        return f"'{kind}' is not one of the types ({', '.join(TYPES)})"
    scope = head['scope']
    if scope is not None and (len(scope) == 2 or re.search(r'\s', scope)):
        return 'the scope is empty' if len(scope) == 2 else 'the scope has a space in it'
    rest = head['rest']
    if not rest.strip():
        return 'no description after the colon'
    if not re.match(r'^ \S', rest):
        return 'one space goes between the colon and the description'
    return None


def subjects(revision_range):
    """(abbreviated hash, subject) of every non-merge commit of the range, oldest first.

    Output of git that is not UTF-8 (i18n.logOutputEncoding) is read with U+FFFD in it and
    judged like any other.
    """
    out = subprocess.run(
        ['git', 'log', '--no-merges', '--reverse', '--format=%h%x09%s', revision_range, '--'],
        check=True, capture_output=True, encoding='utf-8', errors='replace').stdout
    return [tuple(line.split('\t', 1)) for line in out.splitlines()]


def main(argv):
    if len(argv) != 2 or argv[1].startswith('-'):
        print(__doc__, file=sys.stderr)
        return 2
    try:
        commits = subjects(argv[1])
    except subprocess.CalledProcessError as error:
        print(f'check_commit_subjects: git log failed: {error.stderr.strip()}', file=sys.stderr)
        return 2
    failed = 0
    for sha, subject in commits:
        reason = check_subject(subject)
        if reason:
            failed += 1
            print(f'{sha} {subject}\n    {reason}')
    print(f'check_commit_subjects: {len(commits)} commits of {argv[1]}, {failed} not conventional')
    if failed:
        print('See "Commit messages" in CONTRIBUTING.md; `git rebase -i` and `reword` change a '
              'subject.')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))

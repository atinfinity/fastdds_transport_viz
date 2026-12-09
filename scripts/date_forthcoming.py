#!/usr/bin/env python3
"""Date the `Forthcoming` section of catkin-format CHANGELOG.rst files for a release (#326).

    python3 date_forthcoming.py VERSION DATE FILE...     e.g. 2.2.0 2026-12-04 src/*/CHANGELOG.rst

In each file the heading of the top section, `Forthcoming`, becomes `VERSION (DATE)`, with a
`-` underline of the new length; nothing else changes, byte for byte (the line endings are kept).
Running it again does nothing, and with another DATE it changes the date only: a top section
that is already `VERSION (<a date>)` is taken for the dated one. The release-please workflow
runs it in the release pull request, whose branch release-please rebuilds from main.

A package without a change in this release (a file whose top section is an older version,
or whose `Forthcoming` has no entries) gets a dated section of its own, `VERSION (DATE)` with
the entry `* No changes.`, so that every package has a section for every release, as bloom
reads them (#484); the older sections stay as they are. Running it again does nothing there
either. A file is refused, with the reason, when VERSION has a section further down, when its
top section is anything else (a newer version, another heading, none at all, a dated section
without entries), or when it cannot be read. If one file is refused, or if no file has an entry
of its own to date (a release without an entry anywhere), none is written. With
GITHUB_ACTIONS=true the reasons are also printed as `::notice` and `::error` annotations.
Exit status: 0 if at least
one file is dated and none refused, 1 otherwise, 2 for a usage error, a VERSION that is not
X.Y.Z or a DATE that is not a YYYY-MM-DD day.
"""
import datetime
import os
import re
import sys

FORTHCOMING = b'Forthcoming'
VERSION = re.compile(r'^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\Z')
DATE = re.compile(r'^[0-9]{4}-[0-9]{2}-[0-9]{2}\Z')
RELEASED = re.compile(rb'^([0-9]+)\.([0-9]+)\.([0-9]+) \([^()]*\)\Z')
UNDERLINE = re.compile(rb'^-+$')
EOL = re.compile(rb'(\r\n|\n|\r)$')


class Refused(Exception):
    """Why a file is not dated, and no other file either."""


class Skipped(Exception):
    """Why a file has nothing to date: its package has no entry in this release."""


def split_eol(line):
    """(text, line ending) of a line kept with its ending; the ending is b'' at the end of file."""
    eol = EOL.search(line)
    return (line[:eol.start()], eol[0]) if eol else (line, b'')


def sections(lines):
    """Index of every section heading: a line of text with a line of `-` right under it."""
    found = []
    for index in range(len(lines) - 1):
        text = split_eol(lines[index])[0]
        under = split_eol(lines[index + 1])[0]
        if text.strip() and text[:1] not in b' \t*-' and UNDERLINE.match(under) \
                and len(under) >= len(text):
            found.append(index)
    return found


def date_forthcoming(content, version, date):
    """The content with its top section dated as `version (date)`, and what was done.

    What was done is 'dated', 'date updated' or 'unchanged'. Raises Skipped or Refused with
    the reason.
    """
    lines = content.splitlines(keepends=True)
    heads = sections(lines)
    if not heads:
        raise Refused('no `Forthcoming` section: the file has no section at all')
    top = heads[0]
    title = split_eol(lines[top])[0]
    numbered = re.compile(rb'^' + re.escape(version.encode()) + rb' \([^()]*\)$')
    for index in heads[1:]:
        if numbered.match(split_eol(lines[index])[0]):
            raise Refused(f'{version} has a section already, under the top one '
                          f'(line {index + 1})')
    shown = title.decode('utf-8', 'replace')
    if title != FORTHCOMING and not numbered.match(title):
        released = RELEASED.match(title)
        if released and tuple(map(int, released.groups())) < tuple(map(int, version.split('.'))):
            raise Skipped(f"no `Forthcoming` section: the top section is '{shown}'")
        raise Refused(f"the top section is '{shown}', neither `Forthcoming` nor a version "
                      f"before {version}")
    end = heads[1] if len(heads) > 1 else len(lines)
    if not any(line.strip() for line in lines[top + 2:end]):
        if title == FORTHCOMING:
            raise Skipped('the `Forthcoming` section has no entries')
        raise Refused(f'the `{shown}` section has no entries')
    new_title = f'{version} ({date})'.encode()
    done = 'dated' if title == FORTHCOMING else 'date updated'
    if title == new_title:
        return content, 'unchanged'
    lines[top] = new_title + split_eol(lines[top])[1]
    lines[top + 1] = b'-' * len(new_title) + split_eol(lines[top + 1])[1]
    return b''.join(lines), done


def no_changes(content, version, date):
    """The content of a package without a change, with a section `version (date)` on top.

    The top section is an older version (the new section goes above it) or an empty
    `Forthcoming` (it becomes the new section). The section has one entry, `* No changes.`.
    """
    lines = content.splitlines(keepends=True)
    top = sections(lines)[0]
    eol = split_eol(lines[top])[1] or b'\n'
    title = f'{version} ({date})'.encode()
    new = [title + eol, b'-' * len(title) + eol, b'* No changes.' + eol]
    if split_eol(lines[top])[0] == FORTHCOMING:
        heads = sections(lines)
        end = heads[1] if len(heads) > 1 else len(lines)
        if end < len(lines):
            new.append(eol)
        return b''.join(lines[:top] + new + lines[end:])
    return b''.join(lines[:top] + new + [eol] + lines[top:])


def valid_date(text):
    if not DATE.match(text):
        return False
    try:
        datetime.date(*map(int, text.split('-')))
    except ValueError:
        return False
    return True


def main(argv):
    if len(argv) < 4 or any(arg.startswith('-') for arg in argv[1:3]):
        print(__doc__, file=sys.stderr)
        return 2
    version, date, paths = argv[1], argv[2], argv[3:]
    if not VERSION.match(version):
        print(f"date_forthcoming: the version '{version}' is not X.Y.Z", file=sys.stderr)
        return 2
    if not valid_date(date):
        print(f"date_forthcoming: the date '{date}' is not a YYYY-MM-DD day", file=sys.stderr)
        return 2
    actions = os.environ.get('GITHUB_ACTIONS') == 'true'
    results = []
    skipped = []
    readings = {}
    refused = 0
    for path in paths:
        try:
            with open(path, 'rb') as file:
                content = file.read()
            readings[path] = content
            results.append((path, content) + date_forthcoming(content, version, date))
        except Skipped as skip:
            skipped.append((path, str(skip)))
        except (OSError, Refused) as error:
            refused += 1
            reason = error.strerror if isinstance(error, OSError) else str(error)
            print(f'date_forthcoming: {path}: {reason}', file=sys.stderr)
            if actions:
                print(f'::error file={path},title=CHANGELOG not dated::{path}: {reason}')
    if refused:
        print(f'date_forthcoming: {refused} of {len(paths)} files refused, none written; see '
              '"Release procedure" in docs/development.md', file=sys.stderr)
        return 1
    if not results:
        reason = (f'no file has anything to date as {version}: none has a `Forthcoming` section '
                  'with entries')
        print(f'date_forthcoming: {reason}; none written', file=sys.stderr)
        for path, why in skipped:
            print(f'date_forthcoming: {path}: {why}', file=sys.stderr)
        if actions:
            print(f'::error title=CHANGELOG not dated::{reason}')
        return 1
    for path, why in skipped:
        content = readings[path]
        results.append((path, content, no_changes(content, version, date), 'no changes'))
        if actions:
            print(f'::notice file={path},title=CHANGELOG no changes::{path}: {version} has no '
                  f'entry here, dated as `No changes`: {why}')
    for path, content, new_content, done in results:
        if new_content != content:
            try:
                with open(path, 'wb') as file:
                    file.write(new_content)
            except OSError as error:
                print(f'date_forthcoming: {path}: {error.strerror}', file=sys.stderr)
                return 1
        print(f'{path}: {done} as {version} ({date})' if done != 'unchanged'
              else f'{path}: unchanged, {version} ({date}) already')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))

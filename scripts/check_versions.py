#!/usr/bin/env python3
"""Check that the three packages and the release files agree on one version (#484).
    python3 check_versions.py [ROOT]        ROOT is the repository, the parent of scripts/
bloom reads the version of each package from its package.xml and the section at the top of its
CHANGELOG.rst, and every package of this repository shares the version of release-please. This
compares, with the version of src/fastdds_transport_viz/package.xml:
  - the package.xml of fastdds_transport_viz_cli and rqt_fastdds_transport_viz, and their setup.py;
  - the newest dated section of each of the three CHANGELOG.rst (a `Forthcoming` above it is
    entries for the next release and is skipped), which must be `X.Y.Z (YYYY-MM-DD)`;
  - .release-please-manifest.json, foxglove/package.json and foxglove/package-lock.json.
Every difference is printed with the file. Exit status: 0 if all agree, 1 if not, 2 for a file
that cannot be read or has no version.
"""
import json
import os
import re
import sys
PACKAGES = ('fastdds_transport_viz', 'fastdds_transport_viz_cli', 'rqt_fastdds_transport_viz')
SETUP_PY = ('fastdds_transport_viz_cli', 'rqt_fastdds_transport_viz')
SEMVER = r'(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)'
PACKAGE_XML = re.compile(r'<version>\s*(' + SEMVER + r')\s*</version>')
SETUP_VERSION = re.compile(r"^\s*version\s*=\s*'(" + SEMVER + r")'", re.M)
SECTION = re.compile(r'^(?P<title>\S[^\r\n]*)\r?\n(?P<under>-+)[ \t]*\r?$', re.M)
DATED = re.compile(r'^(' + SEMVER + r') \(([0-9]{4}-[0-9]{2}-[0-9]{2})\)$')


class Missing(Exception):
    """A file that cannot be read, or has no version."""


def read(root, path):
    try:
        with open(os.path.join(root, path), encoding='utf-8') as file:
            return file.read()
    except (OSError, UnicodeDecodeError) as error:
        raise Missing(f'{path}: {getattr(error, "strerror", None) or error}')


def first(pattern, text, path):
    found = pattern.search(text)
    if not found:
        raise Missing(f'{path}: no version found')
    return found.group(1)


def changelog_version(text, path):
    """The version of the newest section that is not `Forthcoming`; it has to be dated."""
    for found in SECTION.finditer(text):
        title = found.group('title').strip()
        if len(found.group('under')) < len(title):
            continue
        if title == 'Forthcoming':
            continue
        dated = DATED.match(title)
        if not dated:
            raise Missing(f"{path}: the newest section is '{title}', not `X.Y.Z (YYYY-MM-DD)`")
        return dated.group(1)
    raise Missing(f'{path}: no dated section')


def versions(root):
    """[(file, version)] of everything that carries the version; raises Missing."""
    found = []
    for package in PACKAGES:
        path = f'src/{package}/package.xml'
        found.append((path, first(PACKAGE_XML, read(root, path), path)))
    for package in SETUP_PY:
        path = f'src/{package}/setup.py'
        found.append((path, first(SETUP_VERSION, read(root, path), path)))
    for package in PACKAGES:
        path = f'src/{package}/CHANGELOG.rst'
        found.append((path, changelog_version(read(root, path), path)))
    path = '.release-please-manifest.json'
    try:
        found.append((path, json.loads(read(root, path))['.']))
        path = 'foxglove/package.json'
        found.append((path, json.loads(read(root, path))['version']))
        path = 'foxglove/package-lock.json'
        lock = json.loads(read(root, path))
        found.append((path, lock['version']))
        found.append((path + ' (packages[""])', lock['packages']['']['version']))
    except (ValueError, KeyError, TypeError):
        raise Missing(f'{path}: no version found')
    return found


def main(argv):
    if len(argv) > 2 or (len(argv) == 2 and argv[1].startswith('-')):
        print(__doc__, file=sys.stderr)
        return 2
    root = argv[1] if len(argv) == 2 else os.path.join(os.path.dirname(
        os.path.abspath(__file__)), '..')
    try:
        found = versions(root)
    except Missing as error:
        print(f'check_versions: {error}', file=sys.stderr)
        return 2
    wanted = found[0][1]
    wrong = [(path, version) for path, version in found if version != wanted]
    for path, version in wrong:
        print(f'check_versions: {path}: {version}, but {found[0][0]} has {wanted}',
              file=sys.stderr)
        if os.environ.get('GITHUB_ACTIONS') == 'true':
            print(f'::error file={path.split(" ")[0]},title=version mismatch::{path}: {version}, '
                  f'but {found[0][0]} has {wanted}')
    if wrong:
        return 1
    print(f'check_versions: {len(found)} files, all {wanted}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))

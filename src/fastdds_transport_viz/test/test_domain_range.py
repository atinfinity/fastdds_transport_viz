# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
No test uses a DDS domain above 101 (#554).

The RTPS ports of a domain are 7400 + 250 x domain (+ 10 and more). From domain 102 on they
are in Linux's ephemeral range (32768-60999), where another test's sockets can already hold
the multicast port, and a participant then never discovers anything, without an error. The
test sources are scanned for the places that pick a domain; a line that sets an invalid one
on purpose carries the comment "domain-range: ok".
"""
import pathlib
import re

MAX_DOMAIN = 101
TEST_DIR = pathlib.Path(__file__).resolve().parent

PATTERNS = (
    re.compile(r'\b(?:DiscoveryObserver|create_participant)\(\s*(\d+)'),
    re.compile(r'ROS_DOMAIN_ID\W{0,4}(\d+)'),
    re.compile(r'\bDOMAIN\s*=\s*[\'"]?(\d+)'),
)


def test_no_test_domain_above_101():
    bad = []
    for path in sorted(TEST_DIR.rglob('*')):
        if path == pathlib.Path(__file__).resolve():
            continue
        if path.suffix not in ('.cpp', '.py', '.xml', '.in'):
            continue
        for number, line in enumerate(path.read_text(errors='replace').splitlines(), 1):
            if 'domain-range: ok' in line:
                continue
            for pattern in PATTERNS:
                for match in pattern.finditer(line):
                    if int(match.group(1)) > MAX_DOMAIN:
                        bad.append(f'{path.relative_to(TEST_DIR)}:{number}: '
                                   f'domain {match.group(1)}')
    assert not bad, 'domains above 101 put the RTPS ports in the ephemeral range: ' + \
        ', '.join(bad)

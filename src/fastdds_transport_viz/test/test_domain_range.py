# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
No test uses a DDS domain above 101 (#554).

The RTPS ports of a domain are 7400 + 250 x domain (+ 10 and more). From domain 102 on they
are in Linux's ephemeral range (32768-60999), where another test's sockets can already hold
the multicast port, and a participant then never discovers anything, without an error. The
test sources are scanned for the places that pick a domain; a line that sets an invalid one
on purpose carries the comment "domain-range: ok".

Out of scope: a domain that reaches the call through a variable or constant (for example
``obs(kDomain)`` or ``'--domain', d``). Only literal numbers are checked, plus assignments to
names containing DOMAIN.
"""
import pathlib
import re

import pytest

MAX_DOMAIN = 101
TEST_DIR = pathlib.Path(__file__).resolve().parent

PATTERNS = (
    re.compile(r'\bDiscoveryObserver(?:\s+\w+)?\s*[({]\s*(\d+)'),
    re.compile(r'\bcreate_participant\(\s*(\d+)'),
    re.compile(r'ROS_DOMAIN_ID\W{0,8}(?:str\W{1,2})?(\d+)'),
    re.compile(r'\b\w*DOMAIN\w*\s*=\s*[\'"]?(\d+)'),
    re.compile(r'[\'"]--domain[\'"],\s*[\'"](\d+)'),
)


def _domains(line):
    return [int(m.group(1)) for pattern in PATTERNS for m in pattern.finditer(line)]


@pytest.mark.parametrize('line, expected', [
    ('DiscoveryObserver(204)', [204]),
    ('DiscoveryObserver obs(204);', [204]),
    ('DiscoveryObserver obs(204, o.options);', [204]),
    ('DiscoveryObserver obs{150};', [150]),
    ('auto p = create_participant(120);', [120]),
    ("env['ROS_DOMAIN_ID'] = '150'", [150]),
    ("{'ROS_DOMAIN_ID': str(150)}", [150]),
    ('DOMAIN = 200', [200]),
    ("TEST_DOMAIN = '77'", [77]),
    ("run(exe, '--domain', '150')", [150]),
    ('DiscoveryObserver obs(5); // :32650', [5]),
    ('EXPECT_EQ(port, 32650);', []),
    ('constexpr int kPort = 7400 + 250 * 101;', []),
    ('DiscoveryObserver obs(kDomain);', []),
    ("run(exe, '--domain', d)", []),
    ('int count = 233;', []),
    ('# unrelated 300 and 12345', []),
])
def test_patterns(line, expected):
    assert _domains(line) == expected


def test_rejected_domain_cases_are_matched():
    assert _domains("run(exe, '--domain', '233')  # domain-range: ok") == [233]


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
            for domain in _domains(line):
                if domain > MAX_DOMAIN:
                    bad.append(f'{path.relative_to(TEST_DIR)}:{number}: domain {domain}')
    assert not bad, 'domains above 101 put the RTPS ports in the ephemeral range: ' + \
        ', '.join(bad)

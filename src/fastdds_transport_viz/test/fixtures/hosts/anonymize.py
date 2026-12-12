#!/usr/bin/env python3
# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Anonymize a recorded ``/latest.json`` for use as a test fixture.

Usage: ``anonymize.py IN OUT --name NAME [--map MAP.json]``

What is replaced:

* every non-loopback, non-multicast, non-unspecified IPv4 address becomes an
  RFC 5737 documentation address, in order of first appearance. The mapping
  is read from and written to ``--map`` so that several files share one table.
  The map holds the real addresses: keep it outside the repository.
* non-empty ``host_name`` and ``process`` values, and the strings under
  ``stats.physical``, become fixed pseudonyms.
* ``/home/<user>`` becomes ``/home/user``.
* ``agent`` ({name, boot_id}) is synthesized from ``--name``, as
  ``transport_viz_web`` would add it.

What is kept: ``host_id``, GUIDs, timestamps and ports. ``host_id`` is a
16 bit fold of the addresses, so changing the addresses does not change it,
and changing it would break the GUIDs that embed it.
"""

import argparse
import hashlib
import ipaddress
import json
import re
import sys

POOL = ['192.0.2.10', '192.0.2.20', '198.51.100.1', '198.51.100.2',
        '198.51.100.3', '203.0.113.1', '203.0.113.2', '203.0.113.3']

_OCTET = r'(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)'
# Hex GUID text such as "01.46.81.00" is not an address: leading zeros and
# neighbouring hex digits or dots rule it out.
IPV4 = re.compile(
    r'(?<![0-9A-Za-z.])' + r'(?:' + _OCTET + r'\.){3}' + _OCTET +
    r'(?![0-9A-Za-z]|\.\d)')
HOME = re.compile(r'/home/[^/\s"\\]+')


def _keep(address):
    """Return True when the address is left as it is."""
    ip = ipaddress.IPv4Address(address)
    return ip.is_loopback or ip.is_multicast or ip.is_unspecified


def replace_addresses(text, mapping):
    """Return text with every private-looking IPv4 mapped; extend mapping."""
    def sub(match):
        address = match.group(0)
        if _keep(address):
            return address
        if address not in mapping:
            if len(mapping) >= len(POOL):
                raise SystemExit('address pool exhausted')
            mapping[address] = POOL[len(mapping)]
        return mapping[address]
    return IPV4.sub(sub, text)


def _pseudonyms(node, in_physical=False):
    if isinstance(node, dict):
        out = {}
        for key, value in node.items():
            if key == 'host_name' and isinstance(value, str) and value:
                value = 'host-a'
            elif key == 'process' and isinstance(value, str) and value:
                value = 'process-a'
            else:
                value = _pseudonyms(value, in_physical or key == 'physical')
            out[key] = value
        return out
    if isinstance(node, list):
        return [_pseudonyms(v, in_physical) for v in node]
    if in_physical and isinstance(node, str) and node:
        return 'nic0'
    return node


def anonymize(text, name, mapping):
    """Return the anonymized document text for one recording."""
    text = replace_addresses(text, mapping)
    text = HOME.sub('/home/user', text)
    doc = _pseudonyms(json.loads(text))
    digest = hashlib.sha256(('boot:' + name).encode()).hexdigest()
    doc['agent'] = {'name': name, 'boot_id': digest[:32]}
    return json.dumps(doc, indent=2, sort_keys=True, ensure_ascii=False) + '\n'


def main(argv=None):
    """Run the command line."""
    parser = argparse.ArgumentParser(description=__doc__.strip().split('\n')[0])
    parser.add_argument('input')
    parser.add_argument('output')
    parser.add_argument('--name', required=True, help='agent name to write')
    parser.add_argument('--map', help='JSON address table shared by files')
    args = parser.parse_args(argv)
    mapping = {}
    if args.map:
        try:
            with open(args.map, encoding='utf-8') as f:
                mapping = json.load(f)
        except FileNotFoundError:
            pass
    with open(args.input, encoding='utf-8') as f:
        text = f.read()
    result = anonymize(text, args.name, mapping)
    with open(args.output, 'w', encoding='utf-8') as f:
        f.write(result)
    if args.map:
        with open(args.map, 'w', encoding='utf-8') as f:
            json.dump(mapping, f, indent=2)
    return 0


if __name__ == '__main__':
    sys.exit(main())

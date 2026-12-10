#!/usr/bin/env python3
"""Fail early when another Docker network holds a subnet that compose.yaml fixes.

compose.yaml pins the project bridges (172.28.0.0/16 and fd00:fd00:7a1e::/64 for the default
network, 172.29.0.0/16 and 172.30.0.0/16 for the multicast ones) because the easy mode static
addresses and the tests rely on them. Docker numbers the networks of other projects from its
default address pools, which include 172.17-31.x, so a leftover network of another project can
hold one of these subnets; `docker compose up` then fails with "Pool overlaps with other one on
this address space", which the scripts used to retry three times before giving up.

    python3 scripts/check_compose_subnets.py

The project name comes from COMPOSE_PROJECT_NAME or the directory, like docker compose itself;
the networks of that project are not reported (they are reused). Exit status: 0 no overlap,
1 an overlap (each one printed with the network's container count), 2 docker failed.
"""
import ipaddress
import json
import subprocess
import sys

PROFILES = ('multicast', 'scale')  # every network of compose.yaml, the profile ones included


def compose_subnets(config):
    """The project name and the fixed subnets of `docker compose config --format json`."""
    subnets = []
    for net in (config.get('networks') or {}).values():
        for entry in ((net or {}).get('ipam') or {}).get('config') or []:
            if entry.get('subnet'):
                subnets.append(ipaddress.ip_network(entry['subnet'], strict=False))
    return config.get('name', ''), subnets


def find_overlaps(subnets, networks, project):
    """(network name, its subnet, container count) for each overlap; networks are inspect dicts."""
    found = []
    for net in networks:
        if (net.get('Labels') or {}).get('com.docker.compose.project') == project:
            continue
        for entry in (net.get('IPAM') or {}).get('Config') or []:
            if not entry.get('Subnet'):
                continue
            theirs = ipaddress.ip_network(entry['Subnet'], strict=False)
            if any(ours.version == theirs.version and ours.overlaps(theirs) for ours in subnets):
                found.append((net.get('Name', '?'), str(theirs), len(net.get('Containers') or {})))
    return found


def run(cmd):
    return subprocess.run(cmd, check=True, capture_output=True, text=True).stdout


def main():
    try:
        profiles = [arg for p in PROFILES for arg in ('--profile', p)]
        project, subnets = compose_subnets(
            json.loads(run(['docker', 'compose', *profiles, 'config', '--format', 'json'])))
        ids = run(['docker', 'network', 'ls', '-q']).split()
        networks = json.loads(run(['docker', 'network', 'inspect', *ids])) if ids else []
    except (OSError, subprocess.CalledProcessError, ValueError) as e:
        print(f'check_compose_subnets: docker failed: {e}', file=sys.stderr)
        return 2
    overlaps = find_overlaps(subnets, networks, project)
    for name, subnet, containers in overlaps:
        print(f'ERROR: Docker network {name} ({subnet}, {containers} containers) overlaps a '
              'subnet fixed in compose.yaml', file=sys.stderr)
    if overlaps:
        print('Remove it if it is unused (docker network rm <name>); to keep Docker from '
              'numbering new networks there, set default-address-pools in '
              '/etc/docker/daemon.json (see docs/development.md, Multi-container scenarios).', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

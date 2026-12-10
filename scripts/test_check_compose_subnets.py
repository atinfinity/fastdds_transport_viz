#!/usr/bin/env python3
"""Tests of check_compose_subnets.py; no Docker.
    python3 scripts/test_check_compose_subnets.py
"""
import ipaddress
import os
import sys
import unittest
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check_compose_subnets as c  # noqa: E402

CONFIG = {
    'name': 'ftv-v2',
    'networks': {
        'default': {'ipam': {'config': [{'subnet': '172.28.0.0/16'},
                                        {'subnet': 'fd00:fd00:7a1e::/64'}]}},
        'mcast_b': {'ipam': {'config': [{'subnet': '172.29.0.0/16'}]}},
        'plain': {},
    },
}


def network(name, *subnets, project=None, containers=0):
    return {
        'Name': name,
        'Labels': {'com.docker.compose.project': project} if project else {},
        'IPAM': {'Config': [{'Subnet': s} for s in subnets]},
        'Containers': {str(i): {} for i in range(containers)},
    }


class Test(unittest.TestCase):
    def setUp(self):
        self.project, self.subnets = c.compose_subnets(CONFIG)

    def test_compose_subnets(self):
        self.assertEqual(self.project, 'ftv-v2')
        self.assertEqual(self.subnets, [ipaddress.ip_network('172.28.0.0/16'),
                                        ipaddress.ip_network('fd00:fd00:7a1e::/64'),
                                        ipaddress.ip_network('172.29.0.0/16')])

    def test_compose_without_networks(self):
        self.assertEqual(c.compose_subnets({'name': 'x'}), ('x', []))

    def test_overlap_reported_with_containers(self):
        found = c.find_overlaps(self.subnets, [network('glim_default', '172.29.0.0/16',
                                                       containers=2)], self.project)
        self.assertEqual(found, [('glim_default', '172.29.0.0/16', 2)])

    def test_partial_overlap(self):
        found = c.find_overlaps(self.subnets, [network('wide', '172.16.0.0/12')], self.project)
        self.assertEqual(found, [('wide', '172.16.0.0/12', 0)])

    def test_own_project_and_disjoint_networks_ignored(self):
        nets = [network('ftv-v2_default', '172.28.0.0/16', project='ftv-v2'),
                network('bridge', '172.17.0.0/16'),
                network('pool', '10.200.0.0/24'),
                network('host'),
                network('v6', 'fd00:1::/64')]
        self.assertEqual(c.find_overlaps(self.subnets, nets, self.project), [])

    def test_other_project_same_name_prefix(self):
        found = c.find_overlaps(self.subnets, [network('ftv_default', '172.28.0.0/16',
                                                       project='ftv')], self.project)
        self.assertEqual([f[0] for f in found], ['ftv_default'])

    def test_ipv6_overlap(self):
        found = c.find_overlaps(self.subnets, [network('v6', 'fd00:fd00:7a1e::/48')],
                                self.project)
        self.assertEqual([f[0] for f in found], ['v6'])


if __name__ == '__main__':
    unittest.main()

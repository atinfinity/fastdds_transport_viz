# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0

from setuptools import find_packages
from setuptools import setup

package_name = 'fastdds_transport_viz_cli'

setup(
    name=package_name,
    version='2.12.0',  # x-release-please-version
    packages=find_packages(exclude=['test']),
    data_files=[
        ('share/ament_index/resource_index/packages', ['resource/' + package_name]),
        ('share/' + package_name, ['package.xml']),
    ],
    install_requires=['ros2cli'],
    zip_safe=True,
    author='atinfinity',
    author_email='dandelion1124@gmail.com',
    maintainer='atinfinity',
    maintainer_email='dandelion1124@gmail.com',
    description='ros2 transport: which Fast DDS transport each ROS 2 topic uses.',
    license='Apache-2.0',
    tests_require=['pytest'],
    # setuptools on Python 3.14 drops tests_require; colcon looks here instead.
    extras_require={'test': ['pytest']},
    entry_points={
        'ros2cli.command': [
            'transport = fastdds_transport_viz_cli.command.transport:TransportCommand',
        ],
        'ros2cli.extension_point': [
            'fastdds_transport_viz_cli.verb = fastdds_transport_viz_cli.verb:VerbExtension',
        ],
        'fastdds_transport_viz_cli.verb': [
            'list = fastdds_transport_viz_cli.verb.list:ListVerb',
            'codes = fastdds_transport_viz_cli.verb.codes:CodesVerb',
            'diff = fastdds_transport_viz_cli.verb.diff:DiffVerb',
            'whatif = fastdds_transport_viz_cli.verb.whatif:WhatIfVerb',
            'doctor = fastdds_transport_viz_cli.verb.doctor:DoctorVerb',
            'check = fastdds_transport_viz_cli.verb.check:CheckVerb',
            'advise = fastdds_transport_viz_cli.verb.advise:AdviseVerb',
            'bag = fastdds_transport_viz_cli.verb.bag:BagVerb',
            'unbag = fastdds_transport_viz_cli.verb.unbag:UnbagVerb',
            'graph = fastdds_transport_viz_cli.verb.graph:GraphVerb',
            'mcp = fastdds_transport_viz_cli.verb.mcp:McpVerb',
        ],
    },
)

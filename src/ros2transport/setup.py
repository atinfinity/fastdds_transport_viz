# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0

from setuptools import find_packages
from setuptools import setup

package_name = 'ros2transport'

setup(
    name=package_name,
    version='2.2.0',  # x-release-please-version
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
            'transport = ros2transport.command.transport:TransportCommand',
        ],
        'ros2cli.extension_point': [
            'ros2transport.verb = ros2transport.verb:VerbExtension',
        ],
        'ros2transport.verb': [
            'list = ros2transport.verb.list:ListVerb',
            'codes = ros2transport.verb.codes:CodesVerb',
            'diff = ros2transport.verb.diff:DiffVerb',
            'whatif = ros2transport.verb.whatif:WhatIfVerb',
            'doctor = ros2transport.verb.doctor:DoctorVerb',
            'check = ros2transport.verb.check:CheckVerb',
            'advise = ros2transport.verb.advise:AdviseVerb',
            'bag = ros2transport.verb.bag:BagVerb',
            'unbag = ros2transport.verb.unbag:UnbagVerb',
            'graph = ros2transport.verb.graph:GraphVerb',
            'mcp = ros2transport.verb.mcp:McpVerb',
        ],
    },
)

# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0

from setuptools import find_packages
from setuptools import setup

package_name = 'rqt_fastdds_transport_viz'

setup(
    name=package_name,
    version='2.12.0',  # x-release-please-version
    packages=find_packages(exclude=['test']),
    data_files=[
        ('share/ament_index/resource_index/packages', ['resource/' + package_name]),
        ('share/' + package_name, ['package.xml', 'plugin.xml']),
    ],
    install_requires=['setuptools'],
    zip_safe=True,
    author='atinfinity',
    author_email='dandelion1124@gmail.com',
    maintainer='atinfinity',
    maintainer_email='dandelion1124@gmail.com',
    description='rqt plugin: which Fast DDS transport each ROS 2 writer -> reader pair uses.',
    license='Apache-2.0',
    tests_require=['pytest'],
    # setuptools on Python 3.14 drops tests_require; colcon looks here instead.
    extras_require={'test': ['pytest']},
    entry_points={
        'console_scripts': [
            'rqt_fastdds_transport_viz = rqt_fastdds_transport_viz.main:main',
        ],
    },
)

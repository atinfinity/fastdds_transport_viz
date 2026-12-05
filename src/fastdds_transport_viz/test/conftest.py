# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
FTV_PYTEST_SHARD=K/N keeps every Nth collected test, starting at the Kth (K from 0).

CMakeLists.txt runs test_cli_args.py as N CTest tests that way, side by side (#265). A test is
in the shard of its place in the file, so one added later is in a shard without being named
anywhere, and the N shards together run each test once.
"""
import os


def pytest_collection_modifyitems(config, items):
    shard = os.environ.get('FTV_PYTEST_SHARD')
    if not shard:
        return
    k, n = (int(part) for part in shard.split('/'))
    if not 0 <= k < n:
        raise ValueError(f'FTV_PYTEST_SHARD={shard}: expected K/N with 0 <= K < N')
    config.hook.pytest_deselected(items=[item for i, item in enumerate(items) if i % n != k])
    items[:] = items[k::n]

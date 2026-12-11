# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Assertions on the transports of a running system, for unittest, pytest and launch_testing.

The judgement is made by ``transport_viz check`` and ``transport_viz doctor``; this module
writes the policy, runs the binary and turns its answer into an ``AssertionError`` (the system
is not as expected) or a ``TransportToolError`` (the tool could not tell). It depends on the
standard library and ``fastdds_transport_viz_cli.api`` only.
"""
import contextlib
import json
import os
import re
import shutil
import subprocess
import tempfile
import time
import types

from fastdds_transport_viz_cli.api import BINARY_NAME
from fastdds_transport_viz_cli.api import check_argv
from fastdds_transport_viz_cli.api import doctor_argv
from fastdds_transport_viz_cli.api import find_binary
from fastdds_transport_viz_cli.api import rmw_error

OBSERVE_EXTRA_SECONDS = 15      # on top of the discovery timeout
_RETRY_INTERVAL = 1.0
_RETRY_KINDS = ('no-match', 'min-pairs')    # the system may still be starting
_TAIL = 2000


class TransportToolError(RuntimeError):
    """The tool could not give an answer (not a failed assertion)."""


class CheckResult:
    """The result of ``transport_viz check --json``."""

    def __init__(self, document):
        self.document = document
        self.ok = bool(document.get('ok'))
        self.violations = list(document.get('violations', []))
        self.pairs = document.get('pairs')
        self.rules_total = document.get('rules_total')
        # True, False, or None when the binary cannot tell (no ros_discovery_info)
        self.discovery_complete = document.get('discovery_complete')

    def __repr__(self):
        return (f'CheckResult(ok={self.ok}, violations={len(self.violations)}, '
                f'pairs={self.pairs})')


def _tail(text):
    return (text or '')[-_TAIL:].strip()


@contextlib.contextmanager
def _environ(env):
    """Let ``env`` act on the lookups of the RMW and the binary, which read os.environ."""
    saved = dict(os.environ)
    os.environ.update(env or {})
    try:
        yield
    finally:
        os.environ.clear()
        os.environ.update(saved)


def _run(argv, accepted, observe_seconds, env, binary=None):
    """Run the binary with ``argv``; return (code, stdout) when the code is accepted."""
    with _environ(env):
        message = rmw_error()
        binary = binary or find_binary()
    if message is not None:
        raise TransportToolError(message)
    if binary is None:
        raise TransportToolError(f"'{BINARY_NAME}' not found: build and source the package")
    logs = tempfile.mkdtemp(prefix='ftv_testing_')
    command = [binary, *argv]
    seconds = observe_seconds + OBSERVE_EXTRA_SECONDS
    try:
        try:
            done = subprocess.run(
                command, stdin=subprocess.DEVNULL, capture_output=True, text=True,
                errors='replace', timeout=seconds,
                env={**os.environ, **(env or {}), 'ROS_LOG_DIR': logs})
        except subprocess.TimeoutExpired:
            raise TransportToolError(f"{' '.join(command)} did not finish within {seconds:g} s")
        except OSError as e:
            raise TransportToolError(f'cannot run {binary}: {e}')
    finally:
        shutil.rmtree(logs, ignore_errors=True)
    if done.returncode not in accepted:
        raise TransportToolError(
            f"{' '.join(command)} exited with {done.returncode}: {_tail(done.stderr)}")
    return done.returncode, done.stdout


def _observe_seconds(timeout, stats):
    if timeout is not None:
        return timeout
    return 30 if stats else 6


def _args(domain, timeout, stats, show_all, document, **extra):
    return types.SimpleNamespace(
        domain=domain, timeout=timeout, stats=stats, all=show_all, document=document, json=True,
        **extra)


def _load(text, command):
    try:
        document = json.loads(text)
    except ValueError as e:
        raise TransportToolError(f'{command} printed no JSON document: {e}')
    if not isinstance(document, dict):
        raise TransportToolError(f'{command} printed a JSON value that is not an object')
    return document


def _describe(violation, rules=()):
    where = violation.get('topic') or ''
    number = violation.get('rule')
    if not where and isinstance(number, int) and 0 < number <= len(rules):
        # no-match and min-pairs name no pair: say what the rule selects, as the binary does
        rule = rules[number - 1]
        where = ' '.join(f'{key} {rule[key]}' for key in ('topic', 'node') if rule.get(key))
    if violation.get('writer_node') is not None or violation.get('reader_node') is not None:
        where += f" {violation.get('writer_node') or '?'} -> {violation.get('reader_node') or '?'}"
    where = where.strip()
    head = f"rule {violation.get('rule')}"
    if where:
        head += f' ({where})'
    return (f"{head}: {violation.get('kind')} expected {violation.get('expected')}, "
            f"got {violation.get('actual')}")


def _retry(result):
    if result.discovery_complete is False:
        return True
    return bool(result.violations) and all(
        v.get('kind') in _RETRY_KINDS for v in result.violations)


def _rules(policy):
    """Return the rules of a policy (a dict or a policy file), or [] when they cannot be read."""
    try:
        if not isinstance(policy, dict):
            with open(policy) as f:
                policy = json.load(f)
        rules = policy.get('rules', [])
    except (OSError, ValueError, AttributeError, TypeError):
        return []
    return [r for r in rules if isinstance(r, dict)] if isinstance(rules, list) else []


def _policy_file(policy, directory):
    """Return the path of the policy file: a given path as it is, a dict written as JSON."""
    if isinstance(policy, (str, os.PathLike)):
        return os.fspath(policy)
    if not isinstance(policy, dict):
        raise TypeError('policy must be a dict or the path of a policy file')
    path = os.path.join(directory, 'policy.json')
    with open(path, 'w') as f:
        json.dump({'expect_version': 1, **policy}, f)
    return path


def check(policy, *, domain=None, timeout=None, stats=False, show_all=False, document=None,
          wait=20.0, binary=None, env=None):
    """
    Check ``policy`` with ``transport_viz check`` and return a CheckResult.

    A violation is not raised here. Unless ``document`` (a saved ``--json`` file) is given,
    the check is run again, one second after each run, until ``wait`` seconds have passed while
    the system looks to be starting: discovery is not complete (``discovery_complete`` is false),
    or the only violations are no-match and min-pairs.
    """
    directory = tempfile.mkdtemp(prefix='ftv_testing_policy_')
    try:
        argv = check_argv(_args(
            domain, timeout, stats, show_all, document,
            expect=[_policy_file(policy, directory)]))
        seconds = _observe_seconds(timeout, stats)
        deadline = time.monotonic() + (0 if document is not None else wait)
        while True:
            _, out = _run(argv, (0, 1), seconds, env, binary)
            result = CheckResult(_load(out, f'{BINARY_NAME} check'))
            if result.ok or document is not None or not _retry(result):
                return result
            if time.monotonic() + _RETRY_INTERVAL > deadline:
                return result
            time.sleep(_RETRY_INTERVAL)
    finally:
        shutil.rmtree(directory, ignore_errors=True)


def assert_policy(policy, **run):
    """Assert every rule of ``policy`` (a dict or a policy file path) holds; see check()."""
    result = check(policy, **run)
    if not result.ok:
        lines = [_describe(v, _rules(policy)) for v in result.violations]
        if result.discovery_complete is False:
            lines.append('discovery was not complete')
        raise AssertionError(
            f'{len(result.violations)} violation(s) of the transport policy\n' + '\n'.join(lines))
    return result


def assert_transport(topic, transport, *, node=None, min_pairs=None, **run):
    """Assert that every pair of the topic (an exact name) uses ``transport`` (str or list)."""
    if isinstance(transport, str):
        transport = [transport]
    rule = {'topic': f'^{re.escape(topic)}$', 'transport': list(transport)}
    if node is not None:
        rule['node'] = node
    if min_pairs is not None:
        rule['min_pairs'] = min_pairs
    return assert_policy({'rules': [rule]}, **run)


def assert_no_problems(*, allow_warnings=False, ignore_codes=(), domain=None, timeout=None,
                       stats=False, show_all=False, document=None, wait=20.0, binary=None,
                       env=None):
    """
    Assert that ``transport_viz doctor`` finds no error (and no warning unless allowed).

    The codes of ``ignore_codes`` are left out of the judgement. The answer is not repeated
    while the system starts: ``wait`` is accepted for symmetry with check() and unused.
    """
    del wait
    argv = doctor_argv(_args(domain, timeout, stats, show_all, document))
    code, out = _run(argv, (0, 1, 2), _observe_seconds(timeout, stats), env, binary)
    ignored = set(ignore_codes)
    if ignored:
        document_ = _load(out, f'{BINARY_NAME} doctor')
        severities = [p.get('severity') for p in document_.get('problems', [])
                      if p.get('code') not in ignored]
        code = 2 if 'error' in severities else 1 if 'warning' in severities else 0
        problems = [p for p in document_.get('problems', [])
                    if p.get('code') not in ignored and p.get('severity') in ('error', 'warning')]
    else:
        problems = None
    if code == 0 or (code == 1 and allow_warnings):
        return code
    if problems is None:
        document_ = _load(out, f'{BINARY_NAME} doctor')
        problems = [p for p in document_.get('problems', [])
                    if p.get('severity') in ('error', 'warning')]
    lines = [f"{p.get('severity')} {p.get('code')}: {p.get('description')}" for p in problems]
    raise AssertionError(
        f"transport_viz doctor found {'an error' if code == 2 else 'a warning'}\n"
        + '\n'.join(lines))

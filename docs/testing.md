# Asserting transports in tests

`fastdds_transport_viz_cli.testing` lets a unittest, pytest or `launch_testing` test assert
which Fast DDS transport the pairs of a running system use, in the same way as
[`ros2 transport check`](cli.md#check-a-policy-of-expected-transports). It runs
`transport_viz check --json` (or `doctor --json`) and turns the answer into an exception; the
verdict is made by the binary, not by Python, so a test and a CI job that runs `check` agree.
It depends on the standard library and the package's `api` module only: no pytest plugin, no new
dependency in `package.xml`.

```python
from fastdds_transport_viz_cli.testing import assert_no_problems
from fastdds_transport_viz_cli.testing import assert_transport

assert_transport('/chatter', 'SHM')
assert_no_problems(allow_warnings=True)
```

A complete launch test, which starts a talker and a listener, is
`src/fastdds_transport_viz_cli/test/test_testing_live.py`.

## Functions {#functions}

| Function | Asserts |
|---|---|
| `assert_transport(topic, transport, *, node=None, min_pairs=None, **run)` | every pair of the topic (an exact name) uses `transport`, a string or a list of allowed ones; `node` is a regex of the node, `min_pairs` a lower bound of the pairs |
| `assert_policy(policy, **run)` | every rule of `policy` holds: a dict like `{"rules": [...]}` (`expect_version` is added) or the path of a policy file, as for `--expect` |
| `check(policy, **run)` | nothing: returns the `CheckResult` (`ok`, `violations`, `pairs`, `rules_total`, `discovery_complete`, `document`) |
| `assert_no_problems(*, allow_warnings=False, ignore_codes=(), **run)` | `doctor` finds no error, and no warning unless `allow_warnings`; `ignore_codes` leaves codes out |

The functions that assert return the result when they hold. `CheckResult.discovery_complete` is `True`, `False`, or `None` when the binary cannot tell (a system without `ros_discovery_info`, such as plain DDS topics with `show_all`); only `False` is treated as incomplete. The `run` options are:

| Option | Meaning |
|---|---|
| `domain`, `timeout`, `stats`, `show_all` | the options of `ros2 transport check` (`show_all` is `--all`) |
| `document` | a saved `--json` file to check instead of observing; it is never run again, and with `domain`, `timeout` or `stats` the binary refuses it (exit status 3, so `TransportToolError`) |
| `wait` | seconds to run again while the system is starting (default 20) |
| `binary`, `env` | the `transport_viz` to run (default: `TRANSPORT_VIZ_BINARY`, the package, `PATH`) and environment variables for it; `RMW_IMPLEMENTATION` and `TRANSPORT_VIZ_BINARY` in `env` count for the RMW check and the lookup too |

## Failures {#failures}

A test that fails and a tool that cannot answer are told apart:

| What happened | Exit status of the binary | Raised |
|---|---|---|
| every rule holds, or `doctor` finds nothing (or info only) | 0 | nothing |
| a violation; `doctor` finds a warning (1) or an error (2) | 1 (`check`, `doctor` warning), 2 (`doctor` error) | `AssertionError` |
| usage or policy error, no binary, another RMW, a timeout, output that is not JSON | 3, or none | `testing.TransportToolError` (a `RuntimeError`) |

The message of an `AssertionError` starts with the number of violations and has one line per
violation, with the rule, the topic, the nodes, what was expected and what was found. The message
of a `TransportToolError` has the command line, the exit status and the end of its standard
error.

## Waiting for the system {#waiting-for-the-system}

Right after a launch the nodes are not all discovered. Unless `document` is given, a check that
fails only with `no-match` or `min-pairs` violations, or whose discovery is not complete, is run
again, one second after each run, until `wait` seconds have passed. A run is a whole observation (6 s by default, 30 s with `stats`), so the last one can end after `wait`. Any other violation, such as a `transport` that is
not the expected one, fails at once, so a negative result is not delayed; use `wait=0` to run
once.

## RMW {#rmw}

The tool observes Fast DDS: with `RMW_IMPLEMENTATION` set to another RMW than `rmw_fastrtps_cpp`
or `rmw_fastrtps_dynamic_cpp`, the functions raise `TransportToolError` instead of running.
Set it in the environment of the test, as `test_testing_live.py` does for its nodes.

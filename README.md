# fastdds_transport_viz

English | [日本語](README.ja.md)

[![CI](https://github.com/atinfinity/fastdds_transport_viz/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/atinfinity/fastdds_transport_viz/actions/workflows/ci.yml)
[![Coverage](https://coveralls.io/repos/github/atinfinity/fastdds_transport_viz/badge.svg?branch=main)](https://coveralls.io/github/atinfinity/fastdds_transport_viz?branch=main)

Documentation site: <https://atinfinity.github.io/fastdds_transport_viz/>

Shows **which Fast DDS transport each ROS 2 topic is communicated over** — UDPv4,
UDPv6, TCP, shared memory (SHM) or zero-copy data-sharing — **and why**.

A topic that ends up on UDP when it could have used shared memory or data-sharing still works, but large messages cost more. Measured on one host (Jazzy, Fast DDS 2.14.7), UDPv4 against SHM is about 1.3x at 1 MiB (median latency 1.34 ms against 1.02 ms, CPU per message 2114 µs against 1669 µs) and small at 1 KiB (288 µs against 270 µs). The larger gap is to data-sharing, which needs a bounded message type (one with an upper limit on its size), so not `sensor_msgs/PointCloud2` or `Image`: at 4 MiB, 5.04 ms against 1.96 ms and 7152 µs against 2131 µs. The tool is for people who run ROS 2 nodes on Fast DDS on Linux and want to see, or assert in CI, that their topics use the transport they expect ([benchmark results](docs/verification-log.md#transport-benchmark-results)).

![The graph of the web viewer: five nodes on one host, arrows coloured by transport (data-sharing, SHM, UDPv4), and why /talker to /listener is on SHM](docs/images/web-viewer-graph.jpg)

The [web viewer](docs/web-viewer.md): an arrow per pair of nodes and transport, and what is right or wrong with the
selected one (above: the detailed view, with the details pane on the right).

The same pairs in the tools you may already have open:

| [rqt panel](docs/rqt.md) | [Foxglove panel](docs/foxglove.md) |
|---|---|
| ![The rqt panel: a table of topics and node pairs with their transports, and the Doctor tab listing the reason codes with the fix for the selected one](docs/images/rqt-panel.png) | ![The Transport Viz panel in the Foxglove desktop app, live: three pairs with their transports as coloured pills (DATA_SHARING orange, UDPv4 blue, SHM green)](docs/images/foxglove-panel-live.png) |
| Next to the other rqt panels, with the Doctor tab. | Live (`foxglove_bridge` or `transport_viz_web`) or from a bag, next to the other Foxglove panels. |

- *Is this topic really on shared memory?* The transport of every writer → reader pair.
- *Why not?* [Reason codes](docs/glossary.md) for every verdict.
- *What do I change?* The remedy of each code, and the configuration that applies it.

A talker and a listener on one machine, the listener left on UDP by `FASTDDS_BUILTIN_TRANSPORTS` (①).
`ros2 transport list /chatter --watch` names the cause (②) and the fix (③); when the listener is restarted without
that variable (in another terminal), the table updates by itself and the pair is on SHM (④):

![A terminal running ros2 transport list /chatter --watch: the listener on UDPv4 gets a warning with its cause and fix, then after the listener is restarted the same table shows SHM and ok](docs/images/readme-before-after-notes.en.gif)

```
$ ros2 run demo_nodes_cpp talker &> /dev/null &
$ FASTDDS_BUILTIN_TRANSPORTS=UDPv4 ros2 run demo_nodes_cpp listener &> /dev/null &
$ ros2 transport list /chatter
TOPIC     PUBS  SUBS  TRANSPORT  VERDICT
/chatter  1     1     UDPv4 x1   warning
  ! /talker@local -> /listener@local: same host, but the reader has no shared
    memory transport (reader-no-shm-locator)
    fix: Enable SHM on the reader's participant: unset
      FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA …
…
$ pkill listener
$ ros2 run demo_nodes_cpp listener &> /dev/null &
$ ros2 transport list /chatter
TOPIC     PUBS  SUBS  TRANSPORT  VERDICT
/chatter  1     1     SHM x1     ok: shared memory
…
```

A run on Jazzy without other nodes, shortened: `…` is what was left out. `-v` shows the details,
[`doctor`](docs/cli.md#doctor-a-report-by-code) a report by problem. Terms, one line each:
[glossary](docs/glossary.md). [More output](docs/cli.md#what-it-prints).

## Quick start

With Docker, in a container with two demo nodes of its own (one line at a time):

```
docker run --rm -it ghcr.io/atinfinity/fastdds_transport_viz:jazzy bash
ros2 run demo_nodes_cpp talker &> /dev/null & ros2 run demo_nodes_cpp listener &> /dev/null &
ros2 transport list -v --explain /chatter
```

The pair is `SHM`, with the reason codes explained below the table. For your own nodes, on the
Linux host they run on and with the tag of their distribution (`:humble`, `:jazzy`, `:lyrical`):

```
docker run --rm --net host --ipc host ghcr.io/atinfinity/fastdds_transport_viz:jazzy \
    ros2 transport list -v
```

Pass on with `-e` what the nodes set ([details](docs/getting-started.md#docker-prebuilt-image-ghcr)).
The image is the [newest release](https://github.com/atinfinity/fastdds_transport_viz/releases); what was merged after it,
listed under Forthcoming in the [CHANGELOG](src/fastdds_transport_viz/CHANGELOG.rst), needs a
[native build](docs/getting-started.md#native-recommended) or the
[development image](docs/getting-started.md#docker-development-image).

## Features

- **[Prediction](docs/how-it-works.md#decision-rules)** per pair from discovery data alone; the observed nodes need no change.
- **[Measurement](docs/statistics.md)** with `--stats`: the transport that carried packets, latency, rate, loss.
- **[Remedies](docs/cli.md#advise-configuration-to-apply)**: `--explain`, `--advise`, a `doctor` report, `advise` for the configuration itself, [`whatif`](docs/cli.md#whatif-predict-a-setting) to predict a setting.
- **[For CI](docs/cli.md#check-a-policy-of-expected-transports)**: `check` against a policy, `diff` of two runs, `--json` with a schema, `--csv`.
- **[Live](docs/web-viewer.md)**: `--watch` in the terminal, a web viewer with recordings, Prometheus `/metrics`, an [rqt panel](docs/rqt.md), a [Foxglove extension](docs/foxglove.md).
- **[For assistants](docs/mcp.md)**: `ros2 transport mcp`, a Model Context Protocol server.
- **[Multiple hosts](docs/multiple-hosts.md)**: the documents of several hosts merged into one, in the web viewer or as JSON.
- **The environment**: [shared memory](docs/how-it-works.md#shared-memory-of-the-environment), [kernel counters](docs/how-it-works.md#kernel-counters-of-the-host), [discovery load](docs/how-it-works.md#discovery-load).

| ROS 2 distro | Fast DDS | Notes |
|---|---|---|
| Humble | 2.6 | Prediction only — the binary has no statistics module |
| Jazzy | 2.14 | Prediction + `--stats` measurement |
| Lyrical | 3.6 | Prediction + `--stats` measurement |
| Rolling | 3.x (head) | Tracks Fast DDS main; best-effort in CI, not a required check |

## Is it for me?

Yes, to see which transport your topics use and why, to change it, and to check it in CI. No, for
another RMW, another operating system or a load test. `rmw_fastrtps_cpp` is the default RMW of
Humble, Jazzy, Lyrical and Rolling, so the tool applies unless `RMW_IMPLEMENTATION` selects another
([`get_default_rmw_implementation`](https://github.com/ros2/rmw/blob/rolling/rmw_implementation_cmake/cmake/get_default_rmw_implementation.cmake), checked on 2026-12-17). What other tools are for:
[which to use when](docs/comparison.md#which-to-use-when).

### Limitations

- **Fast DDS RMWs only**: `rmw_fastrtps_cpp`, and `rmw_fastrtps_dynamic_cpp` up to Lyrical.
- **Linux only.** Docker Desktop cannot observe nodes on the host.
- **Run it where the nodes run**: same domain, environment variables, XML profile, network and IPC namespace.
- **rclcpp intra-process communication is not seen**: with `use_intra_process_comms(true)` the pair is listed as `intra-process` like Fast DDS's own same-process delivery, and `--stats` shows no delivery for it. [Details](docs/limitations.md).
- **Not a load test**: the observation is short. [All limitations](docs/limitations.md).

## Documentation

Documentation site: <https://atinfinity.github.io/fastdds_transport_viz/>

| Page | What is in it |
|---|---|
| [Getting started](https://atinfinity.github.io/fastdds_transport_viz/getting-started/) | build (native or Docker), first run, first checks |
| [Troubleshooting by symptom](https://atinfinity.github.io/fastdds_transport_viz/troubleshooting/) | from what the tool prints, the reason codes, to the section that deals with them |
| [Common pitfalls](https://atinfinity.github.io/fastdds_transport_viz/pitfalls/) | eight common problems: how to reproduce, recognize and fix them |
| [Command line](https://atinfinity.github.io/fastdds_transport_viz/cli/) | synopsis, output, the options of `list`, exit statuses |
| [How it works](https://atinfinity.github.io/fastdds_transport_viz/how-it-works/) | decision rules and reason codes |
| [Asserting transports in tests](https://atinfinity.github.io/fastdds_transport_viz/testing/) | `assert_transport` and `check` for unittest, pytest and `launch_testing` |
| [Web viewer](https://atinfinity.github.io/fastdds_transport_viz/web-viewer/) | graph, table, live mode, recordings |
| [All pages](https://atinfinity.github.io/fastdds_transport_viz/#all-pages) | data-sharing, measuring, comparison with other tools, development |
| [Contributing](CONTRIBUTING.md), [Security](SECURITY.md) | how to contribute, how to report a vulnerability |

How the prediction fares on real stacks: Nav2 and MoveIt 2 in one container each, 0 % of the pairs
unintended UDP ([Stack results](docs/verification-log.md#stack-results-v1)). Predicted against measured:
159 of 159 verifiable participant pairs agree on Jazzy, 1314 pairs could not be checked (mostly intra-process pairs, which put nothing on a transport to measure)
([Prediction accuracy](docs/prediction-accuracy.md)).

## Roadmap

What is open, by theme. The [issue tracker](https://github.com/atinfinity/fastdds_transport_viz/issues)
is the source of truth; the full list is in the [Roadmap](https://atinfinity.github.io/fastdds_transport_viz/roadmap/).

- Distribution: a bloom release into rosdistro ([#50](https://github.com/atinfinity/fastdds_transport_viz/issues/50)); the index entry is in review ([ros/rosdistro#56210](https://github.com/ros/rosdistro/pull/56210)), then the release repository ([#594](https://github.com/atinfinity/fastdds_transport_viz/issues/594)) and the first release ([#595](https://github.com/atinfinity/fastdds_transport_viz/issues/595)).
- Upstream: reports to Fast DDS and eProsima ([#157](https://github.com/atinfinity/fastdds_transport_viz/issues/157), [#198](https://github.com/atinfinity/fastdds_transport_viz/issues/198), [#100](https://github.com/atinfinity/fastdds_transport_viz/issues/100)).
- Rolling: `rmw_fastrtps` no longer reads `FASTRTPS_DEFAULT_PROFILES_FILE` ([#329](https://github.com/atinfinity/fastdds_transport_viz/issues/329)).
- DDS Security (SROS2): not tested between two physical hosts ([#651](https://github.com/atinfinity/fastdds_transport_viz/issues/651)).

## Quality declaration

[REP 2004](https://www.ros.org/reps/rep-2004.html) Quality Level 3, Linux only: [`fastdds_transport_viz`](src/fastdds_transport_viz/QUALITY_DECLARATION.md), [`fastdds_transport_viz_cli`](src/fastdds_transport_viz_cli/QUALITY_DECLARATION.md), [`rqt_fastdds_transport_viz`](src/rqt_fastdds_transport_viz/QUALITY_DECLARATION.md).

## License

Apache-2.0

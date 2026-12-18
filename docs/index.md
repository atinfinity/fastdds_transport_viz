# fastdds_transport_viz

Shows **which Fast DDS transport each ROS 2 topic is communicated over** — UDPv4,
UDPv6, TCP, shared memory (SHM) or zero-copy data-sharing — **and why**.

A topic that ends up on UDP when it could have used shared memory or data-sharing still works, but large messages cost more. Measured on one host (Jazzy, Fast DDS 2.14.7), UDPv4 against SHM is about 1.3x at 1 MiB (median latency 1.33 ms against 1.03 ms, CPU per message 2099 µs against 1671 µs) and small at 1 KiB (289 µs against 272 µs). The larger gap is to data-sharing, which needs a bounded message type (one with an upper limit on its size), so not `sensor_msgs/PointCloud2` or `Image`: at 4 MiB, 5.04 ms against 1.95 ms and 7123 µs against 2112 µs. The tool is for people who run ROS 2 nodes on Fast DDS on Linux and want to see, or assert in CI, that their topics use the transport they expect ([benchmark results](verification-log.md#transport-benchmark-results)).

![The graph of the web viewer: five nodes on one host, arrows coloured by transport (data-sharing, SHM, UDPv4), and why /talker to /listener is on SHM](images/web-viewer-graph.jpg)

The [web viewer](web-viewer.md): an arrow per pair of nodes and transport, and what is right or wrong with the
selected one (above: the detailed view, with the details pane on the right). The [glossary](glossary.md) has the terms, one line each.

The same pairs in the tools you may already have open:

| [rqt panel](rqt.md) | [Foxglove panel](foxglove.md) |
|---|---|
| ![The rqt panel: a table of topics and node pairs with their transports, and the Doctor tab listing the reason codes with the fix for the selected one](images/rqt-panel.png) | ![The Transport Viz panel in the Foxglove desktop app, live: three pairs with their transports as coloured pills (DATA_SHARING orange, UDPv4 blue, SHM green)](images/foxglove-panel-live.png) |
| Next to the other rqt panels, with the Doctor tab. | Live (`foxglove_bridge` or `transport_viz_web`) or from a bag, next to the other Foxglove panels. |

## What do you want to do?

- **Try it.** [Getting started](getting-started.md): the
  [prebuilt image](getting-started.md#docker-prebuilt-image-ghcr) or a build, two demo nodes,
  the first table.
- **My topic is not on SHM.** [Which case it is](pitfalls.md), from the symptom to the fix;
  `--advise` and [`advise`](cli.md#advise-configuration-to-apply) say what
  to change, and [`whatif`](cli.md#whatif-predict-a-setting) predicts what a setting would. For zero-copy: [data-sharing](data-sharing.md).
- **Use it in CI.** [`check`](cli.md#check-a-policy-of-expected-transports) asserts a
  policy of expected transports, [`diff`](cli.md#diff-compare-two-documents) compares two
  runs; both have [exit statuses](cli.md#exit-statuses). In a test, use the helpers of
  [asserting transports in tests](testing.md).
- **Look at it in the browser.** [Web viewer](web-viewer.md): graph, table, problems, live mode
  and recordings.
- **Look at it next to other tools.** [rqt panel](rqt.md) in rqt, [Foxglove extension](foxglove.md)
  in Foxglove, live or from a bag.
- **Look at one topic.** `ros2 transport list /chatter` (exact names; [more](cli.md#topic-names)).
- **Know how it decides.** [How it works](how-it-works.md): the decision rules and the reason
  codes; [measuring](statistics.md) instead of predicting.
- **Find out whether it is for me.** Yes, for nodes on Fast DDS on Linux: `rmw_fastrtps_cpp` is
  the default RMW of Humble, Jazzy, Lyrical and Rolling, so this holds unless `RMW_IMPLEMENTATION`
  selects another ([`get_default_rmw_implementation`](https://github.com/ros2/rmw/blob/rolling/rmw_implementation_cmake/cmake/get_default_rmw_implementation.cmake),
  checked on 2026-12-17). No, for another RMW,
  another operating system ([limitations](limitations.md)) or a load test. What other
  tools are for: [which to use when](comparison.md#which-to-use-when).
- **Nodes on several machines.** [Multiple hosts](multiple-hosts.md): one agent per host, the
  documents merged by [`transport_viz_hosts`](cli.md#transport_viz_hosts-the-documents-of-several-hosts-as-one), the merged view.

## All pages

- [Getting started](getting-started.md) — build (native or Docker), first run, `--stats`, watch mode, web viewer, first checks
- [Command line](cli.md) — synopsis, output, the options of `list`, exit statuses
- [Troubleshooting by symptom](troubleshooting.md) — from what the tool prints, the reason codes, to the section that deals with them
- [Common pitfalls](pitfalls.md) — eight common problems: how to reproduce, recognize and fix them
- [Compared with other tools](comparison.md) — Fast DDS Monitor, `ros2 doctor`, `rqt_graph`, `ros2 topic hz` / `bw`, and which to use when
- [How it works](how-it-works.md) — decision rules, reason codes, hosts and addresses, where to run it, watch mode
- [Measured transports (`--stats`)](statistics.md) — statistics topics, enabling them, the 10-instance pitfall
- [Asserting transports in tests](testing.md) — `fastdds_transport_viz_cli.testing`: assert a transport or a policy from unittest, pytest or `launch_testing`
- [Prediction accuracy](prediction-accuracy.md) — how often the prediction matched the measurement: 159 of 159 verifiable participant pairs on Jazzy, and the limits of that number
- [Data-sharing (zero-copy)](data-sharing.md) — why ROS 2 topics show `SHM` by default and how to enable data-sharing
- [Multiple hosts](multiple-hosts.md) — the nodes of several machines in one view: an agent per host, `transport_viz_hosts`, the merged view
- [Web viewer](web-viewer.md) — graph view and a topic-grouped table of `--json` output in the browser, live mode (`transport_viz_web`) and its history, recording and replay (`--record`), Prometheus `/metrics`, JSON schema
- [rqt panel](rqt.md) — the pairs, their transports and their problems next to the other panels of rqt
- [Foxglove extension](foxglove.md) — the pair table of the documents on `/transport_viz/document`, live or from a bag, in a Foxglove panel
- [MCP server](mcp.md) — `ros2 transport mcp`: the pairs, the problems and their remedies for an assistant
- [Glossary](glossary.md) — nine terms, one line each
- [Limitations](limitations.md) — what the tool does not cover, what it was verified on
- [Architecture](architecture.md) — components, the flow of one run, data model, Fast DDS 2.14/3.x layer, extension points
- [Development environment and scenarios](development.md) — Docker environment, packages, verification nodes, multi-container scenarios
- [Tests and continuous integration](tests-and-ci.md) — tests, continuous integration, quality declaration
- [Scale verification and benchmarks](verification.md) — scale harness, overhead measurement, transport benchmark
- [Release procedure](release.md) — how a release is made
- [Roadmap](roadmap.md) — what is done and what is open
- [Changelog](changelog.md) — the CHANGELOG.rst of each package and the Releases page
- [Verification log](verification-log.md) — dated scale results and verification runs

## Project

Source and issues: [github.com/atinfinity/fastdds_transport_viz](https://github.com/atinfinity/fastdds_transport_viz),
Apache-2.0. Quality declarations (REP 2004, Level 3):
[`fastdds_transport_viz`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz/QUALITY_DECLARATION.md),
[`fastdds_transport_viz_cli`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz_cli/QUALITY_DECLARATION.md),
[`rqt_fastdds_transport_viz`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/rqt_fastdds_transport_viz/QUALITY_DECLARATION.md). Vulnerabilities:
[SECURITY.md](https://github.com/atinfinity/fastdds_transport_viz/blob/main/SECURITY.md).

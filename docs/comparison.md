# Compared with other tools

These tools answer different questions and work well side by side. Checked on 2026-11-30
against ros2cli 0.32 (Jazzy) and 0.40 (Lyrical), and rqt_graph 1.5.6 (Jazzy) and 1.8.5
(Lyrical). Fast DDS Monitor 4.2.0 (the open-source Community edition, in the
`eprosima/vulcanexus:jazzy-desktop` image with Fast DDS 3.6.2; the Pro edition was not looked
at) and ros2_tracing (tracetools 8.2.6 in Jazzy, Fast DDS 2.14.7) were run on 2026-12-19
against the `demo_nodes_cpp` talker and listener, with the default transports (SHM) and with
`FASTDDS_BUILTIN_TRANSPORTS=UDPv4` ([verification log](verification-log.md#verification-results)).
Their "Does not" cells come from these runs; the rest of their rows is from the documentation.

| Tool | Answers | Does not |
|---|---|---|
| [Fast DDS Monitor](https://dds-monitor.docs.eprosima.com/en/latest/) | charts of Fast DDS statistics (latency, throughput and others) over time; hosts, users, processes, participants, endpoints and topics, with the locators each participant announces (Info panel) and each endpoint announces (database dump); network latency per locator; incompatible QoS, missed deadlines, lost samples; alerts. Packets and bytes per locator (`RTPS_SENT`) are among its statistics, but stayed empty in our run and are not offered in its chart dialog | name the transport of a writer → reader pair or say why it was chosen. The locators are the ones announced, not the ones used: with the default transports the participants and the `rt/chatter` writer and reader each list both SHM and UDPv4, so the transport of a pair can be read from them only when one kind is listed (for example UDPv4 only); predict it without statistics |
| `ros2 doctor` | platform, packages, network interfaces, RMW; QoS compatibility of every publisher / subscriber pair | locators, transports, shared memory, the traffic of existing pairs (`ros2 doctor hello` checks connectivity between hosts with messages of its own) |
| `rqt_graph` | which nodes are connected by which topics; QoS in the tooltip of an edge; topics with incompatible QoS or types, in red | how a connection is carried, its rate, latency or loss |
| `ros2 topic hz` / `bw` | rate and bandwidth received by a subscription the command creates | anything about the existing pairs: they are left as they are (measured on Jazzy), and the new pair may use another transport |
| [ros2_tracing](https://github.com/ros2/ros2_tracing) | callback durations, time between callbacks, message age and size, from LTTng tracepoints in rclcpp / rcl / rmw, including rclcpp intra-process communication | anything below the rmw layer: locators, or which transport carried a message (the `rmw_publisher_init`, `rmw_subscription_init`, `rmw_publish` and `rmw_take` events carry handles, GIDs, message pointers and timestamps, the same on SHM and UDPv4, and there is no Fast DDS tracepoint provider); its documentation says a trace session must be started before the nodes to record their init events (not tried) |
| `ros2 transport` (this tool) | the transport of each pair with reason codes and remedies; measured values with `--stats` | see [below](#limits-of-this-tool) |

## Which to use when

- Which nodes talk to each other: `rqt_graph`.
- Whether the installation and the network are sane and the QoS match: `ros2 doctor` (QoS also in
  `rqt_graph`).
- The rate of one topic, quickly: `ros2 topic hz`.
- Whether a pair uses SHM, UDP, TCP or data-sharing, why, and what to change:
  `ros2 transport list -v --advise`, `ros2 transport doctor` and `ros2 transport advise`; in
  CI, `ros2 transport check`.
- Where time goes in callbacks and between nodes: ros2_tracing (start the trace before the nodes).
- Charts over hours and alerts: Fast DDS Monitor.

## Limits of this tool

It runs on Linux and observes Fast DDS only, takes a snapshot (or one per interval with
`--watch`), and its transports are predictions from a model until `--stats` measures them. It
is not a benchmark. See [Limitations](limitations.md).

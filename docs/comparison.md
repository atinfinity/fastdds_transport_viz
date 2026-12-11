# Compared with other tools

These tools answer different questions and work well side by side. Checked on 2026-11-30
against Fast DDS Monitor 4.2.0 (the open-source Community edition, its documentation and
source; not run, and the Pro edition was not looked at), ros2cli 0.32 (Jazzy)
and 0.40 (Lyrical), and rqt_graph 1.5.6 (Jazzy) and 1.8.5 (Lyrical). On 2026-12-11 it was
checked against ros2_tracing (its README and design document, and tracetools 8.2.6 in Jazzy; not run).

| Tool | Answers | Does not |
|---|---|---|
| [Fast DDS Monitor](https://dds-monitor.docs.eprosima.com/en/latest/) | charts of Fast DDS statistics (latency, throughput and others) over time; hosts, processes, endpoints and their locators; packets and bytes per locator; incompatible QoS, missed deadlines, lost samples; alerts | name the transport of a writer → reader pair or say why it was chosen (it can be worked out from the locators); predict it without statistics |
| `ros2 doctor` | platform, packages, network interfaces, RMW; QoS compatibility of every publisher / subscriber pair | locators, transports, shared memory, the traffic of existing pairs (`ros2 doctor hello` checks connectivity between hosts with messages of its own) |
| `rqt_graph` | which nodes are connected by which topics; QoS in the tooltip of an edge; topics with incompatible QoS or types, in red | how a connection is carried, its rate, latency or loss |
| `ros2 topic hz` / `bw` | rate and bandwidth received by a subscription the command creates | anything about the existing pairs: they are left as they are (measured on Jazzy), and the new pair may use another transport |
| [ros2_tracing](https://github.com/ros2/ros2_tracing) | callback durations, time between callbacks, message age and size, from LTTng tracepoints in rclcpp / rcl / rmw, including rclcpp intra-process communication | anything inside Fast DDS: locators, which transport carried a message; needs a trace session started before the nodes |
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

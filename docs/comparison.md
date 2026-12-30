# Compared with other tools

These tools answer different questions and work well side by side. Checked on 2026-11-30
against ros2cli 0.32 (Jazzy) and 0.40 (Lyrical), and rqt_graph 1.5.6 (Jazzy) and 1.8.5
(Lyrical). Fast DDS Monitor 4.2.0 (the open-source Community edition, in the
`eprosima/vulcanexus:jazzy-desktop` image with Fast DDS 3.6.2; the Pro edition was not looked
at) and ros2_tracing (tracetools 8.2.6 in Jazzy, Fast DDS 2.14.7) were run on 2026-12-19
against the `demo_nodes_cpp` talker and listener, with the default transports (SHM) and with
`FASTDDS_BUILTIN_TRANSPORTS=UDPv4` ([verification log](verification-log.md#verification-results)).
Their "Does not" cells come from these runs; the rest of their rows is from the documentation, except
why the Monitor's `RTPS_SENT` counts are empty, which comes from its source and a later run (below).

| Tool | Answers | Does not |
|---|---|---|
| [Fast DDS Monitor](https://dds-monitor.docs.eprosima.com/en/latest/) | charts of Fast DDS statistics (latency, throughput and others) over time; hosts, users, processes, participants, endpoints and topics, with the locators each participant announces (Info panel) and each endpoint announces (database dump); network latency per locator; incompatible QoS, missed deadlines, lost samples; alerts. Packets and bytes per locator (`RTPS_SENT`) are among its statistics, but its statistics backend 2.5.0 drops every such sample ([#638](https://github.com/atinfinity/fastdds_transport_viz/issues/638)), and the release build leaves them out of its chart dialog | name the transport of a writer → reader pair or say why it was chosen. The locators are the ones announced, not the ones used: with the default transports the participants and the `rt/chatter` writer and reader each list both SHM and UDPv4, so the transport of a pair can be read from them only when one kind is listed (for example UDPv4 only); predict it without statistics |
| `ros2 doctor` | platform, packages, network interfaces, RMW; QoS compatibility of every publisher / subscriber pair | locators, transports, shared memory, the traffic of existing pairs (`ros2 doctor hello` checks connectivity between hosts with messages of its own) |
| `rqt_graph` | which nodes are connected by which topics; QoS in the tooltip of an edge; topics with incompatible QoS or types, in red | how a connection is carried, its rate, latency or loss |
| `ros2 topic hz` / `bw` | rate and bandwidth received by a subscription the command creates | anything about the existing pairs: they are left as they are (measured on Jazzy), and the new pair may use another transport |
| [ros2_tracing](https://github.com/ros2/ros2_tracing) | callback durations, time between callbacks, message age and size, from LTTng tracepoints in rclcpp / rcl / rmw, including rclcpp intra-process communication | anything below the rmw layer: locators, or which transport carried a message (the `rmw_publisher_init`, `rmw_subscription_init`, `rmw_publish` and `rmw_take` events carry handles, GIDs, message pointers and timestamps, the same on SHM and UDPv4, and there is no Fast DDS tracepoint provider); its documentation says a trace session must be started before the nodes to record their init events (not tried) |
| `ros2 transport` (this tool) | the transport of each pair with reason codes and remedies; measured values with `--stats` | see [below](#limits-of-this-tool) |

## What the other tools showed

These are from the runs of 2026-12-19 behind the Fast DDS Monitor and ros2_tracing rows, with the
`demo_nodes_cpp` talker and listener ([verification log](verification-log.md#verification-results)).
The event counts depend on how long each run went on.

### Fast DDS Monitor 4.2.0

The Domain View shows the talker's writer and the listener's reader of `rt/chatter`. The Info panel
of the writer has its QoS, but no locator and no transport.

![Fast DDS Monitor Domain View: the rt/chatter writer (green) and reader (yellow) under one host, user and two processes; the writer's Info panel lists alias, guid and QoS with data_sharing OFF, and no locator](images/comparison-monitor-domain-view.png)

The Info panel of a participant lists the locators it announces. With the default transports there
are both SHM and UDPv4 locators, so they do not say which one carries `/chatter`.

![Fast DDS Monitor Info panel of a participant: locators SHM:[_]:26663, SHM:[_]:7001 and three UDPv4:[127.0.0.1] locators](images/comparison-monitor-locators-notes.en.png)

The "Data kind" list of the dialog for a new real-time chart has these kinds, none of them RTPS
packets or bytes per locator.

![Fast DDS Monitor "Display new statistics data" dialog with the data kinds FASTDDS_LATENCY, PUBLICATION_THROUGHPUT, SUBSCRIPTION_THROUGHPUT, RESENT_DATA, HEARTBEAT_COUNT, ACKNACK_COUNT, NACKFRAG_COUNT, GAP_COUNT, DATA_COUNT, PDP_PACKETS and EDP_PACKETS](images/comparison-monitor-data-kinds.png)

The Monitor's source (`get_data_kinds()` in 4.2.0) shows the RTPS packets and bytes kinds only in
Debug builds, as "under development". They would be empty anyway. Fast DDS reports these counts per
participant, with the participant's GUID. The statistics backend 2.5.0 looks that GUID up as a
DataWriter and finds the placeholder writer it creates for the participant's discovery traffic,
which has the same GUID; it stores these counts only for participants, so it drops the sample. A
run of the backend alone showed this, and the counts filled once the lookup asked for a participant.
This is reported upstream as [eProsima/Fast-DDS-statistics-backend#328](https://github.com/eProsima/Fast-DDS-statistics-backend/issues/328)
([#638](https://github.com/atinfinity/fastdds_transport_viz/issues/638)).

### ros2_tracing

The only tracepoint provider besides LTTng's own is `ros2`. The `rmw_*` events are the same kinds on
SHM and UDPv4 and carry handles, GIDs, message pointers and timestamps, no locator or transport
(the context fields and most GID bytes are cut below).

```text
$ lttng list -u            # while the talker and the listener run; providers of the listed events:
lttng_ust_lib  lttng_ust_statedump  lttng_ust_tracef  lttng_ust_tracelog  ros2

$ babeltrace2 <trace> | ...   # rmw events, 8 s each
                          default         FASTDDS_BUILTIN_TRANSPORTS=UDPv4
ros2:rmw_publisher_init         7               7
ros2:rmw_subscription_init      5               5
ros2:rmw_publish               57              96
ros2:rmw_take                  45              82

ros2:rmw_publisher_init: { rmw_publisher_handle = 0x62CEDE718570, gid = [ [0] = 1, [1] = 15, ... ] }
ros2:rmw_subscription_init: { rmw_subscription_handle = 0x62CEDE7460E0, gid = [ [0] = 1, [1] = 15, ... ] }
ros2:rmw_publish: { rmw_publisher_handle = 0x62CEDE718570, message = 0x7FFDF1567650, timestamp = 1797607030620988645 }
ros2:rmw_take: { rmw_subscription_handle = 0x62CEDE7460E0, message = 0x766F7AE37C80, source_timestamp = 0, taken = 0 }
```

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

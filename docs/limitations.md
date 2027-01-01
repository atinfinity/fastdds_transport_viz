# Limitations

The first three, and that it is not a benchmark, decide whether the tool is for you; the rest is
what to know when reading its output.

- **Fast DDS RMWs only.** `rmw_fastrtps_cpp` and `rmw_fastrtps_dynamic_cpp` are supported
  (the launch test suite passes on both, see CI; the dynamic one exists up to Lyrical only, as
  Rolling removed it in [ros2/rmw_fastrtps#923](https://github.com/ros2/rmw_fastrtps/pull/923)); nodes on CycloneDDS or Connext are not
  covered, and Fast DDS participants that are not ROS nodes appear only with `--all`
  (Discovery Servers, which have no endpoints, only in the `participants` section of
  `--json`, the `-v` footer and the web viewer).
  The tool refuses to start on another RMW (exit 1, or 3 from `doctor`, `check` and
  `advise`, naming it); commands that only read saved documents run on any
  that is installed.
  Nodes on an RMW that does not use DDS, such as `rmw_zenoh_cpp`, never appear: they are
  not in DDS discovery, and the tool cannot detect or warn about them. A missing row
  therefore does not mean a missing node; check `RMW_IMPLEMENTATION` in the shell that
  started the node.
- **Linux only.** macOS has no `/dev/shm`, and Docker Desktop cannot observe nodes on the
  host.
- **Run it where the nodes run.** Same domain, same environment variables and XML profile,
  same network and IPC namespace. `ROS_AUTOMATIC_DISCOVERY_RANGE=OFF` hides everything.
- **Type hashes need ROS 2 Jazzy or later.** A writer and a reader whose type *names*
  differ are shown as `NONE` with `type-name-mismatch`, except on Fast DDS 3.x (Lyrical and
  later) when both announce an XTypes `TypeInformation` that agrees: Fast DDS then matches
  them regardless of the names, and the pair carries `type-names-differ-same-type`
  ([#213](https://github.com/atinfinity/fastdds_transport_viz/issues/213)). Two versions
  of the same message definition are told apart by the ROS 2 type hash (REP-2011), which
  only the rmw of Jazzy and later announces: on Humble such a pair looks healthy, and the
  subscription still receives nothing. Fast DDS's own, older type description cannot stand
  in for it — measured on 2026-09-21, no Humble endpoint announces a `TypeIdentifier`, a
  `TypeObject` or a `TypeInformation` either, because `rmw_fastrtps` registers no type in
  the `TypeObjectFactory` those are filled from (Fast DDS 2.14, and so Jazzy, announces
  them just as little; see [verification log](verification-log.md)). On Humble, rebuild and reinstall every node
  against the same version of the message package, and, if a machine with Jazzy or later is
  available, run the same graph there, where the tool does report the mismatch.
- **A prediction is a model.** The verdicts encode Fast DDS's selection rules; some
  situations stay `likely` (marked `?`) until `--stats` confirms them. Measuring requires
  `FASTDDS_STATISTICS` on the observed nodes *before they start*, and the shipped profile
  when a node talks to more than 10 locators.
- **`whatif` predicts four settings.** The others are refused, as a document does not say what
  they would change, and it decides only the pairs a document has
  ([How it works](how-it-works.md#what-if-predicting-a-setting)).
- **Statistics are per participant** (one per ROS node), so several topics between the
  same two nodes share one measurement.
- **Not a benchmark.** `LATENCY` is Fast DDS's own `HISTORY_LATENCY` statistic
  (write-to-notification between the two histories), sampled during a short observation; it
  does not replace a load test or an end-to-end measurement, and across hosts it includes
  the clock offset. `HZ` counts the samples that reached each reader
  ([#143](https://github.com/atinfinity/fastdds_transport_viz/issues/143)); there is no
  writer-side publish rate: `PUBLICATION_THROUGHPUT` looked like one but is not
  ([#137](https://github.com/atinfinity/fastdds_transport_viz/issues/137)).
  What observing itself costs is measured in
  [What observing costs](statistics.md#what-observing-costs).
- **DDS Security (SROS2) needs credentials for the tool**: an enclave of its own in the keystore of
  the nodes. It then sees only the participants that authenticate with the same CA, so secured and
  plain nodes are not seen in one run. How to run it, and what else differs:
  [Hosts under DDS Security](how-it-works.md#hosts-under-dds-security).
- **Footprint.** The tool adds two participants of its own to the domain, three on Humble
  (`fastdds_transport_viz_names`, a participant without SHM that reads the node names); all
  are filtered from the output.
- **Split shared memory.** Nodes with the same host id in different IPC namespaces
  (`network_mode: host` without `ipc: host`) still select SHM or data-sharing between each
  other and lose every message. The pair is `NONE` with `shm-ipc-namespace-split` when the
  tool can tell: the two announce the same SHM port number (`shm-port-collision`, the usual
  case with one node per container), or the tool shares the IPC namespace of one of them
  (their SHM ports or data-sharing segments are only half there). Otherwise the pair stays
  `SHM` or `DATA_SHARING` and only `shm-not-visible` in the shared-memory line hints at it
  ([#101](https://github.com/atinfinity/fastdds_transport_viz/issues/101), [#110](https://github.com/atinfinity/fastdds_transport_viz/issues/110)).
  The other way round, a Fast DDS race can give two nodes of one IPC namespace the same SHM
  port number. Seen from that namespace the tool keeps such a pair `SHM` when its `/proc`
  shows the nodes' processes: it matches the lock holders to the pid in the GUID prefix.
  From another IPC namespace, from another PID namespace (nodes started with `--ipc=host`
  but not `--pid=host`, or the tool in a container of its own) or when it cannot read the
  nodes' file descriptors (another user, without root), it cannot tell the two cases apart,
  and the pair is `NONE` with `shm-port-collision` ([#616](https://github.com/atinfinity/fastdds_transport_viz/issues/616)). The pid in the GUID
  prefix is local to the node's PID namespace: when a container running the same launch as
  the tool's namespace is split off with its own IPC and PID namespaces, and its twin in the
  tool's namespace is not discovered (another domain, or discovery not complete), the twin's
  locks can pass for the remote node's, and a split pair can read `SHM`.
- **Crash at exit on Fast DDS 3.x before 3.6.3.** The tool can end with SIGSEGV after its output is
  complete: a thread of Fast DDS's type lookup service still runs while its endpoints are
  deleted. Seen once in 3600 runs under load on Lyrical (3.6.2). Fast DDS 3.6.3 stops the thread first,
  and Lyrical and Rolling ship it: update with `apt`. No crash in 3591 runs on 3.6.3
  ([#215](https://github.com/atinfinity/fastdds_transport_viz/issues/215)).
- **Hang at start when `/dev/shm` fills up.** When `/dev/shm` is full, Fast DDS can leave an
  empty SHM port file behind, and every later participant that takes that port waits for it
  forever, the tool's and any node's alike. Docker's default 64 MB filled up with 12 copies of
  the tool starting at once: 13 of 600 runs hung, and none with `--shm-size=1g`. Give containers a
  larger `--shm-size` (`shm_size` in Compose). A run of the tool that starts warns with
  `shm-nearly-full` when `/dev/shm` is close to full, but a stuck start prints nothing. Delete
  the empty `fastdds_port*` file to free the port. A fix is proposed upstream in
  [eProsima/Fast-DDS#6575](https://github.com/eProsima/Fast-DDS/pull/6575)
  ([#459](https://github.com/atinfinity/fastdds_transport_viz/issues/459)).
- **Native-buffer companions.** On Lyrical and later `rmw_fastrtps_cpp` sends the samples
  of types with an unbounded `uint8[]` field over a companion topic `<topic>/_buf_cpu`. The
  tool adds the companion's counters to the parent pair (`buffer-companion-folded`) and shows
  the companion topic only with `--all`; a companion it cannot link to its parent stays
  visible with `buffer-companion-unmatched`, and its parent pair then shows no traffic of its
  own ([#119](https://github.com/atinfinity/fastdds_transport_viz/issues/119)).
- **rclcpp intra-process communication is not seen.** With
  `NodeOptions::use_intra_process_comms(true)` rclcpp hands the message from the publisher to
  the subscription without DDS, and nothing in the discovery data marks it, so the tool
  cannot detect it or tell it from Fast DDS's own same-process delivery. The pair is listed
  as `intra-process` (`ok: inside one process`), and `--stats` shows no delivery for it, with
  the feature on and off alike. Measured on Jazzy only
  ([How it works](how-it-works.md#rclcpp-intra-process-communication)).
- **A recording as a bag.** `ros2 transport bag` writes the documents as text, and a tool that
  plots numbers does not plot them; `--numeric` adds a few numbers of each document that it does
  plot, the pairs per transport and what was measured in sum, and no number of a single pair
  ([#316](https://github.com/atinfinity/fastdds_transport_viz/issues/316)). A recording of a version before `observed_at_ns`
  ([#319](https://github.com/atinfinity/fastdds_transport_viz/issues/319)) has only the whole second of its
  `observed_at`: what came first within a second, the data or the transport, is not told. The
  published Docker image has no rosbag2 ([#259](https://github.com/atinfinity/fastdds_transport_viz/issues/259)).
- **The documents as a topic.** `--watch --publish` sends every document whole, each
  `--interval`: about 5.7 MB a message at 2400 pairs (the size of that document; a message of
  that size was not tried), with no `--changes-only` and no numbers
  to plot, which are of `ros2 transport bag`. A recorder stamps a message when it receives it,
  not with its `observed_at_ns`. The topic and its readers are left out of the documents by
  the topic's name, so a `transport_viz` without `--publish` shows them, and the recorder is
  still a participant that is observed ([#318](https://github.com/atinfinity/fastdds_transport_viz/issues/318)).

## Verified on

Jazzy (Fast DDS 2.14) and Lyrical / Rolling (Fast DDS 3.x), x86_64 and
arm64, with Discovery Server, `LARGE_DATA` (TCP), `UDPv6`, `LOCALHOST` discovery range,
large SHM samples, zero-copy data-sharing, and two physical hosts (x86_64 ↔ Jetson Orin
NX over Wi-Fi, prediction and measurement in both directions).
More in [Verification log](verification-log.md).

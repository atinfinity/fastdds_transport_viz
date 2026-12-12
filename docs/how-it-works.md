# How it works

The tool builds against Fast DDS 2.6 (ROS 2 Humble), 2.14 (Jazzy) and 3.x (Lyrical,
Rolling); the API differences live in `include/fastdds_transport_viz/fastdds_compat.hpp`.
The decision rules below are the same for all of them; where Fast DDS itself decides
differently by version (rule 0, [Fast DDS 2.6](#fast-dds-26-ros-2-humble)), the text says so.

`ros2 topic info -v` cannot tell you the transport: the rmw layer exposes no locator
information. `transport_viz` therefore creates its own Fast DDS `DomainParticipant` and
listens to endpoint discovery, which carries every remote writer's/reader's **announced
locators** (`UDPv4`, `SHM`, ...) and QoS. It then applies the rules Fast DDS uses to match
each writer → reader pair and select its transport.

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    NODES["ROS 2 nodes<br/>writers and readers"]
    EP["endpoint discovery<br/>announced locators and QoS"]
    TOOL["transport_viz<br/>its own DomainParticipant"]
    RULES["decision rules<br/>match each writer → reader pair<br/>and select its transport"]
    OUT["table / --json"]
    STAT["statistics topics<br/>(--stats)"]
    NODES --> EP
    EP --> TOOL
    TOOL --> RULES
    RULES --> OUT
    STAT -.->|"measured: confirmed / replaced / unchanged"| RULES
```

## Decision rules

The order of the rules is also in the `--json` document, as `decision_rules`: the questions and, of
every answer, the codes that tell it. The web viewer draws the
[decision path](web-viewer.md#decision-path) of a pair from it
([#257](https://github.com/atinfinity/fastdds_transport_viz/issues/257)). Its `measured` table is
the order in which the [statistics](statistics.md) judge a pair, ending in `confirmed`, `replaced`
or `unchanged` for the predicted transport
([#309](https://github.com/atinfinity/fastdds_transport_viz/issues/309)).

<!-- keep in sync with the text below -->
```mermaid
flowchart TD
    R0{"0. one type?<br/>TypeInformation if both announce it,<br/>otherwise the type name"}
    N0["NONE<br/>type-information-mismatch<br/>type-name-mismatch"]
    R1{"1. QoS match?"}
    N1["NONE<br/>qos-incompatible-…"]
    R2{"2. same host?<br/>first 4 bytes of the GUID prefix"}
    R3{"3. both data-sharing, domain ids<br/>intersect or one announces none?"}
    R3X{"seen in different<br/>/dev/shm?"}
    R4{"4. both announce<br/>a SHM locator?"}
    R4X{"seen in different<br/>IPC namespaces?"}
    SPLIT["NONE<br/>shm-ipc-namespace-split"]
    DS["DATA_SHARING"]
    SHM["SHM"]
    R5{"5. a network locator kind of the reader<br/>that the writer also speaks?"}
    NET["UDPv4 / UDPv6 /<br/>TCPv4 / TCPv6"]
    N6["6. NONE<br/>nothing in common"]
    R0 -->|"no"| N0
    R0 -->|"yes"| R1
    R1 -->|"no"| N1
    R1 -->|"yes"| R2
    R2 -->|"no"| R5
    R2 -->|"yes"| R3
    R3 -->|"yes"| R3X
    R3 -->|"no"| R4
    R3X -->|"yes"| SPLIT
    R3X -->|"no"| DS
    R4 -->|"yes"| R4X
    R4 -->|"no"| R5
    R4X -->|"yes"| SPLIT
    R4X -->|"no"| SHM
    R5 -->|"yes"| NET
    R5 -->|"no"| N6
```

0. **Does Fast DDS take the two for one type?** It asks this in one of two ways
   ([#213](https://github.com/atinfinity/fastdds_transport_viz/issues/213)):
   - When **both** endpoints announce an XTypes `TypeInformation` - every ROS 2 endpoint
     from Lyrical on, and a Fast DDS 3.x peer with a TypeObject - Fast DDS 3.x compares that
     and nothing else: the two are one type when their complete type identifiers agree or
     their minimal ones do. The minimal identifier leaves out type names and annotations but
     not the member names, types, order or extensibility, so two definitions that differ
     only in a type name - their own, or that of a nested type - still match; the pair then
     carries the reason `type-names-differ-same-type`. A peer created with
     `fastdds.type_propagation=minimal_bandwidth` announces the minimal identifier only.
     When neither identifier agrees the pair is `NONE` with the reason
     `type-information-mismatch` (`type-name-mismatch` when the names differ as well).
   - Otherwise Fast DDS matches on the **type name** alone, and endpoints of different
     type names never see each other: the pair is `NONE` with the reason
     `type-name-mismatch`.

   Both endpoints are still shown, and so is the pair, because what is wrong is between
   them. On top of that, the same type name with a different **ROS 2 type hash** (REP-2011)
   means the two message definitions differ, and the pair carries the warning
   `type-hash-mismatch`, which names the fix in ROS 2 terms. On Fast DDS 3.x such a pair is
   also `NONE` by the `TypeInformation` rule above (the two hashes differed together in
   every case measured). Fast DDS 2.x announces no `TypeInformation` under `rmw_fastrtps`
   ([#193](https://github.com/atinfinity/fastdds_transport_viz/issues/193)), so there the
   pair keeps the transport of the rules below: 2.x matches it and delivers the samples
   over that transport, and the rmw drops them before the subscription callback. Either way
   the subscription receives nothing
   ([#85](https://github.com/atinfinity/fastdds_transport_viz/issues/85),
   [#206](https://github.com/atinfinity/fastdds_transport_viz/issues/206)).

   An endpoint that announces no `TypeInformation` at all - every Fast DDS 2.x endpoint, a
   3.x application that registered no TypeObject or runs with
   `fastdds.type_propagation=disabled`, and any peer of another vendor, whose
   `TypeInformation` Fast DDS 3.x ignores - is matched on the type name alone, and the tool
   cannot check its definition either. When that definition differs, the reader's `take()`
   drops the sample or fills the missing member with its default, depending on the payload,
   without a log line or a lost/rejected count; the statistics are recorded before
   deserialization, so `--stats` still shows the pair as delivered
   ([#210](https://github.com/atinfinity/fastdds_transport_viz/issues/210)).
1. **Do the QoS match at all?** Fast DDS only matches a writer and a reader whose
   request/offer policies agree: reliability (a BEST_EFFORT writer cannot serve a
   RELIABLE reader), durability (the writer must offer at least what the reader
   requests: VOLATILE < TRANSIENT_LOCAL < TRANSIENT < PERSISTENT), deadline (the
   writer's period must not exceed the reader's), liveliness (kind and lease duration),
   ownership (both SHARED or both EXCLUSIVE) and partition (a common name, patterns
   allowed). Otherwise the pair is `NONE` with `qos-incompatible-<policy>` reasons and the
   warning `qos-incompatible`: no data flows, whatever the transports. ROS 2 reports the
   same situation as an incompatible QoS event on the publisher / subscription.
2. **Same host?** Fast DDS considers two participants to be on the same host when the
   first 4 bytes of their GUID prefixes are equal; this document calls those 4 bytes the
   *host id*.
3. Same host and both endpoints announce data-sharing (zero-copy), and their domain ids
   intersect or at least one side announces none → `DATA_SHARING` (confidence `likely`,
   see [data-sharing.md](data-sharing.md)). Announced but disjoint domain ids fall through.
   When the two are seen to use different `/dev/shm`, the pair is `NONE` instead (see
   [Split IPC namespaces](#split-ipc-namespaces)).
4. Same host and both announce a SHM locator → `SHM`. Fast DDS then uses shared memory
   exclusively for user data between those participants; discovery still goes over UDP.
   When the two participants are seen to listen in different IPC namespaces, the pair is
   `NONE` instead (see [Split IPC namespaces](#split-ipc-namespaces)).
5. Otherwise the first network locator kind the reader announces that the writer also
   speaks → `UDPv4` / `UDPv6` / `TCPv4` / `TCPv6`.
6. Nothing in common → `NONE`.

Topics with only publishers or only subscriptions are listed with `-` and the reason
`no-matching-reader` / `no-matching-writer`.

`--topic REGEX` keeps the topics whose name matches. `--node REGEX` keeps the pairs in
which the writer or the reader belongs to a node whose full name (`/ns/name`) matches,
together with that node's unpaired endpoints; the other side of a kept pair stays
visible even if it does not match. Both filters combine with AND. An invalid regex is
rejected at start-up (exit code 2).

`--problems`, `--transport LIST` and `--code LIST` keep pairs the same way: those with an error
or a warning, those on one of the transports, those that carry one of the reason codes. They
combine with AND too, and a topic then counts the pairs that are shown; see
[Filtering the pairs](cli.md#filtering-the-pairs).

`--sort KEY` then orders the rows that are left, and `--top N` keeps the first N: by the
farthest transport, the slowest pair, the highest rate, the losses, the bytes or the worst
problem of a row, the rows without the value last and equal rows by name; see
[Sorting the rows](cli.md#sorting-the-rows).

### The ROS 2 type hash

The rmw announces the hash of the message definition (REP-2011) in the endpoint's
USER_DATA, as `typehash=RIHS01_<64 hex>;`. `transport_viz` reads it from the discovery
data, compares the two sides of every pair, and shows it as `type_hash` in the JSON and in
the web viewer's endpoint panel. Only the rmw of ROS 2 Jazzy and later announces one: an
endpoint of ROS 2 Humble, or of a participant that is not a ROS 2 node, announces none and
is compared on the type name alone. Two nodes built against different versions of the same
message package therefore look healthy on Humble - the table shows the transport the wire
uses, and the subscription still receives nothing.

The hash also tells which installed type description defines the type, and with it whether
the type rules data-sharing out (`type-unbounded`, [#251](https://github.com/atinfinity/fastdds_transport_viz/issues/251)): see
[Which types can use it](data-sharing.md#which-types-can-use-it).

### Intra-process delivery

A writer and a reader of the *same process* never put a sample on a transport: Fast DDS
hands it over inside the domain participant factory (`intraprocess_delivery`, `FULL` by
default, which `rmw_fastrtps` does not change). It also beats data-sharing -
`ReaderLocator::start` clears the data-sharing flag for a local reader, so the writer fills
its shared history and never notifies the reader through the segment.

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    subgraph PROC["first 8 bytes equal = same process"]
        subgraph HOST["first 4 bytes = host id (rule 2)"]
            B01["[0-1]<br/>vendor id 01.0f"]
            B23["[2-3]<br/>derived from the host"]
        end
        B45["[4-5]<br/>low bytes of the pid"]
        B67["[6-7]<br/>std::random_device value,<br/>once per process"]
    end
    B811["[8-11]<br/>participant id"]
    B01 --> B23
    B23 --> B45
    B45 --> B67
    B67 --> B811
```

The tool recognises such a pair from the GUID prefixes alone. An eProsima prefix is
`[0-1]` the vendor id `01.0f`, `[2-3]` a value derived from the host (with the vendor id,
the 4-byte host id of rule 2), `[4-5]` the low bytes of the pid,
`[6-7]` a value `std::random_device` gives the process once and `[8-11]` the participant
id, so two endpoints share their first 8 bytes exactly when they are in one process - which
is what `RTPSDomainImpl::should_intraprocess_between()` compares. The pair keeps the
transport the locators predict (what it *would* use from another process, usually `SHM`)
and carries the reason `intra-process`, on every run and every distribution. With
`--stats` and a delivery proof its `measured=` cell reads `none(intra-process)` (`<transport>
(intra-process)` when the transport carried packets before the observation) rather than
`none(delivered)` or `(unmeasured, delivered)`: no packet is missing, none was ever sent.
Without a delivery proof it reads `none`.
A pair with data-sharing QoS on both sides gets
`intra-process` in place of `datasharing-unverified-by-traffic` and no `certain` upgrade
from a silent `DATA_COUNT`, because a `DATA_COUNT` of 0 says nothing here.

Measurement wins over the prediction: a pair that *did* report packets - a custom
`<prefix>`, a build with intra-process delivery off - loses the reason and is reported as
measured. See [Intra-process pairs](statistics.md#intra-process-pairs) for what this means
for `--stats`.

#### rclcpp intra-process communication

The "intra-process" of the tool is the Fast DDS one above: a writer and a reader whose GUID
prefixes share their first 8 bytes. It is not the rclcpp feature of the same name
(`NodeOptions::use_intra_process_comms(true)`), which hands the message from the publisher to
the subscription inside rclcpp and does not go through DDS for them. The tool neither detects
nor tells it apart: the discovery data carries no mark of it.
rclcpp still creates the publisher's and the subscription's DDS endpoints, and they are
discovered, so the pair is in the table. What it shows, measured on Jazzy only (`talker` and
`listener` in one component container, one process, [verification log](verification-log.md)):

- **Without `--stats`:** the same as for Fast DDS same-process delivery. The `TRANSPORT`
  column is the prediction from the locators (`SHM x1`), the verdict is
  `ok: inside one process` and the pair has the reason `intra-process`. With rclcpp
  intra-process communication off, the pair in one process looks the same.
- **With `--stats`:** the pair is never shown as delivered: `MEASURED` and `delivered` read as for a
  pair with no traffic (`delivered: false`, no `transports`, warning `no-traffic-observed`),
  with intra-process communication on and off alike. Whether the messages arrived is not told.
- **With a subscription in another process as well:** the in-process pair stays as above, and
  the pair with the other process is measured and delivered as usual (`SHM`, `delivered`,
  `LATENCY`). The topic row then shows `SHM x2` and a verdict without
  `inside one process`.

Other distributions are not verified.

## The LATENCY, HZ and LOSS columns

`HZ` is the number of samples per second that reached the reader of a pair, counted by the
tool from the `HISTORY_LATENCY` statistic (one sample per delivered sample, on every delivery
path) over the whole observation, or over the last 5 s under `--watch`. `≥120` says the
statistics of the reader's participant were partly lost on their way to the tool, so the value
is a lower bound. Only pair rows have it. It replaces the `RATE` column removed in
[#137](https://github.com/atinfinity/fastdds_transport_viz/issues/137), which was fed by
`PUBLICATION_THROUGHPUT` - a per-write payload/interval sample, not a rate - and it is a
delivered rate, not a publish rate: see
[statistics.md](statistics.md#the-hz-column-delivered-samples-per-second)
([#143](https://github.com/atinfinity/fastdds_transport_viz/issues/143)).

With `--stats`, `LATENCY` is the `HISTORY_LATENCY` statistic: the time from the writer's `write()` to the
notification of the reader, per pair, as mean and maximum over the observation (`420 µs
(max 1.30 ms)`); the topic row shows the mean of its slowest pair. It is measured with
the clocks of the two hosts, so between machines it includes their offset (a negative
mean is flagged `latency-clock-skew-suspected`); on one host it is exact. `LOSS` sums
the reliability counters of the pair during the observation: `lost` is what the reader's
participant reported missing from the writer's participant on the reader's unicast
locators (`RTPS_LOST`, sequence-number gaps, per participant pair, see
[statistics.md](statistics.md#rtps_lost); warning `rtps-packets-lost`; `- lost` when the
reader's participant does not publish it), `resent` the DATA submessages the writer sent again
(`RESENT_DATAS`); `0` when nothing was lost or resent. Heartbeats, gaps, acknacks and
nackfrags are in the JSON `measured.reliability` object and the web viewer's pair card.
Without statistics `LATENCY` and `LOSS` show `-` and `HZ` is blank. With `--stats` the
`measured=` cell of a pair row gives what the transport actually carried during the
observation (`SHM 148pkt 7.63 MB`, or `SHM (idle)` when packets flowed only before the
observation; `SHM (unmeasured, delivered)` when deliveries were proven meanwhile, so the
statistics samples rather than the packets are missing). `n/a` means the writer's
participant publishes no statistics, `none` that its `RTPS_SENT` never reported a packet
to the reader's locators and no delivery was proven, `none(delivered)` that deliveries
were proven without any such packet, and `none(intra-process)` is the case of
[Intra-process delivery](#intra-process-delivery).
Without `--stats` the cell is absent.

## Reason codes

Every verdict carries machine-readable reason codes (`same-host-guid`,
`reader-no-shm-locator`, ...) and, where relevant, warnings prefixed with `!`.
`--explain` appends a legend for the codes used in the current output;
`transport_viz --list-codes` prints all of them. [Troubleshooting by symptom](troubleshooting.md) goes the other way, from what you see to the codes. A `?` after a transport means confidence
`likely` rather than `certain`.

A code says what happened; `--advise` adds what to change. Every code has either a
remedy (one sentence naming the environment variable, XML element or QoS policy, e.g.
`reader-no-shm-locator` → unset `FASTDDS_BUILTIN_TRANSPORTS` or add a SHM transport
descriptor to the reader's profile; `shm-stale-files` → `fastdds shm clean`) or none,
when it describes a normal state (`same-host-guid`), a measured fact
(`measured-shm-traffic`) or asks for a bug report (`measured-transport-mismatch`). The
remedies are target-agnostic: the tool does not know which transport you intend, so each
sentence names what the code stands in the way of, and you pick. `--advise` prints a
`fix <code>: …` line under each pair for its codes that have one (also for `NONE` pairs,
whose QoS remedies are the most useful) and the remedy under each code of the legend;
`--list-codes` / `ros2 transport codes` print it after each description; `--json` carries
them as `reason_code_remedies` (same keys as `reason_code_descriptions`, `null` for none);
the web viewer shows them under the descriptions. Descriptions themselves no longer
contain remedies, so each is said once.

`whatif-setting` is only in the output of [`whatif`](#what-if-predicting-a-setting): the verdict is
a prediction for a setting that was not observed.

### Native-buffer companion topics

On Lyrical and later, `rmw_fastrtps_cpp` gives every writer and reader of a type with an
unbounded `uint8[]` field (`std_msgs/msg/UInt8MultiArray`, `sensor_msgs/msg/Image`, ...) a
companion on `<topic>/_buf_cpu` in the same participant ("native buffers"). When every
subscription of the topic supports native buffers the samples go through the companions
only, so the parent pair on its own shows no DATA submessage, no heartbeat and no delivery.
The tool links each companion to its parent (same participant, same kind, same type, the
topic name without `/_buf_cpu`; several candidates are told apart by the entity key, which
the rmw allocates right after the parent's) and adds the companion's statistics counters to
the parent pair: delivered samples, DATA submessages, resends, heartbeats, gaps, acknacks,
nackfrags and latency. `RTPS_SENT` and `RTPS_LOST` are per participant and
already cover both. The parent pair carries `buffer-companion-folded`; the verdict rules are
unchanged. The companion topic keeps its own numbers with `buffer-companion` and is left out
of the output unless `--all` when every endpoint on it is linked. A companion the tool cannot
link stays visible with `buffer-companion-unmatched`. In JSON a linked companion endpoint
names its parent in `buffer_parent_guid`. `rmw_fastrtps_dynamic_cpp` creates no companions,
and neither does any RMW on Humble or Jazzy
([#119](https://github.com/atinfinity/fastdds_transport_viz/issues/119)).

The decision logic lives in `src/fastdds_transport_viz/src/decision.cpp` as pure
functions with no DDS dependency, and is covered by `test/test_decision.cpp`.

## Services and actions

`rmw_fastrtps` mangles a ROS name into one of three DDS names: `rt/<topic>` for a topic,
`rq/<service>Request` and `rr/<service>Reply` for a service. A service is therefore two DDS
topics, and since both demangle to the same ROS name, `--all` used to print two rows with
identical text. `rcl_action` builds an action out of five members under `<action>/_action/`
-- the `send_goal`, `cancel_goal` and `get_result` services and the `feedback` and `status`
topics -- so an action is eight DDS topics and sixteen endpoints.

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    SVC["service"]
    RQ["rq/…Request"]
    RR["rr/…Reply"]
    SVCT["2 DDS topics"]
    ACT["action<br/>5 members under …/_action/"]
    SG["send_goal, cancel_goal,<br/>get_result<br/>(3 services)"]
    FB["feedback<br/>(topic)"]
    ST["status<br/>(topic)"]
    ACTT["8 DDS topics<br/>16 endpoints"]
    ROW["--all<br/>one row per group<br/>per client-server pair"]
    SVC --> RQ
    SVC --> RR
    RQ --> SVCT
    RR --> SVCT
    ACT --> SG
    ACT --> FB
    ACT --> ST
    SG --> ACTT
    FB --> ACTT
    ST --> ACTT
    SVCT --> ROW
    ACTT --> ROW
```

`--all` collects them into one row per group per client-server pair
([#84](https://github.com/atinfinity/fastdds_transport_viz/issues/84); here the detailed view,
`--view detailed`):

```
TOPIC                                                    TYPE                               PUBS  SUBS  TRANSPORT
actions:
ACTION /fibonacci  /ftv_act_client -> /ftv_act_server    example_interfaces/action/Fibonacci  3   5     SHM -> SHM

services:
SERVICE /add_two_ints  /caller -> /add_two_ints_server   example_interfaces/srv/AddTwoInts  1     1     SHM -> SHM
```

With rows of more than one kind, the text table lists the kinds one after the other, each
under a heading and by name inside it
([#286](https://github.com/atinfinity/fastdds_transport_viz/issues/286)): `topics:`,
`actions:`, `services:`, `non-ROS topics:`. A kind without rows has no heading, and a table
of one kind -- the default view, or what a filter leaves -- has none, so it reads as before.
In `diff` and `--watch` the rows of the topics, services and actions that are gone stay last, under `removed:`. A heading is a
line of the table body: under `--watch` it scrolls with the rows and carries no mark.
`--json`, `--csv` and the web viewer keep their order.

The two sides are **directions of travel**, not request and reply: `PUBS` counts the member
pairs going to the server and `SUBS` those coming back, which is what lets an action fit on
one line (`feedback` and `status` travel back, like the three replies). A complete service
reads `1`/`1` and a complete action `3`/`5`, so an incomplete group is readable at a glance.
The row is keyed on the **participant** of each side rather than the node, because service
endpoints are absent from `ros_discovery_info` and carry no node name: a side whose name is
unknown shows its participant prefix instead. Every client of one service gets a row of its
own, and endpoints in no pair still get a half-open row (`- -> /talker`, `0`/`0`), so an
uncalled parameter service is visible rather than missing. `TYPE` is the members' type with
the `_Request` / `_Response` tail taken off; an action takes its type from `send_goal`,
`get_result` and `feedback` alone, because `cancel_goal` and `status` carry `action_msgs`
types every action shares. Transports, latency, loss and reason codes are the members'
aggregated the way a topic's pairs already are, and `-v` names the member each pair belongs
to.

`ACTION` is claimed only when the **names and the types** agree: the action name is
everything before the last `/_action/`, the suffix is one of the five members, and every
member present announces the type `rcl_action` would have given it
(`<pkg>::action::dds_::<Action>_SendGoal_*`, `action_msgs::srv::dds_::CancelGoal_*`,
`action_msgs::msg::dds_::GoalStatusArray_`, ...), with at least one member typed
`::action::`, and every member typed `::action::` naming the same action type. `/_action/`
is not reserved -- a plain service may be named
`/fibonacci2/_action/send_goal`, and `ros2 action list` is itself fooled by a pair of plain
`feedback` / `status` topics -- so a group that fails the type check falls back to `SERVICE`
or to plain topics rather than inventing an action. `<node>/_service_event` stays a plain
topic: it is an `rt/` topic visible in the default view, and folding it into a group would
delete a default-view row.

In `--json` each entry of `topics[]` carries `kind` (`topic`, `service`, `action` or
`other`), `group` (the owning ROS name, `""` for a plain topic) and `direction`
(`to_server`, `to_client` or `""`); the raw `rq/` / `rr/` topics stay in the document, so
the table replaces rows and the JSON loses nothing. A document written before these keys
existed is classified again from its own DDS names when it is read back, so `diff` groups it
too.

## Node names and the tool's own footprint

ROS node names are resolved through the rclcpp graph API (endpoint GID → node), so the
tool registers a hidden node `_transport_viz_<pid>`. Its own endpoints are excluded from
the output. Discovery is observed by a second, raw Fast DDS participant so that rmw's own
discovery listener is never touched.

The graph API reads `ros_discovery_info`, where the rmw of every node publishes its node
names and endpoint GIDs. rclcpp's participant announces SHM, so a node with the tool's host
id in another IPC namespace writes those samples into its own `/dev/shm`, and rclcpp
reports the rmw's `_NODE_NAMESPACE_UNKNOWN_/_NODE_NAME_UNKNOWN_`. The raw participant
therefore reads `ros_discovery_info` itself too, with a reader that announces only the
participant's non-SHM unicast locators (UDP, or TCP with `LARGE_DATA`), like the
statistics readers. On Humble that reader has a participant of its own without the SHM
transport: Fast DDS 2.6 keeps only the SHM locator of a same-host endpoint in the
discovery data of a participant with SHM, so the nodes' writers would reach a reader on
the raw participant over SHM alone. Its names fill the endpoints the graph API cannot
name; when both know a name, the graph API's is used. A name still cannot be read when the node or the tool has
no transport but SHM (`FASTDDS_BUILTIN_TRANSPORTS=SHM`), or when the node's samples do not
decode (a node of another ROS distribution: the GIDs are 24 bytes on Humble, 16 on Jazzy
and newer). Such an endpoint gets an empty node name, like a raw DDS endpoint: the table
labels it by GUID, `--node` does not match it, `diff` matches it by GUID and the web viewer
shows its participant. The unknown name in JSON documents written by earlier versions is
read as empty as well ([#112](https://github.com/atinfinity/fastdds_transport_viz/issues/112)).

## Run it where the nodes run

The tool reads the same environment Fast DDS reads and changes nothing in it but its own
process's copy (it drops `FASTDDS_STATISTICS` and, under `ROS_DISCOVERY_SERVER`, sets
`ROS_SUPER_CLIENT`, see below): run it in the
same shell environment as the nodes you observe — same `FASTDDS_BUILTIN_TRANSPORTS`,
`FASTDDS_DEFAULT_PROFILES_FILE` / `FASTRTPS_DEFAULT_PROFILES_FILE` (the observer
participant takes the default participant profile from it, like the nodes; on Fast DDS 3.x
it reads the old `FASTRTPS_` name only while the installed rmw_fastrtps_cpp is older than
9.6.3, as the nodes do, and otherwise warns that it ignores it,
[ros2/rmw_fastrtps#986](https://github.com/ros2/rmw_fastrtps/pull/986)),
`ROS_DISCOVERY_SERVER`, `ROS2_EASY_MODE`, `ROS_AUTOMATIC_DISCOVERY_RANGE`,
`ROS_STATIC_PEERS`, and the same network and IPC namespace (for containers:
`network_mode` / `ipc`). On Jazzy and later the observer participant gets the range and the
static peers the way `rmw_fastrtps` gives them to a node's participant, on top of the profile:
the peers as initial peers with the range `SUBNET` (or unset) and `LOCALHOST`, and with
`LOCALHOST` unicast-only discovery, to loopback and to the static peers. `OFF` is the
exception: a node then has room for no participant but its own, and the observer participant is
left as the profile says. With `SUBNET` and static peers `maxInitialPeersRange` stays at the
Fast DDS default of 4, as for a node (`rmw_fastrtps` raises it to 32 with `LOCALHOST` only): a
peer of `ROS_STATIC_PEERS` has no port and stands for the participant ids 0 to 3 of its address.
Where multicast does not carry discovery, a participant with a higher id is found only by those
it sends to itself, so on a host with many nodes the tool, which starts last and holds two
participants, may not reach the nodes of a peer that have a higher id as well, nor be reached by
them. Then name the peer with its port among the initial peers of the profile, or raise
`maxInitialPeersRange` of the UDP transport there: that is a UDPv4 transport of your own with
`useBuiltinTransports` false, so declare an SHM transport beside it or SHM is gone. If the
tool cannot see the nodes, `ros2 topic list` in that environment will not either. For hosts on a network without multicast see
[development.md](development.md#two-physical-hosts).

<!-- keep in sync with the text below -->
```mermaid
sequenceDiagram
    participant N as node participant
    participant T as transport_viz
    Note over N: announces itself 6 times in its first 0.5 s, then every 3 s
    N-->>T: answers a new participant at once
    Note over N,T: this first exchange is sometimes missed
    N->>T: next announcement, within 3 s (phase unknown)
    Note over T: observes at least 3 s + 0.5 s margin = 3.5 s
```

Every one-shot run observes for at least 3.5 s before it stops on quiet, whatever the
discovery range, static peers or distribution, Humble included, which the default `--timeout`
of 6 s leaves room for ([#405](https://github.com/atinfinity/fastdds_transport_viz/issues/405),
[#433](https://github.com/atinfinity/fastdds_transport_viz/issues/433));
`discovery.min_observation_seconds` in the JSON is 3.5 then, and 0 with `--watch`, which has
no floor. A participant answers a new one at once, which is how a run normally discovers
everything within a fraction of a second; but that first exchange is sometimes missed. With
`LOCALHOST` and a static peer on another host, a run sometimes stopped on quiet after about
1.2 s with the remote node and without a local one, and with `LOCALHOST` and no static peer 2
of 90 runs missed a local node the same way. With the default settings, on one host, 2 of 100
runs on Jazzy missed the node on the tool's own host, stopped after about 1.15 s and still
reported discovery complete; 0 of 100 runs on Lyrical missed one. Fast DDS announces a
participant 6 times in its first half second and then every 3 s (the same defaults on 2.6,
2.14 and 3.6, which `rmw_fastrtps` keeps), so a participant whose first exchange with the
tool was missed sends its next announcement within 3 s, at a phase the run cannot know: only a
wait of a whole period covers it, hence 3 s and a margin of 0.5 s. A `--timeout` below 3.5 s
is the way to stop sooner, and a longer `--quiet` only waits longer. A profile that lengthens
the announcement period needs a longer `--quiet` or `--timeout` as well. The floor does not
help when two hosts never discover each other: a longer observation does not find what never
arrives.

Transport-specific notes (all covered by launch tests or the multi-container scenarios,
see [verification-log.md](verification-log.md#verification-results)):

- `FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA` announces TCPv4 next to SHM; on one host SHM
  still wins (`both-shm-locators`), between hosts the verdict is `TCPv4`
  (`common-tcpv4-locator`) and `--stats` measures the TCP traffic. Start the tool with
  `LARGE_DATA` too when using `--stats`: the statistics samples travel over TCP.
- `UDPv6` / `DEFAULTv6` need an interface with an IPv6 address (Docker's default bridge
  has none); the tool must speak UDPv6 as well to hear the discovery traffic.
- `ROS_DISCOVERY_SERVER`: a plain client only learns about the endpoints it matches
  (Fast DDS 2.14 and 3.2; 3.6 in Lyrical and Rolling relays everything), so the tool makes
  itself a `SUPER_CLIENT` when the variable is set (a message on stderr says so). An explicit
  `ROS_SUPER_CLIENT` is respected. The server is `fastdds discovery -i 0 -l <ip> -p <port>`
  on Jazzy and `fastdds discovery -l <ip> -p <port>` on Lyrical / Rolling.
  The server itself is a participant without endpoints, so it has no row in the table, but
  it is in the `participants` section of `--json` and in the web viewer
  ([#86](https://github.com/atinfinity/fastdds_transport_viz/issues/86)): every participant
  reports the `PARTICIPANT_TYPE` it announced, verbatim (`SIMPLE`, `CLIENT`,
  `SUPER_CLIENT`, `SERVER`, `BACKUP`; `""` when it announced none), its name, vendor and
  metatraffic unicast locators, and `discovery{}` says how the tool itself took part
  (`observer_protocol`, the parsed `discovery_servers`, `discovery_server_env`,
  `easy_mode`). `-v` adds one footer line naming the servers seen and how many
  participants each serves. Which server a client uses is *not* on the wire (Fast DDS
  puts a client's server list into its participant data only with the opt-in
  `fastdds.serialize_optional_qos` property of 3.2+, never for ROS 2 nodes), so
  `discovery_server` is inferred and only where it is certain (a `BACKUP` counts as a
  server): under Easy Mode a client's server is the one `DiscoveryServerAuto` of its own
  host, and nothing else is inferred; otherwise, with exactly one server discovered every
  client is its client; in all other cases it is `null`. A server nobody reaches
  cannot be reported: its clients are never relayed. Fast DDS 3.6 (Lyrical, Rolling)
  announces a plain `CLIENT` as `SUPER_CLIENT`. A legacy `fastdds discovery -i N` server
  carries the fixed prefix `44.53.<N>.5f.45.50.52.4f.53.49.4d.41`, so its `host_id` is
  not a real host and the viewer shows it in a host column of its own.
- `ROS2_EASY_MODE=<ip>` (Fast DDS 3.2+: Kilted, Lyrical, Rolling) makes Fast DDS spawn one
  Discovery Server per host and domain (port 7400 + 250 × domain + 2, `fastdds discovery
  list` shows it; the CLI finds a running server with `ss`, so `iproute2` must be
  installed) and switch every participant to the `P2P` builtin transport: SHM and
  TCPv4 for user data, UDPv4 unicast to the local server for discovery, no multicast at
  all. The verdicts are those of `LARGE_DATA`: `SHM` on one host, `TCPv4`
  (`common-tcpv4-locator`) between hosts, `--stats` measures the TCP traffic. Start the
  tool with the same `ROS2_EASY_MODE` value as the nodes (a note on stderr confirms it); a
  participant without it cannot see them. Run it on a host where the nodes run, the master
  host is a good choice: Fast DDS 3 hands an endpoint to the tool only once its type is
  resolved, and a host without a node of that type never gets it resolved through the
  server mesh, so from such a host the tool, like `ros2 topic list`, sees the nodes but
  none of their topics. The auto-started server (`DiscoveryServerAuto`) is a participant
  without endpoints, so it has no row in the table, `--all` included, but it is in the
  `participants` section, in the `-v` footer and in the web viewer, with every node of
  its host attributed to it ([#86](https://github.com/atinfinity/fastdds_transport_viz/issues/86));
  with `--stats` it also shows up among the statistics participants when the node that
  spawned it had `FASTDDS_STATISTICS` set. The
  `fastdds discovery` CLI that Fast DDS runs for every participant prints on stdout; the
  tool sends that to stderr so that `--json` stays parseable. Likewise Fast DDS's own log,
  which is on stdout by default, goes to stderr, with or without Easy Mode (unless a
  profiles file with a `<log>` element installs a `StdoutConsumer` of its own).
- `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` works unchanged (nodes announce loopback
  locators only). `OFF` limits every participant to itself, so nothing can be observed;
  the tool prints a warning in that case.
- Large samples (2 MB `UInt8MultiArray`) stay on SHM; Fast DDS fragments them to the
  transport's maximum message size.

## Fast DDS 2.6 (ROS 2 Humble)

Three things differ on Humble's Fast DDS 2.6:

- **No statistics.** The Humble binary is built without the statistics module
  (`FASTDDS_STATISTICS` off in `config.h`), so the observed nodes cannot publish
  statistics whatever `FASTDDS_STATISTICS` says. `--stats` prints a warning and every
  pair shows `stats-not-enabled-on-writer`; `LATENCY`, `HZ` and `measured=` stay empty.
  A Fast DDS built with the module on works with the tool's 2.6 support.
- **Same-host locators are filtered.** Fast DDS below 2.10 announces only the SHM locator
  of a participant on the same host to the tool. When the other side has no SHM locator
  (a UDP-only participant), no common locator kind is visible; the tool then predicts
  `UDPv4?` with the reason `same-host-locators-hidden`, because both sides keep the
  builtin UDPv4 transport, and Fast DDS does fall back to it. The same filter applies to an
  endpoint on the tool's host whose peer is on another host: that end shows only its SHM
  locator. When the peer announces a UDP locator, the tool predicts `UDPv4?` with the reasons
  `different-host` and `local-locators-hidden`, not `NONE` with `no-common-transport`: the
  builtin transports are UDPv4 and SHM. When the peer announces UDPv6 alone, it predicts
  `UDPv6?` with `remote-udpv6-only`, which assumes that UDPv6 is configured on the end here
  too. This applies only to an endpoint on the tool's host: an endpoint on another host that
  shows only SHM has no network locator, and the pair stays `NONE`.
- `ROS_AUTOMATIC_DISCOVERY_RANGE` / `ROS_STATIC_PEERS` (ROS 2 Iron+) do not exist there, and
  `FASTDDS_BUILTIN_TRANSPORTS` (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+) only in later
  Humble binaries; an XML profile configures the transports in all of them (`test/launch/udpv4_only.xml` is an example of a UDPv4-only participant).

## Hosts and addresses

Without `--stats`, hosts are shown as `local` (same host id as the tool) or
`host:<4-byte hex>`. With `--stats`, host names and process ids come from the
statistics `PHYSICAL_DATA` topic: the table then labels every endpoint
`node@host(pid)`, and `--json` carries `host_name` (reported as
`<hostname>:<numeric host id>`) and `process` per endpoint, plus the raw
`stats.physical` table (host, user and process per participant). Fast DDS (2.14.6
and 3.6.2 at least) derives the host id from the IPv4 addresses of the running interfaces
(a 16-bit hash), so a container with a network namespace of its own normally gets a host id
of its own. When two participants share a host id but announce no IP address in common (a
hash collision, or participants that announce addresses other than those the host id is
made from, for example each with an interface whitelist of its own, or one with a UDPv6-only
transport),
the warning `host-id-match-but-ip-differs` says so. Participants of one host whose interface
whitelists have no interface in common do not discover each other, with or without initial
peers: on 3.6.2, with default transports, the discovery locators are UDP only (SHM is only in
the data locators), and each one's announcements, multicast or sent to an initial peer,
presumably do not reach the other. They never match, and no data flows in either direction
(#477, #482: `lo` against `eth0` in a container and two real interfaces of a host, on Fast DDS
2.14.6 and 3.6.2; the missing discovery checked on 3.6.2). Give both whitelists a common
interface. The warning alone does not mean that no data flows, though: a participant with no
whitelist and one limited to `eth0` discover each other and exchange data over SHM, and get
the same warning (#482), because Fast DDS reports to the tool only `127.0.0.1` for a
participant on the tool's own host that has no whitelist, just as for one limited to `lo`. The
tool, whose default transports listen on every interface, sees both sides in each case and
pairs them as SHM. With statistics (`--stats`, and `FASTDDS_STATISTICS` on the nodes), the
working pair gets `measured-shm-traffic` and the broken one `no-traffic-observed` (#482, both on 2.14.6 and 3.6.2); without them, only
the nodes themselves show whether data flows.

The addresses themselves are not a table column - the table shows the transport kind and
the reason codes - but `--locators` adds a line under each pair of the verbose table with
the locator the tool selected and, with `--stats`, the locators that actually carried
packets:

```
$ ros2 transport list -v --locators --stats --topic '^/(chatter|bounded)$'
    WRITER -> READER                                                TRANSPORT     LATENCY               HZ    LOSS  MEASURED                              REASON
    /bounded_pub@4ab5e6fc4fc4(53) -> /bounded_sub@4ab5e6fc4fc4(54)  DATA_SHARING  167 µs (max 258 µs)   10.0  0     measured=SHM (unmeasured, delivered)  ...
        locators: selected DATA_SHARING (no locator) | measured SHM port 7419 (0 pkt)
    /talker@4ab5e6fc4fc4(55) -> /listener_udp@4ab5e6fc4fc4(51)      UDPv4         521 µs (max 1.27 ms)  1.0   0     measured=UDPv4 7pkt 924 B             ...
        locators: UDPv4 127.0.0.1:7411 (selected = measured, 7 pkt)
    /talker@4ab5e6fc4fc4(55) -> /listener@4ab5e6fc4fc4(52)          SHM           529 µs (max 974 µs)   1.0   0     measured=SHM 7pkt 924 B               ...
        locators: SHM port 7415 (selected = measured, 7 pkt)
```

The word `selected` appears only where a measured side is printed next to it. An SHM
locator names the `/dev/shm` port the writer writes into rather than an address, so it
lines up with the `fastrtps_port<N>` files counted in the shared-memory line below the
table. A group address is marked `(multicast)`, zero-copy data-sharing has no locator at
all, and on Fast DDS below 2.10 the line says `UDPv4 (hidden by Fast DDS < 2.10)` because
the locator the prediction would use never reaches the tool. When the selected locator carried no packets at all - the traffic took
another locator the reader also announced, typically a different interface of a
multi-homed host - the pair is flagged `!measured-locator-mismatch`.

With `--group`, the pairs of a group share one `locators:` line, under the line of the group, when
their locators are the same; that line has no packet counts, which differ per pair. Otherwise
each listed pair keeps its own.

`--locators` implies `-v` and is ignored with `--json`, which always carries the same
data in `pairs[].locator` and `pairs[].measured.locators[]`. The announced locators of
every endpoint are in `--json` too, from discovery alone, with no `--stats` needed:

```
ros2 transport list --json | jq '.topics[].writers[] | {node, unicast_locators}'
```

```json
{
  "node": "/bounded_pub",
  "unicast_locators": [
    { "kind": "SHM",   "address": "",          "port": 8169 },
    { "kind": "UDPv4", "address": "127.0.0.1", "port": 8169 }
  ]
}
```

`unicast_locators` and `multicast_locators` are part of the published schema
(`schema/transport_viz.schema.json`). Three things they do not tell you:

- They are the locators a participant **announces**, that is, the addresses it is
  willing to receive on - not the address a packet came from. Behind NAT, or in a
  container on a bridge network, a participant can announce addresses that are
  unreachable from where the tool runs.
- SHM locators have an empty `address`; the `port` is the Fast DDS shared-memory port
  (`fastrtps_port<N>` in `/dev/shm`), not a network port.
- Below Fast DDS 2.10 only the SHM locator of an endpoint on the tool's host reaches the tool, see
  [Fast DDS 2.6](#fast-dds-26-ros-2-humble).

With `--stats` the locators that actually carried packets are reported as well:
`stats.traffic[]` has `dst_locator` (`RTPS_SENT`, keyed by the sending participant)
and `stats.lost[]` has `dst_locator` too (`RTPS_LOST`, keyed by the reporting receiver
and the sending participant), both with `kind`, `address` and `port`. Fast DDS reports the locators of
a same-host participant as `127.0.0.1` / `::1` while a remote writer's `RTPS_SENT`
names the real address, so the tool matches both spellings when it attributes traffic
to a reader.

## Shared memory of the environment

Every run ends with one line about the shared memory of the environment the tool runs
in, because SHM verdicts depend on it:

```
shared memory: /dev/shm 396 MB used of 16.7 GB (16.3 GB free) | Fast DDS 63.4 MB in 114 segment(s) (110 stale), 14 port(s) (7 stale), 6 data-sharing histories (6 unmatched)
  !shm-stale-files: 117 file(s) without a living owner, run 'fastdds shm clean'
```

<!-- keep in sync with the text below -->
```mermaid
flowchart TD
    ROOT["/dev/shm"]
    SEG["segment<br/>one per participant"]
    PORT["port ring buffer<br/>one per SHM locator"]
    LOCK["_el lock file"]
    STALE["stale<br/>the lock exists but nobody holds it"]
    CLEAN["shm-stale-files<br/>fastdds shm clean removes them"]
    HIST["data-sharing history<br/>one per zero-copy writer<br/>(no lock)"]
    WR["reported on the writer<br/>(discovered writer)"]
    UNM["counted as unmatched<br/>(another domain or a finished writer)"]
    NOTIF["notification segment<br/>one per data-sharing reader"]
    NC["counted apart<br/>(discovered readers)"]
    ROOT --> SEG
    ROOT --> PORT
    ROOT --> HIST
    ROOT --> NOTIF
    SEG --> LOCK
    PORT --> LOCK
    LOCK -->|"owner died"| STALE
    STALE --> CLEAN
    HIST --> WR
    HIST --> UNM
    NOTIF --> NC
```

- **Capacity** is `statvfs("/dev/shm")`: total, used and free bytes of the tmpfs. Docker
  gives a container 64 MB unless `--shm-size` or `--ipc=host` is used; Fast DDS needs one
  segment per participant (512 KB by default, more for large data) and fails to create it
  when the directory is full.
- **Fast DDS files** are the `fastrtps_*` (Fast DDS 3.x: `fastdds_*`) and
  `fast_datasharing_*` entries: one
  *segment* (`fastrtps_<hex>`) per participant, one *port* ring buffer
  (`fastrtps_port<N>`) per SHM locator, and one *data-sharing history* per writer that
  uses zero-copy delivery. Their sizes (plus the small `sem.fastrtps_*` mutex files) are
  summed.
- **Stale** files are segments and ports whose `_el` lock file exists but nobody holds
  (the same `flock` probe `fastdds shm clean` uses): their owner died without cleaning
  up, and they keep consuming `/dev/shm`. The warning `shm-stale-files` suggests
  `fastdds shm clean`, which removes exactly these. When none of the observed nodes is
  in this IPC namespace (see visibility below) the stale counts are not reported, because
  nothing here can be theirs.
  Data-sharing histories have no lock; those that belong to a discovered writer are
  reported on the writer (`datasharing_history_bytes` in JSON, the web viewer's endpoint
  details), the rest are counted as *unmatched* (another domain, or a finished writer).
  A data-sharing reader keeps a *notification* segment of the same form
  (`fast_datasharing_<reader guid>`); those of discovered readers are counted apart
  (`datasharing_notifications`, shown when there are any).
- **Visibility**: a node in the tool's IPC namespace holds the lock of its SHM port file
  (`fastrtps_port<N>_el`). When an observed node has another host id, or its port is not
  held here (or is the tool's own port number, i.e. the same participant id in another
  network namespace), the node uses another `/dev/shm` and the warning `shm-not-visible`
  says so: the figures then describe the tool's environment, not the nodes', and SHM
  between the nodes and this process is impossible. The tool's own ports are those of
  every participant in its process (`DomainParticipantFactory::lookup_participants()`)
  plus the port locks the process holds open and locked (`/proc/self/fd`, with the `lock:`
  lines of `/proc/self/fdinfo`), so its own lock is never taken for a node's. A lock file
  open without its lock does not count: Fast DDS opens the lock of a port it writes to for
  a moment to test whether the port is a zombie, and a node's port caught that way would
  look like the tool's own ([#416](https://github.com/atinfinity/fastdds_transport_viz/issues/416)).
  A port whose lock file is gone still counts as held when another process of this
  `/dev/shm` holds a lock on its removed file (a `… (deleted)` link under `/proc/<pid>/fd`
  with a `lock:` line): Fast DDS removes a lock file by name just after it releases it, and
  can so remove the lock another participant has just taken on the same port. That node
  goes on listening here, and the tool's own participant may then take the same number
  ([#461](https://github.com/atinfinity/fastdds_transport_viz/issues/461)). Processes whose
  fds the tool may not read (another user's, unless it runs as root) are not looked at.
  A sender does not lock the port it writes to, so nodes with the
  tool's host id in a separate IPC namespace (`network_mode: host` without `ipc: host`)
  are reported as well.
  Between two such nodes Fast DDS still picks SHM (same host id), but their ports are in
  different `/dev/shm` and every message is lost; the pair is `NONE` with
  `shm-ipc-namespace-split` when the tool can tell (see
  [Split IPC namespaces](#split-ipc-namespaces)).
- `shm-nearly-full` warns at 90 % usage, at less than 16 MiB free, or at less free than one
  SHM segment (`segment_size`) of the profile of the tool's environment (see
  [Kernel counters](#kernel-counters-of-the-host)).

The line is omitted where there is no `/dev/shm` (macOS). In JSON the same data is the
`shm` object (with `missing_ports`, the announced ports that no living process holds
here - no lock file, a free (stale) lock, an unreadable one - or that are the tool's own
port numbers, and `unknown_ports`, those of them whose lock is free or could not be
probed, which leave the participant `unprobed` rather than `not-visible`); `--watch`
refreshes it every frame.

The per-participant evidence behind the visibility verdicts is the `participants` array
of the document ([#125](https://github.com/atinfinity/fastdds_transport_viz/issues/125)):
one entry per discovered participant with `guid_prefix`, `host_id`, `host`, `host_name`,
`own` (a participant of the tool's process), `discovery_protocol`, `name`, `vendor`,
`metatraffic_locators` (unicast), `metatraffic_multicast_locators`, `endpoints` and
`discovery_traffic` (see [Discovery load](#discovery-load)), `discovery_server` (see `ROS_DISCOVERY_SERVER` under
[Run it where the nodes run](#run-it-where-the-nodes-run)), `shm_visibility` (`visible`,
`not-visible`, `unprobed`) and `shm_ports`, its announced SHM ports on the tool's host with the lock as
probed from the tool's IPC namespace (`held`, `own`, `absent` - no lock file, `stale` - a
free lock, `unknown` - unreadable, `unprobed` - no `/dev/shm` or another host),
`announced_by` (how many participants announce that number) and `proof` (whether a held
lock on it counts as evidence, see [Split IPC namespaces](#split-ipc-namespaces)). The
array is present when at least one participant was discovered, on every platform; the web
viewer shows the same in the endpoint panel's `shm` row.

### Split IPC namespaces

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    subgraph SPLIT["network_mode: host without ipc: host (same host id)"]
        subgraph CA["container A: own /dev/shm"]
            WA["writer"]
            PA["SHM port file"]
        end
        subgraph CB["container B: own /dev/shm"]
            RB["reader"]
        end
    end
    subgraph OK["network_mode: host with ipc: host (same host id)"]
        subgraph CS["one shared /dev/shm"]
            WC["writer"]
            PC["SHM port file"]
            RC["reader"]
        end
    end
    WA -->|"writes"| PA
    PA -.->|"no reader listens on it"| RB
    RB --> LOST["the reader receives nothing<br/>no error on either side"]
    LOST -->|"when the tool can tell"| VNONE["NONE, certain<br/>shm-ipc-namespace-split"]
    WC -->|"writes"| PC
    PC --> RC
    RC --> VSHM["SHM"]
```

Fast DDS takes the same host id as proof that shared memory reaches the other
participant. With `network_mode: host`, containers share the host id, but each one without
`ipc: host` (or a common `ipc: service:…` / `ipc: container:…`) has its own `/dev/shm`.
A writer then writes into a port file that no reader listens on and the listener receives
nothing, with no error on either side. The tool reports such a pair as `NONE`, `certain`,
with the warning `shm-ipc-namespace-split`, when one of these holds:

- `shm-port-collision`: the writer's and the reader's participants announce the same SHM
  port number. Only one participant per IPC namespace can listen on a port, so equal
  numbers mean two namespaces. This is the usual case with one node per container, because
  each namespace numbers its ports from the same start (on Jazzy and newer the
  `ros_discovery_info` reader's port, 7000 for the first node). It does not depend on the
  tool's IPC namespace, but the tool needs the nodes' host id (the host network), because
  it gathers the SHM ports of the participants on its own host only.
- `shm-reader-port-not-visible` / `shm-writer-port-not-visible`: from the tool's IPC
  namespace, every SHM port of one participant is held, and one of them is announced by
  nobody else and by one of its endpoints other than the `ros_discovery_info` reader,
  while a port of the other has no lock file here or is one of the tool's own ports. It
  needs the tool in the IPC namespace of one side. A free lock (left by a node that just
  died) decides nothing. Two kinds of held port neither prove nor contradict it, and leave
  the decision to the participant's other ports: one whose number another participant
  announces too (with several IPC namespaces the lock can be either one's), and the
  `ros_discovery_info` reader's 7000+ port, whose number any Fast DDS participant of the
  namespace can take, whatever its domain
  ([#118](https://github.com/atinfinity/fastdds_transport_viz/issues/118)). On Humble each
  participant has a single SHM port, numbered per IPC namespace: when another node in the
  other namespace takes the same number as one side, and the two sides do not collide with
  each other, neither signal fires and the pair stays `SHM`.

Data-sharing endpoints (rule 3) fail the same way. Fast DDS pairs them on QoS alone; the
reader cannot open the writer's history in its own `/dev/shm` and rejects the writer, and
the writer sends it nothing through a transport, so no sample arrives. Such a pair is
`NONE`, `certain`, with `shm-ipc-namespace-split` on the evidence above when both sides
announce SHM, or on the data-sharing segments, which exist without the SHM transport too:

- `datasharing-reader-segment-not-visible` / `datasharing-writer-segment-not-visible`: the
  writer's history (`fast_datasharing_<writer guid>`) is in the tool's `/dev/shm` and the
  reader's notification segment (`fast_datasharing_<reader guid>`) is not, or the reverse.
  It needs the tool in the IPC namespace of one side ([#110](https://github.com/atinfinity/fastdds_transport_viz/issues/110)).
  What the tool saw is on each endpoint as `datasharing_segment_visibility` in JSON
  (`visible`, `not-visible`, or `unprobed` for an endpoint on another host, without
  data-sharing in its QoS, or where there is no `/dev/shm`), and in the web viewer's
  endpoint panel ([#163](https://github.com/atinfinity/fastdds_transport_viz/issues/163)).

For a pair reported this way, `--advise` gives the remedy: put both nodes in one IPC
namespace (`ipc: host`), or disable SHM on one side so that UDPv4 is selected, and
data-sharing as well for a data-sharing pair (`data_sharing` OFF in its QoS profile).

When neither can be told, for example with the tool in a third IPC namespace and
different port numbers on the two sides, the pair stays `SHM` (or `DATA_SHARING`), and
`shm-not-visible` on the shared-memory line is the only hint. The node names of both sides
are still shown: the tool reads them over UDP (see "Node names and the tool's own
footprint" above, [#112](https://github.com/atinfinity/fastdds_transport_viz/issues/112)).

With `--stats` the writer's SHM traffic on such a pair is expected (it writes into the
port file in its own `/dev/shm`; a data-sharing writer still sends heartbeats), so the pair
stays `NONE`. Only a proven delivery adds
`shm-ipc-namespace-split-but-delivered`, since it contradicts the split. So do non-SHM
packets during the observation when both endpoints announce SHM: Fast DDS sends same-host
traffic between them over SHM only, and the pair gets
`shm-ipc-namespace-split-but-non-shm-traffic` ([#111](https://github.com/atinfinity/fastdds_transport_viz/issues/111)).
Both warnings keep the verdict and ask for a report. A data-sharing pair without SHM on one
side is not flagged: the statistics are per participant, and the other endpoints of the two
nodes legitimately talk over UDP. The statistics
themselves are not lost across IPC namespaces: the tool's statistics readers announce the
participant's UDP (or TCP) locators but no SHM locator, so a same-host writer sends its
statistics over the network stack wherever the tool runs ([#106](https://github.com/atinfinity/fastdds_transport_viz/issues/106)).

## Docker and Kubernetes configurations

Which of the [rules](#reason-codes) applies to two containers depends on two things only: whether they share a network namespace (the host id Fast DDS derives from the IPv4 interfaces is then the same, see [Hosts and addresses](#hosts-and-addresses)) and whether they share `/dev/shm` (see [Split IPC namespaces](#split-ipc-namespaces)). Where the nodes share a network namespace (D1, D4-D7) the tool ran in it; in D2 and D3 the nodes share none, so it ran in a container of its own on the bridge network (with `--ipc host` in D3). The Docker rows are measured with `talker` and `listener` of `demo_nodes_cpp`; the rows marked 2026-12-11 are on x86_64 with Fast DDS 2.14.7 (Jazzy image) and `ROS_DOMAIN_ID=77`, and every Docker row is listed in the [verification log](verification-log.md#verification-results).

| # | Configuration | Network ns | `/dev/shm` | Transport | Code | Basis |
|---|---|---|---|---|---|---|
| D1 | both nodes in one container | shared | shared | `SHM` | `same-host-guid` | measured 2026-12-11 |
| D2 | two containers, defaults (bridge network, own IPC namespace each) | separate | separate | `UDPv4` | `different-host` | measured 2026-09-05 (`multi_container`) |
| D3 | two containers on a bridge network, `--ipc=host` on both | separate | shared | `UDPv4`, `shm-not-visible` as a note | (reason code not recorded) | measured 2026-12-11 |
| D4 | `--network=host` on both, own IPC namespace each | shared | separate | `NONE`, every sample lost | `shm-ipc-namespace-split` | measured 2026-09-13 (`hostnet_split_shm`) |
| D5 | `--network=host --ipc=host` on both | shared | shared | `SHM` | `same-host-guid` | measured 2026-09-05 (`hostnet_shm`) |
| D6 | the second container with `--network=container:A --ipc=container:A` | shared | shared | `SHM` | `same-host-guid` | measured 2026-12-11 |
| D7 | the second container with `--network=container:A` only | shared | separate | `NONE`, the listener logged nothing | `shm-ipc-namespace-split` (with `shm-port-collision` and `shm-reader-port-not-visible`), and `shm-not-visible` as a note | measured 2026-12-11 |

D3 shows that a shared `/dev/shm` does not make shared memory: with separate network namespaces the host ids differ, so Fast DDS does not choose SHM and the pair runs over UDP. The `shm-not-visible` note of D3 follows from the same difference: the tool, in a network namespace of its own, has another host id than the nodes, and the visibility rule does not treat their `/dev/shm` as the one it sees. D7 is the split of D4 with a shared host id reached another way.

The Kubernetes rows are **predicted, not measured**: nothing was run on a cluster. Each is the Docker row it corresponds to, under assumptions that come from general knowledge of the container runtimes and were not checked here: (a) the containers of one Pod share one network namespace and one IPC namespace, and containerd and CRI-O mount the `/dev/shm` of the Pod sandbox into each of them; (b) `hostIPC: true` gives a container the `/dev/shm` of the node; (c) whether two Pods find each other at all depends on the CNI, and was not checked (the table is about what happens once they have discovered each other); (d) Pods on different nodes are like two hosts and are not covered.

| # | Configuration (same node) | Predicted | Like |
|---|---|---|---|
| K1 | two containers of one Pod | `SHM` | D6 |
| K2 | two Pods, defaults | `UDPv4` | D2 |
| K3 | two Pods, `hostIPC: true` on both and nothing else | `UDPv4` | D3 |
| K4 | two Pods, `hostNetwork: true` on both and nothing else | `NONE` | D4 |
| K5 | two Pods, `hostNetwork: true` and `hostIPC: true` on both | `SHM` | D5 |

## Kernel counters of the host

After the shared memory a run ends with one line about the kernel's network counters
([#252](https://github.com/atinfinity/fastdds_transport_viz/issues/252)): datagrams the kernel drops before Fast DDS sees them appear in no DDS statistic.

```
host: this network namespace over 6.0 s: UDP receive-buffer drops 977 (IPv6 0), send-buffer errors 0 (IPv6 0), failed IP reassemblies 0 (IPv6 0) | net.core.rmem_max 4194304 | sockets of 3 of 3 participant(s) checked
  !udp-receive-buffer-overflow: /large_array_sub lost at least 977 datagram(s) on UDPv4 port 7411
```

- **What is counted** is the change of `/proc/net/snmp` and `/proc/net/snmp6` during the
  time the line names: receive-buffer drops (`RcvbufErrors`), send-buffer errors
  (`SndbufErrors`) and failed IP reassemblies (`ReasmFails`). These are the counters of the
  **network namespace the tool runs in, of every program in it**: a fact about the host, no
  finding about DDS. `n/a` is unknown (unreadable, or the counter went backwards), never 0.
  Without IPv6 its counters are left out; with `host-counters-unreadable` every unknown one
  is written.
  `net.core.rmem_max` is the cap of a requested receive buffer; the tool does not know the
  size a socket has. `profile requests receive 8388608 > rmem_max 4194304` follows it when
  the profile asks for more than the kernel allows (`socket-buffer-too-small`, below), and
  `unknown in the profile's interface whitelist: 10.9.9.9, entry 3 of 3` when an entry of its
  interface whitelist is on no interface here (`interface-whitelist-unknown`, below). With
  `--stats`, `UDP datagrams in many IP fragments: 1 pair(s), the most about 64000 B in 44 IP
  fragments at MTU 1500` follows when a writer here sends datagrams the kernel splits into 8
  or more IP fragments (`udp-fragmentation-heavy`, below). `interfaces that carry multicast:
  0` follows when the tool relies on multicast to find other hosts, sees none, and no
  interface that is up has the flag (`multicast-unavailable`, below).
- **The window** is the observation in a one-shot run (`list`, `doctor`, `check`, `advise`,
  `--observe`), and with `--watch`, also as JSON Lines, so in a recording and in the web
  viewer's live stream, the last ten seconds or a little more; less in the first frames, and
  the time since the last frame when `--interval` is longer.
- **`udp-receive-buffer-overflow`** (warning) is the only finding that names a node. The
  kernel counts drops per socket (`/proc/net/udp`, `/proc/net/udp6`), and the tool lays them
  to a participant only when that is proven: it has the tool's host id, every UDP unicast
  address it announces (of its endpoints and of discovery) is an address of this namespace,
  the namespace has another address than loopback, exactly one participant announces the
  port, exactly one socket here has it, the same one at both ends of the window, and it is
  not the tool's own. The socket also drops datagrams for other reasons (a wrong checksum),
  so every datagram of the namespace dropped for another reason is subtracted: "at least".
  The nodes are those of the participant; they share its sockets. `--topic` and `--node` do
  not filter this line.
- **checked** participants are those all of whose announced UDP unicast ports meet these
  conditions: with no warning, none of those sockets dropped anything. The others are
  *unchecked*, which says nothing about them. That is every participant without an announced
  UDP address (it may be SHM-only) or, below Fast DDS 2.10, with SHM, as that hides the
  endpoints' UDP ports on the same host (a UDP-only participant is seen there too), in
  another container with a network namespace of its own, started or ended during the window,
  or with drops that are not provably overflows. A container of the same host id
  whose ports are announced with the loopback address only is told from a node of this
  namespace by its port number alone; run the tool in the namespace of the nodes.
- **Not seen**: the multicast sockets (port 7400 + 250 x domain is shared by every
  participant), TCP, and any participant on another host id: run the tool there. A process
  that is stopped or too busy to answer discovery before the tool starts is not discovered.
- **`socket-buffer-too-small`** (warning): the default participant profile of the tool's
  environment (`FASTRTPS_DEFAULT_PROFILES_FILE` on Humble and Jazzy (Fast DDS 2.x),
  `FASTDDS_DEFAULT_PROFILES_FILE` on Kilted and later (Fast DDS 3.x), where the old name is
  also read only while rmw_fastrtps_cpp is older than 9.6.3; Jazzy's 2.14 ignores the
  `FASTDDS_` name), read
  through Fast DDS, asks for a UDP socket buffer larger than the kernel allows: the
  `receiveBufferSize` of a UDP transport descriptor (of the built-in UDPv4 transport,
  `listen_socket_buffer_size`) above `net.core.rmem_max`, or its `sendBufferSize`
  (`send_socket_buffer_size`) above `net.core.wmem_max`. The kernel caps the request without
  an error, so the sockets get less than the profile says. 0 asks for the kernel's default
  and is never a finding; an unreadable maximum is none either. The largest value among the
  profile's UDP transports is compared. It is proven for the tool's participant only: a node
  started with another profile, or in another environment, is not seen.
  `FASTDDS_BUILTIN_TRANSPORTS` (such as `LARGE_DATA?sockets_size=...`) is applied when a
  participant is created, not to the profile, so its socket sizes are not compared. The
  kernel doubles the capped value for its own bookkeeping, so `ss -m` shows twice `rmem_max`
  (`rb8388608` for 4194304): compare that with twice the request. The fix: `sysctl -w
  net.core.rmem_max=<bytes>` (`net.core.wmem_max` for a send buffer) up to the request, kept
  in a file of `/etc/sysctl.d`, or a lower value in the profile. It changes the exit code of
  `doctor`, as every warning does.
- **`interface-whitelist-unknown`** (warning): an entry of the interface whitelist of a UDP
  transport of the same default profile (its `interfaces`/`allowlist` on Fast DDS 2.14 and
  later when it has one, which makes Fast DDS ignore its `interfaceWhiteList`; else its
  `interfaceWhiteList`) is on no interface of the tool's network namespace that Fast DDS
  would use: an interface counts only when it is running (`IFF_RUNNING`) and has an address
  of the transport's family, as Fast DDS lists them, so an interface that is down or has no
  address is unknown, and an IPv6 address in the whitelist of a UDPv4 transport (or the
  reverse) is too. The entry is neither such an address, compared as text the way Fast DDS
  compares it (`getnameinfo`; an IPv6 address up to its `%`, so `0:0:0:0:0:0:0:1` is not
  `::1`), nor, on Fast DDS 2.13 and later, the name of such an interface. Fast DDS
  leaves such an entry out, and with no entry left it logs `All whitelist interfaces were
  filtered out` and the transport has no interface to send on. **Humble's Fast DDS 2.6
  compares addresses only**: a name such as `lo` or `eth0` is never matched there, so the
  tool counts every name as unknown below 2.13 (measured: a talker and listener whose only
  transport whitelists `lo` hear nothing on Humble, and every sample on Jazzy and Lyrical).
  An unknown address is printed as it is; an unknown name is printed only by its position
  (`entry 3 of 3`), as the tool names no interface. Each entry is counted once per family,
  in the order of the transports. The interfaces are read once, when the tool starts, as the
  profile is and as Fast DDS filters a whitelist once, when it creates the transport. It is
  proven for the tool's participant only, at that moment: an interface that comes up later, or a node with another profile or in another
  namespace, is not seen. The fix: correct the entry to an address (or, on 2.13 and later,
  a name) of an interface of this host (`ip -brief address`), or start the nodes after the
  interface is up. TCP transports, `blocklist` entries and the `netmask_filter` of an
  `allowlist` entry are not checked.
- **`udp-fragmentation-heavy`** (information, `--stats` only): a writer with the tool's host
  id sends UDP datagrams to a reader on another host that Linux splits into 8 or more IP
  fragments. One lost fragment loses the whole datagram: with `BEST_EFFORT` the sample is
  lost, with `RELIABLE` the datagram is sent again. **The size is a mean, "about"**: the
  pair's bytes to the reader's remote UDP unicast locators (`RTPS_SENT`) over the DATA and
  DATA_FRAG submessages of the writer (`DATA_COUNT`). It is not the size of a sample: a
  sample above `maxMessageSize` is several DATA_FRAG submessages. A datagram carries at least
  one submessage, and Fast DDS packs several into one up to `maxMessageSize`, so the mean
  is at most that of a datagram. It is lower still when the writer has other readers:
  `DATA_COUNT` counts every destination locator of every submessage, those of SHM and
  loopback too. **So the tool can miss a writer that does fragment** (a false negative);
  what it reports, it underestimates. The other way, `RTPS_SENT` counts the whole
  participant to that locator, so another writer of the same participant to the same reader
  participant adds its bytes; a mean above the largest UDP payload (65507 bytes over IPv4,
  65527 over IPv6) cannot be one datagram of the pair and gives no row, but a smaller writer
  beside a large one can still be shown too large. The MTU is that of the route to the
  reader's locator, with a path MTU the kernel has learned: the tool connects a UDP socket
  to the locator, which sends nothing, and asks the kernel (`IP_MTU`, `IPV6_MTU`), the
  size Linux fragments that socket's datagrams at. No interface is named. A smaller MTU
  further along that the kernel has not learned fragments again. A destination of this host
  goes over loopback and is no finding; the address of a container on a Docker bridge of
  this host is another host's for the tool, as its datagrams leave by the bridge at its MTU
  and are fragmented as on a wire. A multicast locator, a pair without a route, or a writer
  on another host (run the tool there) is not looked at. The fragments are Linux's: one
  datagram up to the MTU less 28 bytes (IPv4; 48 over IPv6), else 1480 bytes of the UDP
  datagram per fragment at MTU 1500 (1448 over IPv6). It never changes the exit code of
  `doctor`. The fix: let Fast DDS fragment instead of IP, the property
  `fastdds.max_message_size` of the writer's participant of at most the MTU less 28 bytes (48
  over IPv6); or `RELIABLE`; or one larger MTU along the whole path. The property bounds what
  the participant sends only; a `maxMessageSize` of a transport descriptor also sizes the
  receive buffers, so datagrams larger than it are cut short on arrival.
- **`multicast-unavailable`** (information): the tool discovers by `SIMPLE` discovery, which
  finds the participants of other hosts by multicast (239.255.0.1); it sees no participant
  with another host id; and of the network interfaces of this host that are up and running,
  loopback aside, there is at least one and none has the `MULTICAST` flag (`IFF_MULTICAST`,
  as `ip link` shows it): a tunnel or VPN interface (WireGuard, `tun`), or one whose flag was
  turned off. **It is a sign, not a proof.** The flag is what the interface says of itself;
  Linux does not look at it when an IPv4 socket joins a group or sends to one, so Fast DDS
  still tries. A host that has no other host to find looks the same, and a network can drop
  multicast with the flag set (many Wi-Fi access points), which the tool cannot see. It is
  not reported with a Discovery Server, nor when the default participant profile of the
  tool's environment names initial peers (`initialPeersList`) or a discovery protocol other
  than `SIMPLE`, nor when the environment names peers or keeps discovery on this host. The
  environment is read as `rcl` and `rmw_fastrtps` of the tool's distribution read it for a
  node: on Humble only `ROS_LOCALHOST_ONLY=1` counts (`ROS_STATIC_PEERS` and
  `ROS_AUTOMATIC_DISCOVERY_RANGE` do not exist there); on Jazzy `ROS_LOCALHOST_ONLY=1`, a
  range of `LOCALHOST` or `OFF` (a value `rcl` does not know, such as `localhost`, is
  `LOCALHOST` for it), and `ROS_STATIC_PEERS` with the range `SUBNET` or unset, as
  `SYSTEM_DEFAULT` does not add the peers; on Kilted and Lyrical the same without
  `ROS_LOCALHOST_ONLY`, which is no longer read. A host with
  loopback only (a container started with `--network none`) is no finding: there is no other
  host to reach, and the nodes of one host find each other all the same. A missing route to
  239.255.0.1 is not looked at either: Fast DDS names the interface on every multicast
  socket, and Linux then sends without a route. It never changes the exit code of `doctor`.
  The fix: name the other hosts or use a Discovery Server
  ([When discovery is the load](pitfalls.md#when-discovery-is-the-load) has both), or, if
  the interface does carry multicast, `ip link set <interface> multicast on`: the kernel
  hands a change of the flag to the device's driver, whose receive filter may depend on it,
  and the code no longer fires.
- **`ip-reassembly-failed`** (information): the kernel gave up reassembling a fragmented
  datagram in the namespace. It may not be DDS traffic, so it never changes the exit code of
  `doctor`.
- **`host-counters-unreadable`** (information): an IPv4 counter or `/proc/net/udp` could not
  be read (a container without `/proc`, macOS), or a counter went backwards.

In JSON the same data is the `host` object; a document without it says nothing (an earlier
version). It names no network interface. Its `profile` is what the profile of the tool's
environment asks of the transports (`receive_buffer_bytes`, `send_buffer_bytes`,
`max_message_bytes`, `shm_segment_bytes`, each the largest among the profile's transports of
that kind, null without one; `max_message_bytes` is the property `fastdds.max_message_size`
where the profile sets one that is smaller, as that is what the participant then sends; `whitelist_entries`, the number of distinct whitelist entries
(per family) of its UDP transports, null without one; `whitelist_unknown`, the entries on no interface
here as `{"position": 3, "address": null}`, the address of an address entry and null for a
name, null when the interfaces could not be listed), and null without a profile, or with one
that leaves the transports as Fast DDS builds them in; documents of earlier versions do not
have it, or not its `whitelist_*` keys. Its `fragmentation` lists the pairs whose datagrams
leave in two or more IP fragments as `{"writer_guid", "reader_guid", "mtu", "sample_bytes",
"ip_fragments"}`, the MTU of the route without an interface's name; `[]` for none, null
without `--stats`, absent in documents of earlier versions. Its `multicast_interfaces` is
the number of interfaces that are up and running, not loopback, and have the `MULTICAST`
flag, counted and never named; null when the interfaces could not be listed, absent in
documents of earlier versions. Commands that read a document (`diff`, `whatif`, and `check`,
`doctor` or `advise` with a file) use its `host` object and never the counters of the machine
they run on. `check` refuses the seven codes in `forbid_codes`, like every code that is on no
pair.

Outputs elsewhere in these pages that were captured before this line existed do not show it.

## Discovery load

The next line says how much there is to discover and, with `--stats`, the metatraffic it
costs ([#253](https://github.com/atinfinity/fastdds_transport_viz/issues/253)); in JSON it is the `discovery_load` object:

```
discovery: 2 participants (SIMPLE) in 2 processes on 1 host, 2 pairs, 58 endpoints | metatraffic 979 B/s (multicast 588 B/s), to this tool 783 B/s, other 242 B/s over 8.0 s
```

- **What is counted** are the discovered participants, their processes and hosts (both from
  the GUID prefix; left out, `null` in JSON, when a prefix does not carry them: a custom one,
  another vendor's), the discovery protocols they announced, and all of their endpoints,
  whatever `--topic`, `--node` or `--all` show. **The tool's own participants are in none of
  these numbers**; `own_participants` counts them.
- **pairs** (`participant_pairs`) is arithmetic, not a measurement: n x (n - 1) for the n
  `SIMPLE` participants, each of which discovers each other one. Clients of a Discovery
  Server are not in it.
- **metatraffic** (SPDP, EDP, liveliness, type lookup; the counters do not tell one from the
  other) is what the participants say they **sent** (`RTPS_SENT`) to metatraffic
  locators during the observation, divided by its length, so statistics must be
  [enabled on the nodes](statistics.md#enabling-statistics-on-the-observed-nodes). What
  arrived is not measured: a multicast packet counts once whoever receives it. Metatraffic
  locators are those the participants announce and `239.255.0.1` at the tool's own
  multicast port of discovery (from its port parameters; 7400 + 250 x domain by default),
  which Fast DDS does not announce by default. The multicast part also reaches the tool.
- **to this tool** is metatraffic sent by unicast to the tool's own participants. It is there
  because the tool runs, with one exception: with `LOCALHOST`, static or initial peers the nodes
  announce themselves to a fixed row of ports, and those of the tool may be among them whether
  it runs or not. A UDP port the tool's process listens on tells them.
- **other** is everything else: user data, the statistics topics that only the tool makes
  the nodes send, and whatever cannot be told apart, because one locator is used for both
  (TCP) or no participant announced it (the address of a static or initial peer, a
  shared-memory port, which is never announced for metatraffic).
- **at least** (`lower_bound`) marks numbers that are known to be possibly too low: not every
  participant reports (`N of M reporting`), one reports exactly the
  [10 locators](statistics.md#pitfall-the-10-instance-limit) its writer is limited to,
  statistics samples were lost, or packets went to a destination that cannot be told. A
  number without it can still miss what a node sent before its first sample arrived.
- **With `--watch`** it covers everything since the start, not the last seconds as the `host:`
  line does, and tells destinations by the participants that are there now: when a node
  leaves, what was sent to it moves to **other**, and the line may say **at least** from then on.
- **Not measured** without statistics in the nodes, and never on Humble (`traffic` is `null`):
  with `--stats` the line then says so. Not measured is never 0.

Three codes are about it. The first is **`discovery-participants-high`** (warning): 40 or more participants use
`SIMPLE` discovery, the tool's own not counted. It is a line under the `discovery:` line, in
`discovery_load.warnings` of the document, a finding of `doctor` (exit status 1) with its
fix, and a problem of the environment in the web viewer:

```
discovery: 40 participants (SIMPLE) in 40 processes on 1 host, 1560 pairs, 820 endpoints
  !discovery-participants-high: 40 or more SIMPLE participants, each discovers every other one
```

The 40 are from the [scale verification](development.md#scale-verification)
([#74](https://github.com/atinfinity/fastdds_transport_viz/issues/74), the "Scale results" of
the [verification log](verification-log.md)). Its synthetic systems have 10, 20 and 40
processes of one node each, with 100, 500 and 1000 topics, on one host with 8 CPUs. A
participant that has just started has to discover all the others before it can do its work,
and the tool is such a participant: with 40 processes it finished within 3 s, its default
`--timeout` at the time, on
none of Humble, Jazzy, Kilted and Lyrical (3.0 to 3.1 s, the timeout; on Kilted it saw 37 of
the 40 participants). With 20 it finished on Jazzy (1.4 to 2.5 s) and, in all runs but one, not on Lyrical (3.0 s).
So 40 is the smallest size at which it ran into the timeout on every distribution measured,
not the smallest at which it did on one. The default is 6 s now
([#405](https://github.com/atinfinity/fastdds_transport_viz/issues/405)), and the sizes were
not measured again with it: the 40 stand for discovery that takes more than 3 s, not for a run
of the tool that times out.
What this does not say:

- it is **a sign, not a proof**: nothing is measured for it, and a system of 40 participants
  can work well. The rungs differ in their topics too, so the number of participants alone
  was not measured, and one host is not a network;
- it counts what the tool discovered: with a short `--timeout` it can see fewer than there are;
- clients of a Discovery Server and participants that do not announce their type are not
  counted: they do not discover each other one by one.

The second is **`discovery-traffic-dominant`** (information), with `--stats` only: the
participants sent **more metatraffic than everything else together**, and **10 kB/s of it or
more**. It is a line under the `discovery:` line and in `discovery_load.warnings` as well, a
note in the simple view and an information of the environment in the web viewer, and it
never changes the exit status of `doctor`:

```
discovery: 12 participants (SIMPLE) in 12 processes on 1 host, 132 pairs, 300 endpoints | metatraffic 26.6 kB/s (multicast 1.44 kB/s), to this tool 14.1 kB/s, other 5.28 kB/s over 8.0 s
  !discovery-traffic-dominant: more metatraffic than everything else the nodes sent, 10 kB/s or more
```

(12 `scale_load` processes that publish 20 topics once in 20 s, in a Jazzy container; the run
is in [Common pitfalls](pitfalls.md#when-discovery-is-the-load).)

- **What is compared** are two numbers of the line: **metatraffic** (multicast and unicast)
  against **other**. **to this tool** is on neither side: it is there because the tool runs.
- **More than everything else** needs no threshold: it is what "dominant" means. **other** is
  the user data and more (the statistics topics the tool asks for, destinations that cannot be
  told), so it can only be too high for this, and the code is rather said too seldom than too
  often.
- **The 10 kB/s are a floor, not a limit.** On an idle system metatraffic is always most of
  the traffic, so without a floor two nodes that say nothing would have the code. The floor is a choice:
  it is above every observation of the two demo nodes in the tables of
  [When discovery is the load](pitfalls.md#when-discovery-is-the-load) (152 B/s to 7.76 kB/s,
  whatever the discovery settings). Nothing was measured that says less is harmless or more
  is harmful, and a system with more participants that sends next to nothing is above it: the
  12 processes of the example.
- **Never on a lower bound.** When the line says **at least**, either number may be too low,
  and which is the larger one is not known: no code. Nor is there one without a measurement.
- **It says what the traffic is made of, not that something is wrong**, which is why it is an
  information. The 12 processes of the example had the code one second after their start and
  still more than a minute later, on Jazzy and on Lyrical; the same 12 publishing at 10 Hz
  sent about as much metatraffic and did not have it. A system that sends little data by
  design keeps the code and can be fine with it. What a one-shot run right after the start
  sees of the discovery of the start was not told apart in these runs, and the tool takes
  part in what it measures.
- It is said whatever the discovery protocol: clients of a Discovery Server send metatraffic too.

The third is **`discovery-multicast-over-wifi`** (information), with or without `--stats`: a
participant of this host uses multicast discovery, and the socket of its discovery
traffic is bound to a wireless interface. It is in the same places as the second and does
not change the exit status of `doctor` either. The line has this form (the line of
`-v` was not recorded; the run that had the code is below):

```
discovery: 2 participants (SIMPLE) in 2 processes on 1 host, 2 pairs, 58 endpoints
  !discovery-multicast-over-wifi: SIMPLE participants of this host use multicast discovery on a Wi-Fi interface
```

- **Why it is worth a line.** A participant with `SIMPLE` discovery sends its announcements
  to `239.255.0.1`, out of every interface it uses, also when every node is on this host. On
  Wi-Fi, multicast is commonly sent at a low rate and without retransmission, and some
  access points do not forward it, so discovery between hosts can be slow or incomplete there.
- **What has to be true**, all of it, for one participant that is not the tool's own: it
  announces `SIMPLE`; its host id is the tool's; a UDP socket that is not the tool's own, on
  its unicast discovery port, is bound to the IPv4 address of a wireless interface, or to
  every address (`0.0.0.0`, the default of Fast DDS) while a wireless interface exists; and
  a socket that is not the tool's listens on the tool's own multicast port of discovery
  (from its port parameters; 7400 + 250 x domain by default), bound to every address or to a
  group address (or the participant announces a UDPv4 multicast locator for discovery, which
  Fast DDS does not do by default); a socket bound to every address is not counted when the
  group check below vetoes it. The sockets are those of `/proc/net/udp`. An interface
  counts when it is up and running, is not loopback, has the `MULTICAST` flag and an IPv4
  address, and the kernel calls it wireless: `/sys/class/net/<interface>/wireless` or
  `phy80211` exists. The same is checked for a UDPv6 unicast locator, each family with its
  own sockets and addresses: the sockets of `/proc/net/udp6`, every address `::`, a group
  address in `ff00::/8`, a UDPv6 multicast locator, and an interface with an IPv6 address.
- **The group check is a veto.** A socket bound to every address need not be in the group
  (a plain UDP socket, or a participant that only listens by unicast and is bound there).
  When `/proc/net/igmp` (`/proc/net/igmp6` for UDPv6) can be read and parsed, lists every
  wireless interface counted above, and none of them has joined `239.255.0.1`
  (`ff1e::ffff:efff:1`), such a socket is not counted. The check can only take the code
  away: a socket bound to a group address and an announced multicast locator count as
  before, and a table that cannot be read or parsed, or lacks one of the interfaces, changes
  nothing. The table says which groups an interface has joined, not which socket joined
  them, so the tool's own memberships count too: for UDPv4 the check works only when the tool
  has not joined the group on the Wi-Fi interface, such as with
  `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` (Jazzy and later; on Jazzy also
  `ROS_LOCALHOST_ONLY=1`), a profile whose interface whitelist leaves that interface out, or
  a profile without a multicast locator for discovery (`config/unicast_discovery.xml`). In a
  default run the tool's own two participants have joined `239.255.0.1` there, and for UDPv4
  the check changes nothing; they do not use UDPv6 by default, so for UDPv6 it applies. The
  tool does not subtract its own memberships: the table has no socket owner, and subtracting
  by a count could take away a true code.
- **Why not the tool's own sockets.** Fast DDS binds a unicast port without address reuse, so
  a participant of the tool's network namespace never has its unicast discovery port in a
  socket of the tool's (with interface whitelists both may hold the same number on different
  addresses, each in a socket of its own, and the participant's still counts). A participant
  with the tool's host id announced on a port that only the tool holds is not in this
  namespace: it is in another network namespace with the same IPv4 addresses, or on a host
  whose host id collides with the tool's ([Hosts and addresses](#hosts-and-addresses)). Its
  announced address does not tell which, as Fast DDS may rewrite it to `127.0.0.1`, and its
  socket cannot be read here. What remains: when another process of this namespace holds the
  same port number, the participant still matches.
- **It sees who listens, not who sends.** A participant with the default settings both
  sends its announcements to the group and listens there, and one with
  `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` does neither, so the listening socket stands
  for the sending. It is not tied to a participant: the port is shared by every process of
  the domain on this host, of any DDS vendor.
- **Why the socket and not the announced address.** Fast DDS rewrites the unicast addresses
  of a participant of the same host to `127.0.0.1` in what the tool receives, so the
  announced address cannot be compared with the address of the interface. The port can.
- **It never guesses.** When the interfaces, `/sys`, `/proc/net/udp` or the tool's own
  sockets cannot be read, or the kernel does not say whether one of the interfaces is
  wireless, the code is not said. A `/proc/net/udp6` that cannot be read is taken as no
  IPv6 on the host, and the kernel not saying it of an interface with IPv6 addresses only
  leaves IPv6 unknown: only the UDPv6 part is then not said.
  `--json` has no field for it besides the code, and no interface is named.
- **What it does not see.** Participants of other hosts (their interfaces are unknown here);
  a container with its own network namespace, where the interface is virtual whatever is
  behind it; and the initial peers of a participant, which are not announced. A
  participant with an interface whitelist that leaves the wireless interface out is bound
  elsewhere and does not have the code, and neither has one with
  `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` alone, which opens no socket on the multicast port.
  The listening socket is not tied to a participant: next to a default participant a
  `LOCALHOST` one meets the conditions as well, and with only `LOCALHOST` nodes a plain UDP
  socket of another process on the multicast port gave the code, a false report
  ([measured](pitfalls.md#when-discovery-is-the-load)); the group check above takes it away
  when the tool runs with `LOCALHOST` too
  ([measured](verification-log.md#verification-results), 2026-12-08).
  **The shipped `config/unicast_discovery.xml` is a blind spot**: its participants do not
  listen on that port either, so the code goes away, while with the default range they still
  send their announcements to the group
  ([measured](pitfalls.md#when-discovery-is-the-load)).
- **A sign, not a proof, and not a measurement.** Nothing is measured on the wireless link,
  and a Wi-Fi network on which multicast discovery works well keeps the code. On a host
  with another interface up besides the Wi-Fi one, a participant with the default settings
  announces the addresses of both and has the code (measured with the Docker bridge and with
  a wired interface as the other one).
- **Every system with the default settings has it on a host whose Wi-Fi is up,** when the tool runs in that host's network. That is
  what the conditions come to: the default sockets are bound to every address, and the
  default participant listens on the multicast port. The code then says where discovery
  goes, not that something is wrong, and it changes nothing when discovery works: `doctor`
  ends as it would without it.
- **How it was checked.** With saved socket and group tables and a fake `/sys` in the unit
  tests. The bound addresses and the multicast port the rule relies on were read in
  containers that have only `lo`
  ([verification log](verification-log.md#verification-results)). One run on a host whose
  Wi-Fi interface was up had the code: the demo talker and listener with the default
  settings, on Jazzy with the host's network (the row of 2026-12-04 in the log). It was a
  single host: nothing was sent to a second one, and nothing was measured on the link.
  Later runs on a Wi-Fi-only host and between two hosts on one Wi-Fi network are
  [summarised with the remedies](pitfalls.md#when-discovery-is-the-load).
  Whose socket listens, a host with mixed settings, several interfaces and IPv6 were checked
  on 2026-12-05, and IPv6 discovery that works between hosts on 2026-12-07
  ([summarised in the same section](pitfalls.md#when-discovery-is-the-load)): there the code
  was missed, as the rule read `/proc/net/udp` only. With the UDPv6 part, added after that
  run, the same setup gave the code. A host whose wired and Wi-Fi interfaces are both up was
  checked on 2026-12-08 ([same section](pitfalls.md#when-discovery-is-the-load)), and so
  was a participant in another network namespace with a host id of its own ([#387](https://github.com/atinfinity/fastdds_transport_viz/issues/387)): Fast DDS 2.14.6 and 3.6.2 derive
  the host id from the IPv4 addresses of the running interfaces other than loopback (127.1
  when there are none), so a participant in another namespace has the tool's host id only when its namespace
  has the same addresses, which was not tried. A talker on the default Docker bridge got
  another host id on Jazzy and on Lyrical, announced its bridge address on Lyrical, and the
  code was not said
  ([verification log](verification-log.md#verification-results)).
  IPv6 discovery between hosts and the blind spot of `config/unicast_discovery.xml` were
  checked on 2026-12-07 ([same section](pitfalls.md#when-discovery-is-the-load)). A participant with a custom `portBase` or `domainIDGain`
  gets the code when the tool runs with the same port parameters, which it needs to discover
  the participant by multicast; this was checked on 2026-12-08 ([verification
  log](verification-log.md#verification-results)). A participant found only through initial
  peers, with other port parameters than the tool's, is not covered: it gets the code only
  when something else on the host listens on the tool's port, or when it announces a
  multicast locator for discovery.

`diff` does not compare the line (it shows the line of the second document, like the two lines above it)
and `/metrics` does not have it. What can be done about it is in
[Common pitfalls](pitfalls.md#when-discovery-is-the-load). A document of an earlier version has
no such line, and neither has output elsewhere in these pages that was captured before it existed.

## Watch mode

`--watch` re-observes and re-renders every `--interval` seconds. On a terminal it uses the
alternate screen buffer (no flicker, restored on exit), truncates lines to the terminal
width, scrolls what is longer than the terminal, and highlights what changed since the
previously rendered frame:

| Mark | Meaning |
|---|---|
| `+` (green) | pair appeared |
| `~` (yellow) | transport, confidence, measured transport, selected locator, measured locators or warnings changed |
| `-` (dim) | pair disappeared; the row is kept as a dimmed ghost |

Every mark stays for three frames after the change, then the row returns to normal
(ghost rows are dropped).

A topic row carries the mark of its pairs; a `changes:` summary line follows the table.
One frame, right after a new listener appeared (`+`, and `changes: +1 pair`); the UDP listener
went away a frame earlier, and its row is still there as a ghost (`-`):

![watch frame](images/example-watch.svg)

Keys while watching: `q` quit, `p` pause/resume (changes made while paused are
highlighted on resume), `v` toggle pair rows, `e` toggle the reason-code legend, `a` cycle
`--all`, `--all --no-fold` and off, `l` toggle `--locators`, `f` toggle `--advise` (the fixes), `?` help (any key
closes it). Unless both stdin and stdout are a terminal the frames are printed one after
another (without escape sequences, unless `--color always`); with `--json` every frame is one JSON Lines document that additionally
carries a `changes` object (`added_pairs`, `removed_pairs`, `changed_pairs` with
`from`/`to`).

When the frame has more lines than the terminal, the rows scroll, and after them the legend
of `e`: arrow keys or `j` `k` by one line, Space or PgDn and `b` or PgUp by one page, `g` or
Home and `G` or End to the ends. The title, the column header and the lines below the table
stay, and a line such as `rows 12-38 of 108   changed outside: 2 above, 1 below` says what is
in sight (one row is one line, so with `v` the pair lines count too) and how many rows with a
mark are not. The view stays on its topic from frame to frame, unless it is at the top, where
it stays at the top. Scrolling, the help and a resize of the window repaint the last frame,
also while paused: nothing is observed for them, and marks do not age. In a small window the
lines below the table are cut first (`… +2 lines`), so that three rows stay in sight.

Colors (`--color auto|always|never`, default `auto`, which honours `NO_COLOR`) apply to
the one-shot table as well: transports use the same palette as the web viewer,
errors are red and warnings yellow, and `NONE` is red when the pair has an error. On a terminal
the rows of both are shortened to its width, see
[The `REASON` column](cli.md#the-reason-column); in watch mode what is still too long is cut
at the edge.

![colored table](images/example-table.svg)

Both images are real output (`scripts/render_examples.sh` captures it with
`--color always`, the table on a terminal of 155 columns and the frame without a terminal, so it
is cut by the picture, and `scripts/ansi2svg.py` turns the ANSI colors into SVG).

## Comparing two snapshots

A common workflow is *change a profile or an environment variable, run again, see what
moved*. `transport_viz diff before.json after.json` (`ros2 transport diff`) runs the
comparison of watch mode on two saved `--json` documents, without a DDS participant:

```
ros2 transport list --json > before.json
# change the XML profile / FASTDDS_BUILTIN_TRANSPORTS / ..., restart the nodes
ros2 transport list --json > after.json
ros2 transport diff before.json after.json
```

The after snapshot is printed as a table with the mark column of `--watch`: `+` for a pair
that appeared, `~` for one whose transport, confidence, measured transport, selected
locator, measured locators or warnings changed, `-` for a pair that disappeared (a dimmed
ghost row with the labels it had before; a topic that disappeared entirely gets a ghost
topic row). The `changes:` summary line follows the table, and the view options of a
one-shot run apply to both documents before the comparison: `--topic`, `--node`, `--all`
(without it services and raw DDS topics are left out, as when observing), `--no-fold`, `-v`,
`--explain`, `--locators`, `--advise`, `--color`, `--view`, `--wide`. The pair rows are part of the
[detailed view](cli.md#simple-and-detailed); the simple one marks the topic rows. `--changes-only`
keeps only the topics with a marked or removed pair. `--problems`, `--transport` and `--code`
apply after the comparison: they choose the rows, not what is compared
([Filtering the pairs](cli.md#filtering-the-pairs)), and so do `--sort` and `--top`
([Sorting the rows](cli.md#sorting-the-rows)).

**Matching pairs.** `--watch` matches a pair from one frame to the next by
`(topic, writer GUID, reader GUID)`. Between two runs the nodes are usually restarted, and
every restart gives their endpoints new GUIDs, so that key would report every pair as
removed and added again. `diff` therefore matches by `(topic, writer node, reader node)`
by default (`--key node`): a node with several writers or readers on one topic has them
matched in GUID order, and an endpoint without a ROS node name is matched by its GUID. For
the same reason the node key ignores the port numbers of the selected and measured
locators (a restart renumbers them: 7413, 7415, ... by participant id); their kinds and
addresses still count. `--key guid` gives the exact `--watch` semantics for two frames of
the same run.

**Exit status** follows `diff(1)`: 0 when nothing changed, 1 when something did, 2 on a
usage error, an unreadable file, a document of another `schema_version` or an invalid
one. A domain mismatch between the two documents is only a warning. One of the two
documents may be `-` (stdin); a JSON Lines file written by `--watch --json` counts by its
last document (a note on stderr says so).

**JSON.** With `--json` the output is the after document with the `changes` object of
`--watch --json` added: `added_pairs`, `removed_pairs` and `changed_pairs` (each pair key
carries `topic`, the GUIDs and `writer_node` / `reader_node`; `changed_pairs[].from`
also names the GUIDs the pair had in the before document), plus `key` (`node` or `guid`)
and `before` (`observed_at` and `domain` of the before document). `--changes-only` prunes
`topics` the same way as the table. The document validates against the schema, so
`jq .changes` extracts the bare comparison and the [web viewer](web-viewer.md#comparing-two-documents)
highlights it (it can also compare two documents itself).

## What-if: predicting a setting

The table says what the nodes do now. `transport_viz whatif` (`ros2 transport whatif`) says what
the decision rules give for a setting before anything is restarted. It reads one saved `--json`
document and creates no DDS participant:

```
$ ros2 transport list --json > talker.json
$ ros2 transport whatif talker.json --set 'builtin_transports=UDPv4@node=^/talker$' \
      --topic '^/(chatter|bounded)$' -v
what-if on talker.json (observed 2026-09-22T04:01:17Z, domain 0): predicted, not observed
  builtin_transports=UDPv4@node=^/talker$: 4 endpoints of 1 participant
measurements of the document are left out

   TOPIC     TYPE                 PUBS  SUBS  TRANSPORT            LATENCY  HZ  LOSS  REASON
       WRITER -> READER                                                  TRANSPORT      LATENCY  HZ  LOSS  REASON
   /bounded  std_msgs/msg/Int32   1     1     DATA_SHARING? x1     -            -     same-host-guid,datasharing-qos-enabled-both,datasharing-domain-ids-match,datasharing-unverified-by-traffic
       /bounded_pub@6dfc8fe8f981(199) -> /bounded_sub@6dfc8fe8f981(198)  DATA_SHARING?  -            -     same-host-guid,datasharing-qos-enabled-both,datasharing-domain-ids-match,datasharing-unverified-by-traffic
~  /chatter  std_msgs/msg/String  1     2     UDPv4 x1, UDPv4? x1  -            -     writer-no-shm-locator,reader-no-shm-locator,same-host-guid,datasharing-disabled-writer,common-udpv4-locator,whatif-setting
       /talker@6dfc8fe8f981(201) -> /listener_udp@6dfc8fe8f981(200)      UDPv4          -            -     writer-no-shm-locator,reader-no-shm-locator,same-host-guid,datasharing-disabled-writer,common-udpv4-locator
~      /talker@6dfc8fe8f981(201) -> /listener@6dfc8fe8f981(202)          UDPv4?         -            -     writer-no-shm-locator,same-host-guid,datasharing-disabled-writer,common-udpv4-locator,whatif-setting

changes: ~1 changed
```

(The document there is `web/sample/sample.json` of the repository, under the name `list --json`
was given; the `shared memory:` lines are left out.) The first lines say on which document it is and how many endpoints
each setting was applied to.

**Settings.** A `--set` is a key and a value, and after `@` the selectors:

| Setting | What it edits in each endpoint selected |
|---|---|
| `reliability=RELIABLE\|BEST_EFFORT` | the reliability of its QoS |
| `durability=VOLATILE\|TRANSIENT_LOCAL\|TRANSIENT\|PERSISTENT` | the durability of its QoS |
| `datasharing=off` | data-sharing is off |
| `builtin_transports=UDPv4` | the SHM locators of its whole participant are gone, the UDPv4 locators stay as announced; what `FASTDDS_BUILTIN_TRANSPORTS=UDPv4` does |

`@topic=REGEX` and `@node=REGEX` match as `--topic` and `--node` do (a node whose name is unknown never
matches), `@role=writer` or `@role=reader` takes one side; without a selector every endpoint of the document
gets the setting. A transport is set per participant, so `builtin_transports` takes `@node=` only, and
all nodes of a participant that is selected get it. Where two settings overlap, the last one wins. A
setting that selects nothing is an error. `@` separates the selectors: in a regex write `.` for it.
The companion topic of native buffers (`<topic>/_buf_cpu`) is a topic of its own, so a `@topic=` regex
must match it too.

**Refused settings.** Only what the document determines is predicted. `datasharing=auto` and `on`, the other
`builtin_transports` values, `ipc=`, `discovery_range=` and `move=` are refused with the reason: each needs
something nobody announced (whether the type and the history allow data-sharing, the locators
of a transport that is not there, who would discover whom). `builtin_transports=UDPv4` is also refused
for a participant with an endpoint that announces no UDPv4 locator (on Humble, Fast DDS 2.6
[hides it](#fast-dds-26-ros-2-humble) on one host) or one of UDPv6 or TCP.

**The comparison.** Both sides are predictions of the same endpoints: without the setting and with
it. Measurements say nothing of a setting that was not in effect, so they are left out of both and of the
output, and a pair that `--stats` had confirmed is `likely` (`?`) again if the rules alone
cannot be certain of it. A pair that moves
(transport, selected locator or warnings) is `likely` and carries `whatif-setting`; the others keep
those, though a reason of theirs may be one of the setting (`writer-no-shm-locator` of the
pair to `/listener_udp` above). Only the pairs of the document are decided, none is added
or removed: save it with `--all` and without filters to cover services and every pair. When
this version decides a pair differently from the document even without the setting (a document
of another version), a warning on stderr says how many; another one is printed
when a pair of one host moves to `NONE` and the UDPv4 locators of one side may be hidden (a document of
Fast DDS < 2.10; none of the endpoints of that host shows SHM and a network locator). The lines below the table (`shared memory:`, `host:`,
`discovery:`) and their warnings stay as observed.

**Output.** The view options are those of `diff`: `--topic`, `--node`, `--all`, `--no-fold`, `-v`, `--explain`,
`--locators`, `--advise`, `--changes-only`, `--color`, `--view`, `--wide`. `--topic`, `--node` and `--all`
choose the pairs shown and counted, not the endpoints that get a setting. With `--json` the output is the document with the
predicted verdicts and the `changes` object of `diff` (`key` is `guid`), and the first lines go to
stderr. It validates against the schema, the [web viewer](web-viewer.md#comparing-two-documents)
highlights it, and `check` and `doctor` read it. It does not name the settings. This asserts a policy of the
predicted system:

```
ros2 transport whatif talker.json --set datasharing=off --json |
    ros2 transport check --expect policy.json -
```

**Exit status**: 0 when no pair moves, 1 when one does, 2 on a usage error, an unreadable file, a
document of another `schema_version` or an invalid one, or a setting that is refused. The
document may be `-` (stdin); of a JSON Lines file written by `--watch --json` the last document counts.

**What it cannot say.** Nothing is restarted: ports, GUIDs and locators are those of the document, and
Fast DDS may pick another locator of the same kind. What the nodes announce is not all of their
configuration, so confirm by applying the setting and comparing with `diff`.

## Doctor: a report by code

`transport_viz doctor` (`ros2 transport doctor`) observes like a one-shot run and, instead of
the table, prints what is wrong, grouped by reason or warning code. Here a best-effort
publisher on `/scan` meets a reliable subscription, and a listener runs with
`FASTDDS_BUILTIN_TRANSPORTS=UDPv4`:

```
$ ros2 transport doctor
transport_viz doctor: 1 error, 3 warnings (12 pairs, 4 topics)

error    qos-incompatible-reliability  1 pair on 1 topic
         /scan
         fix: Offer RELIABLE on the writer or request BEST_EFFORT on the reader: the reliability of the QoS profile passed to create_publisher / create_subscription in ROS 2.
warning  reader-no-shm-locator         6 pairs on 2 topics
         /chatter, /parameter_events
         fix: Enable SHM on the reader's participant: unset FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM <transport_descriptor> to its XML participant profile.
warning  writer-no-shm-locator         2 pairs on 1 topic
         /parameter_events
         fix: Enable SHM on the writer's participant: unset FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM <transport_descriptor> to its XML participant profile.
warning  shm-stale-files               environment
         fix: Run 'fastdds shm clean' to remove the files whose owner is gone.
info     6 codes on 11 pairs (see list -v --explain)
for configuration to apply: transport_viz advise
measurement not enabled (run with --stats)
```

Every code has a severity:

- **error**: the pair cannot communicate. These are `no-common-transport`,
  `shm-ipc-namespace-split`, the `qos-incompatible*` codes and the type mismatches
  (`type-name-mismatch`, `type-hash-mismatch`, `type-information-mismatch`).
- **warning**: the pair communicates, but worse than it could (no SHM on one side, packets
  lost, a measured transport other than the expected one), a `*-but-delivered` code (the
  rules say the pair cannot communicate, yet samples arrived), the shared memory of the
  environment needs attention (`shm-stale-files`, `shm-nearly-full`), or a node's UDP socket
  dropped datagrams for a full receive buffer (`udp-receive-buffer-overflow`), or the profile
  asks for a socket buffer the kernel does not allow (`socket-buffer-too-small`) or whitelists
  an interface this host does not have (`interface-whitelist-unknown`, see
  [Kernel counters](#kernel-counters-of-the-host)).
- **info**: everything else, a normal state (`different-host`, `both-shm-locators`, data-sharing
  off for an unbounded type) or a limit of the observation (`no-matching-reader`,
  `stats-not-enabled-on-writer`, `shm-not-visible`), even when it has a remedy.

`doctor --json` carries the severity of each code, and the `--json` snapshot that of every
code it mentions as `reason_code_severities` (same keys as `reason_code_descriptions`).
`--list-codes` does not carry it.

One problem is counted once per pair. A `*-but-delivered` warning replaces the error it
contradicts on that pair (`qos-incompatible-but-delivered` the `qos-incompatible*` codes,
`type-*-mismatch-but-delivered` the type mismatches, `shm-ipc-namespace-split-but-delivered`
the split), so a pair that does deliver is a warning, not an error. The general
`qos-incompatible` is left out next to the policy that does not match
(`qos-incompatible-reliability`, ...), and `type-information-mismatch` next to
`type-hash-mismatch`, which says the same of the same two definitions in ROS 2 terms.
`type-unbounded` replaces `datasharing-disabled-writer` / `-reader`, whose cause it names. The
codes that remain are the pair's `problem_codes` in the `--json` snapshot; the **Problems**
tab of the [web viewer](web-viewer.md#problems) counts those.

The entries are sorted by severity, then by pair count. A code is counted once per pair
that carries it and lists the topics it occurs on (three of them, then `+N more`). A code
without pairs counts topics (`no-matching-*` on a topic with no partner) or says
`environment` (a document-level warning about the shared memory or the kernel counters of
this host: `shm-stale-files`, `shm-nearly-full`, `udp-receive-buffer-overflow`,
`socket-buffer-too-small`, `interface-whitelist-unknown`). `udp-receive-buffer-overflow` also has a line per socket with its nodes, the
datagrams, the port and the window (`/large_array_sub lost at least 977 datagram(s) on UDPv4
port 7411 (over 6.0 s)`). `--top N` (default 10) shows at most N error and warning entries and counts the
rest; the info codes are one line, with the number of pairs carrying one of them. Without
`--stats` a last line says the run measured nothing, since some warnings only come from
measurement.

doctor takes `--domain`, `--timeout`, `--quiet`, `--stats`, `--topic`, `--node`, `--all`,
`--color`, `--json` and `--top`. It refuses `--watch`, `--interval`, `--csv`, `-v`,
`--explain`, `--locators`, `--advise`, `--wide` and `--list-codes`: run `list -v --explain` on the same
system for the details.

**A saved document.** `transport_viz doctor document.json` reports on a saved `--json`
document (`-` reads stdin; of several in JSON Lines, the last one) and observes nothing, so
it needs no Fast DDS RMW. The filters, `--all`, `--color`, `--json` and `--top` apply;
`--domain`, `--timeout`, `--quiet` and `--stats` are refused. The severities are those of the
binary that reads the document, not those the document carries. A document whose discovery
was still in progress is reported on with a warning on stderr that pairs may be missing.

**Exit status**: 0 with no code or only info codes, 1 when the worst is a warning, 2 when it
is an error, 3 on a usage error or a runtime failure (another RMW, an exception, a document
that cannot be read, an interrupted run, output that cannot be written). Two cases
keep their own status: `ros2 transport doctor` with an option or a value that the argument
parser of `ros2` refuses exits 2, and an RMW that cannot be loaded when the binary starts exits
1 from rcl before the tool runs.

**JSON.** `doctor --json` prints a document of its own, not the `--json` snapshot:

```json
{
  "doctor_version": 1,
  "pairs": 12,
  "problems": [
    {
      "code": "qos-incompatible-reliability",
      "description": "The writer offers BEST_EFFORT while the reader requests RELIABLE; Fast DDS does not match them.",
      "pairs": 1,
      "remedy": "Offer RELIABLE on the writer or request BEST_EFFORT on the reader: the reliability of the QoS profile passed to create_publisher / create_subscription in ROS 2.",
      "severity": "error",
      "topics": [
        "/scan"
      ]
    },
    ...
  ],
  "stats": false,
  "topics": 4,
  "worst": "error"
}
```

`worst` is `error`, `warning`, `info` or `none`. `problems` lists every code in use, info
included and whatever `--top` says, in the order of the text report; `remedy` is null for a
code without one. The problem `udp-receive-buffer-overflow`, and no other, also has
`overflows` (a list of `guid_prefix`, `nodes`, `kind`, `port` and `drops`, as in the `host`
object of the snapshot) and `window_s`.

## Check: a policy of expected transports

`transport_viz check --expect POLICY.json` (`ros2 transport check`) turns what the table
shows into assertions, so that a regression in the transport layer fails a job instead of
waiting for someone to run the tool by hand: a topic that used to go over SHM falling back
to UDPv4 after a Dockerfile or profile change, a QoS change that breaks a pair, a node that
no longer subscribes. The policy is a JSON document
([schema/transport_viz_expect.schema.json](https://github.com/atinfinity/fastdds_transport_viz/blob/main/schema/transport_viz_expect.schema.json)):

```json
{
  "expect_version": 1,
  "rules": [
    {"topic": "^/camera/", "transport": ["SHM", "DATA_SHARING"]},
    {"topic": "^/cmd_vel$", "max_latency_us": 1000, "max_loss": 0},
    {"topic": ".*", "forbid_codes": ["qos-incompatible", "type-name-mismatch"]},
    {"node": "^/controller_server$", "min_pairs": 3}
  ]
}
```

A rule has at least one **selector**, both ANDed when both are given, with the semantics of
`--topic` and `--node`:

- `topic`: a regex searched in the display (ROS) name of the topic;
- `node`: a regex searched in the full name of the writer's or the reader's node.

and at least one **assertion**, which every selected pair has to satisfy:

- `transport`: the transports the verdict may be (`UDPv4`, `UDPv6`, `TCPv4`, `TCPv6`,
  `SHM`, `DATA_SHARING`, `NONE`, spelled as in `--json`);
- `forbid_codes`: codes (`--list-codes`) no selected pair may carry among its reasons and
  warnings, and no selected topic among its unmatched reasons (`no-matching-reader`). The
  snapshot-level codes, about the host or the run (`shm-not-visible`, `shm-stale-files`,
  `shm-nearly-full`, `udp-receive-buffer-overflow`, `socket-buffer-too-small`,
  `interface-whitelist-unknown`, `udp-fragmentation-heavy`, `multicast-unavailable`,
  `ip-reassembly-failed`, `host-counters-unreadable`, `stats-samples-lost`,
  `rtps-sent-absent`, `discovery-participants-high`, `discovery-multicast-over-wifi`,
  `discovery-traffic-dominant`), are on no pair or
  topic and are refused here;
- `max_latency_us`: the highest mean write-to-notification latency of a pair, in
  microseconds;
- `max_loss`: the most RTPS_LOST packets of a pair (participant level, as in the table);
- `min_pairs`: how many selected pairs have to be able to communicate: a pair whose verdict
  is `NONE` does not count.

A rule that selects no pair at all is a violation (`no-match`): a policy about `/cmd_vel`
must not pass because `/cmd_vel` is gone. A `NONE` pair is selected like any other, so
`transport` and `forbid_codes` report on it. `max_latency_us` and `max_loss` need measurement:
on a pair without it (a run without `--stats`, or a node without `FASTDDS_STATISTICS`) they
are a violation too (`not-measured`), not a pass; so is `max_latency_us` on a pair with
`latency-clock-skew-suspected`, whose latency is the clock offset of two hosts. An unknown
or a duplicate key, a bad regex, an unknown
transport or code, or a rule without a selector or an assertion is a policy error; the
policy is read before anything is observed.

check observes like `doctor` and takes `--domain`, `--timeout`, `--quiet`, `--stats`,
`--topic`, `--node`, `--all`, `--color` and `--json`. The view options apply before the
rules, so a rule only sees what `list` with the same options would show (services and
native-buffer companion topics need `--all`). Given a saved `--json` document after the
options (`-` reads stdin; a JSON Lines file counts by its last document), it observes
nothing and checks that document, as `diff` reads its two; `--domain`, `--timeout`,
`--quiet` and `--stats` are refused then. It refuses `--watch`, `--interval`, `--csv`, `-v`,
`--explain`, `--locators`, `--advise`, `--wide` and `--list-codes` in both cases.

```
$ ros2 transport check --expect policy.json web/sample/sample.json
transport_viz check: 4 violations (4 rules, 28 pairs)

rule 1 (topic ^/chatter$) /chatter /talker -> /listener_udp: transport expected one of SHM, DATA_SHARING, got UDPv4
rule 2 (topic ^/bounded$) /bounded /bounded_pub -> /bounded_sub: max-latency expected <= 100 us, got 126.6 us
rule 3 (topic .*) /rosout: forbidden-code expected not no-matching-reader, got no-matching-reader
rule 4 (node ^/controller_server$): no-match expected at least one pair, got no pair
```

Each line names the rule (its position in `rules`, from 1, and its selectors), the topic and
the pair when there is one, the kind of violation (`transport`, `forbidden-code`,
`max-latency`, `max-loss`, `min-pairs`, `no-match`, `not-measured`), what the rule expected
and what was found. Without a violation the first line says `no violations`.

When discovery was still in progress at the end of the observation, or of the one a saved
document holds, a warning on stderr says so, as for the table, and `discovery_complete` is
false in the JSON. The verdict stays that of the pairs that were seen.

**Exit status**: 0 when every rule holds, 1 on a violation, 3 on a usage error, a policy
error, an unreadable document or a runtime failure (another RMW, an exception, an output
that cannot be written). An observation interrupted by SIGINT or SIGTERM has no verdict and
exits 3 as well, and so do a domain outside 0 to 232 and a second `--expect`. As with
doctor, what the argument parser of `ros2` refuses (a missing `--expect` too) exits 2, and
an RMW that cannot be loaded when the binary starts exits 1 from rcl before the tool runs.

**JSON.** `check --json` prints a document of its own:

```json
{
  "check_version": 1,
  "discovery_complete": true,
  "domain_id": 0,
  "ok": false,
  "pairs": 28,
  "rules_total": 4,
  "violations": [
    {
      "actual": "UDPv4",
      "expected": "one of SHM, DATA_SHARING",
      "kind": "transport",
      "reader_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.14.04",
      "reader_node": "/listener_udp",
      "rule": 1,
      "topic": "/chatter",
      "writer_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.14.03",
      "writer_node": "/talker"
    },
    ...
  ]
}
```

`topic` is null for `no-match` and `min-pairs`, the four pair fields for those and for a
forbidden unmatched reason of a topic without pairs. `expected` and `actual` are the texts
of the line above. `discovery_complete` is `discovery.complete` of the snapshot, null for a
document without it. `discovery.complete` is false when an endpoint a node announced in
`ros_discovery_info` was not discovered (`discovery.announced_not_discovered`), and also when a
live participant had no endpoint discovered at all (`discovery.participants_without_endpoints`,
[#405](https://github.com/atinfinity/fastdds_transport_viz/issues/405)): over a slow link a
participant arrives before its endpoints, and the run's quiet stop waits up to 2 s for them.
The tool's own participants, Discovery Servers and another instance's observer have no
endpoints by design and are not counted. `discovery.stopped_on` is `quiet` for such a run too.

**In a launch test.** The check is a process with an exit status, so a package asserts its
own transports by starting its nodes and the check in a launch test and testing that status:

```python
import unittest

import launch
import launch_ros.actions
import launch_testing.actions
import launch_testing.asserts
import pytest


@pytest.mark.launch_test
def generate_test_description():
    check = launch.actions.ExecuteProcess(
        cmd=['ros2', 'run', 'fastdds_transport_viz', 'transport_viz', 'check',
             '--expect', '/path/to/policy.json', '--timeout', '10'],
        output='screen')
    return launch.LaunchDescription([
        launch_ros.actions.Node(package='demo_nodes_cpp', executable='talker'),
        launch_ros.actions.Node(package='demo_nodes_cpp', executable='listener'),
        launch.actions.TimerAction(period=3.0, actions=[check]),
        launch_testing.actions.ReadyToTest(),
    ]), {'check': check}


class TestCheck(unittest.TestCase):

    def test_check_ends(self, proc_info, check):
        proc_info.assertWaitForShutdown(process=check, timeout=60)


@launch_testing.post_shutdown_test()
class TestCheckExit(unittest.TestCase):

    def test_exit_status(self, proc_info, check):
        launch_testing.asserts.assertExitCodes(proc_info, process=check)
```

The delay gives discovery a head start; `--timeout` bounds the observation. A latency or
loss rule also needs `--stats` (and a longer `--timeout`) on the check and
`FASTDDS_STATISTICS` on the nodes ([statistics](statistics.md)).

## Advise: configuration to apply

`transport_viz advise` (`ros2 transport advise`) observes like `doctor`, or reads a saved
`--json` document given after the options (`-` reads stdin), and prints for the reason codes
in use what to put where:

```
$ ros2 transport advise --target jazzy --topic '^/chatter$' --node '^/listener_udp$' web/sample/sample.json
transport_viz advise: 4 actions, 0 codes without one (target jazzy)

[1] env  reader-no-shm-locator  (alternative 1 of 2)
    topics: /chatter
    nodes:  /listener_udp (reader)

        # Only when these nodes and those they talk to on the machine share /dev/shm ("stat -c %d:%i /dev/shm" prints the same where each of them runs):
        # unset FASTDDS_BUILTIN_TRANSPORTS

    apply: When the condition holds, run the last line without its # where the nodes start (and drop the variable from the launch file, service or container that sets it), then restart them.
    note:  Helps only when the variable turned SHM off; use the profile when an XML file or the program did. Conditional: only when ...

[2] xml  reader-no-shm-locator  (alternative 2 of 2)
    ...
[3] env  reader-no-shm-locator  (alternative 2 of 2)
    topics: /chatter
    nodes:  /listener_udp (reader)

        # Only when these nodes and those they talk to on the machine share /dev/shm ...
        ftv_profiles="$(realpath -e -- "<FILE>")" && export FASTRTPS_DEFAULT_PROFILES_FILE="$ftv_profiles"
    ...
[4] command  shm-stale-files

        fastdds shm clean
    ...
```

| Kind | What it is | For |
|---|---|---|
| `xml` | a Fast DDS profiles file; save it as the `<FILE>` of the `env` action that goes with it | `*-no-shm-locator` (SHM and UDPv4 in the participant profile), `udp-fragmentation-heavy` (the property `fastdds.max_message_size` of the participant) |
| `env` | shell lines to run where the node starts | the line that loads the file above, `unset FASTDDS_BUILTIN_TRANSPORTS` (commented out, see below), `FASTDDS_BUILTIN_TRANSPORTS=UDPv4` for a split IPC namespace, `FASTDDS_STATISTICS` (`stats-not-enabled-on-writer`), the shipped `statistics.xml` (`stats-writer-instance-limit-suspected`) |
| `container` | an option of `docker run`, or a key of a compose service | `shm-ipc-namespace-split`, `host-id-match-but-ip-differs` (`ipc: host`), `shm-nearly-full` (`shm_size`) |
| `command` | a command to run once | `shm-stale-files`, `shm-nearly-full` (`fastdds shm clean`), `socket-buffer-too-small`, `udp-receive-buffer-overflow` (`sysctl -w net.core.rmem_max=...`) |
| `code` | the rclcpp and the rclpy line that changes a QoS policy | `qos-incompatible-reliability`, `qos-incompatible-durability` |

An error or warning code with a remedy but without an artifact is listed under `no action`
with that remedy. A code whose artifact is withheld is listed there with the reason,
and without the remedy when that is what is withheld (bringing SHM back, for example).

**What to confirm.** advise sees what the nodes announce, not why they are configured that
way, so an artifact is a proposal:

- bringing SHM back (`unset FASTDDS_BUILTIN_TRANSPORTS`, the profile) is right only when the
  nodes share `/dev/shm`. advise cannot tell: a node without SHM has no port to probe. The
  artifacts say so themselves and the `unset` is commented out. `stat -c %d:%i /dev/shm`
  prints the same in every container (and on the host) that shares it;
- the last alternative for a split IPC namespace, `FASTDDS_BUILTIN_TRANSPORTS=UDPv4` on one
  side, makes that node one without SHM: later runs list the first point for it. Do not apply
  it while the namespaces are separate.

**The findings on the host.** Three codes of
[the kernel counters](#kernel-counters-of-the-host) get an artifact with a number in it, taken
from `host` of the observation or of the saved document:

```
[3] command  socket-buffer-too-small, udp-receive-buffer-overflow
    nodes:  /large_array_sub
    lost:   /large_array_sub lost at least 978 datagram(s) on UDPv4 port 7411 (over 6.0 s)

        sysctl -w net.core.rmem_max=8388608
        sysctl -w net.core.wmem_max=8388608
```

- `socket-buffer-too-small`: `net.core.rmem_max` and `net.core.wmem_max`, each only when the
  profile asks for more than it, set to exactly what the profile asks for
  (`host.profile.receive_buffer_bytes`, `send_buffer_bytes`). Nothing is rounded: that value
  is the one the kernel no longer caps;
- `udp-receive-buffer-overflow`: `net.core.rmem_max` set to twice the largest buffer a socket
  can have now (the larger of `net.core.rmem_max` and `net.core.rmem_default`), rounded up to a
  whole MiB (1048576 bytes): 4194304 gives 8388608, the kernel's 212992 gives 1048576. The
  drops say that the buffer was too small, not by how much, so the value is a step to observe
  again after, not a computed need. The command only raises the limit: the participant has to
  ask for the buffer (`<listenSocketBufferSize>` of its profile, or `<receiveBufferSize>` of its
  UDP transport descriptor), which `apply` says with the value. With both codes the line for
  `rmem_max` has the larger of the two values;
- both commands change one setting of the whole host, not of the nodes listed, and need root
  (`sudo`); in a container that cannot write the sysctl, it is set on the host. They hold
  until the reboot unless written into a file of `/etc/sysctl.d`. The note of the action says
  all of this. A value above 2147483647, the most the sysctl holds, is not printed;
- `udp-fragmentation-heavy`: one profiles file for the nodes of the writers whose row of
  `host.fragmentation` has 8 or more IP fragments, with the participant property
  `fastdds.max_message_size` (`<rtps><propertiesPolicy><properties><property>`): the MTU of
  the row less 28 bytes (20 of IPv4, 8 of UDP), or less 48 (40 of IPv6 and 8) when one of the
  writers announces a UDPv6 locator: 1472 or 1452 at an MTU of 1500. With several rows it is
  the smallest MTU. Fast DDS then splits a sample into datagrams of one IP packet each. The
  property is the largest RTPS message the participant sends, on every topic and transport of
  it (`RTPSParticipantImpl::setup_output_traffic` of Fast DDS 2.6, 2.14 and 3.x). It names no
  transport and leaves what the node receives as it is, so only the writers' nodes need it.
  advise does not print a `<maxMessageSize>` of a transport descriptor: Fast DDS sizes the
  receive buffers of the transport by it too, and a node with it loses every larger datagram
  of a participant that still sends at the default size.

**What is not printed.**

- nothing for a code that is a normal state (`different-host`, ...), for a pair whose samples
  were seen to arrive, or for a participant of another DDS vendor;
- no SHM for a node of a host where some pair is seen to be, or may be, in two IPC namespaces
  (`shm-ipc-namespace-split`; `host-id-match-but-ip-differs` unless both participants are
  visible in the tool's `/dev/shm`), or some participant is not visible in the tool's: Fast DDS
  would select shared memory there and lose every sample. Nor while `/dev/shm` is nearly full;
- no `ipc: host` for `host-id-match-but-ip-differs` when both participants are visible in the
  tool's `/dev/shm`: they share it already;
- no SHM profile for a node that uses UDPv6 or TCP, whose transports were chosen, and no
  second profiles file for a node that another action gives one: Fast DDS reads one per process;
- no message size profile for an MTU below 576, or when another action already writes the
  profiles file; and none from a document without `host.fragmentation` (saved without
  `--stats`, or by an earlier version);
- no `sysctl` line from a document without `host.sysctl` or, for `socket-buffer-too-small`,
  without `host.profile`: the remedy stays prose, with the reason;
- no data-sharing profile. It is an optimization of a pair that already has SHM, and once in
  the tests a publisher started with a generated one (Jazzy, Fast DDS 2.14.6) aborted on
  "cannot publish data". It could not be reproduced and the cause is not known, so nothing is
  listed for `datasharing-disabled-*` and `type-unbounded`, which are not faults;
- no durability the writer cannot offer in ROS 2, and no QoS line for a service or an action.

These facts are taken from everything observed, before `--topic`, `--node` and `--all`
narrow the output: a run that shows one pair knows about the others. A saved document holds
only what its own run was asked for, so save it without filters and with `--all`.
Every action has a note on what else it changes; read it before applying. `fastdds shm
clean` is never printed with `--force`.

**Alternatives.** Actions marked `alternative 1 of 2` solve the same problem: apply one option,
1 being preferred, with all its actions (option 2 above is the file and the line that loads it;
an option of kind `code` is one change in two languages).

`--target` is the ROS 2 distribution of the observed nodes, not of the tool: the profiles
variable is `FASTRTPS_DEFAULT_PROFILES_FILE` on Humble and Jazzy and
`FASTDDS_DEFAULT_PROFILES_FILE` from Kilted on, and Humble's binaries have no statistics
module. It defaults to `ROS_DISTRO`, else to the distribution the tool was built for.

`--kind KIND` prints the artifacts of one kind alone, for a file or a shell. Options after the
preferred one are commented out, as is the `unset` that needs a condition to hold, and the
topics and nodes are comments. `code` mixes C++ and Python in one stream, each part under a
comment with its language: it is for reading, not for a pipe.

```
$ ros2 transport advise --node '^/listener_udp$' --topic '^/chatter$' --kind xml > shm.xml
```

With no action of that kind stdout is empty and stderr says so. There is no merging with a
profiles file the nodes already have: copy the elements into it by hand. The profile that
names transports (the SHM one) replaces
the transports `FASTDDS_BUILTIN_TRANSPORTS` or another profile chose; the message size profile
names none.
`ROS_AUTOMATIC_DISCOVERY_RANGE` keeps its effect; on Humble `ROS_LOCALHOST_ONLY=1` adds its own
transports, and the node listens on every interface instead of on 127.0.0.1 only.

advise takes `--domain`, `--timeout`, `--quiet`, `--stats`, `--topic`, `--node`, `--all`,
`--color`, `--json`, `--kind` and `--target`; `--json` and `--kind` exclude each other, and the
first four are refused with a document. It refuses `--watch`, `--interval`, `--csv`, `-v`,
`--explain`, `--locators`, `--advise`, `--wide` and `--list-codes`. The `--advise` of `list` is another
thing: it adds the remedies as prose to the table.

**Exit status**: 0 when it ran, with actions or without (`doctor` is the one with a verdict),
3 on a usage error, an unreadable document or a runtime failure. An observation interrupted
by SIGINT or SIGTERM prints nothing and exits 3: what it has not seen yet could make an action
harmful. As with doctor, what the argument parser of `ros2` refuses exits 2, and an RMW that cannot
be loaded when the binary starts exits 1. A discovery still in progress is a warning on stderr.

**JSON.** `advise --json` prints a document of its own
([schema/transport_viz_advise.schema.json](https://github.com/atinfinity/fastdds_transport_viz/blob/main/schema/transport_viz_advise.schema.json)):

```json
{
  "actions": [
    {
      "alternative_group": "no-shm",
      "apply": "When the condition holds, run the last line without its # where ...",
      "caveat": "Helps only when the variable turned SHM off; ...",
      "codes": ["reader-no-shm-locator"],
      "content": "# Only when these nodes ...:\n# unset FASTDDS_BUILTIN_TRANSPORTS\n",
      "kind": "env",
      "option": 1,
      "placeholders": [],
      "scope": {"nodes": ["/listener_udp"], "side": "reader", "topics": ["/chatter"]}
    },
    ...
  ],
  "advise_version": 1,
  "prose": [
    {
      "code": "reader-no-shm-locator",
      "remedy": null,
      "topics": ["/imu"],
      "withheld": "the node uses UDPv6 or TCP, so its transports were chosen: ..."
    }
  ],
  "target": "jazzy"
}
```

`scope.side` is `writer`, `reader`, `both`, `either` (one side of each pair is enough) or null
for an action on the environment. `alternative_group` and `option` are null for an action that
stands alone. `placeholders` lists what to replace in `content` (`<FILE>`, `<SIZE>`).
`withheld` is null for a code that never has an artifact, and `remedy` is null where the
remedy itself is what is withheld. The action for `udp-receive-buffer-overflow` (or its entry
in `prose`, when the command is withheld) also has `overflows` and `window_s`, as in
`doctor --json`, and its text the same lines after `lost:`. Its `scope.nodes` are the nodes
that lost datagrams, `participant <guid prefix>` for one without a known name, although the
command is for the host; the action for `socket-buffer-too-small` alone has none.

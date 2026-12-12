# Data-sharing (zero-copy) delivery

Fast DDS can bypass every transport when writer and reader are on the same host and the
type is bounded: the reader maps the writer's history directly (data-sharing delivery).
The tool reports it as `DATA_SHARING`, distinct from the `SHM` transport.

<!-- keep in sync with the text below -->
![On one host, the reader maps the writer's history directly and every transport is bypassed; the tool reports DATA_SHARING.](images/data-sharing.svg)

## What ROS 2 nodes announce

`rmw_fastrtps_cpp` announces data-sharing `OFF` for every endpoint by default, so ROS 2
topics normally show `SHM`, never `DATA_SHARING`. Fast DDS resolves `AUTO` against type
boundedness and the history memory policy *before* discovery, so what the tool sees in the
announced QoS is the effective setting (a `std_msgs/String` writer announces `OFF` even
with `AUTO` requested).

To enable it for bounded types (e.g. `std_msgs/Int32`):

```
# Humble, Jazzy (Fast DDS 2.x):
export FASTRTPS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/datasharing_auto.xml
# Lyrical and later (Fast DDS 3.x):
export FASTDDS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/datasharing_auto.xml
export RMW_FASTRTPS_USE_QOS_FROM_XML=1
ros2 run fastdds_transport_viz bounded_pub &
ros2 run fastdds_transport_viz bounded_sub &
ros2 transport list -v                              # /bounded -> DATA_SHARING? (likely)
```

Use `AUTO` (`<kind>AUTOMATIC</kind>` in the XML, the spelling every Fast DDS version
accepts), not `ON`, in the default profile: `ON` makes writer creation fail for unbounded
types such as `/rosout`.

### Which types can use it

A type has to be bounded, and that follows from its fields alone. The rmw tells Fast DDS
that a type is bounded when its generated serialization code has an upper limit for the size
of a message, and Fast DDS resolves `AUTO` to `OFF` for the others. Bounded is necessary,
not sufficient (see below the table):

| Fields of the type, nested types included | Bounded: `AUTO` resolves to | Loaned messages |
|---|---|---|
| primitives, and fixed-size arrays of them | yes: data-sharing | yes, if the layout in memory, padding included, is the serialized one |
| also a bounded sequence (`int32[<=8]`) of such fields | yes: data-sharing | no |
| any `string` or `wstring`, with an upper limit (`string<=32`) too, or an unbounded sequence (`uint8[]`) | no: `OFF` | no |

A limit on a string does not help: the generated code counts every string as unbounded.
Every type with a `std_msgs/Header` is therefore unbounded (`frame_id`). Requests and
responses of services, and the types of actions, follow the same rule. The table holds for
`rmw_fastrtps_cpp` and `rmw_fastrtps_dynamic_cpp` alike; how it was measured is in the
[verification log](verification-log.md).

A bounded type can still be refused:

- **Keyed types, on Lyrical.** A type with an `@key` member (`.idl` only) announces `OFF`
  under `AUTO` although it is bounded, and `ON` makes its creation fail. A keyed
  type nested in a member without `@key` does not count. On Jazzy keyed types announce
  data-sharing.
- **Size.** The writer's whole history, each sample at the maximum size of the type, is one
  file in `/dev/shm`: about (history depth + 1) x maximum size. When it exceeds 4 GiB or does
  not fit there (such as `uint8[<=100000000]` with depth 10 and the 64 MB of a default
  container), Fast DDS logs `Failed to create segment` and the writer announces `OFF`, while
  the reader still announces data-sharing.

The tool does not look at keys or sizes: such an endpoint has `type_bounded: true`, and the
pair `datasharing-disabled-writer` (or `-reader`) without `type-unbounded`.

From ROS 2 Jazzy on, the tool says so ([#251](https://github.com/atinfinity/fastdds_transport_viz/issues/251)): a pair on one host whose
`datasharing-disabled-writer` (or `-reader`) endpoint has an unbounded type also carries
`type-unbounded`, an info code. The endpoint has `type_bounded` (`true`, `false` or `null`)
and `type_unbounded_members` (the first 8, such as `header.frame_id: string`) in the JSON,
and an `unbounded` row in the web viewer's endpoint panel. `doctor` then counts
`type-unbounded` instead of `datasharing-disabled-*`: `AUTO` in a profile changes nothing for
that pair, and `ON` makes the creation of its endpoints fail.

The tool takes this from the type description installed beside the message package
(`share/<package>/msg/<Name>.json`), and only when its hash for the type is the
[type hash](how-it-works.md#the-ros-2-type-hash) the endpoint announces. In every other case
it says nothing, `type_bounded` is `null` and the pair keeps `datasharing-disabled-*` alone:

- an endpoint that announces no type hash (ROS 2 Humble, or not a ROS 2 node);
- a package that is not installed where `transport_viz` runs, for example because its
  workspace is not sourced;
- a package installed there in another version than the endpoint was built with.

The absence of `type-unbounded` therefore does not mean that a type is bounded; only
`type_bounded: true` does, and that does not mean that data-sharing is possible. The
code says why data-sharing is not possible. It does not say that it was requested: by default
`rmw_fastrtps` asks for `OFF` whatever the type.

On Lyrical, `rmw_fastrtps_cpp` gives a topic with a `uint8[]` field a second endpoint pair,
the `/_buf_cpu` companion, which is folded into its parent. The type stays unbounded and is
reported as such.

## Confidence

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    L["likely (DATA_SHARING?)<br/>both announce data-sharing and their<br/>domain ids intersect (or one announces none)"]
    SPLIT["NONE (certain)<br/>shm-ipc-namespace-split"]
    INTRA["intra-process<br/>stays likely, never certain"]
    STATS{"HISTORY_LATENCY<br/>proves delivery?"}
    DC{"every reader<br/>uses data-sharing?"}
    C1["certain<br/>datasharing-confirmed-no-traffic"]
    C2["certain<br/>datasharing-confirmed-no-data-submessages"]
    MIX["likely<br/>datasharing-ambiguous-mixed-readers"]
    USED["measured transport (certain)<br/>datasharing-data-submessages-sent<br/>and warning datasharing-not-used"]
    AMB["likely<br/>datasharing-ambiguous-participant-traffic"]
    NODEL["datasharing-no-delivery-observed"]
    L -->|"writer and reader in two IPC namespaces,<br/>when the tool can tell"| SPLIT
    L -->|"writer and reader in one process"| INTRA
    L -->|"otherwise, with --stats"| STATS
    INTRA -.->|"packets measured from<br/>the writer's participant"| STATS
    STATS -->|"yes, and no packet reached<br/>the reader's locators"| C1
    STATS -->|"yes, with DATA_COUNT_TOPIC"| DC
    DC -->|"no: DATA_COUNT<br/>mixes both paths"| MIX
    DC -->|"yes, and DATA_COUNT<br/>did not grow"| C2
    DC -->|"yes, and DATA_COUNT<br/>still grows"| USED
    STATS -->|"otherwise, traffic on the link"| AMB
    STATS -->|"no traffic and<br/>no delivery proof"| NODEL
```

The verdict is `likely` (`DATA_SHARING?`) when both endpoints announce data-sharing and
their domain ids intersect (or at least one side announces none), with two exceptions:

- Writer and reader in two IPC namespaces
  ([#110](https://github.com/atinfinity/fastdds_transport_viz/issues/110)): Fast DDS still
  pairs them on QoS alone, but the reader cannot open the writer's history and nothing
  arrives. When the tool can tell - the SHM evidence of
  [Split IPC namespaces](how-it-works.md#split-ipc-namespaces) with both on SHM, or one of
  the two data-sharing segments in the tool's `/dev/shm` and the other not
  (`datasharing-reader-segment-not-visible` / `datasharing-writer-segment-not-visible`) -
  the verdict is `NONE` (`certain`) with the warning `shm-ipc-namespace-split`, and
  `--stats` does not change it (a delivery proof adds
  `shm-ipc-namespace-split-but-delivered`).
- Writer and reader in one process
  ([#201](https://github.com/atinfinity/fastdds_transport_viz/issues/201)): Fast DDS hands
  the samples over inside the process, not through the data-sharing segment, so the reason
  is `intra-process` instead of `datasharing-unverified-by-traffic` and the verdict never
  becomes `certain`: no packet, no `DATA_COUNT` and no delivery through the segment can
  confirm it. Only packets measured from the writer's participant to the reader drop the
  `intra-process` reason, and the rules below then apply.

Otherwise, with `--stats` it becomes `certain` in two ways:

- `HISTORY_LATENCY` proves delivery while no packet at all reached the reader's locators
  (`datasharing-confirmed-no-traffic`).
- `HISTORY_LATENCY` proves delivery and the writer's `DATA_COUNT` did not grow during the
  observation (`datasharing-confirmed-no-data-submessages`). Reliable data-sharing
  endpoints still exchange heartbeats over SHM, but zero-copy delivery never produces a
  DATA submessage, so this counter separates the two. It needs `DATA_COUNT_TOPIC` in
  `FASTDDS_STATISTICS` on the observed nodes:

  ```
  # Humble, Jazzy (Fast DDS 2.x):
  export FASTRTPS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/datasharing_auto_stats.xml
  # Lyrical and later (Fast DDS 3.x):
  export FASTDDS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/datasharing_auto_stats.xml
  export RMW_FASTRTPS_USE_QOS_FROM_XML=1
  export FASTDDS_STATISTICS="RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC"
  ros2 run fastdds_transport_viz bounded_pub &
  ros2 run fastdds_transport_viz bounded_sub &
  ros2 transport list -v --stats                      # /bounded -> DATA_SHARING (certain)
  ```

If the writer also serves readers without data-sharing its `DATA_COUNT` mixes both paths
and the verdict stays `likely` (`datasharing-ambiguous-mixed-readers`); a data-sharing
reader in another IPC namespace (`shm-ipc-namespace-split`) does not count, since the
writer sends it no DATA. If every reader
uses data-sharing and the count still grows, Fast DDS did not use zero-copy: the verdict
becomes the measured transport, `certain`, with
the reason `datasharing-data-submessages-sent` and the warning `datasharing-not-used`.
Without `DATA_COUNT_TOPIC`, or while `HISTORY_LATENCY` has not proven delivery yet, traffic
on the link leaves the verdict `likely` (`datasharing-ambiguous-participant-traffic`); no
traffic and no delivery proof gives `datasharing-no-delivery-observed`. The JSON `measured` object carries
`data_submessages` (the `DATA_COUNT` delta, `null` when unavailable) and
`delivered_samples`.

`ros2 transport advise` prints no data-sharing profile (why: see
[Advise](how-it-works.md#advise-configuration-to-apply)).

## History size

A data-sharing writer keeps its history in a file `fast_datasharing_<writer guid>` under
`/dev/shm`. When that file is visible from the tool (same IPC namespace), its size is
reported on the writer as `datasharing_history_bytes` in JSON and in the web viewer's
endpoint details, and whether the segment of a data-sharing endpoint (the writer's history,
the reader's notification file) is there at all is `datasharing_segment_visibility`
([#163](https://github.com/atinfinity/fastdds_transport_viz/issues/163)); the environment's shared-memory line counts every such history (see
[how-it-works.md](how-it-works.md#shared-memory-of-the-environment)). Fast DDS does not
remove the file when the writer is killed, so histories of finished writers show up as
*unmatched* until `fastdds shm clean` runs. A data-sharing reader creates a notification
segment `fast_datasharing_<reader guid>`, counted as `datasharing_notifications`. The
history of a writer and the notification segment of its reader, one in the tool's
`/dev/shm` and the other not, show the two in different IPC namespaces (see
[Split IPC namespaces](how-it-works.md#split-ipc-namespaces)).

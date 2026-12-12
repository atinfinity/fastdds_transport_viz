# Common pitfalls

Eight problems that look like "ROS 2 is broken", starting from what you see. Each section
shows how to reproduce the problem, what the tool says about it, the remedy, and how to
confirm the fix. How the tool arrives at a verdict is in [How it works](how-it-works.md);
the text of every code is in `ros2 transport codes`. To start from a reason code instead, see
[Troubleshooting by symptom](troubleshooting.md).

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    ROOT["What you see"]
    Q1["Nothing arrives"]
    Q2["Large messages arrive<br/>late or not at all"]
    Q3["The table or --stats shows<br/>less or something else<br/>than you expect"]
    Q4["/dev/shm fills up"]
    S1["Containers"]
    S1B["Containers"]
    S2["QoS"]
    S3["Interface whitelist"]
    S4["Lossy link"]
    S5["Receive buffer"]
    S6["Instance limit"]
    S7["Data-sharing"]
    S8["Stale files"]
    ROOT --> Q1
    ROOT --> Q2
    ROOT --> Q3
    ROOT --> Q4
    Q1 --> S1
    Q1 --> S2
    Q1 --> S3
    Q2 -->|"over Wi-Fi"| S4
    Q2 -->|"on one machine, over UDP"| S5
    Q3 -->|"two containers use UDP"| S1B
    Q3 -->|"--stats measures nothing<br/>on some pairs"| S6
    Q3 -->|"data-sharing expected,<br/>SHM shown"| S7
    Q4 -->|"files of nodes that crashed"| S8
```

| What you see | Section |
|---|---|
| Two containers on one machine use UDP, or the listener receives nothing | [Containers](#containers-without-a-shared-ipc-namespace) |
| Both nodes run and nothing arrives | [QoS](#qos-that-does-not-match) |
| Large messages arrive late or not at all over Wi-Fi | [Lossy link](#large-messages-over-a-lossy-link) |
| Large messages arrive late or not at all on one machine, over UDP | [Receive buffer](#a-receive-buffer-that-overflows) |
| A node with an interface whitelist in its profile receives nothing, or logs `All whitelist interfaces were filtered out` | [Interface whitelist](#an-interface-whitelist-entry-that-matches-nothing) |
| `--stats` measures nothing on some pairs | [Instance limit](#unmeasured-pairs-the-10-instance-limit) |
| Data-sharing is expected and the table says `SHM` | [Data-sharing](#data-sharing-expected-shm-shown) |
| `/dev/shm` fills up with files of nodes that crashed | [Stale files](#stale-files-of-killed-nodes) |

A ninth section is about [discovery](#when-discovery-is-the-load): one code counts the
participants, another says when discovery is most of the measured traffic, and a third
when nodes of this host use multicast discovery on a wireless interface.

The output in the sections QoS, receive buffer, instance limit, data-sharing and stale files
was captured on 2026-11-30 in a `ros:jazzy` container (Fast DDS 2.14.6, x86_64) with a build of
this repository; `...` marks what was left out. Only the receive buffer and data-sharing
sections were captured after
`type-unbounded` ([#251](https://github.com/atinfinity/fastdds_transport_viz/issues/251)) was added: in the
others, the tool now also prints that code for pairs of a type with a string. The codes of a
`REASON` cell were put in the order the tool prints since
[#281](https://github.com/atinfinity/fastdds_transport_viz/issues/281), and are in full, as with
[`--wide`](cli.md#the-reason-column). Run each section in a new shell where this
package is sourced, in a container without other ROS 2 nodes: `pkill -f` stops every process
whose command line matches. **Containers and lossy link were not reproduced for this page**:
they need several containers or a lossy network, so they point to the recorded
verifications instead.

## Containers without a shared IPC namespace

**Symptom.** Two containers on one machine, and the nodes talk over UDP instead of shared
memory. Or, with `--network host` on both, they discover each other and nothing arrives.

<!-- keep in sync with the text below -->
![Three container setups on one machine: on a bridge network each container has its own network and /dev/shm and the pair is UDPv4; with --network host only, the network is shared, /dev/shm is not, and every sample is lost; with --network host --ipc host both are shared.](images/container-namespaces.svg)

Docker separates the network and the IPC namespaces (`/dev/shm`) by default, and the two
cases look different:

| Containers | Transport | Codes |
|---|---|---|
| on a bridge network (the default) | `UDPv4` | `different-host`, and `shm-not-visible` from a tool in a third container |
| `--network host`, an IPC namespace each | `NONE`: Fast DDS selects SHM and every sample is lost | `shm-ipc-namespace-split` (error), here through `shm-port-collision` |

The other combinations (one container, `--ipc=host`, `container:` namespaces, Kubernetes Pods) are in [Docker and Kubernetes configurations](containers.md#docker-and-kubernetes-configurations).

**Reproduce.** From a checkout of the repository, on the Docker host (the script builds the
development image and the workspace first):

```
scripts/integration_test.sh multi_container       # bridge: services talker, listener
scripts/integration_test.sh hostnet_split_shm     # services talker_hostnet_split, listener_hostnet_split
```

To look at the second one yourself after that, start its nodes with
`docker compose up -d talker_hostnet_split listener_hostnet_split` and run the tool with
`docker compose run --rm hostnet ros2 run fastdds_transport_viz transport_viz -v`; remove the
nodes with `docker compose rm -sf talker_hostnet_split listener_hostnet_split`. Neither
scenario was run for this page; the recorded runs are the rows of 2026-09-05 (`multi_container`), 2026-09-06 (`shm-not-visible`) and 2026-09-13
(`hostnet_split_shm`) in the [verification log](verification-log.md#verification-results).

**What the tool says.** This is `doctor` on a committed sample, a `--json` document
of the `hostnet_split_shm` scenario (Jazzy) taken on 2026-09-19 - not a live observation:

```
ros2 transport doctor web/sample/shm_split.json
```

```
transport_viz doctor: 1 error, 0 warnings (5 pairs, 3 topics)

error    shm-ipc-namespace-split  3 pairs on 2 topics
         /chatter, /parameter_events
         fix: Put both nodes in one IPC namespace (ipc: host on both containers, or the same container), or disable SHM and data-sharing on one side (FASTDDS_BUILTIN_TRANSPORTS=UDPv4 on Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+, or an XML transport profile, and data_sharing OFF in its QoS profile).
info     6 codes on 5 pairs (see list -v --explain)
for configuration to apply: transport_viz advise
measurement not enabled (run with --stats)
```

The bridge case is not an error: `different-host` and `shm-not-visible` are information.

**Remedy.** Run both containers with `--network host --ipc host` (in Compose,
`network_mode: host` and `ipc: host`). It gives up isolation: the containers share the host's
network and its `/dev/shm` with every process there. For the split, `ros2 transport advise` prints the
option, the Compose key and the alternative of turning SHM off on one side, each with its
side effects. Run the tool with the same options, too.

**Read more.** [Split IPC namespaces](containers.md#split-ipc-namespaces),
[Run it where the nodes run](how-it-works.md#run-it-where-the-nodes-run),
[Multi-container scenarios](development.md#multi-container-scenarios).

## QoS that does not match

**Symptom.** Publisher and subscription are both listed by `ros2 topic info`, and the
callback never runs.

**Reproduce.** A best-effort publisher and a reliable subscription:

```
ros2 run fastdds_transport_viz unbounded_pub --best-effort &
ros2 run fastdds_transport_viz unbounded_sub > sub.log 2>&1 &
sleep 4
ros2 transport list -v --topic '^/unbounded$'
ros2 transport doctor
```

**What the tool says.** No transport at all, and the reason:

```
TOPIC       TYPE                 PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
    WRITER -> READER                              TRANSPORT  LATENCY  HZ  LOSS  REASON
/unbounded  std_msgs/msg/String  1     1     NONE x1    -            -     qos-incompatible-reliability,!qos-incompatible
    /unbounded_pub@local -> /unbounded_sub@local  NONE       -            -     qos-incompatible-reliability,!qos-incompatible
...
```

```
transport_viz doctor: 1 error, 0 warnings (5 pairs, 3 topics)

error    qos-incompatible-reliability  1 pair on 1 topic
         /unbounded
         fix: Offer RELIABLE on the writer or request BEST_EFFORT on the reader: the reliability of the QoS profile passed to create_publisher / create_subscription in ROS 2.
info     5 codes on 4 pairs (see list -v --explain)
for configuration to apply: transport_viz advise
measurement not enabled (run with --stats)
```

rclcpp prints one warning when the endpoints discover each other (`cat sub.log`):

```
[WARN] [1796024237.876235677] [unbounded_sub]: New publisher discovered on topic '/unbounded', offering incompatible QoS. No messages will be sent to it. Last incompatible policy: RELIABILITY_QOS_POLICY
```

The other policies have a code each: `qos-incompatible-deadline`,
`qos-incompatible-durability`, `qos-incompatible-liveliness`, `qos-incompatible-ownership`
and `qos-incompatible-partition`.

**Remedy.** `ros2 transport advise --topic '^/unbounded$'` prints the line to change on the
publisher or on the subscription, for rclcpp and rclpy:

```
transport_viz advise: 4 actions, 0 codes without one (target jazzy)

[1] code  qos-incompatible-reliability  (alternative 1 of 2)
    topics: /unbounded
    nodes:  /unbounded_pub (writer)

        // rclcpp, /unbounded_pub: the publisher of /unbounded
        // qos is the rclcpp::QoS passed to create_publisher();
        // a plain depth N there becomes rclcpp::QoS(N)
        qos.reliable();

    apply: Make the publisher offer RELIABLE (a C++ node), then rebuild and restart it.
    note:  A RELIABLE writer repeats lost samples and can block in publish() when its history is full.
...
```

Here it is enough to restart the publisher without the flag.

**After the fix.** Save a document before and after, and compare them:

```
ros2 transport list --json > before.json
pkill -f unbounded_pub
ros2 run fastdds_transport_viz unbounded_pub > /dev/null &
sleep 4
ros2 transport list --json > after.json
ros2 transport diff --view detailed before.json after.json
pkill -f unbounded_
```

The rows are those of `after.json`; `~` marks the changed one:

```
   TOPIC              TYPE                               PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
   /parameter_events  rcl_interfaces/msg/ParameterEvent  2     2     SHM x4     -            -     same-host-guid,datasharing-disabled-writer,both-shm-locators,intra-process
   /rosout            rcl_interfaces/msg/Log             2     0     -          -            -     no-matching-reader
~  /unbounded         std_msgs/msg/String                1     1     SHM x1     -            -     same-host-guid,datasharing-disabled-writer,both-shm-locators

changes: ~1 changed
...
```

**Read more.** [Decision rules](how-it-works.md#decision-rules),
[Doctor](how-it-works.md#doctor-a-report-by-code),
[Advise](how-it-works.md#advise-configuration-to-apply),
[`diff`](cli.md#diff-compare-two-documents).

## Large messages over a lossy link

**Symptom.** Small messages are fine and images or point clouds arrive late, with gaps, or
not at all, typically over Wi-Fi.

A message larger than the transport's maximum message size is sent in fragments. A
best-effort reader loses the whole message with one fragment; a reliable one waits for the
resend. With `maxMessageSize` above the MTU, Fast DDS's fragment is in turn split by IP, and
one lost IP fragment loses the whole datagram. What the tool shows is the loss of the link,
and, with `--stats` on the writer's host, the datagrams that leave in 8 or more IP fragments
(`udp-fragmentation-heavy`, information).

**Reproduce.** Not reproduced for this page, hence no output. Two machines are set up as in
[Two physical hosts](development.md#two-physical-hosts); a lossy link between two containers
is the scenario `scripts/integration_test.sh stats_loss_multi_container`, which drops 30 % of
the packets with `tc netem`. Start the nodes with `FASTDDS_STATISTICS` (including
`RTPS_LOST_TOPIC` on the reader's side) and run `ros2 transport list -v --stats`.

**What the tool says.** The `LOSS` column counts the lost packets and the resends, and the
pair gets `rtps-packets-lost`. The loss is counted between the two participants, so every
pair between them shows it. The recorded runs
([verification log](verification-log.md#verification-results)):

- 2026-09-15, `stats_loss_multi_container`: with the talker's packets dropped, 38 lost
  packets on Jazzy, 36 and 45 on Lyrical, and `rtps-packets-lost`. With the listener's
  dropped, the pair showed no loss.
- 2026-09-06, two machines on Wi-Fi: `LOSS` `0` at 1 Hz and a `LATENCY` of about 46 ms mean
  and 93 ms maximum, which includes the clock offset of the two hosts.

Both runs used small messages; a run with large ones has not been recorded.

With `--stats` on the writer's host, a pair whose datagrams leave in 8 or more IP fragments
adds to the `host:` line, in this form (the values are an example, not a recorded run):

```
host: ... | UDP datagrams in many IP fragments: 1 pair(s), the most about 64000 B in 44 IP fragments at MTU 1500 | ...
  !udp-fragmentation-heavy: one lost fragment loses the whole datagram
```

The size is a mean of the pair's datagrams, which can be too low (a finding missed), the MTU
that of the route to the reader, and the fragments those Linux sends. It is information and never changes
the exit code of `doctor`; no recorded run between two hosts has shown it yet.

**Remedy.** The fix text of `rtps-packets-lost`: check the link (Wi-Fi, MTU, switch), raise
the socket buffers (`<sendBufferSize>` / `<receiveBufferSize>` of the transport descriptor,
`net.core.rmem_max`), and use `RELIABLE` where samples must not be lost. The counter of the
resend requests for fragments (nackfrags) is in the JSON `measured.reliability` object. For
`udp-fragmentation-heavy`: the property `fastdds.max_message_size` of the writer's participant
of at most the MTU less 28 bytes (48 over IPv6), so that Fast DDS fragments instead of IP, or
one larger MTU along the whole path. `ros2 transport advise --stats --kind xml` prints that
profile with the number for the MTU of the row. Only the writer's node needs it: the property
bounds what a participant sends, while a `<maxMessageSize>` of a transport descriptor also
sizes its receive buffers, and the node then loses every larger datagram sent to it
([advise](how-it-works.md#advise-configuration-to-apply)).

**Read more.** [RTPS_LOST](statistics.md#rtps_lost),
[Kernel counters of the host](how-it-works.md#kernel-counters-of-the-host),
[The LATENCY, HZ and LOSS columns](how-it-works.md#the-latency-hz-and-loss-columns).

## A receive buffer that overflows

**Symptom.** Over UDP, also on one machine: images or point clouds arrive with gaps, late, or
not at all, while the link is fine.

A large message is a burst of datagrams. When the receiving process does not read them fast
enough, the socket's buffer fills up and the kernel drops the rest. No DDS statistic counts
the drops where they happen.

**Reproduce.** A subscriber that stops reading for four seconds stands for a callback that
takes too long (the buffer size of the host decides how much is lost):

```
export FASTDDS_BUILTIN_TRANSPORTS=UDPv4
P=$(ros2 pkg prefix fastdds_transport_viz)/lib/fastdds_transport_viz
ros2 run demo_nodes_cpp listener > /dev/null 2>&1 &
$P/large_array_pub --size-kb 1000 --period-ms 50 > /dev/null 2>&1 &
$P/large_array_sub > /dev/null 2>&1 &
SUB=$!
sleep 3
(sleep 3; kill -STOP $SUB; sleep 4; kill -CONT $SUB) &
ros2 transport list --view detailed --timeout 6 --quiet 0
```

**What the tool says.** The drops, and the socket's owner; `doctor` reports it and exits 1:

```
TOPIC              TYPE                               PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
...
/large_array       std_msgs/msg/UInt8MultiArray       1     1     UDPv4 x1   -            -     writer-no-shm-locator,reader-no-shm-locator,same-host-guid,datasharing-disabled-writer,type-unbounded,common-udpv4-locator
...
host: this network namespace over 6.0 s: UDP receive-buffer drops 1059 (IPv6 0), send-buffer errors 0 (IPv6 0), failed IP reassemblies 0 (IPv6 0) | net.core.rmem_max 4194304 | sockets of 3 of 3 participant(s) checked
  !udp-receive-buffer-overflow: /large_array_sub lost at least 1044 datagram(s) on UDPv4 port 7411
```

`doctor` names the same: a run on the same commands says `/large_array_sub lost at least 973
datagram(s) on UDPv4 port 7413 (over 6.0 s)` under the code.

A few drops are usual under this load, also when nothing is stopped: without `kill -STOP` 11 of
16 runs named the subscriber, with 1 to 24 datagrams, and the namespace drops as often in a
window in which the tool does not run
([verification log](verification-log.md#verification-results)). That is a warning as well: the
datagrams are lost. Read the number. The first line counts every socket of the namespace, over a slightly longer time than
the second, so the two can differ (1059 and 1044 here).

**Remedy.** The fix text of the code: raise the socket's buffer (`<receiveBufferSize>` of the
UDP transport descriptor), and on the host `net.core.rmem_max` to at least as much. A buffer
only absorbs bursts; a process that is too slow on average needs shorter callbacks or less
data. `ros2 transport advise` prints the `sysctl -w net.core.rmem_max=...` line with twice the
largest buffer a socket can have now, up to a whole MiB. It is one setting for the whole host
and needs root.

**After the fix.** Not tried for this page. The number is to fall while the line still says
that the sockets were checked (`3 of 3 participant(s)`); under a load like this one a few
datagrams, and with them the warning, can remain.

The kernel caps a request above `net.core.rmem_max` without an error, so a profile that asks
for more than the host allows gets only the maximum. When the profile is the one of the tool's
environment, the host line says so, and `doctor` reports `socket-buffer-too-small` and exits 1:

```
host: ... | net.core.rmem_max 4194304 | profile requests receive 8388608 > rmem_max 4194304 | sockets of 3 of 3 participant(s) checked
  !socket-buffer-too-small: the kernel caps the request, the sockets get less
```

Raise the maximum to the request (`sysctl -w net.core.rmem_max=8388608`, kept in a file of
`/etc/sysctl.d`), or lower the profile's value. `ros2 transport advise` prints the line with
the profile's value; it changes the limit of every program on the host and needs root. The tool reads only the profile it was started
with: start it with the nodes' profile file (`FASTRTPS_DEFAULT_PROFILES_FILE` on Humble and
Jazzy (Fast DDS 2.x), `FASTDDS_DEFAULT_PROFILES_FILE` on Lyrical and later (Fast DDS 3.x)). `ss -m` shows twice the capped value
(`rb8388608` for an `rmem_max` of 4194304), since the kernel doubles it for its bookkeeping.

**Read more.** [Kernel counters of the host](how-it-works.md#kernel-counters-of-the-host).

## An interface whitelist entry that matches nothing

**Symptom.** The profile of the nodes restricts a UDP transport to some interfaces
(`<interfaceWhiteList>`), and the nodes hear nothing, or less than they should. With no entry
left Fast DDS logs `[TRANSPORT Error] All whitelist interfaces were filtered out`; an entry
that is left out alone is not logged.

Fast DDS keeps only the entries that are an interface of the host when the
participant is created, among the running interfaces with an address of the transport's
family: a typo, an address of another machine, another spelling of an IPv6 address, an IPv6
address in the whitelist of a UDPv4 transport, or an interface that is not up yet or has no
address is left out. On Fast DDS 2.14 and later an `<interfaces>`/`<allowlist>` of a transport
replaces its `<interfaceWhiteList>`, which is then ignored. **Humble's Fast DDS 2.6 compares addresses only**, so a name such as `lo` or `eth0`
never matches there; Fast DDS 2.13 and later (Jazzy, Lyrical) also take names. Measured with
`demo_nodes_cpp` talker and listener whose only transport whitelists one entry: `127.0.0.1`
delivered on all three distributions, `lo` on Jazzy and Lyrical but not on Humble, and an
address of no interface on none ([verification log](verification-log.md#verification-results)).

**What the tool says.** Started with the nodes' profile file, the tool checks every entry
against the interfaces of its network namespace. On Humble, with `127.0.0.1`, `10.9.9.9` and
`lo`:

```
host: ... | net.core.rmem_max 4194304 | unknown in the profile's interface whitelist: 10.9.9.9, entry 3 of 3 | sockets of 0 of 0 participant(s) checked
  !interface-whitelist-unknown: no interface here has the entry, Fast DDS leaves it out
```

An unknown address is printed; a name is printed only by its position (`entry 3 of 3` is
`lo`), as the tool names no interface. On Jazzy and Lyrical the same profile shows only
`10.9.9.9`. `doctor` reports the code under `environment` and exits 1, also on the saved
`--json` document.

**Remedy.** Correct the entry to an address of an interface of this host (`ip -brief
address`), on Fast DDS 2.13 and later also its name, or start the nodes after the interface is
up. The tool reads only the profile it was started with, and it and the interfaces only at
its start: start it with the nodes' profile file (`FASTRTPS_DEFAULT_PROFILES_FILE` on Humble and
Jazzy (Fast DDS 2.x), `FASTDDS_DEFAULT_PROFILES_FILE` on Lyrical and later (Fast DDS 3.x)) on the
nodes' host and network namespace.

**Read more.** [Kernel counters of the host](how-it-works.md#kernel-counters-of-the-host).

## Unmeasured pairs: the 10-instance limit

**Symptom.** The nodes run with `FASTDDS_STATISTICS`, messages arrive, and `--stats` shows
`measured=none` on the pairs of a writer with many readers. Before Fast DDS 3.5 a statistics
writer reports at most 10 destinations, which concerns Jazzy (Humble has no statistics
module). A tool built with 3.5 or later (Lyrical, Rolling) never shows the warning, not even
for Jazzy nodes that have the limit.

**Why.** Fast DDS before 3.5 creates the statistics DataWriters with the default resource limit
of 10 instances (Jazzy's 2.14; Humble's 2.6 binary has no statistics module). `RTPS_SENT` is
keyed by destination locator, so a node that talks to more than 10 locators (a handful of
peers is enough: every peer has metatraffic, user-data and SHM locators) silently stops
reporting the extra ones. The tool flags this as `!stats-writer-instance-limit-suspected`.

Fast DDS 3.5 made the limit unlimited by default: Lyrical and Rolling (3.6) do not need the
profile for the instance limit - they need it for another reason, see
[Pitfall: stalled counters on Fast DDS 3.6](statistics.md#pitfall-stalled-counters-on-fast-dds-36).
A pair without traffic to its reader gets `delivered-without-measured-traffic` or
`no-traffic-observed` instead. The tool goes by the Fast DDS it is built with, so it misses
the limit when a Lyrical build observes Jazzy nodes, or when a profile of your own sets
`max_instances` again.

**Reproduce** (Jazzy). One talker and twelve listeners:

```
export FASTDDS_STATISTICS="RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC"
for i in $(seq 12); do ros2 run demo_nodes_cpp listener --ros-args -r __node:=listener_$i > /dev/null 2>&1 & done
ros2 run demo_nodes_cpp talker > /dev/null 2>&1 &
sleep 8
ros2 transport list -v --stats --topic '^/chatter$'
ros2 transport doctor --stats --topic '^/chatter$'
```

**What the tool says.**

```
TOPIC     TYPE                 PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
    WRITER -> READER                                             TRANSPORT  LATENCY  HZ  LOSS  MEASURED       REASON
/chatter  std_msgs/msg/String  1     12    SHM x12    -            0     !stats-writer-instance-limit-suspected,same-host-guid,datasharing-disabled-writer,both-shm-locators
    /talker@b25325af2d2e(162) -> /listener_7@b25325af2d2e(70)    SHM        -            0     measured=none  !stats-writer-instance-limit-suspected,same-host-guid,datasharing-disabled-writer,both-shm-locators
    /talker@b25325af2d2e(162) -> /listener_4@b25325af2d2e(71)    SHM        -            0     measured=none  !stats-writer-instance-limit-suspected,same-host-guid,datasharing-disabled-writer,both-shm-locators
...
```

All twelve pairs look like this in this run; the count varies, and in other runs of the same
setup one or two of them were measured. `LATENCY` is empty as well: with two listeners and the same variable, both pairs
were measured and had a latency.

The code is information, so `doctor` does not show it:

```
transport_viz doctor: no errors or warnings (12 pairs, 1 topic)

info     4 codes on 12 pairs (see list -v --explain)
```

**Remedy.** The shipped `statistics.xml` profile on the observed nodes, as
`ros2 transport advise --stats --topic '^/chatter$'` prints it:

```
transport_viz advise: 1 action, 0 codes without one (target jazzy)

[1] env  stats-writer-instance-limit-suspected
    topics: /chatter
    nodes:  /talker (writer)

        ftv_profiles="$(realpath -e -- "$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/statistics.xml")" && export FASTRTPS_DEFAULT_PROFILES_FILE="$ftv_profiles"

    apply: Run it where the nodes start, with this package sourced there, and restart them.
    note:  Profiles for the statistics writers only, needed below Fast DDS 3.5. Fast DDS reads one profiles file per process: merge by hand when the node has one already.
```

**After the fix.** The listeners get the profile too, for their own statistics:

```
ros2 transport list --stats --json --topic '^/chatter$' > before.json
pkill -f demo_nodes_cpp
# Humble, Jazzy (Fast DDS 2.x):
export FASTRTPS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix --share fastdds_transport_viz)/config/statistics.xml
# Lyrical and later (Fast DDS 3.x):
export FASTDDS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix --share fastdds_transport_viz)/config/statistics.xml
for i in $(seq 12); do ros2 run demo_nodes_cpp listener --ros-args -r __node:=listener_$i > /dev/null 2>&1 & done
ros2 run demo_nodes_cpp talker > /dev/null 2>&1 &
sleep 8
ros2 transport list --stats --json --topic '^/chatter$' > after.json
ros2 transport diff -v before.json after.json
pkill -f demo_nodes_cpp
```

Every pair is measured, and the warning is gone:

```
   TOPIC     TYPE                 PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
       WRITER -> READER                                             TRANSPORT  LATENCY              HZ   LOSS  MEASURED                    REASON
~  /chatter  std_msgs/msg/String  1     12    SHM x12    266 µs       0     same-host-guid,datasharing-disabled-writer,both-shm-locators,measured-shm-traffic
~      /talker@b25325af2d2e(541) -> /listener_6@b25325af2d2e(533)   SHM        224 µs (max 375 µs)  1.0  0     measured=SHM 12pkt 1.55 kB  same-host-guid,datasharing-disabled-writer,both-shm-locators,measured-shm-traffic
~      /talker@b25325af2d2e(541) -> /listener_11@b25325af2d2e(542)  SHM        184 µs (max 287 µs)  1.0  0     measured=SHM 11pkt 1.43 kB  same-host-guid,datasharing-disabled-writer,both-shm-locators,measured-shm-traffic
...

changes: ~12 changed
...
```

**Read more.** [Pitfall: the 10-instance limit](statistics.md#pitfall-the-10-instance-limit) for the profile and the distribution lines.

## Data-sharing expected, SHM shown

**Symptom.** Writer and reader are on one host, you expect zero-copy delivery, and the table
says `SHM`.

**Reproduce.** A bounded type (`std_msgs/Int32` on `/bounded`) and an unbounded one
(`std_msgs/String` on `/unbounded`):

```
ros2 run fastdds_transport_viz bounded_pub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz bounded_sub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz unbounded_pub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz unbounded_sub > /dev/null 2>&1 &
sleep 4
ros2 transport list -v --topic '^/(un)?bounded$'
ros2 transport doctor --topic '^/(un)?bounded$'
```

**What the tool says.** Both are `SHM`, with `datasharing-disabled-writer`. `/unbounded` has
`type-unbounded` as well (Jazzy and later): its type can never use data-sharing.

```
TOPIC       TYPE                 PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
    WRITER -> READER                              TRANSPORT  LATENCY  HZ  LOSS  REASON
/bounded    std_msgs/msg/Int32   1     1     SHM x1     -            -     same-host-guid,datasharing-disabled-writer,both-shm-locators
    /bounded_pub@local -> /bounded_sub@local      SHM        -            -     same-host-guid,datasharing-disabled-writer,both-shm-locators
/unbounded  std_msgs/msg/String  1     1     SHM x1     -            -     same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators
    /unbounded_pub@local -> /unbounded_sub@local  SHM        -            -     same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators
...
```

Messages do arrive, so `doctor` has nothing to report:

```
transport_viz doctor: no errors or warnings (2 pairs, 2 topics)

info     4 codes on 2 pairs (see list -v --explain)
measurement not enabled (run with --stats)
```

**Remedy.** `rmw_fastrtps_cpp` announces data-sharing `OFF` unless an XML profile says
otherwise **and** `RMW_FASTRTPS_USE_QOS_FROM_XML=1` is set: with the profile alone, both
topics stay `SHM`. The shipped `datasharing_auto.xml` has the settings that the fix text of
`datasharing-disabled-writer` names. `ros2 transport advise` prints no data-sharing profile,
by design.

**After the fix.**

```
ros2 transport list --json --topic '^/(un)?bounded$' > before.json
pkill -f bounded_
# Humble, Jazzy (Fast DDS 2.x):
export FASTRTPS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix --share fastdds_transport_viz)/config/datasharing_auto.xml
# Lyrical and later (Fast DDS 3.x):
export FASTDDS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix --share fastdds_transport_viz)/config/datasharing_auto.xml
export RMW_FASTRTPS_USE_QOS_FROM_XML=1
ros2 run fastdds_transport_viz bounded_pub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz bounded_sub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz unbounded_pub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz unbounded_sub > /dev/null 2>&1 &
sleep 4
ros2 transport list --json --topic '^/(un)?bounded$' > after.json
ros2 transport diff --view detailed before.json after.json
pkill -f bounded_
```

```
   TOPIC       TYPE                 PUBS  SUBS  TRANSPORT         LATENCY  HZ  LOSS  REASON
~  /bounded    std_msgs/msg/Int32   1     1     DATA_SHARING? x1  -            -     same-host-guid,datasharing-qos-enabled-both,datasharing-domain-ids-match,datasharing-unverified-by-traffic
   /unbounded  std_msgs/msg/String  1     1     SHM x1            -            -     same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators

changes: ~1 changed
...
```

`/unbounded` stays `SHM`: Fast DDS resolves `AUTO` to `OFF` for a type with a string, such as
`String`, or with an unbounded sequence. An upper limit on the string does not help; the JSON
and the web viewer name the members (`data: string`). The `?` is the confidence `likely`; `--stats` can confirm it.

**Read more.** [What ROS 2 nodes announce](data-sharing.md#what-ros-2-nodes-announce),
[Which types can use it](data-sharing.md#which-types-can-use-it),
[Confidence](data-sharing.md#confidence).

## Stale files of killed nodes

**Symptom.** `/dev/shm` grows every time a node crashes or is killed, until new participants
fail to start (`shm-nearly-full`).

**Reproduce.** Kill a talker so that it cannot clean up, then start a talker and a listener:

```
ros2 run demo_nodes_cpp talker > /dev/null 2>&1 &
sleep 4
pkill -9 -f demo_nodes_cpp/talker
ros2 run demo_nodes_cpp talker > /dev/null 2>&1 &
ros2 run demo_nodes_cpp listener > /dev/null 2>&1 &
sleep 4
ros2 transport list --view detailed
ros2 transport doctor
```

**What the tool says.** The pairs are fine; the shared-memory line below them carries the
warning (also when no node is running):

```
TOPIC              TYPE                               PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
/chatter           std_msgs/msg/String                1     1     SHM x1     -            -     same-host-guid,datasharing-disabled-writer,both-shm-locators
...

shared memory: /dev/shm 3.17 MB used of 67.1 MB (63.9 MB free) | Fast DDS 3.11 MB in 5 segment(s) (1 stale), 7 port(s), 0 data-sharing histories
  !shm-stale-files: 1 file(s) without a living owner, run 'fastdds shm clean'
```

```
transport_viz doctor: 0 errors, 1 warning (5 pairs, 3 topics)

warning  shm-stale-files  environment
         fix: Run 'fastdds shm clean' to remove the files whose owner is gone.
info     5 codes on 5 pairs (see list -v --explain)
for configuration to apply: transport_viz advise
measurement not enabled (run with --stats)
```

**Remedy.** `fastdds shm clean`, in the same environment (host or container) and as the same
user as the nodes. It leaves the files in use alone, so running nodes can stay:

```
shm.clean:
4 ports in use
2 segments in use
0 zombie ports cleaned
1 zombie segments cleaned
```

**After the fix.** Look at the shared-memory line again:

```
fastdds shm clean
ros2 transport list --view detailed
pkill -f demo_nodes_cpp
```

```
...
shared memory: /dev/shm 4.83 MB used of 67.1 MB (62.3 MB free) | Fast DDS 2.56 MB in 4 segment(s), 7 port(s), 0 data-sharing histories
```

`ros2 transport diff` does not help here: it compares pairs, and the stale files belong to
none. It says `changes: none` for the documents before and after the cleaning.

**Read more.** [Shared memory of the environment](how-it-works.md#shared-memory-of-the-environment).

## When discovery is the load

The `discovery:` line
([Discovery load](how-it-works.md#discovery-load)) says how many participants there are and,
with `--stats`, how much metatraffic they send; whether that is too much for your network is
for you to judge. `participant_pairs` grows with the square of the `SIMPLE` participants, and
every one of them tells every other one about its endpoints.

One code is about the number, `discovery-participants-high` (warning): 40 or more `SIMPLE`
participants, the tool's own not counted. `doctor` reports it with exit status 1. This is 40
`scale_load` processes of one node each and 20 topics in a Jazzy container (2026-12-03,
Fast DDS 2.14.6):

```
discovery: 40 participants (SIMPLE) in 40 processes on 1 host, 1560 pairs, 820 endpoints
  !discovery-participants-high: 40 or more SIMPLE participants, each discovers every other one
```

```
$ transport_viz doctor
transport_viz doctor: 0 errors, 1 warning (1640 pairs, 22 topics)

warning  discovery-participants-high  environment
         fix: Have fewer participants (the nodes of one process share one: a component container, or a launch file that composes them), or use a Discovery Server, whose clients exchange discovery data with the server and not with each other: ROS_DISCOVERY_SERVER=<ip>:<port> on every node, or ROS2_EASY_MODE=<ip> on Kilted and later.
```

With 39 processes there is no such line and `doctor` exits with 0. 40 is the smallest size
at which, in the [scale verification](development.md#scale-verification), discovery ran into
the 3 s the tool waited by default then (6 s now) on every distribution measured; at 20 it did on Lyrical and not on Jazzy,
the two measured there ([where the number comes from](how-it-works.md#discovery-load)): a sign that
the first two rows below are worth it, not a proof that something is wrong.

A second code is about the traffic, `discovery-traffic-dominant` (information), with `--stats`
only: the nodes sent more metatraffic than everything else together (the **metatraffic** of
the line against its **other**; what they sent to the tool is on neither side), and 10 kB/s
of it or more. It never changes the exit status of `doctor`. This is 12 `scale_load`
processes of one node each with 20 topics, publishing once in 20 s (`--rate 0.05`), in a Jazzy
container with `RTPS_SENT` enabled and the shipped `statistics.xml` (2026-12-03, Fast DDS
2.14.6), one second after they started:

```
discovery: 12 participants (SIMPLE) in 12 processes on 1 host, 132 pairs, 300 endpoints | metatraffic 26.6 kB/s (multicast 1.44 kB/s), to this tool 14.1 kB/s, other 5.28 kB/s over 8.0 s
  !discovery-traffic-dominant: more metatraffic than everything else the nodes sent, 10 kB/s or more
```

What these runs and one on Lyrical (3.6.2) showed, each number one observation of 8 s (the
Jazzy demo row is from a run just before; the Lyrical runs of the 12 processes saw 40 pairs
against 184 on Jazzy, so discovery was not complete when they measured):

| System | Jazzy | Lyrical |
|---|---|---|
| demo talker and listener, 15 s after their start | metatraffic 657 B/s, other 261 B/s: no code | 736 B/s, 214 B/s: no code |
| the 12 processes at `--rate 0.05`, 1 s after their start | 26.6 kB/s, 5.28 kB/s: the code | 21.6 kB/s, 987 B/s: the code |
| the same, more than a minute later | 42.6 kB/s, 8.42 kB/s, and 38.9 kB/s, 6.46 kB/s: the code | 19.9 kB/s, 3.33 kB/s, and 25.6 kB/s, 2.11 kB/s: the code |
| 12 processes at the default `--rate 10`, 20 s after their start | 37.6 kB/s, 67.7 kB/s, and 33.7 kB/s, 67.6 kB/s: no code | 27.0 kB/s, 49.1 kB/s, and 29.7 kB/s, 48.4 kB/s: no code |

- **The two demo nodes stay silent because of the floor**: their metatraffic is more than
  everything else, and little. The 10 kB/s are a choice, not a measured limit: above every
  number of the two demo nodes here and in the table further down, the highest of which is
  7.76 kB/s ([what is compared, and what it does not say](how-it-works.md#discovery-load)).
- **The code did not go away by waiting** where the nodes send next to nothing: it was there
  one second after their start and still more than a minute later. The metatraffic of the 12
  processes was about the same with data (`--rate 10`), and there the code is not said. So it
  says what the traffic is made of, not that something is broken, and that is why it is an
  information: a system that sends little data by design keeps it. What a one-shot run right
  after the start sees of the discovery of the start was not told apart in these runs.
- No code when the line says `at least`, as in a second run with the demo nodes on Jazzy
  (`metatraffic at least 842 B/s`).
- The tool takes part in what it measures: it joins the system for every observation. These
  are single runs in a container with only a loopback interface, no benchmark.

**In the simple view and `doctor`** it is a note and one of the information codes, with exit
status 0. A later run of the same 12 processes at `--rate 0.05` on Jazzy, with the build
that has the code as an information (23.5 kB/s of metatraffic against 11.7 kB/s):

```
note: discovery: discovery is most of what the nodes send
  (discovery-traffic-dominant)
```

```
$ transport_viz doctor --stats
transport_viz doctor: no errors or warnings (184 pairs, 22 topics)

info     9 codes on 184 pairs (see list -v --explain)
```

In the runs of the table the code was still a warning, and `doctor` ended with 1 where
the table says "the code".

A third code is about where the announcements go, `discovery-multicast-over-wifi`
(information, with or without `--stats`): the socket of the discovery traffic of a `SIMPLE`
participant of this host is bound to a wireless interface of this host, or to every address
while there is one, and a process other than the tool listens on the multicast port of
discovery. The announcements of a participant with the default settings then go out over
Wi-Fi as multicast, also when every node is on this host. Wi-Fi commonly sends multicast at
a low rate and without retransmission, and some access points do not forward it, so
discovery between hosts can be slow or incomplete. The line of `-v` has this form (not
recorded; the run that had the code is below):

```
discovery: 2 participants (SIMPLE) in 2 processes on 1 host, 2 pairs, 58 endpoints
  !discovery-multicast-over-wifi: SIMPLE participants of this host use multicast discovery on a Wi-Fi interface
```

It is a sign, not a proof: nothing is measured on the wireless link, and nothing is to be
fixed if discovery works. It is said only for participants of the tool's host and network
namespace, and never when the kernel does not say what the interfaces are
([what has to be true](how-it-works.md#discovery-load)). The rule was tested with fixtures,
and one live run had the code (2026-12-04, single runs): the dev host with its Wi-Fi
interface up, the Jazzy image (Fast DDS 2.14.6) started with `docker run --rm --init
--network host`, `ROS_DOMAIN_ID=57` with no other participant on it, the demo talker and
listener, and 4 s later the tool.

| Setting | Seen | Code | `doctor` | Socket on 21650 (7400 + 250 x 57) |
|---|---|---|---|---|
| defaults | the 2 nodes, `SIMPLE`, discovery ports 21660 and 21662 | `warnings` `["discovery-multicast-over-wifi"]` | `no errors or warnings (5 pairs, 3 topics)`, `info 6 codes`, exit 0 | bound to `0.0.0.0` |
| `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` | 0 pairs | `[]` | exit 0 | none |
| `ROS_LOCALHOST_ONLY=1` | 0 pairs | `[]` | exit 0 | none |
| `config/unicast_discovery.xml` | 0 pairs | `[]` | exit 0 | none |

The simple view of the first row:

```
note: discovery: nodes here use multicast discovery on a Wi-Fi interface
```

**In the last three rows the tool saw no pair**, so that the code is missing there is no
evidence that the setting takes it away; only the missing socket on 21650 was seen. Later
runs say more (Lyrical, Fast DDS 3.6.2, on real Wi-Fi unless said otherwise; the rows of 2026-12-04 to 2026-12-08
on #387 in the [verification log](verification-log.md#verification-results); single runs
unless a count is given, and nothing was measured on the wireless link):

- **A Wi-Fi-only host.** The tool saw the pair and the code went away with
  `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST`, with `ROS_STATIC_PEERS` and `LOCALHOST`, with a
  Discovery Server and with `config/unicast_discovery.xml`. With the Discovery Server the
  nodes are not `SIMPLE` either, so it is not known whether the code went away for the
  missing socket or for the missing `SIMPLE`.
- **Two hosts on one Wi-Fi network.** With the defaults and with `ROS_STATIC_PEERS` alone the
  code was said while the nodes of the two hosts discovered each other; with a Discovery
  Server it was not. With `ROS_STATIC_PEERS` and `LOCALHOST`, and with
  `unicast_discovery.xml`, neither host had a socket on the multicast port and the code was
  not said, but with the build of the time the tool saw the pair in one run of twelve
  ([#397](https://github.com/atinfinity/fastdds_transport_viz/issues/397)): for these settings the
  missing code is not evidence that the tool saw the link and judged it right. After the fix of
  [#404](https://github.com/atinfinity/fastdds_transport_viz/pull/404) the tool saw the pair in 6
  of 6 runs with the profile that lists both hosts and, with `--quiet 5`, in 3 of 3 for each
  `LOCALHOST` setting (with the default `--quiet`, 4 of 6 with the other host only and 1 of 3
  with both); with the profile that lists only the other host it still saw none (the
  row of 2026-12-05 on #397, which does not record the code).
- **A mixed host**, the talker with `unicast_discovery.xml` and the listener with the
  defaults: the code was said in all thirteen runs, with 0 pairs. In the eight runs that recorded
  it, the tool never saw the talker, so the runs do not say whether the socket of one process leads to a report about
  another; the runs of 2026-12-05 below show that it does.
- **Custom ports** (Humble, Jazzy and Lyrical in containers that have only `lo`; on 2026-12-08
  Jazzy and Lyrical on a host with Wi-Fi up). The rule looked at port 7400 + 250 x domain, so
  a participant whose profile changes `portBase` or `domainIDGain` listened on another port
  and did not get the code. The rule now reads the tool's own multicast port: with the same
  profile for the talker and the tool, the code was said on Wi-Fi on 2026-12-08 (Jazzy and
  Lyrical, 2 of 2 each), where the build before the change (2abe7c7) said nothing
  (Jazzy 2 of 2, Lyrical 1 of 1).
- **Whose socket listens, and a mixed host** (Jazzy, Fast DDS 2.14.6, 3 runs per case).
  Every participant, `LOCALHOST` and `unicast_discovery.xml` ones included, binds its
  unicast discovery port to `0.0.0.0`; only a default participant has a socket on the
  multicast port. So next to a default participant a `LOCALHOST` participant meets the
  conditions too; the code is one line for the host and was said in every such run. With
  only `LOCALHOST` nodes, or only `unicast_discovery.xml` nodes with their peer, and a plain
  UDP socket of another process on the multicast port, **the code was said in 6 of 6 runs
  although no participant listened there**: a false report. A tool with the default settings
  did not see a `LOCALHOST` listener next to a default talker (3 of 3), and
  `unicast_discovery.xml` without `ROS_STATIC_PEERS` found no other participant on the same
  host at all.
- **Several interfaces** (the defaults on Jazzy and Lyrical, the whitelists on Jazzy only, the dev host with its Wi-Fi interface and the
  Docker bridge up; its wired interface was down during these runs). With the defaults a
  participant announced the addresses of both interfaces and the code was said (6 of 6). With an
  interface whitelist that keeps only the bridge the code went away (3 of 3), as the
  participant was no longer on Wi-Fi at all and did not find the other host's nodes; with one that keeps
  only the Wi-Fi interface it stayed (3 of 3). A whitelisted participant binds the multicast
  port to its address and to `239.255.0.1`; the second socket is the listener the rule sees.
- **Wired and Wi-Fi both up** (2026-12-08; the defaults on Jazzy and Lyrical, the whitelist on
  Jazzy only; the dev host with its wired and Wi-Fi interfaces up on two different subnets,
  the other host on the Wi-Fi one only). With the defaults a participant bound its sockets to
  `0.0.0.0`, announced the addresses of both interfaces, reached the other host over
  `UDPv4`, and the code was said (6 of 6). With an interface whitelist that keeps only the
  wired interface the code went away (3 of 3): the sockets were on the wired address and
  `239.255.0.1`, the participant announced the wired address only, and it and the other host's nodes,
  which are not on that network, did not find each other.
- **IPv6** (Jazzy, UDPv6 only on every participant of both hosts). The nodes of the two hosts
  did not find each other (3 of 3), and the code was not said: the rule then read only
  `/proc/net/udp`, so a participant that used IPv6 only was never reported. IPv6 multicast
  did not cross that Wi-Fi network while IPv6 unicast did. With both hosts' IPv6 addresses
  in `initialPeersList` (Lyrical, 3 of 3) the nodes connected, the tool saw the pair over
  `UDPv6`, and the code was still not said, although a socket on the multicast port was
  bound to `::` in `/proc/net/udp6`. Since then the rule reads `/proc/net/udp6` too and
  applies the same conditions to a `SIMPLE` participant that announces a UDPv6 locator
  ([#387](https://github.com/atinfinity/fastdds_transport_viz/issues/387)); with the same
  two hosts and profiles and a build of that change the code was said (Lyrical, 3 of 3).

Also checked on 2026-12-08: a talker on the default Docker bridge got another host id, and
the code was not said ([#387](https://github.com/atinfinity/fastdds_transport_viz/issues/387)).
A participant in another network namespace has the tool's host id only when its namespace
has the same IPv4 addresses, as Fast DDS derives the host id from them (read in its
sources, not tried). The blind spot of the next
paragraph was checked between the two hosts on 2026-12-07 without a capture (Lyrical, one
run): with `unicast_discovery.xml` and both hosts as peers on the talker and the listener,
neither bound the multicast port, the code was not said and the listener heard the talker,
while a socket on the other host that joined the group on its Wi-Fi interface received 14
announcements from each of the two nodes in 30 s. Every
system with the default settings has this code on a host whose Wi-Fi is up when the tool runs in that host's network, and it changes
nothing when discovery works.

In the table below, the last row is the
remedy when all nodes are on one host (`ROS_LOCALHOST_ONLY=1` on Humble), and the Discovery
Server and Easy Mode are those between hosts. With `ROS_STATIC_PEERS` and the default range
the code stays, and so do the multicast announcements; with `config/unicast_discovery.xml`
added the code goes away although the announcements still go to the group (the last row of
the measurements below): the code sees who listens on the multicast port, not who sends.
`ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` together with `ROS_STATIC_PEERS` is what ROS 2
has for named hosts without multicast; in the Wi-Fi runs above it left no socket on the
multicast port and no code, and it is not in the measurements below.

Nothing is to be fixed when the nodes send little data by design. If more data was expected,
look for what does not arrive. For less discovery, the table is what can be done, and the
measurements under it say why to measure again afterwards: a Discovery Server takes away the
multicast and the pairs, not always the bytes.

| Remedy | Where | What to set |
|---|---|---|
| Fewer participants: put nodes into one process (composition). The nodes of a process share one participant | all | `component_container` with `ros2 component load`, or a launch file |
| Discovery Server: clients exchange discovery data with the server instead of with everybody by multicast | all | `ROS_DISCOVERY_SERVER=<ip>:<port>` on the nodes; the server is `fastdds discovery -i 0 -l <ip> -p <port>` on Humble and Jazzy, `fastdds discovery -l <ip> -p <port>` on Lyrical |
| Easy Mode: a Discovery Server per host that Fast DDS starts itself | Fast DDS 3.2+ (Kilted, Lyrical, Rolling) | `ROS2_EASY_MODE=<ip>`. It also moves user data between hosts to TCP ([how it works](how-it-works.md#run-it-where-the-nodes-run)) |
| Named peers, for a network that does not carry multicast | Jazzy and later | `ROS_STATIC_PEERS=<other host>;<this host>` with `config/unicast_discovery.xml` ([Two physical hosts](development.md#two-physical-hosts) says why both); it does not stop the multicast announcements, see below |
| | Humble, which does not have that variable | an XML profile with an `initialPeersList`, and the locator list of `config/unicast_discovery.xml` |
| No discovery traffic on the network, when all nodes are on one host | Jazzy and later | `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` |

The two rows of named peers and the Discovery Server are also the remedy of
`multicast-unavailable` (information): the tool finds other hosts by multicast, sees none,
and no interface of this host that is up, loopback aside, has the `MULTICAST` flag, as on a
host whose only network is a tunnel or VPN interface. The `host:` line then has, in this
form (not a recorded run):

```
host: ... | interfaces that carry multicast: 0 | ...
  !multicast-unavailable: SIMPLE discovery finds other hosts by multicast
```

It is a sign, not a proof ([Kernel counters of the host](how-it-works.md#kernel-counters-of-the-host)
says what it does not see), and nodes of one host find each other all the same. If the
interface does carry multicast, `ip link set <interface> multicast on` sets the flag.

The tool has to run with the same settings as the nodes. On one machine, each of these
was run with the demo talker and listener (`RTPS_SENT` enabled, without the shipped `statistics.xml`).
The two numbers are two observations of 10 s, the first a few seconds after the nodes
started and the second right after it. They show what moves where and are no benchmark: they
differ from run to run, by more than ten times for the Discovery Server on Lyrical, and the
tool takes part in what it measures. `ROS_STATIC_PEERS` was the host's own address.

| Nodes | Metatraffic, Jazzy (2.14.6) | Metatraffic, Lyrical (3.6.2) |
|---|---|---|
| defaults: 2 participants, 2 pairs | 644, 608 B/s, of which multicast 304, 304 | 1.01 kB/s, 418 B/s, of which multicast 313, 209 |
| both composed in one container: 1 participant, 0 pairs | 152, 152 B/s, all multicast | 157, 313 B/s, all multicast |
| Discovery Server: 2 clients, 1 server, 0 pairs | 2.35, 1.96 kB/s, multicast 0 | 490 B/s, 7.76 kB/s, multicast 0 |
| Easy Mode: 2 clients, 1 server, 0 pairs | - | at least 246, 393 B/s (the server does not report), multicast 0 |
| `LOCALHOST`: 2 participants, 2 pairs | at least 633, 912 B/s, multicast 0; other 978 B/s, 1.52 kB/s | at least 899, 935 B/s, multicast 0; other 9.13, 19.8 kB/s |
| `ROS_STATIC_PEERS` and `unicast_discovery.xml`, range unchanged: 2 participants, 2 pairs | at least 857 B/s, 1.22 kB/s, multicast still 203, 304 | 977 B/s, 1.27 kB/s, multicast still 209, 313 |

On Humble the Discovery Server, composition and initial peers gave the same participants and pairs,
and the traffic cannot be measured there (no statistics module).

- **A server does not make the metatraffic small by itself.** With two nodes on Jazzy there
  was more of it, and on Lyrical in one observation of two. What goes away is the multicast and
  the pairs.
- **Multicast stays with named peers.** In the last row the announcements still go to
  `239.255.0.1:7400` with the default range, next to the peers' unicast ports.
- **`LOCALHOST` has a cost of its own on one machine.** A node announces itself to a row
  of loopback ports whether or not anybody listens there: on Lyrical the 32 even ports from
  7410 to 7472. The ports nobody announced are in **other**, so add up the line instead of comparing its first
  number. (Without `statistics.xml` the Jazzy nodes report
  [10 locators](#unmeasured-pairs-the-10-instance-limit) at most: their numbers marked `at least` may be too low.)

**Read more.** [Run it where the nodes run](how-it-works.md#run-it-where-the-nodes-run),
[Two physical hosts](development.md#two-physical-hosts).

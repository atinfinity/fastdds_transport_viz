# Getting started

This page takes you from a plain ROS 2 installation to the first `ros2 transport list`,
with statistics and the web viewer. Everything runs on Linux; the tool observes Fast DDS,
so the nodes you look at must use `rmw_fastrtps_cpp` (the default RMW of Jazzy, Lyrical
and Rolling) or `rmw_fastrtps_dynamic_cpp` (Humble, Jazzy and Lyrical; Rolling no longer
ships it). How it differs from `ros2 doctor`, `rqt_graph` and Fast DDS Monitor is in
[Compared with other tools](comparison.md).

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    S1["1. Build it"]
    S2["2. First run<br/>ros2 transport list"]
    S3["3. Measure<br/>--stats"]
    S4["4. Keep watching<br/>--watch"]
    S5["5. See it in the browser<br/>transport_viz_web"]
    S1 --> S2
    S2 --> S3
    S3 --> S4
    S4 --> S5
```

| ROS 2 distribution | Fast DDS | Notes |
|---|---|---|
| Humble (Ubuntu 22.04) | 2.6 | prediction only: the Humble binary has no statistics module, so `--stats` measures nothing; same-host peers show only their SHM locator (see [how-it-works](how-it-works.md#fast-dds-26-ros-2-humble)) |
| Jazzy (Ubuntu 24.04) | 2.14 | primary target |
| Lyrical (Ubuntu 26.04) | 3.6 | current LTS |
| Rolling | 3.x | best effort (CI allows failures) |

Kilted was supported through 1.0.0 and is out of scope from 1.1.0 on, as its EOL is in
December 2026; the `1.0.0` tag still builds and runs there.

## 1. Build it

Three packages live in `src/`: `fastdds_transport_viz` (the C++ tool), `fastdds_transport_viz_cli`
(the `ros2 transport` command) and `rqt_transport_viz` (the [rqt panel](rqt.md)). Build them in a colcon workspace like any other ROS 2
package.

### Native (recommended)

Prerequisites: a ROS 2 desktop or base installation, `python3-colcon-common-extensions`
and `rosdep` (`sudo rosdep init && rosdep update` once).

```
mkdir -p ~/ws/src && cd ~/ws
git clone https://github.com/atinfinity/fastdds_transport_viz.git src/fastdds_transport_viz
source /opt/ros/jazzy/setup.bash              # or humble / lyrical / rolling
rosdep install --from-paths src --ignore-src -y
colcon build --symlink-install
source install/setup.bash
```

`rosdep` installs the build dependencies (`rclcpp`, Fast DDS headers, `nlohmann-json`),
the runtime ones (`rmw_fastrtps_cpp`) and the test
dependencies (including `demo_nodes_cpp` for the examples). Those of the [rqt panel](rqt.md) are 500 MB or more where rqt is not installed yet:
add `--skip-keys "python_qt_binding rqt_gui rqt_gui_py"` if you do not use it; everything else
works without them. `source install/setup.bash` is needed in every shell that runs the tool;
it also registers the `ros2 transport` command.

### Docker: prebuilt image (GHCR)

Every release from 2.1.0 on is published as a ready-to-run image, for x86_64 and arm64:

| Tag | Contents |
|---|---|
| `ghcr.io/atinfinity/fastdds_transport_viz:jazzy` (`:latest`) | the newest release on ROS 2 Jazzy |
| `ghcr.io/atinfinity/fastdds_transport_viz:humble`, `:lyrical` | the newest release on Humble / Lyrical |
| `ghcr.io/atinfinity/fastdds_transport_viz:<X.Y.Z>-<distro>` | one release, e.g. `2.1.0-jazzy` |

The images hold the [newest release](https://github.com/atinfinity/fastdds_transport_viz/releases). What was merged after it, listed under
Forthcoming in the [CHANGELOG](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz/CHANGELOG.rst),
needs a build, native or in the development image.

The image is `ros:<distro>-ros-core` with both packages installed (and `demo_nodes_cpp`
for the examples); it runs `ros2 transport list` unless given another command. To observe
the nodes on the Docker host, run it on the host's network and IPC namespace, with the
tag of the nodes' distribution:

```
docker run --rm --net host --ipc host ghcr.io/atinfinity/fastdds_transport_viz:jazzy \
    ros2 transport list -v
```

Without `--net host` the container discovers nothing on the host. Without `--ipc host` it
has a `/dev/shm` of its own: the pairs are still predicted, but the shared-memory line
reports `!shm-not-visible` and describes the container instead of the host. This works on a
Linux Docker host only: the host network of Docker Desktop (macOS, Windows) is that of its
VM, not of the machine the nodes run on. For nodes in containers or Pods, see [Containers and Kubernetes](containers.md).

The container starts with a clean environment, so pass on with `-e` whatever the nodes
set for discovery and the RMW; a difference hides nodes or changes the prediction:

- `ROS_DOMAIN_ID`
- `RMW_IMPLEMENTATION` (`rmw_fastrtps_cpp` in the image; `rmw_fastrtps_dynamic_cpp` is
  installed too, except on Rolling, which no longer ships it)
- `ROS_AUTOMATIC_DISCOVERY_RANGE` and `ROS_STATIC_PEERS` (Jazzy and later),
  `ROS_LOCALHOST_ONLY` (Humble)
- `ROS_DISCOVERY_SERVER`, `ROS2_EASY_MODE`
- `FASTDDS_DEFAULT_PROFILES_FILE` / `FASTRTPS_DEFAULT_PROFILES_FILE`, with the file
  mounted at the same path (`-v /path/profiles.xml:/path/profiles.xml:ro`)

The web viewer of [section 5](#5-see-it-in-the-browser), on `http://127.0.0.1:8765/` of the
host (the container is on the host's network, so the default `127.0.0.1` is the host's):

```
docker run --rm -it --net host --ipc host ghcr.io/atinfinity/fastdds_transport_viz:jazzy \
    ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1
```

The tool runs as root in the container, so the SHM files its participant creates in the
host's `/dev/shm` belong to root. Stop it with Ctrl-C (hence `-it`): a container that is
killed instead (`docker kill`, or a `docker stop` that times out) leaves segments that show
as `!shm-stale-files`, and a normal user cannot delete them. Remove them with the image of
the same distribution; `fastdds shm clean` of Humble and Jazzy (Fast DDS 2.x) handles the
`fastrtps_*` files only, that of Lyrical (3.x) the `fastdds_*` files only:

```
docker run --rm --ipc host ghcr.io/atinfinity/fastdds_transport_viz:jazzy fastdds shm clean
```

### Docker: development image

The repository ships a `compose.yaml` with a development image (`ros:jazzy`, or
`ROS_DISTRO=humble` / `lyrical` / `rolling`), the repository mounted at `/ws`, and `ipc: host` so that
the tool sees the host's shared memory:

```
docker compose build
docker compose run --rm dev bash
colcon build --symlink-install && source build/$ROS_DISTRO/install/setup.bash
```

The rest of this page works the same inside that shell. The container has its own
network namespace, so it can observe nodes running in the same container but not nodes
on the Docker host; [development.md](development.md#docker-environment) explains the
`hostnet` service for that.

## 2. First run

Start two demo nodes and look at them:

```
ros2 run demo_nodes_cpp talker &
ros2 run demo_nodes_cpp listener &
ros2 transport list
```

```
TOPIC              PUBS  SUBS  TRANSPORT  VERDICT
/chatter           1     1     SHM x1     ok: shared memory
/parameter_events  2     2     SHM x4     ok
/rosout            2     0     -          no subscriber

details: -v  (pairs, types, reason codes; --explain says what they mean)
```

One row per topic, with a verdict in words: the samples of `/chatter` go through shared memory.
A topic with a problem has it below its row, with a fix
([cli.md](cli.md#simple-and-detailed)). Then the same nodes in detail:

```
ros2 transport list -v --explain --topic '^/chatter$'
```

```
TOPIC     TYPE                 PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
/chatter  std_msgs/msg/String  1     1     SHM x1     -        -   -     same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators
  /talker -> /listener                   SHM        -        -   -     same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators

shared memory: /dev/shm 2.62 MB used of 67.1 MB (64.5 MB free) | Fast DDS 2.56 MB in 4 segment(s), 7 port(s), 0 data-sharing histories
host: this network namespace over 3.5 s: UDP receive-buffer drops 0 (IPv6 0), send-buffer errors 0 (IPv6 0), failed IP reassemblies 0 (IPv6 0) | net.core.rmem_max 4194304 | sockets of 2 of 2 participant(s) checked

Reason codes:
  both-shm-locators
      Both endpoints announce a shared-memory locator ...
```

What you are looking at:

- one row per topic, then (with `-v`) one row per writer → reader pair with the
  predicted transport and the reason codes that led to it (`--explain` prints their
  descriptions; `ros2 transport codes` lists every code). Without `--explain`, a terminal shows only
  the codes that are a problem ([cli.md](cli.md#the-reason-column));
- the `shared memory:` line describes the `/dev/shm` of the environment the tool runs
  in ([how-it-works.md](how-it-works.md#shared-memory-of-the-environment));
- the `host:` line is what the kernel of this machine counted while the tool observed
  ([how-it-works.md](how-it-works.md#kernel-counters-of-the-host));
- the `discovery:` line counts what there is to discover and, with `--stats`, the metatraffic
  ([how-it-works.md](how-it-works.md#discovery-load)).

Make a second listener that cannot use shared memory and watch the verdict change:

```
FASTDDS_BUILTIN_TRANSPORTS=UDPv4 ros2 run demo_nodes_cpp listener &
ros2 transport list --topic '^/chatter$'
```

```
TOPIC     PUBS  SUBS  TRANSPORT         VERDICT
/chatter  1     2     SHM x1, UDPv4 x1  warning: 1 of 2 pairs
  ! /talker@local -> /listener@local: same host, but the reader has no shared
    memory transport (reader-no-shm-locator)
    fix: Enable SHM on the reader's participant: unset
      FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS
      2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM
      <transport_descriptor> to its XML participant profile.

details: -v  (pairs, types, reason codes; --explain says what they mean)
```

The tool needs nothing from the observed nodes for this: the verdicts come from the
discovery data every Fast DDS participant announces anyway.

!!! note "Run it where the nodes run"
    Discovery data is only visible from the same DDS domain, and shared memory only
    from the same IPC namespace. Run the tool with the same environment variables
    (`ROS_DOMAIN_ID`, `FASTDDS_BUILTIN_TRANSPORTS`, XML profile, Discovery Server
    settings) and in the same network/IPC namespace as the nodes you observe. See
    [how-it-works.md](how-it-works.md#run-it-where-the-nodes-run).

## 3. Measure instead of predict (`--stats`)

Predictions can be confirmed with the Fast DDS statistics module, which the observed
nodes have to enable through an environment variable before they start:

```
export FASTDDS_STATISTICS="RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC"
# Humble, Jazzy (Fast DDS 2.x):
export FASTRTPS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/statistics.xml
# Lyrical and later (Fast DDS 3.x):
export FASTDDS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/statistics.xml
ros2 run demo_nodes_cpp talker &
ros2 run demo_nodes_cpp listener &
ros2 transport list -v --stats
```

The pair row now has `LATENCY`, the write-to-notification
latency of the pair (the mean; `--wide` adds the max and the measured packets, `measured=SHM 47pkt 3.20 kB`), `HZ` the samples per second that reached the reader
(`≥` when part of the statistics was lost and the value is a lower bound), `LOSS` lost and
resent packets. A host id and process ids are shown only where they are needed to tell nodes apart. The profile file
lifts a resource limit of the statistics writers; [statistics.md](statistics.md) explains
the topics and the pitfall it avoids.

## 4. Keep watching

```
ros2 transport list --watch --stats --interval 2
```

re-observes every two seconds and marks what changed since the previous frame (`+`
appeared, `~` changed, `-` disappeared). Keys: `q` quit, `p` pause, `d` simple or
detailed view, `v` pairs, `e` legend, `a` all topics under headings by kind (then unfolded, then off), `l` locators, `f` fixes (`--advise`), arrow
keys, PgUp, PgDn, Home and End scroll a table that is longer than the terminal, `?` help.

## 5. See it in the browser

```
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1
# transport_viz_web: listening on http://127.0.0.1:8765/  (serving .../share/fastdds_transport_viz/web)
```

Open the URL: hosts are columns, nodes are boxes, pairs are arrows colored by transport,
updated live. `ros2 transport list --json > snapshot.json` produces a document that
the same page (`web/index.html`) can open offline. See [web-viewer.md](web-viewer.md).

The server listens on `127.0.0.1` only. In the Docker environment, start the shell with the
viewer's port published and listen on every address inside the container, so that the
browser on the host reaches it:

```
docker compose run --rm --service-ports dev bash
ros2 run fastdds_transport_viz transport_viz_web --bind 0.0.0.0 --stats --interval 1
```

The same `--bind 0.0.0.0` lets a laptop look at a robot.

## 6. Command reference

Every command (`list`, `diff`, `whatif`, `doctor`, `check`, `advise`, `codes`) with its synopsis, options
and exit status is in [Command line](cli.md).

## First checks when something is off

`ros2 transport list --advise` prints, under each pair and in the legend, what to change
to get past the reason codes in use (`fix reader-no-shm-locator: Enable SHM on the
reader's participant: unset FASTDDS_BUILTIN_TRANSPORTS ...`); `ros2 transport codes` lists
the remedy of every code, and `ros2 transport advise` prints the configuration itself (XML
profile, environment line, container option; see
[CLI reference](cli.md#advise-configuration-to-apply)). [Common pitfalls](pitfalls.md)
walks through eight problems from the symptom to the fix. The table below covers what is not a
reason code.

| Symptom | Check |
|---|---|
| `ros2: error: argument Call ... invalid choice: 'transport'` | `source install/setup.bash` in this shell (`build/$ROS_DISTRO/install/setup.bash` in the Docker image); `fastdds_transport_viz_cli` must be built in the same workspace. |
| `RMW is rmw_cyclonedds_cpp; this tool observes Fast DDS ...` (exit 1) | the tool only works on Fast DDS: set `RMW_IMPLEMENTATION=rmw_fastrtps_cpp` (or `rmw_fastrtps_dynamic_cpp`, or unset it on a distro whose default is Fast DDS) in the shell that runs the tool. |
| no topics at all | same `ROS_DOMAIN_ID` as the nodes? `ROS_AUTOMATIC_DISCOVERY_RANGE=OFF` limits every participant to itself. With a Discovery Server the tool needs the same `ROS_DISCOVERY_SERVER` (it becomes a SUPER_CLIENT automatically). |
| nodes on another machine are missing | the other machine must be reachable by multicast, or listed in `ROS_STATIC_PEERS`, or both sides use a Discovery Server. To see the nodes of several machines in one view, see [Multiple hosts](multiple-hosts.md). |
| `!stats-not-enabled-on-writer` with `--stats` | the node was started without `FASTDDS_STATISTICS` (the variable must be set before the node starts), or its participant has the SHM transport only: the tool's statistics readers listen on UDP or TCP. |
| `!stats-samples-lost`, or `warning: ... statistics samples were lost` | the tool did not receive part of the statistics and at least one pair with proven deliveries shows no measured packet (`stats.pairs_delivered_unmeasured`), so a pair can read `(unmeasured, delivered)` or `none(delivered)` although it carries traffic. A loss that cost no measurement shows as `N sample(s) lost` without this warning. Enable statistics on fewer nodes, or keep `FASTDDS_STATISTICS` to the aliases you need (`RTPS_SENT_TOPIC;RTPS_LOST_TOPIC` is enough for the transports). A longer `--timeout` does not help: it collects more of the loss, not less. `--json` counts them in `stats.samples_lost`, of which `stats.samples_lost_latency` is the best-effort `HISTORY_LATENCY` part that costs no pair its measurement and is left out of the warning; `stats.samples_lost_at_start` is the normal burst from before the readers matched and never warns. |
| `!shm-not-visible` | the nodes use another `/dev/shm` (another container or host); the shared-memory line describes the tool's environment only. |
| `!shm-ipc-namespace-split` on a `NONE` pair | the two nodes have the same host id but different `/dev/shm` (host network, separate IPC namespaces), so the listener receives nothing although Fast DDS selected SHM or data-sharing. Give both containers `ipc: host`, or disable SHM (and data-sharing) on one side (`--advise` prints the remedy). |
| `!shm-stale-files` | crashed processes left segments behind; `fastdds shm clean` removes them. |
| `!udp-receive-buffer-overflow` | a node reads its UDP socket too slowly, and the kernel dropped datagrams; see [pitfalls.md](pitfalls.md#a-receive-buffer-that-overflows). |
| `!socket-buffer-too-small` | the profile of the tool's environment asks for a UDP socket buffer above `net.core.rmem_max` or `wmem_max`, and the kernel gives less; see [pitfalls.md](pitfalls.md#a-receive-buffer-that-overflows). |
| `!interface-whitelist-unknown` | an entry of the interface whitelist of the tool's profile is on no interface of this host (a typo, an interface not up yet, or a name on Humble, whose Fast DDS 2.6 takes addresses only), and Fast DDS leaves it out; see [pitfalls.md](pitfalls.md#an-interface-whitelist-entry-that-matches-nothing). |
| `!udp-fragmentation-heavy` | with `--stats`, a writer on this host sends UDP datagrams that Linux splits into 8 or more IP fragments at the MTU of the route, and one lost fragment loses the whole datagram; information only. See [pitfalls.md](pitfalls.md#large-messages-over-a-lossy-link). |
| `!multicast-unavailable` | the tool finds other hosts by multicast (`SIMPLE` discovery), sees none, and no network interface that is up, loopback aside, has the `MULTICAST` flag (a tunnel or VPN interface, or the flag turned off). A sign, not a proof; information only. Name the other hosts with `ROS_STATIC_PEERS` or use a Discovery Server ([pitfalls.md](pitfalls.md#when-discovery-is-the-load)), or `ip link set <interface> multicast on`. |
| `!discovery-participants-high` | 40 or more participants use `SIMPLE` discovery, and each of them discovers every other one; the smallest size at which, in the scale verification of this tool, discovery took the tool more than 3 s (its timeout then, 6 s now) on every distribution measured. A sign, not a proof. Put nodes into one process or use a Discovery Server ([pitfalls.md](pitfalls.md#when-discovery-is-the-load)). |
| `!discovery-traffic-dominant` | with `--stats`, the nodes sent more metatraffic (discovery) than everything else together, and 10 kB/s of it or more; the 10 kB/s are a floor meant to keep a small idle system silent, a choice and not a measured limit. An information that says what the traffic is made of, not that something is wrong: a system that sends little data by design keeps it. If more data was expected, look for what does not arrive; for less discovery, have fewer participants or use a Discovery Server ([pitfalls.md](pitfalls.md#when-discovery-is-the-load)). |
| `!discovery-multicast-over-wifi` | the discovery socket of a `SIMPLE` participant of this host is bound to a wireless interface of this host (or to every address while there is one), and a process other than the tool listens on the multicast port of discovery: the announcements of a participant with the default settings go out over Wi-Fi as multicast, where multicast is often slow and sometimes not forwarded. An information and a sign, not a proof: every system with the default settings has it on a host whose Wi-Fi is up when the tool runs in that host's network, and it changes nothing when discovery works. Nothing is measured on the link, and it is not said when the kernel does not say what the interfaces are. Nothing to fix if discovery works; otherwise `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` on one host, or a Discovery Server between hosts ([pitfalls.md](pitfalls.md#when-discovery-is-the-load)). |
| pairs the system does have are missing, or `warning: discovery was still in progress (...)` | the run stopped while the nodes were still announcing their endpoints: it ends after `--quiet` seconds without discovery events, and a large system falls silent between two batches. Re-run with the values the message names (`--quiet 3 --timeout 10` is a good start; with `--stats`, `--quiet 3 --timeout 60`). A longer wait does not help a participant that is unreachable or creates no endpoint: it stays without endpoints, and when the message counts one that `had no endpoint discovered`, it says so itself. `--json` says the same in `discovery.complete` (`false`), and such a document is not worth diffing. |
| the tool shows up as a node | it does not: its own node `/_transport_viz_<pid>` and participant are filtered out. If you see it, please open an issue with `--json` output. |

Next: [How it works](how-it-works.md) for the decision rules, or
[Architecture](architecture.md) if you want to change the tool.

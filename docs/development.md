# Development, verification and tests

## Docker environment

The repository ships a `compose.yaml` and `docker/Dockerfile` based on `ros:jazzy`
(multi-arch: x86_64 and arm64). `ROS_DISTRO=lyrical docker compose build` (or `rolling`)
builds the same environment on Fast DDS 3.x, `ROS_DISTRO=humble` on Fast DDS 2.6; the image is tagged
`fastdds_transport_viz:<distro>` and every `docker compose` command below then needs
the same `ROS_DISTRO` in the environment. The image upgrades the base's ROS packages before
installing its own: `ros:<distro>` lags the apt repo, and a freshly published `demo_nodes_cpp`
next to the preinstalled typesupport dies with an undefined symbol
([#162](https://github.com/atinfinity/fastdds_transport_viz/issues/162),
[#171](https://github.com/atinfinity/fastdds_transport_viz/issues/171)).

```
docker compose build
docker compose run --rm dev bash       # shell in the dev container, repo mounted at /ws
colcon build --symlink-install
source build/$ROS_DISTRO/install/setup.bash
```

Each image builds into its own tree in the repository, `build/<distro>/{build,install,log}`:
the image's colcon defaults (`COLCON_DEFAULTS_FILE`) and `COLCON_LOG_PATH` set the bases,
so plain `colcon build`, `colcon test` and `colcon test-result` use them, and the
entrypoint of every container sources `build/<distro>/install/setup.bash` when it exists.
Switching `ROS_DISTRO` never reuses another distribution's CMake caches or setup files,
and `colcon test-result` only sees that distribution's results; `rm -rf build/<distro>`
starts one over. A top-level `install/` is no longer sourced (the entrypoint says so on
stderr). Native builds and CI keep colcon's default `build/` and `install/`
([#123](https://github.com/atinfinity/fastdds_transport_viz/issues/123)).

Every compose service takes `RMW_IMPLEMENTATION` from the host shell (default
`rmw_fastrtps_cpp`), so `RMW_IMPLEMENTATION=rmw_fastrtps_dynamic_cpp docker compose run
--rm dev bash` gives a shell whose `colcon test` runs the whole suite on the dynamic RMW
(Humble, Jazzy and Lyrical only: Rolling removed it in
[ros2/rmw_fastrtps#923](https://github.com/ros2/rmw_fastrtps/pull/923), so neither `package.xml` nor the Rolling image has it,
[#245](https://github.com/atinfinity/fastdds_transport_viz/issues/245)), and the same prefix on `scripts/integration_test.sh` switches the observed nodes.

The published image ([getting-started](getting-started.md#docker-prebuilt-image-ghcr),
[#78](https://github.com/atinfinity/fastdds_transport_viz/issues/78)) is the `release` stage
of the same Dockerfile, not the `dev` image: the packages built without tests into
`/opt/fastdds_transport_viz` on `ros:<distro>-ros-core`, with the apt packages of their
`exec` dependencies as resolved by rosdep. Build and check it locally with

```
docker build --target release --build-arg ROS_DISTRO=jazzy -t ftv-release:jazzy -f docker/Dockerfile .
scripts/image_smoke_test.sh ftv-release:jazzy
```

The smoke test is the gate of `release.yml` (and of the `release image` job in CI): the
default command, SHM predicted and, except on Humble, measured with `--stats` between a
talker and a listener in other containers of the image, and `transport_viz_web`. Every
container runs with `--net host --ipc host`, as the docs tell users to; a container on a
Docker bridge brings `docker0` up or down, which changes the Fast DDS host id of the nodes
started around it, so they stop taking each other's SHM locators.

Try it in that shell:

```
ros2 run demo_nodes_cpp talker &
ros2 run demo_nodes_cpp listener &
ros2 transport list -v --explain                               # /chatter -> SHM

FASTDDS_BUILTIN_TRANSPORTS=UDPv4 ros2 run demo_nodes_cpp listener &
ros2 transport list -v                                         # second pair -> UDPv4, reader-no-shm-locator
```

## Multi-container scenarios

`scripts/integration_test.sh <scenario>` (run on the Docker host, not inside a container)
builds the workspace, starts demo nodes in separate containers, runs `transport_viz`
in a third container on the same scope and asserts the verdict:

<!-- keep in sync with the table below -->
```mermaid
flowchart TB
    subgraph s3["hostnet_noipc_shm"]
        direction TB
        c1["talker + listener in one container<br/>network_mode: host, no ipc: host"]
        c2["same host id as the tool<br/>in hostnet, another /dev/shm"]
        c3["SHM, shm-not-visible"]
        c1 --> c2
        c2 --> c3
    end
    subgraph s2["hostnet_shm"]
        direction TB
        b1["two hostnet containers<br/>network_mode: host + ipc: host"]
        b2["same host id,<br/>shared /dev/shm"]
        b3["SHM"]
        b1 --> b2
        b2 --> b3
    end
    subgraph s1["multi_container"]
        direction TB
        a1["talker, listener<br/>separate network and IPC namespaces"]
        a2["different host ids"]
        a3["UDPv4"]
        a1 --> a2
        a2 --> a3
    end
```

| Scenario | Containers | Expected |
|---|---|---|
| `multi_container` (default) | `talker`, `listener`: separate network and IPC namespaces ⇒ different host ids | `UDPv4`, `different-host`, `shm-not-visible` |
| `stats_multi_container` | `talker_stats`, `listener_stats`: as above with `FASTDDS_STATISTICS` | measured `UDPv4`, two different `PHYSICAL_DATA` host names, `participants_with_stats` exactly the two nodes |
| `stats_loss_multi_container` | `talker_stats_loss` (`ros2 topic pub` at 20 Hz), `listener_stats_loss`: `stats_multi_container` with `NET_ADMIN`, `tc netem` dropping 30 % of one node's packets to the other at a time (the tool's traffic is left alone) (skipped on Humble) | listener dropping: `/chatter` `lost_packets` 0, no `rtps-packets-lost`; talker dropping: `lost_packets` > 0, `rtps-packets-lost` |
| `hostnet_shm` | two `hostnet` containers: `network_mode: host` + `ipc: host` ⇒ same host id, shared `/dev/shm` | `SHM`, `same-host-guid`, the nodes' segments visible in `shm` |
| `hostnet_noipc_shm` | `pair_hostnet_noipc`: talker + listener in one container, `network_mode: host` without `ipc: host` ⇒ the tool's host id, another `/dev/shm`; the tool in `hostnet` | `SHM`, `same-host-guid`, `shm-not-visible` with every SHM port of the nodes missing |
| `hostnet_split_shm` | `talker_hostnet_split`, `listener_hostnet_split`: `network_mode: host`, an IPC namespace each ⇒ same host id, two `/dev/shm`; the tool in `hostnet` | `NONE`, `shm-ipc-namespace-split`, `shm-port-collision` |
| `hostnet_split_shm_visible` | `talker_hostnet_split_visible` (a node started first takes the 7000 port) and `listener_hostnet_split`; the tool in `hostnet_in_talker_ipc`, the talker's IPC namespace (Jazzy or newer, skipped on Humble) | `NONE`, `shm-ipc-namespace-split`, `shm-reader-port-not-visible`, no `shm-port-collision` |
| `hostnet_split_shm_shared_port` | `talker_hostnet_split_shared` (a node started first takes 7000, the talker 7001) and `listener_hostnet_split_shared` (two nodes started first take 7000 and 7001, the talker's number); the tool in `hostnet_in_talker_shared_ipc`, the talker's IPC namespace (Jazzy or newer, skipped on Humble) | `NONE`, `shm-ipc-namespace-split`, `shm-reader-port-not-visible`, no `shm-port-collision`; in `participants` the talker's 7001 is `held` and announced by two participants, so the proof is a port of its own that only it announces, and the listener's participant is `not-visible` ([#118](https://github.com/atinfinity/fastdds_transport_viz/issues/118), [#125](https://github.com/atinfinity/fastdds_transport_viz/issues/125)) |
| `hostnet_split_stats` | `talker_hostnet_split_stats`, `listener_hostnet_split_stats`: `hostnet_split_shm` with `FASTDDS_STATISTICS`; the tool in `hostnet` with `--stats` (skipped on Humble, which has no statistics module) | `participants_with_stats` exactly the two nodes, `NONE`, `shm-ipc-namespace-split`, `measured-shm-traffic`, not delivered, no `stats-not-enabled-on-writer` |
| `hostnet_split_datasharing` | `bounded_pub_hostnet_split`, `bounded_sub_hostnet_split`: `hostnet_split_shm` with `bounded_pub` / `bounded_sub` and data-sharing (`datasharing_auto.xml`); the tool in `hostnet` | `/bounded` `NONE`, `shm-ipc-namespace-split`, `datasharing-qos-enabled-both`, `shm-port-collision` |
| `hostnet_split_datasharing_udp` | `bounded_pub_hostnet_split_udp`, `bounded_sub_hostnet_split_udp`: the same with `FASTDDS_BUILTIN_TRANSPORTS=UDPv4`; the tool in `hostnet_in_bounded_pub_ipc`, the publisher's IPC namespace (skipped on Humble) | `/bounded` `NONE`, `shm-ipc-namespace-split`, `datasharing-reader-segment-not-visible`, no SHM reason |
| `large_data_tcp` | `talker_large_data`, `listener_large_data`: bridged, `FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA` + statistics | `TCPv4`, `common-tcpv4-locator`, measured `TCPv4` |
| `rate_stats` | `rate_load`: one container with `FASTDDS_STATISTICS` and data-sharing, five `rate_load` processes per rate (10, 100 and 1000 Hz): an SHM pair (`/rate_shm`, two processes), a same-process pair (`/rate_intra`, `both`) and a data-sharing pair (`/rate_ds`, `--bounded`); the tool inside with `--stats --timeout 10` (skipped on Humble) | every pair's `delivered_per_s` within 3 % of the publish rate, or - when the tool reports a lower bound - between 0.9 and 1.03 times it (the load's statistics writer is keep-last 10, ~10 ms of slack at 1000 Hz, so a stall of a shared CI runner loses samples and the tool honestly says `≥`; seen four times on 2026-09-20 at 975.7-983.7/s, [#186](https://github.com/atinfinity/fastdds_transport_viz/issues/186)), `delivered_per_s_window_s` = `observation_seconds`; `/rate_shm` `SHM` measured `SHM`, `/rate_intra` `SHM` with no measured transport and the reason `intra-process`, `/rate_ds` `DATA_SHARING` |
| `intra_process` | `rate_load`: one container with a single `rate_load both --topic /rate_intra` process (writer and reader in one process), the tool inside with `--timeout 30 --quiet 2`, once with `--stats` (skipped on Humble) and once without | the pair carries `intra-process` and no warning on both runs; with `--stats` the run stops on `settled` well before `--timeout` (5.0 s on Jazzy and Lyrical), `stats.measurable_pairs` 0, `stats.pairs_delivered` 0, no `rtps-sent-absent`, nothing on stderr ([#201](https://github.com/atinfinity/fastdds_transport_viz/issues/201)) |
| `udpv6_multi_container` | `talker_udpv6`, `listener_udpv6`: bridged (the project network has IPv6), `DEFAULTv6` | `UDPv6`, `common-udpv6-locator` |
| `easy_mode_shm` | two `hostnet` containers with `ROS2_EASY_MODE=127.0.0.1` (Fast DDS 3.2+: `ROS_DISTRO=lyrical` or `rolling`, skipped otherwise; Kilted has it too but is out of scope since 1.1.0) | `SHM`, `same-host-guid`, no multicast locator (P2P) |
| `easy_mode_tcp` | `talker_easy_mode`, `listener_easy_mode`: bridged with fixed addresses, `ROS2_EASY_MODE` pointing at the talker's, statistics; the tool runs on the talker's host | `TCPv4`, `common-tcpv4-locator`, measured `TCPv4`, no multicast locator |
| `record_flip` | `talker_stats` (`dev` on Humble, without `--stats`): `demo_nodes_cpp` talker and listener and `transport_viz_web --port 0 --record /tmp/rec.jsonl --interval 1 --topic '^/chatter$'` in one container; after 10 s the talker is restarted with `FASTDDS_BUILTIN_TRANSPORTS=UDPv4`, after 10 more with the default, then everything gets SIGTERM | every line of the recording is a document, at least 10 frames, `/chatter` goes `SHM` -> `UDPv4` -> `SHM`, some frame's `changes` is not empty, and with `--stats` something is measured; the Jazzy capture is `web/sample/recording.jsonl` ([#82](https://github.com/atinfinity/fastdds_transport_viz/issues/82)) |
| `all` | every scenario in sequence | |
| `1of2`, `2of2` (any `<k>of<n>`) | one part of that sequence, neighbours kept; the parts of one `<n>` cover it once ([#279](https://github.com/atinfinity/fastdds_transport_viz/issues/279)) | |

`scripts/integration_test.sh list [<scenario>|all|<k>of<n>]` prints the names and runs nothing.
A new scenario is a `scenario_<name>` function and an entry in the `scenarios` array;
`scripts/check_integration_shards.sh` (no Docker; a step of the `coverage` job) fails when one
of the two is missing or when the shards of the CI matrix do not run every scenario exactly once.

Output goes to `${TMPDIR:-/tmp}/transport_viz_<scenario>.json`, with these exceptions:
`record_flip` writes the recording to `transport_viz_record_flip.jsonl`, `intra_process`
writes `transport_viz_intra_process.json` and `transport_viz_intra_process_stats.json` (each
with its stderr next to it as `.stderr`), `rate_stats` one file per rate
(`transport_viz_rate_stats_<hz>.json`) and `stats_loss_multi_container` one per dropping node
(`transport_viz_stats_loss_multi_container_{listener,talker}.json`). `hostnet_noipc_shm` and
every `hostnet_split_*` scenario also assert the real `writer_node` / `reader_node`, which
reach the tool only through its own `ros_discovery_info` reader
([#112](https://github.com/atinfinity/fastdds_transport_viz/issues/112)).

Both `scripts/integration_test.sh` and `scripts/accuracy_collect.sh` first run
`scripts/check_compose_subnets.py`. `compose.yaml` fixes the subnets of its bridges
(172.28.0.0/16 and fd00:fd00:7a1e::/64, and 172.29.0.0/16 and 172.30.0.0/16 for the
`multicast` profile) because the easy mode static addresses rely on them, while Docker
numbers the networks of other projects from its default pools, 172.17-31.x included. A
leftover network of another project on one of these subnets makes every `docker compose`
command fail with "Pool overlaps with other one on this address space"; the check names
it, with its container count, and the script stops. Remove such a network if it is
unused (`docker network rm <name>`). On a shared Docker host, `default-address-pools` in
`/etc/docker/daemon.json` (for example `[{"base": "10.200.0.0/16", "size": 24}]`) keeps
Docker from numbering new networks there; it takes a restart of the daemon, which stops
every running container unless `"live-restore": true` was set first.

## Multicast stamping experiment

`scripts/multicast_stamping_test.sh [rung...]` (run on the Docker host) answers a question
about Fast DDS rather than about this tool
([#130](https://github.com/atinfinity/fastdds_transport_viz/issues/130)): does a sender with
several interfaces inflate a remote receiver's `RTPS_LOST`? It starts a 20 Hz `BEST_EFFORT`
talker and two `ros2 topic echo` readers on `239.255.0.7:7900`, runs `transport_viz --json
--stats` three times per rung from a container of its own, and `scripts/multicast_stamping_report.py`
divides each reporter's `RTPS_LOST` by the sender's `RTPS_SENT` on that locator:

| Rung | Sender | Expected ratio |
|---|---|---|
| `mcast1`, `mcast2`, `mcast3` | one, two and three container networks, the readers on one of them | 1, 2 and 3 - the interface count |
| `control` | `network_mode: host`, the readers with it in one network namespace | 0 - every copy arrives |
| `whitelist` | unicast with an `<interfaceWhiteList>` of all three addresses | 0 - no false loss on unicast |

`RTPS_SENT` is emitted once per logical message and is the honest denominator, so the
verdict needs no timing accuracy; both counters come out of one `--stats` document. The
services live in the `multicast` compose profile, so no other run starts them, and the
experiment is deliberately outside `scripts/integration_test.sh` and CI: it measures a
Fast DDS behaviour that should stop reproducing the day eProsima changes it. It needs a
statistics-capable Fast DDS, so Humble cannot run it. The results are in
[Verification results](verification-log.md#verification-results) and the mechanism in
[Statistics](statistics.md).

## Two physical hosts

Run the `hostnet` service on each machine so the nodes use the real LAN interfaces (the
image has to be built on both, `docker compose build dev`; `colcon build` is only needed
where `transport_viz` runs). A native ROS 2 install works the same way.

```
# host A
docker compose run --rm hostnet ros2 run demo_nodes_cpp talker
# host B
docker compose run --rm hostnet ros2 run demo_nodes_cpp listener
# either host
docker compose run --rm hostnet ros2 run fastdds_transport_viz transport_viz -v --explain
```

Expected: `/chatter` = `UDPv4`, `different-host`, hosts `local` and `host:<id>`. Add
`--stats` with `FASTDDS_STATISTICS` on the nodes to see the two host names and measured
`UDPv4`.

Verified on 2026-09-06 with a Jetson Orin NX (JetPack 6, Ubuntu 22.04, Wi-Fi) as host B
and the x86_64 desktop as host A, both through the `hostnet` service; multicast discovery
worked without any peer configuration and the `--stats` row came out in both directions
(see [Verification results](verification-log.md#verification-results)). Jetson specifics: Docker on JetPack cannot create bridge
networks (`iptables: can't initialize iptables table 'raw'`), so build the image with
`docker build --network=host --build-arg ROS_DISTRO=jazzy -t fastdds_transport_viz:jazzy
-f docker/Dockerfile .` instead of `docker compose build`; `hostnet` itself needs no
bridge. The image build takes about 10 minutes on the Orin NX.

Easy Mode (Fast DDS 3.2+) is the built-in answer to a LAN without multicast: set
`ROS2_EASY_MODE=<address of host A>` on both hosts and the tool, nothing else. Verified on
2026-09-13 with the same two machines (Jetson re-installed with Ubuntu 24.04, Lyrical
image on both, started with `docker run --rm --network host --ipc host -v
$PWD:/ws fastdds_transport_viz:lyrical ros2 run ...` on the Jetson): `TCPv4`, measured
`TCPv4` in both directions, seen from either host (see [Verification results](verification-log.md#verification-results) and
[how-it-works.md](how-it-works.md#run-it-where-the-nodes-run)).

Things learned while trying this on a Wi-Fi LAN with a Mac as host B
([#15](https://github.com/atinfinity/fastdds_transport_viz/issues/15)):

- **Docker Desktop on macOS cannot be one of the hosts.** Its "host network" is the
  Linux VM's: the participant announces `192.168.65.x` / `192.168.64.x` / `172.17.0.1`
  locators that the LAN cannot reach (and that collide with the other machine's own
  Docker bridges). Use a native install or a Linux host.
- If multicast does not cross the network (common on Wi-Fi access points), set
  `ROS_STATIC_PEERS=<other host IP>` on both sides. That alone is not always enough: with
  the default locators Fast DDS sends discovery data to the *multicast* metatraffic
  locator as soon as two peers share it, so a node with any other local peer stops
  announcing to the static peer by unicast. `config/unicast_discovery.xml` removes the
  multicast metatraffic locator; use it on every participant (nodes and `transport_viz`)
  via `FASTRTPS_DEFAULT_PROFILES_FILE` on Humble and Jazzy, `FASTDDS_DEFAULT_PROFILES_FILE` on
  Lyrical and later, and list this host's own IP in
  `ROS_STATIC_PEERS` as well so that the local nodes still find `transport_viz`.
  `transport_viz` gives the peers to both of its participants (Jazzy and later). Before
  [#397](https://github.com/atinfinity/fastdds_transport_viz/issues/397) its observer
  participant had none, and it saw a node of the other host only when that node's peers
  happened to reach its port.
- `ROS_AUTOMATIC_DISCOVERY_RANGE=OFF` disables discovery completely (rmw_fastrtps caps
  the participant count at one); `LOCALHOST` makes nodes announce only `127.0.0.1`.
  Neither helps across hosts.
- On the x86_64 ↔ macOS (native RoboStack) pair, **Discovery Server** on the Linux host
  is the configuration that worked: the tool reported `UDPv4` / `different-host` for the
  cross-host pair. It is unreliable on that Mac, though: its Fast DDS `sendto()` calls
  intermittently return `EHOSTUNREACH` for minutes at a time while plain UDP sockets on
  the same machine deliver everything (found with a `DYLD_INSERT_LIBRARIES` interposer;
  `nettop` counts attempted bytes, not delivered ones). Datagram size, interface
  whitelist, netmask filter, SHM, Docker Desktop's bridge and macOS privacy settings were
  ruled out. Details and next steps in
  [#15](https://github.com/atinfinity/fastdds_transport_viz/issues/15).

## Verification nodes

Shipped with the package for reproducing the scenarios in the docs:

| Executable | Purpose |
|---|---|
| `bounded_pub` / `bounded_sub` | `std_msgs/Int32`, data-sharing eligible |
| `unbounded_pub` / `unbounded_sub` [`--best-effort`] [`--transient-local`] | `std_msgs/String`, never data-sharing; QoS options for the request/offer tests |
| `large_array_pub --size-kb N [--period-ms M]` / `large_array_sub` | large `std_msgs/UInt8MultiArray` samples (default 200 ms period) |
| `scale_load --index I --processes P [--nodes N] [--topics T] [--readers R] [--seed S] [--rate HZ]` | one process of a synthetic system for the scale verification (below): every topic has one writer and R readers in other processes chosen from the seed, `std_msgs/String` at 10 Hz, every tenth topic `std_msgs/Int32` |
| `rate_load pub\|sub\|both --topic NAME [--hz HZ] [--bounded \| --size N]` | one publisher and/or subscription on one topic at a fixed rate for the delivered-rate verification (`rate_stats`) and the [overhead measurement](#overhead-measurement): `std_msgs/String`, or `std_msgs/Int32` with `--bounded` (data-sharing eligible); `both` keeps rclcpp intra-process communication off so the same-process pair still goes through Fast DDS; prints the published and received counts on exit. `--size N` sends a String of N bytes (at least 20) with its send time at the head, and the subscription prints the latencies; `SIGUSR1` starts the counts anew |

## Tests

```
colcon test && colcon test-result --verbose
```

`colcon test` runs the CTest tests one after another; `CTEST_PARALLEL_LEVEL=4 colcon test`
runs four at a time, and CI eight, in containers started with `--shm-size=512m`
([#265](https://github.com/atinfinity/fastdds_transport_viz/issues/265)). Every launch test
gets a ROS domain of its own for that: `ftv_add_launch_test` in `CMakeLists.txt` passes
`ROS_DOMAIN_ID` 10, 11, ... in the order of the file (skipping 71 and 73, which
`test_easy_mode.py` and `test_shm_own_ports.py` set themselves, and staying at or below 95,
because 96-101 are `test_observers`' and above 101 the RTPS ports fall into Linux's ephemeral
range, which `test_domain_range.py` enforces for every test source, #554), and the nodes, the tool and
every process a test starts inherit it. Domain 0 is left to the pytest tests and the
`fastdds_transport_viz_cli` package, 1-4 to the pytest-xdist workers of `test_cli_args`
(one each), and `test_observers` uses 96-101. CI runs the tests of the Python packages
beside the C++ package's, on domain 9, which no test of the C++ package uses. A new launch test is added with
`ftv_add_launch_test` and works on whatever domain it is given: it assumes neither domain 0
nor its ports. Only a test that has to set `ROS_DOMAIN_ID` itself is added with
`add_launch_test`, with a domain no other test uses.

The domain passed to each test replaces a `ROS_DOMAIN_ID` of the caller, so setting a
different one for each of two `colcon test` runs on one network (two containers on the same
Docker network) does not isolate them from each other: run them on separate Docker networks,
or one after the other.

Two tests need a network. In a container started with `--network none`, `ament_xmllint`
cannot load the schema of `package.xml` from download.ros.org: the `xmllint` test fails on
Humble and Jazzy (on Lyrical, `ament_xmllint` 0.20.6 reports only the last file it checks,
which hides the error). `test_host_overflow.py` skips itself there, since the tool lays no
drops to a participant where there is nothing but the loopback address.

`/dev/shm` is shared by all domains and is 64 MB in a container by default; when it is full,
Fast DDS goes on without its SHM transport. `test_easy_mode.py` (46-56 MB on Fast DDS 3.x)
is therefore `RUN_SERIAL`, and `test_large_data_same_host.py`, `test_large_data_v6.py` and
`test_large_shm.py` (38 MB each) share the `RESOURCE_LOCK dev_shm`. The other launch tests
take up to 7 MB each, which leaves room for four tests at a time in 64 MB. A higher level
needs a larger `--shm-size` (eight tests: 38 + 7 x 7 = 87 MB), which is why CI sets one. CI
also builds with `-DFTV_LARGE_DEV_SHM=ON`, which lifts the two limits: eight tests then take
56 + 3 x 38 + 4 x 7 = 198 MB at worst, of the 512 MB there. It is off by default, and a build
directory keeps the value it was configured with. A new test that maps large segments joins
the limits. The tests of 15 s or more have a `COST` in `CMakeLists.txt`, so that a parallel
run starts the longest first
([#277](https://github.com/atinfinity/fastdds_transport_viz/issues/277)); a new one gets one.

- `test_decision`: gtest over the pure decision logic, the statistics overlay and name
  demangling.
- `test_row_sort`: gtest over `--sort` and `--top` (#283): the keys and the error for another,
  the value of a topic and of a service row for each key, the rows without it last, equal rows
  by name, and the line that counts the rows left out. The command line is in `test_cli_args`.
- `test_render`: gtest over the table renderer (visible width, truncation, colors, watch
  marks and ghost rows, every `measured=` cell value, the statistics and shared-memory
  footers, the `--explain` legend, host labels), the `doctor` text report (#247) and the
  `check` text report (#249). The `advise` text is in `test_advice`.
- `test_verdict`: gtest over the words of the simple view (#299): every error, warning and `!` code
  has a sentence of at most 60 characters, and the sentences and the verdicts of a pair are those
  of `web/test/fixtures/verdict/`, for the viewer to share. Its table is in `test_render`.
- `test_watch_view`: gtest over the view of `--watch` on a terminal (key parsing, scrolling,
  the layout in windows of any size, the bytes of a repaint)
- `test_render_json`: gtest over the JSON renderer (every documented key, the `stats` and
  `shm` objects, the `--watch` and `diff` `changes` objects, JSON Lines mode, the `doctor`
  and `check` documents) and its
  inverse `parse_json()` (a rendered document parses back into a snapshot that renders
  identically; JSON Lines; foreign documents are rejected).
- `test_render_csv`: gtest over the `--csv` renderer
  ([#83](https://github.com/atinfinity/fastdds_transport_viz/issues/83)): the header, one row per pair with every cell the value of
  the JSON document's field (empty where that field is null), RFC 4180 quoting of commas,
  quotes and line breaks, the header alone without pairs and rows alone after the first
  `--watch` frame.
- `test_rmw_check`: gtest over the RMW check at startup
  ([#72](https://github.com/atinfinity/fastdds_transport_viz/issues/72), [#73](https://github.com/atinfinity/fastdds_transport_viz/issues/73)): `rmw_fastrtps_cpp` and
  `rmw_fastrtps_dynamic_cpp` are accepted silently, another middleware is rejected naming it
  and the fix, an RMW that does not load is rejected with the rmw error.
- A new reason code goes into both troubleshooting pages (`docs/troubleshooting.md` and `.ja.md`);
  `test_decision` checks that every code of `ros2 transport codes` appears in both.
- `test_decision` also holds `decision_rules()` to `decide()` (#257): the codes of every verdict of
  a grid of endpoints lead through the table to its transport with no code left over, and no
  answer of the table is one `decide()` never gives. `test_render_json` holds the table to
  `web/test/fixtures/decision_rules.json`, and `web/test/model.test.js` the samples to that file.
  It also holds the generated blocks of `docs/reason-codes.md` and `.ja.md` to the table
  (`ReasonCodesPage.ListsEveryCodeOfTheTable`); after a change to a code, its description, remedy or
  severity, rewrite them with `FTV_UPDATE_DOCS=1 ./build/fastdds_transport_viz/test_render_json --gtest_filter='ReasonCodesPage.*'`.
  `Decision.MeasuredRulesAreThoseOfJudge` does the same for the `measured` table and
  `judge_measured()` (#309): every verdict of the grid (told apart by what the judge reads of it
  and by its predicted path) with every set of measured kinds and facts ends where the judge
  leaves it (`confirmed`, `replaced` or `unchanged`), the two paths claim all its codes, and
  every answer is taken; `Decision.MeasuredPathOfTheSharedCases` walks
  `web/test/fixtures/decision_path/measured_cases.json`.
- `test_decision` also covers `discovery_load()` (#253): what the counts leave out, and which
  destination locator is metatraffic, the tool's or neither, with ports shared by hosts.
  `DiscoveryLoad.WarnsAtManySimpleParticipants` has `discovery-participants-high` at 40
  `SIMPLE` participants and not at 39, nor for clients of a Discovery Server; no launch test
  starts 40 processes, the live runs are in the [verification log](verification-log.md).
  `DiscoveryLoad.SaysWhenMetatrafficIsMostOfTheTraffic` has `discovery-traffic-dominant` at
  10 kB/s of metatraffic that is more than everything else, and not below the floor, at
  equal traffic, on a lower bound or without a measurement; what goes to the tool is on
  neither side, and `doctor` ends with 0, as the code is an information.
  `DiscoveryLoad.SaysWhenSimpleParticipantsAreBoundToAWirelessInterface` has
  `discovery-multicast-over-wifi` for a `SIMPLE` participant of this host whose discovery
  port is among the sockets on a wireless interface while somebody but the tool listens on
  the multicast port of the domain, and not without one of these, for another host, or when
  the sockets are unknown; `DiscoveryLoad.SaysItOfParticipantsThatUseUdpv6` has the same
  for a participant with a UDPv6 locator and the sockets of `/proc/net/udp6` (#387), and not
  with IPv4 sockets on those ports; `test_host_info`
  (`Wireless.*`) reads a fake `/sys` and saved socket tables. No test has a wireless
  interface; one live run on a host with Wi-Fi up is in the
  [verification log](verification-log.md#verification-results).
  `test_stats.py`, `test_discovery_server.py` and `test_same_host_shm.py` (not measured is
  `null`, on Humble too) check it on real nodes.
- `test_decision` also covers `diff_snapshots()`: the GUID key sees a restart as removed +
  added, the node key does not, several endpoints of one node, the GUID fallback; and the
  severity of every code and `doctor_report()` (grouping, order, exit status).
- `test_type_bounds`: gtest over whether a type is bounded (#251): every kind of field, nested
  types, services and actions, malformed and hostile type descriptions and differing hashes
  (unknown), and the cache. The rule itself was measured, see the
  [verification log](verification-log.md).
- `test_expect`: gtest over the `check` policy (#249): `parse_expect()` rejects every
  malformed policy (unknown and duplicate keys, bad regexes, unknown transports and codes,
  snapshot-level codes, rules without a selector or an assertion), and `check_expect()` reports each kind of violation (transport,
  forbidden codes of pairs and of topics without pairs, latency and loss above the limit or
  not measured or across skewed clocks, `min_pairs` without the `NONE` pairs, ANDed selectors
  and `no-match`).
- `test_advice`: gtest over `transport_viz advise` (#248). Every artifact it can print is
  checked by what would read it: the XML by `load_XML_profiles_file()` (the same file with a
  transport type Fast DDS does not know has to fail, so the load is a check), the shell lines
  by `sh`, the rclcpp lines by the compiler; the rclpy lines are run by `test_cli_args`. It
  also covers where an artifact is withheld, that what brings SHM back changes nothing when
  it is sourced as printed, hostile node and topic names, and that every code with a remedy
  either generates an action or is prose.
- `test_whatif`: gtest over `transport_viz whatif` (#250): which `--set` are accepted and how the
  others are refused, what each key edits and what `builtin_transports=UDPv4` needs to know, that
  a pair which does not move keeps its verdict, that no pair is added to a filtered document, and that
  the rules give the stored transport again for every sample and fixture document, which is
  what makes a prediction from a document sound, and that every pair of a sample with
  `decision_rules` has a path in them (#257), and every pair of one with statistics a measured
  path whose end fits its verdict (#309).
- `test_cli_args` (pytest): `--help`, `--list-codes`, unknown options, missing values,
  invalid regexes and color modes exit with the documented codes and messages; `--color
  always` paints a non-terminal table; the `ROS_AUTOMATIC_DISCOVERY_RANGE=OFF` warning;
  `transport_viz diff` on the fixture pair `web/sample/diff_before.json` /
  `diff_after.json` (node vs GUID key, `--changes-only`, the `--json` shape, filters, `--sort` and `--top`, stdin
  and JSON Lines input, colors, every exit status); `transport_viz doctor`'s rejected
  options and `--top` values (exit 3), its `--json` shape, and saved documents, whose reports
  have to be those in `web/test/fixtures/doctor/` (#256); `transport_viz check`'s usage
  errors (exit 3), the fixture policies `test/fixtures/expect/` on `web/sample/sample.json`
  (exit 0 and 1, the text and `--json` output, filters, stdin, `not-measured` without
  `--stats`, an incomplete discovery, an unwritable output), a live check and an interrupted
  one (exit 3); `transport_viz advise`'s usage errors, its documents against
  `schema/transport_viz_advise.schema.json`, `--kind` and `--target`, the rclpy lines applied
  to a real `QoSProfile`, and an interrupted observation that prints nothing;
  `transport_viz whatif`'s exit statuses, errors, header, `--json` (schema, piped to `doctor`
  and `check`) and filters.
- `test_stats_profiles` (pytest): the installed statistics profiles CMake generated from the
  templates (#152, #154, #159): a profile for every statistics alias, the writer QoS the
  statistics module expects, `heartbeat_period` only on Fast DDS 3.x, and the large-SHM
  transport of the test fixture.
- `scripts/test_benchmark_report.py` (not part of the colcon tests; CI runs it directly): the
  arithmetic and tables of `scripts/benchmark_report.py` (percentiles at the ends and for one
  sample, pooling the repeats, median (min-max), the ratios, "no difference" where ranges
  overlap, `n/a` columns, the footnotes for cells below 99 % received and for repeats on a busy host).
- `test_scale_measure` / `test_overhead_measure` / `test_multicast_stamping_report` (pytest, the
  scripts loaded from the source tree, skipped without it): the budget judgement of
  `scripts/scale_measure.py --judge` (#167: named failures with value and limit, the frame
  median and p95 judged separately, the host share, budgets without a value, a dead load), the
  arithmetic of `scripts/overhead_measure.py` (#261: the `/proc` files, the lines of
  `rate_load`, the spread and its `~`) and that of
  `scripts/multicast_stamping_report.py` (#130: the counters' gain in the window, rows per
  reporter and locator, the expected ratio of each rung, one bad run failing).
- `test_launch_common` (pytest): the launch tests' `run_tool` helper reports how a failing
  tool run ended - the signal, also when `ros2 run` passes it on as an exit code - and what it
  printed (#215).
- `test_shm_info`: gtest over the `/dev/shm` scan on a temporary directory (sizes, stale
  detection through `flock`, data-sharing file names, IPC-namespace visibility, the
  capacity warning).
- `test_host_info`: gtest over the kernel counters of a fake `/proc` (deltas, unreadable or
  backwards counters, what is laid to which participant and what is not, the window, the
  renderers, a profile's socket buffers against the kernel's maximum, the entries of an interface
  whitelist against a fixed list of interfaces (running or not, per family) and against the
  loopback of the namespace the test runs in). `test_observers` reads such profiles from
  `test/fixtures/profile_limits.xml` and `profile_whitelist.xml` (a UDPv4 and a UDPv6
  transport) through Fast DDS, and `profile_allowlist.xml` (an `allowlist`, which Fast DDS 2.6
  cannot load and which replaces the whitelist of its transport) only where Fast DDS has
  `interface_allowlist`; it also asks Fast DDS itself whether it takes `lo` as a whitelist
  entry (its `All whitelist interfaces were filtered out` log), against `FTV_WHITELIST_NAMES`.
  The IP fragments of a datagram are checked against Linux's sizes at MTU 1500, 9000, 1280
  (IPv6) and too small an MTU, the MTU of a route against the loopback of the test's
  namespace, and the pairs of `host.fragmentation` against injected route MTUs (a writer of
  another host, loopback, multicast, a local destination, an unknown route or a mean above the
  largest UDP payload give no row).
  `multicast-unavailable` is checked with injected interfaces (up, running, loopback,
  `MULTICAST`; an interface counted once by its name) and an injected environment per
  Fast DDS version (2.6, 2.10, 2.14, 3.x, as `rcl` and `rmw_fastrtps` of that distribution
  read it), and the flags of the real `lo` only for being read; `test_observers` reads the
  initial peers and the discovery protocol of `fixtures/profile_discovery.xml`.
  `launch/test_host_overflow.py` stops a real subscriber and expects its drops; no test assumes
  that a counter of the machine is zero.
- `test_observers`: gtest with real Fast DDS participants on domains 96-101 (no ROS nodes):
  locator and QoS conversions, participant creation failure (a death test with an invalid
  lease configuration), the statistics observer reusing an existing topic and rejecting a
  content-filtered topic under a statistics topic name.
- `test_same_host_shm.py` / `test_same_host_udp.py`: launch_testing against real demo
  nodes (SHM, and UDPv4 fallback via `FASTDDS_BUILTIN_TRANSPORTS=UDPv4`).
- `test_stats.py`: demo nodes with `FASTDDS_STATISTICS`; asserts measured SHM / UDPv4,
  host names, the `LATENCY` values and the reliability counters (no loss on one host).
- Humble: tests that need the statistics module, `FASTDDS_BUILTIN_TRANSPORTS` (Fast DDS
  2.6.7+, not relied on there) or `ROS_AUTOMATIC_DISCOVERY_RANGE` skip themselves
  (`skip_without_*` in `_common.py`);
  UDPv4-only participants come from `udpv4_only.xml` instead of the environment variable.
- `test_udpv6.py` (`FASTDDS_BUILTIN_TRANSPORTS=UDPv6`, skipped without an IPv6
  interface), `test_localhost_range.py` (`ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST`),
  `test_static_peers_unicast.py` (`ROS_STATIC_PEERS` with `unicast_discovery.xml`: the
  observer participant has the peers, #397),
  `test_discovery_server.py` (`fastdds discovery` server, SUPER_CLIENT vs plain client, the
  server in `participants` with the nodes attributed to it, #86), `test_easy_mode.py`
  (`DiscoveryServerAuto` reported and attributed by host, #86),
  `test_large_data_same_host.py` (`LARGE_DATA`: TCPv4 announced, SHM chosen),
  `test_large_shm.py` (2 MB samples measured on SHM), `test_datasharing_stats.py`
  (`bounded_pub`/`bounded_sub` with `datasharing_auto_stats.xml`: `DATA_SHARING` becomes
  `certain` through `HISTORY_LATENCY` + `DATA_COUNT`), `test_unbounded_vs_bounded.py`
  (`datasharing_auto.xml`: the bounded pair is `DATA_SHARING?`, the `unbounded_pub` String
  writer resolves to `OFF` and stays on `SHM`, with `type-unbounded` from Jazzy on), `test_shm.py` (the shared-memory report for
  nodes in the tool's IPC namespace), `test_watch.py` (`--watch` without a terminal: a pair
  appears, disappears and comes back while watching, `+`/`-` marks, ghost rows, the
  `changes` object in `--watch --json`), `test_publish.py` (`--watch --publish`: the lines of
  `--watch --json` arrive on `/transport_viz/document`, and the topic is in none of them while
  the test reads it), `test_watch_tty.py` (`--watch` on a pseudo
  terminal: alternate screen, in-place painting, the `q`/`p`/`v`/`e`/`a` keys, width
  truncation, Ctrl-C), `test_watch_tty_scroll.py` (in a small window every row reachable with
  the title and the footer in place, arrow keys, a resize, `?`, the terminal restored, #282; the
  `codes:` lines and `--wide` fit its width, #281),
  `test_large_data_v6.py` (`LARGE_DATAv6`: TCPv6 announced, SHM
  chosen; skipped without an IPv6 interface), `test_multicast_locators.py` (endpoints
  announcing a multicast locator through `defaultMulticastLocatorList`),
  `test_qos_incompatible.py` (`unbounded_pub --best-effort` and `unbounded_sub
  --transient-local` next to the default ones: the incompatible pairs are `NONE` with
  `qos-incompatible-*`), `test_diff.py` (`transport_viz diff` on two live captures: a
  restarted listener is no change under the node key and a removed + added pair under the
  GUID key; a second listener is an added pair under both), `test_type_mismatch.py`
  (`ros2 topic pub` of `Int32` next to `ros2 topic echo` of `String` on one topic: a `NONE`
  pair with `type-name-mismatch`, #85), `test_shm_own_ports.py` (the tool alone on a private
  domain checks no SHM port: its own participants are not nodes, #51),
  `test_discovery_completeness.py` (the `discovery` object and the stderr warning agree on
  whether discovery had settled, and the field survives a saved document, #133),
  `test_service_action.py` (`add_two_ints_server` with a client and a `Fibonacci` action server
  and client: one `SERVICE` row with 1/1 members and one `ACTION` row with 3/5 under `--all`, an
  uncalled parameter service still a service, a plain topic keeping its kind, #84),
  `test_advise.py` (the profiles file and the shell lines `advise` prints, applied as printed:
  a UDPv4-only listener gets SHM, and a bounded SHM pair without data-sharing gets nothing,
  #248), `test_whatif.py` (what `whatif` predicts for a node with UDPv4 only, compared with the
  node restarted that way, #250).
- `test_hosts_merge.py` / `test_hosts_cli.py` / `test_hosts_serve.py` / `hosts_agents.py` (#556): the library that merges the documents of several
  agents (`hosts/transport_viz_merge.py`: ownership, pairs, flags, clock estimate) against the
  anonymized `/latest.json` recordings in `test/fixtures/hosts/` (scenarios a, b and c of the
  multi-host design, with the expected merged documents in `expected/` and `clock_samples.csv`), and
  `transport_viz_hosts` itself (arguments, exit statuses, stderr warnings) against local HTTP servers
  (`hosts_agents.py` holds the fake agents; `test_hosts_serve.py` covers the serving mode: routes, 404/503,
  `connected`/`stale`/`unreachable`, the bind warning);
  the merged output is also validated against `schema/transport_viz_hosts.schema.json`. To add a
  recording, anonymize it first: `python3 test/fixtures/hosts/anonymize.py IN.json OUT.json --name NAME
  [--map MAP.json]` replaces real addresses with documentation addresses (RFC 5737), host and
  process names with pseudonyms and `/home/<user>` with `/home/user`, and synthesizes `agent` from
  `--name`; keep the `--map` file, which holds the real addresses, outside the repository.
- `test_json_schema` / `test_json_schema_live.py`: sample and live `--json` output against
  `schema/transport_viz.schema.json`. Every key `render_json.cpp` writes has to be declared
  there: `stats.measured_instances` was rendered and parsed back for a whole issue's worth of
  work while the schema never named it
  ([#199](https://github.com/atinfinity/fastdds_transport_viz/issues/199)), and nothing
  failed, because `$defs.stats` takes additional properties and validation cannot tell a field
  the schema documents from one it forgot. The schema stays permissive on purpose - a document
  written by a newer tool must not be rejected by an older schema - so the completeness of the
  declarations is a test (`test_sample_carries_no_key_the_schema_leaves_undeclared`, which
  walks each shipped document against the schema and reports keys no property declares)
  rather than `additionalProperties: false`. A new field in the JSON output therefore comes
  with its declaration in the same pull request.
- `test_web_serve` (pytest, fake `transport_viz`): the live server's SSE stream (documents,
  the `id:` of each and the `retry: 1000` of #191, the closing status event), `/latest.json`,
  `--record` (every line written as it came, an unwritable path failing before the start),
  `/metrics` before and after the first document, without statistics and after the end
  (#83), and SIGTERM / SIGHUP reaping the `transport_viz` child (#195).
  `test_web_live.py` (real one): `/latest.json` and the first SSE document.
- `fastdds_transport_viz_cli/test/test_cli.py` (pytest, fake `transport_viz`): argument translation of
  `ros2 transport list`, `diff` and `whatif`, parity with the binary's `--help`, `codes`, missing
  binary and missing input files.
  `test_list_live.py`: `ros2 transport list --json` against real demo nodes.
- `fastdds_transport_viz_cli/test/test_testing.py` (pytest, fake `transport_viz`): `fastdds_transport_viz_cli.testing`,
  its argv and temporary policy, the exceptions, the repeated runs, `document=`, the RMW and
  the missing binary, `doctor` 0 / 1 / 2 with `allow_warnings` and `ignore_codes`.
  `test_testing_live.py`: the same on real demo nodes.
- `fastdds_transport_viz_cli/test/test_mcp.py` (pytest, fake `transport_viz`): the protocol of
  `ros2 transport mcp`, the arguments and the paths it refuses, paging and the size of a result,
  deadlines, SIGTERM and SIGHUP during a call. `test_mcp_live.py`: every tool against real demo nodes.
- `fastdds_transport_viz_cli/test/test_bag.py` (pytest): `ros2 transport bag`, its bags read back with rosbag2, the
  lines and arguments it refuses, stdin and a signal, what `--changes-only` writes, and the
  topics of `--numeric` with each storage that is installed; no DDS.
- `fastdds_transport_viz_cli/test/test_unbag.py` (pytest): `ros2 transport unbag`, the recording that comes back
  from the bags of `bag` and from bags written with rosbag2, stdout and a reader that leaves, and
  the bags, topics and files it refuses; no DDS.
- `fastdds_transport_viz_cli/test/test_graph.py` (pytest): `ros2 transport graph`, the Mermaid and DOT it writes,
  names that try to leave a label, the limit, every file of `web/sample`, and the examples of
  `docs/cli.md` against its output; DOT is run through `dot` where Graphviz is installed. No DDS.
- `rqt_transport_viz/test` (pytest): `test_model.py` (rows and details of documents, every file of
  `web/sample`, the rows of a report of `doctor`, values of the wrong type) and `test_source.py` (a
  file of documents, the events of a stream) need no Qt. `test_stream.py` (a server on the loopback:
  its documents, a lost connection, what is no stream; the events of the real `web/serve.py`) needs it.
  `test_runner.py` (fake `transport_viz`: its documents, its end, no child left behind, its report of
  `doctor`; the report of the real one on `web/sample/sample.json`) and `test_widget.py` need it; without Qt they are left
  out with a skip that says so, with `FTV_REQUIRE_QT=1` that is a failure. `ci.yml` installs Qt in
  two jobs only, Humble (Qt 5) and Lyrical (Qt 6), because it takes about 90 s; so does the
  x86_64 job of `rolling.yml`
  ([#258](https://github.com/atinfinity/fastdds_transport_viz/issues/258)). By hand, for Jazzy:
  `docker compose --profile gui build gui`, then, after a `colcon build` of the workspace,
  `docker compose run --rm gui colcon test --packages-select rqt_transport_viz`.

Line coverage of the C++ sources is measured with `scripts/coverage.sh` (a `--coverage`
build in `build/<distro>/coverage/`, the package's test suite, then `gcovr`; extra `gcovr`
arguments pass through), by hand inside the dev container and in CI for every pull request
and merge commit ([#80](https://github.com/atinfinity/fastdds_transport_viz/issues/80)): the
current number is the Coverage badge of the README (Coveralls, `main`), the per-file report
is the `coverage-html-jazzy-x86_64` artifact of the run. It has stayed between 91 and 98 %
(91.1 % lines in the first CI run on 2026-09-20 with 63 tests skipped there; `shm_info.cpp` 100 %, `main.cpp`, `render_table.cpp`, `render_json.cpp` 99 %,
`stats_observer.cpp` 98 %, `decision.cpp` and `discovery_observer.cpp` 96 % as of
2026-09-06). What is left is unreachable by construction: subscriber
and reader creation failures inside Fast DDS, `getifaddrs` errors, `default:` labels of
switches over enums whose every value is handled, and discovery statuses Fast DDS 2.14 never
reports for our participant.

The web viewer's pure functions (`web/model.js`: document → nodes/hosts/pairs, filters
with the `--node` semantics, edge bundling, number formatting, the shared-memory line, and
the comparison of two documents: `diffDocuments()` must reproduce `web/sample/diff.json`,
what the binary printed for `diff --all --json` on the fixture pair, which `test_cli_args`
asserts from the C++ side, and the decision path of a pair: `decisionPath()` must answer
`web/test/fixtures/decision_path/cases.json` as `test_decision` does (#257), and the verdicts of the simple view: `web/verdicts.js` and
`pairVerdict()` must answer `sentences.json` and `cases.json` of `web/test/fixtures/verdict/` as
`test_verdict` does (#299); `web/scene.js`: the scene of the current filters, the column
layout, the edge curves and the label midpoints; `web/replay.js`, tested by `replay.test.js`:
a recording split into frames with their byte offsets, the per-pair series of the strip
charts across restarts and gaps, the next change, the SSE id tracking of live mode and the
dropping of the oldest frames under `?history=`, and the replay of
`web/sample/recording.jsonl`) are unit-tested under Node without a browser:

```
node --test "web/test/*.test.js"
```

`app.js` itself is an IIFE that only exists inside a page, so it is tested in a real
browser instead: `web/test/browser.test.js` and `web/test/live.test.js` drive headless
Chrome over the DevTools protocol (`web/test/cdp.js`, no dependencies and no build step -
the same protocol `scripts/scale_viewer.js` uses) against the viewer served from `web/`,
one tab per test. Together they cover the first render of `web/sample/sample.json`
(arrows, nodes, host boxes, labels, `#meta`) and of the embedded `sample.js`, the topic and
node filters including an invalid regular expression, the transport checkboxes and *Show
internal topics*, the edge and node panels, the table's topic rows, collapse and sorting and
a pair row's card, a `?diff=` load (summary, `.added` / `.changed` marks, ghost rows,
`?key=guid`, *changes only*) and a document carrying its own `changes`, the Problems tab (the
rows of `doctor --all`, selection, keyboard, marks, a document without severities, hostile
strings, and `+` / `-` rows in live mode, #256), the decision path of a selected pair (its
answers and end, a document without the rules, an answer that is not told,
hostile strings, #257), the simple view (what it folds, the verdicts, **Details** and **More**, the switch with
the address and the storage, hostile strings, #299; the other tests run the detailed view), drag
and drop, a failed `?src=`, replay of `web/sample/recording.jsonl` (the timeline with a tick per change,
next / previous, the arrow keys, *change* and `?frame=`, a selected pair keeping its card and
charts, a click on a chart, *Compare with…*, a dropped recording with foreign lines), and
live mode through `web/serve.py` with a fake producer (`web/test/fake_transport_viz.js`,
frames released by a step file): the first frame, a new frame keeping the selection, the
history timeline following the newest frame, ◀ and *Pause* stopping on a past frame while
frames keep coming and live ▶| / End going back, *Save recording*, the end-of-stream banner
with the history kept, `?history=` dropping the oldest frames, and - through a TCP proxy the
test cuts under the browser - the reconnect banner and the recovery after it. The expectations come from `web/model.js` and `web/scene.js`
rather than from hard-coded numbers, so regenerating the samples does not break them.

Everything runs from the same command. The browser tests need Node >= 22 (global
`WebSocket`) and a Chrome or Chromium on the `PATH` - `$CHROME` names another one, and they
skip with a reason when there is none. `FTV_REQUIRE_BROWSER=1` turns that skip into a
failure, and `FTV_CHROME_NO_SANDBOX=1` adds `--no-sandbox` (needed where unprivileged user
namespaces are forbidden, as on the Ubuntu runner image); running as root, as in the dev
container, adds it by itself. CI
runs the whole file set with both set, in the `web viewer tests (node)` job.
`test_web_serve` / `test_web_live.py` stay the tests of the server itself.

## Continuous integration

`.github/workflows/ci.yml` runs `rosdep install`, `colcon build`, `colcon test` inside
`ros:humble`, `ros:jazzy`, `ros:lyrical` and `ros:rolling` containers for every pull request that touches
code (a change to nothing but documentation and `CHANGELOG.rst` skips the job); Rolling may break with
upstream changes, so it is a job of its own (`build-and-test-rolling`, `continue-on-error`) that
`CI result` neither counts nor waits for. Jazzy and Lyrical are built and tested twice, on the
x86_64 runner and on GitHub's `ubuntu-24.04-arm` runner (the `ros:<distro>` images are
multi-arch); the arm64 jobs block pull requests like the x86_64 ones. Humble on arm64 is
not run (Fast DDS 2.6, prediction only), and Rolling on arm64 is left to the weekly
Rolling run below ([#79](https://github.com/atinfinity/fastdds_transport_viz/issues/79)). Test
result XML files and launch logs are uploaded as a workflow artifact per distribution,
architecture and RMW. The matrix's `rmw` axis is `rmw_fastrtps_cpp` everywhere plus one
`rmw_fastrtps_dynamic_cpp` job each for Humble, Jazzy and Lyrical on x86_64
([#73](https://github.com/atinfinity/fastdds_transport_viz/issues/73)); `package.xml`
declares `rmw_fastrtps_dynamic_cpp` as a test dependency on those three distributions so
`rosdep` installs it ([#245](https://github.com/atinfinity/fastdds_transport_viz/issues/245)). These
jobs block pull requests like the default-RMW ones. `main` is protected: pull requests merge only when the `CI result` and
`Docs result` jobs are green; they succeed when the changed paths were determined and every
job they need passed or was skipped for a change that does not concern it (Rolling is not
among them and may still run when they are green). A job that its `if` should have run and that
was skipped is a failure, so a change to a job's `if` goes with one to `CI result` or
`Docs result`. A new push to a pull request cancels its `CI` and `Docs` runs that are still
going, and so does re-running an older run of it; a cancelled run normally leaves a red result
job on its commit. Runs on `main` and manual runs are never cancelled by a later one
([#278](https://github.com/atinfinity/fastdds_transport_viz/issues/278)).

The `offline-build` job (Jazzy and Lyrical, x86_64, pull requests that touch code) checks that the
repository builds the way the ROS build farm sees it
([#494](https://github.com/atinfinity/fastdds_transport_viz/issues/494)); it is
`scripts/offline_build_test.sh <distro>` and runs the same way by hand on any Docker host
(`scripts/offline_build_test.sh jazzy`). It works on a read-only `git archive HEAD` of the
repository. First, on a clean `ros:<distro>` with the network on, `rosdep install --from-paths src
--ignore-src -y` must resolve every dependency (a key that does not resolve fails, there is no `-r`).
Then, with `--network none`, `colcon list` from the repository root must give exactly the three
packages, and `colcon build`, `colcon test` and `colcon test-result --verbose` must report no
failure; `ament_xmllint` is the one test left out, because it fetches `package_format3.xsd` over
http (the build farm has a network for its tests). Last, still offline, each package is built alone
from a `git archive` of its own directory, in dependency order (`fastdds_transport_viz`,
`fastdds_transport_viz_cli`, `rqt_transport_viz`) with `-DBUILD_TESTING=OFF`, and the install of
`fastdds_transport_viz` must hold `transport_viz_web` and `web/index.html`. A dependency that no
`package.xml` declares, or a file outside a package's directory, fails the job. The tests run 8 at
a time, as in the job above, and the job takes 10 to 15 minutes (`timeout-minutes`: 90).

A second job, `integration`, runs every scenario of `scripts/integration_test.sh` on the
runner VM, on x86_64 and on arm64, for the merge commit on `main` and on
`workflow_dispatch` (not for pull requests, to keep PR CI short). Each architecture is split
over two runners (`1of2`, `2of2`), which both build the image
([#279](https://github.com/atinfinity/fastdds_transport_viz/issues/279)); the `transport_viz`
JSON of each scenario is uploaded as an artifact per job. Two more x86_64 rows run
selected scenarios on other images: Lyrical for the Easy Mode scenarios the Jazzy image skips
and the split IPC namespace ones, Humble for the scenarios Fast DDS 2.6 can run there, and
both for `intra_process` and `record_flip`. The `integration` matrix in `ci.yml` is the list,
with a comment on why each scenario is in it. The matrix itself does not
run again on `main`: each change is built once, in its pull request. The build-and-test
(Rolling's included), `integration` and `coverage` jobs have a 30-minute `timeout-minutes`, the `web viewer tests
(node)` job 10 minutes (queue time excluded). The `rosdep` / `colcon build` /
`colcon test` steps live in the composite action `.github/actions/colcon-build-test`, which
the Rolling workflow shares.
Where the image's Ubuntu packages come from archive.ubuntu.com (x86_64, and arm64 on Lyrical),
the container jobs (build-and-test, Rolling's, `coverage`) let apt prefer Azure's mirror of it.
A mirror that does not answer at the start of the job is not used. If it fails later, apt tries
the original host: that may take minutes, and an index may be left out with a warning only, so
re-run the job. Signatures are checked as before; `packages.ros.org` is as the images set it
([#265](https://github.com/atinfinity/fastdds_transport_viz/issues/265)).

The `commit subjects` job checks that the subject of every non-merge commit of a pull request
is a Conventional Commit, as
[CONTRIBUTING.md](https://github.com/atinfinity/fastdds_transport_viz/blob/main/CONTRIBUTING.md#commit-messages)
describes: `scripts/check_commit_subjects.py <range>` prints each subject that does not
fit with the reason. The range is `HEAD^1..HEAD^2` of the merge commit GitHub makes for the pull
request, that is what the merge would bring to `main` now; the base the pull request was opened
on is not used, since `main` may have moved since. It runs for every pull request, documentation-only ones included, on the
runner without a container, after the script's own tests (`python3 scripts/test_check_commit_subjects.py`,
which need git only) and those of the script that dates the CHANGELOGs for a release
(`python3 scripts/test_date_forthcoming.py`, below), and `CI result` counts it
([#326](https://github.com/atinfinity/fastdds_transport_viz/issues/326)).

The build-and-test jobs other than Rolling's, and the `coverage` job
([#400](https://github.com/atinfinity/fastdds_transport_viz/issues/400)), run on a CI deps image instead, where there is one:
`ghcr.io/atinfinity/fastdds_transport_viz-ci-deps:<distro>-<arch>[-gui]`, which is
`ros:<distro>` with its packages upgraded and the `rosdep` dependencies of `src/`, `gcovr`, `ccache` and `zstd` installed
(`.github/ci-deps/Dockerfile`), so that the job neither upgrades nor installs. The GUI rows have
rqt and the others not, since rqt makes the Qt tests run. `.github/workflows/ci-deps-image.yml`
builds one per distribution, architecture and GUI flag of the pull-request matrix every Monday,
and on `main` when a `package.xml` or the image's definition changes; only `main` pushes. The
package is to be made public in its settings, so that pull requests from forks can pull it;
until then the jobs stay on `ros:<distro>`. A job falls back to what it did before, upgrade and
install:

- on `ros:<distro>`, where the `changes` job could not find the image;
- with an upgrade first, where the image is 8 days old or more (a manual run of `CI` sets the
  age, and 0 exercises that path);
- with an upgrade before `rosdep` installs, where a `package.xml` asks for more than the image
  has, so that old and new packages do not mix
  ([#171](https://github.com/atinfinity/fastdds_transport_viz/issues/171),
  [#276](https://github.com/atinfinity/fastdds_transport_viz/issues/276)).

The C++ builds of these jobs go through [ccache](https://ccache.dev/)
([#265](https://github.com/atinfinity/fastdds_transport_viz/issues/265)): compiling was most
of the 68-103 s of a build. `colcon-build-test` and the `coverage` job set
`CMAKE_C_COMPILER_LAUNCHER` and `CMAKE_CXX_COMPILER_LAUNCHER` in the environment, where CMake
reads them when it first configures, so the build commands and `scripts/coverage.sh` are as
they are by hand. The cache is `.ccache` in the workspace, at most 100 MB, kept with
`actions/cache` under `ccache-<distro>-<X64|ARM64>-<commit>`, and `ccache-coverage-jazzy-X64-<commit>`
for the `--coverage` build; a job restores the newest one of its prefix. The RMW and the GUI
flag are not in the key, since they change the tests and not what is compiled. Only `main`
saves: a pull request can read the caches of `main` but not those of another pull request,
and saving from each would only fill the repository's 10 GB. Since build-and-test does not run
on `main`, the `ccache for pull requests` jobs build there for the merge commit, once per
distribution and architecture and without the tests, and save; `coverage` saves its own on
`main`, and the weekly Rolling run the ones of Rolling. `CI result` does not need the `ccache`
jobs. `ccache --show-stats` after each build prints the hits and misses of that build. A job
without a cache (none saved yet, or evicted after seven days without a read) or after a
change to a header that everything includes compiles as before. The compiler is compared by
content and the system headers are part of what ccache hashes, so a rebuilt image gives misses,
not stale objects. With `--coverage`, ccache keeps the `.gcno` file beside the object and
hashes the working directory and the object's path; the `.gcda` files come from the tests of
the run. `ccache` and `zstd` (for `actions/cache`: its archive format is part of what a cache
matches) are installed in the job where the image lacks them; where that install fails,
the build runs without ccache instead of failing.

An `actionlint` job runs [actionlint](https://github.com/rhysd/actionlint) (with shellcheck
on the `run:` scripts) over every workflow when a change touches `.github/workflows/**` or
`.github/actions/**`, on any event; it counts towards `CI result`. Its version is pinned in
the job (`ACTIONLINT_VERSION`) and Dependabot does not bump it. Locally, `actionlint` from
the repository root checks the same files.

A `coverage` job runs `scripts/coverage.sh` on x86_64, in the CI deps image `jazzy-x86_64`
with the fallbacks above or else in `ros:jazzy`, for pull requests
that touch code and for the merge commit on `main`
([#80](https://github.com/atinfinity/fastdds_transport_viz/issues/80)). On an image younger
than the age limit, its `rosdep` step only checks, with the `rosdep` database of the image's build, that nothing is
missing, and `scripts/coverage.sh` finds `gcovr` there; it installs it where it is missing.
The job runs the C++ package
built with `--coverage`, its tests, and `gcovr` writing the summary to the job summary, an
HTML report to the `coverage-html-jazzy-x86_64` artifact and an lcov file (lines only:
Coveralls would fold gcovr's branch records into its percentage) that
`coverallsapp/github-action` uploads with the workflow token (no repository secret).
Coveralls provides the README badge (`main`) and comments the delta on pull requests. The
job counts towards `CI result` like the matrix - a failing coverage build or test blocks -
but nothing gates on the percentage, and a Coveralls outage does not fail the job
(`fail-on-error: false`).

`.github/workflows/rolling.yml` runs every Monday at 03:00 UTC (and on `workflow_dispatch`)
against `ros:rolling`, which tracks the Fast DDS head and is only a non-blocking x86_64 job
of a pull request ([#79](https://github.com/atinfinity/fastdds_transport_viz/issues/79)):
`colcon build` and `colcon test` on x86_64 and arm64 (30 minutes each; `rmw_fastrtps_cpp`
only, since Rolling no longer ships `rmw_fastrtps_dynamic_cpp`,
[#245](https://github.com/atinfinity/fastdds_transport_viz/issues/245)) and `scripts/integration_test.sh all` on both architectures (45
minutes each), none of them `continue-on-error`. Its `report` job opens the issue "Scheduled Rolling run failed" (label
`rolling-ci`) with the run URL and the failed jobs when something broke, adds a comment to it
while it stays open, and closes it once a run passes again. A `simulate_failure` input of
`workflow_dispatch` exercises the issue path without a real failure. `.github/dependabot.yml`
keeps the actions pinned in the workflows current, as one grouped pull request a week
(Monday), verified by the ordinary matrix.

`.github/workflows/release-please.yml` runs
[release-please](https://github.com/googleapis/release-please) on every push to `main`
([#326](https://github.com/atinfinity/fastdds_transport_viz/issues/326)). It keeps one release
pull request open with the next version, taken from the `feat`, `fix` and breaking commits
since the last release (the other types make no release), in the three `package.xml`, the
two `setup.py` and `foxglove/package.json` with its `package-lock.json`; merging it makes the
GitHub release and the tag `vX.Y.Z`, which starts `release.yml`. `release-please-config.json` holds the settings: one component at the root,
the files that carry the version, `skip-changelog`, since the `CHANGELOG.rst` are written
by hand, and `always-update` (below). `.release-please-manifest.json` holds the last released version, which release-please
updates in the release pull request; with the tag of that version it marks where the commits
of the next release begin. The workflow token has no permissions: the job takes a token of
the release GitHub App from the `release` environment (`RELEASE_APP_ID`,
`RELEASE_APP_PRIVATE_KEY`; deployments from `main` only), so that the pull request gets its
checks and the tag starts `release.yml`. Its actions are pinned by commit SHA, `actions/checkout`
in the second job included, which the other workflows take by tag.

A second job, `date Forthcoming`, then dates the CHANGELOGs in the release pull request: it
checks out the branch of that pull request, runs
`scripts/date_forthcoming.py X.Y.Z YYYY-MM-DD src/*/CHANGELOG.rst` with the version of the
manifest on the branch and the day of the run in UTC, and pushes the result as one commit of
the App's bot, `docs(changelog): date Forthcoming as X.Y.Z (YYYY-MM-DD)`. The script turns the
heading `Forthcoming` of each file into `X.Y.Z (YYYY-MM-DD)` and changes nothing else; on a file
that is dated already it does nothing, or changes the date. With `always-update`,
release-please rebuilds the branch from `main`, without that commit, on every push to `main`,
and the job dates it again, so the branch has what `main` has, a `Forthcoming` entry merged
since included. By default release-please rebuilds the branch only when the body of the pull
request changes (a new `feat` or `fix`), and after a `docs` or `ci` merge the job would find
the old branch dated already. The cost: each push to `main` pushes to the release pull request
twice, release-please's commit and the dating commit, and starts its CI twice; the first run,
before the dating commit, fails `check_versions.py` as expected, and the second passes. The job uses
the script of `main`, and finds the pull request by its branch, since the action reports it
only when it has created or rebuilt it. A `CHANGELOG.rst` whose top section is an
older version (no `Forthcoming`), or whose `Forthcoming` has no entries, belongs to a package
without a change in this release: it gets a dated section with the entry `* No changes.`, and a
notice of the run names it. The job fails with an error, and dates no file, when none of the files has an entry to date,
or when one is not as expected (the version has a section further down already, the top
section is a newer version or another heading, the file cannot be read): correct it in a pull
request to `main`: the run of its merge rebuilds the branch with the correction and dates it.
The date is the day of the last run, so it is the day of the last push to `main`, not
of the merge of the release pull request. The script has its own tests, on temporary copies
(`python3 scripts/test_date_forthcoming.py`), which the `commit subjects` job runs.

## Scale verification

How the tool holds up on a large system
([#74](https://github.com/atinfinity/fastdds_transport_viz/issues/74)). Run on the Docker
host, one scenario at a time (they share the machine with the load); not part of CI:

```
[ROS_DISTRO=jazzy] scripts/scale_test.sh <small|medium|large|large_multi|limit|nav2|moveit> [--no-build]
```

| Scenario | Load |
|---|---|
| `small` / `medium` / `large` | 10 / 20 / 40 `scale_load` processes of one node each, 100 / 500 / 1000 topics, 4 readers per topic: 400 / 2000 / 4000 `/scale` pairs, plus `/parameter_events` (every node publishes and subscribes: processes² pairs) and `/rosout` |
| `large_multi` | `large` split across two bridged containers: processes 0–19 in `scale_load_a` (the tool's container, SHM among them), 20–39 in `scale_load_b` (UDPv4 to the others) |
| `limit` | records only: 60, 90, 135, … processes with 25 topics each, until the load or the tool falls over or less than 10 % of the memory is left; `limit_p<N>` per step |
| `nav2` | Nav2 + TurtleBot3 (`tb3_simulation_launch.py headless:=True`, default composition, initial pose, no goal) in the `nav2_tb3` service (image target `nav2`; Jazzy only: no Nav2 binaries for Lyrical, and Kilted, which has them, is out of scope since 1.1.0) |
| `moveit` | MoveIt 2 Panda demo (`moveit_resources_panda_moveit_config demo.launch.py`, mock hardware, `move_group` and `ros2_control` in one container, no display; its rviz2 aborts), no goal; Jazzy only |

The loads run with `FASTDDS_STATISTICS` in compose services of the `scale` profile. The tool
runs inside the load's container (`docker compose exec`, so it shares the host id and
`/dev/shm`) through `scripts/scale_measure.py`, after a 20 s warm-up (90 s for Nav2):

- one-shot: the default table three times (median), and once with `-v` for its line count;
- `--stats --json` with the default stop rule (settled, or the 30 s cap; [#168](https://github.com/atinfinity/fastdds_transport_viz/issues/168)) and at `--timeout 30`;
- `--watch --interval 2 --stats` for 60 s, without and with `-v`.

Budgets (the `limit` steps only record):

| Budget | Limit | Measured as |
|---|---|---|
| one-shot table | < 2 s | `collect` + `render` after the discovery wait, median of three |
| `--watch` frame | median < 250 ms, p95 < 500 ms | median and p95 of the `frame` times of the three 60 s runs (`--stats`, `--stats -v` and without `--stats`), the worst run of the three for each; the `Host` column and the `FAIL` line say what the host was doing (whole-VM cores before the tool and during the slowest watch run, the tool's own cores) ([#135](https://github.com/atinfinity/fastdds_transport_viz/issues/135), [#177](https://github.com/atinfinity/fastdds_transport_viz/issues/177)) |
| web viewer | first render < 3 s, every action (filter, select) < 100 ms at `large` | the 30 s `--stats` document, by hand (below the `FTV_PROFILE` table) |
| tool CPU | < 1 core | CPU time / wall time of the `--watch` runs and the 30 s `--stats` run, the highest |
| tool memory | < 300 MB | peak RSS (`wait4`) over every run |
| `--watch` statistics coverage | ≥ 95 % | pairs with measured packets / pairs whose deliveries `HISTORY_LATENCY` proves, at the last frame of a 60 s `--watch` run (`pairs_delivered_unmeasured` and `pairs_delivered` of the `apply_stats` phase, `stats.*` in the document), the lower of the two `--stats` runs; not judged when neither run saw a delivered pair ([#147](https://github.com/atinfinity/fastdds_transport_viz/issues/147)) |
| `--stats` coverage | ≥ 95 % | pairs with measured packets (`measured.packets > 0`, as for the `--watch` coverage) in the default `--stats` one-shot among those at `--timeout 30`; for the synthetic loads only the `/scale` pairs count (`/parameter_events` often sends nothing within a short window), for Nav2 every pair; 0 when the 30 s run measured none of them ([#153](https://github.com/atinfinity/fastdds_transport_viz/issues/153), [#168](https://github.com/atinfinity/fastdds_transport_viz/issues/168)) |

A `--watch` run whose frames never held a pair fails its row ("saw no pairs"): its frame times
would pass without timing anything. Only `medium` is judged: there `scale_test.sh` runs
`scale_measure.py --judge`, which prints `PASS` or `FAIL - <budget> <value> (must be …)` and
exits 1 when a budget with a value fails or the load died, on every distribution (Humble's
`stats_*` budgets have no value and are not judged), and `scale_test.sh` exits with it
([#167](https://github.com/atinfinity/fastdds_transport_viz/issues/167)). The other rungs
exit 0 whatever their row says: `large` takes most of the host and `limit` is meant to exceed
the budgets. The output of the runs is kept as
`<label>.watch-plain.txt` / `<label>.watch-verbose.txt` / `<label>.watch-nostats.txt`.

Machine: the host of every row (architecture, CPUs and memory as the containers see them) is
written into its row; nothing is pinned, the load and the tool share the machine. The CPU of
the whole VM is recorded with the load alone for 5 s before the tool runs
(`load_before.vm_cores_load_only`) and during every run, next to the tool's. The result lands
in `build/<distro>/scale/<label>.json` with every run and phase time, `<label>.viz.json` (the
30 s document), `<label>.stats-default.json` (the default one-shot), `<label>.table-v.txt`, and the Markdown
row in `rows.md`; copy the row into [Scale results](verification-log.md#scale-results).
`nav2` and `moveit` also write the 30 s document, gzipped, to `docs/data/stacks/<label>.viz.json.gz`:
`scripts/stack_report.py` summarizes those into the [Stack results](verification-log.md#stack-results-v1).

The one-shot pair count in a row is the lowest of the three default runs. Under load the
discovery events arrive in bursts, and the default `--quiet 1` can stop between two of them
and print part of the system; on a large system, pass `--quiet 3` or a longer `--timeout`
(see `discovery` in the profile below).

`FTV_PROFILE=1` makes `transport_viz` write one JSON line per phase to stderr (not a stable
interface; nothing in `--json` changes):

| `ftv_profile` | When | Fields besides `ms` |
|---|---|---|
| `discovery` | after the discovery wait, from start | `endpoints` (every endpoint the raw participant knows), `events` (discovery callbacks), `first_event_ms` (polled every 50 ms, 0 when nothing was discovered), `last_event_ms` |
| `drain` | `--stats`: reading the statistics readers | `samples`, `sample_lost`, `sample_lost_latency`, `sample_lost_at_start`, `sample_rejected`, `writers_incompatible_qos`, `drain_errors` (cumulative) |
| `resolve` | node names from the ROS graph (two rmw queries per topic), only on the frames that follow a discovery event or a `ros_discovery_info` sample, or come within 5 s of the last event ([#135](https://github.com/atinfinity/fastdds_transport_viz/issues/135)) | `refreshed` (1: the frame queried the graph) |
| `summarize` | pairing writers and readers | `endpoints`, `topics`, `pairs` (before the view filters) |
| `apply_stats` | `--stats` overlay | `pairs_delivered`, `pairs_delivered_unmeasured`, `pairs_delivered_absent` (the `stats.*` of the same names) |
| `collect` | the whole snapshot, the three above included | `endpoints`, `topics`, `pairs` (as shown) |
| `update` | `--watch`: changes against the previous frame | |
| `render` | table or JSON text | `bytes`, `lines` |
| `frame` | `--watch`: collect + update + render + output | `pairs` |

Web viewer, by hand (automation:
[#81](https://github.com/atinfinity/fastdds_transport_viz/issues/81)): serve the repository
root (`python3 -m http.server 8000` on the Docker host), open
`http://localhost:8000/web/index.html` and run `scripts/scale_viewer.js` in the page with
`SRC` set to `/build/<distro>/scale/<label>.viz.json` (and, for a mode of the page, `QUERY`
to its parameters, e.g. `width=bytes`). It loads the viewer five times in a
1400×900 iframe and reports medians:
- first render: from creating the iframe until the graph's SVG holds its edges (page, fetch, parse, layout);
- filter response: from setting a filter input and dispatching `input` until the viewer has rendered (its `document.body.dataset.render` counter moves) and one `requestAnimationFrame` later; since [#136](https://github.com/atinfinity/fastdds_transport_viz/issues/136) this includes the viewer's 100 ms typing debounce, so a filter cell reads about 100 ms above the work it timed;
- the filters are a topic filter `t00` (100 topics), a node filter `p00` (10 processes), and clearing each;
- select: the same from a click on the first arrow, and from the click on the background that clears the selection (#136).

Two animation frames at 60 Hz are the floor of every response cell: about 33 ms.

The tab must be in front: a hidden tab pauses `requestAnimationFrame`, and the snippet never
finishes. A tab driven by Claude in Chrome in a background window is hidden; the numbers in the log
were taken in headless Chrome (`--headless=new`, `Runtime.evaluate` over the DevTools
protocol), where the page counts as visible.

### Current status

As of 2026-09-22 ([Scale results](verification-log.md#scale-results) has every row):

- `medium` passes on Jazzy and Lyrical; the judged run can still fail when the host is busy,
  so re-run it before blaming a change.
- `large`, `large_multi` and the `limit` steps are over budget and not judged: the load alone
  takes most of the host, and the tool gets what is left.
- Humble has no statistics, so its `stats_*` budgets have no value.
- The web viewer holds its budget at `large` since [#136](https://github.com/atinfinity/fastdds_transport_viz/issues/136).

## Overhead measurement

`scripts/overhead_measure.py` ([#261](https://github.com/atinfinity/fastdds_transport_viz/issues/261))
measures what statistics and the tool cost the observed nodes, the tool itself, the web server and
the discovery traffic. It takes about 14 minutes, judges nothing and does not run in CI. In a
container of its own, after `colcon build` in the same image (the entrypoint sources the build):

```bash
docker run --rm --init -v $PWD:/ws -w /ws fastdds_transport_viz:jazzy \
  python3 scripts/overhead_measure.py --out build/overhead
```

It prints two Markdown tables and writes every run to `build/overhead/overhead.json`. `ROS_DOMAIN_ID` is
61 unless set. With `--network host` pass `--skip-net`: the bytes of the interfaces are then those
of the whole host. `--repeats`, `--window` and `--cells` make a shorter trial. The results are in
[verification-log.md](verification-log.md#overhead-results).

## Transport benchmark

`scripts/transport_benchmark.py` measures latency and CPU per message of one publisher and one
subscriber on four transports (UDPv4, SHM, data-sharing, data-sharing with loaned messages) at
1 KiB, 64 KiB, 1 MiB and 4 MiB: 16 cells, 5 repeats of a 30 s window at 30 Hz after 5 s of settling,
each process pinned to its own CPU (`--cpus`, default `2,3`). It uses the pub/sub node in
`tools/bench/ftv_bench`, which `colcon build` of the main workspace does not pick up: the script
builds it into `build/bench` itself. Before each cell it checks, with the tool, that the pair uses
the transport the cell is meant to test, and stops otherwise. It takes about 50 minutes, judges
nothing and does not run in CI. Build the main package first, in the same image (the entrypoint
sources the build), then run in a container of its own with a `/dev/shm` of 1 GiB:

```bash
docker run --rm --init --shm-size=1g -v $PWD:/ws -w /ws fastdds_transport_viz:jazzy \
  python3 scripts/transport_benchmark.py --out docs/data/benchmark
```

It prints three Markdown tables (p50, p99, CPU per message) and writes every run to
`docs/data/benchmark/<distro>.json.gz`; `python3 scripts/benchmark_report.py <file>` prints the
tables again. `ROS_DOMAIN_ID` is 62 unless set. Pass the image digest with `--image` or
`$BENCH_IMAGE`, or the record has none. `--repeats`, `--window`, `--settle`, `--hz` and
`--cells COLUMN:SIZE,...` (columns `udpv4 shm ds ds_loan`, sizes `1k 64k 1m 4m`) make a shorter
trial; `--no-build` uses the existing `install/bench`. `--expect-override UDPv4|SHM|DATA_SHARING`
expects that transport in every cell, to see the verification fail. The results are in
[verification-log.md](verification-log.md#transport-benchmark-results).

## Quality declaration

The three packages declare REP 2004 Quality Level 3 (Linux only, so with an exception for
Windows 10): [`fastdds_transport_viz`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz/QUALITY_DECLARATION.md),
[`fastdds_transport_viz_cli`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz_cli/QUALITY_DECLARATION.md),
[`rqt_transport_viz`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/rqt_transport_viz/QUALITY_DECLARATION.md), and the
[security policy](https://github.com/atinfinity/fastdds_transport_viz/blob/main/SECURITY.md)
([#87](https://github.com/atinfinity/fastdds_transport_viz/issues/87),
[#315](https://github.com/atinfinity/fastdds_transport_viz/issues/315)). They state facts about
this repository, so keep them true: update them in the same pull request when a change
touches what they declare - the public API or its versioning, a runtime dependency in
`package.xml`, the supported distributions or platforms (the CI matrix), the required checks
or the security policy.

## Documentation site

This documentation is built with [Zensical](https://zensical.org/) (#243): English at `/`,
Japanese at `/ja/` from the `*.ja.md` files, English fallback for untranslated pages.
Zensical has no i18n plugin, so `scripts/build_docs.py` runs two builds:

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    SCRIPT["scripts/build_docs.py"]
    EN["English build<br/>zensical.toml as it is,<br/>without the *.ja.md files"]
    STAGE["staging copy of docs/<br/>each x.ja.md becomes x.md"]
    JA["Japanese build<br/>language ja, [i18n.ja.nav],<br/>site_url + ja/"]
    SITE["site/"]
    SITEJA["site/ja/"]
    SCRIPT --> EN
    SCRIPT --> STAGE
    EN --> SITE
    STAGE --> JA
    JA --> SITEJA
```

- the English site is `zensical.toml` as it is, which leaves out the `*.ja.md` files;
- the Japanese site is built from a staging copy of `docs/` in which each `x.ja.md` becomes
  `x.md` (its links to the other `.ja.md` pages follow), with a config derived from
  `zensical.toml`: language `ja`, the nav titles of its `[i18n.ja.nav]` table, the
  `site_description` of `[i18n.ja]` and `site_url` + `ja/`. Every nav title, sections included, needs an entry in that table: the build
  fails on one that has none, so a new page never shows in English on the Japanese site. An error of this build names the
  staged `x.md`, which is `docs/x.ja.md` when that file exists;
- both builds use the theme override `overrides/main.html` (`custom_dir`): the front page
  title is the site name, and every page has Open Graph and Twitter card tags.

`.github/workflows/docs.yml` runs the script on pull requests and deploys `site/` to GitHub
Pages on pushes to `main`, in both cases only when `docs/**`, any `*.md` file,
`zensical.toml`, `overrides/**`, the script or the workflow itself changed (the aggregate `Docs result`
check passes otherwise). Broken links and anchors fail both builds (`--strict`). The same
workflow runs [lychee](https://github.com/lycheeverse/lychee) offline over every Markdown
file of the repository, which covers the files outside `docs/` and the links as GitHub
renders them. The two differ on one point: on the site a Japanese page's link to `x.md` goes to `x.ja.md`,
on GitHub it does not, so a Japanese page links `x.ja.md` directly. The English-only pages
(architecture, development) are also served under `/ja/`, where their links go to the
Japanese pages, so every heading of a `.ja.md` carries the id of its English heading
(`## 見出し {#english-id}`); the build fails when the heading ids of a page differ between the
two languages. Locally:

```
pip install -r docs/requirements.txt
python3 scripts/build_docs.py --serve   # both languages: http://127.0.0.1:8000/fastdds_transport_viz/
zensical serve                          # live preview of the English site only
docker run --rm -v "$PWD":/w -w /w lycheeverse/lychee --offline --include-fragments --exclude-path build './**/*.md'
```

## Colored output examples

`docs/images/example-table.svg` and `example-watch.svg` (used by `cli.md` and
`how-it-works.md`) are real output: `scripts/render_examples.sh` starts the demo and
verification nodes in the dev container, captures `transport_viz --color always` into
`docs/images/*.ansi` (the table through `script` on a terminal of 155 columns, so that its rows are
fitted, the `--watch` frames without a terminal), and `scripts/ansi2svg.py` renders the ANSI colors as SVG. Re-run
the script (Docker host) after changing the table layout or the palette and commit the
`.ansi` and `.svg` files; it is not part of CI.
`docs/images/readme-before-after.gif` (the README, #517) is the same story as a terminal recording:
`scripts/render_readme_gif.sh [capture|render]` captures the before and after output of the README example
from the published image (`ghcr.io/atinfinity/fastdds_transport_viz:jazzy`, or `FTV_IMAGE`) run with
`--network none` into `docs/images/readme-*.ansi`, then renders six frames (`scripts/readme_gif.js`, headless
Chrome, ffmpeg) into the GIF and checks its length and size (1 MB at most); it is not part of CI.

`docs/images/rqt-panel.png` (used by `rqt.md`) is the panel itself with `web/sample/sample.json`
and the report of the built `transport_viz doctor`, rendered without a display
(`QT_QPA_PLATFORM=offscreen`) by `scripts/rqt_screenshot.py`. Render it again after changing the
columns or the tabs of the panel, on Jazzy, in the `gui` container with the workspace built and
sourced: `python3 scripts/rqt_screenshot.py`; it is not part of CI.

`docs/images/web-viewer-graph.jpg` and `web-viewer-table.jpg` (used by `web-viewer.md`, `index.md` and
`cli.md`) are the viewer with `web/sample/sample.json` (`view=detailed`; the graph with the
`/talker` to `/listener` pair selected), shot by `scripts/web_screenshots.js` through the CDP driver of the
browser tests, which needs headless Chrome on the PATH and nothing else: `node scripts/web_screenshots.js docs`.
`web-viewer-junction.jpg` (the `Junction` row of `web-viewer.md`) is `web/sample/junction.json` with its junction clicked, shot by the
same command.
Run it again after changing the layout of the viewer and look at the images before committing them;
it is not part of CI. `node scripts/web_screenshots.js pr [OUTDIR]` shoots light and dark, graph, table and junction, for a pull request (set `FTV_WEB_ROOT` to a `git worktree` of `main` to shoot the old viewer from the
same composition). `web-viewer-live.jpg` is shot by hand from a running `transport_viz_web --stats --interval 1`
(`node scripts/web_screenshots.js live http://localhost:8765/ OUT.jpg` gives the live view; for the docs image,
shoot it at 1280 x 860 after a few updates and click the `/talker` to `/listener` edge first, as `clickEdge`
does for the graph image), with the demo
nodes of `scripts/render_examples.sh` running in the dev container.

The sample of both READMEs is also real output, from one Jazzy container with a build of `main`
and a `ROS_DOMAIN_ID` without other nodes: the commands shown, then `doctor` once more. Repeat
it after changing the table, the report of `doctor` or the remedy of `reader-no-shm-locator`,
and shorten it by `…` only, to 100 columns.

## Japanese documentation

`README.ja.md` and `docs/*.ja.md` mirror the English user documentation (README,
index, getting-started, cli, pitfalls, how-it-works, statistics, data-sharing, web-viewer,
comparison, glossary, limitations); English is the source of truth and tool output stays English. When one of
those English files changes, update its `.ja.md` and the "as of" date in its header. The
README and the front page (`docs/index.md`) share their introduction only, the first paragraph;
`scripts/build_docs.py` fails when the two differ (in either language). The pages of the Project
section (this file, architecture.md and multi-host-design.md) and verification-log.md have no
translation; their Japanese nav titles say "(英語)".

## Layout

See [architecture.md](architecture.md): components, the flow of one run, the data model,
the Fast DDS 2.14 / 3.x compatibility layer, the repository layout and extension points.

## Release procedure

The packages are released together under one version; 1.1.0, 2.0.0, 2.0.1 and 2.1.0 were made
by hand, later versions by release-please
([`release-please.yml`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/.github/workflows/release-please.yml),
[#326](https://github.com/atinfinity/fastdds_transport_viz/issues/326)).

<!-- keep in sync with the steps below -->
```mermaid
flowchart LR
    subgraph PR["one ordinary pull request"]
        direction TB
        S1["1. CHANGELOGs<br/>add the missing Forthcoming entries"]
        S2["2. Version<br/>check the release pull request title"]
        S3["3. Roadmap<br/>update the Roadmap and the READMEs"]
        S1 --> S2
        S2 --> S3
    end
    subgraph REL["release pull request"]
        direction TB
        S5["5. Check it<br/>date Forthcoming commit, checks passed"]
        S6["6. Merge it<br/>release vX.Y.Z is marked latest"]
        S5 --> S6
    end
    subgraph AFTER["after the merge"]
        direction TB
        S7["7. Release notes<br/>summary + new CHANGELOG sections"]
        S8["8. Images<br/>X.Y.Z-distro for every distribution"]
        S9["9. Foxglove extension<br/>the .foxe asset is attached"]
        S7 --> S8
        S8 --> S9
    end
    PR -->|"4. merge it"| REL
    REL --> AFTER
```

### What release-please does

- On every push to `main` it rebuilds one release pull request, `chore(main): release X.Y.Z`,
  labelled `autorelease: pending`. The version follows from the Conventional Commits since the
  last release (`feat` a minor, `fix` a patch, `!` or `BREAKING CHANGE:` a major) and is
  written into the three `package.xml`, the two `setup.py`, `foxglove/package.json` (`version`),
  `foxglove/package-lock.json` (`version` and `packages[""].version`) and
  `.release-please-manifest.json`.
- The job `date Forthcoming` of the same run adds a commit to that branch,
  `docs(changelog): date Forthcoming as X.Y.Z (YYYY-MM-DD)`, with the day of the run in UTC.
  A `CHANGELOG.rst` without a `Forthcoming` section, or with an empty one, belongs to a package
  without a change of its own: it gets a section for this version with the entry
  `* No changes.`, with a notice. The job fails, and writes nothing, when no file has an entry or a file is not as
  expected.
- The branch is rebuilt from `main` on every push, so an edit made on it is lost. Everything
  goes into `main` by an ordinary pull request, and the next run rebuilds and dates the branch.
- Merging the release pull request is the release: the run of that merge creates the GitHub
  release and with it the lightweight tag `vX.Y.Z` on the merge commit, and relabels the pull
  request `autorelease: tagged`. The tag starts
  [`release.yml`](https://github.com/atinfinity/fastdds_transport_viz/actions/workflows/release.yml)
  ([#78](https://github.com/atinfinity/fastdds_transport_viz/issues/78)), which builds the
  images and attaches the [Foxglove extension](foxglove.md) to the release
  ([#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313)).

### Steps

1. **CHANGELOGs.** Go through `git log vX.Y.Z..main` (the last tag) and add a `Forthcoming`
   entry for every user-visible change that lacks one, in the `CHANGELOG.rst` of
   `src/fastdds_transport_viz`, `src/fastdds_transport_viz_cli` and `src/rqt_transport_viz`.
2. **Version.** Check the version in the title of the release pull request against the
   `semver` rules of the
   [quality declaration](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz/QUALITY_DECLARATION.md#api-stability-policy-1iv)
   (a breaking change to the declared public API is a major release). To choose another one,
   merge a commit to `main` with a `Release-As: X.Y.Z` footer. List the breaking changes at
   the top of the `Forthcoming` sections.
3. **Roadmap.** Update the [Roadmap](#roadmap) below: the Done entries, the Open list and its
   "As of" date, and the summary in the Roadmap section of both READMEs. The READMEs and the getting-started pages name no version: they link the
   newest release and point to Forthcoming for what came after it.
4. Merge steps 1 to 3 in one ordinary pull request.
5. **Check the release pull request.** Wait for the run of that merge. The release pull request
   should have the `date Forthcoming` commit on top, and its checks should have passed. In the
   run's notices, look for a `CHANGELOG.rst` that should not have been skipped. The date is the
   day of the last run, that is of the last push to `main`, not of the merge of the release
   pull request: to release on a later day, re-run the last run of the workflow on `main`
   first (`gh run rerun <run>`).
6. **Merge the release pull request.** Then check the run of the merge: the release `vX.Y.Z`
   exists and is marked latest.
7. **Release notes.** release-please's notes are the body of the release pull request: the
   `feat` and `fix` commits, and a section of breaking changes when there are any. Replace
   them with a short summary followed by the new CHANGELOG sections:
   `gh release edit vX.Y.Z --notes-file <notes>`.
8. **Images.** Check that `release.yml` passed and that the
   [package](https://github.com/atinfinity/fastdds_transport_viz/pkgs/container/fastdds_transport_viz)
   has `X.Y.Z-<distro>` for every distribution, and `<distro>` / `latest` on the new digests. A
   failed run publishes nothing. Re-run it after the fix with
   `gh workflow run release.yml -f tag=vX.Y.Z`; the same command rebuilds a release on updated
   base images. The first run creates the package as private: make it public once in its
   settings (Package settings → Change visibility).
9. **Foxglove extension.** Check that the release has the asset
   `atinfinity.fastdds-transport-viz-foxglove-X.Y.Z.foxe`, from the `Foxglove extension` job of
   the same run. On a pushed tag the job fails when `foxglove/package.json` does not have the
   version of the tag; that is fixed only by a new release. Running
   `gh workflow run release.yml -f tag=vX.Y.Z` again helps only when the release was missing or
   the upload failed: it builds the `.foxe` and replaces the asset. Run by hand for an older tag
   whose `foxglove/package.json` has another version, or none, the job skips the extension with
   a notice.

### When release-please fails

- **The release pull request is wrong, or the dating failed.** Correct `main` by a pull
  request; the run of its merge rebuilds the branch and dates it again. A failed run can also
  be re-run: `gh run rerun <run> --failed`.
- **The release pull request was merged, but no release or tag was made.** Re-run the failed
  run of the merge first. Failing that, make them by hand from the merge commit:
  - `git tag vX.Y.Z <merge commit>`, then `git push origin vX.Y.Z` (a lightweight tag, as
    release-please makes);
  - `gh release create vX.Y.Z --title vX.Y.Z --notes-file <notes> --latest`;
  - on the release pull request, replace the label `autorelease: pending` with
    `autorelease: tagged`, or the next run tries to release it again.

  A tag pushed with your own credentials starts `release.yml` (steps 8 and 9); its
  `Foxglove extension` job waits five minutes for the release, so create it right after the
  push, or run the workflow again once it exists.
- **Without release-please.** Make the release pull request by hand on a `release/X.Y.Z`
  branch:
  - set the version in the three `src/*/package.xml`, in `src/fastdds_transport_viz_cli/setup.py` and
    `src/rqt_transport_viz/setup.py`, in `foxglove/package.json` and the two `version` of
    `foxglove/package-lock.json`, and in `.release-please-manifest.json`, so that the next
    release is counted from this one;
  - date the CHANGELOGs with
    `python3 scripts/date_forthcoming.py X.Y.Z YYYY-MM-DD src/*/CHANGELOG.rst`.

  Before the merge, close the release pull request of release-please and turn the workflow off
  with `gh workflow disable release-please.yml`. Otherwise the run of the merge finds the
  manifest at X.Y.Z with no release of it yet: it counts the commits from the start of the
  history, opens a release pull request with a wrong version, and its `date Forthcoming` job
  fails. Merge once CI is green, tag and release as above (no label to change), then turn the workflow on again with
  `gh workflow enable release-please.yml`. The next push to `main` counts from the new release.

Releasing into the ROS build farm with `bloom-release` is not done yet
([#50](https://github.com/atinfinity/fastdds_transport_viz/issues/50)).

## Roadmap

As of 2026-12-11. The [issue tracker](https://github.com/atinfinity/fastdds_transport_viz/issues)
is the source of truth; update this list when closing an issue.

Done:

- M1 discovery-based prediction, table/JSON, tests, Docker env
- M2 `--stats`: measured per-locator traffic via the Fast DDS statistics module, host
  names, mismatch detection
- M3 data-sharing confidence from `HISTORY_LATENCY` + traffic
- M4 multi-host verification with containers on x86_64 and arm64 —
  [#1](https://github.com/atinfinity/fastdds_transport_viz/issues/1)
- M5 richer `--watch`: change marks, colors, keys, alternate screen —
  [#2](https://github.com/atinfinity/fastdds_transport_viz/issues/2)
- Web viewer for `--json` (graph/table) —
  [#3](https://github.com/atinfinity/fastdds_transport_viz/issues/3), live mode
  (`transport_viz_web`) — [#10](https://github.com/atinfinity/fastdds_transport_viz/issues/10)
- `ros2 transport list` / `codes` (ros2cli extension) —
  [#4](https://github.com/atinfinity/fastdds_transport_viz/issues/4)
- `--node` filter — [#7](https://github.com/atinfinity/fastdds_transport_viz/issues/7)
- Transport configurations verified: `LARGE_DATA`/TCPv4, UDPv6, Discovery Server,
  `LOCALHOST`/`OFF`, large SHM samples —
  [#6](https://github.com/atinfinity/fastdds_transport_viz/issues/6)
- Data-sharing confirmed with `--stats` through `DATA_COUNT` —
  [#9](https://github.com/atinfinity/fastdds_transport_viz/issues/9)
- Web viewer: node filter — [#18](https://github.com/atinfinity/fastdds_transport_viz/issues/18)
- Fast DDS 3.x (Kilted / Rolling) next to 2.14 (Jazzy) —
  [#5](https://github.com/atinfinity/fastdds_transport_viz/issues/5)
- Humble (Fast DDS 2.6): prediction, statistics unavailable in the binary —
  [#48](https://github.com/atinfinity/fastdds_transport_viz/issues/48)
- Japanese README and user docs — [#8](https://github.com/atinfinity/fastdds_transport_viz/issues/8)
- the shared-memory line (`/dev/shm` capacity, Fast DDS files, stale files,
  IPC-namespace visibility)

- Two physical hosts on a Wi-Fi LAN (x86_64 ↔ Jetson Orin NX), prediction and `--stats`
  in both directions — [#15](https://github.com/atinfinity/fastdds_transport_viz/issues/15)
- QoS request/offer check: incompatible pairs shown as `NONE` —
  [#45](https://github.com/atinfinity/fastdds_transport_viz/issues/45)
- `LATENCY` column from `HISTORY_LATENCY` —
  [#46](https://github.com/atinfinity/fastdds_transport_viz/issues/46)
- `LOSS` column and reliability counters (`RTPS_LOST`, resends, heartbeats, acknacks) —
  [#47](https://github.com/atinfinity/fastdds_transport_viz/issues/47)
- Selected and measured locators: `--locators`, the JSON `locator` /
  `measured.locators[]` fields and the `measured-locator-mismatch` warning —
  [#63](https://github.com/atinfinity/fastdds_transport_viz/issues/63)
- ROS 2 Lyrical Luth (Fast DDS 3.6) in place of Kilted, which reaches EOL in December
  2026 — [#68](https://github.com/atinfinity/fastdds_transport_viz/issues/68)
- Release 1.1.0: `--locators`, the locator fields in the JSON, Lyrical in place of
  Kilted — [#70](https://github.com/atinfinity/fastdds_transport_viz/issues/70)
- CI on arm64 runners (Jazzy / Lyrical build & test, integration scenarios) —
  [#75](https://github.com/atinfinity/fastdds_transport_viz/issues/75)
- Refuse to start on an RMW other than Fast DDS's (exit 1, naming it) —
  [#72](https://github.com/atinfinity/fastdds_transport_viz/issues/72)
- `rmw_fastrtps_dynamic_cpp` verified and accepted; CI runs the suite on it —
  [#73](https://github.com/atinfinity/fastdds_transport_viz/issues/73)
- `transport_viz diff` / `ros2 transport diff`: compare two `--json` snapshots; the web
  viewer compares two documents and highlights `changes` —
  [#77](https://github.com/atinfinity/fastdds_transport_viz/issues/77)
- Fast DDS 3.x Easy Mode (`ROS2_EASY_MODE`) and the `P2P` builtin transport verified on
  Kilted 3.2.4 and Lyrical 3.6.2 (launch test, `easy_mode_shm` / `easy_mode_tcp`
  scenarios); the discovery CLI no longer corrupts `--json` —
  [#71](https://github.com/atinfinity/fastdds_transport_viz/issues/71)
- Scale verification on Nav2 + TurtleBot3 and a synthetic `scale_load` ladder
  (`scripts/scale_test.sh`, `FTV_PROFILE`, "Scale results") —
  [#74](https://github.com/atinfinity/fastdds_transport_viz/issues/74)
- Type mismatches on the same topic: `type-name-mismatch` as a `NONE` pair and the
  `type-hash-mismatch` warning from the REP-2011 type hash —
  [#85](https://github.com/atinfinity/fastdds_transport_viz/issues/85)
- Services and actions grouped under `--all`: one `SERVICE` / `ACTION` row per
  client-server pair, `kind` / `group` / `direction` in `--json`, the same grouping in the
  web viewer's Table tab —
  [#84](https://github.com/atinfinity/fastdds_transport_viz/issues/84)
- Metrics export: `/metrics` in the Prometheus text format from `transport_viz_web`, and
  `--csv` (one row per pair) —
  [#83](https://github.com/atinfinity/fastdds_transport_viz/issues/83)
- REP 2004 quality declarations (Level 3) for both packages and `SECURITY.md` —
  [#87](https://github.com/atinfinity/fastdds_transport_viz/issues/87)
- `--advise`: the remedy of every reason code —
  [#76](https://github.com/atinfinity/fastdds_transport_viz/issues/76)
- CI: Dependabot for the actions, a weekly Rolling run, a coverage job with a Coveralls
  badge — [#79](https://github.com/atinfinity/fastdds_transport_viz/issues/79),
  [#80](https://github.com/atinfinity/fastdds_transport_viz/issues/80)
- Web viewer: browser-level tests, record and replay with a timeline, the live history,
  Discovery Servers and their clients —
  [#81](https://github.com/atinfinity/fastdds_transport_viz/issues/81),
  [#82](https://github.com/atinfinity/fastdds_transport_viz/issues/82),
  [#218](https://github.com/atinfinity/fastdds_transport_viz/issues/218),
  [#86](https://github.com/atinfinity/fastdds_transport_viz/issues/86)
- Release 2.0.0: split IPC namespaces, the `HZ` column, the settle rule, type
  mismatches, services and actions, `diff`, record/replay, metrics export
- Release 2.0.1: documentation brought in line with 2.0.0, the verification log, the
  release procedure, link and workflow checks in CI —
  [#224](https://github.com/atinfinity/fastdds_transport_viz/issues/224)
- Ready-to-run Docker image on GHCR for Humble, Jazzy and Lyrical (amd64, arm64), built and
  smoke-tested at every release tag —
  [#78](https://github.com/atinfinity/fastdds_transport_viz/issues/78)
- Release 2.1.0: the first release published as a container image
- `doctor`, `check`, `advise` and `whatif`: a report by code, a policy for CI, the
  configuration of a remedy, the prediction of a setting —
  [#247](https://github.com/atinfinity/fastdds_transport_viz/issues/247),
  [#249](https://github.com/atinfinity/fastdds_transport_viz/issues/249),
  [#248](https://github.com/atinfinity/fastdds_transport_viz/issues/248),
  [#250](https://github.com/atinfinity/fastdds_transport_viz/issues/250)
- Kernel counters of the host and the discovery load, with their codes —
  [#252](https://github.com/atinfinity/fastdds_transport_viz/issues/252),
  [#253](https://github.com/atinfinity/fastdds_transport_viz/issues/253)
- The simple view of the CLI and the web viewer; filters, sort, grouping, the summary,
  `--matrix` and the folded parameter services of `--all` —
  [#299](https://github.com/atinfinity/fastdds_transport_viz/issues/299),
  [#283](https://github.com/atinfinity/fastdds_transport_viz/issues/283),
  [#284](https://github.com/atinfinity/fastdds_transport_viz/issues/284),
  [#285](https://github.com/atinfinity/fastdds_transport_viz/issues/285),
  [#286](https://github.com/atinfinity/fastdds_transport_viz/issues/286)
- The rqt panel `rqt_transport_viz` —
  [#258](https://github.com/atinfinity/fastdds_transport_viz/issues/258)
- Release 2.2.0: `doctor`, `check`, `advise`, `whatif`, the kernel counters and the
  discovery load, the simple view, filters, sort, grouping and `--matrix`, the rqt panel,
  `ros2 transport mcp` / `graph` / `bag`, and `ROS_STATIC_PEERS` /
  `ROS_AUTOMATIC_DISCOVERY_RANGE` for the observer
- Releases 2.3–2.11, by theme:
  - Observation floor and defaults of a one-shot run: 3.5 s floor, `--timeout` 6 s (2.3–2.7)
  - The Foxglove panel with a live source and `--allow-origin` (2.4–2.5)
  - A new look and the verdict sentence of the web viewer (2.6–2.7)
  - Discovery reason codes: Wi-Fi multicast over IPv6, the discovery multicast port, a host id shared by two addresses; the profile variable Fast DDS 3.x reads ([#329](https://github.com/atinfinity/fastdds_transport_viz/issues/329)) (2.8)
  - Web viewer moved into the package directory; `ros2transport` renamed `fastdds_transport_viz_cli` (2.9)
  - The testing helpers `fastdds_transport_viz_cli.testing` ([#530](https://github.com/atinfinity/fastdds_transport_viz/issues/530)), the troubleshooting page, the matrix view of dense processes — [#499](https://github.com/atinfinity/fastdds_transport_viz/issues/499), [#516](https://github.com/atinfinity/fastdds_transport_viz/issues/516) (2.10)
  - One junction for a topic with several publishers or subscribers and channel routing — [#504](https://github.com/atinfinity/fastdds_transport_viz/issues/504), [#505](https://github.com/atinfinity/fastdds_transport_viz/issues/505); the zoom-out level of detail and the amber warning (2.11)

Open, by priority (labels `priority/1-high` … `priority/3-low` on the issues):

`priority/1-high`: none open.

`priority/2-medium`:

- Distribution: bloom release for Jazzy/Humble/Lyrical — [#50](https://github.com/atinfinity/fastdds_transport_viz/issues/50)
- Report the Fast DDS 3.6 statistics heartbeat stall upstream — [#157](https://github.com/atinfinity/fastdds_transport_viz/issues/157)
- Report the per-socket statistics sequence stamping upstream — [#198](https://github.com/atinfinity/fastdds_transport_viz/issues/198)

`priority/3-low`:

- DDS Security (SROS2) — [#49](https://github.com/atinfinity/fastdds_transport_viz/issues/49)
- Report to eProsima: Easy Mode hides endpoints from a host without a node of their type — [#100](https://github.com/atinfinity/fastdds_transport_viz/issues/100)

No priority label:

- Foxglove extension panel with the transport of each pair — [#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313)
- Rolling: `rmw_fastrtps` no longer reads `FASTRTPS_DEFAULT_PROFILES_FILE` — [#329](https://github.com/atinfinity/fastdds_transport_viz/issues/329)
- Transport benchmark — [#538](https://github.com/atinfinity/fastdds_transport_viz/issues/538)
- Multi-host aggregate view (design first) — [#539](https://github.com/atinfinity/fastdds_transport_viz/issues/539)

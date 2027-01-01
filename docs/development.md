# Development environment and scenarios

The Docker environment, the verification nodes and the scenarios to run by hand, and how this documentation is built.

| Moved from this page | |
|---|---|
| [Tests](tests-and-ci.md#tests), [Continuous integration](tests-and-ci.md#continuous-integration), [Quality declaration](tests-and-ci.md#quality-declaration) | [Tests and continuous integration](tests-and-ci.md) |
| [Scale verification](verification.md#scale-verification), [Overhead measurement](verification.md#overhead-measurement), [Transport benchmark](verification.md#transport-benchmark) | [Scale verification and benchmarks](verification.md) |
| [Release procedure](release.md) | [Release procedure](release.md) |
| [Roadmap](roadmap.md) | [Roadmap](roadmap.md) |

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
| `secured_multi_container` | `talker`, `listener` with `ROS_SECURITY_*` and an enclave each, from a keystore the scenario creates in `build/<distro>/security_keystore`; the tool with an enclave of its own, then without one | `UDPv4`, `different-host`; without credentials no `/chatter` and the warning about DDS Security |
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
| `scale_load --index I --processes P [--nodes N] [--topics T] [--readers R] [--seed S] [--rate HZ]` | one process of a synthetic system for the [scale verification](verification.md#scale-verification): every topic has one writer and R readers in other processes chosen from the seed, `std_msgs/String` at 10 Hz, every tenth topic `std_msgs/Int32` |
| `rate_load pub\|sub\|both --topic NAME [--hz HZ] [--bounded \| --size N]` | one publisher and/or subscription on one topic at a fixed rate for the delivered-rate verification (`rate_stats`) and the [overhead measurement](verification.md#overhead-measurement): `std_msgs/String`, or `std_msgs/Int32` with `--bounded` (data-sharing eligible); `both` keeps rclcpp intra-process communication off so the same-process pair still goes through Fast DDS; prints the published and received counts on exit. `--size N` sends a String of N bytes (at least 20) with its send time at the head, and the subscription prints the latencies; `SIGUSR1` starts the counts anew |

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
`docs/images/readme-before-after.gif` (the README shows its annotated copies, see below; #517) is a terminal recording of
`ros2 transport list /chatter --watch` while the listener is restarted. `scripts/render_readme_gif.sh capture`
(Docker host, Linux) runs the published image (`ghcr.io/atinfinity/fastdds_transport_viz:jazzy`, or `FTV_IMAGE`,
for example a local `docker build --target release --build-arg ROS_DISTRO=jazzy -t <tag> -f docker/Dockerfile .`)
with `--network none`, restarts the listener without `FASTDDS_BUILTIN_TRANSPORTS` and keeps the session as
`docs/images/readme-watch.{typescript,timing,events}`. `render` (macOS or Linux, no Docker; `CHROME` names the
browser) turns it into the GIF with `scripts/readme_gif.js`, headless Chrome and ffmpeg: about 18 s and 9 frames, a
caption under the terminal saying what the other terminal did, and a check of length and size (1 MB at most). It is
not part of CI.

`docs/images/rqt-panel.png` (used by `index.md`) is the panel itself with `web/sample/sample.json`
and the report of the built `transport_viz doctor`, rendered without a display
(`QT_QPA_PLATFORM=offscreen`) by `scripts/rqt_screenshot.py`. Render it again after changing the
columns or the tabs of the panel, on Jazzy, in the `gui` container with the workspace built and
sourced: `python3 scripts/rqt_screenshot.py`; it is not part of CI.

`docs/images/web-viewer-graph.jpg` and `web-viewer-table.jpg` (used by `index.md` and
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

The `*-notes.en.*` and `*-notes.ja.*` images (used by the README, `web-viewer.md`, `rqt.md`, `comparison.md` and
their Japanese pages) are `readme-before-after.gif`, `web-viewer-graph.jpg`, `rqt-panel.png` and
`comparison-monitor-locators.png` with frames and numbered labels, drawn by `python3 scripts/annotate_screenshots.py` (Pillow, and a font with Japanese
glyphs: macOS has one, elsewhere name it with `--font`). Run it again after making one of the four again, and
check the positions (for the GIF also the frame numbers) in the script by eye; it is not part of CI.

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
section (this file, tests-and-ci.md, verification.md, release.md, roadmap.md, changelog.md, architecture.md and multi-host-design.md) and verification-log.md have no
translation; their Japanese nav titles say "(英語)".

## Layout

See [architecture.md](architecture.md): components, the flow of one run, the data model,
the Fast DDS 2.14 / 3.x compatibility layer, the repository layout and extension points.


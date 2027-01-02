# Roadmap

What is done and what is open; part of the [development guide](development.md).

As of 2027-01-02. The [issue tracker](https://github.com/atinfinity/fastdds_transport_viz/issues)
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
- The rqt panel `rqt_fastdds_transport_viz` —
  [#258](https://github.com/atinfinity/fastdds_transport_viz/issues/258)
- Release 2.2.0: `doctor`, `check`, `advise`, `whatif`, the kernel counters and the
  discovery load, the simple view, filters, sort, grouping and `--matrix`, the rqt panel,
  `ros2 transport mcp` / `graph` / `bag`, and `ROS_STATIC_PEERS` /
  `ROS_AUTOMATIC_DISCOVERY_RANGE` for the observer
- Releases 2.3–2.12, by theme:
  - Observation floor and defaults of a one-shot run: 3.5 s floor, `--timeout` 6 s (2.3–2.7)
  - The Foxglove panel with a live source and `--allow-origin` (2.4–2.5)
  - A new look and the verdict sentence of the web viewer (2.6–2.7)
  - Discovery reason codes: Wi-Fi multicast over IPv6, the discovery multicast port, a host id shared by two addresses; the profile variable Fast DDS 3.x reads ([#329](https://github.com/atinfinity/fastdds_transport_viz/issues/329)) (2.8)
  - Web viewer moved into the package directory; `ros2transport` renamed `fastdds_transport_viz_cli` (2.9)
  - The testing helpers `fastdds_transport_viz_cli.testing` ([#530](https://github.com/atinfinity/fastdds_transport_viz/issues/530)), the troubleshooting page, the matrix view of dense processes — [#499](https://github.com/atinfinity/fastdds_transport_viz/issues/499), [#516](https://github.com/atinfinity/fastdds_transport_viz/issues/516) (2.10)
  - One junction for a topic with several publishers or subscribers and channel routing — [#504](https://github.com/atinfinity/fastdds_transport_viz/issues/504), [#505](https://github.com/atinfinity/fastdds_transport_viz/issues/505); the zoom-out level of detail and the amber warning (2.11)
  - Several hosts: `transport_viz_hosts` merges the documents of several agents and serves a Merged view; rqt, Foxglove and `ros2 transport mcp` read one host of it — [#539](https://github.com/atinfinity/fastdds_transport_viz/issues/539), [#587](https://github.com/atinfinity/fastdds_transport_viz/issues/587); the transport benchmark by message size — [#538](https://github.com/atinfinity/fastdds_transport_viz/issues/538) (2.12)
- Release 3.0.0: the rqt panel renamed `rqt_fastdds_transport_viz` for the rosdistro review
  (breaking) — [#606](https://github.com/atinfinity/fastdds_transport_viz/issues/606);
  `ros2 transport list` takes topic names —
  [#600](https://github.com/atinfinity/fastdds_transport_viz/issues/600)
- The entry in the rosdistro index for Humble, Jazzy and Lyrical —
  [ros/rosdistro#56210](https://github.com/ros/rosdistro/pull/56210)
- Reports upstream: the built-in statistics writers pace delivery by their 3 s heartbeat —
  [#157](https://github.com/atinfinity/fastdds_transport_viz/issues/157); the per-socket
  statistics sequence stamping — [#198](https://github.com/atinfinity/fastdds_transport_viz/issues/198);
  Easy Mode hiding endpoints — [#100](https://github.com/atinfinity/fastdds_transport_viz/issues/100);
  the empty `RTPS_SENT` counts of Fast DDS Monitor —
  [#638](https://github.com/atinfinity/fastdds_transport_viz/issues/638)
- Rolling: `rmw_fastrtps` no longer reads `FASTRTPS_DEFAULT_PROFILES_FILE` —
  [#329](https://github.com/atinfinity/fastdds_transport_viz/issues/329)
- Release 3.1.0: a graph under DDS Security (SROS 2): the hosts of its participants, its
  endpoints and transports with an enclave of the tool's own, and what `--stats` needs —
  [#648](https://github.com/atinfinity/fastdds_transport_viz/issues/648),
  [#649](https://github.com/atinfinity/fastdds_transport_viz/issues/649),
  [#650](https://github.com/atinfinity/fastdds_transport_viz/issues/650)

Open, by priority (labels `priority/1-high` … `priority/3-low` on the issues):

`priority/1-high`: none open.

`priority/2-medium`:

- Distribution: bloom release for Jazzy/Humble/Lyrical — [#50](https://github.com/atinfinity/fastdds_transport_viz/issues/50); a release repository in ros2-gbp is requested — [#594](https://github.com/atinfinity/fastdds_transport_viz/issues/594), then the first bloom release — [#595](https://github.com/atinfinity/fastdds_transport_viz/issues/595)

`priority/3-low`:

- DDS Security (SROS2) — [#49](https://github.com/atinfinity/fastdds_transport_viz/issues/49): a test between two physical hosts — [#651](https://github.com/atinfinity/fastdds_transport_viz/issues/651)
- Report the crashes of secured nodes upstream: `FASTDDS_STATISTICS` without permission on Fast DDS 2.14 — [#657](https://github.com/atinfinity/fastdds_transport_viz/issues/657); on Humble, the exit with `rmw_fastrtps_dynamic_cpp` — [#658](https://github.com/atinfinity/fastdds_transport_viz/issues/658) and a denied subscription — [#659](https://github.com/atinfinity/fastdds_transport_viz/issues/659)

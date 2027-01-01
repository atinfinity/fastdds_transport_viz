# Tests and continuous integration

How the tests run and what the CI checks; part of the [development guide](development.md).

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
- `test_host_identity`: gtest over `resolve_hosts()`
  ([#648](https://github.com/atinfinity/fastdds_transport_viz/issues/648)): the host of participants
  whose GUID prefix DDS Security made (two enclaves on one host, one enclave on two, Humble's
  SHM-only locators, addresses in common), and that other participants keep theirs.
  `test_observers` holds the host id in the SHM locator to the one of the prefix, without security.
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
  server in `participants` with the nodes attributed to it, #86), `test_security.py` (secured
  nodes on one host: `SHM` with an enclave for the tool, the messages without credentials
  (`--watch` too), with another CA and with a missing enclave (Enforce, Permissive); it creates its
  keystores itself, #649),
  `test_security_stats.py` (`--stats` there: measured `SHM` and latency once the permissions of the
  nodes and the tool allow the statistics topics, and the message when the tool's do not, #650), `test_easy_mode.py`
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
- `rqt_fastdds_transport_viz/test` (pytest): `test_model.py` (rows and details of documents, every file of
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
  `docker compose run --rm gui colcon test --packages-select rqt_fastdds_transport_viz`.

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
repository. First, on a plain `ubuntu:<codename>` with the network on (no ROS package: the ROS 2
apt repository and `python3-rosdep` are added), `rosdep install --from-paths src --ignore-src -y`
must resolve every dependency (a key that does not resolve fails, there is no `-r`). It is not
`ros:<distro>` ([#611](https://github.com/atinfinity/fastdds_transport_viz/issues/611)): that image
is `ros-base` and sets `ROS_DISTRO`, so a missing `ros2run` or `ros_environment` went unnoticed
until the build farm ran the tests
([#609](https://github.com/atinfinity/fastdds_transport_viz/issues/609)). Here only what rosdep
installs is there, and the container has no `ROS_DISTRO`: only the sourced `setup.bash` sets it,
through `ros_environment`, as on the farm. Then, with `--network none`, `colcon list` from the repository root must give exactly the three
packages, and `colcon build`, `colcon test` and `colcon test-result --verbose` must report no
failure; `ament_xmllint` is the one test left out, because it fetches `package_format3.xsd` over
http (the build farm has a network for its tests). Last, still offline, each package is built alone
from a `git archive` of its own directory, in dependency order (`fastdds_transport_viz`,
`fastdds_transport_viz_cli`, `rqt_fastdds_transport_viz`) with `-DBUILD_TESTING=OFF`, and the install of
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

## Quality declaration

The three packages declare REP 2004 Quality Level 3 (Linux only, so with an exception for
Windows 10): [`fastdds_transport_viz`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz/QUALITY_DECLARATION.md),
[`fastdds_transport_viz_cli`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz_cli/QUALITY_DECLARATION.md),
[`rqt_fastdds_transport_viz`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/rqt_fastdds_transport_viz/QUALITY_DECLARATION.md), and the
[security policy](https://github.com/atinfinity/fastdds_transport_viz/blob/main/SECURITY.md)
([#87](https://github.com/atinfinity/fastdds_transport_viz/issues/87),
[#315](https://github.com/atinfinity/fastdds_transport_viz/issues/315)). They state facts about
this repository, so keep them true: update them in the same pull request when a change
touches what they declare - the public API or its versioning, a runtime dependency in
`package.xml`, the supported distributions or platforms (the CI matrix), the required checks
or the security policy.


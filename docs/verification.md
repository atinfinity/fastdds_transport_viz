# Scale verification and benchmarks

The scale harness, the overhead measurement and the transport benchmark; part of the [development guide](development.md).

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


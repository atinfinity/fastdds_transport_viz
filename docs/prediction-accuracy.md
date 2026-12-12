# Prediction accuracy

How often the transport the tool predicts from discovery is the transport that carried the
data ([#500](https://github.com/atinfinity/fastdds_transport_viz/issues/500)). The tool runs
once with `--stats`; the prediction is rebuilt from that one document and compared with the
measurement in it (`measured.transports`, see [Measured transports](statistics.md)). On the 11 of
the 12 configurations that ran (`easy_mode_tcp` was skipped), on Jazzy, **all 159 participant pairs that could be checked agree: 159 of
159**. The sections after the table say what that number covers and what it does not.

## Result

2026-12-10, ROS 2 Jazzy, Fast DDS 2.14.x, one x86_64 host (the containers of the
configurations share it). Configurations are the documents of `docs/data/accuracy/`; the
numbers are the output of `scripts/accuracy_report.py --baseline`.

| Configuration | Participant pairs: match / mismatch / unverifiable | Pairs: match / mismatch / unverifiable |
|---|---|---|
| `stats_multi_container` (UDPv4, bridged containers) | 2 / 0 / 2 | 3 / 0 / 2 |
| `stats_loss_multi_container_listener`, `_talker` (UDPv4, `tc netem` loss) | 1 / 0 / 1 each | 2 / 0 / 1 each |
| `rate_stats_10`, `_100`, `_1000` (SHM, intra-process, data-sharing) | 20 / 0 / 5 each | 22 / 0 / 6 each |
| `hostnet_shm` (SHM, host network) | 2 / 0 / 2 | 3 / 0 / 2 |
| `hostnet_split_stats` (SHM, an IPC namespace each) | 0 / 0 / 2 | 0 / 0 / 2 |
| `large_data_tcp` (`LARGE_DATA`, TCPv4) | 2 / 0 / 2 | 3 / 0 / 2 |
| `whitelist` (interface whitelists, UDPv4) | 1 / 0 / 1 | 2 / 0 / 1 |
| `udpv6_multi_container` (UDPv6) | 2 / 0 / 2 | 3 / 0 / 2 |
| `scale_split` (10 processes x 100 topics over two containers) | 70 / 0 / 30 | 378 / 0 / 122 |
| `nav2_tb3` (Nav2 + TurtleBot3, Gazebo headless, one container) | 6 / 0 / 6 | 83 / 0 / 1112 |
| `moveit_panda` (MoveIt 2 Panda demo, one container) | 12 / 0 / 4 | 104 / 0 / 49 |
| **Total** | **159 / 0 / 68** | **649 / 0 / 1314** |

- **Match rate: 159 / 159 = 100 % by participant pair, 649 / 649 = 100 % by pair.** The
  denominator is the pairs that could be checked; unverifiable ones are not in it.
- **Ten configurations** have at least one verifiable participant pair. `hostnet_split_stats`
  has none: its cross-namespace pairs are `NONE` (left out by design, they never match) and the
  rest are intra-process. `easy_mode_tcp` was not run, Easy Mode needs Kilted or later.
- **No mismatches.** The list of mismatches is empty, so there is nothing to explain row by
  row. `measured-locator-mismatch` (the right kind of transport on another locator than the one
  predicted, counted as a match with its own column) did not occur either.
- **The reconstruction holds.** With `--baseline`, the prediction rebuilt from the `--stats`
  document equals the transport of a run without `--stats` for all 1547 keys (topic, writer node,
  reader node) of all the documents: no differences.
- The matches are not only `SHM`. The 649 pairs were predicted `SHM` 371 times, `UDPv4` 269,
  `UDPv6` 3, `TCPv4` 3 and `DATA_SHARING` 3.

## How it is counted

`scripts/accuracy_report.py` reads `--json --stats` documents and classifies every pair whose
predicted transport is not `NONE`:

- **match:** the predicted transport is among `measured.transports`, or the pair has
  `datasharing-confirmed-*`. The prediction is the pair's `transport`, except that a pair with
  the warning `datasharing-not-used` was predicted `DATA_SHARING`: the judgement of the
  measurement overwrites `transport` in that one case, and the report undoes it.
- **mismatch:** `measured-transport-mismatch`, `datasharing-not-used`, or measured transports
  that do not hold the prediction.
- **unverifiable:** there is nothing to compare, see [below](#what-unverifiable-means).
Pairs predicted `NONE` are left out, so a wrong `NONE` prediction (for example `shm-ipc-namespace-split-but-delivered`, where data was delivered although the pair was predicted missing) is not measured by this report.

The headline unit is the **participant pair**: the statistics are kept per participant (see
[Granularity](statistics.md#granularity)), so the pairs between one writer participant and one
reader participant (`rosout`, `parameter_events`, ...) are one observation, not many. A
participant pair is a mismatch if any of its pairs is one, else a match if any is, else
unverifiable. The rate by pairs is printed beside it; it is the larger number only because
`/rosout` and the like are counted again and again.

## What unverifiable means

An unverifiable pair is one the measurement cannot judge. It is not a hidden failure and not a
success; it is outside the rate. 1314 pairs (68 participant pairs) are unverifiable:

| Reason | Pairs | Why nothing can be compared |
|---|---|---|
| `intra-process` | 1107 | Writer and reader are in one process and never put a sample on a transport; no packet counter can move ([Intra-process pairs](statistics.md#intra-process-pairs)). Mostly `nav2_tb3` (1017): its 21 composed nodes share one participant. |
| `stats-writer-instance-limit-suspected` | 151 (`scale_split` 112, `nav2_tb3` 39) | Fast DDS 2.14 keeps 10 instances per statistics writer; a node that talks to more locators stops reporting the extra ones, so absent traffic proves nothing ([the 10-instance limit](pitfalls.md#unmeasured-pairs-the-10-instance-limit)). |
| `no-traffic-observed` | 56 (`nav2_tb3`) | No packet and no delivery were seen in the observation window. We have not analysed these topic by topic. |

A participant pair is unverifiable when none of its pairs is verifiable.

## What the number does not say

100 % is a result, not a proof. Read it with these limits.

- **Participant granularity.** A measurement belongs to a participant pair, not to a topic. If
  two topics between the same two participants used different transports, one counter would
  cover both; a disagreeing prediction could hide behind the other. The
  headline unit is chosen so that the rate is not inflated by repeated pairs, but it also
  means 159 observations, not 649.
- **Unverifiable is not verified.** 1314 pairs, two thirds of all of them and nearly all of Nav2,
  were not checked. The rate speaks for the others only.
- **One host.** Everything ran on one x86_64 machine, with Docker bridge networks standing in
  for a second host. Two physical hosts are not part of this run; the earlier
  [Wi-Fi verifications](verification-log.md#verification-results) check the prediction there, one at
  a time.
- **Jazzy only.** Fast DDS 2.14.x. Kilted, Lyrical and Rolling (Fast DDS 3.x), Humble (no
  statistics module) and Easy Mode were not part of it.
- **Configurations chosen by us.** They are the transports and situations the tool was built to
  predict, plus Nav2, MoveIt 2 and a 1000-topic load. They are not a random sample of ROS 2
  systems, and no setup we did not think of is in them.
- **Prediction and measurement come from one tool.** The measurement is what the Fast DDS
  statistics module reports; if that is wrong, so is the comparison.

## Reproduce

On a Docker host, not in CI (it builds the workspace unless `--no-build`):

```
scripts/accuracy_collect.sh -o docs/data/accuracy          # all configurations; -l lists them
python3 scripts/accuracy_report.py --baseline docs/data/accuracy/*.viz.json.gz
```

`accuracy_collect.sh` runs each configuration once with `--stats` and once without, and writes
`<name>.viz.json.gz` and `<name>.nostats.viz.json.gz`; it uses the compose project `ftv-v2`
and leaves other projects alone. `accuracy_report.py` needs no ROS: it prints the tables above
as Markdown, `--csv FILE` also writes them as CSV, `--baseline` compares with the run without
`--stats` next to each document. Exit status: 0, 1 if a document cannot be read or a baseline
differs, 2 for a usage error. The logic is covered by `python3 scripts/test_accuracy_report.py`,
which runs in CI; the data is not re-collected there.

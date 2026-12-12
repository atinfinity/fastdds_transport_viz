Real `transport_viz --json --stats` captures used as the viewer's initial document and as
schema test fixtures (`sample_all.json` was taken with `--all`). Both were re-captured on
Jazzy for [#224](https://github.com/atinfinity/fastdds_transport_viz/issues/224) from the
rig `scripts/render_examples.sh` uses: a `demo_nodes_cpp` talker, a listener, a UDPv4-only
listener and the data-sharing `bounded_pub` / `bounded_sub` in one container with
`FASTDDS_STATISTICS`. They carry the delivered rate the `HZ` column shows
(`measured.delivered_per_s`, [#143](https://github.com/atinfinity/fastdds_transport_viz/issues/143)),
the per-participant SHM ports in `participants`
([#125](https://github.com/atinfinity/fastdds_transport_viz/issues/125)) and the settle
fields of the one-shot rule (`stats.settled`, `settled_at_s`, `measurable_pairs`,
`pairs_delivered*`); their `throughput_bytes_per_s` are null and their `stats.throughput` is
empty because the `RATE` column was removed ([#137](https://github.com/atinfinity/fastdds_transport_viz/issues/137)),
and since #113 the binary fills `participants_with_stats` itself. Two fields were added after
the capture ([#256](https://github.com/atinfinity/fastdds_transport_viz/issues/256)), in both
and in `shm_split.json`: `reason_code_severities` and each pair's `problem_codes`. Their
values are the binary's own: `transport_viz diff --all --json X.json X.json` prints them for
the codes in `X.json`, and a script inserted them into `X.json` and changed nothing else.
`decision_rules` ([#257](https://github.com/atinfinity/fastdds_transport_viz/issues/257)) was
inserted into the same three by a script; it is `web/test/fixtures/decision_rules.json`,
which a test holds to what the binary writes, and a test of the binary checks that the codes of
every pair of the three have a path in it. Its `measured` table
([#309](https://github.com/atinfinity/fastdds_transport_viz/issues/309)) was re-inserted the same
way, and a test checks that every pair of the two with statistics has a measured path that ends
as its verdict does.
Nothing else in them is edited.

`shm_split.json` is `scripts/integration_test.sh hostnet_split_shm` on Jazzy (no `--stats`),
re-taken for [#125](https://github.com/atinfinity/fastdds_transport_viz/issues/125): a
talker and a listener on the host network, each in an IPC namespace of its own, and the
tool in a third. `/chatter` is `NONE` with `shm-ipc-namespace-split` on
`shm-port-collision` (both nodes and the tool announce 7000), and the `participants` section
shows each node's other port `absent` from the tool's namespace. Open
`index.html?src=sample/shm_split.json` to see it in the viewer.

`easy_mode.json` is `scripts/integration_test.sh easy_mode_tcp` on Lyrical (no `--stats`),
taken for [#86](https://github.com/atinfinity/fastdds_transport_viz/issues/86): a talker
and a listener in two bridged containers under `ROS2_EASY_MODE`, the tool a third client
of the same network. Each host runs a `DiscoveryServerAuto` participant (a `SERVER` with
no endpoints), every node is a `SUPER_CLIENT` attributed to the server of its host, and
`discovery.easy_mode` / `observer_protocol` record how the tool itself joined. Open
`index.html?src=sample/easy_mode.json` to see the server pills and the dotted
client edges in the viewer.

`services.json` is `transport_viz --all --json` on Jazzy (no `--stats`), taken for
[#84](https://github.com/atinfinity/fastdds_transport_viz/issues/84) in one container: a
`demo_nodes_cpp` talker and listener, `add_two_ints_server` with a persistent rclpy client,
and an `example_interfaces/action/Fibonacci` action server and client. Of its 97 DDS topics
86 are service members and 8 are the action's, so it is the document the `kind` / `group` /
`direction` keys were added for: `/add_two_ints` is one group of two members and
`/fibonacci` one group of eight, three to the server and five back, while the 42 parameter
services nobody calls carry `no-matching-reader` / `no-matching-writer`. `ros2 service call`
is not enough to capture one -- a client that exits takes its endpoints with it, so the rig
keeps calling in a loop. Open `index.html?src=sample/services.json` to see the `SERVICE` and
`ACTION` rows in the viewer.

`junction.json` is hand-made for [#504](https://github.com/atinfinity/fastdds_transport_viz/issues/504):
the one UDPv4 `/chatter` pair of `sample.json` cloned (a script swapped the node names, GUIDs and
host) into 2 writers (`/talker_1`, `/talker_2`) x 3 readers (`/listener_1` .. `/listener_3`) on one
host, 6 pairs, all measured, with `rtps-packets-lost` on the first (its 2 lost and 2 resent packets, and the topic's
totals, are set by hand: the document has no `traffic` or `statistics` to derive them from). A topic of that shape is the smallest one
the viewer draws through a junction (5 spokes instead of 6 arrows); `statistics`, `decision_rules` and
`reason_code_severities` are left out, so it is an older document for the **Problems** tab like
`services.json`. Open `index.html?src=sample/junction.json` to see it.
`recording.jsonl` is `scripts/integration_test.sh record_flip` on Jazzy, taken for
[#82](https://github.com/atinfinity/fastdds_transport_viz/issues/82): the file
`transport_viz_web --record --stats --interval 1 --topic '^/chatter$'` wrote while a
talker was restarted with a UDPv4-only profile after 10 s and back to the default 10 s
later. Its 25 frames show `/chatter` go SHM -> UDPv4 -> SHM; frames 5 and 15, taken while
the talker was down, have no `/chatter` pair, so frames 5, 6, 15 and 16 carry changes. It
is the recording `web/test/replay.test.js` and the replay browser tests use. Open
`index.html?src=sample/recording.jsonl` to replay it in the viewer.

`diff_before.json` / `diff_after.json` are a hand-made pair for `transport_viz diff` (a
profile change with every node restarted in between, one raw DDS pair untouched) and
`diff.json` is what the binary prints for `transport_viz diff --all --json` on them;
`test_cli_args.py` and `web/test/model.test.js` both assert that they reproduce it. Open
`index.html?src=sample/diff.json` or `?src=sample/diff_before.json&diff=sample/diff_after.json`
to see the comparison in the viewer.

`services.json`, `easy_mode.json`, `recording.jsonl` and the `diff_before.json` /
`diff_after.json` pair have no `reason_code_severities` and no `problem_codes`: the tests of
the **Problems** tab use them as older documents.

`web/test/fixtures/doctor/X.json` is what `transport_viz doctor --all --json` prints for
`X.json`. `test_cli_args.py` asserts that the binary reproduces it, and `web/test/model.test.js`
that the **Problems** tab counts the same. After a change to the codes, the severities or a
sample, regenerate them:

```
for f in web/sample/*.json; do
  transport_viz doctor --all --json "$f" > "web/test/fixtures/doctor/$(basename "$f")"
done
```

`sample.js` is generated from `sample.json` so that the viewer can show it when opened
from `file://`. Regenerate after replacing `sample.json`:

```
python3 -c "import json; d=json.load(open('sample.json')); open('sample.js','w').write('// Generated from sample.json so that the viewer can show it when opened from file://\nwindow.TRANSPORT_VIZ_SAMPLE = ' + json.dumps(d, indent=1) + ';\n')"
```

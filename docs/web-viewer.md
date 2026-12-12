# Web viewer

`web/index.html` renders a `transport_viz --json` document as a graph: hosts are columns,
ROS nodes are boxes, nested in their process and IPC namespace where the document proves
them, and every writer → reader pair is an arrow colored by transport.
It is a static page (plain HTML/JS plus a vendored copy of d3) — no build step, no
server, and it works offline from `file://`. (`model.js` holds the document model and
formatting, `verdicts.js` the sentences of the simple view, `scene.js` the layout and edge geometry, `replay.js` the reading of recordings
and their timeline, `app.js` the rendering.)

![graph view](images/web-viewer-graph.jpg)

## Open it

```
transport_viz --json --stats > snapshot.json
open web/index.html            # macOS; or double-click the file
```

Then load the document in one of three ways:

- **Open…** button (file picker)
- drag & drop the file anywhere on the page
- `index.html?src=<URL>` fetches the document (only when the page is served over HTTP,
  e.g. `python3 -m http.server` in `web/`; browsers block `fetch` from `file://`)

The same three ways open a recording, a JSON Lines file of several documents (`.jsonl`,
see [Recording and replaying](#recording-and-replaying)).

Opened with no `?src=`, `?sample=` or `?live=`, the page is empty: a short note with **Open…**,
**Load sample** and the hint to drop a file. A `?src=` that cannot be loaded says why in a box
above the graph: the HTTP status, "not valid JSON", or, only from `file://`, that browsers block
`fetch` there.

The sample is `web/sample/sample.json`, a real capture of talker/listener nodes
plus the bounded verification nodes with statistics enabled. `index.html?sample=1` or
**Load sample** (in the empty state, or in the **⋯** menu after another document) shows it, with
a **SAMPLE** chip first in the header that the next document removes.

When a document is opened and its graph is wider or taller than the graph area, the graph is
zoomed out once so that all of it is in view (never larger than 100 %); a graph that fits is
shown as it is. After that the view is yours: the wheel zooms, a drag pans, and filters,
live updates and showing or hiding arrows do not move it. Zoomed out below 60 %, the arrow labels,
transport pills and junction names are hidden; the selected or hovered arrow or junction keeps its labels.
## Simple and detailed

The page has two views, as the [table of the CLI](cli.md#simple-and-detailed) does. They show the same
pairs; the simple one, the default, says less about each of them
([#299](https://github.com/atinfinity/fastdds_transport_viz/issues/299)).

| | Simple | Detailed |
|---|---|---|
| Details pane | the verdict of each pair in words, its problems with their fixes, the latency and the loss; the measured grid and the reasons, always shown; the endpoints' details and the decision path only in Detailed (the **Show everything** button switches to it) | everything, with the reason codes |
| Arrow | a tooltip with the verdict, the first problem of a single pair included | no tooltip |
| **Table** tab | topic, publishers, subscriptions, transport, latency and loss when measured, verdict | all columns |
| Toolbar | the topic filter and "hide ROS internal topics"; the other filters and controls and the legend of the boxes under **More**, except those that are not at their default | all filters and controls |
| Header | the lines about the shared memory, the host and the discovery (the **SHM / Fast DDS** chip) when they have a warning | all lines |

The **Simple** / **Detailed** switch in the header selects one. The browser remembers the choice, the
address carries it: `?view=simple` or `?view=detailed` wins over what was remembered.
The sections below describe the detailed view, and so do the other pages of this documentation:
most of what they say about the card of a pair or an endpoint (the host and GUID of an endpoint, the decision path) is only in the detailed one.

## The page

- **Header.** The tabs, the document's name, and two chips: **SHM / Fast DDS** opens the lines about the
  shared memory (`/dev/shm`), the host and the discovery (Fast DDS); it turns amber when one has a warning.
  **Simple** / **Detailed** is a segmented switch; **Open…** and **Compare…** take a file; the **⋯** menu holds
  **Load sample** and **Save recording**.
- **Transport chips.** The toolbar has one chip per transport, with the number of pairs on it; the chips are the
  legend of the colors and the filter at once: a click hides or shows the transport (a hidden chip is dimmed).
- **Legend.** An overlay at the bottom left of the graph names the boxes and the line widths the document has.
- **Arrow label.** The topic in quiet text, then the transport in a pill of its color; `?` follows the transport when the
  confidence is `likely`.
- **Selection.** Selecting an arrow or a pair row (or a ghost) dims the rest of the graph; the selected one and its two
  nodes stay at full strength. Selecting a topic's junction point selects all pairs of the topic (their table rows too) and
  dims everything except its spokes and endpoints. Selecting a node does not dim anything.
- **Details pane.** On the right, under a title (the pair, the node or the problem) and a **×** button that closes
  it. For a pair it shows a **verdict card**: the badge and the verdict, then one sentence on why the pair
  got it, in place of a description line; **How to fix**, the remedies of its warnings; the **Measured** grid,
  six cells, a dash for what was not measured; **Why**, one folded row for each reason or warning, with the
  one-line title and the code, opening to the description and a `tip` (the remedy of a code that no warning
  already named); and **Endpoints**, the writer and the reader. Drag the bar on its left edge to resize it
  (320 px up to 60 % of the window, the arrow keys too; the browser remembers the width).
- **Dark mode.** The page follows the `prefers-color-scheme` of the browser, with no switch of its own.

## Reading the graph

| Element | Meaning |
|---|---|
| Column | a host (`local`, `host:<id>`, or the host name from statistics) |
| Box | a ROS node; a red `+N unmatched` marks topics without a peer |
| Thin frame around nodes | a process with several nodes ([#254](https://github.com/atinfinity/fastdds_transport_viz/issues/254), [#442](https://github.com/atinfinity/fastdds_transport_viz/issues/442)), from their GUID prefix; its label, `pid <n>` when statistics are available, else `process <bytes>` of the prefix, is once above the frame and the nodes inside have no pid line. A process with one node has no frame: its pid or `process <bytes>` is on the second line of the node. A node on several processes is in none and has `<n> processes` below its name. The legend shows "process" only when the graph has such a frame |
| Matrix `pid 72 · 43 node pairs (4 warnings)` `matrix \| lines` | the frame of every process with 2 or more nodes has a `matrix \| lines` switch ([#516](https://github.com/atinfinity/fastdds_transport_viz/issues/516)). A process with more than 8 nodes and more than 30 arrows between its own nodes is drawn as a matrix by default ([#510](https://github.com/atinfinity/fastdds_transport_viz/issues/510)); any other process starts as lines and `matrix` turns it into one (its label then reads `<label> · N node pairs` and the matrix is widened so that the label fits; in `lines` mode a long process label is cut with `…`, the whole text on hover, the full text on hover). In a matrix the node names are the rows (writers) and columns (readers), a cell is a writer → reader node pair with the number of its topics in it, in the color of its transport (grey when the pairs use several), a red outline when a pair has a warning, and a `+` / `-` / `~` mark in a diff. Hover a cell for the two node names and the topics. Click a cell to list its pairs in the right panel, or a row or column name to select the node (its row and column are highlighted and its arrows to the outside are drawn one by one). Rows are ordered by how many nodes of the process a node talks to, then by name. Click `lines` in the frame label to draw the arrows instead (see below), `matrix` to come back; the choice is kept per process while the page is open. `?inside=lines` opens the dense processes as lines; the other processes always open as lines. The arrows to and from the other processes are the same bundles in both modes |
| Frame label `pid 72 · 211 arrows inside hidden (20 warnings) · show` (`lines`) | in `lines` mode, a process with more than 8 nodes and more than 30 arrows between its own nodes draws none of those arrows, so the arrows to the other processes stay readable ([#499](https://github.com/atinfinity/fastdds_transport_viz/issues/499)); the label counts them and the warnings among them (`1 warning`; no warnings, no brackets). Click it to draw them (`211 arrows inside (20 warnings) · hide`), click again to hide them. Selecting a node of the process draws its arrows and dims the rest, and so does selecting a row of the Table The arrows between a node outside and the folded process are bundled into one arrow per node, direction and transport, ending at the frame and labelled with the topic (or how many) and how many nodes it reaches (`/clock → 20 nodes · SHM`); click it for its pairs, select a node of the process to draw that node's arrows one by one. The arrows of that node inside the process are lines only (no label; their details are in the right panel), unless you select them on their own. With the inside shown (`?inside=show`) every arrow is drawn one by one and may overlap. |
| `/bt_navigator_navi…poses_rclcpp_node` | a node name longer than the box is cut in the middle, the start and the end kept; hover the box for the full name. The box keeps its width |
| Box `the tool's IPC namespace` | nodes the tool proved to share its IPC namespace, see [below](#ipc-namespaces-and-processes) |
| Arrow | writer → reader pairs between two nodes with the same transport and confidence, bundled; the label, a pill in the color of the transport, is `<topic> · <TRANSPORT>` for a single pair (`?` after the transport when the confidence is `likely`) and `<N> topics · <TRANSPORT>` for a bundle of N pairs; a topic that takes fewer lines through a [junction](images/web-viewer-junction.jpg) has none |
| Junction | a small dot with the topic name once ([example](images/web-viewer-junction.jpg)). A topic with three or more node boxes (writers and readers together) is drawn through one when that takes fewer lines than one arrow per pair, for example 2 publishers × 3 subscribers: 5 spokes instead of 6 arrows (`web/sample/junction.json`). More precisely, when the topic has fewer spokes (one per node, role and transport) than arrows; a topic with one publisher or one subscriber, a 2 × 2 topic and a topic whose transports split its spokes keep one arrow per pair. A spoke runs between a node and the dot and carries the transport pill; an arrowhead only on the side toward the readers. A click on the dot selects all pairs of the topic (the details pane lists them); a warning on any pair puts the red halo on the dot and on its spokes. Not used inside a collapsed dense process frame or in the matrix |
| Pill | a Discovery Server (`SERVER` / `BACKUP` participant; the announced name, `Discovery Server` when it has none, its first locator below), in its host's column ([#86](https://github.com/atinfinity/fastdds_transport_viz/issues/86)) |
| `CLIENT` tag | a node whose participant announced itself `CLIENT` / `SUPER_CLIENT`; a dotted grey line without a label leads to its server when the document could tell which one (see [how-it-works.md](how-it-works.md#run-it-where-the-nodes-run)); it is outside the transport legend and never bundled |
| Color | UDPv4 blue · UDPv6 cyan · TCP purple · SHM green · DATA_SHARING orange · NONE grey (the transport chips of the toolbar and the legend at the bottom left of the graph) |
| Dashed | confidence `likely` |
| Amber halo | at least one warning, e.g. `measured-transport-mismatch`; the pair's `!` badge is an amber triangle, the matrix cell frame and the junction halo are amber too |
| Red halo | at least one pair with an error (no communication); its `!` badge is the red square, the cell frame and the junction halo are red. The legend names both: "warning" (amber) and "error" (red) |
| `✕ IPC split` | the arrow has pairs that would use SHM or data-sharing but are in different IPC namespaces (`shm-ipc-namespace-split`); pairs that cross the box of the tool's namespace are also counted on it, and a click on the count selects the problem |

![a dense process as a matrix](images/dense-matrix.jpg)

![a cell selected in the matrix](images/dense-matrix-node.jpg)

`?inside=` sets how a dense process (more than 8 nodes, more than 30 arrows between them) is drawn when the page opens; the other processes open as lines whatever its value:

| Value | Effect |
|---|---|
| `matrix` (default) | a matrix |
| `lines` | the arrows inside are hidden, as in [#499](https://github.com/atinfinity/fastdds_transport_viz/issues/499) |
| `show` | `lines` with the inside arrows drawn (`index.html?src=nav2.json&inside=show`) |

The `pid 72 · 43 node pairs` example and the pictures are the dense test fixture (`web/test/dense_fixture.js`), not Nav2. The `pid 72 · 211 arrows` example of the `lines` row is the Nav2 capture with the filters of before #509, which showed `/bond`; most of those arrows are `/bond`. With the current default filter that process has 30 arrows inside and is drawn as usual.

Click an arrow to list its pairs in the details pane: transport, confidence, measured
traffic, reason codes with their descriptions and remedies (taken from
`reason_code_descriptions` / `reason_code_remedies` in the document), locators, QoS (reliability, durability, data-sharing, and the deadline,
liveliness, ownership and partitions when set), a `data-sharing` row with the size of the
writer's history and whether the endpoint's data-sharing segment is in the tool's `/dev/shm`
([#163](https://github.com/atinfinity/fastdds_transport_viz/issues/163)) and, when the document carries a `participants` section, an `shm` row per
endpoint: its participant's SHM visibility from the tool's IPC namespace and the announced
SHM ports with their lock state ([#125](https://github.com/atinfinity/fastdds_transport_viz/issues/125)), and a `type hash` row with the first eight
characters of the endpoint's ROS 2 type hash when it announces one - hover it for the full
value ([#85](https://github.com/atinfinity/fastdds_transport_viz/issues/85)). An `unbounded` row names the members that
[keep the type from using data-sharing](data-sharing.md#which-types-can-use-it), when the tool knows them
([#251](https://github.com/atinfinity/fastdds_transport_viz/issues/251)).
Click a node for its process, IPC namespace, publishers, subscriptions and unmatched topics,
and the discovery protocol it announced, its participant prefix, metatraffic locators, number
of endpoints and, when measured, the metatraffic it sent (see
[Discovery load](how-it-works.md#discovery-load); a document of an earlier version has these only for
clients, without the last two), for a client also its server; a server's card lists the clients attributed to it.

The first header line names the domain, the observation time and the counts, and ends with
the statistics summary: how many samples the document holds and, when the tool lost some of
them, `N lost`. When the loss also cost a measurement, a `!stats-samples-lost` marker follows
whose tooltip carries the description and the remedy: a pair can then read `(unmeasured, delivered)`
although it carries traffic. The marker follows the document's `stats.warnings`, so `N lost` without it
is a loss that did no harm
([statistics.md](statistics.md#large-systems)).

The second header line summarizes the shared memory of the environment `transport_viz`
ran in (the document's `shm` object, see [how-it-works.md](how-it-works.md#shared-memory-of-the-environment)):
capacity of `/dev/shm`, what Fast DDS keeps there, stale files and the `shm-*` warnings.
The third one is the document's `host` object, the
[kernel counters](how-it-works.md#kernel-counters-of-the-host) of the machine that made it,
with the nodes that lost datagrams; a document without it has no such line.
The last line is how the tool itself took part when that was not plain discovery (`observed as
SUPER_CLIENT of UDPv4 …`, or the Easy Mode address), and the
[discovery load](how-it-works.md#discovery-load), when the document has it, followed by its
warnings: `!discovery-participants-high` when there are 40 or more `SIMPLE` participants,
`!discovery-multicast-over-wifi` when `SIMPLE` participants of the host of the document use
multicast discovery on a wireless interface (an information), and
`!discovery-traffic-dominant` when the
measured metatraffic is more than everything else the nodes sent and 10 kB/s or more (an
information). The description and the fix are the tooltip of each, and the **Problems** tab
has them among the codes of the environment, the first as a warning and the other two as
information.

The **Table** tab has the CLI's `--verbose` shape: a header row per topic with the pair rows
beneath it. The header carries the document's topic aggregates (`topics[]`): the writer and
reader counts, the transports its pairs use, the latency of the slowest pair, the loss
(RTPS_LOST counted once per topic, resends summed) and the unmatched reasons; it never
sums the pair rows, so a filter that hides pairs leaves the header's numbers alone, and
the `Hz` cell stays empty because the rate exists only per pair. Click a header to fold or
unfold its pairs; the toolbar button, shown on the Table tab only, reads **Collapse all**
while any visible topic is unfolded and **Expand all** once all are folded. Clicking a column
header sorts topics by their aggregate and pairs within a topic by their own value
(numbers numerically, missing values last). With statistics the pair rows include the
packets and bytes carried during the observation, the latency, the delivered samples per
second (`Hz`, hover for the window) and the loss. A long cell is cut with an ellipsis (…)
and the hover shows it in full; in a narrow window the table scrolls sideways.

A service or an action taken with `--all` gets one header for the whole group, badged
`SERVICE` or `ACTION` and named after the service or action rather than its `rq/` / `rr/`
topics, with every member pair beneath it
([#84](https://github.com/atinfinity/fastdds_transport_viz/issues/84)). Its writer and
reader cells count the member pairs each way -- `1`/`1` for a complete service, `3`/`5` for
a complete action -- and its type is the members' with the tail taken off: `_Request` /
`_Response` for a service, which leaves the service type, and `_SendGoal_Request`,
`_GetResult_Response`, `_FeedbackMessage` and the like for an action, which leaves the
action type (`example_interfaces/action/Fibonacci`). `sample/services.json` is a capture to try it on
(`index.html?src=sample/services.json`). The graph is unchanged: an edge is an arrow and an
arrow has a direction, so each member keeps its own.

![table view](images/web-viewer-table.jpg)

The filters
(topic regex, node regex, transport checkboxes, "hide ROS internal topics" for
`/parameter_events`, `/rosout`, `/bond` (the lifecycle heartbeat, a full mesh between managed nodes) and the native-buffer companion topics whose every endpoint
is folded into the parent topic, `buffer_parent_guid`) apply to the graph, the table and the edge panel (the
node panel always lists every topic of the node). The node
filter has the semantics of `--node`: pairs whose writer or reader belongs to a matching
node stay, the graph keeps the matching nodes (highlighted, even without visible pairs)
and the partner nodes of the remaining pairs, and hides the rest. An invalid regex is
shown with a red border and filters nothing. Typing in a regex field applies it after a
100 ms pause, or at once on Enter or when the field loses focus.

### IPC namespaces and processes

Nodes of the same IPC namespace can use SHM, nodes of different ones cannot. The viewer draws
only what the document proves
([#254](https://github.com/atinfinity/fastdds_transport_viz/issues/254)):

- The box `the tool's IPC namespace` holds the nodes whose participant the tool saw listening
  in its own namespace (`shm_visibility` `visible`, or the tool's own participants).
- `other IPC namespaces` is a heading without a box: these nodes are not in the tool's
  namespace (`not-visible`), but the document does not say which ones are in one together.
- `IPC namespace not known` holds the rest (`unprobed`, e.g. without SHM locators). On another
  host nothing is probed. A column where nothing is known has no headings.
- The processes come from the GUID prefix, not from the pid, which two containers can share.
  Another vendor's prefix does not tell the process, so its nodes have no process frame. What is
  known of one participant holds for its process, unless another one contradicts it.

A pair that also has a `shm-ipc-namespace-split-but-*` warning is not marked as split.

### Arrow width: bytes/s

**width: bytes/s** in the toolbar, or `&width=bytes` in the address, draws each arrow as wide as the
RTPS bytes/s measured on it ([#255](https://github.com/atinfinity/fastdds_transport_viz/issues/255)). It is off by default, and
disabled for a document without [statistics](statistics.md). The scale is logarithmic and the
same for every document: 1.5 px up to 1 kB/s, 3 px at 10 kB/s,
6 px at 1 MB/s, 9 px from 100 MB/s on; the legend shows three of them. The click on an
arrow shows the number in the details pane.

What the number is:

- The bytes that the writer's process (its participant) sent to the reader's locators, as in
  the `measured` column, divided by `observation_seconds`: a mean over the whole observation,
  `since the watch started` in live mode, where a burst fades slowly and never disappears. In
  a recording it is the number of the frame shown, in a comparison of the document shown.
- Of the arrow's own transport only. When the packets between two processes went over
  another transport, the arrow has no width of its own and the panel names the other one.
- Not the traffic of a topic. Fast DDS counts per participant and locator, so every arrow and
  every pair between the same two processes shares the counter, with the traffic of other
  topics and the protocol's own (heartbeats, acknowledgements) in it. A bundle counts each
  locator once, not once per pair; two arrows between nodes of the same two processes show
  the same traffic twice. The widths do not add up.
- A multicast locator is counted on the arrow of every reader in the group; the panel says so.
  A bundle (frame edge) is the same: inside one bundle the locator counts once, in another bundle
  it counts in full again. It is sent once on the wire, so the widths can add up to more than the
  wire traffic.
- A lower bound: what was sent before the first statistics sample arrived is not in it.

An arrow without a measurement keeps the plain width and is drawn faint; it is never shown as
0. That is a writer whose process publishes no statistics, DATA_SHARING (it sends no RTPS data)
and NONE, endpoints inside one process, removed pairs, invalid counters, and every link
without a packet counted: an idle link and one whose counters were lost
[look the same](statistics.md), and the `(idle)` of the `measured` column does not tell them
apart either. The panel says which. When only some pairs of a bundle were measured, the panel says how
many were not. A document from before `measured.locators` has one sum over all transports,
which is used only when the arrow's own transport is the only one in it. Such a sum does not
tell its locators apart, so a multicast locator that several readers share may be counted
more than once on one arrow, and the panel cannot say so.

While the mode is on, a selected arrow keeps its width and gets a blue outline, the arrowheads all have one
size, and the red, green and orange halos lie around the width.

## Problems

The **Problems** tab lists the reason and warning codes of the document grouped by code, as
`transport_viz doctor` does: severity, code and description, the number of pairs and topics
it occurs on, and the remedy. The pill on the tab counts the error and warning codes in
view as `E · W` (for example `2 · 3`; a zero side is left out): red when there is an error
code, yellow when there are only warnings. The same count shows as a problems summary in the
header; click it to open the Problems tab. It is hidden while the Problems tab is shown, in
the merged view and when there is nothing to count. The **error**, **warning** and **info**
checkboxes choose the rows; info (normal
states and limits of the observation) is off at first.

Click a row (or focus it and press Enter or Space; Up and Down move between the rows) to
select its pairs. They stay highlighted in the graph and in the table, and the details pane
shows the description, the remedy and the first 100 of them; a click on one opens its card.
A warning about the environment `transport_viz` ran in (`shm-stale-files`,
`stats-samples-lost`, ...) is badged `environment`; it has no pairs and selects nothing.

The severities and the codes that count for a pair come from the document
(`reason_code_severities` and each pair's `problem_codes`); the viewer has no table of its
own. Without a filter, and with the internal topics shown, the counts are those of
`transport_viz doctor --all` of the version that wrote the document, and the tests hold both
to the same reports. Otherwise they are the counts of the view, and the line above the table
says so:

- The topic, node and transport filters apply to the pairs. Only the topic and
  internal-topic filters apply to topics without pairs (`no-matching-*`), none to the
  environment.
- `doctor` without `--all` leaves out what is not a ROS topic. The viewer has no such filter.

A document written before these fields existed has no severities. The tab then shows no
number, lists the raw reasons and warnings under **Found as** `reason` or `warning`, and says
that the counts may differ from `doctor`, which leaves out a code that another one explains.

A code that appeared is marked `+`, and one that went away leaves a row marked `-`: in live
mode for three frames (the first frame of a restarted server is compared with nothing), and in a
comparison of two documents for as long as it lasts. A `diff --json` document opened without its
before, and a frame of a recording or of the live history that carries changes, show the number of
added (`+`) and changed (`~`) pairs on each row instead. The marks compare whole documents, whatever the filters.
They are not drawn while a recording or the live history is stepped through, nor when only
one of the two documents has severities; in the latter case the line above the table says so.

## Decision path

The card of a selected pair (a row of the table, or a pair of a selected problem) shows how the
[decision rules](how-it-works.md#decision-rules) came to its transport: the questions in the order
the tool asks them, the answer of this pair with the codes that say so, the other answers, and the
predicted transport at the end. **what the endpoints announce** opens what the document has on
both sides of the question. A question that the path does not come to is listed as *not asked on
this path*.

Some answers are told by the absence of a code and say so (*no code says otherwise*): a pair
without a type or QoS code has no mismatch that the tool could find, and one without
`shm-ipc-namespace-split` no split that it could see. When the codes of a pair do not tell an
answer, the path stops there with *cannot be told from this document* and no transport, and the
questions after it are *not reached or not known*.

The path is the prediction. With statistics (`--stats`), a second list, **Measured**, follows it on
a dashed rail (dotted where a question is not asked): the questions of the `measured` table of the
rules ([#309](https://github.com/atinfinity/fastdds_transport_viz/issues/309)) in the order the
statistics judge the pair, in the same form; there **what was announced and measured** opens what
the document has of both sides and what the statistics measured of the pair. It ends with what the
measurement did to the prediction: *confirmed: X*, *replaced by X* or *prediction kept: X*, where X
is the transport of the pair in the document; when the measurement does not replace the prediction
(it keeps or confirms it, or stops at a question it cannot tell) and the predicted path ends at
another transport, a line below says so. **Other codes** then lists the codes that neither path
accounts for. A document without statistics shows *Not measured* instead of the list. A document
with statistics from a version without the `measured` table shows what was measured and the codes
that the rules do not emit below the path; when a measurement changed the transport, the line says
what the document reports.

The questions come from the document (`decision_rules`,
[#257](https://github.com/atinfinity/fastdds_transport_viz/issues/257)); the viewer has no table
of its own. The tool writes them only beside the verdicts of the same rules, because an absent code
tells nothing about a version that did not have the code yet. A document of an earlier version, and
what `diff` makes of such documents, has none: the card then says so and lists the codes as the
other cards do.

## Comparing two documents

The viewer runs the comparison of `transport_viz diff` (see
[how-it-works.md](how-it-works.md#comparing-two-snapshots)) in the browser, in three ways:

- **Compare with…** loads a second document and compares the one on screen (before) with
  it (after); the after document is then shown. **Open…** keeps replacing the
  document, which also ends a comparison.
- `index.html?src=before.json&diff=after.json` fetches both (served over HTTP, like
  `?src=`); `&key=guid` selects the GUID key.
- A document that already carries a `changes` object, that is the output of
  `transport_viz diff --json`, `transport_viz whatif --json` (the pairs a setting would move) or a
  frame of `--watch --json`, is highlighted as it is.

The header names the before document (`vs 2026-09-13T09:00:00Z by node key`), the toolbar
shows the `changes:` summary of the CLI, a **changes only** switch that keeps the marked
pairs and their nodes, and, when the comparison was made here, the **key** (`node`, the
default, or `guid`, see [how-it-works.md](how-it-works.md#comparing-two-snapshots) for what
each survives). The comparison itself is `diffDocuments()` in `web/model.js`, a port of
the C++ function that is tested against the binary's output on the same fixture pair
(`web/sample/diff_before.json`, `diff_after.json`, `diff.json`), so both agree.

| Element | Meaning |
|---|---|
| `+` green | pair appeared (table row, edge halo and label) |
| `~` orange | transport, confidence, measured transport, selected locator, measured locators or warnings changed; the table shows `before → after` transports and the pair card lists what changed |
| `-` grey, dotted, italic | pair disappeared: a ghost row at the end of the table with the transport it had (when the before document is at hand), and a dotted ghost edge when both of its nodes still exist |

In live mode every mark and ghost stays for three frames after its change and then
clears, like the CLI's `--watch`. The rows and edges that the newest frame added or changed
light up briefly (a ghost does not), and the Problems pill blinks once when the number of
errors and warnings grows. Nothing loops or moves the layout, and with the operating system's
reduced-motion setting nothing lights up or blinks.

## Live mode

`transport_viz_web` (installed from `web/serve.py`, Python standard library only) runs
`transport_viz --watch --json` as a subprocess and serves the viewer together with a
Server-Sent Events stream of every new document:

<!-- keep in sync with the text below -->
```mermaid
sequenceDiagram
    participant B as browser
    participant W as transport_viz_web
    participant T as transport_viz --watch --json
    W->>T: runs as a subprocess
    B->>W: GET / (redirects to index.html?live=1)
    B->>W: connects to /events
    W-->>B: latest document at once
    loop every new document
        T-->>W: document (one line)
        W-->>B: document over /events
    end
    B->>W: GET /latest.json
    W-->>B: most recent document
```

```
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1
# transport_viz_web: listening on http://127.0.0.1:8765/  (serving .../share/fastdds_transport_viz/web)
```

Open the printed URL: `/` redirects to `index.html?live=1`, which connects to `/events`
and re-renders on every document while keeping the selection, filters and zoom (the
layout is deterministic, so nothing jumps). The header shows the live state and the
time of the last update; the frames received so far stay in the page
([Live history](#live-history)). `/latest.json`
always returns the most recent document (usable with `?src=/latest.json`; `?live=1` takes
precedence when both are given).

If the connection drops - the server stopped, the network went away, the laptop slept -
the header reads "live: connection lost, reconnecting…" while the last document stays on
screen, and the browser retries once a second (the stream asks for it with `retry: 1000`;
the browser's own default would be three). The server sends the latest document to every
new connection, so the banner clears as soon as one is listening again, without waiting
for the next `--interval`.

### Live history

The viewer keeps every frame it receives
([#218](https://github.com/atinfinity/fastdds_transport_viz/issues/218)), so the pair that
flipped to UDPv4 a minute ago can still be looked at. From the second frame on, the
[timeline of a replay](#recording-and-replaying) sits under the toolbar and follows the
newest frame, and the charts of a selected pair's card cover the kept frames, growing with
each one.

- A move on the timeline - `◀` / `▶`, the slider, `◀ change` / `change ▶`, a click on a
  chart - stops on that frame. The frames keep coming and join the timeline, the screen
  stays, and the header reads `live: viewing #k of N (newest …)`. **Pause** stops on the
  frame shown the same way.
- `live ▶|`, the End key or **Resume** go back to the newest frame and follow it again.
- The newest frame's changes stay marked for three frames, as on the CLI; a past frame
  shows its own `changes` only, as in a replay.
- **Save recording** downloads the kept frames as `transport_viz-<first observed_at>.jsonl`,
  the JSON Lines of `--record`, to open later or send to someone. The frames are saved as they
  arrived, not as the page read them, so `observed_at_ns` keeps every digit.
- **match by** reads the kept frames again with the other key; frames arriving meanwhile
  are added after them.

The history lives in the page: each frame's text is kept as a Blob and parsed again when
it is shown. It starts when the page is opened and ends when the page is closed or
reloaded; for the time before, or without a browser open, run the server with
[`--record`](#recording-and-replaying). `?history=<MB>` bounds it (default 512; `0` keeps
no history, and **Pause** then holds the newest frame back until **Resume**). `/` redirects
to `index.html?live=1` and drops any query, so give the parameter on that address:
`http://127.0.0.1:8765/index.html?live=1&history=1024`. Over the
bound the oldest tenth of the frames is dropped at once and the timeline reads
`history: 512 MB, oldest dropped`; a past frame on screen that is dropped gives way to the
oldest kept frame, still paused, with `the frame on screen was dropped`.
With the 2400-pair `medium` document at `--interval 1` (about 5.7 MB per frame as the
stream sends it) the default keeps 90 frames, a minute and a half; a frame costs the page
17 ms while it follows and 12 ms while it is paused, the drop of the oldest nine took
14 ms together with the frame that caused it, the JavaScript heap stayed at 38-49 MB (the
frames' text is in the browser's Blob store, not the heap), and **match by** read the 90
kept frames again in 0.8 s ([verification-log.md](verification-log.md#scale-results)). Raise the
bound for a longer look back, lower it on a small machine.

Every `document` event carries `id:`, its number in the server's stream. The server sends a
client only the newest document, so a browser that falls behind (a busy tab, a slow link)
misses some; the timeline counts them (`3 frames skipped by the stream`). The document
sent again on a reconnect has an id the page already has and is not added twice. An id
that goes down means the server was restarted: the history carries on and the timeline
adds `stream restarted`. When `transport_viz` exits, the kept frames stay and can still be
scrubbed.

![live mode](images/web-viewer-live.jpg)

The server takes its own options; every other argument is forwarded to `transport_viz`
(a literal `--` is forwarded too, and rejected by the binary):

| Option | Meaning |
|---|---|
| `--bind ADDR` | listen address, default `127.0.0.1`; use `0.0.0.0` to view from another machine (e.g. a laptop looking at a robot) |
| `--port N` | default `8765`, `0` picks a free port |
| `--transport-viz PATH` | executable to run (default: next to the script, then `$PATH`) |
| `--verbose` | log requests and received documents |
| `--record FILE` | also write every line `transport_viz` prints - one document each - to `FILE`, for [replay](#recording-and-replaying) (overwrites `FILE`; the server exits before starting `transport_viz` if it cannot write it) |
| `--allow-origin ORIGIN` | let a page of `ORIGIN` read `/latest.json` and `/events` from another origin, e.g. `https://app.foxglove.dev` or `http://localhost:8080`; repeatable, see [Pages of another origin](#pages-of-another-origin) |
| `--agent-name NAME` | the `name` in the [`agent` object](#agent-and-clock-header) of every document; default: the host name; an empty name is rejected |
| anything else | forwarded: `--stats`, `--interval S`, `--domain N`, `--all`, `--topic REGEX`, `--timeout S` |

If `transport_viz` exits, the server sends a `status` event (shown as "live: transport_viz
exited …") and stops; its exit code is 1 if `transport_viz` failed, 0 otherwise. Stopping
`transport_viz_web` - Ctrl-C, or SIGTERM or SIGHUP to the process itself - also stops the
`transport_viz` it started, and the server then exits with 0. In the Docker environment, `docker compose run
--rm --service-ports dev` publishes port 8765, so `transport_viz_web --bind 0.0.0.0` inside
the container is reachable from the host browser.

### Agent object and clock header {#agent-and-clock-header}

For a collector that reads several hosts (#539), the server adds two things. Every document of
`/latest.json` and `/events` has a root object `agent` with `name` (the host name, or
`--agent-name`) and `boot_id` (random, new at every start of `transport_viz_web`, equal across
the documents of one run). A document that already has `agent` is overwritten; `--record` files
stay as `transport_viz` wrote them. `/latest.json` also answers, with 200 and with 503, with
`X-Transport-Viz-Time-Ns: <time.time_ns() of this host>`, taken just before the headers are
sent; no other path has it.

With a `--bind` that is not a loopback address (`127.0.0.1`, `localhost`), the server prints one
warning line to stderr at start and still starts: it has no authentication.

### Pages of another origin

A browser lets a page read the answers of its own origin only. With `--allow-origin ORIGIN` a
page of `ORIGIN` - the Foxglove app, for the [live source](foxglove.md#live-from-transport_viz_web) of the
[Foxglove extension](foxglove.md) - may read `/latest.json` and the `/events` stream as well
(CORS, [#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313)):

```bash
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 \
  --allow-origin https://app.foxglove.dev --allow-origin http://localhost:8080
```

- The origin is `http://HOST[:PORT]` or `https://HOST[:PORT]`, as the browser shows it in the `Origin` header: no
  path, no trailing slash. Give the option once per origin; the match is exact, and `*`
  is refused at startup, as is a value that is no origin.
- The value is written the way the browser sends it before it is compared: scheme and host
  in lower case, the default port (80, 443) dropped, a host name with non-ASCII letters in
  punycode (`xn--`) and an IPv6 address compressed. `*` and `null` are refused, and so is an
  IPv4 address that is not four decimal numbers (`127.1`), another scheme, a `%` or a control
  character in the host, brackets around anything but an IPv6 address, and a host with `ß`,
  `ς`, ZWJ or ZWNJ, which Python and the browser encode differently: give that one in its
  `xn--` form.
- A request whose `Origin` is listed gets it back in `Access-Control-Allow-Origin`. The two
  paths answer with `Vary: Origin` whatever the origin, so a cache keeps the answers apart,
  and `OPTIONS` on them answers the preflight of an `EventSource` that reconnects. No
  credentials header is sent; the viewer itself, its files and `/metrics` stay same-origin.
- Without the option the server sends no CORS header at all.
- **List only origins you trust.** The server has no authentication: every page of a
  listed origin, in any browser that reaches the server, can read what it serves.
- An `https` page cannot read an `http` server on another host (mixed content), whatever the
  server allows; a server on `localhost` or `127.0.0.1` is the exception browsers make.

`transport_viz --watch --json` itself prints one compact document per line (JSON Lines),
so any other consumer can read the same stream. The `changes` object of those documents is
also what `transport_viz diff --json before.json after.json` emits (see
[how-it-works.md](how-it-works.md#comparing-two-snapshots)); the viewer highlights it in
both cases ([Comparing two documents](#comparing-two-documents)).

### Prometheus metrics

`transport_viz_web` also serves `/metrics`: the latest document in the Prometheus text
format, built when it is scraped (the startup lines name it:
`transport_viz_web: metrics: http://127.0.0.1:8765/metrics`). Point a Prometheus scrape job
at it and chart the transports in Grafana next to the rest of the robot:

```yaml
scrape_configs:
  - job_name: transport_viz
    static_configs:
      - targets: ['robot1:8765']   # transport_viz_web --bind 0.0.0.0
```

Every name starts with `transport_viz_`. The pair series carry the labels `topic`,
`writer_node`, `reader_node`, `writer_host`, `reader_host`, `writer_guid` and `reader_guid`
(the GUIDs keep two pairs between the same nodes apart):

| Series | Value |
|---|---|
| `pair_transport{transport}` | 1, the predicted transport of the pair |
| `pair_warning{code}` | 1 per warning code of the pair |
| `pair_measured_transport{transport}` | 1 per transport that carried packets (`--stats`) |
| `pair_packets`, `pair_bytes` | RTPS packets / bytes sent to the reader during the observation (`--stats`) |
| `pair_delivered_per_second` | `measured.delivered_per_s` (`--stats`) |
| `pair_latency_seconds{stat}` | `stat` = `mean`, `min`, `max`, `last` (`--stats`) |
| `pair_lost_packets`, `pair_resent_datas` | `measured.reliability` (`--stats`) |
| `shm_total_bytes`, `shm_used_bytes`, `shm_free_bytes`, `shm_fastdds_bytes`, `shm_segments`, `shm_ports`, `shm_stale_segments`, `shm_stale_ports` | the `shm` object, labelled `host` with the tool's own host |
| `info{domain,schema_version}` | 1 |
| `up` | 1 while `transport_viz` runs, 0 once it has exited |
| `documents_total` | documents received (a counter) |
| `last_document_timestamp_seconds` | `observed_at` of the latest document |
| `stats_enabled` | 1 with `--stats` |

All pair values are gauges of the latest document: a value that is null in the document
has no series (a pair without measurement has only `pair_transport` and `pair_warning`),
and a pair that leaves the document leaves `/metrics` at the next scrape. There is no
throughput series: `throughput_bytes_per_s` is always null (see
[statistics.md](statistics.md)). Before the first document the endpoint answers with `up`
and `documents_total` alone. The label values are the document's, so several robots
scraped into one Prometheus are told apart by the `instance` label Prometheus adds. A
large system makes a large response - the medium scale rung (2400 pairs with `--stats`)
is about 24 000 series and 7.5 MB, built in about 50 ms - so keep the scrape interval at
or above `--interval` and narrow it with `transport_viz_web --topic REGEX` when only
some topics matter.

## Merged view {#merged-view}

With several hosts, `transport_viz_hosts` (one `transport_viz_web` agent per host,
[Multi-host design](multi-host-design.md)) serves the viewer next to the merged document:

```
ros2 run fastdds_transport_viz transport_viz_hosts --agent http://pc:8765 --agent http://jetson:8765
# open http://127.0.0.1:8766/?live=merged
```

`?live=merged` follows `/merged/events`. A merged document saved from
`transport_viz_hosts --json` opens like any other file: `?src=`, drag and drop, or Open….
The viewer tells it by its `merged_schema_version`. If the viewer is not found (an install
without the web files), `/` is 404 and `/merged.json` still works.

![merged view](images/web-viewer-merged.jpg)

- **Band.** One chip per host under the header: the host id, its state (`connected`,
  `stale`, `unreachable`, `incompatible`) and the estimated clock offset to the aggregator,
  for example `+1.2 ms ± 0.4 ms`; a host that sent no time header has no offset. A `stale` host
  is still merged, an `unreachable` or `incompatible` one has no document, so its chip
  cannot be clicked. Warnings of the merge (a `host_id` collision) follow as `⚠` chips.
  The same document with one host `stale`: ![stale host](images/web-viewer-merged-stale.jpg)
- **Merged table.** The Merged tab has one row per pair: Topic, Writer, Writer owner,
  Reader, Reader owner, Transport, Seen by (the hosts that saw it) and Flags
  (`views-disagree`, `one-sided`, `ambiguous`). A row with a flag is marked as a warning.
  A node name is shown where the endpoint could be resolved, the GUID is in its tooltip.
- **Selecting a row** opens the side panel: what each host saw (transport, confidence,
  problem codes; the authority is marked) side by side, and the writer and the reader end
  with owner, ownership and `claimed_by`. A click on the row again, or ×, clears it.

  ![a selected row](images/web-viewer-merged-panel.jpg)

  A pair that only one host saw is `one-sided`, and has one view:

  ![a one-sided pair](images/web-viewer-merged-onesided.jpg)

- **A host chip** shows that host's own document in Graph, Table and Problems, as if it
  were opened alone. The chip stays pressed, the tab Merged stays in the header. A click on
  the same chip, or on the Merged tab, goes back to the table.

## Recording and replaying

A transient problem - a pair that falls back to UDPv4 for ten seconds while a node
restarts - is gone before anyone opens the viewer. Record the live stream and replay it
afterwards ([#82](https://github.com/atinfinity/fastdds_transport_viz/issues/82)); a viewer
that was already open in live mode has the frames itself and can save them
([Live history](#live-history)):

```
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 --record rec.jsonl
# or, without the server:
ros2 run fastdds_transport_viz transport_viz --watch --json --stats --interval 1 > rec.jsonl
```

Both write the same file: one `transport_viz --json` document (a *frame*) per line, each
line written and flushed as soon as it arrives, so a recording cut short by Ctrl-C or a
crash still replays up to its last complete line. The format is JSON Lines of the existing
schema; nothing new is added to the documents.

Open the file like any document: **Open…**, drag & drop, or
`index.html?src=rec.jsonl`, with `&frame=N` (1-based) to open at frame N. The viewer
decides by content, not by name: a file with two or more documents is a recording, one
with a single document is shown as that document. Lines that are not documents (a
`[ros2run]` message caught in a redirect, a line cut off at the end) are skipped and
counted in the timeline (`2 lines skipped (not a document)`).

A timeline bar appears under the toolbar:

| Control | Does |
|---|---|
| slider | picks a frame; frames sit at their `observed_at` when every one parses and none goes backwards, else evenly |
| ticks above the slider | frames whose `changes` has an added, removed or changed pair |
| `◀` / `▶`, or the ← / → keys | previous / next frame |
| `◀ change` / `change ▶` | previous / next frame with a tick |
| `i / N` and the time | the frame on screen and its `observed_at`; the page title ends with `#i`, and a page opened with `?src=` keeps `&frame=i` in its address |
| match by | how a pair is followed from frame to frame, the `--key` of `transport_viz diff`: `node` (default) keeps following a pair whose node restarted with new GUIDs, `guid` starts a new one |

Each frame is shown the way a live frame is: the pairs its own `changes` added, removed or
changed are marked (a frame carries the difference to the frame before it), the filters,
selection and zoom stay as they are, and the selection follows its pair - or, for an
arrow, its writer and reader nodes - to the next frame. A selected pair that is missing
from a frame reads "not in this frame".

The card of a selected pair gets charts over the whole recording, with a line at the frame
on screen; click a chart to jump to the frame nearest to that point:

- a strip colored by transport, blank where the pair is missing;
- `delivered/s`, the pair's `delivered_per_s` in each frame;
- latency, the mean of each frame's own interval (the documents hold a mean over the
  whole observation, so the chart takes the difference of two frames);
- lost packets per interval, from the cumulative `lost_packets`.

The last three need `--stats`; a recording without it has the strip only. An arrow's card
has the strip of every pair it bundles.

**Compare with…** during a replay leaves the replay and compares the frame on screen
(`rec #k`) with the chosen file. Wherever a single document is expected - the after
document of **Compare with…**, `?diff=`, or a `?src=` fetched for a comparison - a
recording stands for its last document.

The file is read in 8 MB chunks and never held whole: the viewer keeps the byte range of
each frame and a few numbers per pair and frame, shows the first frame (or the `&frame=`
one) as soon as it has been read with "loading x / y MB" next to the timeline, and parses a
frame again when it is shown. A 60-frame recording of the 2400-pair `medium` scale
document (5.5 MB per frame, 332 MB) shows its first frame in 0.6-0.8 s, finishes reading
in 1.4-1.6 s and moves between frames in 33 ms, with about 45 MB of JavaScript heap
([verification-log.md](verification-log.md#scale-results)). At that size an hour at
`--interval 1` is about 20 GB: record the minutes around the problem, or raise
`--interval`, rather than a whole day.

### Next to a bag

[`ros2 transport bag`](cli.md#bag-a-recording-as-a-rosbag2-bag) turns a recording into a rosbag2 bag,
so that "the latency rose at 12:03:07" and "the transport moved to UDPv4 at 12:03:06" are on one time
line. Record both at the same time, each in its terminal, and convert afterwards:

```
ros2 bag record -o run1 -a
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 --record rec.jsonl
ros2 transport bag rec.jsonl -o run1_transport
```

- **As one bag** (every distribution): `ros2 bag convert -i run1 -i run1_transport -o merge.yaml`,
  then `ros2 bag play merged`, with this `merge.yaml`:

  ```yaml
  output_bags:
  - uri: merged
    storage_id: sqlite3   # Jazzy and later: mcap
    all: true             # Jazzy and later: all_topics: true
  ```

- **Both bags at once** (Jazzy and later): `ros2 bag play -i run1 -i run1_transport`.
- **As text**: `ros2 topic echo --full-length --field data /transport_viz/document std_msgs/msg/String`,
  started before the bag is played, prints the documents.

The time of a message is the `observed_at_ns` of its document, when its observation ended, to the
nanosecond; in a recording of a version before that key
([#319](https://github.com/atinfinity/fastdds_transport_viz/issues/319)) it is the `observed_at`, in whole seconds: up
to a second earlier. Measured values (`--stats`) are of the
`observation_seconds` before it.
rosbag2 stamps the data with the clock of the host that records: if that is
another host than the tool's, give how far its clock is ahead of the tool's as `--time-offset`. For a bag of
`ros2 bag record --use-sim-time` that aligns the two only while the simulation runs in real time.
`ros2 bag info` of the two bags shows where each starts.

Someone who was only given the bag gets the recording back with
[`ros2 transport unbag`](cli.md#unbag-a-bag-back-as-a-recording), also from the merged bag, and
opens it in the viewer:

```
ros2 transport unbag merged -o rec.jsonl
```

**In the bag of the data, while it is recorded** ([#318](https://github.com/atinfinity/fastdds_transport_viz/issues/318)):
with `--publish` the tool publishes the documents on `/transport_viz/document` itself, and the one
`ros2 bag record` has them with the clock it gives the data, with nothing to convert or to merge.
`transport_viz_web` forwards the option:

```
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 --publish
ros2 bag record -o run1 -a
```

The time of a message is then when the recorder received it, and the topic is in none of the
documents; see [`--watch --publish`](cli.md#--watch---publish-the-documents-as-a-topic).

## Large documents

Measured in headless Chrome on an Apple M3 with documents of the scale verification, after
[#136](https://github.com/atinfinity/fastdds_transport_viz/issues/136) (details:
[verification-log.md](verification-log.md#scale-results)):

| Document | First render | Topic filter / node filter / clearing it | Select / deselect |
|---|---|---|---|
| `medium`: 378 arrows, 2400 pairs, 9.1 MB | 33 ms | 133 / 133 / 133 ms | 33 / 34 ms |
| `large`: 1467 arrows, 5600 pairs, 16.8 MB | 53 ms | 120 / 123 / 146 ms | 35 / 33 ms |

The filter times include the 100 ms pause after the last keystroke before a regex filter
applies, so the work itself is the time minus 100 ms. A change of a filter draws the visible
arrows again: filtering down is cheap, and clearing a filter on `large` costs 46 ms above
the pause. A click only restyles the selected arrow, node or row and fills the details pane,
without drawing anything again, so its cost hardly grows with the document; 33 ms of the select
times is the two-frame floor of the measurement at 60 Hz.

What **width: bytes/s** costs was measured on another host (Intel Core i7-9800X, headless Chromium
158) with a made-up document of that size, 1467 arrows and 5868 pairs, so the times compare
only with each other ([#255](https://github.com/atinfinity/fastdds_transport_viz/issues/255)). Two runs
each, without / with the mode: first render 292 and 336 / 310 and 305 ms, clearing a filter 262
and 257 / 276 and 277 ms, select 98 and 99 / 119 and 109 ms.

## JSON schema

`schema/transport_viz.schema.json` (JSON Schema 2020-12) is the contract the viewer relies
on. It lists the required keys and enumerations and allows unknown keys, so the tool can
add fields without bumping `schema_version`; an incompatible change bumps it. The sample
documents and the live `--json` output are validated against it in `colcon test`
(`test_json_schema` and `test_json_schema_live.py`, using `python3-jsonschema`).

`observed_at_ns` ([#319](https://github.com/atinfinity/fastdds_transport_viz/issues/319)) is the time of
`observed_at` in nanoseconds since the Unix epoch (UTC), and `observed_at` its whole second; a document of an
earlier version has none. The value is above 2^53: a reader that makes it a double, as JavaScript
and jq before 1.7 do, rounds it by up to 128 ns (until 2043). The viewer does not use it.

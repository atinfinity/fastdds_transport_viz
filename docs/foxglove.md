# Foxglove extension

The Foxglove extension adds one panel, **Transport Viz**, to [Foxglove](https://foxglove.dev): the
writer -> reader pairs of fastdds_transport_viz, the transport of each and its warnings, next to
the other panels of Foxglove and on its timeline
([#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313)). It reads the documents
that the tool publishes on `/transport_viz/document`, live through foxglove_bridge or from a bag,
with the web viewer's own reading of a document, so it tells the same as the
[web viewer](web-viewer.md)'s table. For a graph, a history and the problems there is the web
viewer; next to rqt there is the [rqt panel](rqt.md).

## What it shows

The latest document on the topic at the current time of Foxglove: live, the newest one; when a
bag plays, the one of that moment, so the transports move with the data. One row per pair:

| Column | |
|---|---|
| Topic | the topic of the pair |
| Writer → reader | the two nodes; their hosts are the tooltip |
| Transport | the predicted transport, as in the `TRANSPORT` column of [`list`](cli.md#what-it-prints) |
| Confidence | `certain` or `likely` ([reason codes](how-it-works.md#reason-codes)) |
| Measured | the transports that carried packets, with [`--stats`](statistics.md) |
| Verdict | the verdict of the pair, coloured by its level: ok, likely, warning or error |
| Warnings | the reason codes of the warnings; the findings, with their sentences, are the tooltip |

The bar above the table shows the topic, the number of pairs (and how many internal ones are
hidden) and when the document was observed. A message that is not a document says why instead
of the table, and a topic without a message yet says so.

## Publish the documents

The panel reads `std_msgs/msg/String` messages, one `--watch --json` document each, on
`/transport_viz/document`. Two tools write them:

- **Live, or into the bag of the data:** [`--watch --publish`](cli.md#--watch---publish-the-documents-as-a-topic)
  publishes every frame of `--watch` on the topic, and `transport_viz_web` forwards `--publish`
  ([Next to a bag](web-viewer.md#next-to-a-bag)):

  ```
  ros2 transport list --watch --stats --publish
  ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 --publish
  ```

  Foxglove sees the topic through [foxglove_bridge](https://docs.foxglove.dev/docs/visualization/ros-foxglove-bridge),
  started where the nodes run, as for any other topic; `ros2 bag record` has it in the bag
  of the data, which Foxglove opens as a file.
- **From a recording, afterwards:** [`ros2 transport bag`](cli.md#bag-a-recording-as-a-rosbag2-bag)
  writes a recording of `--watch --json` (`transport_viz_web --record rec.jsonl`) into a bag
  with the same topic, at the time of each document. With `--changes-only` the bag keeps only the documents in which a pair changed,
  which keeps it small over a long run; `--storage mcap` writes MCAP, Foxglove's own format.

  ```
  ros2 transport bag rec.jsonl -o run1_transport --changes-only --storage mcap
  ```

## Install

Each [release](https://github.com/atinfinity/fastdds_transport_viz/releases), from the one after
2.3.0, has the extension as an asset, `atinfinity.fastdds-transport-viz-foxglove-X.Y.Z.foxe`.
Download it, then in Foxglove:

- drag the `.foxe` file onto the Foxglove window, or
- open the Extensions settings and install it as a local extension.

Then add the panel **Transport Viz** to a layout from the panel list.

To build it from the source instead, with Node.js 22.18 or later, in `foxglove/`:
`npm ci && npm run package` writes the `.foxe`, and `npm run local-install` installs the build
into the Foxglove desktop app of this user ([foxglove/README.md](https://github.com/atinfinity/fastdds_transport_viz/blob/main/foxglove/README.md)).

## Settings

The panel's settings, in the settings sidebar of Foxglove, are kept in the layout:

- **Topic**: the topic of the documents, `/transport_viz/document` by default. It offers the
  `String` topics of the data source, for a document topic that was remapped
  (`--ros-args -r /transport_viz/document:=/other`) or written with `ros2 transport bag --topic`.
- **Hide internal topics**: on by default. It hides the pairs of `/parameter_events`, `/rosout`
  and the folded buffer companion topics, whose counters are already in the pairs of their
  parent topic, as the web viewer does. The same switch is in the bar above the table.

## Limits

- **Documents only, no live stream of `transport_viz_web`.** The panel reads the topic; it does
  not connect to the `/events` stream of `transport_viz_web`. A source of that kind in the panel
  is planned ([#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313)). It will
  need `transport_viz_web --allow-origin` with the origin of the Foxglove app, so that the
  app may read the stream ([Pages of another origin](web-viewer.md#pages-of-another-origin)).
- **The table only.** No graph, no problems tab, no history: those are the web viewer's.
- **Whole documents.** Every message is a whole document, several MB at thousands of pairs
  ([Limitations](limitations.md)); for a long run, prefer a bag of `ros2 transport bag
  --changes-only`.

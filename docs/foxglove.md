# Foxglove extension

The Foxglove extension adds one panel, **Transport Viz**, to [Foxglove](https://foxglove.dev): the
writer -> reader pairs of fastdds_transport_viz, the transport of each and its warnings, next to
the other panels of Foxglove and on its timeline
([#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313)). It reads the documents
that the tool publishes on `/transport_viz/document`, live through foxglove_bridge or from a bag,
or [straight from `transport_viz_web`](#live-from-transport_viz_web),
with the web viewer's own reading of a document, so it tells the same as the
[web viewer](web-viewer.md)'s table. For a graph, a history and the problems there is the web
viewer; next to rqt there is the [rqt panel](rqt.md).

## What it shows

![The Transport Viz panel in the Foxglove web app, live from transport_viz_web: three pairs, a DATA_SHARING pair and an SHM pair with an ok verdict, and a UDPv4 pair with the warning that the reader has no shared memory transport](images/foxglove-panel-live.png)

The latest document on the topic at the current time of Foxglove: live, the newest one; when a
bag plays, the one of that moment, so the transports move with the data. One row per pair:

| Column | |
|---|---|
| Topic | the topic of the pair |
| Writer → reader | the two nodes; their hosts are the tooltip |
| Transport | the predicted transport, as in the `TRANSPORT` column of [`list`](cli.md#what-it-prints), in a pill of the colour of the [web viewer](web-viewer.md)'s table; a `likely` pair has a dashed outline and a `?` |
| Confidence | `certain` or `likely` ([reason codes](how-it-works.md#reason-codes)) |
| Measured | the transports that carried packets, with [`--stats`](statistics.md) |
| Verdict | the verdict of the pair, coloured by its level: ok, likely, warning or error |
| Warnings | the reason codes of the warnings; the findings, with their sentences, are the tooltip |

The bar above the table shows the topic (or the server of the live source, with the state of
its stream), the number of pairs (and how many internal ones are hidden) and when the document
was observed. A message that is not a document says why instead of the table, and a topic
without a message yet says so.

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

## Live from transport_viz_web

The panel can also read the documents straight from the `/events` stream of
[`transport_viz_web`](web-viewer.md#live-mode), with no topic and no foxglove_bridge: set
**Source** to **Live (transport_viz_web)** and **Server URL** to the server,
`http://localhost:8765` by default, the server's own default. The stream sends the latest
document when the panel connects and then every new one, each a whole document, so the table
shows the newest; Foxglove's timeline, playback and seeking do not move it.

For the web app, the server has to let it read the stream: start it with `--allow-origin` and the
origin of the app ([Pages of another origin](server.md#pages-of-another-origin)):

```
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 --allow-origin https://app.foxglove.dev
```

- **Which origin.** The web app, `https://app.foxglove.dev`, sends that origin. The desktop app
  for macOS reads the stream of a server started without `--allow-origin`; Foxglove does not
  document the origin of its desktop app, so if the desktop app on another OS cannot read the
  stream, the panel names the origin: its state ends with `Is transport_viz_web running, with --allow-origin ORIGIN?`,
  where `ORIGIN` is the origin of the page the panel runs in. Give that value. If the state
  names no origin, the app has an opaque origin (`null`), which no server can allow
  (`--allow-origin` refuses `null`): use a topic then. `transport_viz_web` does not log the
  `Origin` of a request, `--verbose` included, so the panel is the place to read it.
- **https and http.** A page of `https://app.foxglove.dev` cannot read an `http://` server on
  another host: the browser blocks it as mixed content, whatever the server allows. A server on
  `localhost` or `127.0.0.1` is the exception browsers make, so the web app reads a server on
  the same computer, or one forwarded to it (`ssh -L 8765:localhost:8765 HOST`, with
  `http://localhost:8765` as the URL). For a server on another host, use the desktop app, or
  use a topic through foxglove_bridge.
- **Local network access.** Chrome asks, the first time the web app connects to `localhost`,
  whether `app.foxglove.dev` may reach devices on the local network. Until it is allowed, the
  bar stays at `connecting to URL`; allow it, and the table fills. If it was blocked, allow it
  again in the site settings of Chrome (the icon left of the address bar). Another browser may
  ask in the same way.
- **The URL** is `http://` or `https://` only, with no user name, query or fragment; a path is
  kept (`http://HOST/viz` reads `http://HOST/viz/events`). Another value is refused, and the
  panel says why instead of connecting.

The state of the stream is in the bar:

| State | |
|---|---|
| `connecting to URL` | the panel opened the stream and waits for the server, or for the browser to allow [local network access](#live-from-transport_viz_web) |
| `live` | the stream is open; the table is its latest document |
| `not connected to URL, retrying` | the stream has not opened yet, as while nothing listens at the URL; the browser keeps trying every few seconds |
| `connection lost, reconnecting` | the open stream broke; the browser opens it again after a second, as the server asks |
| `cannot read URL; retrying in 5 s` | the browser gave up, as it does when the server does not allow the origin; the panel opens the stream again every 5 s |
| `the stream ended: …` | `transport_viz` exited and the server stopped; change the source or the URL to connect again |

## Multiple hosts

For nodes on several machines, [`transport_viz_hosts`](multiple-hosts.md) merges the documents of
the hosts and serves them. Set **Source** to **Live (transport_viz_web)** and **Server URL** to
`http://<merge>/hosts/<id>/`, with the host id from the merged document, and the panel shows that host:
it reads `/hosts/<id>/events`, and the table is the document of the host. The
[https and http](#live-from-transport_viz_web) rules and `--allow-origin` are those of any server.

- **A merged document is refused.** The address of the merge server itself is a merged document, which
  the panel does not show; it says so with the host ids and the URL to give instead.
- **A status is a warning.** When the server says that the host is `stale`, `unreachable` or
  `incompatible`, the bar shows the message with the status, and the table keeps the last document,
  marked as not current until the next one.
- **A 404** of a host URL, before the server has polled the host, is retried.

For the merged view of all hosts, use the [web viewer](web-viewer.md#merged-view).

## Install

Each [release](https://github.com/atinfinity/fastdds_transport_viz/releases), from the one after
2.3.0, has the extension as an asset, `atinfinity.fastdds-transport-viz-foxglove-X.Y.Z.foxe`.
Foxglove needs an account, the free plan is enough
([Getting started](https://docs.foxglove.dev/docs/getting-started)). Then:

1. **Install the extension.** Download the `.foxe`, then drag it onto the Foxglove window, in the
   desktop app or the web app ([Extensions](https://docs.foxglove.dev/docs/extensions)).
2. **Open a data source.** The panel goes into a layout; if Foxglove shows none, open a data
   source, such as a bag or a sample. For the [live source](#live-from-transport_viz_web), any data
   source will do; the panel does not read it.
3. **Add the panel.** Click the add panel button of the top bar, search for **Transport Viz**
   and add it.
4. **Set it up.** Click the settings button of the panel's title bar: the
   [settings](#settings) are in the sidebar. For the documents of a topic, keep **Source** at
   **Topic**; for a server, set **Source** to **Live (transport_viz_web)** and **Server URL**.

To build it from the source instead, with Node.js 22.18 or later, in `foxglove/`:
`npm ci && npm run package` writes the `.foxe`, and `npm run local-install` installs the build
into the Foxglove desktop app of this user ([foxglove/README.md](https://github.com/atinfinity/fastdds_transport_viz/blob/main/foxglove/README.md)).

## Settings

The panel's settings, in the settings sidebar of Foxglove, are kept in the layout:

- **Source**: **Topic**, the default, reads a topic of the data source on Foxglove's timeline;
  **Live (transport_viz_web)** reads the `/events` stream of a server
  ([Live from transport_viz_web](#live-from-transport_viz_web)).
- **Server URL**, for the live source only: the `transport_viz_web` server,
  `http://localhost:8765` by default.
- **Topic**: the topic of the documents, `/transport_viz/document` by default. It offers the
  `String` topics of the data source, for a document topic that was remapped
  (`--ros-args -r /transport_viz/document:=/other`) or written with `ros2 transport bag --topic`.
  The live source leaves it unused.
- **Hide internal topics**: on by default. It hides the pairs of `/parameter_events`, `/rosout`,
  `/bond` (the lifecycle heartbeat, a full mesh between managed nodes) and the folded buffer companion topics, whose counters are already in the pairs of their
  parent topic, as the web viewer does. The same switch is in the bar above the table.

## Limits

- **The live source is not on the timeline.** It shows the newest document of the stream
  only: no playback, no seeking, and nothing is recorded with the data; for those, publish
  the documents on a topic. From the web app it reaches a server on this computer only
  ([https and http](#live-from-transport_viz_web)).
- **The table only.** No graph, no problems tab, no history: those are the web viewer's.
- **Whole documents.** Every message is a whole document, several MB at thousands of pairs
  ([Limitations](limitations.md)); for a long run, prefer a bag of `ros2 transport bag
  --changes-only`.

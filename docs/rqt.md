# rqt panel

`rqt_fastdds_transport_viz` is a plugin of [rqt](https://docs.ros.org/en/jazzy/Concepts/Intermediate/About-RQt.html):
the writer -> reader pairs, the transport of each and its problems, updated while the nodes run and
next to the other panels of rqt. It starts `transport_viz --watch --json` and shows what that prints,
so it tells the same as the [command line](cli.md); for a graph, a history and recordings there is the
[web viewer](web-viewer.md). It also shows a saved document, a recording, or what a `transport_viz_web`
on another host observes ([Other sources](#other-sources)).

![The rqt panel: the table of topics and node pairs, and the Doctor tab with the reason codes and the fix of the selected one](images/rqt-panel-notes.en.png)

**What to look at:** in the table, the highlighted row `/talker -> /listener_udp` is a pair on one host that uses
UDPv4 (①), with the reason code `reader-no-shm-locator`. In the Doctor tab below, that code is selected (②), and
the right side shows its cause (③) and what to change (④).

## Build and start

The package is built with the others ([Getting started](getting-started.md#native-recommended)); `rosdep`
installs rqt, which a desktop installation has. The published Docker image does not have it.

```bash
ros2 run rqt_fastdds_transport_viz rqt_fastdds_transport_viz    # a window of its own
rqt --force-discover                            # in rqt: Plugins > Introspection > Fast DDS Transports
```

`--force-discover` is needed once, for rqt to find a new plugin. Start it **in the environment of the
nodes**, as the command line: the same domain, RMW, `FASTDDS_*` variables, network and IPC namespace
([where to run it](how-it-works.md#run-it-where-the-nodes-run)). With an RMW other than Fast DDS the panel says
so and observes nothing. There may be several panels, each with a domain of its own.

## The controls

| Control | What it does |
|---|---|
| Source, Open…, Frame | Empty: the nodes of this host. A file or a URL: [Other sources](#other-sources) |
| Domain, Every, Stats, All | `--domain` (`default`: `ROS_DOMAIN_ID`, or 0), `--interval`, `--stats`, `--all`, for the nodes of this host only. A change takes effect with `Restart to apply` |
| Start / Restart, Stop | The observation starts with the panel. After `Stop` the rows stay, in grey |
| Filter | A regular expression on the topics and the nodes, applied at once |
| Problems only | Only the rows with a problem |

rqt saves the controls with its perspective. `Stats` needs the nodes to run with `FASTDDS_STATISTICS`
([Measured transports](statistics.md)) and does not measure on Humble.

## What it shows

A row per topic with the pairs under it: the predicted transport, its confidence and, with `Stats`, the
transport that was measured (`-`: none). A service or an action has a row for each of its topics; `All`
shows them. An endpoint without a node name has its GUID and host, as on the command line.

- **Latency** and **Hz** are filled with `Stats`, from what the `LATENCY` and `HZ` columns of the
  [command line](statistics.md) show: the mean latency of the pair, without the `(max …)` of the
  command line, and the samples per second it delivered (`≥`: at least that many). Where nothing was
  measured they have `-`, also where the command line leaves `HZ` blank. A topic has the latency of
  its slowest pair. The document has no bytes per second; select a pair for the packets and bytes that
  were sent to the locators of its reader during the observation (`sent:`).

- **Codes** has the codes of the problems and `+N` for the other ones. A topic has the codes of why
  its endpoints do not match. Select a row for every code, with its description and its remedy; they stay
  when the filter hides the row.
- **The coloured rows** have a problem: a code that [`doctor`](cli.md#doctor-a-report-by-code) rates
  as a warning or an error, or the transport `NONE`.
- **Change** marks for three updates what is new (`+`), changed (`~`, with the transports before and
  after) or gone (`-`).

The **Doctor** tab has the report of [`transport_viz doctor --all`](cli.md#doctor-a-report-by-code) on
the latest document: a row per code with its severity and how many pairs and topics have it, the
warnings and errors first and coloured, and, for the selected one, its description, its remedy and its
topics. It is the report on the whole document, whatever the filter, and it is made while the tab is
shown. The line above it has the worst severity and the counts, or why there is no report: for one,
`transport_viz doctor` is ended when it has not answered after 120 seconds, and a document with a
`NaN` or an `Infinity` is not given to it.

A frame shows 5000 rows at most and says how many it leaves out, and so does the report. The line at
the bottom has the domain, the time of the document, the counts and why an observation ended. With
another source it starts with that source and its state.

## Other sources

`Source` says where the documents come from. Empty, the panel observes the nodes of this host itself.
Type a file or a URL, which starts with `http://` or `https://`, and press Enter or `Start`; rqt
saves it with the perspective, like the other controls.

- **A file**: a document that `transport_viz --json` wrote, or a recording, which is the JSON Lines
  of `transport_viz --watch --json` or of `transport_viz_web --record`, as the web viewer
  [replays](web-viewer.md#recording-and-replaying). `Open…` asks for the file.
    - A recording opens with its last document, and `Frame` steps through the others. **Change**
      is as it was while the recording was made: the marks of the frame and of the two before it.
    - Lines that are no document are left out and counted (`lines not read`).
    - A file has 256 MB at most. `Start` reads it again.
- **A URL** such as `http://robot:8765`: the documents of the
  [`transport_viz_web`](web-viewer.md#live-mode) at that address, read from its `/events`. This
  is for a robot whose nodes this host cannot discover: start `transport_viz_web --bind 0.0.0.0`
  on the robot, with the options of the observation (`--stats`, `--interval`, `--domain`), since
  the controls of the panel do not reach it. `transport_viz_web` has no authentication.
    - When the connection is lost the rows stay, the line at the bottom says why, and the panel
      connects again, after the second that `transport_viz_web` asks for. It also does when nothing
      has arrived for 45 seconds.
      The document that `transport_viz_web` sends again to a new connection is not shown twice.
    - When `transport_viz_web` says that its observation ended, for example
      `transport_viz exited with code 1`, that is the end here as well, as on its page: the line
      at the bottom keeps the reason, and `Start` connects again.
    - An address that answers with something else than a stream of events ends it, with for
      example `no stream of events: HTTP 404`.
    - The line at the bottom shows the URL without a user and password in it.

The **Doctor** tab works with every source: the `transport_viz` of this host makes the report on the
document that is shown, for a recording the one of the chosen frame.

## Multiple hosts

For nodes on several machines, [`transport_viz_hosts`](multiple-hosts.md) merges the documents of the
hosts and serves them. The panel shows one host of it at a time: set `Source` to
`http://<merge>/hosts/<id>/`, with the host id from the merged document, and press `Start`. The
panel reads `/hosts/<id>/events` and shows the document of that host as for any other URL.

![the rqt panel with one host of a merge server](images/rqt-panel-host.png)

- **A merged document is refused.** The address of the merge server itself, or a file of
  `transport_viz_hosts --json`, is a merged document, which the panel does not show. It says so with
  the host ids it found and the URL to give instead.
- **A status is a warning.** When the server says that the host is `stale`, `unreachable` or
  `incompatible`, the line at the bottom shows the message as a warning and the rows stay: the last
  document is kept, and the next one replaces the warning.
- **Before the first poll**, the server answers 404 for a host it has not polled yet; the panel
  retries instead of ending.

For the merged view of all hosts, use the [web viewer](web-viewer.md#merged-view).

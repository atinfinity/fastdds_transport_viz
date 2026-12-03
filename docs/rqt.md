# rqt panel

`rqt_transport_viz` is a plugin of [rqt](https://docs.ros.org/en/jazzy/Concepts/Intermediate/About-RQt.html):
the writer -> reader pairs, the transport of each and its problems, updated while the nodes run and
next to the other panels of rqt. It starts `transport_viz --watch --json` and shows what that prints,
so it tells the same as the [command line](cli.md); for a graph, a history and recordings there is the
[web viewer](web-viewer.md).

![the rqt panel with the Doctor tab](images/rqt-panel.png)

## Build and start

The package is built with the others ([Getting started](getting-started.md#native-recommended)); `rosdep`
installs rqt, which a desktop installation has. The published Docker image does not have it.

```bash
ros2 run rqt_transport_viz rqt_transport_viz    # a window of its own
rqt --force-discover                            # in rqt: Plugins > Introspection > Fast DDS Transports
```

`--force-discover` is needed once, for rqt to find a new plugin. Start it **in the environment of the
nodes**, as the command line: the same domain, RMW, `FASTDDS_*` variables, network and IPC namespace
([where to run it](how-it-works.md#run-it-where-the-nodes-run)). With an RMW other than Fast DDS the panel says
so and observes nothing. There may be several panels, each with a domain of its own.

## The controls

| Control | What it does |
|---|---|
| Domain, Every, Stats, All | `--domain` (`default`: `ROS_DOMAIN_ID`, or 0), `--interval`, `--stats`, `--all`. A change takes effect with `Restart to apply` |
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
the bottom has the domain, the time of the document, the counts and why an observation ended.

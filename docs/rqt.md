# rqt panel

`rqt_transport_viz` is a plugin of [rqt](https://docs.ros.org/en/jazzy/Concepts/Intermediate/About-RQt.html):
the writer -> reader pairs, the transport of each and its problems, updated while the nodes run and
next to the other panels of rqt. It starts `transport_viz --watch --json` and shows what that prints,
so it tells the same as the [command line](cli.md); for a graph, a history and recordings there is the
[web viewer](web-viewer.md).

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

- **Codes** has the codes of the problems and `+N` for the other ones. A topic has the codes of why
  its endpoints do not match. Select a row for every code, with its description and its remedy; they stay
  when the filter hides the row.
- **The coloured rows** have a problem: a code that [`doctor`](cli.md#doctor-a-report-by-code) rates
  as a warning or an error, or the transport `NONE`.
- **Change** marks for three updates what is new (`+`), changed (`~`, with the transports before and
  after) or gone (`-`).

A frame shows 5000 rows at most and says how many it leaves out. The line at the bottom has the
domain, the time of the document, the counts and why an observation ended.

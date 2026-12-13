# Multiple hosts

`ros2 transport list` observes one host: it sees the participants that discovery brings to it,
and the shared memory and the kernel counters it reports are those of the machine it runs on.
When the nodes are on several machines, run `transport_viz_web` on each of them and let
`transport_viz_hosts` put the documents together. This page is the order of the steps; the options
are in the [command line reference](cli.md#transport_viz_hosts-the-documents-of-several-hosts-as-one), the
reasons behind the merge in the [multi-host design](multi-host-design.md).

If the nodes of the other machine do not show up at all, that is discovery, not this page: see
[Works on one host, not across hosts](troubleshooting.md#works-on-one-host-not-across) and [Two physical hosts](development.md#two-physical-hosts).

## What you see {#what-you-see}

The merged document has one entry per host (its state and its clock offset), every participant with
the host that owns it, and one entry per pair with the views of the hosts that saw it. A pair whose
two ends are owned by one host has that host as its `authority`; a pair that only one host saw is
flagged `one-sided`, one on which the hosts differ `views-disagree`. The
[reference](cli.md#transport_viz_hosts-the-documents-of-several-hosts-as-one) lists the keys and flags.

## 1. Run an agent on every host {#agents}

On each host, start `transport_viz_web` (the [agent](server.md#agent-and-clock-header)), with
the same options you would give `transport_viz`:

```bash
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1
```

It listens on `127.0.0.1:8765` by default and serves `/latest.json`, which is what the merge reads.

## 2. Reach the agents {#reach}

`transport_viz_hosts` reads the agents over plain HTTP, without authentication or encryption.
Keep each agent on its default `--bind 127.0.0.1` and open an SSH tunnel to it:

```bash
ssh -N -L 8765:127.0.0.1:8765 user@192.0.2.10 &
ssh -N -L 8766:127.0.0.1:8765 user@192.0.2.20 &
```

## 3. Merge {#merge}

Once, to a file (one `--agent` per host; the same URL twice is an error):

```bash
ros2 run fastdds_transport_viz transport_viz_hosts \
    --agent http://127.0.0.1:8765 --agent http://127.0.0.1:8766 --json > merged.json
```

Or keep it running, which serves the merge and the web viewer (on `127.0.0.1:8766` by default; the
tunnel above holds that port, so `--port` moves it):

```bash
ros2 run fastdds_transport_viz transport_viz_hosts \
    --agent http://127.0.0.1:8765 --agent http://127.0.0.1:8766 --port 8780
```

A host that cannot be used does not stop the others: it stays in `hosts` with its `state`, and a
`warning:` line goes to stderr. The exit status is 0 when at least one agent answered, 1 when none did.

## 4. View it {#view}

Open `http://127.0.0.1:8780/?live=merged` (the port you gave). A saved `merged.json` opens in the
[web viewer](web-viewer.md#merged-view) like any other file. The viewer shows a chip per host with its
state and clock offset, a table with one row per pair (Seen by, Flags), and, for a selected row, what each
host saw side by side. A click on a host chip shows that host's own document.

## 5. Other tools {#other-tools}

The same merge server and the saved document open in the other tools too:

| Where | What to give | What it shows |
|---|---|---|
| [Web viewer](web-viewer.md#merged-view) | `http://<merge>/?live=merged` | all hosts: chips, one row per pair, the views side by side |
| [rqt panel](rqt.md#multiple-hosts), [Foxglove panel](foxglove.md#multiple-hosts) | `http://<merge>/hosts/<id>/` as the Source (rqt) or the Server URL (Foxglove) | one host, as its own document; a merged document is refused with the host ids |
| [MCP server](mcp.md#merged-documents) | `list_hosts` and `list_pairs` with `host`, on a saved `merged.json` | the hosts and rows of the merge, or one host |

![the web viewer with the merged view of two hosts, live](images/web-viewer-merged-live.jpg)

![the rqt panel with one host of the merge](images/rqt-panel-host.png)

## Limits {#limits}

- The agents are reached over plain HTTP with no authentication; use a tunnel (step 2). Serving mode
  warns on stderr if `--bind` is not a loopback address.
- The clock offset of a host is an estimate from the agent's time header; a host that sent none has
  no offset. Across hosts, `LATENCY` includes the clock offset ([Limitations](limitations.md)).
- A `stale` host is still merged, an `unreachable` or `incompatible` one has no document.
- A `host_id` collision is reported as a `host-id-collision` warning.
- `transport_viz_hosts` only reads the agents; it observes nothing itself.

# MCP server

`ros2 transport mcp` serves the tool to an assistant that speaks the
[Model Context Protocol](https://modelcontextprotocol.io/) (MCP), over standard input and output:
the assistant can ask which transport the pairs of the running system use, why, what is wrong and
what changed, and gets structured answers of a limited size instead of a whole document.

It is part of the `fastdds_transport_viz_cli` package and needs nothing else. It speaks protocol revision
2026-07-28, and the `initialize` handshake of 2025-11-25 and 2025-06-18.

## Configure a client

The client starts the server, so the server has to be started **in the environment of the nodes**, as
the command line is: the same domain, RMW, `FASTDDS_*` variables, network and IPC namespace
([where to run it](how-it-works.md#run-it-where-the-nodes-run)). For a workspace in `~/ws`, in the format
many clients use:

```json
{
  "mcpServers": {
    "ros2-transport": {
      "command": "bash",
      "args": ["-c", "source /opt/ros/jazzy/setup.bash && source ~/ws/install/setup.bash && exec ros2 transport mcp"]
    }
  }
}
```

In a container of the nodes' namespaces, with an image that has this version (here the one of a
build from this repository): `docker run -i --rm --net host --ipc host <image> ros2 transport mcp`.
`-i` is needed, `-t` breaks it.

## The tools

| Tool | What it runs | What it returns |
|---|---|---|
| `list_pairs` | `transport_viz --json`, or reads a saved `document` | a summary (pairs by transport, warning codes, topics without a pair, whether discovery was complete) and a page of pairs: nodes, transport, confidence, reason codes, warnings, measurement |
| `list_hosts` | reads a saved merged `document` of [`transport_viz_hosts`](multiple-hosts.md) | the hosts and a page of merged rows ([Merged documents](#merged-documents)) |
| `doctor` | `transport_viz doctor --json`, observing or on a saved `document` | the worst severity, the counts and a page of problems, errors first: code, description, remedy, topics |
| `explain_code` | `transport_viz --list-codes` | the description and the remedy of a reason code |
| `diff` | `transport_viz diff --json --changes-only` on two saved documents | the counts and a page of added, changed and removed pairs |

`list_pairs` and `doctor` take `topic_regex`, `node_regex`, `all`, `stats`, `domain` and
`timeout_s`, which are the options of [`list`](cli.md#options); `diff` takes the first three
and `key`. An observation waits for discovery as the command line does: 6 s at most by default
([cli.md](cli.md#options)), 30 s with `stats`.

- **Pages.** `limit` and `offset` choose the rows; a result has at most about 20 kB (the answer
  carries it twice, as text and as structured content), so a page can be shorter than `limit`
  (`truncated`). `next_offset` is where the next one starts, `null` at the end. Names are cut at 256
  characters.
- **Documents.** `list_pairs` saves the document it observed and returns its path: the server reads
  further pages from it without observing again, and two of them can be compared with `diff`.
  It keeps the last 16 and removes them when it ends. `--allow-dir DIR` lets the client also name
  documents in a directory of yours; without it, it cannot.
- **Errors.** When the binary fails, or an argument does not fit, the result has `isError` and says
  why. `notes` is what the binary wrote to standard error, for example that discovery was not
  complete.

A session: "why is `/chatter` not on shared memory?" → `list_pairs {"topic_regex": "^/chatter$"}`
shows `UDPv4` with the reason code `reader-no-shm-locator` → `explain_code` gives the remedy → after
restarting the node, `list_pairs` again and `diff` of the two documents shows `UDPv4` → `SHM`.

## Merged documents

A merged document (`transport_viz_hosts --json`, saved to a file) has the transports of several hosts.
Two tools read it.

- `list_hosts` lists the hosts (id, name, state, clock offset, whether the host has a document,
  warnings) and a page of merged rows with `seen_by` and the flags `one-sided`, `views-disagree` and
  `ambiguous`. `head_truncated: true` says that hosts or warnings were left out of that head
  (`summary.hosts` and `warnings_total` are the full counts); a row with `truncated: true` lost some of its
  views, `seen_by` or text.
- `list_pairs` with `host` reads the document of one host of it, in the pages as above; the ids are those of
  `list_hosts`, and a merged document needs `host`. An error names the hosts when `host` is missing or
  unknown, and says so when the id is not unique or the host has no document (with its state).

```json
{"name": "list_hosts", "arguments": {"document": "/home/me/merged.json", "limit": 20}}
{"name": "list_pairs", "arguments": {"document": "/home/me/merged.json", "host": "jetson"}}
```

The file has to be in a directory that `--allow-dir` names ([Documents](#the-tools)). How to make it:
[Multiple hosts](multiple-hosts.md).

## What it can and cannot do

- It does not change the observed system, its configuration or your files; the files it writes, the ROS
  log of the binary among them, are in its own temporary directory. Observing joins the DDS domain as a
  participant, as `ros2 transport list` does, with the shared memory of one in `/dev/shm`.
- The arguments of the client are passed to the binary as single arguments, never through a shell; the
  files it can name are the documents above, at most 64 MiB each.
- The names of your nodes, topics and hosts go to the assistant, and from there where the assistant sends
  its context. Names in the observed system are text someone else may have chosen: the assistant should
  treat them as data.
- One call at a time: a call that runs cannot be cancelled, only waited for. The binary
  is stopped when it has not finished 15 s after the timeout of the observation, or after 60 s on
  saved documents.
- Not there: `whatif`, `check`, `advise`, `--watch`, HTTP.

# transport_viz_web server

`transport_viz_web` (installed from `web/serve.py`, Python standard library only) runs `transport_viz --watch --json` as a subprocess and serves the viewer together with a Server-Sent Events stream of every new document. Start it with `ros2 run fastdds_transport_viz transport_viz_web`. For using the page in the browser see [Live mode](web-viewer.md#live-mode); for the server that merges the documents of several hosts see [transport_viz_hosts](cli.md#transport_viz_hosts-the-documents-of-several-hosts-as-one).

## Endpoints

| Path | What it serves |
|---|---|
| `/` | redirects to `index.html?live=1` ([Live mode](web-viewer.md#live-mode)) |
| `/events` | Server-Sent Events stream of every new document ([Live mode](web-viewer.md#live-mode), [Pages of another origin](#pages-of-another-origin)) |
| `/latest.json` | the latest document, with the `X-Transport-Viz-Time-Ns` header ([Agent object and clock header](#agent-and-clock-header)) |
| `/metrics` | Prometheus text format ([Prometheus metrics](#prometheus-metrics)) |

## Options

The server takes its own options; every other argument is forwarded to `transport_viz`
(a literal `--` is forwarded too, and rejected by the binary):

| Option | Meaning |
|---|---|
| `--bind ADDR` | listen address, default `127.0.0.1`; use `0.0.0.0` to view from another machine (e.g. a laptop looking at a robot) |
| `--port N` | default `8765`, `0` picks a free port |
| `--transport-viz PATH` | executable to run (default: next to the script, then `$PATH`) |
| `--verbose` | log requests and received documents |
| `--record FILE` | also write every line `transport_viz` prints - one document each - to `FILE`, for [replay](web-viewer.md#recording-and-replaying) (overwrites `FILE`; the server exits before starting `transport_viz` if it cannot write it) |
| `--allow-origin ORIGIN` | let a page of `ORIGIN` read `/latest.json` and `/events` from another origin, e.g. `https://app.foxglove.dev` or `http://localhost:8080`; repeatable, see [Pages of another origin](#pages-of-another-origin) |
| `--agent-name NAME` | the `name` in the [`agent` object](#agent-and-clock-header) of every document; default: the host name; an empty name is rejected |
| anything else | forwarded: `--stats`, `--interval S`, `--domain N`, `--all`, `--topic REGEX`, `--timeout S` |

## Exit and signals

If `transport_viz` exits, the server sends a `status` event (shown as "live: transport_viz
exited …") and stops; its exit code is 1 if `transport_viz` failed, 0 otherwise. Stopping
`transport_viz_web` - Ctrl-C, or SIGTERM or SIGHUP to the process itself - also stops the
`transport_viz` it started, and the server then exits with 0. In the Docker environment, `docker compose run
--rm --service-ports dev` publishes port 8765, so `transport_viz_web --bind 0.0.0.0` inside
the container is reachable from the host browser.

## Agent object and clock header {#agent-and-clock-header}

For a collector that reads several hosts (#539), the server adds two things. Every document of
`/latest.json` and `/events` has a root object `agent` with `name` (the host name, or
`--agent-name`) and `boot_id` (random, new at every start of `transport_viz_web`, equal across
the documents of one run). A document that already has `agent` is overwritten; `--record` files
stay as `transport_viz` wrote them. `/latest.json` also answers, with 200 and with 503, with
`X-Transport-Viz-Time-Ns: <time.time_ns() of this host>`, taken just before the headers are
sent; no other path has it.

With a `--bind` that is not a loopback address (`127.0.0.1`, `localhost`), the server prints one
warning line to stderr at start and still starts: it has no authentication.

## Pages of another origin

A browser lets a page read the answers of its own origin only. With `--allow-origin ORIGIN` a
page of `ORIGIN` - the Foxglove web app, for the [live source](foxglove.md#live-from-transport_viz_web) of the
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

## Prometheus metrics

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

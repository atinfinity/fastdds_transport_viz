# Multi-host design

**Status:** Proposal — tracks [#539](https://github.com/atinfinity/fastdds_transport_viz/issues/539).

How to show the transports of several hosts in one place, for example a PC and a Jetson on
the same domain. Nothing here is built yet. Every statement about the tool as it is today
links to the page or the source that backs it. Every statement about the future is a
proposal and can change in review.

The design rests on a few premises about Fast DDS that no one has checked on real
hardware. They are listed in [Phases](#phases). Phase P0 checks them on a PC and a Jetson
before any code is written. If P0 shows that a premise is false, this page changes first.

## Goal and non-goals

Goal: one view of the pairs of a domain whose nodes run on more than one host. The view
keeps what each host can see for itself (`/dev/shm`, IPC namespaces, kernel counters) and
says plainly when two hosts disagree or when only one host sees a pair.

Non-goals:

- No change to how a single host is analysed. `transport_viz` stays as it is.
- No new runtime dependency. The aggregator uses the Python standard library only, like
  `transport_viz_web` ([architecture.md](architecture.md#web-viewer-and-live-mode)).
- No clock synchronisation. The design does not assume PTP or NTP.
- No DDS Security (SROS2). It is [not supported today](limitations.md) and stays out of
  scope ([#49](https://github.com/atinfinity/fastdds_transport_viz/issues/49)).
- No TLS. Use an SSH tunnel or a VPN.

## What is local today

The tool sees the network through discovery, but it sees the host only through its own
operating system. Today it is meant to run where the nodes run
([Limitations](limitations.md): same domain, same environment, same network and IPC
namespace).

| Part of the document | Where it comes from | Other hosts |
|----------------------|---------------------|-------------|
| Endpoints, locators, QoS | Fast DDS discovery | Visible, if discovery reaches the tool |
| `host_id` | First 4 bytes of the tool's own GUID prefix (`src/fastdds_transport_viz/src/discovery_observer.cpp`, lines 582-585) | Other hosts carry their own `host_id` |
| Host name, process | `--stats` (`PHYSICAL_DATA` topic), see [Hosts and addresses](how-it-works.md#hosts-and-addresses) | Visible with `--stats` |
| `shm` (shared memory) | The `/dev/shm` of the tool's host | Empty for endpoints of other hosts (`src/fastdds_transport_viz/include/fastdds_transport_viz/model.hpp`, line 126) |
| `host` (kernel counters) | `/proc` of the tool's network namespace | Not available |
| `LATENCY` | Fast DDS statistics | Includes the clock offset, see [Limitations](limitations.md) |

Facts about the document that matter for this design:

- `host_id` is a 16-bit hash of the IPv4 addresses of the running interfaces (Fast DDS
  2.14.6 and 3.6.2 at least). It is not a host name and not a machine id. Two hosts can
  collide, which the tool reports as `host-id-match-but-ip-differs`. See
  [Hosts and addresses](how-it-works.md#hosts-and-addresses).
- Two endpoints count as "on the same host" only when their `host_id` is equal
  (`src/fastdds_transport_viz/src/decision.cpp`, lines 274-279 and 617-620).
- The tool's own participants are in the document. `participants[]` lists them with
  `own: true`, `host_id` and `metatraffic_locators`
  (`src/fastdds_transport_viz/src/main.cpp`, lines 1192, 1225 and 1398;
  `src/fastdds_transport_viz/src/render_json.cpp`, lines 378-391). `own_participants` is
  only a count used by the discovery load numbers, not a statement about the whole document.
  So an agent already tells an aggregator which addresses its own host uses.
- The JSON root has `schema_version: 1`, `observed_at`, `observed_at_ns` and
  `local_host_id` (`src/fastdds_transport_viz/src/render_json.cpp`, lines 236-245). The
  schema rule is: keys may be added freely, a breaking change bumps `schema_version`
  (`schema/transport_viz.schema.json`).
- `transport_viz_web` runs `transport_viz --watch --json` as one subprocess and serves
  `/latest.json`, `/events` (Server-Sent Events) and `/metrics`
  (`src/fastdds_transport_viz/web/serve.py`, lines 1-34). It listens on `127.0.0.1:8765` by
  default, has no authentication, and `--allow-origin` enables CORS for `/latest.json` and
  `/events` only, by exact match (`serve.py`, lines 226 and 465). See also
  [Live mode](web-viewer.md#live-mode) and
  [Pages of another origin](web-viewer.md#pages-of-another-origin).
- `--publish` sends each frame as a `std_msgs/msg/String` on `/transport_viz/document`
  (reliable, keep last 1, volatile). It works with `--watch` only
  (`src/fastdds_transport_viz/src/main.cpp`, lines 354-359 and 1990-1997).

## Overview

One agent per host. One aggregator that pulls from the agents. The viewer and the CLI talk
to the aggregator only.

```
 host A (PC)                 host B (Jetson)            host C
+------------------+        +------------------+       +------------------+
| transport_viz_web|        | transport_viz_web|       | transport_viz_web|
|  (agent)         |        |  (agent)         |       |  (agent)         |
| /latest.json     |        | /latest.json     |       | /latest.json     |
| /events          |        | /events          |       | /events          |
+--------^---------+        +--------^---------+       +--------^---------+
         |  HTTP GET (pull)         |                          |
         +-----------+--------------+--------------------------+
                     |
             +-------v--------+
             | transport_viz_ |   merges the latest document of each agent
             | hosts          |   (name is provisional)
             | (aggregator)   |
             +---+--------+---+
                 |        |
     /merged.json  /merged/events          --json, text table
                 |        |
          web viewer    CLI / rqt / Foxglove / MCP
```

The aggregator can run on any of the hosts or on a laptop. Agents never talk to each other.

## Agent per host

Decision: each host runs `transport_viz_web` as it is. There is no new agent mode.
Reasons: `/latest.json`, `/events` and `--bind` already exist, and `schema_version` 1 is
not touched.

Three additions, all additive:

| Addition | What it is | Why |
|----------|------------|-----|
| Response header `X-Transport-Viz-Time-Ns` | The agent's wall-clock time when it answers, in nanoseconds | Lets the aggregator estimate the clock offset, see [Time and clock skew](#time-and-clock-skew) |
| `agent` object at the document root | `{ "name": "...", "boot_id": "..." }` | A stable display name, and a value that changes when the agent restarts |
| `--token-file FILE` (optional) | Bearer token for the agent's HTTP endpoints | See [Security](#security) |

`agent.name` defaults to the host name and can be set with `--agent-name`. The agent stays
read-only.

## Aggregation

Decision: pull over HTTP, in a new Python executable (provisional name
`transport_viz_hosts`, standard-library `urllib` only).

- It takes `--agent URL` more than once.
- It subscribes to `/events` of each agent and also fetches `/latest.json` on a timer. The
  timed fetch is what gives a round-trip time for the clock estimate.
- It keeps the newest document of each agent and merges them.

Why not DDS: the agents may run different distributions (Humble, Jazzy, Lyrical) and the
point of the tool is to find out when discovery does not work. An aggregator that needs
discovery to work would fail in exactly the cases it is meant for. HTTP needs only a
route between the aggregator and each agent. No new runtime dependency is added.

## Host identity

Decision: the key of a host is the **agent**, that is the URL that was given to the
aggregator. The display name is `agent.name`. Because names can repeat (cloned images), the
aggregator also derives a unique **agent id** from the key and uses it wherever a host is
named in a route or a list (`/hosts/<id>/latest.json`, `seen_by`). The id is the name when
it is unique among the agents. If two agents share a name, each id is the name plus a
suffix, `-` and the first 6 hex digits of the SHA-256 of the URL (for example
`jetson-3fa9c1`). The page shows the id, with the URL on hover, so duplicates are told
apart, and the aggregator logs a warning naming both URLs. The id is not stable if a name changes from unique to duplicate; `key` is the stable
identifier. `host_id` is not a key, because it is a
16-bit hash that collides
([host-id-match-but-ip-differs](how-it-works.md#hosts-and-addresses),
[#477](https://github.com/atinfinity/fastdds_transport_viz/issues/477),
[#482](https://github.com/atinfinity/fastdds_transport_viz/issues/482)).

A participant belongs to the agent whose document says `host_id == local_host_id` for it
(the tool already computes this as `on_tool_host`, `main.cpp`, lines 1283-1296).

| Claims for a participant | Result |
|--------------------------|--------|
| Exactly one agent | Assigned to that agent |
| More than one agent | Warning `host-id-collision`, owner is `ambiguous`; its pairs are not merged and each agent's view is shown side by side |
| No agent | Shown as seen from other hosts only (`seen_by` lists who) |

The aggregator never picks one side silently. Whether "show side by side" is enough, or the
aggregator should settle it by comparing IP addresses, is an open question. Matching by
locator can use the `metatraffic_locators` of the agent's own participant (`own: true`) in
its document, so `agent` needs no addition for it. P0 checks on real hosts that these
locators carry the addresses the other hosts see.

## Merging pairs

The key of a pair is `(domain, writer GUID, reader GUID)`.

| Case | Rule |
|------|------|
| Writer and reader on the same host | The agent of that host is the authority. Only it can see its `/dev/shm` and IPC namespaces. |
| Writer and reader on different hosts | Take the sender's facts from the writer's agent and the receiver's facts from the reader's agent. If the two verdicts differ, keep both and mark the pair `views-disagree`. |
| Only one agent sees the pair | Keep it, with `seen_by` naming that agent ([#397](https://github.com/atinfinity/fastdds_transport_viz/issues/397)). |
| `shm` and `host` (kernel counters) | Never merged. Kept per host. |

Why no vote or overwrite: the evidence is local. A majority or a "latest wins" rule would
hide the case where two hosts see different things, and that is often the bug.

## Time and clock skew

No PTP is assumed. Clocks of the hosts can differ by milliseconds or more
([Limitations](limitations.md): `LATENCY` across hosts includes the clock offset; see also
`latency-clock-skew-suspected` in [How it works](how-it-works.md)).

Alignment. The aggregator orders documents by its own monotonic receive time. For each
agent it uses the newest document. A document older than 3 x the agent's interval is shown
as `stale`. The aggregator takes the interval from the gaps between the `observed_at_ns`
values of consecutive documents of that agent (the agent's `--interval` is in neither the
document nor a header). Until two documents have arrived, no `stale` is shown.

Clock offset. For each GET the aggregator reads `T` from `X-Transport-Viz-Time-Ns` (the
agent's wall clock) and records two clocks of its own: `w0` and `w1`, the wall clock
(`time_ns`) at send and at receive, and `m0` and `m1`, the monotonic clock at the same two
moments. The round trip comes from the monotonic clock, so a step of the wall clock during
the request does not change it; only the midpoint is compared with `T`:

```
rtt    = m1 - m0
offset = T - (w0 + w1) / 2        # agent clock minus aggregator clock
error  = +/- rtt / 2
```

The page shows `offset +/- error` per host. It does not use the offset to correct
`LATENCY` of cross-host pairs. It shows the estimate next to the value. On Wi-Fi the
error is in milliseconds, and a corrected number would look more exact than it is.

## Security

An agent exposes the host name, process names, process ids and topic names of its host.
Anyone who can reach the port can read them.

- The default bind stays `127.0.0.1`
  ([web-viewer.md](web-viewer.md#live-mode), `serve.py`, line 465). For several hosts, use
  `--bind` with the IP of one interface, or an SSH tunnel.
- `--token-file` (optional) turns on a Bearer token, checked with `hmac.compare_digest`.
- A non-loopback bind without a token prints a warning at start. It does not refuse to
  start, so users of `--bind 0.0.0.0` today are not broken.
- No TLS. Tunnel or VPN.
- The browser talks to the aggregator only, so agents need no `--allow-origin`. CORS
  behaviour does not change.
- Agents are read-only and change nothing on the host.
- SROS2 is out of scope. The view shows only what the agent could see.

## UI (web viewer, CLI)

Web viewer. The existing nesting host > IPC namespace > process
([#254](https://github.com/atinfinity/fastdds_transport_viz/issues/254),
`web/model.js`, `buildModel`) gets the agent id at the top. Each host gets a status band
(connected, stale, estimated clock offset). New badges: `seen_by`, `views-disagree`,
`ambiguous`.

CLI. `transport_viz_hosts --json` and a text table with a host column. The C++
`transport_viz` is not changed.

## The merged document and its version

The merged document is a different kind of document, so it has its own version
`merged_schema_version: 1` and its own schema file. It is served at `/merged.json` and
`/merged/events`. Each agent's own document is embedded unchanged in
`hosts[].document` and also served at `/hosts/<id>/latest.json`, so rqt, Foxglove and the
MCP server can use it as it is.

```json
{
  "merged_schema_version": 1,
  "observed_at_ns": 1760000000000000000,
  "hosts": [
    {
      "key": "http://192.0.2.10:8765",
      "id": "pc",
      "name": "pc",
      "state": "connected",
      "clock": { "offset_ns": 1200000, "error_ns": 400000 },
      "document": { "schema_version": 1, "local_host_id": "010fa1b2" }
    },
    {
      "key": "http://192.0.2.20:8765",
      "id": "jetson",
      "name": "jetson",
      "state": "stale",
      "document": { "schema_version": 1, "local_host_id": "010fc3d4" }
    }
  ],
  "pairs": [
    {
      "domain": 0,
      "writer": "01.0f.a1.b2.00.00.00.01.00.00.00.01|00.00.14.03",
      "reader": "01.0f.c3.d4.00.00.00.02.00.00.00.01|00.00.14.04",
      "seen_by": ["pc", "jetson"],
      "flags": ["views-disagree"]
    }
  ]
}
```

The values are made up. `seen_by` holds agent ids. A GUID is `prefix|entity`. The exact keys
are for P2 to settle.

Rules. Only `schema_version` 1 is accepted from an agent. A host with another version is
shown as `incompatible`. The rule for the merged document is the same as today: keys may
be added freely, and a breaking change bumps the version.

## Phases

Each phase becomes one issue after review.

| Phase | Content |
|-------|---------|
| P0 | On a PC and a Jetson, check the premises: that the writer and reader GUIDs match at both ends, what the view looks like when `host_id` collides, what the view looks like when only one side's discovery works, and how accurate the time header is. **These premises are unverified today.** They come from the docs and from reading the source. The Fast DDS derivation of `host_id` was not checked in its source. |
| P1 | The three additions to the agent. |
| P2 | Merge library, `transport_viz_hosts --json`, the schema, tests from recorded fixtures. |
| P3 | Web viewer. |
| P4 | rqt, Foxglove and MCP; user guide with Japanese translation; verification log on three distributions. |

## Alternatives considered

| Alternative | Why not |
|-------------|---------|
| Aggregate over the `--publish` ROS topic | It needs discovery to work between the hosts, which is what fails in cases like [#397](https://github.com/atinfinity/fastdds_transport_viz/issues/397). It puts a large `String` into the domain that is being observed. It gives no round trip, so clock skew cannot be estimated. |
| HTTP client inside the C++ CLI | Needs a new runtime dependency such as libcurl. |
| `host_id` as the key | It is a 16-bit hash and collides. |
| Correct `LATENCY` with the estimated offset | The error of the estimate is as large as the value on Wi-Fi. |
| Merged document as a superset of `schema_version` 1 | Mixes two kinds of document under one version number. |

## Open questions

For the maintainer:

1. Should the aggregator be a new executable (`transport_viz_hosts`), or an option of
   `transport_viz_web` such as `--agent URL`? What should it be called?
2. Should `--token-file` be in P1, or only the warning for a non-loopback bind?
3. Is a separate schema (`merged_schema_version`) right? A superset of `schema_version` 1 was
   rejected.
4. Is host name a good default for `agent.name`? Cloned Jetson images can share a name.
   A duplicate gets a warning, and the agent ids get a URL-hash suffix (see
   [Host identity](#host-identity)).
5. When `host_id` collides, is "do not merge, show side by side" enough, or should the
   design go on to resolve it by matching the locators of each agent's own participant
   against IP addresses? P0 checks the locators on real hosts.
6. Does the C++ CLI need a multi-host view? If so, the HTTP client dependency needs
   approval.

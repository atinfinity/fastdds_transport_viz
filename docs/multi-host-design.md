# Multi-host design

**Status:** P0 done (PC + Jetson, main@7d8c684), P1 done ([#552](https://github.com/atinfinity/fastdds_transport_viz/issues/552)), P2 done ([#556](https://github.com/atinfinity/fastdds_transport_viz/issues/556)), P3 done ([#558](https://github.com/atinfinity/fastdds_transport_viz/issues/558)), P4 done ([#587](https://github.com/atinfinity/fastdds_transport_viz/issues/587)) — tracks [#539](https://github.com/atinfinity/fastdds_transport_viz/issues/539).

How to show the transports of several hosts in one place, for example a PC and a Jetson on
the same domain. Phases P0 to P4 are built (see Phases).
Every statement about the tool as it is today links to the page or the source that backs
it. Every statement about what is not built yet is a proposal and can change in review.

The design rests on a few premises about Fast DDS. Phase P0 checked them on a PC and a
Jetson Orin NX before any code was written; the results are in the
[P0 comment on #539](https://github.com/atinfinity/fastdds_transport_viz/issues/539#issuecomment-7640315883) and are summarised in [Phases](#phases). Two premises turned out
false or only partly true, and this page has been changed to match.

## Goal and non-goals

Goal: one view of the pairs of a domain whose nodes run on more than one host. The view
keeps what each host can see for itself (`/dev/shm`, IPC namespaces, kernel counters) and
says plainly when two hosts disagree or when only one host sees a pair.

Non-goals:

- No change to how a single host is analysed. `transport_viz` stays as it is.
- No new runtime dependency. The aggregator uses the Python standard library only, like
  `transport_viz_web` ([architecture.md](architecture.md#web-viewer-and-live-mode)).
- No clock synchronisation. The design does not assume PTP or NTP.
- No DDS Security (SROS2) between the hosts' agents. An agent observes a secured graph as the
  tool does ([Limitations](limitations.md)); the rest stays out of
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
| `host_id` | First 4 bytes of the tool's own GUID prefix (`src/fastdds_transport_viz/src/discovery_observer.cpp`, lines 582-585). How Fast DDS derives it is not verified: P0 could not reproduce it from the interface addresses | Other hosts carry their own `host_id` |
| Host name, process | `--stats` (`PHYSICAL_DATA` topic), see [Hosts and addresses](how-it-works.md#hosts-and-addresses) | Visible with `--stats` |
| `shm` (shared memory) | The `/dev/shm` of the tool's host | Empty for endpoints of other hosts (`src/fastdds_transport_viz/include/fastdds_transport_viz/model.hpp`, line 126) |
| `host` (kernel counters) | `/proc` of the tool's network namespace | Not available |
| `LATENCY` | Fast DDS statistics | Includes the clock offset, see [Limitations](limitations.md) |

Facts about the document that matter for this design:

- `host_id` is a 16-bit value taken from the GUID prefix. It is not a host name and not a
  machine id. Two hosts can collide, which the tool reports as
  `host-id-match-but-ip-differs`. How Fast DDS derives it is in
  [Where the host part comes from](#where-the-host-part-comes-from). See also
  [Hosts and addresses](how-it-works.md#hosts-and-addresses).
- Two endpoints count as "on the same host" only when their `host_id` is equal
  (`src/fastdds_transport_viz/src/decision.cpp`, lines 274-279 and 617-620).
- The tool's own participants are in the document. `participants[]` lists them with
  `own: true`, `host_id` and `metatraffic_locators`
  (`src/fastdds_transport_viz/src/main.cpp`, lines 1192, 1225 and 1398;
  `src/fastdds_transport_viz/src/render_json.cpp`, lines 378-391). `own_participants` is
  only a count used by the discovery load numbers, not a statement about the whole document.
  In its own document, every local participant has only `127.0.0.1`, or
  none, in `metatraffic_locators` (P0). The real addresses of a host appear only in the documents of
  the other hosts.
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
  [Pages of another origin](server.md#pages-of-another-origin).
- `--publish` sends each frame as a `std_msgs/msg/String` on `/transport_viz/document`
  (reliable, keep last 1, volatile). It works with `--watch` only
  (`src/fastdds_transport_viz/src/main.cpp`, lines 354-359 and 1990-1997).

## Overview

One agent per host. One aggregator that pulls from the agents. The viewer and the CLI talk
to the aggregator only.

<!-- keep in sync with the text below -->
```mermaid
flowchart TB
    subgraph HA["host A (PC)"]
        AA["transport_viz_web (agent)<br/>/latest.json<br/>/events"]
    end
    subgraph HB["host B (Jetson)"]
        AB["transport_viz_web (agent)<br/>/latest.json<br/>/events"]
    end
    subgraph HC["host C"]
        AC["transport_viz_web (agent)<br/>/latest.json<br/>/events"]
    end
    AGG["transport_viz_hosts (aggregator)<br/>merges the latest document of each agent"]
    VIEW["web viewer"]
    CLI["CLI / rqt / Foxglove / MCP"]
    AA -->|"pulled by HTTP GET"| AGG
    AB -->|"pulled by HTTP GET"| AGG
    AC -->|"pulled by HTTP GET"| AGG
    AGG -->|"/merged.json, /merged/events"| VIEW
    AGG -->|"--json, text table"| CLI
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
| `agent` object at the document root | `{ "name": "...", "boot_id": "..." }`. `boot_id` is a random value made at each start of the agent process. It is not the OS boot id | A display name, and a value that changes when the agent restarts |
| Warning for a non-loopback `--bind` | One line on stderr at start; the server still starts | See [Security](#security). P1 |

`agent.name` defaults to the host name and can be set with `--agent-name`. The agent stays
read-only. The agent does not report its own addresses, because its own document cannot
tell them (P0). `--token-file` (a Bearer token) is not part of P1; it is for a later phase.
A file written with `--record` does not get `agent`: it keeps the document as `transport_viz`
produced it.

## Aggregation

Decision: pull over HTTP, in a new Python executable (`transport_viz_hosts`, standard-library `http.client` only).

- It takes `--agent URL` more than once.
- With `--json` (P2) it runs once: for each agent it opens one connection, fetches
  `/latest.json` `--samples` times (16 by default), keeps the sample with the smallest
  round-trip time, prints one merged document and exits. Agents are fetched in parallel.
  Only `http://` URLs are accepted.
- Without `--json` it stays up as the resident mode (P3, server part implemented). One thread
  per agent fetches `/latest.json` every `--poll` seconds (1 by default) over a keep-alive
  connection, and one thread merges when a document changed or once a second. It does not
  subscribe to the agents' `/events`: the poll also yields the clock samples. It serves the
  merge over HTTP on `--bind` / `--port` (127.0.0.1:8766 by default):

  | Route | Content |
  |-------|---------|
  | `/merged.json` | The latest merged document (503 before the first merge). |
  | `/merged/events` | Server-Sent Events; a merged document is pushed only when it changed apart from `observed_at_ns`. |
  | `/hosts/<id>/latest.json` | The document of one agent, unchanged (404 for an unknown id, 503 before its first document). |
  | `/hosts/<id>/events` | Server-Sent Events of that same document: sent on connect, then only when that agent's document changed (404 for an unknown id). When the agent turns `stale` or `unreachable`, a `status` event `{state, message}` is sent once and the stream stays open (a new subscriber gets it first); when it is back, a `document` event follows. `ended` means the server stopped. The route is 404 until the first successful poll of that agent after the server starts, so clients retry. |

  Everything else answers 404. There is no authentication; a non-loopback `--bind` prints a
  warning. SIGINT, SIGTERM and SIGHUP stop it with status 0.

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
16-bit value that collides
([host-id-match-but-ip-differs](how-it-works.md#hosts-and-addresses),
[#477](https://github.com/atinfinity/fastdds_transport_viz/issues/477),
[#482](https://github.com/atinfinity/fastdds_transport_viz/issues/482)).

A participant belongs to the agent whose document says `host_id == local_host_id` for it
(the tool already computes this as `on_tool_host`, `main.cpp`, lines 1283-1296).

The claim is made per participant (GUID prefix), document by document. `claimed_by` lists
the agents that claim it and `seen_by` the agents whose document contains it, both in
`--agent` order. The `host_id` of a claimed participant is the one its agent gives: with
DDS Security, an agent on another host may have made its own from the addresses
([Hosts under DDS Security](how-it-works.md#hosts-under-dds-security)).

| Claims for a participant | Result |
|--------------------------|--------|
| Exactly one agent | `assigned`: `owner` is that agent |
| More than one agent | `ambiguous`: root warning `host-id-collision`, `owner` is null. A pair of it stays one pair, has no authority, and the `views` of all agents are listed side by side. Two agents on one host (P0: two host-network containers) also land here; they are told apart by agent id |
| No agent | `unclaimed`: `owner` is null. This does not mean "another host": it can be a process of the same host that started under another set of addresses (see [Where the host part comes from](#where-the-host-part-comes-from)). The merge never concludes "another host" from a `host_id` mismatch |

Agents that share a `local_host_id` (including the shared `7f01` of hosts without a
non-loopback IPv4 address) make only the participants that both of them see `ambiguous`.
A participant that only one of them sees is `assigned` to it.

The aggregator never picks one side silently. Matching by address is not used to decide
an owner, in P2 or by default later. P0 (b) has two agents on one host with the same
addresses, so there is nothing to tell them apart. An agent's own document has only
`127.0.0.1`, so it would need a third agent and a URL that is not a tunnel. Bridge
addresses such as `docker0` repeat across hosts and would match wrongly. The addresses stay
in `hosts[].document`; a viewer reads them from the peer documents and the merged document
does not copy them.

### Where the host part comes from

Read from the source of Fast DDS v2.14.4, v2.14.8, v3.1.0 and v3.6.3 (P1). Nothing here was
run or measured; the points under "Not verified" are not confirmed.

Read from source:

- The GUID prefix is the vendor id (`01 0f`), then 2 bytes of host id as the low byte and
  the high byte of a 16-bit value, then the rest
  ([GuidUtils.hpp, v2.14.4](https://github.com/eProsima/Fast-DDS/blob/v2.14.4/src/cpp/rtps/common/GuidUtils.hpp#L88-L120),
  [v3.1.0](https://github.com/eProsima/Fast-DDS/blob/v3.1.0/src/cpp/rtps/common/GuidUtils.hpp#L93-L95)).
- The 16-bit value is computed once per process, at start-up, from the IPv4 addresses of the
  host
  ([Host.hpp, v2.14.4](https://github.com/eProsima/Fast-DDS/blob/v2.14.4/src/cpp/utils/Host.hpp#L63-L104),
  [v3.1.0](https://github.com/eProsima/Fast-DDS/blob/v3.1.0/src/cpp/utils/Host.hpp#L62-L103),
  [v3.6.3](https://github.com/eProsima/Fast-DDS/blob/v3.6.3/src/cpp/utils/Host.hpp#L70-L111)).
  The logic is the same in all four versions; v2.14.4 and v2.14.8 are identical.
- Inputs: the addresses from `getifaddrs()`, in its order, only `AF_INET` on interfaces
  that are `IFF_RUNNING`, without loopback (`127.x`) and without duplicates. Each address is
  fed to MD5 as a 16-byte locator address (12 zero bytes, then the 4 IPv4 bytes), not as 4
  bytes.
- Hash and fold: MD5 over those addresses, then the 16-byte digest is read as 8 big-endian
  16-bit words and XORed into one `uint16`. The first prefix byte of the host part is the
  XOR of the digest bytes at indices 1, 3, …, 15 (0-based) and the second is the XOR of the ones at indices 0, 2, …, 14,
  so the byte order is swapped compared with a plain XOR of the digest.
- With no non-loopback IPv4 address, the value is the same on every such host
  (`7f 01`).
- `/etc/machine-id` is not part of the GUID. From 3.2.0 on (checked in v3.6.3), Fast DDS
  reads a machine id (the first 32 characters of `/etc/machine-id` on Linux, the platform
  UUID on macOS, the registry on Windows;
  [Host.cpp](https://github.com/eProsima/Fast-DDS/blob/v3.6.3/src/cpp/utils/Host.cpp#L36-L80))
  and advertises it as a separate parameter in discovery. `is_from_this_host` uses it when
  it is present and falls back to the GUID host part when it is not. v3.0.2 and v3.1.3 have
  no machine id.

What this means:

- 2 bytes are 65536 values, so two hosts can share one by chance (about N^2 / 131072 for N
  hosts). Hosts without a non-loopback IPv4 address always share one.
- A host can have more than one value: the value follows the set and order of addresses at
  the time the process started. A DHCP change, `docker0` or a VPN coming up, or starting
  before Wi-Fi connects gives a different value to processes on one host.
- A container with host networking gets the host's value. A bridged container is computed
  from its own address and gets another one.
- A cloned image gets different values when the IP differs. But from 3.2.0 on, equal
  machine ids make `is_from_this_host` true for two different hosts.
- The tool copies the first 4 bytes of the prefix (`HostId`, `model.hpp`,
  `discovery_observer.cpp`). It does not recompute the hash and does not read the machine id,
  so on 3.2+ its idea of "same host" can differ from Fast DDS's.

Not verified:

- Why P0 could not reproduce the value with MD5 or XOR. Candidates, none tested: the
  addresses were hashed as 4 bytes instead of 16; the byte order of the result was not
  swapped; the interface order or set differed from `getifaddrs()` at start-up (virtual
  interfaces, a changed IP); loopback or non-running interfaces were included.
- The 2.14 comparison of two prefixes (`is_from_this_host`) was read only at the wrapper
  (`Guid.h`), not the comparison itself.
- What the callers of `ParticipantProxyData::is_from_this_host` filter out, and the
  address lookup on Windows and macOS.

## Merging pairs

The key of a pair is `(domain, writer GUID, reader GUID)`.

| Case | Rule |
|------|------|
| Writer and reader on the same host | "Same host" means both ends are `assigned` to the same agent. That agent is the authority, because only it can see its `/dev/shm` and IPC namespaces, and its view is the answer; the views of the other agents are not compared. Another agent may report another transport for such a pair (for example `SHM` on the owner and `UDPv4` on the other host), which is expected. |
| Writer and reader on different hosts | Take the sender's facts from the writer's agent and the receiver's facts from the reader's agent (the two agents that own the ends). If the two verdicts differ, keep both and mark the pair `views-disagree`. If an end has no owner (`unclaimed` or `ambiguous`), there is no authority and the views of all agents are compared. `ambiguous` marks a pair with an `ambiguous` end. |
| Only one agent sees the pair | Keep it, with `seen_by` naming that agent ([#397](https://github.com/atinfinity/fastdds_transport_viz/issues/397)), and the flag `one-sided`. There are two exceptions: no flag when both ends are `assigned` to that agent, and no flag when the aggregator has only one agent for the domain (otherwise every pair of a single-agent run would be flagged). A pair with a third host that has no agent is flagged. A one-sided pair is never shown as working, even when its verdict is a transport: in P0 (c) one side had `LOCALHOST` discovery, judged `UDPv4`, and no sample arrived. |
| `shm` and `host` (kernel counters) | Never merged. Kept per host. |

Why no vote or overwrite: the evidence is local. A majority or a "latest wins" rule would
hide the case where two hosts see different things, and that is often the bug.

## Time and clock skew

No PTP is assumed. Clocks of the hosts can differ by milliseconds or more
([Limitations](limitations.md): `LATENCY` across hosts includes the clock offset; see also
`latency-clock-skew-suspected` in [How it works](how-it-works.md)).

Alignment. The aggregator orders documents by its own monotonic receive time. For each
agent it uses the newest document. In the resident mode (P3), when more than 3 x the agent's
interval of monotonic time has passed since its last new document, the host is no longer
`connected`: it is `stale` if the last GET succeeded (the old document is kept) and
`unreachable` if it failed (the document is dropped and `error` is set). Failed GETs within
that time change nothing. The aggregator takes the interval as the median of the last 8 gaps
between the `observed_at_ns` values of consecutive documents of that agent (the agent's
`--interval` is in neither the document nor a header). Until two documents have arrived, no
`stale` is shown, and a failed GET is `unreachable` at once. A new `boot_id` (agent restart)
drops only the interval history. The single run of P2 never sets `stale`.

Clock offset. For each GET the aggregator reads `T` from `X-Transport-Viz-Time-Ns` (the
agent's wall clock) and records two clocks of its own: `w0` and `w1`, the wall clock
(`time_ns`) at send and when the response headers arrive (the body transfer is not part of
the round trip), and `m0` and `m1`, the monotonic clock at the same two moments. The round trip comes from the monotonic clock, so a step of the wall clock during
the request does not change it; only the midpoint is compared with `T`:

```
rtt    = m1 - m0
offset = T - (w0 + w1) / 2        # agent clock minus aggregator clock
error  = +/- rtt / 2
```

One sample is not enough on Wi-Fi. P0 (RTT 4 to 200 ms): a single estimate was off by up
to about 100 ms, while the five lowest-RTT samples (3.6 to 6.5 ms) agreed within 1.5 ms. So
the aggregator does not use one estimate per GET. Of the last 16 periodic GETs (`--samples`;
the estimator of each agent lives across polls) it keeps the sample with the smallest RTT,
and shows the `rtt / 2` of that sample as the error.

The page shows `offset +/- error` per host. It does not use the offset to correct
`LATENCY` of cross-host pairs. It shows the estimate next to the value. On Wi-Fi the
error is in milliseconds, and a corrected number would look more exact than it is.

## Security

An agent exposes the host name, process names, process ids and topic names of its host.
Anyone who can reach the port can read them.

- The default bind stays `127.0.0.1`
  ([web-viewer.md](web-viewer.md#live-mode), `serve.py`, line 465). For several hosts, use
  `--bind` with the IP of one interface, or an SSH tunnel.
- `--token-file` (a Bearer token) is for a later phase. P1 has no authentication.
- A non-loopback bind prints a warning at start (P1). It does not refuse to
  start, so users of `--bind 0.0.0.0` today are not broken.
- No TLS. Tunnel or VPN.
- The browser talks to the aggregator only, so agents need no `--allow-origin`. CORS
  behaviour does not change.
- Agents are read-only and change nothing on the host.
- SROS2 is out of scope. The view shows only what the agent could see.

## UI (web viewer, CLI)

Web viewer. Done in [#558](https://github.com/atinfinity/fastdds_transport_viz/issues/558)
([Merged view](web-viewer.md#merged-view)). The merged document has its own Merged tab
(one row per pair, `seen_by` and the flags `views-disagree`, `one-sided`, `ambiguous`) and a
band with one chip per host (connected, stale, unreachable, estimated clock offset). A chip
shows that host's own document in the existing views, which keep the nesting host > IPC
namespace > process
([#254](https://github.com/atinfinity/fastdds_transport_viz/issues/254)).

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
      "local_host_id": "010fa1b2",
      "clock": { "offset_ns": 1200000, "error_ns": 400000, "rtt_ns": 800000, "samples": 16 },
      "document": { "schema_version": 1, "local_host_id": "010fa1b2" }
    },
    {
      "key": "http://192.0.2.20:8765",
      "id": "jetson",
      "name": "jetson",
      "state": "connected",
      "local_host_id": "010fc3d4",
      "document": { "schema_version": 1, "local_host_id": "010fc3d4" }
    }
  ],
  "participants": [
    {
      "guid_prefix": "01.0f.a1.b2.00.00.00.01.00.00.00.00",
      "host_id": "010fa1b2",
      "owner": "pc",
      "ownership": "assigned",
      "claimed_by": ["pc"],
      "seen_by": ["pc", "jetson"]
    }
  ],
  "pairs": [
    {
      "domain": 0,
      "writer": "01.0f.a1.b2.00.00.00.01.00.00.00.01|00.00.14.03",
      "reader": "01.0f.c3.d4.00.00.00.02.00.00.00.01|00.00.14.04",
      "topic": "/chatter",
      "seen_by": ["pc", "jetson"],
      "flags": [],
      "writer_owner": "pc",
      "reader_owner": "jetson",
      "authority": null,
      "views": [
        { "host": "pc", "transport": "UDPv4", "confidence": "certain", "problem_codes": ["different-host"] },
        { "host": "jetson", "transport": "UDPv4", "confidence": "certain", "problem_codes": ["different-host"] }
      ]
    }
  ],
  "warnings": []
}
```

The values are made up and the lists are cut short. `seen_by` and `claimed_by` hold agent ids
in the order of the `--agent` options; `hosts` follows the same order and the other lists
are sorted by key, so the output is the same for the same input. `flags` holds
`views-disagree`, `one-sided` and `ambiguous`. `authority` is the agent when both ends
are assigned to the same agent, and null otherwise. A warning is
`{ "code": "host-id-collision", "hosts": [...], "detail": "..." }`. `clock` is left out when
the agent sends no time header. A host that cannot be used has `state` `unreachable` or
`incompatible` and an `error`. A GUID is `prefix|entity`.

Rules. Only `schema_version` 1 is accepted from an agent. A host with another version is
shown as `incompatible`. The rule for the merged document is the same as today: keys may
be added freely, and a breaking change bumps the version.

## Phases

Each phase becomes one issue after review.

| Phase | Content |
|-------|---------|
| P0 | Done (PC + Jetson Orin NX, `main` at 7d8c684; [results](https://github.com/atinfinity/fastdds_transport_viz/issues/539#issuecomment-7640315883)). Pair GUIDs match at both ends. The agent's own participants show only `127.0.0.1`, so the agent does not report addresses. A pair seen by one side only is not working (`one-sided`). One time sample is not enough on Wi-Fi, so the lowest-RTT sample is kept. The derivation of `host_id` could not be reproduced, and a collision across hosts was not forced (P1 read the source, see [Host identity](#where-the-host-part-comes-from)). |
| P1 | The three additions to the agent: the time header, the `agent` object, and the warning for a non-loopback bind. The source of Fast DDS (2.14.x and 3.x) was read for how `host_id` is derived; the result is under Host identity. |
| P2 | Done in [#556](https://github.com/atinfinity/fastdds_transport_viz/issues/556). Merge library, `transport_viz_hosts --json`, the schema, tests from recorded fixtures (selected P0 documents become fixtures). Includes the `one-sided` flag, the lowest-RTT clock estimate, and the decision on matching by address. |
| P3 | Done in [#558](https://github.com/atinfinity/fastdds_transport_viz/issues/558). Web viewer. The server (resident `transport_viz_hosts`: `/merged.json`, `/merged/events`, `/hosts/<id>/latest.json`, `stale` / `unreachable`, clock estimate across polls) also serves the viewer; the Merged tab, the host band and the per-host views are in [the web viewer](web-viewer.md#merged-view). Live images from two real hosts are left to P4. |
| P4 | Done in [#587](https://github.com/atinfinity/fastdds_transport_viz/issues/587). rqt, Foxglove and MCP: `GET /hosts/<id>/events` on the merge server, the panels show one host, `list_hosts` and `list_pairs` with `host` on a saved merged document; user guide with Japanese translation ([Multiple hosts](multiple-hosts.md)). |

## Alternatives considered

| Alternative | Why not |
|-------------|---------|
| Aggregate over the `--publish` ROS topic | It needs discovery to work between the hosts, which is what fails in cases like [#397](https://github.com/atinfinity/fastdds_transport_viz/issues/397). It puts a large `String` into the domain that is being observed. It gives no round trip, so clock skew cannot be estimated. |
| HTTP client inside the C++ CLI | Needs a new runtime dependency such as libcurl. |
| The agent reports its own locators or addresses | P0: its own document shows only `127.0.0.1`, so the agent cannot learn them there. Addresses come from the peer documents. Reading the interfaces from the OS in the agent is not used either: the standard library cannot list them, and matching them to peer locators is not used to decide an owner (decision 7). |
| `host_id` as the key | It is a 16-bit value and collides. |
| Correct `LATENCY` with the estimated offset | The error of the estimate is as large as the value on Wi-Fi. |
| Merged document as a superset of `schema_version` 1 | Mixes two kinds of document under one version number. |

## Decisions

Decided on [#539](https://github.com/atinfinity/fastdds_transport_viz/issues/539):

1. The aggregator is a new executable, `transport_viz_hosts`. `transport_viz_web` stays
   single-host.
2. P1 has no `--token-file`; it warns when bound to a non-loopback address. A token comes in
   a later phase.
3. The merged document gets its own `merged_schema_version`, as in this design.
4. `agent.name` defaults to the host name; a duplicate warns and gets a URL-hash suffix in
   the agent id.
5. On a `host_id` collision, the aggregator does not merge and shows the documents side by side
   (`ambiguous`, no authority).
6. The C++ CLI gets no multi-host view; no HTTP client dependency is added.

Decided in P2 ([#556](https://github.com/atinfinity/fastdds_transport_viz/issues/556)):

7. Matching by address is not used to decide an owner, in P2 or by default later (see
   [Host identity](#host-identity)).
8. Ownership is claimed per participant: one claiming agent is `assigned`, several are
   `ambiguous` with the warning `host-id-collision`, none is `unclaimed`. `unclaimed`
   does not mean another host.

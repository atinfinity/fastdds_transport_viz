# JSON documents and schema

This page collects the contract of the JSON documents the tool emits.

## Documents

| Document | Where |
|---|---|
| `transport_viz --json` | `schema_version`, `schema/transport_viz.schema.json` ([JSON schema](#json-schema)) |
| `--watch --json`, `--record` | one document per line (JSON Lines) ([stream](#watch-json-stream)) |
| `diff --json` | `changes` ([diff](cli.md#diff-compare-two-documents)) |
| `advise --json` | `advise_version`, `schema/transport_viz_advise.schema.json` ([advise](cli.md#advise-configuration-to-apply)) |
| `transport_viz_hosts` | `merged_schema_version`, `schema/transport_viz_hosts.schema.json` ([transport_viz_hosts](cli.md#transport_viz_hosts-the-documents-of-several-hosts-as-one)) |
| `agent` object | root of the documents of `/latest.json` and `/events` ([Agent object and clock header](server.md#agent-and-clock-header)) |

## JSON schema

`schema/transport_viz.schema.json` (JSON Schema 2020-12) is the contract the viewer relies
on. It lists the required keys and enumerations and allows unknown keys, so the tool can
add fields without bumping `schema_version`; an incompatible change bumps it. The sample
documents and the live `--json` output are validated against it in `colcon test`
(`test_json_schema` and `test_json_schema_live.py`, using `python3-jsonschema`).

`observed_at_ns` ([#319](https://github.com/atinfinity/fastdds_transport_viz/issues/319)) is the time of
`observed_at` in nanoseconds since the Unix epoch (UTC), and `observed_at` its whole second; a document of an
earlier version has none. The value is above 2^53: a reader that makes it a double, as JavaScript
and jq before 1.7 do, rounds it by up to 128 ns (until 2043). The viewer does not use it.

## The stream of --watch --json {#watch-json-stream}

`transport_viz --watch --json` itself prints one compact document per line (JSON Lines),
so any other consumer can read the same stream. The `changes` object of those documents is
also what `transport_viz diff --json before.json after.json` emits (see
[cli.md](cli.md#diff-compare-two-documents)); the viewer highlights it in
both cases ([Comparing two documents](web-viewer.md#comparing-two-documents)).

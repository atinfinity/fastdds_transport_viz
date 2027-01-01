# Command line

The `ros2 transport` command: its synopsis, what it prints, the options of `list` and the
exit statuses. `--help` prints the options too. The first steps are in
[Getting started](getting-started.md), the reason codes and the decision behind them in
[How it works](how-it-works.md).

## Synopsis

**`list`**: observe a domain and show the pairs ([Options](#options))

```
ros2 transport list [TOPIC ...] [--domain N] [--timeout S] [--quiet S] [--topic REGEX] [--node REGEX]
                    [--problems] [--transport LIST] [--code LIST] [--sort KEY] [--top N]
                    [--all] [--no-fold] [-v] [--explain] [--locators] [--advise] [--stats]
                    [--json | --csv] [--color auto|always|never] [--view simple|detailed]
                    [--wide] [--watch [--interval S] [--publish]]
```

**`diff`**: compare two documents ([`diff`](#diff-compare-two-documents))

```
ros2 transport diff BEFORE.json AFTER.json [--key node|guid] [--changes-only] [--json]
                    [--topic REGEX] [--node REGEX] [--problems] [--transport LIST]
                    [--code LIST] [--sort KEY] [--top N] [--all] [--no-fold] [-v]
                    [--explain] [--locators] [--advise] [--color auto|always|never]
                    [--view simple|detailed] [--wide]
```

**`whatif`**: predict a setting ([`whatif`](#whatif-predict-a-setting))

```
ros2 transport whatif DOCUMENT.json --set KEY=VALUE[@topic=REGEX][@node=REGEX][@role=writer|reader]
                      [--set ...] [--changes-only] [--json] [--topic REGEX] [--node REGEX]
                      [--problems] [--transport LIST] [--code LIST] [--sort KEY] [--top N]
                      [--all] [--no-fold] [-v] [--explain] [--locators] [--advise]
                      [--color auto|always|never] [--view simple|detailed] [--wide]
```

**`doctor`**: a report by code ([`doctor`](#doctor-a-report-by-code))

```
ros2 transport doctor [DOCUMENT.json] [--domain N] [--timeout S] [--quiet S] [--topic REGEX]
                      [--node REGEX] [--all] [--stats] [--json] [--color auto|always|never]
                      [--top N]
```

**`check`**: a policy of expected transports ([`check`](#check-a-policy-of-expected-transports))

```
ros2 transport check --expect POLICY.json [DOCUMENT.json] [--domain N] [--timeout S]
                     [--quiet S] [--topic REGEX] [--node REGEX] [--all] [--stats] [--json]
                     [--color auto|always|never]
```

**`advise`**: configuration to apply ([`advise`](#advise-configuration-to-apply))

```
ros2 transport advise [DOCUMENT.json] [--kind xml|env|container|command|code | --json]
                      [--target humble|jazzy|kilted|lyrical|rolling] [--domain N]
                      [--timeout S] [--quiet S] [--topic REGEX] [--node REGEX] [--all]
                      [--stats] [--color auto|always|never]
```

**`codes`**: the reason codes and their descriptions ([Reason codes](how-it-works.md#reason-codes); by symptom: [Troubleshooting](troubleshooting.md))

```
ros2 transport codes
```

**`mcp`**: a server for assistants ([MCP server](mcp.md))

```
ros2 transport mcp [--allow-dir DIR]...
```

**`bag`**: a recording as a rosbag2 bag ([`bag`](#bag-a-recording-as-a-rosbag2-bag))

```
ros2 transport bag RECORDING|- -o BAG_DIR [--topic NAME] [--storage ID]
                   [--storage-preset-profile NAME] [--time-offset SECONDS] [--changes-only]
                   [--numeric]
```

**`unbag`**: a bag back as a recording ([`unbag`](#unbag-a-bag-back-as-a-recording))

```
ros2 transport unbag BAG -o RECORDING|- [--topic NAME]
```

**`graph`**: a document as Mermaid or DOT ([`graph`](#graph-a-document-as-mermaid-or-dot))

```
ros2 transport graph DOCUMENT.json|- [--format mermaid|dot] [--topic REGEX] [--node REGEX]
                     [--max-edges N]
```

`ros2 transport` is a thin ros2cli extension (package `fastdds_transport_viz_cli`) that runs the
`transport_viz` binary of `fastdds_transport_viz`; the binary can also be run directly as
`ros2 run fastdds_transport_viz transport_viz`, with the same options plus `--list-codes`
(and `transport_viz diff` for `ros2 transport diff`). `mcp`, `bag`, `unbag` and `graph` are only in the extension:
a server for assistants, described in [MCP server](mcp.md), the
[conversion of a recording](#bag-a-recording-as-a-rosbag2-bag),
[the way back](#unbag-a-bag-back-as-a-recording) and the
[drawing of a document](#graph-a-document-as-mermaid-or-dot).

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    DDS["DDS domain"]
    LIST["list"]
    DOC["document<br/>(--json)"]
    REC["recording<br/>(--watch --json)"]
    BAGDIR["rosbag2 bag"]
    READ["diff / whatif / graph"]
    DIAG["doctor / check / advise"]
    DDS -->|"observes"| LIST
    LIST -->|"--watch --json"| REC
    REC -->|"bag"| BAGDIR
    BAGDIR -->|"unbag"| REC
    LIST -->|"--json"| DOC
    DOC -->|"read it, observe nothing"| READ
    DOC -->|"if given, observe nothing"| DIAG
    DDS -.->|"observe it when<br/>no document is given"| DIAG
```

## What it prints

### Simple and detailed

The table has two views. The simple one is the default: a verdict per topic in words, and below a
topic what is wrong with its pairs and how to fix it.

```
$ ros2 transport list
TOPIC              PUBS  SUBS  TRANSPORT         VERDICT
/chatter           1     2     SHM x1, UDPv4 x1  warning: 1 of 2 pairs
  ! /talker@local -> /listener@local: same host, but the reader has no shared
    memory transport (reader-no-shm-locator)
    fix: Enable SHM on the reader's participant: unset
      FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS
      2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM
      <transport_descriptor> to its XML participant profile.
…
/rosout            3     0     -                 no subscriber

details: -v  (pairs, types, reason codes; --explain says what they mean)
```

| `VERDICT` | Meaning |
|---|---|
| `ok: …` | every pair communicates, and how: `shared memory`, `zero-copy (data sharing)`, `inside one process`, `UDP`, `UDP between hosts`, `TCP`, `TCP between hosts`. Only `ok` when the pairs of the topic differ in that |
| `ok?` | the same, but the confidence of a pair is `likely`: `--explain` says why, and a line at the end whether a measurement (`--stats`) can confirm it |
| `warning` | a pair has a warning; `1 of 2 pairs` says how many have one |
| `no communication` | a pair has an error: its samples do not arrive |
| `no subscriber`, `no publisher` | a topic without pairs; `no server`, `no client` for a service or action, `not matched` when another row has the side that is missing in this one |
| `no way back`, `no way to the server` | `no way back`: all pairs of a service or action go to the server. `no way to the server`: all pairs of a service go to the client |

- The worst pair decides. A `!` line names a problem with its reason code in parentheses, errors
  first; pairs of a topic with the same one are counted (`(+2 more pairs)`), and the `fix:` is
  printed the first time a code comes up. The severities are those of
  [`doctor`](#doctor-a-report-by-code).
- Problems of the machine come below the table (`! shared memory: …`, `! host: …`,
  `! statistics: …`); without one there is no line. A `note:` is worth knowing and is no problem.
- `LATENCY` and `LOSS` are there when `--stats` measured one. Types, rates, the counters of the
  machine and the pairs without a problem are in the detailed view.
- The lines are wrapped at the width of the terminal, at 80 columns without one. On a terminal a
  long `TOPIC` is cut to make the rows fit; the other columns are not (with `--watch`, lines are
  still cut at the edge).

The detailed view, the rest of this page, has every topic with its type, rates and reason codes.
`--view detailed` selects it, and so do `-v`, `--explain`, `--locators`, `--advise` and `--group`;
`TRANSPORT_VIZ_VIEW=detailed` makes it the default (`--view` wins over the variable). In `--watch`
the key `d` switches between the two. `diff` and `whatif` have both views. `--json`, `--csv`,
`doctor`, `check` and `advise` have none, and for them nothing depends on this; a script that reads
the text of the table should say which view it reads. In the detailed view, a terminal gets the
short form shown below and a pipe or a file the full one, so such a script should also give `--wide`.

On a terminal the detailed view shows the state of the transport and the problems, one line to a
row: the transport, the latency, the rate and the loss of each topic and, with `-v`, of each pair, and
a reason code only where it is a problem.

```
$ ros2 transport list -v --stats /chatter /bounded
2 topics, 3 pairs: UDPv4 1, SHM 1, DATA_SHARING 1 | 0 errors, 1 warning | 1 host, 5 nodes
UDPv4 █████████████  SHM █████████████  DATA_SHARING █████████████

TOPIC     TYPE                 PUBS  SUBS  TRANSPORT         LATENCY  HZ    LOSS  REASON
/bounded  std_msgs/msg/Int32   1     1     DATA_SHARING x1   143 µs         0
  /bounded_pub -> /bounded_sub             DATA_SHARING      143 µs   10.0  0
/chatter  std_msgs/msg/String  1     2     SHM x1, UDPv4 x1  299 µs         0     reader-no-shm-locator
  /talker -> /listener                     SHM               299 µs   1.0   0
  /talker -> /listener_udp                 UDPv4             266 µs   1.0   0     reader-no-shm-locator

discovery: 7 participants (SIMPLE) in 6 processes on 2 hosts, 42 pairs, 150 endpoints

more: --wide (every reason code, host ids, pids, max latency, measured packets, counters) | --explain (the codes of each pair and what they mean)
```

That is a terminal of 155 columns. The same capture with its colors (`--color auto`, the default,
has them when stdout is a terminal):

![colored table](images/example-table.svg)

`--wide` prints everything: the pair rows in full, with the host id and process id of every node, the
maximum latency, the measured packets and the reason codes, a second header line, and below the
table the counters of the machine and the full `discovery:` line. A pipe or a file gets the same
without the option. `--explain` keeps the table of the terminal and adds the reason codes of every
row and what they mean.

```
$ ros2 transport list -v --stats --wide /chatter /bounded
TOPIC     TYPE                 PUBS  SUBS  TRANSPORT         LATENCY  HZ  LOSS  REASON
    WRITER -> READER                                                  TRANSPORT     LATENCY               HZ    LOSS  MEASURED                     REASON
/bounded  std_msgs/msg/Int32   1     1     DATA_SHARING x1   88.4 µs      0     same-host-guid,datasharing-qos-enabled-both,+2 codes
    /bounded_pub@1fcfbc8e373c(777) -> /bounded_sub@1fcfbc8e373c(780)  DATA_SHARING  88.4 µs (max 969 µs)  10.0  0     measured=SHM 1pkt 124 B
        codes: same-host-guid,datasharing-qos-enabled-both,datasharing-domain-ids-match,datasharing-confirmed-no-data-submessages
/chatter  std_msgs/msg/String  1     2     SHM x1, UDPv4 x1  273 µs       0     reader-no-shm-locator,same-host-guid,datasharing-disabled-writer,+5 codes
    /talker@1fcfbc8e373c(779) -> /listener@1fcfbc8e373c(776)          SHM           273 µs (max 1.09 ms)  1.0   0     measured=SHM 9pkt 1.18 kB
        codes: same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators,measured-shm-traffic
    /talker@1fcfbc8e373c(779) -> /listener_udp@1fcfbc8e373c(778)      UDPv4         132 µs (max 216 µs)   1.0   0     measured=UDPv4 9pkt 1.18 kB  reader-no-shm-locator
        codes: same-host-guid,datasharing-disabled-writer,type-unbounded,common-udpv4-locator,measured-udpv4-traffic

statistics: 464 samples from 5 participant(s)

shared memory: /dev/shm 3.99 MB used of 67.1 MB (63.1 MB free) | Fast DDS 3.90 MB in 6 segment(s), 11 port(s), 1 data-sharing history, 1 data-sharing notification(s)
host: this network namespace over 6.0 s: UDP receive-buffer drops 0 (IPv6 0), send-buffer errors 0 (IPv6 0), failed IP reassemblies 0 (IPv6 0) | net.core.rmem_max 4194304 | sockets of 5 of 5 participant(s) checked
discovery: 5 participants (SIMPLE) in 5 processes on 1 host, 20 pairs, 150 endpoints | metatraffic 4.17 kB/s (multicast 835 B/s), to this tool 1.88 kB/s, other 1.96 kB/s over 6.0 s
```

The second header line names the cells of the pair rows, and the pair rows of every topic are
aligned under it: a pair without a rate has a blank under `HZ`. A table without a pair row has
no such line.

The same nodes, in another run, opened in the [web viewer](web-viewer.md) (table view):

![table view](images/web-viewer-table.jpg)

- The **prediction** comes from Fast DDS discovery data (announced locators and QoS) and
  needs nothing from the observed nodes.
- With `--stats`, the **measurement** comes from the Fast DDS statistics module and shows
  the transport that actually carried packets.
- Every verdict carries reason codes; `--explain` describes them.

### Grouping the pairs (`--group`)

A topic with one writer and thirty readers has thirty pair rows under `-v`, most of them with the
same transport and the same codes. `--group` (implies `-v`) puts the pairs of a topic that agree
under one line, which says what they share once. Here on a saved document, in a prediction
(`whatif`), which has no measurements and three blanks more in front for the marks:

```
$ ros2 transport whatif sample.json --set datasharing=off --group --wide --topic parameter_events
       WRITER -> READER                                                    TRANSPORT  LATENCY  HZ  LOSS  REASON
   /parameter_events  rcl_interfaces/msg/ParameterEvent  5     5     SHM x16, UDPv4 x9  -            -     ...
       /bounded_sub@6dfc8fe8f981(198) -> /listener_udp@6dfc8fe8f981(200)   UDPv4      -            -     reader-no-shm-locator,same-host-guid,...
       ... (the other 8 UDPv4 pairs, each with a warning)
       4 pairs, 6dfc8fe8f981 -> 6dfc8fe8f981                               SHM        -                  same-host-guid,datasharing-disabled-writer,both-shm-locators,intra-process
         /bounded_sub@6dfc8fe8f981(198) -> /bounded_sub@6dfc8fe8f981(198)  SHM        -            -
         /bounded_pub@6dfc8fe8f981(199) -> /bounded_pub@6dfc8fe8f981(199)  SHM        -            -
         /talker@6dfc8fe8f981(201) -> /talker@6dfc8fe8f981(201)            SHM        -            -
         /listener@6dfc8fe8f981(202) -> /listener@6dfc8fe8f981(202)        SHM        -            -
       12 pairs, 6dfc8fe8f981 -> 6dfc8fe8f981                              SHM        -                  same-host-guid,datasharing-disabled-writer,both-shm-locators
         /bounded_sub@6dfc8fe8f981(198) -> /bounded_pub@6dfc8fe8f981(199)  SHM        -            -
         /bounded_sub@6dfc8fe8f981(198) -> /talker@6dfc8fe8f981(201)       SHM        -            -
         /bounded_sub@6dfc8fe8f981(198) -> /listener@6dfc8fe8f981(202)     SHM        -            -
         /bounded_pub@6dfc8fe8f981(199) -> /bounded_sub@6dfc8fe8f981(198)  SHM        -            -
         /bounded_pub@6dfc8fe8f981(199) -> /talker@6dfc8fe8f981(201)       SHM        -            -
         +7 more
```

- **What makes a group.** The member of a service or an action (`request`, `reply`, …) and its
  direction (the request and the reply of `send_goal` are two groups), the
  transport with its confidence (`SHM` and `SHM?` are two groups), the reason codes in their
  order, and the host of the writer and of the reader. Two pairs or more are a group; a pair
  that agrees with no other is an ordinary pair row.
- **A problem is never inside a group.** A pair with an error, a warning or a `!` code stays a
  row of its own, with its codes, and these rows come first under the topic. So does, with
  `--stats`, a pair whose measurement is one to look at: a loss or a resend, `measured=none`, or no
  rate although its writer and its reader publish statistics and another pair of the topic has a
  rate. The rate comes from the reader's participant (`HISTORY_LATENCY`), so a reader started
  without `FASTDDS_STATISTICS`, or without that topic, has none and its pair stays in its group. On a
  topic that is idle during the observation no pair has a rate, which says nothing about any of
  them: its pairs group as usual. For a service or an action, "another pair" is one of the same
  row of the table: a row is one client and one server, so the pairs of another client of the
  service are not counted. The groups follow in the order of their first pair.
- **The line of a group** has the number of pairs and the two hosts under `WRITER -> READER`, the
  transport, the lowest and the highest mean latency of its pairs and the highest of their maxima
  under `LATENCY` (`199-231 µs (max 268 µs)`; `199-231 µs (max 268 µs, 3 of 7)` when only 3 of
  its 7 pairs have a latency; `-` when none is measured) and the codes under `REASON`. `HZ`, `LOSS` and `MEASURED` belong to a pair and are
  blank.
- **The pairs of a group** follow, two blanks further in, with their own measured cells and
  without the codes. The first 5 are listed and `+N more` counts the others; a group of 5 or
  fewer has no such line. `--group-all` lists every pair. The other pairs are in `-v` without
  `--group`, and in `--json`.
- **`--locators`.** A group whose pairs have the same locators has their line once, under the
  line of the group. With `--stats` the packets of each locator are counted per pair, so they
  are left out of the comparison and of the line of the group (`(selected = measured)`); the
  `MEASURED` cell of each pair has its packets. Otherwise each listed pair keeps its own line: the
  SHM port of every reader is another, so a group of SHM pairs has a line per pair.
- **`--advise`.** The `fix` lines belong to the codes, so they are printed once, under the line
  of the group.
- **`--watch`, `diff` and `whatif`.** A pair with a mark (`+`, `~`) stays a row of its own, after
  the pairs with a problem, and a removed pair (`-`) stays last: the line of a group never has a
  mark, and what a mark points at is never hidden behind `+N more`. In `--watch` a pair joins its
  group when its mark has aged out. `--watch` has no key for it; start it with `--group`.
- `--json` and `--csv` ignore it, and the simple view refuses it, as it does `-v`.

### The summary line (`--summary`)

On a terminal the table starts with one line that says what it holds, and a blank line:

```console
$ ros2 transport diff sample.json sample.json --summary
4 topics, 28 pairs: SHM 17, UDPv4 10, DATA_SHARING 1 | 0 errors, 3 warnings | 1 host, 5 nodes

TOPIC
```

- **Where.** By default only when the standard output is a terminal, so a pipe, a file and a
  script get the text they got before. `--summary` prints it without a terminal too,
  `--no-summary` never; of the two the one given last counts. It is on the table of `list`,
  `--watch`, `diff` and `whatif`, in both views. `--json` and `--csv` ignore the two options,
  and the document has no field for it; `doctor`, `check` and `advise` refuse them. Where the
  line is wider than the terminal it breaks at a ` | `; under `--watch` it is cut instead.
- **What it counts** is what the table shows, so `--topic`, `--node`, `--all`, `--problems`,
  `--transport`, `--code` and `--changes-only` change it. `--sort` and `--top` do not: it also
  counts the rows that `--top` hides. A view without a topic has no summary line.
  - Topics and pairs are those of the first line of `doctor`: DDS topics, so with `--all` a
    service is its request and its reply topic.
  - The transports are those of the `TRANSPORT` column, the one with the most pairs first and
    `NONE` last. A likely one (`SHM?`) counts as its transport.
  - Errors and warnings are the reason codes in use of each severity, not the pairs that have
    them: the two numbers of the first line of `doctor`. `no errors or warnings` when there is
    neither.
  - Hosts are the `@host` labels of the endpoints of these topics, nodes their node names. An
    endpoint without a node name counts with the node of its participant, and a participant
    without any node name is one node.
- **The bar.** With the colors on (`--color`), a second line draws the shares in the colors of
  the transports, a block for each 1/40 of the pairs and at least one for a transport:
  `SHM ████████████████████████  UDPv4 ██████████████  DATA_SHARING █`.
- **`--watch`.** The line is redrawn with the table. On a terminal too small for the whole
  frame the blank line under it goes first, and the line itself after the foot of the table
  and before the line of the keys and the column header.

### A matrix of the pairs (`--matrix`)

`--matrix host`, `--matrix node` or `--matrix process` prints, instead of the table, who talks
to whom: a row for each host, node or process that writes, a column for each one that reads,
and in a cell the pairs between the two by transport.

```console
$ ros2 transport diff sample.json sample.json --matrix node
from \ to      /bounded_sub           /listener  /listener_udp  /bounded_pub  /talker
/talker        SHM 1                  SHM 2      UDPv4 2!       SHM 1         SHM 1
/bounded_pub   SHM 1, DATA_SHARING 1  SHM 1      UDPv4 1!       SHM 1         SHM 1
/bounded_sub   SHM 1                  SHM 1      UDPv4 1!       SHM 1         SHM 1
/listener      SHM 1                  SHM 1      UDPv4 1!       SHM 1         SHM 1
/listener_udp  UDPv4 1!               UDPv4 1!   UDPv4 1!       UDPv4 1!      UDPv4 1!
```

- **A cell** has the transports of its pairs, the one with the most pairs first and `NONE`
  last, as the summary line, and `-` when there is no pair. A `!` marks a transport where one of
  its pairs has an error (red) or a warning (yellow), the pairs that `--problems` keeps. With
  `--stats`, `, 3 lost` adds the packets lost (`RTPS_LOST`) between the participants of the
  cell. `RTPS_LOST` is of two participants, so in the node matrix two nodes of one participant
  both show its losses. The rows and the columns go from the most pairs to the fewest.
- **The axes.** A host is the `@host` label of the pair rows. A node is one of the summary line:
  an endpoint without a node name counts with the node of its participant. A process is the
  first 8 bytes of the GUID prefix of a Fast DDS participant (the whole prefix for another
  vendor), shown as `host(pid)` where the document has the pid (`--stats`) and as
  `host(c7.00.27.5b)`, its part of the prefix, where it has not or where two processes of a
  host have one pid (two containers).
- **The size.** Hosts are all shown. Nodes and processes: the 12 rows and the 12 columns with
  the most pairs, the others counted in a `+N more` row and column, and a line at the foot that
  says so. On a terminal the columns with the fewest pairs go to `+N more` too until the matrix
  fits its width; `--wide` keeps them. The limit of 12 never folds one row or column alone, as
  `+1 more` would take its slot: a 13th is shown, and the fold starts at `+2 more`. The width of
  a terminal may fold one column, `+1 more` being narrower than most names. `--matrix-all AXIS`
  shows every row and column.
- **What it counts** is what the table would show: `--topic`, `--node`, `--all`, `--problems`,
  `--transport`, `--code` and `--changes-only` change it, and `--problems`, `--transport` and
  `--code` add their `filter:` line to the foot. `--summary` puts its line on top; the findings
  of the whole document that the table lists at its foot (`shm-stale-files`, ...) are not in
  the matrix, but the summary line counts them. `--sort`, `--top`, `--view`, `-v`,
  `--explain`, `--locators`, `--advise` and `--group` do not apply to it (exit status 2), and
  `$TRANSPORT_VIZ_VIEW` is left out. `--json` and `--csv` ignore it, and then take `--sort`,
  `--top` and the others as they do without it; `doctor`, `check` and `advise` refuse it.
- **`diff`, `whatif` and `--watch`.** `diff` shows the matrix of the after document and
  `whatif` the one of the prediction, with the `changes:` line under it and the same exit
  status; the cells have no `+`, `~` or `-` marks. `--watch` redraws it with the keys `q`, `p`,
  `a`, `/`, `w` and `?`, and scrolls it a row at a time; its `?` help lists these keys and the
  scroll keys only.

### The `REASON` column

The codes of the column are ordered by what they say: the errors (the pair cannot communicate),
the warnings, then the other codes with a `!`, which flags what is worth a look, then
the rest, which is why the tool chose the transport. The severities are those of
[`doctor`](#doctor-a-report-by-code): an error that a `*-but-delivered` code of the same pair
contradicts is none. With colors, errors are red and warnings yellow, with a
`!` or without, and `NONE` is red when the pair has an error.

On a terminal the column has only the problems: the errors, the warnings and the codes with a `!`,
in full. An empty `REASON` means no problem. The other codes, which say why the tool chose the
transport, are left out; `--explain` brings them back (`,+2 codes` on a row and a `codes:` line
below a pair, then a legend), and so do `--wide`, a pipe and a file. The `locators:` and `fix`
lines below a pair and the problem lines below the table are not shortened. `--json` and
`--csv` carry every code and are not ordered this way.

On a terminal the rest of the detailed table is shorter, too:

- The host id (`@host`) is there only when the endpoints shown are on two hosts or more, and the
  process id (`(pid)`) only when two nodes would otherwise have the same label.
- There is no `MEASURED` column. A pair whose measured transport is not the predicted one has
  ` (measured X)` after its `TRANSPORT`, in the color of a warning.
- `LATENCY` is the mean; the maximum is in `--wide` and `--json`.
- Below the table there are the `!` lines of the machine (`! shared memory: …`, `! host: …`,
  `! statistics: …`), when there is a problem, the first part of the `discovery:` line, and a dim
  `more:` line that names `--wide` and `--explain`.
- A row that is wider than the terminal is made to fit in three steps, for the whole table: `/msg/`
  of the types becomes `/`; then the topics, types and pair labels are cut with `…`; then the last
  column is cut. Errors and warnings stay whole as long as the last step does not come.
  With `--watch`, the steps follow the width of the terminal from frame to frame.

### Names with control characters

A name comes from the observed nodes or from a document, and the tool does not choose it. The
text output shows the control characters in it (C0, DEL and C1), the Unicode bidirectional
controls, the line and paragraph separators (U+2028, U+2029) and bytes that are not UTF-8 in a
visible form: `\n`, `\t` and `\r`, `\x1b` and other bytes as `\xNN`, and `\u0085` or
`\u202e` for a character. A backslash is doubled, so `\x1b` in the output was an escape character
and `\\x1b` was the four characters. A name therefore cannot color the terminal, start a line of
its own or reorder the characters of a line. This applies to the table, `--watch`, `diff`,
`whatif`, `doctor`, `check` and `advise`, and to the messages on stderr that quote a document
or a policy. The width of a row is that of the escaped name. `--json` and `--csv` carry the names
as they are, with the escaping of their format, and `--topic` and `--node` match the names as
they are.

### Features

- **Transport per pair, from discovery alone.** Every writer → reader pair gets a
  predicted transport (`UDPv4`, `UDPv6`, `TCPv4`/`TCPv6`, `SHM`, `DATA_SHARING`) with
  machine-readable reason codes; the observed nodes need no change. Pairs whose QoS do
  not match (reliability, durability, deadline, liveliness, ownership, partition) are
  shown as `NONE` with the policy that breaks them.
- **Measurement with `--stats`.** The Fast DDS statistics module supplies the packets and
  bytes that actually flowed per locator, the write-to-notification
  latency (`LATENCY`), the delivered samples per second of each pair (`HZ`), lost and
  resent packets (`LOSS`), host names and process ids, and
  the proof of zero-copy data-sharing; a measurement that contradicts the
  prediction is flagged.
- **Several front-ends.** A table with colors, `--watch` (live terminal view that marks
  what changed), `--json` with a published schema, the `ros2 transport` command, and a
  web viewer (graph and table, live updates through `transport_viz_web` with a timeline of
  the frames received so far, and recordings made with `transport_viz_web --record`
  replayed on the same timeline). `transport_viz_web` also serves the latest document as
  Prometheus metrics on `/metrics`.
- **Focus.** `--topic` / `--node` regex filters, `--problems`, `--transport` and `--code` for
  the pairs with a problem, on a transport or with a reason code, `--sort` and `--top` for the
  slowest, busiest or worst rows first and only those, `--explain` for the codes in use,
  `--advise` for what to change to get past them, `ros2 transport codes` for all of them.
- **Shared memory of the environment.** Capacity of `/dev/shm`, the Fast DDS segments,
  ports and data-sharing histories in it, stale leftovers, and whether the observed nodes
  share it at all.
- **Kernel counters of the host.** What the kernel dropped or failed to reassemble during the
  observation, where it is proven [which node's socket overflowed](how-it-works.md#kernel-counters-of-the-host),
  a socket buffer that the profile of the tool's environment asks for above the kernel's
  maximum (`profile requests receive 8388608 > rmem_max 4194304`), and the entries of its
  interface whitelist that no interface here has (`unknown in the profile's interface
  whitelist: 10.9.9.9, entry 3 of 3`; a name only by its position), and with `--stats` the
  datagrams of a writer here that leave in many IP fragments (`UDP datagrams in many IP
  fragments: 1 pair(s), the most about 64000 B in 44 IP fragments at MTU 1500`). When the
  tool looks for other hosts by multicast, sees none, and no interface that is up has the
  `MULTICAST` flag, `interfaces that carry multicast: 0`.
- **Discovery load.** The participants, processes, hosts and endpoints there are, and with
  `--stats` [the metatraffic the nodes sent](how-it-works.md#discovery-load).

## Options

The options of `list` that change what it shows. `--domain`, the time limits and the options of
the other commands are in `ros2 transport <command> --help`.

Of the time limits: a run waits for discovery for `--timeout` seconds at most (default 6, 30
with `--stats`), a cap that the quiet stop ends most runs before: a one-shot run ends after
`--quiet` seconds without discovery events (default 1), and waits up to 2 s more while a
discovered participant has no endpoint
discovered yet, which over a slow link comes later than the participant
([#405](https://github.com/atinfinity/fastdds_transport_viz/issues/405)). If one still has
none when the run ends, `discovery.complete` is `false` and stderr says so. Every one-shot
run observes for at least 3.5 s before it stops on quiet, whatever the discovery range, static
peers or distribution, and a shorter `--quiet` cannot shorten that: a participant whose first
exchange with the tool was missed announces itself again within 3 s, the default announcement
period of Fast DDS, and without the wait such a run reported discovery complete with that node
missing ([#433](https://github.com/atinfinity/fastdds_transport_viz/issues/433),
[how-it-works.md](how-it-works.md#run-it-where-the-nodes-run)). `observation_seconds` and
`discovery.min_observation_seconds` (3.5 for a one-shot run, 0 with `--watch`) show it. To
stop sooner, give a `--timeout` below 3.5 s, which still ends the run first; `--watch` has no
floor and draws its first frame at once. The wait does not help when two hosts never discover
each other, and a profile with a longer announcement period needs a longer `--quiet` or
`--timeout`. The default `--timeout` of 6 s holds with `--quiet 0` too.

| Option | Effect |
|---|---|
| `-v` | expand writer → reader pairs under each topic, their cells under the columns of the topic rows (with `--wide` or a pipe, under a second header line: `WRITER -> READER`, `TRANSPORT`, `LATENCY`, `HZ`, `LOSS`, `MEASURED` with `--stats`, `REASON`), and do not fold the services of a node (see `--all`) |
| `--explain` | append a legend for the reason codes used |
| `--locators` | add a line under each pair with the locator the tool selected and the locators that actually carried packets (implies `-v`; ignored with `--json`, which always carries them) |
| `--advise` | add a `fix <code>: …` line under each pair for its reason codes that have a remedy, and the remedy under each code of the legend (implies `-v` and `--explain`; ignored with `--json`, which always carries them as `reason_code_remedies`) |
| `--group` | with the pairs: the pairs of a topic with the same member, transport and confidence, reason codes and hosts under one line that says them once, with the first 5 of them and `+N more`; a pair with a problem stays on its own and comes first, then a pair with a mark, see [Grouping the pairs](#grouping-the-pairs---group) (implies `-v`; ignored with `--json` and `--csv`) |
| `--group-all` | `--group`, with every pair of a group listed |
| `--summary` | start the table with a line that counts its topics, its pairs by transport, the error and warning codes, the hosts and the nodes, see [The summary line](#the-summary-line---summary); the default on a terminal; ignored with `--json` and `--csv` |
| `--no-summary` | no summary line, on a terminal either; of `--summary` and `--no-summary` the last one counts |
| `--matrix AXIS` | instead of the table, a matrix of the pairs between the hosts, nodes or processes (`host`, `node`, `process`) of their writers and readers, by transport, see [A matrix of the pairs](#a-matrix-of-the-pairs---matrix); not with `--sort`, `--top`, `--view` and the options of the pairs; ignored with `--json` and `--csv` |
| `--matrix-all AXIS` | `--matrix`, with every row and column |
| `--stats` | also show measured transports, latency and loss; observed nodes need `FASTDDS_STATISTICS`, see [Measured transports](statistics.md) |
| `--json` | machine-readable output (`schema_version: 1`, see [JSON schema](json.md#json-schema)); open it in the [web viewer](web-viewer.md) |
| `--csv` | one CSV row per writer → reader pair (RFC 4180 quoting, LF line ends, a header line first; an empty cell where the JSON value is null, lists joined with `;`), for a spreadsheet or pandas; exclusive with `--json`, not accepted by `diff` and `whatif`. With `--watch` the header is printed once and each frame adds its rows, `observed_at` telling the frames apart |
| `--topic REGEX` | only topics whose name matches; for `list`, `TOPIC` names are the shorter way to pick topics, see [Topic names](#topic-names) |
| `--node REGEX` | only pairs involving a node whose full name matches (its unpaired endpoints stay visible) |
| `--problems` | only the pairs with an error or a warning, as `doctor` and the simple view count them: the shortest answer to "what is wrong" in a large system |
| `--transport LIST` | only the pairs whose transport is one of the comma separated list: `UDPv4`, `UDPv6`, `TCPv4`, `TCPv6`, `SHM`, `DATA_SHARING`, `NONE` (the names of the `TRANSPORT` column and of a `check` policy, in any case); `--transport UDPv4,NONE` |
| `--code LIST` | only the pairs that carry one of the comma separated reason codes (`ros2 transport codes` lists them), among their reasons or their warnings, and the topics without pairs that do (`no-matching-reader`, `no-matching-writer`). A name that is not a code, or a code about the whole observation such as `shm-stale-files`, is an error (exit status 2). See [Filtering the pairs](#filtering-the-pairs) |
| `--sort KEY` | order the rows by `name` (the default), `transport`, `latency`, `hz`, `loss`, `bytes` or `severity`, what there is to look at first; a row without the value comes last. See [Sorting the rows](#sorting-the-rows) |
| `--top N` | show at most N rows of the table and count the rest in a line at its foot, `+52 more rows (raise --top)`; with `--json` and `--csv`, the first N topics |
| `--all` | include services/actions and non-ROS DDS topics; each service or action is one `SERVICE` / `ACTION` row per client-server pair rather than its raw `rq/` / `rr/` topics. The parameter and type description services that rclcpp offers on every node (`rcl_interfaces/srv/*Parameters*` and `type_description_interfaces/srv/GetTypeDescription`, matched by name and type) are folded into one row per node when no client calls them and there are two or more: `SERVICE /listener/*  - -> /listener` with `[7 parameter / type description services]` in TYPE (after the name in the simple view; six on Humble). A service with a client keeps its row. A table with rows of more than one kind lists the kinds one after the other, each under a heading and by name inside it: `topics:`, `actions:`, `services:`, `non-ROS topics:` (and `removed:` for the topics, services and actions that are gone, in `diff` and `--watch`). A kind without rows has no heading, a table of one kind has none. `--json`, `--csv` and the web viewer are unchanged |
| `--no-fold` | with `--all`, every service on a row of its own, as before the folding; `-v` does the same. `--json`, `--csv` and the web viewer never fold |
| `--watch` | re-render every `--interval` seconds, highlighting added/changed/removed pairs; keys `q p d v e a l f` (`a` goes from off to all, then all unfolded, a step skipped where the rows are unfolded anyway: after `--no-fold` or with `-v`), `/ w s` (see [Keys of `--watch`](#keys-of---watch)), arrow keys, PgUp, PgDn, Home and End scroll, `?` help (with `--json`: JSON Lines with a `changes` object) |
| `--publish` | with `--watch`: also publish every frame as the document of `--watch --json`, on `/transport_viz/document`, for `ros2 bag record`; see [`--watch --publish`](#--watch---publish-the-documents-as-a-topic) |
| `--color` | ANSI colors for transports, errors and warnings (`auto` = only on a terminal) |
| `--view simple\|detailed` | which view of the table, see [Simple and detailed](#simple-and-detailed); the default is `$TRANSPORT_VIZ_VIEW`, else `simple`; an error together with `-v`, `--explain`, `--locators`, `--advise` or `--group` when it is `simple`, ignored with `--json` and `--csv` |
| `--wide` | print the detailed table on a terminal in full, as a pipe gets it, see [Simple and detailed](#simple-and-detailed) and [The `REASON` column](#the-reason-column), and in the simple view do not wrap its lines; with `--watch`, lines are still cut at the edge |

## Topic names

`ros2 transport list` takes topic names as positional arguments: `ros2 transport list /chatter /tf`.

- A name matches the whole topic name and nothing else: `/chatter` does not show `/chatter_raw`.
- Several names are allowed; a topic is shown if it equals any of them.
- A name without a leading `/` gets one: `chatter` is `/chatter`. Nothing else is expanded, neither `~` nor namespaces.
- Write the names together: `list /a /b -v`, not `/a -v /b` (argparse rejects it with "unrecognized arguments").
- Names and `--topic REGEX` cannot be given together (exit status 2).
- They name topics. For services and actions use `--all --topic REGEX`.
- When nothing matches, a line on stderr says so (`note: no topic matches '...'`); the output and the exit status do not change. The note is not printed with `--node` or `--watch`.
- `--watch` shows the names as the regex `^/chatter$` in its header.
- The other commands, and `transport_viz` run directly, take `--topic REGEX` only.

## Filtering the pairs

`--problems`, `--transport` and `--code` choose pairs, as `--node` does. A pair has to pass every
one that is given, and `--topic` and `--node` as well; inside a list any entry is enough.

```console
$ ros2 transport diff web/sample/diff_before.json web/sample/diff_after.json --problems
   TOPIC     PUBS  SUBS  TRANSPORT  VERDICT
~  /chatter  1     1     UDPv4 x1   warning
     ! /talker@local -> /listener@local: same host, but the reader has no shared
       memory transport (reader-no-shm-locator)
       ...

changes: +2 pairs  -2 pairs  ~1 changed
filter: --problems: 1 of 5 pairs
```

- **A topic is what is shown of it.** It keeps the pairs that pass and their endpoints, so `PUBS`,
  `SUBS`, `TRANSPORT`, `LATENCY` and `LOSS` count those pairs only, and a topic none of whose pairs
  passes has no row. (The lost packets of the topic are then the highest count per pair of
  participants, added up: Fast DDS counts them per participant pair, not per pair of endpoints.
  Two readers of one participant with a count each, 5 and 7, are 7 there and not 12, so the
  number can be lower than the same pairs have without a filter, and is never higher.)
  A topic without pairs has no transport, so `--transport` never shows it; it has its
  `no-matching-*` code, which `--code` can ask for, and is no problem for `--problems`.
- **A service is two topics for a filter.** The request and the reply topic pass or fail each
  on its own, and the `SERVICE` or `ACTION` row of `--all` is there when either is left. A
  service without a client has `no-matching-writer` on its request topic and
  `no-matching-reader` on its reply topic, so `--all --code no-matching-reader` keeps the
  reply half of it: the row, also the folded one (`SERVICE /talker/*`), looks as without the
  filter, while `--json` and `--csv` have that one topic and the `filter:` line counts it
  (`43 of 85 topics without pairs`). Name both codes for both halves.
- **The foot says what is hidden.** `filter: --problems: 1 of 5 pairs` counts the pairs shown and
  the pairs there are after `--topic`, `--node` and `--all`, and likewise the topics without
  pairs when there are any. A table the filter emptied has this line, not `(no endpoints
  discovered ...)`. `--watch` has the options in its title line too. On a terminal too short for
  the foot, this line and `+N more rows` are the last of it to give way.
- **`--json` and `--csv` are pruned the same way**, as `--topic`, `--node` and `--changes-only`
  prune them: `topics`, and with them the pairs and the endpoints of each topic. `endpoints`,
  `participants` and the rest of the document stay whole.
- **Both views take them.** `--problems` does not mean `-v`.
- **Changes are of the whole picture.** In `--watch`, `diff` and `whatif` the filter chooses the
  rows, after the comparison: the `changes:` line, `changes` of the JSON and the exit status of
  `diff` and `whatif` are what they are without it (the [web viewer](web-viewer.md) treats its
  filters the same way). A removed pair leaves its `-` row if it passed the filter in the
  document, or the frame, it is from; a pair that stops passing under `--watch` just leaves.
- **`doctor`, `check` and `advise` do not take them**: `doctor` has the problems by code and
  a `--top` of its own, a policy of `check` has `transport` and `forbid_codes`.

## Sorting the rows

`--sort KEY` orders the rows of the table and `--top N` keeps the first N of them, for `list`
(also with `--watch`), `diff` and `whatif`. Without `--sort` the rows are by name, as before.

```console
$ ros2 transport diff web/sample/sample.json web/sample/sample.json --sort latency --top 2 -v
   TOPIC     TYPE                 PUBS  SUBS  TRANSPORT         LATENCY  HZ  LOSS  REASON
   /chatter  std_msgs/msg/String  1     2     UDPv4 x1, SHM x1  210 µs       0     reader-no-shm-locator,...
   ...
   /bounded  std_msgs/msg/Int32   1     1     DATA_SHARING x1   127 µs       0     same-host-guid,...
   ...

changes: none
+2 more rows (raise --top)
```

| Key | First | The value of a row |
|---|---|---|
| `name` | `/a` before `/b` | its name; the default |
| `transport` | `NONE`, then `UDPv4`, `UDPv6`, `TCPv4`, `TCPv6`, `SHM`, `DATA_SHARING` | the transport of its pair that is the farthest from zero-copy: one pair over UDP among ten in shared memory puts the row with UDP |
| `latency` | the slowest | the `LATENCY` cell: the mean latency of its slowest pair (`--stats`) |
| `hz` | the highest rate | the delivered rate of its fastest pair (`--stats`) |
| `loss` | the most lost | the `LOSS` cell: lost packets, then resent samples (`--stats`) |
| `bytes` | the most bytes | the bytes its writers sent to its readers while observing, all pairs added up (`--stats`) |
| `severity` | errors, then warnings, then the rest | the worst problem of its pairs as `--problems` and `doctor` count them, then the number of pairs that have one |

- **Every key but `name` puts what there is to look at first.** There is no ascending order.
- **A row without the value comes last, and nothing is refused.** `--sort latency` without
  `--stats`, or on a document saved without it, leaves the order by name; with it, the topics
  nothing was measured on follow the measured ones. A topic without pairs has no transport and is
  last for `--sort transport`; for `--sort severity` it is among "the rest".
- **Equal rows stay by name**, so the order is the same from one run to the next.
- **With `--all` the kinds stay together**: `topics:`, `actions:`, `services:` and `non-ROS
  topics:` keep their headings and their order, and the rows are sorted inside each (a kind all
  of whose rows `--top` cuts has no heading, as a kind without rows has none). A `SERVICE`
  or `ACTION` row has the values of its request and reply topics together.
- **`--top N` counts rows of the whole table**, in the order it has, whatever their kind, and
  the pairs under a row (`-v`) stay with it. The line `+52 more rows (raise --top)` comes after
  the `changes:` line and before the `filter:` line; there is none when nothing is left out.
  `--top 0` shows the foot alone, in every view: a table without a row has no column header, and
  no blank line before its foot. `--top` works without `--sort`: the first rows by name.
  The lines of the simple view that follow (`note: 5 pairs: ...`, `?: likely, not certain`) are
  of the whole table, as the `--summary` line is: the pairs of the rows left out count too.
- **After the filters.** `--topic`, `--node`, `--problems`, `--transport` and `--code` choose
  the pairs, the rows are sorted by what is left of them, and `--top` cuts last.
  `--problems --sort severity --top 10` is the ten worst topics.
- **`--json` and `--csv`**: `topics` is ordered by the same key, topic by topic (a service is
  its `rq/` and `rr/` topics there, each with its own value), and `--top N` keeps the first N
  topics. Nothing in the document says that it was cut.
- **`--watch` orders every frame anew by `name`, `transport` and `severity`**, so a row moves
  when its value does, and the title line names the options: `[--sort latency --top 5]`. A
  measurement (`latency`, `hz`, `loss`, `bytes`) changes from frame to frame and would make the
  rows jump: it orders them on the first frame after the key was chosen (`--sort` or the `s` key)
  and then every third frame, and in between the rows keep their places; a new row comes after
  them. A frame that a key brings between two of the interval (`p`, `d`, ...) does not
  count as one of the three. A key that changes which rows there are (`a`, `w`, `/`) orders
  them again on its frame. `--json` and `--csv` order every document.
- **Changes are of the whole picture**, as with the filters: the `changes:` line, `changes` of
  the JSON and the exit status of `diff` and `whatif` are what they are without the two. The
  rows of what is gone (`-  /old_topic ... (removed)`) are not rows of the table: they are
  neither counted nor cut, except those of a topic that `--top` hides.
- **`doctor` has its own `--top`**, of the codes of its report, and no `--sort`; `check` and
  `advise` take neither: `transport_viz` exits with status 3, `ros2 transport check` and
  `advise` with 2 and the usage error of the command line (`unrecognized arguments`). The two
  do not take a shortened option name either, so `--top 3` is never read as `--topic 3`.

## Keys of `--watch`

On a terminal `--watch` takes keys; `?` lists them. Besides those that change the view (`d v e
a l f`) and scroll it, three keys change what the options above choose, and the title line shows
them as it shows the options: `[topic: ^/chatter$]`, `[--problems]`, `[--sort latency]`.

| Key | What it does |
|---|---|
| `/` | type a regex of `--topic` on the line of the keys, with the one in use to edit: Enter applies it, Esc leaves the one in use, Backspace takes a character back; an empty regex shows every topic. Enter on a text that is no regex says so and keeps the line open. On a terminal too narrow for the line, the end of what is typed and the cursor stay in sight: the hint goes, an error stands in place of `topic regex` where it fits, and the start of the text is cut (`…`). Esc and a key typed at once are those two keys (so is Alt and a key, which a terminal sends as the same bytes: Alt-q quits, also while typing) |
| `w` | `--problems` on or off |
| `s` | the next key of `--sort`: `transport`, `latency`, `hz`, `loss`, `bytes`, `severity`, then the order by name again. A measurement holds the order for three frames, see [Sorting the rows](#sorting-the-rows) |

- **The options of the command line are where the keys start**: `/` edits the `--topic` given,
  `w` turns a `--problems` given off, and `s` goes on from the `--sort` given. `--transport`,
  `--code`, `--node` and `--top` stay as they were given.
- **The frame after Enter on `/` compares with nothing** (`changes: first frame`): the topics
  the regex hides or shows again are not marked as gone or new. The same holds for `a` when it
  turns `--all` on or off, and what it hides or shows; its step from all to all unfolded
  compares as every frame does.
- **The line of the keys names `/ topic`, `w problems` and `s sort`** before `? help` where the
  terminal is wide enough for the whole line (78 columns in the simple view, 110 in the detailed
  one, 57 under `--matrix`, and one more while paused); on a narrower one it is the line without
  them, and `?` lists them.
- **`--matrix` takes `/` and `w`**, which choose the pairs it counts, and not `s`: the matrix has
  its own order.
- **Without a terminal** (stdout or stdin not one, or `--json`, `--csv`) there are no keys.

## `--watch --publish`: the documents as a topic

With `--publish` ([#318](https://github.com/atinfinity/fastdds_transport_viz/issues/318)), `--watch` also publishes
every frame on `/transport_viz/document` as a `std_msgs/msg/String`: the one-line document that
`--watch --json` prints for that frame, with its `changes` object. `ros2 bag record` then has the
transports in the bag of the data, with the clock of the recorder as every other message:

```
ros2 transport list --watch --stats --publish
ros2 bag record -o run1 -a
```

- **Stdout stays what it is**: the table with its keys, `--json` or `--csv`. The message is the
  line `--json` prints for the same options, so a filter, `--sort`, `--top` and `--all` choose
  what is in it too.
- **The keys of the table reach the documents.** A document goes out with every frame: `p`
  pauses the publishing with the table, after one more document for the frame that shows
  `[PAUSED]`, and a key that asks for a frame at once (`a`, `w`, `s`, `d`, `v`, `e`, `l`, `f`,
  an Enter after `/`) has that frame published too, between two intervals and while paused;
  the scroll keys and `?` observe nothing and publish nothing. The keys that choose what is
  observed or shown, `a`, `/`, `w` and `s`, choose it for the documents from then on; those of
  the view (`d`, `v`, `e`, `l`, `f`) change nothing in them.
- **The topic is in no document.** Its writer is on the tool's own participant, whose endpoints
  the result never has, and its readers (the recorder, a `ros2 topic echo`) are left out with
  it: a recorder would otherwise add a `/transport_viz/document` row, without a publisher, to
  every table. The rest is observed as it is: the recorder's participant and its readers of the
  other topics are those of any node, and the entry of the tool's own participant in
  `participants` (`own: true`) counts one more writer. A `transport_viz` without `--publish`
  shows the topic of another one as any topic.
- **QoS**: reliable, keep last 1, volatile. A recorder that joins later starts with the next
  document.
- **The time in the bag** is the recorder's, when it received the message: 7 to 37 ms after the
  document's `observed_at_ns` on one host
  ([verification log](verification-log.md)). The document has its own `observed_at_ns`.
- **Another name**: the topic is remapped as that of any node, with the binary itself:
  `ros2 run fastdds_transport_viz transport_viz --watch --publish --ros-args -r
  /transport_viz/document:=/other`. The remapped topic is the one left out.
- **Without `--watch` it is an error** (exit status 2, or 3 from `doctor`, `check` and `advise`,
  whose 2 is a verdict): a single document would be gone before a recorder has found the topic.

Every message is a whole document: `--changes-only` and `--numeric` are of
[`ros2 transport bag`](#bag-a-recording-as-a-rosbag2-bag), which writes a recording into a bag
afterwards, at the time of each `observed_at_ns`.

## Exit statuses

| Command | 0 | 1 | 2 | 3 |
|---|---|---|---|---|
| `list`, `codes` | success | the RMW is neither `rmw_fastrtps_cpp` nor `rmw_fastrtps_dynamic_cpp` (the message names it; `list` only), or `list` could not start, such as a DDS Security enclave that is not in the keystore with `ROS_SECURITY_STRATEGY=Enforce` | usage error | |
| `diff` | without changes | with changes | error | |
| `whatif` | no pair moves | a pair moves | error | |
| `doctor` | nothing or info only | the worst is a warning | the worst is an error | usage or runtime failure |
| `check` | every rule holds | a violation | | usage, policy or runtime failure |
| `advise` | it ran, with actions or without | | | usage or runtime failure |
| `bag` | the bag is written | no bag, or not all of the recording | | |
| `unbag` | the recording is written | no recording, or not all of the bag | | |
| `graph` | the graph is written | no graph: no document, no pair, or more edges than the limit | | |

When the binary cannot be found or started, `ros2 transport` exits 1 for `list`, `codes`,
`diff` and `whatif` and 3 for the others. Two statuses are not of this tool: what the argument parser
of `ros2` refuses (an unknown option, a missing `--expect`, `--set` or value, a value of the wrong type or not
among the choices) exits 2 for every command, and an RMW that cannot be loaded when the binary
starts exits 1. The details are in
the sections of [How it works](how-it-works.md) linked below.

On Fast DDS 3.x before 3.6.3 (3.2.x: before 3.2.6), deleting a participant at exit can crash
in a TypeLookup thread (SIGSEGV) after the output is complete. The tool then exits with the
status of the run, as in the table, and prints `warning: SIGSEGV at exit after complete output
ignored` on stderr. The participant stays in the graph of the other nodes until its lease
expires (20 s by default), and a few shared memory files may stay in `/dev/shm`:
`fastdds shm clean` removes them. The same happens on Humble with `rmw_fastrtps_dynamic_cpp` in a
graph under DDS Security ([#649](https://github.com/atinfinity/fastdds_transport_viz/issues/649)).

## `diff`: compare two documents

`ros2 transport diff BEFORE.json AFTER.json` compares two saved `--json` documents (change
a profile or an environment variable, run again, see what moved) without observing
anything: the after snapshot is printed with the pairs that were added (`+`), changed (`~`)
or removed (`-`) marked as in `--watch`, or with `--json` as the after document plus a
`changes` object. Pairs are matched by node names (`--key node`, the default, so a restart
of the nodes is not a change) or by GUIDs (`--key guid`, what `--watch` does); why the node
is the key: [How it works](how-it-works.md#comparing-two-snapshots). `--group` groups the pairs that did not
move ([Grouping the pairs](#grouping-the-pairs---group)), and `--summary` / `--no-summary` are
those of `list` ([The summary line](#the-summary-line---summary)): the line counts the after
document. `--matrix` shows the after document as a matrix
([A matrix of the pairs](#a-matrix-of-the-pairs---matrix)). The web viewer compares two documents the same
way and highlights the result.

```
ros2 transport list --json > before.json
# change the XML profile / FASTDDS_BUILTIN_TRANSPORTS / ..., restart the nodes
ros2 transport list --json > after.json
ros2 transport diff before.json after.json
```

The after snapshot is printed as a table with the mark column of `--watch`: `+` for a pair
that appeared, `~` for one whose transport, confidence, measured transport, selected
locator, measured locators or warnings changed, `-` for a pair that disappeared (a dimmed
ghost row with the labels it had before; a topic that disappeared entirely gets a ghost
topic row). The `changes:` summary line follows the table, and the view options of a
one-shot run apply to both documents before the comparison: `--topic`, `--node`, `--all`
(without it services and raw DDS topics are left out, as when observing), `--no-fold`, `-v`,
`--explain`, `--locators`, `--advise`, `--color`, `--view`, `--wide`. The pair rows are part of the
[detailed view](#simple-and-detailed); the simple one marks the topic rows. `--changes-only`
keeps only the topics with a marked or removed pair. `--problems`, `--transport` and `--code`
apply after the comparison: they choose the rows, not what is compared
([Filtering the pairs](#filtering-the-pairs)), and so do `--sort` and `--top`
([Sorting the rows](#sorting-the-rows)).

**JSON.** With `--json` the output is the after document with the `changes` object of
`--watch --json` added: `added_pairs`, `removed_pairs` and `changed_pairs` (each pair key
carries `topic`, the GUIDs and `writer_node` / `reader_node`; `changed_pairs[].from`
also names the GUIDs the pair had in the before document), plus `key` (`node` or `guid`)
and `before` (`observed_at` and `domain` of the before document). `--changes-only` prunes
`topics` the same way as the table. The document validates against the schema, so
`jq .changes` extracts the bare comparison and the [web viewer](web-viewer.md#comparing-two-documents)
highlights it (it can also compare two documents itself).

**Exit status** follows `diff(1)`: 0 when nothing changed, 1 when something did, 2 on a
usage error, an unreadable file, a document of another `schema_version` or an invalid
one. A domain mismatch between the two documents is only a warning. One of the two
documents may be `-` (stdin); a JSON Lines file written by `--watch --json` counts by its
last document (a note on stderr says so).

## `whatif`: predict a setting

`ros2 transport whatif DOCUMENT.json --set KEY=VALUE` predicts what a setting would change in a
saved `--json` document, without observing or changing anything: the decision rules run on
its endpoints as they are and with the setting, and the pairs that move are marked (`~`) as
in `diff`, with the reason code `whatif-setting`. `--group`
groups the pairs that do not move, and the summary line (`--summary`, `--no-summary`) counts the
prediction, as `--matrix` shows it. How the rules are re-run:
[How it works](how-it-works.md#what-if-predicting-a-setting).

```
$ ros2 transport list --json > talker.json
$ ros2 transport whatif talker.json --set 'builtin_transports=UDPv4@node=^/talker$' \
      --topic '^/(chatter|bounded)$' -v
what-if on talker.json (observed 2026-09-22T04:01:17Z, domain 0): predicted, not observed
  builtin_transports=UDPv4@node=^/talker$: 4 endpoints of 1 participant
measurements of the document are left out

   TOPIC     TYPE                 PUBS  SUBS  TRANSPORT            LATENCY  HZ  LOSS  REASON
       WRITER -> READER                                                  TRANSPORT      LATENCY  HZ  LOSS  REASON
   /bounded  std_msgs/msg/Int32   1     1     DATA_SHARING? x1     -            -     same-host-guid,datasharing-qos-enabled-both,datasharing-domain-ids-match,datasharing-unverified-by-traffic
       /bounded_pub@6dfc8fe8f981(199) -> /bounded_sub@6dfc8fe8f981(198)  DATA_SHARING?  -            -     same-host-guid,datasharing-qos-enabled-both,datasharing-domain-ids-match,datasharing-unverified-by-traffic
~  /chatter  std_msgs/msg/String  1     2     UDPv4 x1, UDPv4? x1  -            -     writer-no-shm-locator,reader-no-shm-locator,same-host-guid,datasharing-disabled-writer,common-udpv4-locator,whatif-setting
       /talker@6dfc8fe8f981(201) -> /listener_udp@6dfc8fe8f981(200)      UDPv4          -            -     writer-no-shm-locator,reader-no-shm-locator,same-host-guid,datasharing-disabled-writer,common-udpv4-locator
~      /talker@6dfc8fe8f981(201) -> /listener@6dfc8fe8f981(202)          UDPv4?         -            -     writer-no-shm-locator,same-host-guid,datasharing-disabled-writer,common-udpv4-locator,whatif-setting

changes: ~1 changed
```

(The document there is `web/sample/sample.json` of the repository, under the name `list --json`
was given; the `shared memory:` lines are left out.) The first lines say on which document it is and how many endpoints
each setting was applied to.

**Settings.** `--set` can be repeated. A `--set` is a key and a value, and after `@` the selectors:

| Setting | What it edits in each endpoint selected |
|---|---|
| `reliability=RELIABLE\|BEST_EFFORT` | the reliability of its QoS |
| `durability=VOLATILE\|TRANSIENT_LOCAL\|TRANSIENT\|PERSISTENT` | the durability of its QoS |
| `datasharing=off` | data-sharing is off |
| `builtin_transports=UDPv4` | the SHM locators of its whole participant are gone, the UDPv4 locators stay as announced; what `FASTDDS_BUILTIN_TRANSPORTS=UDPv4` does |

`@topic=REGEX` and `@node=REGEX` match as `--topic` and `--node` do (a node whose name is unknown never
matches), `@role=writer` or `@role=reader` takes one side; without a selector every endpoint of the document
gets the setting. A transport is set per participant, so `builtin_transports` takes `@node=` only, and
all nodes of a participant that is selected get it. Where two settings overlap, the last one wins. A
setting that selects nothing is an error. `@` separates the selectors: in a regex write `.` for it.
The companion topic of native buffers (`<topic>/_buf_cpu`) is a topic of its own, so a `@topic=` regex
must match it too.

**Refused settings.** Only what the document determines is predicted. `datasharing=auto` and `on`, the other
`builtin_transports` values, `ipc=`, `discovery_range=` and `move=` are refused with the reason: each needs
something nobody announced (whether the type and the history allow data-sharing, the locators
of a transport that is not there, who would discover whom). `builtin_transports=UDPv4` is also refused
for a participant with an endpoint that announces no UDPv4 locator (on Humble, Fast DDS 2.6
[hides it](how-it-works.md#fast-dds-26-ros-2-humble) on one host) or one of UDPv6 or TCP.

**Output.** The view options are those of `diff`: `--topic`, `--node`, `--all`, `--no-fold`, `-v`, `--explain`,
`--locators`, `--advise`, `--changes-only`, `--color`, `--view`, `--wide`. `--topic`, `--node` and `--all`
choose the pairs shown and counted, not the endpoints that get a setting. With `--json` the output is the document with the
predicted verdicts and the `changes` object of `diff` (`key` is `guid`), and the first lines go to
stderr. It validates against the schema, the [web viewer](web-viewer.md#comparing-two-documents)
highlights it, and `check` and `doctor` read it. It does not name the settings. This asserts a policy of the
predicted system:

```
ros2 transport whatif talker.json --set datasharing=off --json |
    ros2 transport check --expect policy.json -
```

**Exit status**: 0 when no pair moves, 1 when one does, 2 on a usage error, an unreadable file, a
document of another `schema_version` or an invalid one, or a setting that is refused. The
document may be `-` (stdin); of a JSON Lines file written by `--watch --json` the last document counts.

## `doctor`: a report by code

`ros2 transport doctor` observes like `list` and prints a short report instead of the
table: each reason or warning code in use, grouped by code, with its pair and topic counts
and its remedy, errors (the pair cannot communicate) first, then warnings, then one line
counting the info codes. The **Problems** tab of the
[web viewer](web-viewer.md#problems) lists the same codes with the same severities. Which
code is an error, a warning or info, and how a problem is counted:
[How it works](how-it-works.md#doctor-a-report-by-code).

doctor takes `--domain`, `--timeout`, `--quiet`, `--stats`, `--topic`, `--node`, `--all`,
`--color`, `--json` and `--top`. It refuses `--watch`, `--interval`, `--csv`, `-v`,
`--explain`, `--locators`, `--advise`, `--wide` and `--list-codes`: run `list -v --explain` on the same
system for the details.

**A saved document.** `transport_viz doctor document.json` reports on a saved `--json`
document (`-` reads stdin; of several in JSON Lines, the last one) and observes nothing, so
it needs no Fast DDS RMW. The filters, `--all`, `--color`, `--json` and `--top` apply;
`--domain`, `--timeout`, `--quiet` and `--stats` are refused. The severities are those of the
binary that reads the document, not those the document carries. A document whose discovery
was still in progress is reported on with a warning on stderr that pairs may be missing.

Example: a best-effort
publisher on `/scan` meets a reliable subscription, and a listener runs with
`FASTDDS_BUILTIN_TRANSPORTS=UDPv4`:

```
$ ros2 transport doctor
transport_viz doctor: 1 error, 3 warnings (12 pairs, 4 topics)

error    qos-incompatible-reliability  1 pair on 1 topic
         /scan
         fix: Offer RELIABLE on the writer or request BEST_EFFORT on the reader: the reliability of the QoS profile passed to create_publisher / create_subscription in ROS 2.
warning  reader-no-shm-locator         6 pairs on 2 topics
         /chatter, /parameter_events
         fix: Enable SHM on the reader's participant: unset FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM <transport_descriptor> to its XML participant profile.
warning  writer-no-shm-locator         2 pairs on 1 topic
         /parameter_events
         fix: Enable SHM on the writer's participant: unset FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM <transport_descriptor> to its XML participant profile.
warning  shm-stale-files               environment
         fix: Run 'fastdds shm clean' to remove the files whose owner is gone.
info     6 codes on 11 pairs (see list -v --explain)
for configuration to apply: transport_viz advise
measurement not enabled (run with --stats)
```

The entries are sorted by severity, then by pair count. A code is counted once per pair
that carries it and lists the topics it occurs on (three of them, then `+N more`). A code
without pairs counts topics (`no-matching-*` on a topic with no partner) or says
`environment` (a document-level warning about the shared memory or the kernel counters of
this host: `shm-stale-files`, `shm-nearly-full`, `udp-receive-buffer-overflow`,
`socket-buffer-too-small`, `interface-whitelist-unknown`). `udp-receive-buffer-overflow` also has a line per socket with its nodes, the
datagrams, the port and the window (`/large_array_sub lost at least 977 datagram(s) on UDPv4
port 7411 (over 6.0 s)`). `--top N` (default 10) shows at most N error and warning entries and counts the
rest; the info codes are one line, with the number of pairs carrying one of them. Without
`--stats` a last line says the run measured nothing, since some warnings only come from
measurement.

**JSON.** `doctor --json` prints a document of its own, not the `--json` snapshot:

```json
{
  "doctor_version": 1,
  "pairs": 12,
  "problems": [
    {
      "code": "qos-incompatible-reliability",
      "description": "The writer offers BEST_EFFORT while the reader requests RELIABLE; Fast DDS does not match them.",
      "pairs": 1,
      "remedy": "Offer RELIABLE on the writer or request BEST_EFFORT on the reader: the reliability of the QoS profile passed to create_publisher / create_subscription in ROS 2.",
      "severity": "error",
      "topics": [
        "/scan"
      ]
    },
    ...
  ],
  "stats": false,
  "topics": 4,
  "worst": "error"
}
```

`worst` is `error`, `warning`, `info` or `none`. `problems` lists every code in use, info
included and whatever `--top` says, in the order of the text report; `remedy` is null for a
code without one. The problem `udp-receive-buffer-overflow`, and no other, also has
`overflows` (a list of `guid_prefix`, `nodes`, `kind`, `port` and `drops`, as in the `host`
object of the snapshot) and `window_s`.

`doctor --json` carries the severity of each code, and the `--json` snapshot that of every
code it mentions as `reason_code_severities` (same keys as `reason_code_descriptions`).
`--list-codes` does not carry it.

**Exit status**: 0 with no code or only info codes, 1 when the worst is a warning, 2 when it
is an error, 3 on a usage error or a runtime failure (another RMW, an exception, a document
that cannot be read, an interrupted run, output that cannot be written). Two cases
keep their own status: `ros2 transport doctor` with an option or a value that the argument
parser of `ros2` refuses exits 2, and an RMW that cannot be loaded when the binary starts exits
1 from rcl before the tool runs.

## `check`: a policy of expected transports

`ros2 transport check --expect POLICY.json` checks a policy file against what it observes,
or against a saved `--json` document given after it (nothing is observed then), and prints
one line per violation. Each rule selects pairs by `topic` and / or `node` regex and asserts
the allowed `transport`s, `forbid_codes`, `max_latency_us`, `max_loss` (both need
`--stats`) on every pair it selects, or `min_pairs`, how many of them have a transport (a
`NONE` pair is not counted); a rule that selects no pair fails. The policy file and how a rule
is evaluated: [How it works](how-it-works.md#check-a-policy-of-expected-transports). A CI job
or a launch test can assert the transports of a system with it. From a Python test,
see [Asserting transports in tests](testing.md).

check observes like `doctor` and takes `--domain`, `--timeout`, `--quiet`, `--stats`,
`--topic`, `--node`, `--all`, `--color` and `--json`. The view options apply before the
rules, so a rule only sees what `list` with the same options would show (services and
native-buffer companion topics need `--all`). Given a saved `--json` document after the
options (`-` reads stdin; a JSON Lines file counts by its last document), it observes
nothing and checks that document, as `diff` reads its two; `--domain`, `--timeout`,
`--quiet` and `--stats` are refused then. It refuses `--watch`, `--interval`, `--csv`, `-v`,
`--explain`, `--locators`, `--advise`, `--wide` and `--list-codes` in both cases.

```
$ ros2 transport check --expect policy.json web/sample/sample.json
transport_viz check: 4 violations (4 rules, 28 pairs)

rule 1 (topic ^/chatter$) /chatter /talker -> /listener_udp: transport expected one of SHM, DATA_SHARING, got UDPv4
rule 2 (topic ^/bounded$) /bounded /bounded_pub -> /bounded_sub: max-latency expected <= 100 us, got 126.6 us
rule 3 (topic .*) /rosout: forbidden-code expected not no-matching-reader, got no-matching-reader
rule 4 (node ^/controller_server$): no-match expected at least one pair, got no pair
```

Each line names the rule (its position in `rules`, from 1, and its selectors), the topic and
the pair when there is one, the kind of violation (`transport`, `forbidden-code`,
`max-latency`, `max-loss`, `min-pairs`, `no-match`, `not-measured`), what the rule expected
and what was found. Without a violation the first line says `no violations`.

When discovery was still in progress at the end of the observation, or of the one a saved
document holds, a warning on stderr says so, as for the table, and `discovery_complete` is
false in the JSON. The verdict stays that of the pairs that were seen.

**JSON.** `check --json` prints a document of its own:

```json
{
  "check_version": 1,
  "discovery_complete": true,
  "domain_id": 0,
  "ok": false,
  "pairs": 28,
  "rules_total": 4,
  "violations": [
    {
      "actual": "UDPv4",
      "expected": "one of SHM, DATA_SHARING",
      "kind": "transport",
      "reader_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.14.04",
      "reader_node": "/listener_udp",
      "rule": 1,
      "topic": "/chatter",
      "writer_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.14.03",
      "writer_node": "/talker"
    },
    ...
  ]
}
```

`topic` is null for `no-match` and `min-pairs`, the four pair fields for those and for a
forbidden unmatched reason of a topic without pairs. `expected` and `actual` are the texts
of the line above. `discovery_complete` is `discovery.complete` of the snapshot, null for a
document without it. `discovery.complete` is false when an endpoint a node announced in
`ros_discovery_info` was not discovered (`discovery.announced_not_discovered`), and also when a
live participant had no endpoint discovered at all (`discovery.participants_without_endpoints`,
[#405](https://github.com/atinfinity/fastdds_transport_viz/issues/405)): over a slow link a
participant arrives before its endpoints, and the run's quiet stop waits up to 2 s for them.
The tool's own participants, Discovery Servers and another instance's observer have no
endpoints by design and are not counted. `discovery.stopped_on` is `quiet` for such a run too.

**Exit status**: 0 when every rule holds, 1 on a violation, 3 on a usage error, a policy
error, an unreadable document or a runtime failure (another RMW, an exception, an output
that cannot be written). An observation interrupted by SIGINT or SIGTERM has no verdict and
exits 3 as well, and so do a domain outside 0 to 232 and a second `--expect`. As with
doctor, what the argument parser of `ros2` refuses (a missing `--expect` too) exits 2, and
an RMW that cannot be loaded when the binary starts exits 1 from rcl before the tool runs.

**In a launch test.** The check is a process with an exit status, so a package asserts its
own transports by starting its nodes and the check in a launch test and testing that status:

```python
import unittest

import launch
import launch_ros.actions
import launch_testing.actions
import launch_testing.asserts
import pytest


@pytest.mark.launch_test
def generate_test_description():
    check = launch.actions.ExecuteProcess(
        cmd=['ros2', 'run', 'fastdds_transport_viz', 'transport_viz', 'check',
             '--expect', '/path/to/policy.json', '--timeout', '10'],
        output='screen')
    return launch.LaunchDescription([
        launch_ros.actions.Node(package='demo_nodes_cpp', executable='talker'),
        launch_ros.actions.Node(package='demo_nodes_cpp', executable='listener'),
        launch.actions.TimerAction(period=3.0, actions=[check]),
        launch_testing.actions.ReadyToTest(),
    ]), {'check': check}


class TestCheck(unittest.TestCase):

    def test_check_ends(self, proc_info, check):
        proc_info.assertWaitForShutdown(process=check, timeout=60)


@launch_testing.post_shutdown_test()
class TestCheckExit(unittest.TestCase):

    def test_exit_status(self, proc_info, check):
        launch_testing.asserts.assertExitCodes(proc_info, process=check)
```

The delay gives discovery a head start; `--timeout` bounds the observation. A latency or
loss rule also needs `--stats` (and a longer `--timeout`) on the check and
`FASTDDS_STATISTICS` on the nodes ([statistics](statistics.md)).

## `advise`: configuration to apply

`ros2 transport advise` turns the remedies into configuration to apply: the XML profile, the
environment line, the container option, the command or the QoS line for what it observes
(or for a saved `--json` document given after the options, `-` reads stdin), each with the nodes it is for and a note on what else
it changes. For a socket buffer the kernel caps or overflows it prints the `sysctl` line with
the value (root, and for the whole host), and with `--stats` the `fastdds.max_message_size` profile for
the writers of datagrams in many IP fragments. `--kind xml` prints that file alone, to redirect. It changes nothing itself,
prints nothing for a normal state, and marks what is right only under a condition you have to
confirm. What to confirm and what is not printed:
[How it works](how-it-works.md#advise-configuration-to-apply).

advise takes `--domain`, `--timeout`, `--quiet`, `--stats`, `--topic`, `--node`, `--all`,
`--color`, `--json`, `--kind` and `--target`; `--json` and `--kind` exclude each other, and the
first four are refused with a document. It refuses `--watch`, `--interval`, `--csv`, `-v`,
`--explain`, `--locators`, `--advise`, `--wide` and `--list-codes`. The `--advise` of `list` is another
thing: it adds the remedies as prose to the table.

`--target` is the ROS 2 distribution of the observed nodes, not of the tool: the profiles
variable is `FASTRTPS_DEFAULT_PROFILES_FILE` on Humble and Jazzy and
`FASTDDS_DEFAULT_PROFILES_FILE` from Kilted on, and Humble's binaries have no statistics
module. It defaults to `ROS_DISTRO`, else to the distribution the tool was built for.

`--kind KIND` prints the artifacts of one kind alone, for a file or a shell. Options after the
preferred one are commented out, as is the `unset` that needs a condition to hold, and the
topics and nodes are comments. `code` mixes C++ and Python in one stream, each part under a
comment with its language: it is for reading, not for a pipe.

```
$ ros2 transport advise --node '^/listener_udp$' --topic '^/chatter$' --kind xml > shm.xml
```

With no action of that kind stdout is empty and stderr says so. There is no merging with a
profiles file the nodes already have: copy the elements into it by hand. The profile that
names transports (the SHM one) replaces
the transports `FASTDDS_BUILTIN_TRANSPORTS` or another profile chose; the message size profile
names none.
`ROS_AUTOMATIC_DISCOVERY_RANGE` keeps its effect; on Humble `ROS_LOCALHOST_ONLY=1` adds its own
transports, and the node listens on every interface instead of on 127.0.0.1 only.

```
$ ros2 transport advise --target jazzy --topic '^/chatter$' --node '^/listener_udp$' web/sample/sample.json
transport_viz advise: 4 actions, 0 codes without one (target jazzy)

[1] env  reader-no-shm-locator  (alternative 1 of 2)
    topics: /chatter
    nodes:  /listener_udp (reader)

        # Only when these nodes and those they talk to on the machine share /dev/shm ("stat -c %d:%i /dev/shm" prints the same where each of them runs):
        # unset FASTDDS_BUILTIN_TRANSPORTS

    apply: When the condition holds, run the last line without its # where the nodes start (and drop the variable from the launch file, service or container that sets it), then restart them.
    note:  Helps only when the variable turned SHM off; use the profile when an XML file or the program did. Conditional: only when ...

[2] xml  reader-no-shm-locator  (alternative 2 of 2)
    ...
[3] env  reader-no-shm-locator  (alternative 2 of 2)
    topics: /chatter
    nodes:  /listener_udp (reader)

        # Only when these nodes and those they talk to on the machine share /dev/shm ...
        ftv_profiles="$(realpath -e -- "<FILE>")" && export FASTRTPS_DEFAULT_PROFILES_FILE="$ftv_profiles"
    ...
[4] command  shm-stale-files

        fastdds shm clean
    ...
```

| Kind | What it is | For |
|---|---|---|
| `xml` | a Fast DDS profiles file; save it as the `<FILE>` of the `env` action that goes with it | `*-no-shm-locator` (SHM and UDPv4 in the participant profile), `udp-fragmentation-heavy` (the property `fastdds.max_message_size` of the participant) |
| `env` | shell lines to run where the node starts | the line that loads the file above, `unset FASTDDS_BUILTIN_TRANSPORTS` (commented out, see below), `FASTDDS_BUILTIN_TRANSPORTS=UDPv4` for a split IPC namespace, `FASTDDS_STATISTICS` (`stats-not-enabled-on-writer`), the shipped `statistics.xml` (`stats-writer-instance-limit-suspected`) |
| `container` | an option of `docker run`, or a key of a compose service | `shm-ipc-namespace-split`, `host-id-match-but-ip-differs` (`ipc: host`), `shm-nearly-full` (`shm_size`) |
| `command` | a command to run once | `shm-stale-files`, `shm-nearly-full` (`fastdds shm clean`), `socket-buffer-too-small`, `udp-receive-buffer-overflow` (`sysctl -w net.core.rmem_max=...`) |
| `code` | the rclcpp and the rclpy line that changes a QoS policy | `qos-incompatible-reliability`, `qos-incompatible-durability` |

An error or warning code with a remedy but without an artifact is listed under `no action`
with that remedy. A code whose artifact is withheld is listed there with the reason,
and without the remedy when that is what is withheld (bringing SHM back, for example).

**Alternatives.** Actions marked `alternative 1 of 2` solve the same problem: apply one option,
1 being preferred, with all its actions (option 2 above is the file and the line that loads it;
an option of kind `code` is one change in two languages).

**JSON.** `advise --json` prints a document of its own
([schema/transport_viz_advise.schema.json](https://github.com/atinfinity/fastdds_transport_viz/blob/main/schema/transport_viz_advise.schema.json)):

```json
{
  "actions": [
    {
      "alternative_group": "no-shm",
      "apply": "When the condition holds, run the last line without its # where ...",
      "caveat": "Helps only when the variable turned SHM off; ...",
      "codes": ["reader-no-shm-locator"],
      "content": "# Only when these nodes ...:\n# unset FASTDDS_BUILTIN_TRANSPORTS\n",
      "kind": "env",
      "option": 1,
      "placeholders": [],
      "scope": {"nodes": ["/listener_udp"], "side": "reader", "topics": ["/chatter"]}
    },
    ...
  ],
  "advise_version": 1,
  "prose": [
    {
      "code": "reader-no-shm-locator",
      "remedy": null,
      "topics": ["/imu"],
      "withheld": "the node uses UDPv6 or TCP, so its transports were chosen: ..."
    }
  ],
  "target": "jazzy"
}
```

`scope.side` is `writer`, `reader`, `both`, `either` (one side of each pair is enough) or null
for an action on the environment. `alternative_group` and `option` are null for an action that
stands alone. `placeholders` lists what to replace in `content` (`<FILE>`, `<SIZE>`).
`withheld` is null for a code that never has an artifact, and `remedy` is null where the
remedy itself is what is withheld. The action for `udp-receive-buffer-overflow` (or its entry
in `prose`, when the command is withheld) also has `overflows` and `window_s`, as in
`doctor --json`, and its text the same lines after `lost:`. Its `scope.nodes` are the nodes
that lost datagrams, `participant <guid prefix>` for one without a known name, although the
command is for the host; the action for `socket-buffer-too-small` alone has none.

**Exit status**: 0 when it ran, with actions or without (`doctor` is the one with a verdict),
3 on a usage error, an unreadable document or a runtime failure. An observation interrupted
by SIGINT or SIGTERM prints nothing and exits 3: what it has not seen yet could make an action
harmful. As with doctor, what the argument parser of `ros2` refuses exits 2, and an RMW that cannot
be loaded when the binary starts exits 1. A discovery still in progress is a warning on stderr.

## `bag`: a recording as a rosbag2 bag

`ros2 transport bag RECORDING -o BAG_DIR` writes a recording of `--watch --json`
([Recording and replaying](web-viewer.md#recording-and-replaying)) into a rosbag2 bag, so that the
transports play next to the data. `-` reads the recording from stdin until it ends or Ctrl-C:

```
ros2 transport list --watch --json | ros2 transport bag - -o run1_transport
```

The bag has one topic, `/transport_viz/document` (`--topic`), of `std_msgs/msg/String`: one document
per message, as recorded, at the time of its `observed_at_ns` (`observed_at` in nanoseconds), or
of its `observed_at` in whole seconds in a recording of a version before that key
([#319](https://github.com/atinfinity/fastdds_transport_viz/issues/319)). Nothing is observed or published, and the
recording stays what the viewer replays. Other lines are skipped and counted, and the bag is read back
after writing. To have the documents in the bag of the data while it is recorded, see
[`--watch --publish`](#--watch---publish-the-documents-as-a-topic).

| Option | |
|---|---|
| `-o`, `--output BAG_DIR` | the directory of the bag, which must not exist |
| `--topic NAME` | the topic, a full name (default `/transport_viz/document`) |
| `--storage ID` | `mcap` or `sqlite3`; default: that of rosbag2, `sqlite3` on Humble and `mcap` on Jazzy and later. On Humble `mcap` needs `ros-humble-rosbag2-storage-mcap` |
| `--storage-preset-profile NAME` | of the storage, e.g. `zstd_fast` of `mcap`, to compress |
| `--time-offset SECONDS` | added to every time, for a bag with another clock |
| `--changes-only` | write a document only when its pairs differ from those of the document written before it |
| `--numeric` | also write numbers that a tool can plot, on topics beside the document topic |

`--changes-only` ([#316](https://github.com/atinfinity/fastdds_transport_viz/issues/316)) keeps the
bag small over a long run: the first document is always written, and after it only a document in
which a pair was added, removed or changed. A pair is changed where `--watch` marks it with `~`:
its transport, confidence, measured transports, locators or warnings differ. The counters and rates
of a pair (`bytes`, `packets`, `delivered_per_s`, latency) differ in every document and do not
count, nor do the reason codes, the endpoints without a pair and the rest of the document. The
documents left out are counted on stderr. A document that is written is whole, with the rates of
its moment, but the bag no longer has the rates in between. The comparison is of the pairs in the
documents: in a recording made with a filter or `--top`, a pair that comes into the view or leaves
it is a change, and a change of a pair it hides is none.

`--numeric` ([#316](https://github.com/atinfinity/fastdds_transport_viz/issues/316)) adds topics of numbers,
for a tool that plots numbers and not text (PlotJuggler, Foxglove, `rqt_plot`). Without it the bag
is as before. The topics are beside the document topic, `/transport_viz/...` by default and
`/a/...` with `--topic /a/b`:

| Topic | Type | |
|---|---|---|
| `pairs/total` | `std_msgs/msg/UInt32` | the pairs in the document |
| `pairs/shm`, `pairs/data_sharing`, `pairs/udpv4`, `pairs/udpv6`, `pairs/tcpv4`, `pairs/tcpv6`, `pairs/none` | `std_msgs/msg/UInt32` | the pairs whose `transport` is that one, 0 where there is none |
| `warnings` | `std_msgs/msg/UInt32` | the pairs with at least one code in `warnings` |
| `delivered_per_s` | `std_msgs/msg/Float64` | the sum of `measured.delivered_per_s` of the pairs that have one: samples per second |
| `bytes` | `std_msgs/msg/Float64` | the bytes of the `measured` column, added up |

Every document gives one message on each topic, at the time of the document, also a document that
`--changes-only` leaves out: the numbers stay a line without gaps while the documents are few.
`delivered_per_s` and `bytes` have messages only for a document with
[statistics](statistics.md) (`--stats`). `bytes` is no rate, the documents have none: it is what
was counted while the pairs were observed, and falls when a pair is gone or comes back. Fast DDS
counts per participant and locator, so the bytes that a writer's participant sent to a locator are
added once, however many pairs share them; the traffic of the protocol and of topics a filter left
out is in the number. The counts are of the pairs in the documents, as the comparison of
`--changes-only`. A document topic that is itself one of these names is refused.

It needs `rosbag2_py`, which `ros-base` and the desktop have and the published Docker image does not
(`apt install ros-$ROS_DISTRO-rosbag2-py ros-$ROS_DISTRO-rosbag2-storage-default-plugins`).
How to play the bag is in [Next to a bag](web-viewer.md#next-to-a-bag), and
[`unbag`](#unbag-a-bag-back-as-a-recording) writes its documents back as a recording.

## `unbag`: a bag back as a recording

`ros2 transport unbag BAG -o RECORDING` is the other way
([#317](https://github.com/atinfinity/fastdds_transport_viz/issues/317)), for someone who was only given
the bag: it writes the documents of `/transport_viz/document` (`--topic`) as JSON Lines, the
recording that the viewer [replays](web-viewer.md#recording-and-replaying). `-o -` writes to stdout:

```
ros2 transport unbag run1_transport -o rec.jsonl
ros2 transport unbag run1_transport -o - | tail -n 1 > last.json    # the last document
```

`BAG` is the directory of a bag, or a file of it (`.mcap`, `.db3`), of `ros2 transport bag` or of
any tool of rosbag2: a bag merged with the data, or one that `ros2 bag record` made of the topic.
A line is the text of a message as it is, in the order of the times in the bag. The time itself
is not written, each document has its own `observed_at`, so a `--time-offset` of `bag` leaves
no trace in the recording. The recording of a bag written without `--changes-only` has the
documents of the recording it was made of, and is that recording byte for byte where every line of
it was a document with a time that a bag can hold, none older than the one before it, no line had
white space around its document or a carriage return (CRLF line ends), and the last ended with a
line end. `bag` leaves out the other lines, and a document whose time, with the `--time-offset`,
is before 1970 or after 2262-04-11, and counts those documents on stderr. It strips the white
space and the carriage return around each line, and puts a document that is older than the one
before it at its time. The other topics are not read, those of `--numeric` among them. A message
that is no document is skipped and counted on stderr, and a document over several lines is written
as one.

A compressed bag (`ros2 bag record --compression-mode message` or `file`) is read as well, where
its `metadata.yaml` is there to say so. Of a bag compressed by file rosbag2 leaves the decompressed
files in the directory of the bag.

| Option | |
|---|---|
| `-o`, `--output RECORDING` | the file to write, which must not exist; `-` for stdout |
| `--topic NAME` | the topic of the documents (default `/transport_viz/document`) |

It refuses a bag without the topic, naming the topics of `std_msgs/msg/String` that the bag has,
and a topic of another type. Without a document there is no file. It needs `rosbag2_py`, as `bag`.

## `graph`: a document as Mermaid or DOT

`ros2 transport graph DOCUMENT.json` writes the graph of a saved `--json` document as text that
becomes a picture in an issue, a design document or a review: [Mermaid](https://mermaid.js.org/),
which GitHub and many documentation sites render, or DOT of [Graphviz](https://graphviz.org/) for
larger graphs and for SVG or PDF. Nothing is observed and `transport_viz` is not run; `-` reads the
document from stdin.

```bash
ros2 transport list --json > now.json
ros2 transport graph now.json --topic '^/(chatter|bounded)$'      # Mermaid
ros2 transport graph now.json --format dot | dot -Tsvg -o now.svg
ros2 transport list --json | ros2 transport graph -
```

The first command, for `web/sample/sample_all.json`, writes

```mermaid
flowchart LR
    subgraph h0["6dfc8fe8f981"]
        n0["/bounded_pub"]
        n1["/bounded_sub"]
        n2["/listener"]
        n3["/listener_udp"]
        n4["/talker"]
    end
    n0 -->|"DATA_SHARING, 1 topic"| n1
    n4 -->|"SHM, 1 topic"| n2
    n4 -->|"UDPv4, 1 topic"| n3
    linkStyle 0 stroke:#ff7f0e
    linkStyle 1 stroke:#2ca02c
    linkStyle 2 stroke:#2681c4
```

and with `--format dot`

```dot
digraph transport {
    rankdir=LR;
    node [shape=box, style=rounded];
    subgraph cluster_h0 {
        label="6dfc8fe8f981";
        n0 [label="/bounded_pub"];
        n1 [label="/bounded_sub"];
        n2 [label="/listener"];
        n3 [label="/listener_udp"];
        n4 [label="/talker"];
    }
    n0 -> n1 [label="DATA_SHARING, 1 topic", color="#ff7f0e"];
    n4 -> n2 [label="SHM, 1 topic", color="#2ca02c"];
    n4 -> n3 [label="UDPv4, 1 topic", color="#2681c4"];
}
```

- **Nodes** are in a box per host. An endpoint without a node name belongs to the node of its
  participant, or is drawn as `participant <GUID prefix>`, as in the [web viewer](web-viewer.md). Only
  nodes with a pair are drawn. The boxes are hosts only: the document does not say which IPC namespace
  a process is in, so a split shows as its warning.
- **An edge** is drawn per writer node, reader node and transport, labelled with the transport and the
  number of topics it stands for (entries of `topics`, so a service counts by its DDS topics), in the
  colour that the web viewer gives the transport. `SHM?` has a pair that is only `likely`. A native-buffer
  companion topic (`<topic>/_buf_cpu`) that is folded into its parent topic is not counted.
- **A warning** of a pair makes its edge dashed and adds a line `! code, ...` with the label in red.
  `ros2 transport codes` explains a code.

| Option | Meaning |
|---|---|
| `--format mermaid\|dot` | the format; default `mermaid` |
| `--topic REGEX` | only the pairs of topics whose name matches |
| `--node REGEX` | only the pairs whose writer or reader is of a node whose name matches |
| `--max-edges N` | no graph of more edges; `0` for no limit. Default: 200 for `mermaid`, no limit for `dot` |

`--topic` and `--node` are regular expressions of Python, searched in the name as it is drawn, i.e.
with control characters in their visible form. What else is in the graph is decided where the document
is made, e.g. by `--all`.

Mermaid refuses a large graph (by default 500 edges or 50,000 characters). Above `--max-edges` nothing
is written and the message names the ways out: `--topic` or `--node`, `--format dot`, or a higher limit.
`--max-edges` counts edges only: with very long names Mermaid may still refuse a text of more than its
50,000 characters, and then `--topic`, `--node` or `--format dot` help as well.

The graph differs from that of the web viewer in three ways:

- a node is identified by its host and its name, so one name on two hosts is two nodes, where the
  viewer draws one;
- a `likely` pair marks its edge with `?` and does not get an edge of its own, as it does in the viewer;
- `--topic` and `--node` match the name in its visible form, the filters of the viewer the name as
  it is.

Names come from the network or from a document of somebody else. They are written only inside quoted
labels, with control characters in the visible form of the [text output](#names-with-control-characters) and what
the format could read as syntax escaped (in Mermaid as `#34;`), and no identifier is made of a name.

## `transport_viz_hosts`: the documents of several hosts as one {#transport_viz_hosts-the-documents-of-several-hosts-as-one}

`transport_viz_hosts` asks the `transport_viz_web` of every host for `/latest.json` and prints one
merged document ([#556](https://github.com/atinfinity/fastdds_transport_viz/issues/556), part of
[#539](https://github.com/atinfinity/fastdds_transport_viz/issues/539)). It is a separate executable, not a
`ros2 transport` command. Each host runs its own `transport_viz_web` (see the
[web viewer](server.md#agent-and-clock-header)); the tool only reads from them and observes nothing itself.

```bash
ros2 run fastdds_transport_viz transport_viz_hosts \
    --agent http://192.0.2.10:8765 --agent http://192.0.2.20:8765 --json
```

| Option | Meaning |
|---|---|
| `--agent URL` | `http://HOST[:PORT]` of one agent (port 80 if omitted); repeat for every host. At least one is required, only `http` is accepted, and the same URL twice (apart from a trailing `/`) is an error |
| `--json` | print the merged document once and exit; without it the tool keeps running and [serves](#transport_viz_hosts-serving) the merge over HTTP |
| `--bind ADDR` / `--port N` / `--poll SEC` | serving mode only: address (default `127.0.0.1`), port (default 8766, 0 for a free one) and seconds between the GETs of one agent (default 1) |
| `--samples N` | GETs per agent for the clock estimate, default 16 (at least 1); sampling stops early, keeping the samples taken, once `--timeout` has passed since the first request |
| `--timeout SEC` | socket timeout of one request, and the time budget for taking samples from one agent, default 5 (must be positive); an agent that answers normally takes at most about twice this (the timeout applies to each socket operation, so one that sends very slowly can take longer) |

The agents are asked in parallel, each over one connection. The answer with the smallest round
trip gives the clock offset of that host, and the body of the last answer is its document.

The output is one JSON document (its schema is `schema/transport_viz_hosts.schema.json`) with
`merged_schema_version: 1` and these keys:

- `hosts`: one entry per `--agent`, in the order of the options, with an `id`, the `name` the agent
  reports, its `state` (`connected`, `unreachable` or `incompatible`, with an `error` for the last two),
  the `clock` estimate (left out when the agent sends no time header) and the agent's own `document`.
- `participants`: every DDS participant with its `owner` and `ownership`: `assigned` (one agent
  owns it), `ambiguous` (several agents claim it) or `unclaimed` (none does), plus `claimed_by` and `seen_by`.
- `pairs`: the pairs of all agents merged by `(domain, writer GUID, reader GUID)`, with the
  `views` of the agents, the `authority` (the agent that owns both ends, or null) and `flags`:
  `views-disagree`, `one-sided` and `ambiguous`.
- `warnings`: problems of the whole, such as `host-id-collision`.

The rules behind these (who owns a participant, which view counts for a pair, why views are kept and not
voted on) are in the [multi-host design](multi-host-design.md#merging-pairs).

The agents are reached over plain HTTP, without authentication or encryption. Keep each
`transport_viz_web` on its default `--bind 127.0.0.1` and reach it through an SSH tunnel, as the
[web viewer page](server.md#agent-and-clock-header) advises for a `--bind` that is not loopback:

```bash
ssh -N -L 8765:127.0.0.1:8765 user@192.0.2.10 &
ssh -N -L 8766:127.0.0.1:8765 user@192.0.2.20 &
ros2 run fastdds_transport_viz transport_viz_hosts \
    --agent http://127.0.0.1:8765 --agent http://127.0.0.1:8766 --json
```

A host that cannot be used does not stop the others: it appears in `hosts` with its `state`, and a line
`warning: ...` is written to stderr for it, and for agents that report the same name.

| Exit status | Meaning |
|---|---|
| 0 | at least one agent answered with a document (state `connected` or `incompatible`) |
| 1 | no agent answered |
| 2 | bad arguments (no `--agent`, a URL that is not `http://HOST[:PORT]`, `--samples` below 1, `--timeout` or `--poll` not positive, `--port` outside 0-65535, the same `--agent` twice) |

### Serving mode {#transport_viz_hosts-serving}

Without `--json`, `transport_viz_hosts` stays up and serves the merge over HTTP on `--bind`:`--port`
(default `127.0.0.1:8766`). One thread per agent polls `/latest.json` every `--poll` seconds and keeps its clock
estimate across polls; `--samples` is then the number of recent GETs the estimate looks at.

| Route | Answer |
|---|---|
| `/merged.json` | the merged document; 503 until the first merge exists |
| `/merged/events` | Server-Sent Events: the merged document, sent again only when it changed apart from `observed_at_ns` |
| `/hosts/<id>/latest.json` | the document of one agent, unchanged; 404 for an unknown `id`, 503 while that agent has no document |
| `/hosts/<id>/events` | Server-Sent Events: the same document of one agent, sent on connect and again only when that agent's document changed; 404 for an unknown `id`. When the agent turns `stale` or `unreachable`, a `status` event `{"state", "message"}` is sent once and the stream stays open (a new subscriber gets it first); when the agent is back, a `document` event follows. `ended` means the server stopped. The route is 404 until the first successful poll of that agent after the server starts, so clients retry |
| `/` | 302 to `/index.html?live=merged` when the web viewer is found (`web/` next to the source tree or the installed `share/<pkg>/web`); 404 with a text note otherwise |
| the viewer's static files (`/index.html`, `/merged.js`, ...) | served read-only when the viewer is found; what the install excludes (`serve.py`, `README.md`, `test/`, `*.d.ts`) is 404 |
| anything else, including `/latest.json`, `/events`, `/metrics` | 404 |

A host `state` is `connected` (documents keep arriving; a failed GET within 3 x the interval between
documents does not change it), `stale` (GETs work but the document has not advanced for
more than 3 x that interval; it is still merged) or `unreachable` (no document yet, the last GET failed while there are
too few documents to know the interval, or GETs have failed for more than 3 x that interval; the document is
dropped), besides `incompatible`. The server has no authentication or
encryption: a `--bind` that is not a loopback address prints a warning on stderr, so keep the default or use an
SSH tunnel.

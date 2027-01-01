# Troubleshooting by symptom

<!-- The test test_decision reads only the backticked words in the 2nd column of table rows,
     per section ({#anchor}). Every code of `ros2 transport codes` must appear at least once. -->

Find the symptom, then the codes the tool printed for it. Run `ros2 transport --explain` to
see the codes, and read the text of each with `ros2 transport codes`. The "Go to" column
points to the section or the setting that deals with it; the cases with a reproduction are in
[Common pitfalls](pitfalls.md). Every code with its description and remedy is on [Reason codes](reason-codes.md).

## SHM was expected, UDP is shown {#shm-not-used}

| What the tool prints | Codes | Go to |
|---|---|---|
| IPC namespaces differ between the nodes | `shm-ipc-namespace-split`, `shm-ipc-namespace-split-but-delivered`, `shm-ipc-namespace-split-but-non-shm-traffic` | [Containers](pitfalls.md#containers-without-a-shared-ipc-namespace) |
| A SHM port is not visible or collides | `shm-port-collision`, `shm-reader-port-not-visible`, `shm-writer-port-not-visible`, `shm-not-visible` | [Containers](pitfalls.md#containers-without-a-shared-ipc-namespace) |
| One side has no SHM locator | `writer-no-shm-locator`, `reader-no-shm-locator` | `FASTDDS_BUILTIN_TRANSPORTS` |
| A data-sharing segment is not visible | `datasharing-reader-segment-not-visible`, `datasharing-writer-segment-not-visible` | [Data-sharing page](data-sharing.md) |
| Files of killed nodes in /dev/shm | `shm-stale-files`, `shm-nearly-full` | [Stale files](pitfalls.md#stale-files-of-killed-nodes) |
| The measured transport is not the predicted one | `measured-transport-mismatch` | [Statistics page](statistics.md) |

## Slow between containers {#slow-in-docker}

For the Docker and Kubernetes configurations and what each gives, see [Containers and Kubernetes](containers.md).

| What the tool prints | Codes | Go to |
|---|---|---|
| Same machine, but the pair is on UDP | `different-host`, `common-udpv4-locator`, `common-udpv6-locator`, `measured-udpv4-traffic`, `measured-udpv6-traffic` | [Containers](pitfalls.md#containers-without-a-shared-ipc-namespace) |
| The host is the same by id, but differs by address | `host-id-match-but-ip-differs` | [Containers](pitfalls.md#containers-without-a-shared-ipc-namespace) |

## Both nodes run and nothing arrives {#no-data}

| What the tool prints | Codes | Go to |
|---|---|---|
| The QoS of the two sides do not match | `qos-incompatible`, `qos-incompatible-reliability`, `qos-incompatible-durability`, `qos-incompatible-deadline`, `qos-incompatible-liveliness`, `qos-incompatible-ownership`, `qos-incompatible-partition`, `qos-incompatible-but-delivered` | [QoS](pitfalls.md#qos-that-does-not-match) |
| A topic has a writer or a reader only | `no-matching-writer`, `no-matching-reader` | [QoS](pitfalls.md#qos-that-does-not-match) |
| The type names or hashes differ | `type-name-mismatch`, `type-name-mismatch-but-delivered`, `type-hash-mismatch`, `type-information-mismatch`, `type-information-mismatch-but-delivered` | [How it works](how-it-works.md#decision-rules) |
| No transport is shared | `no-common-transport` | [How it works](how-it-works.md#decision-rules) |
| An interface whitelist matches nothing | `interface-whitelist-unknown` | [Whitelist](pitfalls.md#an-interface-whitelist-entry-that-matches-nothing) |
| Nothing was seen on the wire | `no-traffic-observed` | Make the writer publish during the run, or use a longer `--timeout` |
| Samples are lost between containers | `shm-ipc-namespace-split` | [Containers](pitfalls.md#containers-without-a-shared-ipc-namespace) |

## Works on one host, not across hosts {#works-on-one-host-not-across}

| What the tool prints | Codes | Go to |
|---|---|---|
| The two sides are judged to be on different hosts | `different-host`, `shm-locators-ignored-across-hosts` | [Containers](pitfalls.md#containers-without-a-shared-ipc-namespace) |
| Only IPv6 or TCP locators are shared | `remote-udpv6-only`, `common-tcpv4-locator`, `common-tcpv6-locator` | [How it works](how-it-works.md#hosts-and-addresses) |
| Traffic took another interface of a multi-homed host | `measured-locator-mismatch` | [Whitelist](pitfalls.md#an-interface-whitelist-entry-that-matches-nothing) |
| Multicast does not reach | `multicast-unavailable`, `discovery-multicast-over-wifi` | [Discovery](pitfalls.md#when-discovery-is-the-load) |
| The whitelist drops the interface | `interface-whitelist-unknown` | [Whitelist](pitfalls.md#an-interface-whitelist-entry-that-matches-nothing) |

## Large messages arrive late or not at all {#large-messages-late}

| What the tool prints | Codes | Go to |
|---|---|---|
| Packets are lost on the link | `rtps-packets-lost`, `udp-fragmentation-heavy` | [Lossy link](pitfalls.md#large-messages-over-a-lossy-link) |
| The kernel drops UDP or fragments | `udp-receive-buffer-overflow`, `ip-reassembly-failed`, `socket-buffer-too-small`, `host-counters-unreadable` | [Receive buffer](pitfalls.md#a-receive-buffer-that-overflows) |
| The latency may be a clock difference | `latency-clock-skew-suspected` | [Statistics page](statistics.md) |

## Data-sharing is expected, but not used {#data-sharing-not-used}

| What the tool prints | Codes | Go to |
|---|---|---|
| Data-sharing is off or the type is unbounded | `datasharing-disabled-writer`, `datasharing-disabled-reader`, `type-unbounded` | [Data-sharing](pitfalls.md#data-sharing-expected-shm-shown) |
| The QoS or domain ids decide | `datasharing-qos-unknown`, `datasharing-qos-enabled-both`, `datasharing-domain-ids-match`, `datasharing-domain-ids-unknown`, `datasharing-domain-ids-mismatch` | [Data-sharing page](data-sharing.md) |
| The traffic was checked against the prediction | `datasharing-unverified-by-traffic`, `datasharing-confirmed-no-traffic`, `datasharing-confirmed-no-data-submessages`, `datasharing-ambiguous-mixed-readers`, `datasharing-data-submessages-sent`, `datasharing-not-used`, `datasharing-ambiguous-participant-traffic`, `datasharing-no-delivery-observed` | [Data-sharing](pitfalls.md#data-sharing-expected-shm-shown) |
| Both nodes are in one process | `intra-process` | [How it works](how-it-works.md#intra-process-delivery) |

## The statistics are missing {#stats-missing}

| What the tool prints | Codes | Go to |
|---|---|---|
| The writer hit the 10-instance limit | `stats-writer-instance-limit-suspected` | [Instance limit](pitfalls.md#unmeasured-pairs-the-10-instance-limit) |
| The writer does not publish statistics | `stats-not-enabled-on-writer` | `FASTDDS_STATISTICS` |
| The counters of the writer arrive late | `rtps-sent-absent` | [Stalled counters](statistics.md#pitfall-stalled-counters-on-fast-dds-36), `config/statistics.xml` |
| Delivered, but no traffic was measured | `delivered-without-measured-traffic`, `stats-samples-lost` | [Statistics page](statistics.md) |

## Discovery is the load {#discovery-load}

| What the tool prints | Codes | Go to |
|---|---|---|
| Many participants, or discovery is most of the traffic | `discovery-participants-high`, `discovery-traffic-dominant` | [Discovery](pitfalls.md#when-discovery-is-the-load) |
| Multicast discovery on a wireless interface | `discovery-multicast-over-wifi` | [Discovery](pitfalls.md#when-discovery-is-the-load) |

## Normal states and measured facts {#normal-and-informational}

| What the tool prints | Codes | Go to |
|---|---|---|
| Same host, and the transport follows | `same-host-guid`, `both-shm-locators` | [How it works](how-it-works.md#decision-rules) |
| Traffic was measured on a transport | `measured-udpv4-traffic`, `measured-udpv6-traffic`, `measured-tcpv4-traffic`, `measured-tcpv6-traffic`, `measured-shm-traffic`, `measured-unknown-traffic` | [How it works](how-it-works.md) |
| An rmw buffer companion topic | `buffer-companion`, `buffer-companion-folded`, `buffer-companion-unmatched` | [How it works](how-it-works.md#native-buffer-companion-topics) |
| Humble shows only the SHM locator of one side | `same-host-locators-hidden`, `local-locators-hidden` | [Fast DDS 2.6](how-it-works.md#fast-dds-26-ros-2-humble) |
| The hosts are told apart by their addresses only (DDS Security) | `host-inferred-from-addresses` | [How it works](how-it-works.md#hosts-under-dds-security) |
| The type names differ, the types are the same | `type-names-differ-same-type` | [How it works](how-it-works.md#decision-rules) |
| A what-if run | `whatif-setting` | [CLI reference](cli.md#whatif-predict-a-setting) |

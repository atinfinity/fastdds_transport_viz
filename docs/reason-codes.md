# Reason codes

A reason code is the name of one fact behind a verdict, such as `reader-no-shm-locator`. A warning is a code prefixed with `!`. The same table of codes, with one description and one remedy each, is behind `transport_viz --list-codes`, `ros2 transport codes` and the `reason_code_descriptions` / `reason_code_remedies` / `reason_code_severities` keys of the JSON output. This page lists all of it. To go from a symptom to the codes, use [Troubleshooting by symptom](troubleshooting.md); for how the codes are used, see [How it works](how-it-works.md#reason-codes).

The descriptions and remedies below are the text the tool prints. The page is generated from the table, and a test fails when the two differ ([how to update it](tests-and-ci.md#tests)).

The sections are the severities of `transport_viz doctor`:

- **Error**: the pair cannot communicate (incompatible QoS or type, no common transport, an IPC-namespace split).
- **Warning**: the pair communicates worse than it could, or the environment needs attention.
- **Info**: a normal state, or a limit of the observation itself.

## Errors {#severity-error}

<!-- codes:error:begin -->
### `no-common-transport` {#no-common-transport}

No locator kind is shared by both endpoints; user data cannot flow between them.

**Fix:** Give both participants a transport in common: the same FASTDDS\_BUILTIN\_TRANSPORTS value on both nodes (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or matching &lt;transport\_descriptor&gt; entries in both XML participant profiles.

### `qos-incompatible` {#qos-incompatible}

The pair's QoS are incompatible, so the endpoints are never matched and no data flows; the ROS 2 side reports this as an incompatible QoS event.

**Fix:** none

### `qos-incompatible-deadline` {#qos-incompatible-deadline}

The writer's deadline period is longer than the one the reader requests; Fast DDS does not match them.

**Fix:** Shorten the writer's deadline period to at most the reader's, or lengthen the reader's request: the deadline of the ROS 2 QoS profile.

### `qos-incompatible-durability` {#qos-incompatible-durability}

The writer offers a weaker durability (VOLATILE &lt; TRANSIENT\_LOCAL &lt; TRANSIENT &lt; PERSISTENT) than the reader requests; Fast DDS does not match them.

**Fix:** Offer at least the requested durability on the writer (e.g. TRANSIENT\_LOCAL) or request VOLATILE on the reader: the durability of the ROS 2 QoS profile.

### `qos-incompatible-liveliness` {#qos-incompatible-liveliness}

The writer's liveliness kind is weaker (AUTOMATIC &lt; MANUAL\_BY\_PARTICIPANT &lt; MANUAL\_BY\_TOPIC) or its lease duration longer than the reader requests; Fast DDS does not match them.

**Fix:** Offer at least the requested liveliness kind and a lease no longer than requested on the writer, or relax the reader's request: liveliness / liveliness\_lease\_duration of the ROS 2 QoS profile.

### `qos-incompatible-ownership` {#qos-incompatible-ownership}

Writer and reader announce different ownership kinds (SHARED / EXCLUSIVE); Fast DDS does not match them.

**Fix:** Use the same ownership kind (SHARED or EXCLUSIVE) on both sides; ROS 2 does not expose it, so check the &lt;ownership&gt; element of the nodes' XML profiles.

### `qos-incompatible-partition` {#qos-incompatible-partition}

No partition name of the writer matches one of the reader (an empty list is the default partition); Fast DDS does not match them.

**Fix:** Give writer and reader a common partition name, or none on both; ROS 2 does not set partitions, so check the &lt;partition&gt; element of the nodes' XML profiles.

### `qos-incompatible-reliability` {#qos-incompatible-reliability}

The writer offers BEST\_EFFORT while the reader requests RELIABLE; Fast DDS does not match them.

**Fix:** Offer RELIABLE on the writer or request BEST\_EFFORT on the reader: the reliability of the QoS profile passed to create\_publisher / create\_subscription in ROS 2.

### `shm-ipc-namespace-split` {#shm-ipc-namespace-split}

The writer and the reader have the same host id, but their shared-memory ports or data-sharing segments are in different IPC namespaces: Fast DDS still selects SHM or data-sharing and every sample between them is lost.

**Fix:** Put both nodes in one IPC namespace (ipc: host on both containers, or the same container), or disable SHM and data-sharing on one side (FASTDDS\_BUILTIN\_TRANSPORTS=UDPv4 on Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+, or an XML transport profile, and data\_sharing OFF in its QoS profile).

### `type-hash-mismatch` {#type-hash-mismatch}

Both sides announce the same type name but a different ROS 2 type hash (REP-2011), so their message definitions differ. The subscription receives nothing. Fast DDS 2.x matches the pair and delivers the samples, which the rmw then drops, so there the transport of this row is what the wire does, not what the application gets. Fast DDS 3.x does not match the pair at all, which the reason type-information-mismatch says.

**Fix:** Rebuild and reinstall every node against the same version of the message package (a stale install or a different distribution on one side is the usual cause); \`ros2 topic info --verbose &lt;topic&gt;\` prints the type hash of each endpoint.

### `type-information-mismatch` {#type-information-mismatch}

The writer and the reader announce the same type name, but their XTypes TypeInformation describes different types: neither the complete nor the minimal type identifiers agree. Fast DDS 3.x matches on those identifiers when both sides announce them, so it never matches this pair and no data flows. A peer created with fastdds.type\_propagation=minimal\_bandwidth announces only the minimal identifier, which leaves out type names and annotations but not the member layout.

**Fix:** Build both sides from the same type definition - the same members with the same names, types and order, and the same extensibility (ROS 2 generates FINAL types; a DynamicType registered in Fast DDS is APPENDABLE unless the builder says otherwise).

### `type-name-mismatch` {#type-name-mismatch}

The writer and the reader announce different type names, so Fast DDS never matches them and no data flows.

**Fix:** Use the same message type (package and name) on both sides of the topic; ROS 2 announces it as &lt;pkg&gt;::msg::dds\_::&lt;Name&gt;\_.

<!-- codes:error:end -->

## Warnings {#severity-warning}

<!-- codes:warning:begin -->
### `datasharing-data-submessages-sent` {#datasharing-data-submessages-sent}

Every reader of this writer announces data-sharing, yet the writer sent DATA submessages through a transport during the observation: Fast DDS did not use zero-copy delivery.

**Fix:** Check that writer and reader share a data-sharing domain id and that the sample fits the preallocated payload of the writer's history; otherwise Fast DDS falls back to the transport.

### `datasharing-domain-ids-mismatch` {#datasharing-domain-ids-mismatch}

Both sides are data-sharing capable but their domain ids do not intersect, so Fast DDS falls back to the transports.

**Fix:** Make the &lt;data\_sharing&gt;&lt;domain\_ids&gt; lists of writer and reader intersect, or leave both empty so that Fast DDS derives the id from the host.

### `discovery-participants-high` {#discovery-participants-high}

40 or more participants use SIMPLE discovery, the tool's own not counted. Each of them announces itself to every other one and exchanges its endpoints with it, so the discovery traffic, the memory it takes and the time a node needs after its start to see the others grow with the square of their number: the pairs of the discovery line. The 40 are from the scale verification of this tool (#74): the smallest synthetic system, 40 processes of one node each with 1000 topics on one 8-CPU host, in which a participant that had just started, the tool, finished discovering within 3 s on none of Humble, Jazzy, Kilted and Lyrical (on Kilted it saw 37 of the 40); with 20 processes and 500 topics it finished on Jazzy and, in all runs but one, not on Lyrical. It is a sign, not a proof: nothing is measured for it, the count is of what the tool discovered, and a system of this size can work well. Clients of a Discovery Server are not counted.

**Fix:** Have fewer participants (the nodes of one process share one: a component container, or a launch file that composes them), or use a Discovery Server, whose clients exchange discovery data with the server and not with each other: ROS\_DISCOVERY\_SERVER=&lt;ip&gt;:&lt;port&gt; on every node, or ROS2\_EASY\_MODE=&lt;ip&gt; on Kilted and later.

Applies to the whole snapshot, not to one pair.

### `host-id-match-but-ip-differs` {#host-id-match-but-ip-differs}

The endpoints share a host id but announce no common IP address. Either their host ids collide (a 16-bit hash) and they can be on different hosts, where SHM cannot work, or they are on one host and announce addresses other than those the host id is made from. With a UDPv6-only transport against UDPv4, they do not discover each other. With an interface whitelist on one or both sides, they may or may not discover each other, and the tool, which sees both, cannot tell: a side that shows 127.0.0.1 only has either no whitelist (in the tests it then exchanged data over SHM with one limited to eth0) or is limited to lo (then it did not); two whitelists with no interface in common do not discover each other, even with initial peers. With statistics, measured-shm-traffic shows that data flows, and no-traffic-observed on a topic that is published points to a pair that never matched. The pair gets shm-ipc-namespace-split when the tool can tell that they do not share /dev/shm.

**Fix:** If no data flows, give both a common interface and IP family; in containers, share /dev/shm (--ipc host on both, or --ipc container:&lt;name&gt;); on different machines, disable SHM and data-sharing on one side (FASTDDS\_BUILTIN\_TRANSPORTS=UDPv4 on Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+, and data\_sharing OFF).

### `interface-whitelist-unknown` {#interface-whitelist-unknown}

An entry of an interface whitelist (interfaceWhiteList, or the interface\_allowlist that replaces it on Fast DDS 2.14 and later) of a UDP transport of the default participant profile of the tool's environment is an address or a name no running network interface of this host has with an address of the transport's family. Fast DDS leaves such an entry out; when no entry is left, the transport has no interface, logs 'All whitelist interfaces were filtered out' and the participant does not communicate over it. Fast DDS before 2.13 (Humble's 2.6) takes addresses only, so there every name is such an entry. An address is said as it is, a name only by its position. It is proven for the tool's own participant; a node started with the same profile on this host has the same whitelist.

**Fix:** Correct the entry to an address (or, on Fast DDS 2.13 and later, the name) of an interface of this host ('ip -brief address' lists them), or start the nodes after the interface is up.

Applies to the whole snapshot, not to one pair.

### `measured-locator-mismatch` {#measured-locator-mismatch}

The locator the tool selected from the reader's announced locators carried no packets; the traffic went to another locator of the same kind that the reader also announced - for example a multi-homed host reached over a different interface.

**Fix:** If one interface is intended, restrict the reader's participant to it with an &lt;interfaceWhiteList&gt; in the &lt;transport\_descriptor&gt; of its XML profile; otherwise nothing needs to change.

### `measured-transport-mismatch` {#measured-transport-mismatch}

The transport predicted from discovery data differs from the locator kind(s) that actually carried packets. Please report this with the --json output.

**Fix:** none

### `qos-incompatible-but-delivered` {#qos-incompatible-but-delivered}

HISTORY\_LATENCY statistics prove that samples reached the reader although the QoS were judged incompatible: the tool's matching rules disagree with this Fast DDS version. Please report this with the --json output.

**Fix:** none

### `reader-no-shm-locator` {#reader-no-shm-locator}

The reader's participant announces no SHM locator: SHM transport is not instantiated on its side (e.g. FASTDDS\_BUILTIN\_TRANSPORTS=UDPv4, or an XML profile without SHM).

**Fix:** Enable SHM on the reader's participant: unset FASTDDS\_BUILTIN\_TRANSPORTS or set it to DEFAULT / LARGE\_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM &lt;transport\_descriptor&gt; to its XML participant profile.

### `rtps-packets-lost` {#rtps-packets-lost}

The reader's participant reported RTPS packets from the writer's participant to the reader's unicast locators as lost (RTPS\_LOST, sequence-number gaps) during the observation: the link drops packets. The count covers all traffic between the two participants (other topics and discovery included), so every pair between them shows it. Reliable pairs recover the samples by resends (RESENT\_DATAS), best-effort pairs lose them.

**Fix:** Check the link (Wi-Fi, MTU, switch), raise the socket buffers (&lt;sendBufferSize&gt; / &lt;receiveBufferSize&gt; of the transport descriptor, net.core.rmem\_max), and use RELIABLE reliability where samples must not be lost.

### `shm-ipc-namespace-split-but-delivered` {#shm-ipc-namespace-split-but-delivered}

HISTORY\_LATENCY statistics prove that samples reached the reader although the writer and the reader were judged to be in different IPC namespaces: the tool's split detection is wrong for this setup. Please report this with the --json output.

**Fix:** none

### `shm-ipc-namespace-split-but-non-shm-traffic` {#shm-ipc-namespace-split-but-non-shm-traffic}

RTPS\_SENT statistics show non-SHM packets from the writer's participant to the reader's locators during the observation, although both announce SHM and were judged to be in different IPC namespaces: Fast DDS sends same-host traffic over SHM only, so the split detection may be wrong for this setup. Please report this with the --json output.

**Fix:** none

### `shm-nearly-full` {#shm-nearly-full}

The shared-memory directory is at least 90% full, has less than 16 MB free, or has less free than one segment of the SHM transport (segment\_size) the profile of the tool's environment asks for. Fast DDS cannot create its segment when /dev/shm is full, so participants fail to start or fall back to UDP.

**Fix:** Free /dev/shm ('fastdds shm clean' removes stale Fast DDS files) or enlarge it; Docker's default is only 64 MB, so start the container with --shm-size or --ipc=host.

Applies to the whole snapshot, not to one pair.

### `shm-stale-files` {#shm-stale-files}

Fast DDS files in the shared-memory directory whose lock nobody holds: their owner process ended without cleaning up (a crash or a kill). They keep consuming /dev/shm.

**Fix:** Run 'fastdds shm clean' to remove the files whose owner is gone.

Applies to the whole snapshot, not to one pair.

### `socket-buffer-too-small` {#socket-buffer-too-small}

The default participant profile of the tool's environment (FASTRTPS\_DEFAULT\_PROFILES\_FILE on Fast DDS 2.x; FASTDDS\_DEFAULT\_PROFILES\_FILE on 3.x, where the old name is also read only while rmw\_fastrtps\_cpp is older than 9.6.3) asks for a UDP socket buffer larger than this host allows: a receiveBufferSize of a UDP transport descriptor (listen\_socket\_buffer\_size for the built-in transports) above net.core.rmem\_max, or a sendBufferSize (send\_socket\_buffer\_size) above net.core.wmem\_max. The kernel caps the request at the maximum, so the sockets get less than the profile says and overflow sooner. It is proven for the tool's own participant; a node started with the same profile on this host gets the same cap. A request of 0 takes the kernel's default and is never this finding.

**Fix:** Raise the maximum to the request, 'sysctl -w net.core.rmem\_max=&lt;bytes&gt;' (net.core.wmem\_max for a send buffer), and keep it in a file of /etc/sysctl.d; or lower the profile's value to the maximum.

Applies to the whole snapshot, not to one pair.

### `type-information-mismatch-but-delivered` {#type-information-mismatch-but-delivered}

HISTORY\_LATENCY statistics prove that samples reached the reader although the TypeInformation of the two describes different types: the tool's matching rules disagree with this Fast DDS version. Please report this with the --json output.

**Fix:** none

### `type-name-mismatch-but-delivered` {#type-name-mismatch-but-delivered}

HISTORY\_LATENCY statistics prove that samples reached the reader although the two announce different type names: the tool's matching rules disagree with this Fast DDS version. Please report this with the --json output.

**Fix:** none

### `udp-receive-buffer-overflow` {#udp-receive-buffer-overflow}

A UDP socket of an observed participant dropped datagrams while the tool observed, because its receive buffer was full: they arrived faster than the process read them. The kernel counted it on the one socket here that has the announced port (/proc/net/udp); datagrams dropped for another reason are subtracted, so the number is a lower bound. RELIABLE writers send the data again, with BEST\_EFFORT it is lost, and one lost datagram costs the whole sample it was a fragment of.

**Fix:** Raise the socket's buffer: &lt;receiveBufferSize&gt; of the UDP transport descriptor, and 'sysctl -w net.core.rmem\_max=&lt;bytes&gt;' to at least as much on the host, as the kernel caps the request at it. A buffer only absorbs bursts: if the process is too slow, shorten its callbacks or send less.

Applies to the whole snapshot, not to one pair.

### `writer-no-shm-locator` {#writer-no-shm-locator}

The writer's participant announces no SHM locator: SHM transport is not instantiated on its side (e.g. FASTDDS\_BUILTIN\_TRANSPORTS=UDPv4, or an XML profile without SHM).

**Fix:** Enable SHM on the writer's participant: unset FASTDDS\_BUILTIN\_TRANSPORTS or set it to DEFAULT / LARGE\_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM &lt;transport\_descriptor&gt; to its XML participant profile.

<!-- codes:warning:end -->

## Info {#severity-info}

<!-- codes:info:begin -->
### `both-shm-locators` {#both-shm-locators}

Both endpoints announce a SHM locator. On the same host Fast DDS then uses the shared memory transport exclusively for user data (discovery still goes over UDP).

**Fix:** none

### `buffer-companion` {#buffer-companion}

This is a native-buffer companion topic (&lt;topic&gt;/\_buf\_cpu) of rmw\_fastrtps\_cpp: its endpoints belong to the writers and readers of the parent topic in the same participants, whose pairs also count its statistics. The default view hides it; --all shows it with its own counters.

**Fix:** none

### `buffer-companion-folded` {#buffer-companion-folded}

rmw\_fastrtps\_cpp (ROS 2 Lyrical and later) gives a writer or reader of a type with an unbounded uint8\[\] field a companion on the hidden topic &lt;topic&gt;/\_buf\_cpu and sends the samples there whenever every subscription supports native buffers; the statistics counters of the companions are added to this pair.

**Fix:** none

### `buffer-companion-unmatched` {#buffer-companion-unmatched}

An endpoint on this &lt;topic&gt;/\_buf\_cpu topic has no single writer or reader of the parent topic with the same type in its participant, so its statistics counters are not added to a parent pair.

**Fix:** Nothing needs to change in the nodes: read the counters of this topic together with those of the writer or reader of the parent topic (the name without /\_buf\_cpu) in the same participant.

### `common-tcpv4-locator` {#common-tcpv4-locator}

The reader announces a TCPv4 locator and the writer speaks TCPv4.

**Fix:** none

### `common-tcpv6-locator` {#common-tcpv6-locator}

The reader announces a TCPv6 locator and the writer speaks TCPv6.

**Fix:** none

### `common-udpv4-locator` {#common-udpv4-locator}

The reader announces a UDPv4 locator and the writer speaks UDPv4.

**Fix:** none

### `common-udpv6-locator` {#common-udpv6-locator}

The reader announces a UDPv6 locator and the writer speaks UDPv6.

**Fix:** none

### `datasharing-ambiguous-mixed-readers` {#datasharing-ambiguous-mixed-readers}

The writer also serves readers without data-sharing, so its DATA\_COUNT mixes both delivery paths and cannot confirm zero-copy for this pair.

**Fix:** To confirm zero-copy, observe while every reader of this writer announces data-sharing (stop or --node-filter the others), or enable data-sharing on those readers too.

### `datasharing-ambiguous-participant-traffic` {#datasharing-ambiguous-participant-traffic}

The writer's participant did send packets to the reader's locators. Statistics are per participant, and reliable data-sharing endpoints still exchange heartbeats/acknacks over the transport, so this does not disprove zero-copy delivery; it just cannot confirm it.

**Fix:** Enable DATA\_COUNT\_TOPIC in FASTDDS\_STATISTICS on the observed nodes so that DATA submessages can be told from heartbeats and acknacks, or use BEST\_EFFORT reliability on the pair.

### `datasharing-confirmed-no-data-submessages` {#datasharing-confirmed-no-data-submessages}

HISTORY\_LATENCY statistics prove samples reached the reader while the writer's DATA\_COUNT did not grow: no DATA submessage left through a transport, so zero-copy data-sharing delivery is confirmed (needs DATA\_COUNT\_TOPIC on the observed nodes).

**Fix:** none

### `datasharing-confirmed-no-traffic` {#datasharing-confirmed-no-traffic}

HISTORY\_LATENCY statistics prove samples reached the reader while no RTPS packets went to any of its locators: zero-copy data-sharing delivery is confirmed.

**Fix:** none

### `datasharing-disabled-reader` {#datasharing-disabled-reader}

The reader announces data-sharing OFF (explicitly disabled, or AUTO resolved to OFF because the type is unbounded / the history memory policy is not preallocated).

**Fix:** Enable data-sharing on the reader: &lt;data\_sharing&gt;&lt;kind&gt;AUTOMATIC&lt;/kind&gt; in its data\_reader XML profile, a bounded (fixed-size) message type and a PREALLOCATED or PREALLOCATED\_WITH\_REALLOC &lt;historyMemoryPolicy&gt;.

### `datasharing-disabled-writer` {#datasharing-disabled-writer}

The writer announces data-sharing OFF (explicitly disabled, or AUTO resolved to OFF because the type is unbounded / the history memory policy is not preallocated).

**Fix:** Enable data-sharing on the writer: &lt;data\_sharing&gt;&lt;kind&gt;AUTOMATIC&lt;/kind&gt; in its data\_writer XML profile, a bounded (fixed-size) message type and a PREALLOCATED or PREALLOCATED\_WITH\_REALLOC &lt;historyMemoryPolicy&gt;.

### `datasharing-domain-ids-match` {#datasharing-domain-ids-match}

The data-sharing domain ids announced by writer and reader intersect, which is required for zero-copy delivery to be matched.

**Fix:** none

### `datasharing-domain-ids-unknown` {#datasharing-domain-ids-unknown}

At least one side announced no data-sharing domain id; matching cannot be confirmed from discovery data alone.

**Fix:** none

### `datasharing-no-delivery-observed` {#datasharing-no-delivery-observed}

No HISTORY\_LATENCY sample for this pair yet (needs HISTORY\_LATENCY\_TOPIC enabled and at least one published sample), so data-sharing remains unconfirmed.

**Fix:** Start the observed nodes with HISTORY\_LATENCY\_TOPIC in FASTDDS\_STATISTICS and let the writer publish at least one sample during the observation (longer --timeout).

### `datasharing-not-used` {#datasharing-not-used}

Data-sharing was announced by both sides but the writer's DATA\_COUNT grew while it only had data-sharing readers; the verdict shows the transport that was measured instead.

**Fix:** none

### `datasharing-qos-enabled-both` {#datasharing-qos-enabled-both}

Both endpoints announce data-sharing ON or AUTO. Fast DDS resolves AUTO before discovery, so this means both sides consider themselves data-sharing capable.

**Fix:** none

### `datasharing-qos-unknown` {#datasharing-qos-unknown}

The data-sharing QoS of at least one endpoint could not be read from discovery data.

**Fix:** none

### `datasharing-reader-segment-not-visible` {#datasharing-reader-segment-not-visible}

The writer's data-sharing history is in the tool's /dev/shm and the reader's notification segment is not, so the two use different /dev/shm: the reader cannot open the writer's history and rejects the writer.

**Fix:** none

### `datasharing-unverified-by-traffic` {#datasharing-unverified-by-traffic}

Zero-copy delivery produces no RTPS traffic, so discovery data alone cannot tell whether user data is sent over a transport for this pair.

**Fix:** Run the tool with --stats (the observed nodes need FASTDDS\_STATISTICS, see --help) to confirm that no user data crosses a transport.

### `datasharing-writer-segment-not-visible` {#datasharing-writer-segment-not-visible}

The reader's data-sharing notification segment is in the tool's /dev/shm and the writer's history is not, so the two use different /dev/shm: the reader cannot open the writer's history and rejects the writer.

**Fix:** none

### `delivered-without-measured-traffic` {#delivered-without-measured-traffic}

HISTORY\_LATENCY statistics prove that samples reached the reader, but RTPS\_SENT reported no packets to any of the reader's locators during the observation, so the transport that carried them could not be measured (seen with large samples over SHM on slow machines).

**Fix:** Repeat with a longer --timeout so that RTPS\_SENT catches up with the delivery; if it persists, the transport of this pair cannot be measured.

### `different-host` {#different-host}

GUID prefixes differ in the first 4 bytes, so Fast DDS treats the endpoints as being on different hosts; shared memory is not an option.

**Fix:** For SHM between containers on one machine, run them in the host's network and IPC namespaces (--network host --ipc host); between machines only network transports apply.

### `discovery-multicast-over-wifi` {#discovery-multicast-over-wifi}

A participant of this host uses SIMPLE discovery, the socket of its discovery traffic is bound to a wireless interface of this host that is up and carries multicast, or to every address while there is such an interface, and a process of this host other than the tool listens on the multicast port of discovery (the tool's own, from its port parameters: 7400 + 250 x domain by default; or the participant announces a multicast locator). Fast DDS sends the announcements of a participant with the default settings (SPDP) to 239.255.0.1 (ff1e::ffff:efff:1 over UDPv6) out of every interface it uses, so they go out over Wi-Fi, also when every node is on this host. On Wi-Fi multicast is commonly sent at a low rate and without retransmission, and some access points do not forward it: discovery between hosts can be slow or incomplete there. A sign, not a proof, and not a measurement: nothing was measured on the wireless link, what is seen is who listens and not who sends, and the listening socket is not tied to a participant. Wireless is what the kernel says of the interface (/sys/class/net/&lt;interface&gt;/wireless or phy80211); the sockets are those of /proc/net/udp, and /proc/net/udp6 for a participant that announces a UDPv6 locator. A socket bound to every address is not counted when /proc/net/igmp (igmp6) lists every wireless interface and none of them has joined the group; the table names no socket, so with the tool's own participants in the group this changes nothing. Only participants of the tool's host and network namespace: the interfaces of another host are unknown, and a container with its own network sees a virtual interface, not the Wi-Fi behind it. Never said when the interfaces, /sys, /proc/net/udp or the tool's own sockets cannot be read. No interface is named.

**Fix:** Nothing to fix if discovery works; otherwise ROS\_AUTOMATIC\_DISCOVERY\_RANGE=LOCALHOST (Jazzy and later; ROS\_LOCALHOST\_ONLY=1 on Humble) keeps discovery on this host, ROS\_STATIC\_PEERS adds the other hosts to it, and a Discovery Server or ROS2\_EASY\_MODE=&lt;ip&gt; (Kilted and later) uses no multicast.

Applies to the whole snapshot, not to one pair.

### `discovery-traffic-dominant` {#discovery-traffic-dominant}

With --stats, the participants sent more metatraffic (discovery: SPDP, EDP, liveliness, type lookup) than everything else together during the observation, and 10 kB/s of it or more: the 'metatraffic' and 'other' of the discovery line. What they sent to this tool is on neither side. 'other' is the user data and more (the statistics the tool asks for, destinations that cannot be told), so discovery is rather more of the traffic than less. The 10 kB/s are meant to keep a small idle system silent, on which metatraffic is always most of the traffic; they are a choice above what two demo nodes were seen to send (at most 7.76 kB/s, see 'When discovery is the load' in docs/pitfalls.md), not a measured limit. It is not said when a number is a lower bound ('at least'). It says what the traffic is made of, not that something is wrong: 12 processes that published once in 20 s had it one second after their start and still more than a minute later, on Jazzy and on Lyrical, and the same 12 publishing at 10 Hz, with about as much metatraffic, did not (see docs/pitfalls.md). A system that sends little data by design keeps the code and can be fine.

**Fix:** Nothing to fix when the nodes send little data by design: the code stays as long as they do. If more data was expected, look for what does not arrive. For less discovery, have fewer participants (compose nodes into one process) or use a Discovery Server (ROS\_DISCOVERY\_SERVER=&lt;ip&gt;:&lt;port&gt; on every node); measure again.

Applies to the whole snapshot, not to one pair.

### `host-counters-unreadable` {#host-counters-unreadable}

Some of the kernel's network counters (/proc/net/snmp, /proc/net/udp) could not be read here, or went backwards while the tool observed: they are unknown, not 0.

**Fix:** Run the tool on Linux with a readable /proc, in the network namespace of the nodes.

Applies to the whole snapshot, not to one pair.

### `host-inferred-from-addresses` {#host-inferred-from-addresses}

With DDS Security, the GUID prefix does not carry the host, and at least one endpoint of this pair shows no SHM locator that would tell it. The tool tells the hosts apart by their IP addresses, and these two share some of them but not all. Usually that is an address every host has, such as that of docker0; if both run on one host, the verdict is wrong.

**Fix:** Run the tool on the host of one of the two endpoints; there it knows that host.

### `intra-process` {#intra-process}

Writer and reader live in one process (the first 8 bytes of their GUID prefixes are equal), so Fast DDS hands every sample over inside the process and sends no packet at all. That path beats data-sharing too: the writer still fills its shared-memory history, but it never notifies the reader through the segment. The statistics follow: HISTORY\_LATENCY and PUBLICATION\_THROUGHPUT are published, RTPS\_SENT and DATA\_COUNT are not, which is why such a pair shows a delivery proof and no measured packet. The transport column keeps what the locators would carry if the two ended up in different processes.

**Fix:** none

### `ip-reassembly-failed` {#ip-reassembly-failed}

The kernel gave up reassembling IP fragments in the tool's network namespace while the tool observed: a fragment was lost, or the fragment queue was full. The counter covers every program here, so it may not be DDS traffic.

**Fix:** If it is DDS traffic, stop fragmenting: set the property fastdds.max\_message\_size of the sending participant to at most the path's MTU less 28 bytes (IPv4; 48 over IPv6), or use one MTU along the whole path. net.ipv4.ipfrag\_high\_thresh (net.ipv6.ip6frag\_high\_thresh) sizes the fragment queue.

Applies to the whole snapshot, not to one pair.

### `latency-clock-skew-suspected` {#latency-clock-skew-suspected}

The mean HISTORY\_LATENCY of this pair is negative: the reader's host clock is behind the writer's. The latency is write time on the writer's host minus notification time on the reader's host, so across hosts it includes their clock offset.

**Fix:** Synchronize the clocks of the two hosts (chrony / PTP), or read the latency only between nodes on one host.

### `local-locators-hidden` {#local-locators-hidden}

The endpoints are on different hosts. Fast DDS below 2.10 (ROS 2 Humble) announces only the SHM locator of an endpoint on this tool's host to the tool, so the network locators of that end are not visible. The builtin transports of Fast DDS are UDPv4 and SHM, and the end on the other host announces a UDP locator, so Fast DDS uses UDP between them; the tool cannot see it in discovery data.

**Fix:** Observe with Fast DDS &gt;= 2.10 (ROS 2 Jazzy or newer) to see the network locators of endpoints on this host; on Humble the verdict stays 'likely'.

### `measured-shm-traffic` {#measured-shm-traffic}

Statistics show RTPS packets from the writer's participant to the reader's SHM locator.

**Fix:** none

### `measured-tcpv4-traffic` {#measured-tcpv4-traffic}

Statistics show RTPS packets from the writer's participant to the reader's TCPv4 locator.

**Fix:** none

### `measured-tcpv6-traffic` {#measured-tcpv6-traffic}

Statistics show RTPS packets from the writer's participant to the reader's TCPv6 locator.

**Fix:** none

### `measured-udpv4-traffic` {#measured-udpv4-traffic}

Statistics show RTPS packets from the writer's participant to the reader's UDPv4 locator.

**Fix:** none

### `measured-udpv6-traffic` {#measured-udpv6-traffic}

Statistics show RTPS packets from the writer's participant to the reader's UDPv6 locator.

**Fix:** none

### `measured-unknown-traffic` {#measured-unknown-traffic}

Statistics show RTPS packets to a locator of unknown kind.

**Fix:** none

### `multicast-unavailable` {#multicast-unavailable}

The tool discovers by SIMPLE discovery, which finds the participants of other hosts by multicast (239.255.0.1), it sees no participant of another host, and of the network interfaces of this host that are up, loopback aside, none has the MULTICAST flag: a tunnel or VPN interface (WireGuard, tun) or one with the flag turned off. It is a sign, not a proof: the flag is what the interface says of itself, a host with no other host to find looks the same, and a network can drop multicast with the flag set. Nodes of this host find each other all the same. It is not reported with a Discovery Server, with a profile that names initial peers or another discovery protocol, or when the tool's environment, as rmw\_fastrtps of this distribution reads it, names peers or keeps discovery on this host: ROS\_LOCALHOST\_ONLY=1 (Humble, Jazzy); from Jazzy on ROS\_AUTOMATIC\_DISCOVERY\_RANGE=LOCALHOST or OFF (or a value it does not know), and ROS\_STATIC\_PEERS unless the range is SYSTEM\_DEFAULT. Nor on a host with loopback only.

**Fix:** Name the other hosts, ROS\_STATIC\_PEERS=&lt;address&gt;;... on every host (Jazzy and later, range not SYSTEM\_DEFAULT; initial peers in a profile on Humble), or use a Discovery Server (ROS\_DISCOVERY\_SERVER). If the interface does carry multicast, turn its flag on: 'ip link set &lt;interface&gt; multicast on'.

Applies to the whole snapshot, not to one pair.

### `no-matching-reader` {#no-matching-reader}

No subscription was discovered for this topic.

**Fix:** Start a subscription on this topic, or check the topic name, namespace and remappings of the node expected to subscribe to it.

### `no-matching-writer` {#no-matching-writer}

No publisher was discovered for this topic.

**Fix:** Start a publisher on this topic, or check the topic name, namespace and remappings of the node expected to publish it.

### `no-traffic-observed` {#no-traffic-observed}

The writer's participant publishes statistics but sent no packets to any locator of the reader during the observation window. On a large system it can also mean that the tool did not receive the samples that would have shown the traffic: the document-level stats-samples-lost warning and stats.samples\_lost say whether any were lost (the counters are shared by all statistics readers, so the loss cannot be attributed to this pair).

**Fix:** Make the writer publish during the observation (an idle topic has nothing to measure), or use a longer --timeout.

### `remote-udpv6-only` {#remote-udpv6-only}

The end on the other host announces UDPv6 locators and no UDPv4 one. UDPv6 is not a builtin transport, so the verdict UDPv6 assumes that the end on this host has UDPv6 configured as well; its locators are hidden, so the tool cannot check it.

**Fix:** none

### `rtps-sent-absent` {#rtps-sent-absent}

Pairs whose deliveries HISTORY\_LATENCY proves show no measured packet, and no lost statistics sample explains it (stats.pairs\_delivered\_absent of stats.pairs\_delivered): the tool never saw an RTPS\_SENT instance for the pair, or no counter sample was lost at all. The RTPS\_SENT samples did not arrive in time: the statistics DataWriters are created in pull mode on every Fast DDS version, so they deliver on their periodic heartbeat (3 s by default) and the counters stall for seconds (#152, #201). The tool's readers cannot change that; the writers' profile can. Pairs that cannot be measured at all - data-sharing and intra-process - are not counted here.

**Fix:** Start the observed nodes with this package's config/statistics.xml (FASTRTPS\_DEFAULT\_PROFILES\_FILE on Humble and Jazzy, FASTDDS\_DEFAULT\_PROFILES\_FILE on Kilted and later): it puts the statistics writers in push mode and shortens their heartbeat period. A longer --timeout also lets more of the stalled samples arrive.

Applies to the whole snapshot, not to one pair.

### `same-host-guid` {#same-host-guid}

Writer and reader GUID prefixes share the same first 4 bytes, which is how Fast DDS decides both participants run on the same host.

**Fix:** none

### `same-host-locators-hidden` {#same-host-locators-hidden}

Fast DDS below 2.10 (ROS 2 Humble) announces only the SHM locator of a participant on the same host to this tool, so the network locators of one side are not visible. The other side has no SHM locator, and both keep the builtin UDPv4 transport, so Fast DDS falls back to UDPv4 between them; the tool cannot see it in discovery data.

**Fix:** Observe with Fast DDS &gt;= 2.10 (ROS 2 Jazzy or newer) to see the network locators of same-host participants; on Humble the verdict stays 'likely'.

### `shm-locators-ignored-across-hosts` {#shm-locators-ignored-across-hosts}

Both endpoints announce SHM locators, but they are on different hosts so the SHM locators are discarded.

**Fix:** none

### `shm-not-visible` {#shm-not-visible}

Observed nodes announce SHM locators that are not open in this process's shared-memory directory (nobody holds the port's lock, the port number collides with the tool's own, or the node has another host id): they run in another IPC namespace or on another host, so the shared-memory figures describe this environment, not theirs, and SHM cannot be used between them and here. Nodes with the same host id in different IPC namespaces still pick SHM between themselves and lose every message; their pairs get shm-ipc-namespace-split when the nodes announce the same SHM port number or the tool shares the IPC namespace of one of them, and cannot be checked from here otherwise.

**Fix:** Run the tool where the nodes run (same host and IPC namespace: the same container, or --ipc=host on both) if the shared-memory line should describe their /dev/shm.

Applies to the whole snapshot, not to one pair.

### `shm-port-collision` {#shm-port-collision}

The writer's and the reader's participants announce the same SHM port number. Only one participant per IPC namespace can listen on a port, so the two use different /dev/shm. Not counted when both participants' SHM ports are open in the tool's IPC namespace and both participants' processes hold the shared port's lock there: a Fast DDS release that removes a held lock file hands one number to two participants.

**Fix:** none

### `shm-reader-port-not-visible` {#shm-reader-port-not-visible}

The writer's SHM ports are open in the tool's IPC namespace and a port of the reader's is not (no lock file here, or it is one of the tool's own ports), so the two use different /dev/shm.

**Fix:** none

### `shm-writer-port-not-visible` {#shm-writer-port-not-visible}

The reader's SHM ports are open in the tool's IPC namespace and a port of the writer's is not (no lock file here, or it is one of the tool's own ports), so the two use different /dev/shm.

**Fix:** none

### `stats-not-enabled-on-writer` {#stats-not-enabled-on-writer}

No statistics were received from the writer's participant: it was started without FASTDDS\_STATISTICS, its Fast DDS has no statistics module (ROS 2 Humble), or it has no transport in common with the tool's statistics readers, which announce no SHM locator (a participant with the SHM transport only).

**Fix:** Start the writer's node with FASTDDS\_STATISTICS="RTPS\_SENT\_TOPIC;RTPS\_LOST\_TOPIC;HISTORY\_LATENCY\_TOPIC;PHYSICAL\_DATA\_TOPIC;DATA\_COUNT\_TOPIC;RESENT\_DATAS\_TOPIC;HEARTBEAT\_COUNT\_TOPIC;ACKNACK\_COUNT\_TOPIC;NACKFRAG\_COUNT\_TOPIC;GAP\_COUNT\_TOPIC" set before it creates its participant.

### `stats-samples-lost` {#stats-samples-lost}

The tool's statistics readers lost counter samples: the writers' keep-last history overwrote them before the tool read them, or a reader resource limit refused them - and at least one pair whose deliveries HISTORY\_LATENCY proves shows no measured packet (stats.pairs\_delivered\_unmeasured of stats.pairs\_delivered). The counters are cumulative and a measurement is last - first, so a lost sample alone costs nothing; it costs a measurement when the RTPS\_SENT samples of a pair's locators did not arrive, and only a delivery proof tells that from an idle pair. The JSON document counts the losses in stats.samples\_lost and stats.samples\_rejected whether they warn or not. Two parts are excluded and never warn: stats.samples\_lost\_at\_start, the burst from before the readers had matched the writers, and stats.samples\_lost\_latency, the gaps HISTORY\_LATENCY's best-effort reader reports (#141) - those coarsen the LATENCY of a pair instead of costing its measurement.

**Fix:** Enable statistics on fewer nodes, or keep FASTDDS\_STATISTICS to the aliases you need (for example RTPS\_SENT\_TOPIC;RTPS\_LOST\_TOPIC). A longer --timeout does not help: it collects more of the loss, not less.

Applies to the whole snapshot, not to one pair.

### `stats-writer-instance-limit-suspected` {#stats-writer-instance-limit-suspected}

The writer's participant reports traffic to 10 or more locators but none to this reader. Before Fast DDS 3.5 the statistics DataWriter keeps the default resource limit of 10 instances (one per destination locator), so counters for further locators are never published.

**Fix:** Start the observed nodes with FASTRTPS\_DEFAULT\_PROFILES\_FILE on Humble and Jazzy (Fast DDS 2.x) or FASTDDS\_DEFAULT\_PROFILES\_FILE on Kilted and later (Fast DDS 3.x) pointing at this package's config/statistics.xml (a data\_writer profile per statistics alias whose &lt;resourceLimitsQos&gt; sets max\_instances to 0).

### `type-names-differ-same-type` {#type-names-differ-same-type}

The writer and the reader announce different type names, but their XTypes TypeInformation describes the same type (the complete or the minimal type identifiers agree). Fast DDS 3.x matches on those identifiers when both sides announce them and ignores the names, so the pair is matched.

**Fix:** none

### `type-unbounded` {#type-unbounded}

The message type has a string (bounded or not) or an unbounded sequence, listed on the endpoint, so Fast DDS cannot use data-sharing for it, and AUTO resolves to OFF.

**Fix:** Accept SHM, or use a type with only fixed-size fields and arrays and no @key (bounded sequences also allow data-sharing, but not loaned messages); never set data-sharing ON in a default profile, with which endpoints of unbounded types fail to start.

### `udp-fragmentation-heavy` {#udp-fragmentation-heavy}

A writer on the tool's host sends UDP datagrams to a reader that the kernel splits into 8 or more IP fragments, at the MTU of the route to the reader's locator. One lost fragment loses the whole datagram: BEST\_EFFORT loses the sample, RELIABLE sends the datagram again. The size is a mean, the pair's UDP bytes over the DATA and DATA\_FRAG submessages the writer counted (DATA\_COUNT), so it needs --stats and is about, and it can be too low and miss a writer that fragments; a destination on this host goes over loopback and a writer on another host is not looked at.

**Fix:** Let Fast DDS fragment instead of IP: set the property fastdds.max\_message\_size of the writer's participant to at most the MTU less 28 bytes (IPv4; 48 over IPv6); a &lt;maxMessageSize&gt; of a transport also bounds what it receives. Or make the writer RELIABLE, or use one larger MTU along the whole path.

Applies to the whole snapshot, not to one pair.

### `whatif-setting` {#whatif-setting}

This verdict is what the decision rules give for a setting passed to 'transport\_viz whatif'; it was not observed.

**Fix:** none

<!-- codes:info:end -->

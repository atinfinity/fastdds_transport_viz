# Containers and Kubernetes

This page is for nodes that run in containers or Kubernetes Pods when the transport is not the one you expected.

Short answer: nodes in the same container, with `--network=host --ipc=host` or with `--network=container:A --ipc=container:A` get `SHM` (two containers of one Pod are predicted to, not measured). Nodes in separate network namespaces get `UDPv4`, whether or not they share `/dev/shm`. Anything that shares the network but splits the IPC namespace gets `NONE`: the host id matches, so Fast DDS selects shared memory, and nothing arrives. The tool reports it as `shm-ipc-namespace-split` when it can tell (see [Split IPC namespaces](#split-ipc-namespaces)).

## Run the tool where the nodes run {#run-the-tool-where-the-nodes-run}

The tool must run in the network (and for some checks the IPC) namespace of the nodes. See [Run it where the nodes run](how-it-works.md#run-it-where-the-nodes-run).

## Split IPC namespaces

<!-- keep in sync with the text below -->
![Two containers with network_mode: host. Without ipc: host each has its own /dev/shm, the writer writes into a port file no reader listens on and the reader receives nothing; when the tool can tell, it reports the pair as NONE. With ipc: host one /dev/shm is shared and the pair is SHM.](images/ipc-namespaces.svg)

Fast DDS takes the same host id as proof that shared memory reaches the other
participant. With `network_mode: host`, containers share the host id, but each one without
`ipc: host` (or a common `ipc: service:…` / `ipc: container:…`) has its own `/dev/shm`.
A writer then writes into a port file that no reader listens on and the listener receives
nothing, with no error on either side. The tool reports such a pair as `NONE`, `certain`,
with the warning `shm-ipc-namespace-split`, when one of these holds:

- `shm-port-collision`: the writer's and the reader's participants announce the same SHM
  port number. Only one participant per IPC namespace can listen on a port, so equal
  numbers mean two namespaces. This is the usual case with one node per container, because
  each namespace numbers its ports from the same start (on Jazzy and newer the
  `ros_discovery_info` reader's port, 7000 for the first node). It does not depend on the
  tool's IPC namespace, but the tool needs the nodes' host id (the host network), because
  it gathers the SHM ports of the participants on its own host only. A Fast DDS race can
  give one number to two participants of one namespace: a release removes the lock file
  another participant holds, and the next participant creates and locks a new one. When the
  tool sees the SHM ports of both participants open in its own IPC namespace and, in its
  `/proc`, both participants' processes holding that number's lock (by name or through the
  removed file; the pid is in the GUID prefix, and the holder must hold another of the
  participant's ports too), the collision is not counted. This needs the nodes' processes in
  the tool's PID namespace and readable by it (see [limitations](limitations.md)) ([#616](https://github.com/atinfinity/fastdds_transport_viz/issues/616)).
- `shm-reader-port-not-visible` / `shm-writer-port-not-visible`: from the tool's IPC
  namespace, every SHM port of one participant is held, and one of them is announced by
  nobody else and by one of its endpoints other than the `ros_discovery_info` reader,
  while a port of the other has no lock file here or is one of the tool's own ports. It
  needs the tool in the IPC namespace of one side. A free lock (left by a node that just
  died) decides nothing. Two kinds of held port neither prove nor contradict it, and leave
  the decision to the participant's other ports: one whose number another participant
  announces too (with several IPC namespaces the lock can be either one's), and the
  `ros_discovery_info` reader's 7000+ port, whose number any Fast DDS participant of the
  namespace can take, whatever its domain
  ([#118](https://github.com/atinfinity/fastdds_transport_viz/issues/118)). On Humble each
  participant has a single SHM port, numbered per IPC namespace: when another node in the
  other namespace takes the same number as one side, and the two sides do not collide with
  each other, neither signal fires and the pair stays `SHM`.

Data-sharing endpoints (rule 3) fail the same way. Fast DDS pairs them on QoS alone; the
reader cannot open the writer's history in its own `/dev/shm` and rejects the writer, and
the writer sends it nothing through a transport, so no sample arrives. Such a pair is
`NONE`, `certain`, with `shm-ipc-namespace-split` on the evidence above when both sides
announce SHM, or on the data-sharing segments, which exist without the SHM transport too:

- `datasharing-reader-segment-not-visible` / `datasharing-writer-segment-not-visible`: the
  writer's history (`fast_datasharing_<writer guid>`) is in the tool's `/dev/shm` and the
  reader's notification segment (`fast_datasharing_<reader guid>`) is not, or the reverse.
  It needs the tool in the IPC namespace of one side ([#110](https://github.com/atinfinity/fastdds_transport_viz/issues/110)).
  What the tool saw is on each endpoint as `datasharing_segment_visibility` in JSON
  (`visible`, `not-visible`, or `unprobed` for an endpoint on another host, without
  data-sharing in its QoS, or where there is no `/dev/shm`), and in the web viewer's
  endpoint panel ([#163](https://github.com/atinfinity/fastdds_transport_viz/issues/163)).

For a pair reported this way, `--advise` gives the remedy: put both nodes in one IPC
namespace (`ipc: host`), or disable SHM on one side so that UDPv4 is selected, and
data-sharing as well for a data-sharing pair (`data_sharing` OFF in its QoS profile).

When neither can be told, for example with the tool in a third IPC namespace and
different port numbers on the two sides, the pair stays `SHM` (or `DATA_SHARING`), and
`shm-not-visible` on the shared-memory line is the only hint. The node names of both sides
are still shown: the tool reads them over UDP (see [Node names and the tool's own footprint](how-it-works.md#node-names-and-the-tools-own-footprint), [#112](https://github.com/atinfinity/fastdds_transport_viz/issues/112)).

With `--stats` the writer's SHM traffic on such a pair is expected (it writes into the
port file in its own `/dev/shm`; a data-sharing writer still sends heartbeats), so the pair
stays `NONE`. Only a proven delivery adds
`shm-ipc-namespace-split-but-delivered`, since it contradicts the split. So do non-SHM
packets during the observation when both endpoints announce SHM: Fast DDS sends same-host
traffic between them over SHM only, and the pair gets
`shm-ipc-namespace-split-but-non-shm-traffic` ([#111](https://github.com/atinfinity/fastdds_transport_viz/issues/111)).
Both warnings keep the verdict and ask for a report. A data-sharing pair without SHM on one
side is not flagged: the statistics are per participant, and the other endpoints of the two
nodes legitimately talk over UDP. The statistics
themselves are not lost across IPC namespaces: the tool's statistics readers announce the
participant's UDP (or TCP) locators but no SHM locator, so a same-host writer sends its
statistics over the network stack wherever the tool runs ([#106](https://github.com/atinfinity/fastdds_transport_viz/issues/106)).

## Docker and Kubernetes configurations

Which of the [rules](how-it-works.md#reason-codes) applies to two containers depends on two things only: whether they share a network namespace (the host id Fast DDS derives from the IPv4 interfaces is then the same, see [Hosts and addresses](how-it-works.md#hosts-and-addresses)) and whether they share `/dev/shm` (see [Split IPC namespaces](#split-ipc-namespaces)). Where the nodes share a network namespace (D1, D4-D7) the tool ran in it; in D2 and D3 the nodes share none, so it ran in a container of its own on the bridge network (with `--ipc host` in D3). The Docker rows are measured with `talker` and `listener` of `demo_nodes_cpp`; the rows marked 2026-12-11 are on x86_64 with Fast DDS 2.14.7 (Jazzy image) and `ROS_DOMAIN_ID=77`, and every Docker row is listed in the [verification log](verification-log.md#verification-results).

| # | Configuration | Network ns | `/dev/shm` | Transport | Code | Basis |
|---|---|---|---|---|---|---|
| D1 | both nodes in one container | shared | shared | `SHM` | `same-host-guid` | measured 2026-12-11 |
| D2 | two containers, defaults (bridge network, own IPC namespace each) | separate | separate | `UDPv4` | `different-host` | measured 2026-09-05 (`multi_container`) |
| D3 | two containers on a bridge network, `--ipc=host` on both | separate | shared | `UDPv4`, `shm-not-visible` as a note | (reason code not recorded) | measured 2026-12-11 |
| D4 | `--network=host` on both, own IPC namespace each | shared | separate | `NONE`, every sample lost | `shm-ipc-namespace-split` | measured 2026-09-13 (`hostnet_split_shm`) |
| D5 | `--network=host --ipc=host` on both | shared | shared | `SHM` | `same-host-guid` | measured 2026-09-05 (`hostnet_shm`) |
| D6 | the second container with `--network=container:A --ipc=container:A` | shared | shared | `SHM` | `same-host-guid` | measured 2026-12-11 |
| D7 | the second container with `--network=container:A` only | shared | separate | `NONE`, the listener logged nothing | `shm-ipc-namespace-split` (with `shm-port-collision` and `shm-reader-port-not-visible`), and `shm-not-visible` as a note | measured 2026-12-11 |

D3 shows that a shared `/dev/shm` does not make shared memory: with separate network namespaces the host ids differ, so Fast DDS does not choose SHM and the pair runs over UDP. The `shm-not-visible` note of D3 follows from the same difference: the tool, in a network namespace of its own, has another host id than the nodes, and the visibility rule does not treat their `/dev/shm` as the one it sees. D7 is the split of D4 with a shared host id reached another way.

The Kubernetes rows are **predicted, not measured**: nothing was run on a cluster. Each is the Docker row it corresponds to, under assumptions that come from general knowledge of the container runtimes and were not checked here: (a) the containers of one Pod share one network namespace and one IPC namespace, and containerd and CRI-O mount the `/dev/shm` of the Pod sandbox into each of them; (b) `hostIPC: true` gives a container the `/dev/shm` of the node; (c) whether two Pods find each other at all depends on the CNI, and was not checked (the table is about what happens once they have discovered each other); (d) Pods on different nodes are like two hosts and are not covered.

| # | Configuration (same node) | Predicted | Like |
|---|---|---|---|
| K1 | two containers of one Pod | `SHM` | D6 |
| K2 | two Pods, defaults | `UDPv4` | D2 |
| K3 | two Pods, `hostIPC: true` on both and nothing else | `UDPv4` | D3 |
| K4 | two Pods, `hostNetwork: true` on both and nothing else | `NONE` | D4 |
| K5 | two Pods, `hostNetwork: true` and `hostIPC: true` on both | `SHM` | D5 |

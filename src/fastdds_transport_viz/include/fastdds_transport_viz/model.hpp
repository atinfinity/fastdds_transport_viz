// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Plain data model shared by the observers, the decision logic and the
// renderers. Deliberately free of Fast DDS / ROS types so that decision.cpp
// can be unit-tested without a DDS runtime.

#ifndef FASTDDS_TRANSPORT_VIZ__MODEL_HPP_
#define FASTDDS_TRANSPORT_VIZ__MODEL_HPP_

#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <string>
#include <tuple>
#include <vector>

namespace fastdds_transport_viz
{

/// Locator kinds as announced during discovery (Fast DDS LOCATOR_KIND_*).
enum class LocatorKind
{
  Invalid,
  UDPv4,
  UDPv6,
  TCPv4,
  TCPv6,
  SHM,
};

struct Locator
{
  LocatorKind kind{LocatorKind::Invalid};
  std::string address;   // dotted IPv4 / IPv6 text; empty for SHM
  uint32_t port{0};
  bool operator==(const Locator & o) const
  {
    return kind == o.kind && address == o.address && port == o.port;
  }
  bool operator!=(const Locator & o) const {return !(*this == o);}
};

enum class DataSharingKind
{
  Unknown,
  Off,
  On,
  Auto,
};

struct EndpointQos
{
  std::string reliability;   // "RELIABLE" / "BEST_EFFORT"
  std::string durability;    // "VOLATILE" / "TRANSIENT_LOCAL" / ...
  DataSharingKind data_sharing{DataSharingKind::Unknown};
  std::vector<uint64_t> data_sharing_domains;   // effective domain ids announced
  // Request/offer policies Fast DDS checks when matching (infinite = no limit)
  double deadline_s{std::numeric_limits<double>::infinity()};
  // "AUTOMATIC" / "MANUAL_BY_PARTICIPANT" / "MANUAL_BY_TOPIC"
  std::string liveliness{"AUTOMATIC"};
  double liveliness_lease_s{std::numeric_limits<double>::infinity()};
  std::string ownership{"SHARED"};              // "SHARED" / "EXCLUSIVE"
  std::vector<std::string> partitions;          // empty = the default partition
};

/// Host identity = first 4 bytes of the GUID prefix (what Fast DDS itself uses
/// to decide "same host").
using HostId = std::array<uint8_t, 4>;

/// Whether a participant with the tool's host id listens for SHM in the tool's IPC
/// namespace, from the locks of its SHM ports in the tool's /dev/shm.
enum class ShmVisibility
{
  Unprobed,     // not decidable: no probe, a lock that could not be read, only shared numbers
  Visible,      // every SHM port held here, one of them announced by no other participant
  NotVisible,   // a port nobody holds here, or one that collides with the tool's own ports
};

/// What the lock file of one SHM port says in the tool's /dev/shm (`participants` in the
/// JSON). The listener of a port holds `fastrtps_port<N>_el`; senders do not.
enum class PortLock
{
  Unprobed,   // no scan (/dev/shm unavailable) or the port was never checked
  Held,       // a living process of this IPC namespace listens on it
  Own,        // the tool's own port: a node with the same number is in another namespace
  Absent,     // no port file, or no lock file (released by its last user), here
  Stale,      // the file exists but nobody holds the lock (its listener is gone)
  Unknown,    // the lock could not be probed
};

/// RTPS packets one or more participants sent, from the RTPS_SENT counters (#253).
struct SentTraffic
{
  uint64_t packets{0};       // counted during the observation
  double bytes{0.0};
  double bytes_total{0.0};   // the counters at their last sample: since the senders started
};

/// RTPS_SENT split by what the destination locator is (#253). Sender side only.
struct DiscoveryTraffic
{
  SentTraffic multicast;   // metatraffic to a multicast locator
  SentTraffic unicast;     // metatraffic to a unicast locator of an observed participant
  SentTraffic to_tool;     // metatraffic to a unicast locator of the tool's own participants
  SentTraffic other;       // everything else, or what cannot be told from it
};

/// A discovered participant with what the split verdicts know about its shared memory:
/// the `participants` array of the JSON (#125). Endpoints name it by `participant_guid_prefix`.
struct Participant
{
  struct EndpointCounts
  {
    size_t writers{0};
    size_t readers{0};
  };
  std::string guid_prefix;
  HostId host_id{};
  std::string host_name;          // from statistics PHYSICAL_DATA, may be empty
  bool own{false};                // one of the tool's own participants
  // SHM unicast ports its endpoints announce, in the tool's view (empty on another host)
  struct ShmPort
  {
    uint32_t port{0};
    PortLock lock{PortLock::Unprobed};
    size_t announced_by{1};       // discovered participants announcing this number
    bool proof{true};             // false: only its ros_discovery_info reader has it (#118)
    bool held_twice{false};       // its process and another hold the lock here (#616)
  };
  std::vector<ShmPort> shm_ports;
  ShmVisibility shm_visibility{ShmVisibility::Unprobed};
  // From its participant announcement (#86): the Discovery Server role it declares in the
  // PARTICIPANT_TYPE property (SIMPLE / CLIENT / SUPER_CLIENT / SERVER / BACKUP; Fast DDS
  // 3.6 announces a CLIENT as SUPER_CLIENT), empty when the property is absent (another
  // vendor); its name (rmw sets the enclave, the Easy Mode daemon "DiscoveryServerAuto");
  // its vendor; the unicast locators of its discovery traffic (a server's address).
  std::string discovery_protocol;
  std::string name;
  std::string vendor;
  std::vector<Locator> metatraffic_locators;
  // The server this participant is served by, when that can be told: the only SERVER
  // discovered, or under Easy Mode the DiscoveryServerAuto on its own host. Unset otherwise
  // (a client's server list is not on the wire).
  std::optional<std::string> discovery_server;
  // #253. Every endpoint discovered of it, whatever the view shows; unset in a document from
  // before the field, whose participants then get none of the three keys.
  std::optional<EndpointCounts> endpoints;
  std::vector<Locator> metatraffic_multicast_locators;
  std::optional<DiscoveryTraffic> discovery_traffic;   // unset: it reported no RTPS_SENT
};

/// What a participant announced about itself, kept by the discovery observer per prefix.
struct ParticipantData
{
  HostId host_id{};
  std::string discovery_protocol;
  std::string name;
  std::string vendor;
  std::vector<Locator> metatraffic_locators;
  std::vector<Locator> metatraffic_multicast_locators;
};

struct Endpoint
{
  bool is_writer{false};
  std::string guid;               // 16 bytes as "xx.xx....|xx.xx.xx.xx"
  std::array<uint8_t, 16> guid_bytes{};
  // the first 4 bytes of the GUID prefix; with DDS Security see resolve_hosts() (#648)
  HostId host_id{};
  // the host id out of the SHM locator, unset when it announces none
  std::optional<HostId> shm_host_id;
  std::string participant_guid_prefix;   // 12 bytes hex, dotted
  std::string dds_topic;
  std::string dds_type;
  std::string ros_topic;          // demangled; empty when not a ROS topic
  std::string ros_type;           // demangled; empty when not a ROS type
  // REP-2011 type hash ("RIHS01_<64 hex>") out of the endpoint's USER_DATA, "" when the
  // endpoint announces none: Humble's rmw does not, nor does a non-ROS participant (#85)
  std::string type_hash;
  // whether the rmw tells Fast DDS that the type is bounded, and the members that make
  // it unbounded (the first 8); out of the installed definition with exactly this type_hash,
  // unset when there is none (#251). Bounded is necessary for data-sharing, not sufficient:
  // Lyrical's Fast DDS refuses keyed types, and the history must fit in a segment
  std::optional<bool> type_bounded;
  std::vector<std::string> type_unbounded_members;
  // XTypes EK_COMPLETE equivalence hash out of the endpoint's TypeInformation, lowercase
  // hex, "" when it announces none: Fast DDS 2.x under rmw_fastrtps never does (#193), and
  // a 3.x peer that registered no TypeObject does not either (#206)
  std::string type_information_hash;
  // ... and its EK_MINIMAL one: the only one a `minimal_bandwidth` peer announces, and
  // equal where two definitions differ only in type names or annotations (#213)
  std::string type_information_minimal_hash;
  std::string node_name;          // fully-qualified ROS node name, may be empty
  std::string host_name;          // from statistics PHYSICAL_DATA, may be empty
  std::string process;            // from statistics PHYSICAL_DATA, may be empty
  std::vector<Locator> unicast;
  std::vector<Locator> multicast;
  EndpointQos qos;
  // Fast DDS < 2.10: only the SHM locator of a same-host peer is visible
  bool same_host_locators_filtered{false};
  // host_id equals the tool's own host id (Snapshot::local_host_id); set before summarize()
  bool on_tool_host{false};
  // a data-sharing history file of this writer exists in /dev/shm
  bool datasharing_history_available{false};
  uint64_t datasharing_history_bytes{0};
  // SHM unicast ports of every endpoint of this endpoint's participant, filtered or not
  // (ros_discovery_info included), and where they are seen from the tool: two participants
  // in different IPC namespaces lose every sample they send each other over SHM
  std::set<uint32_t> participant_shm_ports;
  ShmVisibility participant_shm_visibility{ShmVisibility::Unprobed};
  // its participant's SHM ports whose lock its process and another hold in the tool's IPC
  // namespace (#616, shm_port_held_twice())
  std::set<uint32_t> participant_shm_ports_held_twice;
  // this endpoint's data-sharing segment (a writer's history, a reader's notification) as
  // seen in the tool's /dev/shm: Visible / NotVisible only for the tool's host id, a
  // listed directory and a QoS that announces data-sharing (#163). In the JSON as
  // `datasharing_segment_visibility`.
  ShmVisibility datasharing_segment_visibility{ShmVisibility::Unprobed};
  // rmw_fastrtps_cpp native buffers (Lyrical and later): the companion endpoint on
  // <topic>/_buf_cpu names the writer / reader of the parent topic it carries the data of,
  // and the parent lists its companions (internal, not in the JSON)
  std::string buffer_parent_guid;
  std::vector<std::string> buffer_companion_guids;
};

enum class Transport
{
  UDPv4,
  UDPv6,
  TCPv4,
  TCPv6,
  SHM,
  DataSharing,
  None,
};

enum class Confidence
{
  Certain,
  Likely,
};

/// What a DDS topic is, in ROS terms (#84). Services and actions are groups: several DDS
/// topics carrying one logical exchange, which the renderers collapse into a single row.
enum class TopicKind
{
  Topic,     // rt/<name>, a plain ROS topic
  Service,   // rq/<name>Request or rr/<name>Reply
  Action,    // one of the five topics rcl_action creates under <name>/_action/
  Other,     // not a ROS topic at all (a native DDS participant's own name)
};

/// Which way a member of a service or action group travels. Request and reply is the DDS
/// split; direction of travel is what a reader of the table wants, and it is what lets an
/// action's eight topics fit on one line: feedback and status go the same way as the replies.
enum class GroupDirection
{
  None,       // not a group member
  ToServer,   // the client writes (a request)
  ToClient,   // the server writes (a reply, feedback or status)
};

struct Verdict
{
  Transport transport{Transport::None};
  Confidence confidence{Confidence::Certain};
  // The reader locator the decision selected: the address (or, for SHM, the /dev/shm
  // port) the writer will deliver to. Kind Invalid when none was selected: a
  // DATA_SHARING or NONE verdict, or Fast DDS < 2.10 hiding the locators of a same-host
  // peer (reason same-host-locators-hidden) or of the end here of a pair across hosts
  // (local-locators-hidden).
  Locator locator;
  bool locator_multicast{false};
  std::vector<std::string> reasons;    // machine-readable reason codes
  std::vector<std::string> warnings;   // machine-readable warning codes
};

/// HISTORY_LATENCY samples of one writer -> reader pair (write-to-notification, seconds).
struct LatencyStat
{
  double sum{0.0};
  double min{std::numeric_limits<double>::infinity()};
  double max{-std::numeric_limits<double>::infinity()};
  double last{0.0};
  size_t samples{0};
  double mean() const {return samples ? sum / static_cast<double>(samples) : 0.0;}
  void add(double v)
  {
    sum += v; last = v; ++samples;
    if (v < min) {min = v;}
    if (v > max) {max = v;}
  }
};

/// Reliability counters of a pair over the observation (window deltas).
struct Reliability
{
  bool available{false};        // at least one of the counters below was reported
  // RTPS_LOST can be read for this pair: the reader's participant publishes it (only on a
  // sequence-number gap, so no sample means nothing lost)
  bool lost_available{false};
  // RTPS_LOST packets the reader's participant missed from the writer's participant on the
  // reader's unicast locators (participant level: shared by every pair of the two)
  uint64_t lost_packets{0};
  uint64_t resent{0};           // RESENT_DATAS of the writer
  uint64_t heartbeats{0};       // HEARTBEAT_COUNT of the writer
  uint64_t gaps{0};             // GAP_COUNT of the writer
  uint64_t acknacks{0};         // ACKNACK_COUNT of the reader
  uint64_t nackfrags{0};        // NACKFRAG_COUNT of the reader
};

/// One destination locator that carried packets of a pair, with that locator's share of
/// the pair's traffic.
struct MeasuredLocator
{
  Locator locator;
  uint64_t packets{0};   // window deltas, so the entries sum to Measurement::packets
  double bytes{0.0};     // ... and to Measurement::bytes
};

/// What the Fast DDS statistics module actually observed for a pair.
struct Measurement
{
  bool available{false};             // writer's participant publishes statistics
  std::vector<Transport> transports;  // locator kinds that carried packets to the reader
  std::vector<MeasuredLocator> locators;   // ... and the locators behind those kinds
  uint64_t packets{0};               // RTPS packets/bytes to the reader during the observation
  double bytes{0.0};
  uint64_t packets_total{0};         // ... and since the writer's participant started
  double bytes_total{0.0};
  bool latency_available{false};     // HISTORY_LATENCY values seen for this pair
  LatencyStat latency;               // write-to-notification latency (seconds) over the observation
  bool delivered{false};             // HISTORY_LATENCY sample seen for this writer->reader
  size_t delivered_samples{0};       // HISTORY_LATENCY samples seen for this pair
  /// Delivered samples per second (#143): HISTORY_LATENCY samples of the pair inside the rate
  /// window, (n - 1) over the span of their source timestamps. Nothing below two samples.
  bool rate_available{false};
  double delivered_per_s{0.0};
  /// The reader-side participant's statistics writer skipped sequence numbers inside the
  /// window: the rate is at least this, and the tool cannot say which of its pairs lost.
  bool rate_lower_bound{false};
  /// The window the rate was measured over, seconds: 0 stands for the whole observation
  /// (one-shot, printed as observation_seconds), kStatsRateWindowSeconds under --watch.
  double rate_window_s{0.0};
  Reliability reliability;           // losses, resends, heartbeats, acknacks (window deltas)
  bool data_count_available{false};  // the writer's participant publishes DATA_COUNT
  uint64_t data_submessages{0};      // DATA/DATA_FRAG the writer sent through a transport
                                     // during the observation (DATA_COUNT delta)
};

struct Pair
{
  const Endpoint * writer{nullptr};
  const Endpoint * reader{nullptr};
  Verdict verdict;
  Measurement measured;
};

struct TopicSummary
{
  std::string dds_topic;
  std::string display_topic;    // ROS name when available, else DDS name
  std::string display_type;
  std::string dds_type;         // the first endpoint's, needed to tell an action from a forgery
  bool is_ros_topic{false};
  // Grouping discriminator (#84): what this topic is, which service or action owns it, and
  // which way it travels. The topics array keeps one entry per DDS topic; the grouping itself
  // happens in each renderer.
  TopicKind kind{TopicKind::Other};
  std::string group;            // owning service/action ROS name; "" for a plain topic
  GroupDirection direction{GroupDirection::None};
  std::vector<const Endpoint *> writers;
  std::vector<const Endpoint *> readers;
  std::vector<Pair> pairs;
  std::vector<std::string> unmatched_reasons;   // e.g. no-matching-reader
  bool latency_available{false};     // at least one pair has HISTORY_LATENCY values
  double latency{0.0};               // the slowest pair: max of the pairs' mean latency (seconds)
  bool reliability_available{false};  // at least one pair has reliability counters
  bool lost_available{false};        // at least one pair has lost_available
  uint64_t lost_packets{0};          // over the pairs, each RTPS_LOST entry counted once
  uint64_t resent{0};
};

// ---- statistics module data (--stats) ----------------------------------------

struct HostInfo
{
  std::string host;
  std::string user;
  std::string process;
};

/// Latest cumulative RTPS_SENT (RTPS_LOST) counter for (source participant, destination
/// locator).
struct TrafficSample
{
  std::string src_participant_prefix;   // 12-byte prefix, dotted hex
  Locator dst;
  uint64_t packets{0};          // cumulative counters at the last sample
  double bytes{0.0};
  uint64_t packets_first{0};    // ... and at the first sample of the observation
  double bytes_first{0.0};
  size_t samples{0};
  // RTPS_LOST only: the participant that published the sample, i.e. the one that missed
  // the packets (the sender of RTPS_SENT is src itself); empty in older JSON documents
  std::string reporter_participant_prefix{};
};

/// DATA_COUNT samples of one writer: cumulative count at the first and the last sample.
struct DataCountSample
{
  uint64_t first{0};
  uint64_t last{0};
  size_t samples{0};
};

/// DDS name of the Fast DDS DATA_COUNT statistics topic.
inline constexpr const char * kStatsDataCountTopic = "_fastdds_statistics_data_count";
/// DDS name of the Fast DDS RTPS_LOST statistics topic.
inline constexpr const char * kStatsRtpsLostTopic = "_fastdds_statistics_rtps_lost";
/// DDS name of the Fast DDS HISTORY_LATENCY statistics topic: the reader's participant
/// publishes it, and the latency and the rate of a pair come from it.
inline constexpr const char * kStatsHistoryLatencyTopic =
  "_fastdds_statistics_history2history_latency";

/// HISTORY_LATENCY samples of one writer -> reader pair inside the rate window (#143): how
/// many, and the source timestamps (seconds) of the first and the last. The delivered rate is
/// (samples - 1) / (last - first), so two samples are the least that gives one.
struct DeliveryWindow
{
  uint64_t samples{0};
  double first_s{0.0};
  double last_s{0.0};
};

struct StatsData
{
  bool enabled{false};
  std::map<std::string, HostInfo> physical;   // participant prefix -> host info
  std::vector<TrafficSample> traffic;
  // (writer, reader) guid -> HISTORY_LATENCY samples
  std::map<std::pair<std::string, std::string>, size_t> delivered;
  // (writer, reader) guid -> HISTORY_LATENCY values
  std::map<std::pair<std::string, std::string>, LatencyStat> latency;
  /// (writer, reader) guid -> HISTORY_LATENCY samples inside the rate window (#143)
  std::map<std::pair<std::string, std::string>, DeliveryWindow> delivery_window;
  /// Reader-side participant prefix -> HISTORY_LATENCY samples its statistics writer numbered
  /// inside the rate window that the tool did not get (#143). The sequence numbers are per
  /// statistics writer, one per participant, across all of its pairs: a gap says the counts of
  /// every pair that participant reads are lower bounds, and never which of them.
  std::map<std::string, uint64_t> latency_gaps;
  /// The rate window in seconds: kStatsRateWindowSeconds under --watch, 0 for the whole
  /// observation (one-shot).
  double rate_window_s{0.0};
  std::map<std::string, DataCountSample> data_count;       // writer guid -> DATA_COUNT
  // RTPS_LOST: reporter = the receiving participant (the sample's publisher), src = the
  // remote sending participant, dst = the reporter's own locator that src addressed
  std::vector<TrafficSample> lost;
  std::map<std::string, DataCountSample> resent_datas;     // writer guid -> RESENT_DATAS
  std::map<std::string, DataCountSample> heartbeats;       // writer guid -> HEARTBEAT_COUNT
  std::map<std::string, DataCountSample> gaps;             // writer guid -> GAP_COUNT
  std::map<std::string, DataCountSample> acknacks;         // reader guid -> ACKNACK_COUNT
  std::map<std::string, DataCountSample> nackfrags;        // reader guid -> NACKFRAG_COUNT
  // (participant prefix, statistics topic) discovered
  std::set<std::pair<std::string, std::string>> statistics_writers;
  // prefixes of the participants that published a statistics sample (not those named in one)
  std::set<std::string> participants_with_stats;
  /// IP addresses of the tool's own host. Fast DDS shows the locators of participants on
  /// the same host as 127.0.0.1 / ::1, while a remote writer's RTPS_SENT names the real
  /// address, so both spellings must match.
  std::set<std::string> local_addresses;
  /// Whether the observed nodes' statistics DataWriters keep the default limit of 10
  /// instances (Fast DDS before 3.5), taken from the Fast DDS the tool is built with.
  /// When false, apply_stats never reports stats-writer-instance-limit-suspected.
  bool writer_instance_limit{true};
  size_t samples{0};
  /// Statistics samples that never reached the tool (#134). `samples_lost` counts those the
  /// writers' keep-last history overwrote inside the observation window, `samples_rejected`
  /// those a reader resource limit refused; both mean a pair can show no measurement although
  /// it carries traffic. `samples_lost_at_start` counts the burst a reader sees while the
  /// statistics writers are still matching it (their history had already moved on): it says
  /// nothing about the tool keeping up, so it stays out of the warning. All three are
  /// cumulative over the run, `--watch` included.
  uint64_t samples_lost{0};
  /// The part of samples_lost that HISTORY_LATENCY's reader reported (#141). That reader is
  /// best-effort by design, so it sees every sequence gap; the samples it misses coarsen the
  /// LATENCY of a pair instead of costing its measurement, which is why the warning leaves
  /// them out.
  uint64_t samples_lost_latency{0};
  uint64_t samples_lost_at_start{0};
  uint64_t samples_rejected{0};
  /// Statistics DataWriters the readers could not match because their QoS is incompatible
  /// (#141): their samples never arrive and are never counted as lost either.
  uint64_t writers_incompatible_qos{0};
  /// The settle rule of a --stats one-shot (#168): RTPS_SENT writers the reader
  /// matched (`writers_announced`), those of them a sample was taken from (`writers_heard`),
  /// the RTPS_SENT instances measuring a pair (`measured_instances`, #179), whether the wait
  /// ended because both agreed (`settled`) and when (`settled_at_s`, negative when the run hit
  /// --timeout first, or under --watch).
  uint64_t writers_announced{0};
  uint64_t writers_heard{0};
  uint64_t measured_instances{0};
  /// Pairs of the observed system that could ever show a measured packet (#201): the two ends
  /// are in different processes, so Fast DDS has to send something. Zero means every delivery
  /// is intra-process and no RTPS_SENT will arrive, whatever the run waits for - which is what
  /// the settle rule above then skips. From count_measurable_pairs() over the raw snapshot.
  uint64_t measurable_pairs{0};
  bool settled{false};
  double settled_at_s{-1.0};
  /// Pairs in this document whose delivery HISTORY_LATENCY proves (#147), and those of them
  /// RTPS_SENT shows no packet for: the lost measurements. Only a delivery proof tells a
  /// starved RTPS_SENT instance from an idle one - the instance itself looks the same, one
  /// sample from before the run and nothing to subtract it from. Data-sharing pairs (no RTPS
  /// trace by design), pairs that should carry nothing (qos-incompatible, IPC split) and
  /// stats-writer-instance-limit-suspected pairs (the writer side's limit, not the tool's
  /// loss) are in neither number. Set by note_unmeasured_pairs().
  uint64_t pairs_delivered{0};
  uint64_t pairs_delivered_unmeasured{0};
  /// The unmeasured pairs no lost sample explains (#152): no RTPS_SENT instance was ever seen
  /// for the pair (packets_total 0), or no counter sample was lost at all. They raise
  /// rtps-sent-absent; stats-samples-lost counts only the rest.
  uint64_t pairs_delivered_absent{0};
  /// Document-level warning codes, like ShmInfo::warnings: stats-samples-lost, rtps-sent-absent.
  std::vector<std::string> warnings;
};

// ---- shared memory of the tool's environment -----------------------------------

/// /dev/shm capacity and what Fast DDS keeps there (see shm_info.hpp).
struct ShmInfo
{
  bool available{false};             // the directory exists and statvfs() succeeded
  std::string path;                  // e.g. "/dev/shm"
  uint64_t total_bytes{0};
  uint64_t used_bytes{0};
  uint64_t free_bytes{0};
  uint64_t fastdds_bytes{0};         // size of every fastrtps_* / fast_datasharing_* file
  size_t segments{0};                // fastrtps_<hex>: one per participant
  size_t stale_segments{0};          // ... whose lock file nobody holds (owner gone)
  size_t ports{0};                   // fastrtps_port<N>: ring buffers of the SHM locators
  size_t stale_ports{0};             // ... without a holder of the lock file
  size_t datasharing_histories{0};   // fast_datasharing_<writer guid>
  size_t datasharing_unmatched{0};   // ... not belonging to a discovered writer or reader
  size_t datasharing_notifications{0};   // fast_datasharing_<reader guid> of discovered readers
  std::vector<uint32_t> checked_ports;   // SHM ports of observed nodes with the tool's host id
  std::vector<uint32_t> missing_ports;   // ... not held here by a living node process
  std::vector<uint32_t> unknown_ports;   // ... of those, the lock is free or could not be probed
  std::map<uint32_t, PortLock> port_locks;   // every checked port, for the JSON `participants`
  // pids holding the lock of each checked port, by name or through a name a Fast DDS release
  // removed (#461, #616); empty without procfs or a number several participants announce
  std::map<uint32_t, std::set<int>> port_holders;
  size_t other_host_participants{0};  // observed participants with another host id
  bool nodes_visible{true};          // missing_ports.empty() && other_host_participants == 0
  std::vector<std::string> warnings;  // shm-stale-files, shm-nearly-full, shm-not-visible
  std::map<std::string, uint64_t> datasharing_by_writer;   // writer guid -> history bytes
  std::set<std::string> datasharing_notification_readers;   // reader guids with a segment here
  bool listed{false};                // the directory listing succeeded (internal)
};

// ---- kernel counters of the tool's network namespace ------------------------------

/// What the default participant profile of the tool's environment asks of the transports
/// (#252), read through Fast DDS: the largest value among its UDP transports (the built-in one
/// takes listen_socket_buffer_size / send_socket_buffer_size) and among its SHM transports.
/// Unset: the profile has no such transport. A socket buffer of 0 leaves the size to the
/// kernel (net.core.rmem_default / wmem_default); a segment of 0 to Fast DDS.
/// An entry of the interface whitelist of a UDP transport of a profile (#252), with the family
/// of that transport: Fast DDS looks for it among the addresses of that family alone.
struct ProfileWhitelistEntry
{
  std::string entry;       // "192.168.1.5", "fe80::1", "eth0"
  bool ipv6{false};        // a UDPv6 transport
  bool operator==(const ProfileWhitelistEntry & o) const
  {
    return entry == o.entry && ipv6 == o.ipv6;
  }
};

struct ProfileLimits
{
  /// An entry of the interface whitelists that no interface of this host has (#252). Only an
  /// address is kept: an interface name is private, it is said by its position alone.
  struct WhitelistEntry
  {
    size_t position{0};      // 1-based, among the whitelist_entries
    std::string address;     // "" for an interface name
    bool operator==(const WhitelistEntry & o) const
    {
      return position == o.position && address == o.address;
    }
  };
  std::optional<uint64_t> receive_buffer_bytes, send_buffer_bytes, max_message_bytes;
  std::optional<uint64_t> shm_segment_bytes;
  /// The distinct entries (per family) of the interface whitelists of the UDP transports: the
  /// interface_allowlist of one where Fast DDS has it and it is not empty, else its
  /// interfaceWhiteList, as Fast DDS uses them; unset: no UDP transport.
  std::optional<uint64_t> whitelist_entries;
  /// Those of them no interface here has; unset: no UDP transport, the interfaces could not be
  /// listed, or a document from before this field.
  std::optional<std::vector<WhitelistEntry>> whitelist_unknown;
  bool operator==(const ProfileLimits & o) const
  {
    return receive_buffer_bytes == o.receive_buffer_bytes &&
           send_buffer_bytes == o.send_buffer_bytes &&
           max_message_bytes == o.max_message_bytes && shm_segment_bytes == o.shm_segment_bytes &&
           whitelist_entries == o.whitelist_entries && whitelist_unknown == o.whitelist_unknown;
  }
};

/// Changes of the kernel's UDP and IP counters while the tool observed (host_info.hpp). Unset:
/// could not be read, or went backwards; never 0 then.
struct HostCounters
{
  struct Udp
  {
    std::optional<uint64_t> rcvbuf_errors, sndbuf_errors;
  };
  struct Ip
  {
    std::optional<uint64_t> reasm_reqds, reasm_fails, frag_creates;
  };
  /// Datagrams one socket of one participant lost to its full receive buffer.
  struct Overflow
  {
    std::string guid_prefix;
    std::vector<std::string> nodes;   // may be empty: no node name known
    LocatorKind kind{LocatorKind::Invalid};
    uint32_t port{0};
    uint64_t drops{0};                // at least this many
  };
  /// A pair whose UDP datagrams the kernel splits into IP fragments on their way out (#252).
  /// No interface is named: only the MTU of the one the route to the reader leaves by.
  struct Fragmentation
  {
    std::string writer_guid;
    std::string reader_guid;
    uint64_t mtu{0};            // of the interface the route to the reader's locator leaves by
    uint64_t sample_bytes{0};   // about: the pair's UDP bytes over the writer's DATA_COUNT
    uint64_t ip_fragments{0};   // of a UDP datagram of sample_bytes at that MTU
    bool operator==(const Fragmentation & o) const
    {
      return writer_guid == o.writer_guid && reader_guid == o.reader_guid && mtu == o.mtu &&
             sample_bytes == o.sample_bytes && ip_fragments == o.ip_fragments;
    }
  };
  bool present{false};                // false: a document from before #252
  double window_s{0.0};
  std::optional<uint64_t> rmem_max, rmem_default, wmem_max, wmem_default;   // net.core.*
  Udp udp, udp6;                      // of the whole network namespace, any program
  Ip ip, ip6;
  std::vector<Overflow> overflows;
  size_t participants_checked{0};     // every UDP unicast socket of it was found and compared
  size_t participants_unchecked{0};   // ... not: what its sockets dropped is unknown
  size_t other_host_participants{0};  // its counters are on another host
  /// The profile of the tool's environment; unset: none, or one that leaves the transports
  /// as Fast DDS builds them in. Proven for the tool's participant only, not for the nodes.
  std::optional<ProfileLimits> profile;
  /// The pairs of a writer of this host whose datagrams leave in two or more IP fragments;
  /// unset: no --stats, or a document from before this field. A pair whose route or size is
  /// unknown has no row.
  std::optional<std::vector<Fragmentation>> fragmentation;
  /// The interfaces that are up and running, not loopback, and carry multicast
  /// (IFF_MULTICAST); unset: they could not be listed, or a document from before this field.
  /// Only counted, never named.
  std::optional<uint64_t> multicast_interfaces;
  bool multicast_unavailable{false};  // internal: set_multicast() found the three conditions
  std::vector<std::string> warnings;
  bool unreadable{false};             // internal: some counter is unset that should not be
};

/// The sockets behind a udp-receive-buffer-overflow and the time they were watched, for what
/// reports the code away from the host line (doctor, advise).
struct OverflowDetail
{
  std::vector<HostCounters::Overflow> overflows;
  double window_s{0.0};
};

/// "/node lost at least 3 datagram(s) on UDPv4 port 7411": the one wording of every text.
std::string overflow_text(const HostCounters::Overflow & overflow);

/// overflow_text() with the window: "... port 7411 (over 6.0 s)".
std::string overflow_text(const HostCounters::Overflow & overflow, double window_s);

/// The socket buffers the profile requests above what the kernel grants, as the host line
/// says them: "receive 8388608 > rmem_max 4194304, send ..."; "" for none. A request of 0
/// (the kernel's default) or an unknown sysctl is never one.
std::string profile_excess_text(const HostCounters & host);

/// The entries of the profile's interface whitelists no interface here has, as the host line
/// says them: an address as it is, a name by its position, "10.9.9.9, entry 3 of 3"; "" for
/// none.
std::string whitelist_unknown_text(const HostCounters & host);

/// Fragments of one datagram at which udp-fragmentation-heavy is reported.
inline constexpr uint64_t kHeavyIpFragments = 8;

/// The largest UDP payload of one datagram: 65535 less the UDP header and, over IPv4, the
/// 20-byte IP header (the IPv6 payload length leaves its 40-byte header out).
inline constexpr uint64_t kMaxUdpPayloadV4 = 65507;
inline constexpr uint64_t kMaxUdpPayloadV6 = 65527;

/// The pairs of `host.fragmentation` at kHeavyIpFragments or more, as the host line says them:
/// "2 pair(s), the most about 60000 B in 41 IP fragments at MTU 1500"; "" for none.
std::string fragmentation_text(const HostCounters & host);

/// "0" when `host.warnings` has multicast-unavailable, as the host line says the interfaces
/// that carry multicast; "" without the code (the count alone is no finding).
std::string multicast_text(const HostCounters & host);

/// The detail when `code` is udp-receive-buffer-overflow; nullopt for any other code.
std::optional<OverflowDetail> overflow_detail(
  const std::string & code, const HostCounters & host);

// ---- frame-to-frame changes (--watch) ------------------------------------------

struct PairKey
{
  std::string topic;          // display topic name
  std::string writer_guid;
  std::string reader_guid;
  // The nodes behind the GUIDs, carried for the reader of a `changes` object and for
  // `diff --key node`; not part of the identity (a GUID names one endpoint of one node).
  std::string writer_node;
  std::string reader_node;
  PairKey() = default;
  PairKey(
    std::string topic_, std::string writer_guid_, std::string reader_guid_,
    std::string writer_node_ = "", std::string reader_node_ = "")
  : topic(std::move(topic_)), writer_guid(std::move(writer_guid_)),
    reader_guid(std::move(reader_guid_)), writer_node(std::move(writer_node_)),
    reader_node(std::move(reader_node_)) {}
  bool operator<(const PairKey & o) const
  {
    return std::tie(topic, writer_guid, reader_guid) <
           std::tie(o.topic, o.writer_guid, o.reader_guid);
  }
  bool operator==(const PairKey & o) const
  {
    return topic == o.topic && writer_guid == o.writer_guid && reader_guid == o.reader_guid;
  }
};

/// The part of a pair's verdict whose change is worth highlighting.
struct PairState
{
  Transport transport{Transport::None};
  Confidence confidence{Confidence::Certain};
  std::vector<Transport> measured;
  // Locator identities only, never MeasuredLocator: its counters grow every frame and
  // would report every active pair as changed.
  Locator locator;
  std::vector<Locator> measured_locators;
  std::vector<std::string> warnings;
  bool operator==(const PairState & o) const
  {
    return transport == o.transport && confidence == o.confidence && measured == o.measured &&
           locator == o.locator && measured_locators == o.measured_locators &&
           warnings == o.warnings;
  }
  bool operator!=(const PairState & o) const {return !(*this == o);}
};

struct PairChange
{
  PairKey key;          // the pair in the current frame / the after snapshot
  PairState from;
  PairState to;
  // The same pair in the previous frame. Equal to `key` in --watch and with `diff --key
  // guid`; with `--key node` the GUIDs differ when the nodes were restarted in between.
  PairKey before_key;
  PairChange() = default;
  PairChange(PairKey key_, PairState from_, PairState to_)
  : key(key_), from(std::move(from_)), to(std::move(to_)), before_key(std::move(key_)) {}
  PairChange(PairKey key_, PairState from_, PairState to_, PairKey before_key_)
  : key(std::move(key_)), from(std::move(from_)), to(std::move(to_)),
    before_key(std::move(before_key_)) {}
};

/// How two snapshots' pairs are matched (see diff_snapshots()).
enum class KeyMode
{
  Guid,   // (topic, writer GUID, reader GUID): --watch, `diff --key guid`
  Node,   // (topic, writer node, reader node): `diff --key node`, survives node restarts
};

/// Where the previous snapshot of a comparison came from (`diff` only).
struct SnapshotRef
{
  std::string observed_at;
  int domain{0};
};

struct Changes
{
  std::vector<PairKey> added;
  std::vector<PairKey> removed;
  std::vector<PairChange> changed;
  KeyMode key{KeyMode::Guid};
  std::optional<SnapshotRef> before;   // the before document of `transport_viz diff`
  bool empty() const {return added.empty() && removed.empty() && changed.empty();}
};

/// Whether discovery had settled when the observation stopped: the endpoints the nodes
/// announce in `ros_discovery_info` against the endpoints discovery actually delivered
/// (#133). Nothing here is a property of the observed system, only of the observation.
struct DiscoveryStatus
{
  /// true when every announced endpoint was discovered, false when some were missed or a
  /// live participant had no endpoint discovered (#405), unset otherwise when no live
  /// participant announced anything (no `ros_discovery_info` sample, or the reader could not
  /// be created): then nothing can be said either way.
  std::optional<bool> complete;
  std::string stopped_on;        // "quiet" (a silent --quiet window) or "timeout"
  size_t events{0};              // discovery callbacks the observation saw
  size_t endpoints{0};           // remote endpoints discovered, before any view filter
  size_t announced_not_discovered{0};   // announced by a live participant, never discovered
  // live participants with no endpoint discovered, those that may have none aside (#405);
  // above 0 makes `complete` false
  size_t participants_without_endpoints{0};
  // ... of those, the ones with DDS Security on while the tool has it off (#649): their
  // endpoints never come, however long the run (for the message; not in the JSON)
  size_t participants_need_security{0};
  // the floor applied to the quiet stop (the run waits max(--quiet, this)): 3.5 when the observer
  // participant had initial peers (static peers, or LOCALHOST), 0 otherwise (#405)
  double min_observation_seconds{0.0};
  // ... spread over how many participants, which together announced how many endpoints
  // (for the message; not in the JSON)
  size_t participants_incomplete{0};
  size_t announced_by_incomplete{0};
  // How the observer itself discovers (#86): its Discovery Server role (SIMPLE, CLIENT,
  // SUPER_CLIENT), the servers it is configured for, as parsed from ROS_DISCOVERY_SERVER
  // (the raw value kept next to it) or implied by ROS2_EASY_MODE (the IP, empty otherwise).
  std::string observer_protocol{"SIMPLE"};
  std::vector<Locator> discovery_servers;
  std::string discovery_server_env;
  std::string easy_mode;
};

/// What discovery_load() needs besides the participants; not in the JSON (#253).
struct DiscoveryLoadInputs
{
  /// participant prefix -> unicast and multicast locators of its endpoints, the tool's too
  std::map<std::string, std::vector<Locator>> user_locators;
  /// UDP ports the tool's process is bound to; unset when that could not be read. The
  /// discovery participant is told by them: it never discovers itself.
  std::optional<std::set<std::pair<LocatorKind, uint32_t>>> own_udp_ports;
  /// The SPDP multicast port of the tool's own participant, from its port parameters (#387):
  /// a participant found by multicast uses the same one. Unset (a document read back, a test
  /// snapshot): the default, 7400 + 250 x domain.
  std::optional<uint32_t> spdp_port;
  /// What the kernel of this host says for discovery-multicast-over-wifi (host_info.hpp,
  /// wireless_sockets()).
  struct Wireless
  {
    std::set<std::string> local_addresses;   // every IPv4 address of an interface here
    /// UDPv4 ports with a socket that is not the tool's own, bound to an address of a wireless
    /// interface that is up and carries multicast, or to every address while there is such an
    /// interface
    std::set<uint32_t> udp_ports;
    /// UDPv4 ports with a socket that is not the tool's own and receives multicast: bound to
    /// every address or to a group address, while there is such an interface
    std::set<uint32_t> multicast_ports;
    /// The same of IPv6 (#387): the IPv6 addresses without their scope, and the UDPv6 ports
    /// of /proc/net/udp6 ("::" is every address, a group address is in ff00::/8)
    std::set<std::string> local_addresses6;
    std::set<uint32_t> udp6_ports;
    std::set<uint32_t> multicast6_ports;
  };
  /// Unset: could not be read, and the code is never said.
  std::optional<Wireless> wireless;
};

/// SIMPLE participants, the tool's own aside, at which discovery-participants-high is reported
/// (#253). From the scale verification (#74, docs/verification-log.md "Scale results"): the
/// smallest rung of the synthetic ladder, 40 processes of one node each, at which a
/// participant that had just started (the tool) finished discovering within 3 s, its default
/// --timeout then (6 s since #405), on none of the distributions measured (Humble, Jazzy,
/// Kilted, Lyrical: 3.0 to 3.1 s, the timeout; on Kilted it saw 37 of the 40). At 20 it
/// finished on Jazzy (1.4 to 2.5 s) and in all runs but one not on Lyrical (3.0 s).
inline constexpr size_t kDiscoveryParticipantsHigh = 40;

/// Metatraffic the participants sent, in bytes per second, from which discovery-traffic-dominant
/// can be reported (#253): the floor meant to keep a small idle system silent, on which metatraffic
/// is always most of the traffic. A choice, not a measured limit: it is above every observation of
/// the two demo nodes recorded in docs/pitfalls.md "When discovery is the load" (152 B/s to 7.76
/// kB/s, whatever the discovery settings), and nothing says that less is harmless or more is
/// harmful.
inline constexpr double kDiscoveryTrafficDominantMinBytesPerSecond = 10000.0;

/// How much there is to discover, and the metatraffic measured (#253). The tool's own
/// participants are in no figure but `own_participants` and `traffic.to_tool`.
struct DiscoveryLoad
{
  struct Host
  {
    HostId host_id{};
    size_t participants{0};
    std::optional<size_t> processes;
    size_t endpoints{0};
  };
  struct Traffic
  {
    double window_s{0.0};
    DiscoveryTraffic sent;
    size_t participants_reporting{0};   // published RTPS_SENT
    bool lower_bound{false};
  };
  size_t participants{0};
  size_t own_participants{0};
  std::optional<size_t> hosts;       // unset: a GUID prefix does not carry the host
  std::optional<size_t> processes;   // ... nor the process
  std::vector<Host> per_host;        // by host_id
  std::map<std::string, size_t> protocols;   // the PARTICIPANT_TYPE announced, "" for none
  size_t endpoints{0};
  size_t max_endpoints_per_participant{0};
  uint64_t participant_pairs{0};     // n(n-1) of the n SIMPLE participants: arithmetic only
  std::optional<Traffic> traffic;    // unset: no participant reported RTPS_SENT
  /// discovery-participants-high: kDiscoveryParticipantsHigh SIMPLE participants or more.
  /// discovery-multicast-over-wifi: the discovery socket of a SIMPLE participant of this host
  /// is bound to a wireless interface, and somebody but the tool listens for the multicast.
  /// discovery-traffic-dominant: the metatraffic measured (multicast and unicast, not that to
  /// the tool) is kDiscoveryTrafficDominantMinBytesPerSecond or more and more than `other`,
  /// and no number is a lower bound. Empty in a document from before the key.
  std::vector<std::string> warnings;
};

struct Snapshot
{
  int domain{0};
  std::string observed_at;      // ISO-8601 UTC
  /// The same time in ns since the Unix epoch (#319); unset in documents from before it.
  std::optional<int64_t> observed_at_ns;
  double observation_seconds{0.0};
  HostId local_host_id{};
  std::vector<Endpoint> endpoints;
  std::vector<Participant> participants;   // every discovered one, sorted by guid_prefix
  std::vector<TopicSummary> topics;
  StatsData stats;
  ShmInfo shm;                  // shared memory of the environment the tool runs in
  HostCounters host;            // kernel counters of the network namespace the tool runs in
  DiscoveryStatus discovery;    // how complete the view behind this snapshot is
  DiscoveryLoadInputs discovery_inputs;
  std::optional<DiscoveryLoad> discovery_load;   // unset in documents from before #253
  bool has_changes{false};      // true in --watch mode: `changes` is meaningful
  Changes changes;              // relative to the previously rendered frame
  /// The verdicts are those of this binary's decision_rules(), so the document may carry the
  /// rules (#257); false for a loaded document that carries none, or others.
  bool decision_rules_current{true};
};

// ---- small helpers -------------------------------------------------------

std::string to_string(LocatorKind kind);
std::string to_string(Transport transport);
std::string to_string(Confidence confidence);
std::string to_string(TopicKind kind);
std::string to_string(GroupDirection direction);
std::string to_string(DataSharingKind kind);
std::string to_string(KeyMode mode);
std::string to_string(ShmVisibility visibility);   // "visible" / "not-visible" / "unprobed"
std::string to_string(PortLock lock);              // "held", "own", ...
std::string host_id_hex(const HostId & id);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__MODEL_HPP_

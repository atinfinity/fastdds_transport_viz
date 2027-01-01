// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/decision.hpp"

#include <fnmatch.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/host_identity.hpp"

namespace fastdds_transport_viz
{

namespace
{

bool has_kind(const Endpoint & e, LocatorKind kind)
{
  auto pred = [kind](const Locator & l) {return l.kind == kind;};
  return std::any_of(e.unicast.begin(), e.unicast.end(), pred) ||
         std::any_of(e.multicast.begin(), e.multicast.end(), pred);
}

/// The endpoint's first announced locator of `kind`, or nullptr. Unicast before
/// multicast, matching the order Fast DDS walks them in.
const Locator * find_locator(const Endpoint & e, LocatorKind kind)
{
  for (const auto * list : {&e.unicast, &e.multicast}) {
    for (const auto & l : *list) {
      if (l.kind == kind) {return &l;}
    }
  }
  return nullptr;
}

std::set<std::string> ip_addresses(const Endpoint & e)
{
  std::set<std::string> out;
  for (const auto & l : e.unicast) {
    if (l.kind == LocatorKind::UDPv4 || l.kind == LocatorKind::UDPv6 ||
      l.kind == LocatorKind::TCPv4 || l.kind == LocatorKind::TCPv6)
    {
      out.insert(l.address);
    }
  }
  return out;
}

Transport transport_for(LocatorKind kind)
{
  switch (kind) {
    case LocatorKind::UDPv4: return Transport::UDPv4;
    case LocatorKind::UDPv6: return Transport::UDPv6;
    case LocatorKind::TCPv4: return Transport::TCPv4;
    case LocatorKind::TCPv6: return Transport::TCPv6;
    case LocatorKind::SHM: return Transport::SHM;
    default: return Transport::None;
  }
}

std::string reason_for(LocatorKind kind)
{
  switch (kind) {
    case LocatorKind::UDPv4: return "common-udpv4-locator";
    case LocatorKind::UDPv6: return "common-udpv6-locator";
    case LocatorKind::TCPv4: return "common-tcpv4-locator";
    case LocatorKind::TCPv6: return "common-tcpv6-locator";
    default: return "no-common-transport";
  }
}

/// Pick the network (non-SHM) locator the writer will use to reach the reader: walk the
/// reader's unicast locators in announced order, then its multicast locators, and take
/// the first one whose kind the writer can also speak.
bool pick_network_locator(
  const Endpoint & writer, const Endpoint & reader, Locator & out, bool & multicast)
{
  static const LocatorKind network_kinds[] = {
    LocatorKind::UDPv4, LocatorKind::UDPv6, LocatorKind::TCPv4, LocatorKind::TCPv6};
  bool in_multicast = false;
  for (const auto * list : {&reader.unicast, &reader.multicast}) {
    for (const auto & l : *list) {
      bool is_network = std::find(std::begin(network_kinds), std::end(network_kinds), l.kind) !=
        std::end(network_kinds);
      if (is_network && has_kind(writer, l.kind)) {
        out = l;
        multicast = in_multicast;
        return true;
      }
    }
    in_multicast = true;
  }
  return false;
}

bool domains_intersect(const std::vector<uint64_t> & a, const std::vector<uint64_t> & b)
{
  for (auto x : a) {
    if (std::find(b.begin(), b.end(), x) != b.end()) {
      return true;
    }
  }
  return false;
}

}  // namespace

namespace
{
int durability_rank(const std::string & d)
{
  if (d == "VOLATILE") {return 0;}
  if (d == "TRANSIENT_LOCAL") {return 1;}
  if (d == "TRANSIENT") {return 2;}
  if (d == "PERSISTENT") {return 3;}
  return -1;   // unknown: do not judge
}

int liveliness_rank(const std::string & l)
{
  if (l == "AUTOMATIC") {return 0;}
  if (l == "MANUAL_BY_PARTICIPANT") {return 1;}
  if (l == "MANUAL_BY_TOPIC") {return 2;}
  return -1;
}

/// DDS partition matching: a name may be a pattern ('*', '?', '[...]' as in fnmatch) and
/// matches the other side's plain name; an empty list is the default partition "".
bool partitions_match(const std::vector<std::string> & w, const std::vector<std::string> & r)
{
  const std::vector<std::string> empty{""};
  const auto & ws = w.empty() ? empty : w;
  const auto & rs = r.empty() ? empty : r;
  for (const auto & a : ws) {
    for (const auto & b : rs) {
      if (a == b || ::fnmatch(a.c_str(), b.c_str(), 0) == 0 ||
        ::fnmatch(b.c_str(), a.c_str(), 0) == 0)
      {
        return true;
      }
    }
  }
  return false;
}
}  // namespace

std::vector<std::string> qos_incompatibilities(const Endpoint & writer, const Endpoint & reader)
{
  std::vector<std::string> out;
  const auto & w = writer.qos;
  const auto & r = reader.qos;
  if (w.reliability == "BEST_EFFORT" && r.reliability == "RELIABLE") {
    out.push_back("reliability");
  }
  if (durability_rank(w.durability) >= 0 && durability_rank(r.durability) >= 0 &&
    durability_rank(w.durability) < durability_rank(r.durability))
  {
    out.push_back("durability");
  }
  // the writer must promise at least the requested rate
  if (w.deadline_s > r.deadline_s) {
    out.push_back("deadline");
  }
  if ((liveliness_rank(w.liveliness) >= 0 && liveliness_rank(r.liveliness) >= 0 &&
    liveliness_rank(w.liveliness) < liveliness_rank(r.liveliness)) ||
    w.liveliness_lease_s > r.liveliness_lease_s)
  {
    out.push_back("liveliness");
  }
  if (w.ownership != r.ownership) {
    out.push_back("ownership");
  }
  if (!partitions_match(w.partitions, r.partitions)) {
    out.push_back("partition");
  }
  return out;
}

namespace
{

std::set<uint32_t> shm_ports(const Endpoint & e)
{
  std::set<uint32_t> out = e.participant_shm_ports;
  for (const auto & l : e.unicast) {
    if (l.kind == LocatorKind::SHM) {out.insert(l.port);}
  }
  return out;
}

/// Evidence that two same-host participants listen for SHM in different IPC namespaces.
/// A unicast SHM port is listened on by one participant per namespace, so the same number
/// announced by both proves it from any of the host's IPC namespaces; otherwise one side
/// visible from the tool's namespace and the other not does. Fast DDS breaks the first rule
/// when a release removes the lock file another participant holds (#461): the next one to
/// try the number takes it too. A shared number whose lock both participants' processes
/// hold in the tool's namespace (one of them, at least, through such a removed name), while
/// both sides are visible from there, is that race and no evidence (#616).
std::vector<std::string> ipc_split_reasons(const Endpoint & writer, const Endpoint & reader)
{
  std::vector<std::string> out;
  if (writer.participant_guid_prefix == reader.participant_guid_prefix) {
    return out;
  }
  const auto wv = writer.participant_shm_visibility;
  const auto rv = reader.participant_shm_visibility;
  const auto wp = shm_ports(writer);
  const auto rp = shm_ports(reader);
  const bool both_visible = wv == ShmVisibility::Visible && rv == ShmVisibility::Visible;
  const auto split_evidence = [&](uint32_t p) {
      const bool raced = both_visible && writer.participant_shm_ports_held_twice.count(p) > 0 &&
        reader.participant_shm_ports_held_twice.count(p) > 0;
      return rp.count(p) > 0 && !raced;
    };
  if (std::any_of(wp.begin(), wp.end(), split_evidence)) {
    out.push_back("shm-port-collision");
  }
  if (wv == ShmVisibility::Visible && rv == ShmVisibility::NotVisible) {
    out.push_back("shm-reader-port-not-visible");
  } else if (wv == ShmVisibility::NotVisible && rv == ShmVisibility::Visible) {
    out.push_back("shm-writer-port-not-visible");
  }
  return out;
}

/// Evidence that two data-sharing endpoints use different /dev/shm: the writer's history
/// and the reader's notification segment are both created by their endpoints, so one in
/// the tool's /dev/shm and the other not means two IPC namespaces.
std::vector<std::string> datasharing_split_reasons(
  const Endpoint & writer,
  const Endpoint & reader)
{
  std::vector<std::string> out;
  if (writer.participant_guid_prefix == reader.participant_guid_prefix) {
    return out;
  }
  const auto wv = writer.datasharing_segment_visibility;
  const auto rv = reader.datasharing_segment_visibility;
  if (wv == ShmVisibility::Visible && rv == ShmVisibility::NotVisible) {
    out.push_back("datasharing-reader-segment-not-visible");
  } else if (wv == ShmVisibility::NotVisible && rv == ShmVisibility::Visible) {
    out.push_back("datasharing-writer-segment-not-visible");
  }
  return out;
}

/// Replace `from` by `to` in `codes`, or append `to` when `from` is not there.
void replace_code(
  std::vector<std::string> & codes, const std::string & from, const std::string & to)
{
  for (auto & c : codes) {
    if (c == from) {c = to; return;}
  }
  codes.push_back(to);
}

/// decide() once the two endpoints are known to carry the same type name.
Verdict decide_same_type(const Endpoint & writer, const Endpoint & reader)
{
  Verdict v;
  const auto incompatible = qos_incompatibilities(writer, reader);
  if (!incompatible.empty()) {
    // Fast DDS does not match these endpoints at all: no transport carries user data.
    v.transport = Transport::None;
    v.confidence = Confidence::Certain;
    for (const auto & policy : incompatible) {
      v.reasons.push_back("qos-incompatible-" + policy);
    }
    v.warnings.push_back("qos-incompatible");
    return v;
  }
  const bool same_host = writer.host_id == reader.host_id;
  const bool w_shm = has_kind(writer, LocatorKind::SHM);
  const bool r_shm = has_kind(reader, LocatorKind::SHM);

  if (same_host) {
    v.reasons.push_back("same-host-guid");

    const auto wip = ip_addresses(writer);
    const auto rip = ip_addresses(reader);
    if (!wip.empty() && !rip.empty()) {
      bool common = std::any_of(
        wip.begin(), wip.end(), [&](const std::string & a) {
          return rip.count(a) > 0;
        });
      if (!common) {
        v.warnings.push_back("host-id-match-but-ip-differs");
      }
    }

    // Data-sharing delivery (zero-copy) bypasses every transport. Fast DDS
    // announces the *effective* data-sharing configuration (AUTO is resolved
    // against type boundedness / memory policy before discovery), so both
    // sides announcing non-OFF is strong evidence.
    const auto wd = writer.qos.data_sharing;
    const auto rd = reader.qos.data_sharing;
    if (wd == DataSharingKind::Off) {
      v.reasons.push_back("datasharing-disabled-writer");
      if (writer.type_bounded == std::optional<bool>(false)) {
        v.reasons.push_back("type-unbounded");
      }
    } else if (rd == DataSharingKind::Off) {
      v.reasons.push_back("datasharing-disabled-reader");
      if (reader.type_bounded == std::optional<bool>(false)) {
        v.reasons.push_back("type-unbounded");
      }
    } else if (wd == DataSharingKind::Unknown || rd == DataSharingKind::Unknown) {
      v.reasons.push_back("datasharing-qos-unknown");
    } else {
      const bool have_domains = !writer.qos.data_sharing_domains.empty() &&
        !reader.qos.data_sharing_domains.empty();
      if (have_domains &&
        !domains_intersect(writer.qos.data_sharing_domains, reader.qos.data_sharing_domains))
      {
        v.reasons.push_back("datasharing-domain-ids-mismatch");
      } else {
        v.reasons.push_back("datasharing-qos-enabled-both");
        v.reasons.push_back(
          have_domains ? "datasharing-domain-ids-match" : "datasharing-domain-ids-unknown");
        // Fast DDS pairs data-sharing endpoints on QoS alone. In two IPC namespaces the
        // reader cannot open the writer's history and rejects the writer, and the writer
        // sends it nothing through a transport: every sample is lost.
        const bool both_shm = w_shm && r_shm;
        auto split = both_shm ? ipc_split_reasons(writer, reader) : std::vector<std::string>{};
        const auto ds_split = datasharing_split_reasons(writer, reader);
        split.insert(split.end(), ds_split.begin(), ds_split.end());
        if (!split.empty()) {
          v.transport = Transport::None;
          v.confidence = Confidence::Certain;
          if (both_shm) {v.reasons.push_back("both-shm-locators");}
          v.reasons.insert(v.reasons.end(), split.begin(), split.end());
          v.warnings.push_back("shm-ipc-namespace-split");
          return v;
        }
        v.transport = Transport::DataSharing;
        v.confidence = Confidence::Likely;
        v.reasons.push_back("datasharing-unverified-by-traffic");
        return v;
      }
    }

    if (w_shm && r_shm) {
      v.reasons.push_back("both-shm-locators");
      const auto split = ipc_split_reasons(writer, reader);
      if (!split.empty()) {
        // Fast DDS still selects SHM, but the writer pushes into a port of its own
        // /dev/shm that nobody on the reader's side listens to: nothing arrives.
        v.transport = Transport::None;
        v.confidence = Confidence::Certain;
        v.reasons.insert(v.reasons.end(), split.begin(), split.end());
        v.warnings.push_back("shm-ipc-namespace-split");
        return v;
      }
      v.transport = Transport::SHM;
      // The reader's SHM locator names the /dev/shm port the writer will write into,
      // exactly as a network locator names the address it will send to.
      if (const Locator * l = find_locator(reader, LocatorKind::SHM)) {v.locator = *l;}
      return v;
    }
    if (!w_shm) {
      v.reasons.push_back("writer-no-shm-locator");
    }
    if (!r_shm) {
      v.reasons.push_back("reader-no-shm-locator");
    }
  } else {
    v.reasons.push_back("different-host");
    if (w_shm && r_shm) {
      v.reasons.push_back("shm-locators-ignored-across-hosts");
    }
    // DDS Security (#648): told apart by their addresses only, and not by all of them. One
    // host can announce other addresses to another participant, and two can share a docker0.
    // Only of the tool's host are all the addresses known: if one end is there, the other has an
    // address that host does not have. Of another host, those some participant announces (#651).
    if ((host_from_addresses(writer) || host_from_addresses(reader)) &&
      !writer.on_tool_host && !reader.on_tool_host)
    {
      const auto wip = ip_addresses(writer);
      const auto rip = ip_addresses(reader);
      if (std::any_of(
          wip.begin(), wip.end(), [&](const std::string & a) {return rip.count(a) > 0;}))
      {
        v.confidence = Confidence::Likely;
        v.reasons.push_back("host-inferred-from-addresses");
      }
    }
  }

  Locator selected;
  bool selected_multicast = false;
  const bool same_host_locators_hidden =
    same_host && (writer.same_host_locators_filtered || reader.same_host_locators_filtered) &&
    (w_shm != r_shm);
  // Across hosts, the end on the tool's host shows nothing but its SHM locator (#430).
  // The flag is set on every endpoint on Humble, so the hidden end must be on the tool's host:
  // an endpoint on another host that shows only SHM really has no network locator.
  const auto local_hidden = [](const Endpoint & e) {
      return e.on_tool_host && e.same_host_locators_filtered && has_kind(e, LocatorKind::SHM) &&
             !has_kind(e, LocatorKind::UDPv4) && !has_kind(e, LocatorKind::UDPv6) &&
             !has_kind(e, LocatorKind::TCPv4) && !has_kind(e, LocatorKind::TCPv6);
    };
  const Endpoint * remote = nullptr;
  if (!same_host && local_hidden(writer) != local_hidden(reader)) {
    remote = local_hidden(writer) ? &reader : &writer;
  }
  const LocatorKind remote_udp =
    remote == nullptr ? LocatorKind::Invalid :
    has_kind(*remote, LocatorKind::UDPv4) ? LocatorKind::UDPv4 :
    has_kind(*remote, LocatorKind::UDPv6) ? LocatorKind::UDPv6 : LocatorKind::Invalid;
  if (pick_network_locator(writer, reader, selected, selected_multicast)) {
    v.transport = transport_for(selected.kind);
    v.locator = selected;
    v.locator_multicast = selected_multicast;
    v.reasons.push_back(reason_for(selected.kind));
  } else if (same_host_locators_hidden) {
    // Fast DDS < 2.10 shows the tool only the SHM locator of a same-host participant; the
    // side without SHM is UDP-only, and the SHM side has the builtin UDP transport as
    // well, so Fast DDS falls back to UDPv4 between them.
    v.transport = Transport::UDPv4;
    v.confidence = Confidence::Likely;
    v.reasons.push_back("same-host-locators-hidden");
  } else if (remote_udp != LocatorKind::Invalid) {
    // Fast DDS < 2.10 shows the tool only the SHM locator of an endpoint on the tool's host,
    // also when its peer is on another host. The builtin transports are UDPv4 and SHM, so that
    // end has UDPv4 unless it was configured otherwise; Fast DDS takes UDPv4 when the peer has
    // both. A UDPv6-only peer is reached only if UDPv6 was added to the end here.
    v.transport = transport_for(remote_udp);
    v.confidence = Confidence::Likely;
    v.reasons.push_back("local-locators-hidden");
    if (remote_udp == LocatorKind::UDPv6) {v.reasons.push_back("remote-udpv6-only");}
  } else {
    v.transport = Transport::None;
    v.reasons.push_back("no-common-transport");
  }
  return v;
}

}  // namespace

bool intra_process_pair(const Endpoint & writer, const Endpoint & reader)
{
  const auto & w = writer.guid_bytes;
  // Only eProsima lays its prefix out this way, and Fast DDS delivers intra-process between
  // its own participants only. Bytes [0-1] are the vendor id; [2-7] host, pid and the
  // per-process random value that make the first 8 bytes one process.
  if (w[0] != 0x01 || w[1] != 0x0f) {return false;}
  return std::equal(w.begin(), w.begin() + 8, reader.guid_bytes.begin());
}

namespace
{

/// Whether Fast DDS 3.x takes the two for one type by their XTypes TypeInformation.
enum class TypeInformationMatch {Unknown, Same, Different};

/// `EDP::valid_matching` of Fast DDS 3.x: when both endpoints announce TypeInformation it
/// runs `is_same_type` - complete identifiers both present and equal, or minimal ones - and
/// never looks at the type names; otherwise it compares the names alone (#213). A
/// `minimal_bandwidth` peer announces only the minimal identifier. Fast DDS 2.x under
/// rmw_fastrtps announces none (#193), so there this is always Unknown.
TypeInformationMatch type_information_match(const Endpoint & writer, const Endpoint & reader)
{
  auto announced = [](const Endpoint & e) {
      return !e.type_information_hash.empty() || !e.type_information_minimal_hash.empty();
    };
  if (!announced(writer) || !announced(reader)) {return TypeInformationMatch::Unknown;}
  auto equal = [](const std::string & a, const std::string & b) {
      return !a.empty() && a == b;
    };
  if (equal(writer.type_information_hash, reader.type_information_hash) ||
    equal(writer.type_information_minimal_hash, reader.type_information_minimal_hash))
  {
    return TypeInformationMatch::Same;
  }
  return TypeInformationMatch::Different;
}

}  // namespace

Verdict decide(const Endpoint & writer, const Endpoint & reader)
{
  const auto type_match = type_information_match(writer, reader);
  const bool names_differ = writer.dds_type != reader.dds_type;
  // Same type name, different definition (#85). Fast DDS 2.x matches the pair and
  // delivers the samples, which the rmw then drops; Fast DDS 3.x does not match it, which
  // its TypeInformation already says below. The REP-2011 hash says it in the terms the
  // ROS 2 user works in, so it is kept either way.
  const bool ros_hashes_differ = !names_differ &&
    !writer.type_hash.empty() && !reader.type_hash.empty() && writer.type_hash != reader.type_hash;
  if (type_match == TypeInformationMatch::Different ||
    (type_match == TypeInformationMatch::Unknown && names_differ))
  {
    // Fast DDS never matches these two, whatever transport they share: on the type name,
    // or on 3.x on the TypeInformation both announce (#206, #213).
    Verdict v;
    v.transport = Transport::None;
    v.confidence = Confidence::Certain;
    v.reasons.push_back(names_differ ? "type-name-mismatch" : "type-information-mismatch");
    if (ros_hashes_differ) {v.warnings.push_back("type-hash-mismatch");}
    return v;
  }
  Verdict v = decide_same_type(writer, reader);
  if (names_differ) {
    // Fast DDS 3.x matched two type names on one type (#213).
    v.reasons.push_back("type-names-differ-same-type");
  }
  // Two endpoints of one process never reach a transport: Fast DDS hands the sample over
  // inside the process (#201), which is why it publishes no RTPS_SENT and no DATA_COUNT for
  // the pair while HISTORY_LATENCY still proves the delivery. The predicted transport stays
  // what the locators would carry - a pair that leaves the process on a restart keeps the
  // same row - and the reason says why they carry nothing. A pair Fast DDS never matches
  // (incompatible QoS) delivers nothing at all, in or out of the process, so it keeps its
  // own reasons.
  if (intra_process_pair(writer, reader) &&
    std::find(v.warnings.begin(), v.warnings.end(), "qos-incompatible") == v.warnings.end())
  {
    // Intra-process delivery beats data-sharing (ReaderLocator::start clears is_datasharing
    // for a local reader), so "unverified by traffic" would promise a verification that
    // cannot come: the writer fills its segment and never notifies the reader through it.
    replace_code(v.reasons, "datasharing-unverified-by-traffic", "intra-process");
  }
  if (ros_hashes_differ) {
    v.warnings.push_back("type-hash-mismatch");
  }
  return v;
}

// Keep in the order of decide() and decide_same_type(): the document carries this table, and
// Decision.RulesAreThoseOfDecide walks it over their output (#257).
const DecisionRules & decision_rules()
{
  const auto next = [](
    const char * id, const char * label, std::vector<std::string> codes, const char * step) {
      return DecisionOutcome{id, label, std::move(codes), step, std::nullopt, ""};
    };
  const auto end = [](
    const char * id, const char * label, std::vector<std::string> codes, Transport transport) {
      return DecisionOutcome{id, label, std::move(codes), "", transport, ""};
    };
  // what the measurement did to the prediction (#309)
  const auto judged = [](
    const char * id, const char * label, std::vector<std::string> codes, const char * verdict) {
      return DecisionOutcome{id, label, std::move(codes), "", std::nullopt, verdict};
    };
  // Keep the steps in the order of judge_measured(): Decision.MeasuredRulesAreThoseOfJudge walks
  // it over its output (#309). The outcomes of a step need not be, as their codes exclude each
  // other. Called once, for the static table below.
  const auto measured = [&]() {
      const std::vector<std::string> kinds{
        "measured-udpv4-traffic", "measured-udpv6-traffic", "measured-tcpv4-traffic",
        "measured-tcpv6-traffic", "measured-shm-traffic", "measured-unknown-traffic"};
      // The kinds measured are end notes as well as the proof of `traffic`: an IPC split and
      // data-sharing replaced by a transport report them without passing that step.
      std::vector<std::string> end_notes{"rtps-packets-lost", "latency-clock-skew-suspected"};
      end_notes.insert(end_notes.end(), kinds.begin(), kinds.end());
      return MeasuredDecisionRules{
      "matched",
      {
        {"matched", "Does Fast DDS match the endpoints?", {"type", "qos", "delivery"},
          {judged(
              "unmatched", "no, there is nothing to measure",
              {"type-name-mismatch", "type-information-mismatch", "qos-incompatible"},
              "unchanged"),
            next("matched", "no mismatch found", {}, "ipc")},
          {"type-name-mismatch-but-delivered", "type-information-mismatch-but-delivered",
            "qos-incompatible-but-delivered"}},
        {"ipc", "Was a split of IPC namespaces predicted?", {"ipc", "delivery", "traffic"},
          {judged(
              "split", "yes, traffic is expected and only a delivery contradicts it",
              {"shm-ipc-namespace-split"}, "unchanged"),
            next("none", "no", {}, "stats")},
          {"shm-ipc-namespace-split-but-delivered", "shm-ipc-namespace-split-but-non-shm-traffic"}},
        {"stats", "Does the writer's participant publish statistics?", {"stats_writer"},
          {judged("off", "no, nothing was measured", {"stats-not-enabled-on-writer"}, "unchanged"),
            next("on", "yes", {}, "process")},
          {}},
        {"process", "Do the samples stay inside one process?", {"traffic", "delivery"},
          {judged(
              "inside", "yes, and no packet left it", {"intra-process"}, "unchanged"),
            next("outside", "no, or a packet left it", {}, "datasharing")},
          {"no-traffic-observed"}},
        {"datasharing", "Is data-sharing predicted, and what do the counters say of it?",
          {"data_sharing", "delivery", "traffic", "data_count"},
          {judged(
              "no-traffic", "delivered without a packet to the reader",
              {"datasharing-confirmed-no-traffic"}, "confirmed"),
            judged(
              "no-data", "delivered, the writer sent no DATA through a transport",
              {"datasharing-confirmed-no-data-submessages"}, "confirmed"),
            judged(
              "data-sent", "the writer sent DATA through a transport",
              {"datasharing-data-submessages-sent"}, "replaced"),
            judged(
              "mixed-readers", "the writer has readers that are not data-sharing",
              {"datasharing-ambiguous-mixed-readers"}, "unchanged"),
            judged(
              "participant-traffic", "packets to the reader, which DATA_COUNT cannot tell apart",
              {"datasharing-ambiguous-participant-traffic"}, "unchanged"),
            judged(
              "no-delivery", "no delivery and no packet", {"datasharing-no-delivery-observed"},
              "unchanged"),
            next("not-predicted", "not predicted", {}, "traffic")},
          {"datasharing-not-used"}},
        {"traffic", "Did RTPS_SENT count packets to the reader's locators?",
          {"traffic", "delivery", "stats_writer"},
          {next("some", "yes", kinds, "kind"),
            judged("none", "no", {}, "unchanged")},
          {"stats-writer-instance-limit-suspected", "delivered-without-measured-traffic",
            "no-traffic-observed"}},
        {"kind", "Is the predicted transport one of the kinds measured?", {"traffic"},
          {judged("yes", "yes", {}, "confirmed"),
            judged("no", "no", {"measured-transport-mismatch"}, "unchanged")},
          {"delivered-without-measured-traffic", "measured-locator-mismatch"}}},
      std::move(end_notes)};
    };
  static const DecisionRules rules{
    1, "type",
    {
      {"type", "Do the endpoints have the same type?", {"type"},
        {end(
            "different", "no, never matched",
            {"type-name-mismatch", "type-information-mismatch"}, Transport::None),
          next("same", "no mismatch found", {}, "qos")},
        {"type-names-differ-same-type", "type-hash-mismatch"}},
      {"qos", "Does the writer offer the QoS the reader requests?", {"qos"},
        {end("incompatible", "no, never matched", {"qos-incompatible"}, Transport::None),
          next("compatible", "no incompatible policy found", {}, "host")},
        {"qos-incompatible-reliability", "qos-incompatible-durability",
          "qos-incompatible-deadline", "qos-incompatible-liveliness",
          "qos-incompatible-ownership", "qos-incompatible-partition"}},
      {"host", "Same host?", {"host_id"},
        {next("same", "yes", {"same-host-guid"}, "datasharing"),
          next("different", "no, shared memory is not an option", {"different-host"}, "network")},
        {"host-id-match-but-ip-differs", "shm-locators-ignored-across-hosts",
          "host-inferred-from-addresses"}},
      {"datasharing", "Is data-sharing on at both endpoints?", {"data_sharing"},
        {next(
            "off", "no, off at an endpoint",
            {"datasharing-disabled-writer", "datasharing-disabled-reader"}, "shm"),
          next("unknown", "not known", {"datasharing-qos-unknown"}, "shm"),
          next(
            "disjoint", "yes, but without a common domain id",
            {"datasharing-domain-ids-mismatch"}, "shm"),
          next("on", "yes", {"datasharing-qos-enabled-both"}, "datasharing-ipc")},
        {"type-unbounded", "datasharing-domain-ids-match", "datasharing-domain-ids-unknown"}},
      {"datasharing-ipc", "Are the endpoints in different IPC namespaces?", {"ipc"},
        {end(
            "split", "yes, the samples are lost", {"shm-ipc-namespace-split"}, Transport::None),
          end("not-seen", "no split seen", {}, Transport::DataSharing)},
        {"both-shm-locators", "shm-port-collision", "shm-reader-port-not-visible",
          "shm-writer-port-not-visible", "datasharing-reader-segment-not-visible",
          "datasharing-writer-segment-not-visible", "datasharing-unverified-by-traffic"}},
      {"shm", "Do both participants announce a SHM locator?", {"shm_locators"},
        {next("both", "yes", {"both-shm-locators"}, "shm-ipc"),
          next("not-both", "no", {"writer-no-shm-locator", "reader-no-shm-locator"}, "network")},
        {}},
      {"shm-ipc", "Are the participants in different IPC namespaces?", {"ipc"},
        {end(
            "split", "yes, the samples are lost", {"shm-ipc-namespace-split"}, Transport::None),
          end("not-seen", "no split seen", {}, Transport::SHM)},
        {"shm-port-collision", "shm-reader-port-not-visible", "shm-writer-port-not-visible"}},
      {"network", "Which network locator of the reader can the writer speak?",
        {"network_locators"},
        {end("udpv4", "a UDPv4 one", {"common-udpv4-locator"}, Transport::UDPv4),
          end("udpv6", "a UDPv6 one", {"common-udpv6-locator"}, Transport::UDPv6),
          end("tcpv4", "a TCPv4 one", {"common-tcpv4-locator"}, Transport::TCPv4),
          end("tcpv6", "a TCPv6 one", {"common-tcpv6-locator"}, Transport::TCPv6),
          end(
            "hidden", "not shown to the tool, UDPv4 is what remains",
            {"same-host-locators-hidden"}, Transport::UDPv4),
          next(
            "local-hidden", "not shown to the tool for the end on this host",
            {"local-locators-hidden"}, "local-hidden"),
          end("none", "none", {"no-common-transport"}, Transport::None)},
        {}},
      {"local-hidden", "Which UDP locator does the end on the other host announce?",
        {"network_locators"},
        {end("udpv4", "a UDPv4 one", {}, Transport::UDPv4),
          end("udpv6", "UDPv6 ones only", {"remote-udpv6-only"}, Transport::UDPv6)},
        {}}},
    {"intra-process"},
    measured()};
  return rules;
}

namespace
{

/// decision_path() and measured_path(): one walk through either table.
template<typename Table>
DecisionPath walk(const Table & rules, const std::set<std::string> & codes)
{
  DecisionPath out;
  const auto claim = [&](const std::vector<std::string> & of) {
      for (const auto & c : of) {
        if (codes.count(c)) {out.claimed.insert(c);}
      }
    };
  std::set<std::string> asked;
  std::string id = rules.start;
  while (true) {
    const auto step = std::find_if(
      rules.steps.begin(), rules.steps.end(), [&id](const DecisionStep & s) {return s.id == id;});
    if (step == rules.steps.end() || !asked.insert(id).second) {
      out.unknown = id;
      return out;
    }
    const DecisionOutcome * taken = nullptr;
    const DecisionOutcome * silent = nullptr;
    size_t proven = 0;
    for (const auto & o : step->outcomes) {
      const bool shown = std::any_of(
        o.codes.begin(), o.codes.end(),
        [&codes](const std::string & c) {return codes.count(c) > 0;});
      if (o.codes.empty()) {
        silent = &o;
      } else if (shown) {
        taken = &o;
        ++proven;
      }
    }
    if (proven == 0) {taken = silent;}
    if (proven > 1 || taken == nullptr) {
      out.unknown = id;
      return out;
    }
    claim(taken->codes);
    claim(step->notes);
    out.steps.emplace_back(id, taken->id);
    if (taken->end || !taken->verdict.empty()) {
      claim(rules.end_notes);
      out.end = taken->end;
      out.verdict = taken->verdict;
      return out;
    }
    id = taken->next;
  }
}

}  // namespace

DecisionPath decision_path(const DecisionRules & rules, const std::set<std::string> & codes)
{
  return walk(rules, codes);
}

DecisionPath measured_path(const DecisionRules & rules, const std::set<std::string> & codes)
{
  return walk(rules.measured, codes);
}

namespace
{

bool is_buffer_companion_topic(const std::string & dds_topic)
{
  const std::string suffix = kBufferCompanionSuffix;
  return dds_topic.size() > suffix.size() &&
         dds_topic.compare(dds_topic.size() - suffix.size(), suffix.size(), suffix) == 0;
}

/// The entity key of an endpoint GUID (bytes 12..14, big-endian; byte 15 is the kind).
uint32_t entity_key(const Endpoint & e)
{
  return (static_cast<uint32_t>(e.guid_bytes[12]) << 16) |
         (static_cast<uint32_t>(e.guid_bytes[13]) << 8) | e.guid_bytes[14];
}

/// The native-buffer codes of a pair's (or an unpaired topic's) endpoints.
std::vector<std::string> buffer_codes(const std::vector<const Endpoint *> & endpoints)
{
  bool folded = false, companion = false, unmatched = false;
  for (const auto * e : endpoints) {
    folded |= !e->buffer_companion_guids.empty();
    companion |= !e->buffer_parent_guid.empty();
    unmatched |= e->buffer_parent_guid.empty() && is_buffer_companion_topic(e->dds_topic);
  }
  std::vector<std::string> out;
  if (folded) {out.push_back("buffer-companion-folded");}
  if (companion) {out.push_back("buffer-companion");}
  if (unmatched) {out.push_back("buffer-companion-unmatched");}
  return out;
}

void add_buffer_codes(std::vector<std::string> & codes, const std::vector<const Endpoint *> & e)
{
  const auto more = buffer_codes(e);
  codes.insert(codes.end(), more.begin(), more.end());
}

}  // namespace

void link_buffer_companions(std::vector<Endpoint> & endpoints)
{
  for (auto & e : endpoints) {
    e.buffer_parent_guid.clear();
    e.buffer_companion_guids.clear();
  }
  const size_t suffix_size = std::string(kBufferCompanionSuffix).size();
  for (auto & c : endpoints) {
    if (!is_buffer_companion_topic(c.dds_topic)) {continue;}
    const std::string parent_topic = c.dds_topic.substr(0, c.dds_topic.size() - suffix_size);
    std::vector<Endpoint *> candidates;
    for (auto & p : endpoints) {
      if (&p != &c && p.is_writer == c.is_writer &&
        p.participant_guid_prefix == c.participant_guid_prefix && p.dds_type == c.dds_type &&
        p.dds_topic == parent_topic)
      {
        candidates.push_back(&p);
      }
    }
    Endpoint * parent = candidates.size() == 1 ? candidates.front() : nullptr;
    if (candidates.size() > 1) {
      // rmw_fastrtps creates the companion right after its parent under one mutex, and the
      // participant numbers writers and readers from one counter
      for (auto * p : candidates) {
        if (entity_key(*p) + 1 == entity_key(c) && p->guid_bytes[15] == c.guid_bytes[15]) {
          parent = p;
          break;
        }
      }
    }
    if (parent != nullptr) {
      c.buffer_parent_guid = parent->guid;
      parent->buffer_companion_guids.push_back(c.guid);
    }
  }
}

void repredict(std::vector<TopicSummary> & topics)
{
  for (auto & t : topics) {
    for (auto & p : t.pairs) {
      p.verdict = decide(*p.writer, *p.reader);
      add_buffer_codes(p.verdict.reasons, {p.writer, p.reader});
    }
  }
}

std::vector<TopicSummary> summarize(const std::vector<Endpoint> & endpoints)
{
  std::map<std::string, TopicSummary> by_topic;
  for (const auto & e : endpoints) {
    auto & t = by_topic[e.dds_topic];
    if (t.dds_topic.empty()) {
      t.dds_topic = e.dds_topic;
      t.is_ros_topic = !e.ros_topic.empty();
      t.display_topic = t.is_ros_topic ? e.ros_topic : e.dds_topic;
      t.display_type = !e.ros_type.empty() ? e.ros_type : e.dds_type;
      t.dds_type = e.dds_type;
    }
    (e.is_writer ? t.writers : t.readers).push_back(&e);
  }

  std::vector<TopicSummary> out;
  out.reserve(by_topic.size());
  for (auto & kv : by_topic) {
    auto & t = kv.second;
    for (const auto * w : t.writers) {
      for (const auto * r : t.readers) {
        // a type mismatch is a pair of its own (NONE, type-name-mismatch): the two
        // endpoints are there, and what is wrong is between them (#85)
        Pair p;
        p.writer = w;
        p.reader = r;
        t.pairs.push_back(p);
      }
    }
    if (t.writers.empty()) {
      t.unmatched_reasons.push_back("no-matching-writer");
    }
    if (t.readers.empty()) {
      t.unmatched_reasons.push_back("no-matching-reader");
    }
    if (t.pairs.empty()) {
      std::vector<const Endpoint *> all = t.writers;
      all.insert(all.end(), t.readers.begin(), t.readers.end());
      add_buffer_codes(t.unmatched_reasons, all);
    }
    out.push_back(std::move(t));
  }
  std::sort(
    out.begin(), out.end(), [](const TopicSummary & a, const TopicSummary & b) {
      return a.display_topic < b.display_topic;
    });
  repredict(out);
  classify_topics(out);
  return out;
}

void classify_topics(std::vector<TopicSummary> & topics)
{
  std::map<std::string, std::vector<size_t>> candidates;
  std::map<std::string, bool> every_member_type_ok;
  std::map<std::string, std::set<std::string>> named_types;

  for (size_t i = 0; i < topics.size(); ++i) {
    auto & t = topics[i];
    const RosName ros = demangle_topic(t.dds_topic);
    t.group.clear();
    t.direction = GroupDirection::None;
    switch (ros.kind) {
      case RosEntityKind::Topic:
        t.kind = TopicKind::Topic;
        break;
      case RosEntityKind::ServiceRequest:
        t.kind = TopicKind::Service;
        t.group = ros.name;
        t.direction = GroupDirection::ToServer;
        break;
      case RosEntityKind::ServiceReply:
        t.kind = TopicKind::Service;
        t.group = ros.name;
        t.direction = GroupDirection::ToClient;
        break;
      default:
        t.kind = TopicKind::Other;
        break;
    }
    const ActionMember m = parse_action_member(t.dds_topic, t.dds_type);
    if (!m.matched) {
      continue;
    }
    candidates[m.action].push_back(i);
    auto it = every_member_type_ok.emplace(m.action, true).first;
    it->second = it->second && m.type_ok;
    if (!m.action_type.empty()) {
      named_types[m.action].insert(m.action_type);
    }
  }

  for (const auto & kv : candidates) {
    // Every member has to carry its own type, and the members that can name the action have
    // to name one and the same: cancel_goal and status are action_msgs boilerplate anyone
    // can publish, so they can never establish that an action is there.
    if (!every_member_type_ok[kv.first] || named_types[kv.first].size() != 1) {
      continue;
    }
    for (const size_t i : kv.second) {
      auto & t = topics[i];
      t.kind = TopicKind::Action;
      t.group = kv.first;
      t.direction = demangle_topic(t.dds_topic).kind == RosEntityKind::ServiceRequest ?
        GroupDirection::ToServer : GroupDirection::ToClient;
    }
  }
}

std::string member_label(const TopicSummary & topic)
{
  if (topic.kind == TopicKind::Action) {
    const ActionMember m = parse_action_member(topic.dds_topic, topic.dds_type);
    if (m.matched) {
      return m.suffix;
    }
  }
  if (topic.kind != TopicKind::Service && topic.kind != TopicKind::Action) {
    return "";
  }
  return topic.direction == GroupDirection::ToServer ? "request" : "reply";
}

namespace
{
/// The service type behind a member's: "example_interfaces/srv/AddTwoInts_Request" ->
/// "example_interfaces/srv/AddTwoInts". The DDS topic says Reply, the DDS type says Response.
std::string service_type_stem(const std::string & display_type)
{
  for (const char * tail : {"_Request_", "_Response_", "_Request", "_Response"}) {
    const std::string t = tail;
    if (display_type.size() > t.size() &&
      display_type.compare(display_type.size() - t.size(), t.size(), t) == 0)
    {
      return display_type.substr(0, display_type.size() - t.size());
    }
  }
  return display_type;
}

void add_distinct(std::vector<std::string> & out, const std::string & value)
{
  if (!value.empty() && std::find(out.begin(), out.end(), value) == out.end()) {
    out.push_back(value);
  }
}

void add_member(std::vector<const TopicSummary *> & out, const TopicSummary * t)
{
  if (std::find(out.begin(), out.end(), t) == out.end()) {
    out.push_back(t);
  }
}

/// The type of a group, from its members. An action's own type comes from send_goal,
/// get_result and feedback alone: cancel_goal is action_msgs/srv/CancelGoal and status is
/// action_msgs/msg/GoalStatusArray on every action there has ever been, so letting them into
/// the cell would print boilerplate next to the name of the thing you asked about (#84).
std::string group_type(const DisplayRow & row)
{
  std::vector<std::string> parts;
  for (const auto * t : row.members) {
    if (row.kind == TopicKind::Action) {
      const ActionMember m = parse_action_member(t->dds_topic, t->dds_type);
      add_distinct(parts, m.action_type);
    } else {
      add_distinct(parts, service_type_stem(t->display_type));
    }
  }
  std::string out;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i) {out += "|";}
    out += parts[i];
  }
  return out;
}

/// The order display_rows() sorts in: by group name, then by the two participants.
auto sort_key(const DisplayRow & row)
{
  return std::tie(row.name, row.requester, row.replier);
}
}  // namespace

std::vector<DisplayRow> display_rows(const std::vector<TopicSummary> & topics)
{
  std::vector<DisplayRow> out;
  std::map<std::tuple<std::string, std::string, std::string>, size_t> index;

  using EP = const Endpoint *;
  const auto row_for = [&](const TopicSummary & t, EP client, EP server) -> DisplayRow & {
      const std::string requester = client ? client->participant_guid_prefix : std::string();
      const std::string replier = server ? server->participant_guid_prefix : std::string();
      auto key = std::make_tuple(t.group, requester, replier);
      auto it = index.find(key);
      if (it == index.end()) {
        DisplayRow row;
        row.kind = t.kind;
        row.name = t.group;
        row.requester = requester;
        row.replier = replier;
        row.client = client;
        row.server = server;
        it = index.emplace(key, out.size()).first;
        out.push_back(std::move(row));
      }
      return out[it->second];
    };

  for (const auto & t : topics) {
    if (t.kind != TopicKind::Service && t.kind != TopicKind::Action) {
      DisplayRow row;
      row.kind = t.kind;
      row.name = t.display_topic;
      row.type = t.display_type;
      row.topic = &t;
      row.members.push_back(&t);
      out.push_back(std::move(row));
      continue;
    }
    const bool to_server = t.direction == GroupDirection::ToServer;
    for (const auto & p : t.pairs) {
      const Endpoint * client = to_server ? p.writer : p.reader;
      const Endpoint * server = to_server ? p.reader : p.writer;
      auto & row = row_for(t, client, server);
      (to_server ? row.to_server : row.to_client).push_back({&t, &p});
      add_member(row.members, &t);
    }
    if (!t.pairs.empty()) {
      continue;
    }
    // pairs are writers x readers, so a topic without pairs is one whose endpoints are all
    // on one side: a service offered and never called, or called and never offered
    for (const auto * side : {&t.writers, &t.readers}) {
      for (const auto * e : *side) {
        const bool is_client = to_server ? e->is_writer : !e->is_writer;
        auto & row = row_for(t, is_client ? e : nullptr, is_client ? nullptr : e);
        add_member(row.members, &t);
        add_member(row.unpaired_members, &t);
        row.unpaired_endpoints.push_back(e);
      }
    }
  }

  for (auto & row : out) {
    if (row.topic == nullptr) {
      row.type = group_type(row);
    }
  }
  std::stable_sort(
    out.begin(), out.end(),
    [](const DisplayRow & a, const DisplayRow & b) {return sort_key(a) < sort_key(b);});
  return out;
}

bool infrastructure_service(const DisplayRow & row)
{
  // rclcpp's parameter services and, from Jazzy on, the type description service of a node
  static const std::map<std::string, std::string> kTypes = {
    {"describe_parameters", "rcl_interfaces/srv/DescribeParameters"},
    {"get_parameter_types", "rcl_interfaces/srv/GetParameterTypes"},
    {"get_parameters", "rcl_interfaces/srv/GetParameters"},
    {"list_parameters", "rcl_interfaces/srv/ListParameters"},
    {"set_parameters", "rcl_interfaces/srv/SetParameters"},
    {"set_parameters_atomically", "rcl_interfaces/srv/SetParametersAtomically"},
    {"get_type_description", "type_description_interfaces/srv/GetTypeDescription"}};
  if (row.topic != nullptr || row.kind != TopicKind::Service) {
    return false;
  }
  const size_t slash = row.name.rfind('/');
  if (slash == std::string::npos) {
    return false;
  }
  const auto it = kTypes.find(row.name.substr(slash + 1));
  return it != kTypes.end() && row.type == it->second;
}

std::vector<DisplayRow> fold_infrastructure_services(std::vector<DisplayRow> rows)
{
  std::set<std::string> called;   // the services that have a client on some row
  for (const auto & r : rows) {
    if (r.topic == nullptr && r.kind == TopicKind::Service && r.client != nullptr) {
      called.insert(r.name);
    }
  }
  // node (the name before the last segment), server participant -> the rows to fold
  std::map<std::pair<std::string, std::string>, std::vector<size_t>> groups;
  for (size_t i = 0; i < rows.size(); ++i) {
    const auto & r = rows[i];
    if (!infrastructure_service(r) || r.server == nullptr || r.client != nullptr ||
      !r.to_server.empty() || !r.to_client.empty() || called.count(r.name))
    {
      continue;
    }
    groups[{r.name.substr(0, r.name.rfind('/')), r.replier}].push_back(i);
  }
  std::vector<bool> drop(rows.size(), false);
  std::vector<DisplayRow> folded;
  for (const auto & [key, members] : groups) {
    if (members.size() < 2) {
      continue;
    }
    DisplayRow row;
    row.kind = TopicKind::Service;
    row.name = key.first + "/*";
    row.replier = key.second;
    row.server = rows[members.front()].server;
    row.folded = members.size();
    for (const size_t i : members) {
      const auto & m = rows[i];
      row.members.insert(row.members.end(), m.members.begin(), m.members.end());
      row.unpaired_members.insert(
        row.unpaired_members.end(), m.unpaired_members.begin(), m.unpaired_members.end());
      row.unpaired_endpoints.insert(
        row.unpaired_endpoints.end(), m.unpaired_endpoints.begin(), m.unpaired_endpoints.end());
      drop[i] = true;
    }
    folded.push_back(std::move(row));
  }
  if (folded.empty()) {
    return rows;
  }
  std::vector<DisplayRow> out;
  out.reserve(rows.size() - std::count(drop.begin(), drop.end(), true) + folded.size());
  for (size_t i = 0; i < rows.size(); ++i) {
    if (!drop[i]) {
      out.push_back(std::move(rows[i]));
    }
  }
  for (auto & row : folded) {
    out.push_back(std::move(row));
  }
  // "*" sorts before every character of a ROS name: a folded row comes first of its node
  std::stable_sort(
    out.begin(), out.end(),
    [](const DisplayRow & a, const DisplayRow & b) {return sort_key(a) < sort_key(b);});
  return out;
}

void filter_by_node(
  std::vector<TopicSummary> & topics,
  const std::function<bool(const Endpoint &)> & node_matches)
{
  std::vector<TopicSummary> out;
  out.reserve(topics.size());
  for (auto & t : topics) {
    std::set<const Endpoint *> matching;     // endpoints of matching nodes
    for (const auto * e : t.writers) {
      if (node_matches(*e)) {matching.insert(e);}
    }
    for (const auto * e : t.readers) {
      if (node_matches(*e)) {matching.insert(e);}
    }
    std::set<const Endpoint *> keep = matching;   // + partners of the kept pairs
    std::vector<Pair> pairs;
    for (const auto & p : t.pairs) {
      if (matching.count(p.writer) || matching.count(p.reader)) {
        keep.insert(p.writer);
        keep.insert(p.reader);
        pairs.push_back(p);
      }
    }
    if (keep.empty()) {
      continue;
    }
    auto prune = [&keep](std::vector<const Endpoint *> & v) {
        v.erase(
          std::remove_if(v.begin(), v.end(), [&keep](const Endpoint * e) {return !keep.count(e);}),
          v.end());
      };
    prune(t.writers);
    prune(t.readers);
    t.pairs = std::move(pairs);
    t.unmatched_reasons.clear();
    if (t.writers.empty()) {
      t.unmatched_reasons.push_back("no-matching-writer");
    }
    if (t.readers.empty()) {
      t.unmatched_reasons.push_back("no-matching-reader");
    }
    if (t.pairs.empty()) {
      std::vector<const Endpoint *> all = t.writers;
      all.insert(all.end(), t.readers.begin(), t.readers.end());
      add_buffer_codes(t.unmatched_reasons, all);
    }
    out.push_back(std::move(t));
  }
  topics = std::move(out);
}

bool in_default_view(const TopicSummary & topic)
{
  if (!topic.is_ros_topic || topic.dds_topic.rfind("rt/", 0) != 0) {return false;}
  if (topic.writers.empty() && topic.readers.empty()) {return true;}
  const auto folded = [](const Endpoint * e) {return !e->buffer_parent_guid.empty();};
  return !(std::all_of(topic.writers.begin(), topic.writers.end(), folded) &&
         std::all_of(topic.readers.begin(), topic.readers.end(), folded));
}

namespace
{

bool same_locator(const Locator & a, const Locator & b)
{
  return a.kind == b.kind && a.port == b.port &&
         (a.kind == LocatorKind::SHM || a.address == b.address);
}

bool is_loopback(const std::string & address)
{
  return address == "127.0.0.1" || address == "::1";
}

/// same_locator() plus the localhost transformation: Fast DDS rewrites the locators of a
/// participant on the tool's host to 127.0.0.1 / ::1 in the discovery data the tool
/// receives, while a writer on another host reports its traffic to that participant's
/// real address. A loopback locator therefore also matches any address of this host.
bool same_locator_local(const Locator & a, const Locator & b, const std::set<std::string> & local)
{
  if (same_locator(a, b)) {return true;}
  if (a.kind != b.kind || a.port != b.port) {return false;}
  return (is_loopback(a.address) && local.count(b.address)) ||
         (is_loopback(b.address) && local.count(a.address));
}

bool reader_has_locator(
  const Endpoint & reader, const Locator & l, const std::set<std::string> & local)
{
  for (const auto * list : {&reader.unicast, &reader.multicast}) {
    for (const auto & rl : *list) {
      if (same_locator_local(rl, l, local)) {return true;}
    }
  }
  return false;
}

bool reader_has_unicast_locator(
  const Endpoint & reader, const Locator & l, const std::set<std::string> & local)
{
  return std::any_of(
    reader.unicast.begin(), reader.unicast.end(),
    [&](const Locator & rl) {return same_locator_local(rl, l, local);});
}

Transport transport_for_kind(LocatorKind kind)
{
  switch (kind) {
    case LocatorKind::UDPv4: return Transport::UDPv4;
    case LocatorKind::UDPv6: return Transport::UDPv6;
    case LocatorKind::TCPv4: return Transport::TCPv4;
    case LocatorKind::TCPv6: return Transport::TCPv6;
    case LocatorKind::SHM: return Transport::SHM;
    default: return Transport::None;
  }
}

std::string measured_reason(Transport t)
{
  switch (t) {
    case Transport::UDPv4: return "measured-udpv4-traffic";
    case Transport::UDPv6: return "measured-udpv6-traffic";
    case Transport::TCPv4: return "measured-tcpv4-traffic";
    case Transport::TCPv6: return "measured-tcpv6-traffic";
    case Transport::SHM: return "measured-shm-traffic";
    default: return "measured-unknown-traffic";
  }
}

constexpr size_t kStatsWriterInstanceLimit = 10;   // Fast DDS < 3.5 default max_instances

/// The GUID of an endpoint followed by those of its native-buffer companions.
std::vector<std::string> entity_guids(const Endpoint & e)
{
  std::vector<std::string> out{e.guid};
  out.insert(out.end(), e.buffer_companion_guids.begin(), e.buffer_companion_guids.end());
  return out;
}

bool is_datasharing_split(const Verdict & v)
{
  const auto has = [](const std::vector<std::string> & codes, const char * code) {
      return std::find(codes.begin(), codes.end(), code) != codes.end();
    };
  return has(v.warnings, "shm-ipc-namespace-split") &&
         has(v.reasons, "datasharing-qos-enabled-both");
}

}  // namespace

void judge_measured(Verdict & v, const MeasuredFacts & f)
{
  // Notes about the measurement, whatever else the verdict gets: first the packets RTPS_LOST
  // counted, then a reader's clock behind the writer's (hosts without synchronized clocks).
  if (f.packets_lost) {v.warnings.push_back("rtps-packets-lost");}
  if (f.clock_skew) {v.warnings.push_back("latency-clock-skew-suspected");}
  // Endpoints Fast DDS never matches: their participants do exchange packets, but
  // none of them belongs to this pair. A delivery proof means the rules above are
  // wrong for this Fast DDS version: report it rather than hide it. A type that does not
  // match is a reason rather than a warning (#85, #213), the incompatible QoS a warning.
  const bool qos_unmatched =
    std::find(v.warnings.begin(), v.warnings.end(), "qos-incompatible") != v.warnings.end();
  auto has_reason = [&v](const char * code) {
      return std::find(v.reasons.begin(), v.reasons.end(), code) != v.reasons.end();
    };
  const bool name_unmatched = has_reason("type-name-mismatch");
  const bool type_information_unmatched = has_reason("type-information-mismatch");
  if (qos_unmatched || name_unmatched || type_information_unmatched) {
    if (f.delivered) {
      v.warnings.push_back(
        qos_unmatched ? "qos-incompatible-but-delivered" :
        name_unmatched ? "type-name-mismatch-but-delivered" :
        "type-information-mismatch-but-delivered");
    }
    return;
  }
  if (std::find(v.warnings.begin(), v.warnings.end(), "shm-ipc-namespace-split") !=
    v.warnings.end())
  {
    // The writer does send over SHM (into its own /dev/shm), so traffic is expected and
    // confirms nothing; only a delivery proof contradicts the split.
    for (auto tr : f.transports) {
      v.reasons.push_back(measured_reason(tr));
    }
    if (f.delivered) {
      v.warnings.push_back("shm-ipc-namespace-split-but-delivered");
    }
    // Fast DDS keeps same-host traffic between two SHM participants on SHM, so non-SHM
    // packets in the window contradict the split too. Not without SHM on one side: the
    // other endpoints of the two participants then legitimately talk over UDP.
    const auto & rs = v.reasons;
    const bool both_shm = std::find(rs.begin(), rs.end(), "both-shm-locators") != rs.end();
    if (both_shm && f.non_shm_packets_in_window) {
      v.warnings.push_back("shm-ipc-namespace-split-but-non-shm-traffic");
    }
    return;
  }
  if (!f.available) {
    v.warnings.push_back("stats-not-enabled-on-writer");
    return;
  }
  if (std::find(v.reasons.begin(), v.reasons.end(), "intra-process") != v.reasons.end()) {
    // The samples never leave the process (#201): there is no packet to measure, and an
    // unmeasured pair here is the normal state rather than a lost measurement. Measurement
    // wins - packets from the writer's participant to this reader's locators mean the
    // prediction was wrong (a custom <prefix>, a build with intra-process delivery off,
    // or a multicast group shared with readers elsewhere), and the pair is then reported
    // from what the counters show.
    if (f.packets_zero) {
      if (!f.delivered) {v.warnings.push_back("no-traffic-observed");}
      return;
    }
    v.reasons.erase(
      std::remove(v.reasons.begin(), v.reasons.end(), "intra-process"), v.reasons.end());
  }
  if (v.transport == Transport::DataSharing) {
    // Zero-copy delivery leaves no RTPS trace. Delivery confirmed by
    // HISTORY_LATENCY plus silence on every locator of the reader => certain.
    if (f.delivered && f.transports.empty()) {
      v.confidence = Confidence::Certain;
      replace_code(
        v.reasons, "datasharing-unverified-by-traffic", "datasharing-confirmed-no-traffic");
    } else if (f.delivered && f.data_count_available) {
      // Reliable data-sharing endpoints still exchange heartbeats, so traffic on the
      // link proves nothing; the writer's DATA_COUNT (DATA submessages sent through a
      // transport) does, as long as every reader of the writer uses data-sharing.
      if (!f.all_readers_datasharing) {
        replace_code(
          v.reasons, "datasharing-unverified-by-traffic",
          "datasharing-ambiguous-mixed-readers");
      } else if (f.data_submessages_zero) {
        v.confidence = Confidence::Certain;
        replace_code(
          v.reasons, "datasharing-unverified-by-traffic",
          "datasharing-confirmed-no-data-submessages");
      } else {
        // DATA left through a transport although only data-sharing readers exist:
        // Fast DDS did not use zero-copy. Report what was measured: `transports` is not empty
        // here, because a delivery without a packet to the reader is confirmed above (#309).
        v.transport = f.transports.front();
        v.confidence = Confidence::Certain;
        replace_code(
          v.reasons, "datasharing-unverified-by-traffic",
          "datasharing-data-submessages-sent");
        for (auto tr : f.transports) {
          v.reasons.push_back(measured_reason(tr));
        }
        v.warnings.push_back("datasharing-not-used");
      }
    } else if (!f.transports.empty()) {
      replace_code(
        v.reasons, "datasharing-unverified-by-traffic",
        "datasharing-ambiguous-participant-traffic");
    } else {
      replace_code(
        v.reasons, "datasharing-unverified-by-traffic", "datasharing-no-delivery-observed");
    }
    return;
  }
  if (f.transports.empty()) {
    // Samples proven delivered (HISTORY_LATENCY) but no RTPS_SENT entry for any of the
    // reader's locators: the statistics did not attribute the packets, which is not
    // the same as an idle link.
    v.warnings.push_back(
      f.instance_limit_suspected ? "stats-writer-instance-limit-suspected" :
      f.delivered ? "delivered-without-measured-traffic" : "no-traffic-observed");
    return;
  }
  bool matches =
    std::find(f.transports.begin(), f.transports.end(), v.transport) != f.transports.end();
  for (auto tr : f.transports) {
    v.reasons.push_back(measured_reason(tr));
  }
  if (matches) {
    v.confidence = Confidence::Certain;
  } else {
    v.warnings.push_back("measured-transport-mismatch");
  }
  // Locators known from before the observation, delivery proven during it, but no
  // measured packet: the same situation as above with older RTPS_SENT samples in
  // hand, so the same code (#149; counted in stats.pairs_delivered_unmeasured).
  if (f.packets_zero && f.delivered) {
    v.warnings.push_back("delivered-without-measured-traffic");
  }
  // The locator the prediction selected is one of several the reader announced;
  // Fast DDS may legitimately use another one. Only its complete absence from the
  // measured traffic says something (a multi-homed reader reached over a different
  // interface), so compare against the whole set rather than a single locator.
  // Only worth asking once the kind agrees: a kind that does not is already
  // measured-transport-mismatch, and saying it twice adds nothing.
  if (matches && v.locator.kind != LocatorKind::Invalid && !f.selected_locator_seen) {
    v.warnings.push_back("measured-locator-mismatch");
  }
}

void apply_stats(std::vector<TopicSummary> & topics, const StatsData & stats)
{
  if (!stats.enabled) {
    return;
  }
  // Distinct destination locators reported per source participant. Before Fast DDS 3.5 the
  // statistics DataWriter keeps the default resource limit of 10 instances, so a
  // participant talking to more than 10 locators silently stops reporting new
  // ones - exactly 10 reported locators plus a missing one is the signature.
  // StatsData::writer_instance_limit is false when the tool is built with 3.5 or later.
  std::map<std::string, size_t> locators_per_source;
  for (const auto & s : stats.traffic) {
    locators_per_source[s.src_participant_prefix]++;
  }
  for (auto & t : topics) {
    t.latency = 0.0;
    t.latency_available = false;
    t.reliability_available = false;
    t.lost_available = false;
    t.lost_packets = 0;
    t.resent = 0;
    // RTPS_LOST entries already in t.lost_packets: several pairs of the topic between the
    // same two participants share one entry
    std::set<const TrafficSample *> topic_lost;
    // The writers with a reader that is not data-sharing, read from the verdicts as they were
    // predicted, before the loop below changes any of them: what a pair is told about the
    // other readers of its writer must not depend on the order of the pairs (#356).
    std::set<const Endpoint *> mixed_writers;
    for (const auto & q : t.pairs) {
      // a data-sharing reader in another IPC namespace gets no DATA either
      if (q.verdict.transport != Transport::DataSharing && !is_datasharing_split(q.verdict)) {
        mixed_writers.insert(q.writer);
      }
    }
    for (auto & p : t.pairs) {
      Measurement & m = p.measured;
      const std::string & src = p.writer->participant_guid_prefix;
      m.available = stats.participants_with_stats.count(src) > 0;
      // a writer (reader) and its native-buffer companions count as one entity: the samples
      // go through the companions, the heartbeats of the parent still through the parent
      const std::vector<std::string> writer_guids = entity_guids(*p.writer);
      const std::vector<std::string> reader_guids = entity_guids(*p.reader);
      {
        bool found = false;
        size_t delivered = 0;
        LatencyStat latency;
        for (const auto & wg : writer_guids) {
          for (const auto & rg : reader_guids) {
            if (auto d = stats.delivered.find({wg, rg}); d != stats.delivered.end()) {
              found = true;
              delivered += d->second;
            }
            if (auto l = stats.latency.find({wg, rg});
              l != stats.latency.end() && l->second.samples > 0)
            {
              // the parent pair comes first: `last` is the companions' when they have one
              latency.sum += l->second.sum;
              latency.samples += l->second.samples;
              latency.min = std::min(latency.min, l->second.min);
              latency.max = std::max(latency.max, l->second.max);
              latency.last = l->second.last;
            }
          }
        }
        if (found) {
          m.delivered_samples = delivered;
          m.delivered = delivered > 0;
        }
        if (latency.samples > 0) {
          m.latency_available = true;
          m.latency = latency;
        }
      }
      {
        // Delivered rate (#143): the HISTORY_LATENCY samples of the pair (parent and
        // companions together) inside the rate window, (n - 1) over their timestamp span.
        DeliveryWindow w;
        for (const auto & wg : writer_guids) {
          for (const auto & rg : reader_guids) {
            auto d = stats.delivery_window.find({wg, rg});
            if (d == stats.delivery_window.end() || d->second.samples == 0) {continue;}
            if (w.samples == 0) {
              w = d->second;
            } else {
              w.samples += d->second.samples;
              w.first_s = std::min(w.first_s, d->second.first_s);
              w.last_s = std::max(w.last_s, d->second.last_s);
            }
          }
        }
        m.rate_window_s = stats.rate_window_s;
        if (w.samples >= 2 && w.last_s > w.first_s) {
          m.rate_available = true;
          m.delivered_per_s =
            static_cast<double>(w.samples - 1) / (w.last_s - w.first_s);
          // the gap belongs to the statistics writer of the reader's participant, so it
          // marks every pair read there, not the one that lost
          m.rate_lower_bound =
            stats.latency_gaps.count(p.reader->participant_guid_prefix) > 0;
        }
      }
      {
        // Reliability: RTPS_LOST reported by the reader's participant for packets from the
        // writer's participant to the reader's locators, plus the per-entity counters of
        // writer and reader (window deltas).
        Reliability & rel = m.reliability;
        auto delta = [](
          const std::map<std::string, DataCountSample> & map,
          const std::vector<std::string> & guids, uint64_t & out) {
            bool found = false;
            uint64_t sum = 0;
            for (const auto & g : guids) {
              auto it = map.find(g);
              if (it == map.end()) {continue;}
              found = true;
              sum += it->second.last - std::min(it->second.last, it->second.first);
            }
            out = sum;
            return found;
          };
        rel.available |= delta(stats.resent_datas, writer_guids, rel.resent);
        rel.available |= delta(stats.heartbeats, writer_guids, rel.heartbeats);
        rel.available |= delta(stats.gaps, writer_guids, rel.gaps);
        rel.available |= delta(stats.acknacks, reader_guids, rel.acknacks);
        rel.available |= delta(stats.nackfrags, reader_guids, rel.nackfrags);
        // RTPS_LOST is published by the receiving participant only when it sees a
        // sequence-number gap, so its RTPS_LOST writer without a sample means nothing lost.
        // The sequence is per sender participant and destination locator: the loss belongs
        // to the participant pair, not to this writer. Multicast destinations are left out:
        // Fast DDS numbers a multicast send once per socket it goes out on, so a sender
        // with N interfaces reads as N losses per message at a receiver elsewhere, measured
        // in #130 and reported upstream as eProsima/Fast-DDS#6710 (#198).
        const std::string & dst = p.reader->participant_guid_prefix;
        rel.lost_available = stats.statistics_writers.count({dst, kStatsRtpsLostTopic}) > 0;
        for (const auto & s : stats.lost) {
          if (s.reporter_participant_prefix != dst || s.src_participant_prefix != src ||
            !reader_has_unicast_locator(*p.reader, s.dst, stats.local_addresses))
          {
            continue;
          }
          rel.lost_available = true;
          const uint64_t packets = s.packets - std::min(s.packets, s.packets_first);
          rel.lost_packets += packets;
          if (topic_lost.insert(&s).second) {t.lost_packets += packets;}
        }
        rel.available |= rel.lost_available;
        if (rel.available) {
          t.reliability_available = true;
          t.lost_available |= rel.lost_available;
          t.resent += rel.resent;
        }
      }
      if (m.latency_available) {
        if (!t.latency_available || m.latency.mean() > t.latency) {t.latency = m.latency.mean();}
        t.latency_available = true;
      }
      // DATA_COUNT is published only when the writer actually sends a DATA submessage,
      // so "the participant has a DATA_COUNT writer but no sample arrived" means zero.
      for (const auto & g : writer_guids) {
        if (auto dc = stats.data_count.find(g); dc != stats.data_count.end()) {
          m.data_count_available = true;
          m.data_submessages += dc->second.last - std::min(dc->second.last, dc->second.first);
        }
      }
      if (!m.data_count_available &&
        stats.statistics_writers.count({src, kStatsDataCountTopic}))
      {
        m.data_count_available = true;
      }
      for (const auto & s : stats.traffic) {
        if (s.src_participant_prefix != src ||
          !reader_has_locator(*p.reader, s.dst, stats.local_addresses))
        {
          continue;
        }
        if (s.packets == 0) {
          continue;
        }
        Transport tr = transport_for_kind(s.dst.kind);
        if (std::find(m.transports.begin(), m.transports.end(), tr) == m.transports.end()) {
          m.transports.push_back(tr);
        }
        // counters are cumulative since the writer's participant started; the
        // difference to the first sample is what happened during the observation
        const uint64_t packets = s.packets - std::min(s.packets, s.packets_first);
        const double bytes = std::max(0.0, s.bytes - s.bytes_first);
        m.locators.push_back(MeasuredLocator{s.dst, packets, bytes});
        m.packets += packets;
        m.bytes += bytes;
        m.packets_total += s.packets;
        m.bytes_total += s.bytes;
      }

      // What the verdict reads of all this (#309): judge_measured() sees nothing else.
      MeasuredFacts f;
      f.available = m.available;
      f.delivered = m.delivered;
      f.data_count_available = m.data_count_available;
      f.data_submessages_zero = m.data_submessages == 0;
      f.transports = m.transports;
      f.packets_zero = m.packets == 0;
      f.non_shm_packets_in_window = std::any_of(
        m.locators.begin(), m.locators.end(), [](const MeasuredLocator & l) {
          return l.locator.kind != LocatorKind::SHM && l.packets > 0;
        });
      const auto reported = locators_per_source.find(src);
      f.instance_limit_suspected = stats.writer_instance_limit &&
        reported != locators_per_source.end() && reported->second >= kStatsWriterInstanceLimit;
      f.selected_locator_seen = std::any_of(
        m.locators.begin(), m.locators.end(), [&](const MeasuredLocator & ml) {
          return same_locator_local(ml.locator, p.verdict.locator, stats.local_addresses);
        });
      if (p.verdict.transport == Transport::DataSharing) {
        f.all_readers_datasharing = mixed_writers.count(p.writer) == 0;
      }
      f.packets_lost = m.reliability.available && m.reliability.lost_packets > 0;
      f.clock_skew = m.latency_available && m.latency.mean() < 0.0;
      judge_measured(p.verdict, f);
    }
  }
}

std::vector<Locator> parse_discovery_server_env(const std::string & value)
{
  std::vector<Locator> out;
  // the port of a discovery server: below 420 Fast DDS 3.x reads a domain id
  const auto to_port = [](const std::string & text, uint32_t & port) {
      if (text.empty()) {return true;}
      unsigned long n = 0;   // NOLINT(runtime/int)
      try {
        n = std::stoul(text);
      } catch (const std::exception &) {
        return false;
      }
      if (n > 65535) {return false;}
      port = n < 420 ? 7400 + 250 * static_cast<uint32_t>(n) + 2 : static_cast<uint32_t>(n);
      return true;
    };
  static const std::regex ipv4(R"(^((?:[0-9]{1,3}\.){3}[0-9]{1,3})?:?(\d+)?$)");
  static const std::regex ipv6(R"(^\[?((?:[0-9a-fA-F]{0,4}\:){1,7}[0-9a-fA-F]{0,4})\]?:?(\d+)?$)");
  static const std::regex named(
    R"(^((?:UDPv[46]?|TCPv[46]?):\[[\w\.:-]{0,63}\]|[\w\.-]{1,63}):?(\d+)?$)");
  size_t start = 0;
  while (start <= value.size()) {
    size_t end = value.find(';', start);
    if (end == std::string::npos) {end = value.size();}
    const std::string entry = value.substr(start, end - start);
    start = end + 1;
    if (entry.empty()) {continue;}   // a placeholder keeps the server ids in order
    Locator l;
    l.kind = LocatorKind::UDPv4;
    l.port = 11811;
    std::smatch m;
    if (std::regex_match(entry, m, ipv4)) {
      if (!m[1].matched || !to_port(m[2].str(), l.port)) {continue;}
      l.address = m[1].str();
    } else if (std::regex_match(entry, m, ipv6)) {
      if (!to_port(m[2].str(), l.port)) {continue;}
      l.kind = LocatorKind::UDPv6;
      l.address = m[1].str();
    } else if (std::regex_match(entry, m, named)) {
      if (!to_port(m[2].str(), l.port)) {continue;}
      std::string host = m[1].str();
      const auto bracket = host.find(":[");
      if (bracket != std::string::npos) {
        const std::string proto = host.substr(0, bracket);
        host = host.substr(bracket + 2, host.size() - bracket - 3);
        l.kind = proto == "TCPv4" ? LocatorKind::TCPv4 : proto == "TCPv6" ? LocatorKind::TCPv6 :
          proto == "UDPv6" ? LocatorKind::UDPv6 : LocatorKind::UDPv4;
      }
      l.address = host;
    } else {
      continue;
    }
    out.push_back(l);
  }
  return out;
}

void attribute_discovery_servers(std::vector<Participant> & participants, bool easy_mode)
{
  const auto is_server = [](const Participant & p) {
      return p.discovery_protocol == "SERVER" || p.discovery_protocol == "BACKUP";
    };
  const auto is_client = [](const Participant & p) {
      return !p.own &&
             (p.discovery_protocol == "CLIENT" || p.discovery_protocol == "SUPER_CLIENT");
    };
  std::vector<const Participant *> servers;
  for (const auto & p : participants) {
    if (is_server(p)) {servers.push_back(&p);}
  }
  for (auto & p : participants) {
    p.discovery_server.reset();
    if (!is_client(p)) {continue;}
    if (easy_mode) {
      // one auto-started server per host and domain: the one on the client's host
      const Participant * mine = nullptr;
      size_t candidates = 0;
      for (const auto * s : servers) {
        if (s->host_id == p.host_id && s->name == "DiscoveryServerAuto") {
          mine = s;
          ++candidates;
        }
      }
      if (candidates == 1) {p.discovery_server = mine->guid_prefix;}
    } else if (servers.size() == 1) {
      p.discovery_server = servers[0]->guid_prefix;
    }
  }
}

DiscoveryStatus discovery_completeness(
  const std::map<ParticipantPrefix, std::vector<EndpointGid>> & announced,
  const std::set<ParticipantPrefix> & live_participants,
  const std::vector<Endpoint> & discovered)
{
  DiscoveryStatus out;
  out.endpoints = discovered.size();
  std::set<EndpointGid> seen;
  for (const auto & e : discovered) {
    seen.insert(e.guid_bytes);
  }
  size_t compared = 0;
  for (const auto & [participant, gids] : announced) {
    // A participant that has left announced endpoints that no longer exist: its row stays in
    // the table on purpose (a gid is unique, so it never names another endpoint).
    if (live_participants.count(participant) == 0) {continue;}
    ++compared;
    size_t missing = 0;
    for (const auto & gid : gids) {
      if (seen.count(gid) == 0) {++missing;}
    }
    if (missing > 0) {
      out.announced_not_discovered += missing;
      out.announced_by_incomplete += gids.size();
      ++out.participants_incomplete;
    }
  }
  if (compared == 0) {
    return out;   // complete stays unset: nothing was announced, so nothing can be judged
  }
  out.complete = out.announced_not_discovered == 0;
  return out;
}

bool announcements_pending(
  const std::map<ParticipantPrefix, std::vector<EndpointGid>> & announced,
  const std::set<ParticipantPrefix> & live_participants,
  const std::vector<Endpoint> & discovered,
  const std::set<std::string> & own_prefixes)
{
  for (const auto & e : discovered) {
    if (!e.is_writer || e.dds_topic != "ros_discovery_info") {continue;}
    if (own_prefixes.count(e.participant_guid_prefix) != 0) {continue;}
    ParticipantPrefix participant{};
    std::copy_n(e.guid_bytes.begin(), participant.size(), participant.begin());
    if (live_participants.count(participant) != 0 && announced.count(participant) == 0) {
      return true;
    }
  }
  return false;
}

namespace
{
/// "01.0f.ab...": the 12 bytes of a prefix as prefix_to_string() spells them; nullopt for
/// anything else.
std::optional<ParticipantPrefix> parse_dotted_prefix(const std::string & text)
{
  ParticipantPrefix out{};
  if (text.size() != out.size() * 3 - 1) {return std::nullopt;}
  for (size_t i = 0; i < out.size(); ++i) {
    if (i > 0 && text[i * 3 - 1] != '.') {return std::nullopt;}
    unsigned value = 0;
    for (size_t j = 0; j < 2; ++j) {
      const char c = text[i * 3 + j];
      value <<= 4;
      if (c >= '0' && c <= '9') {
        value |= static_cast<unsigned>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        value |= static_cast<unsigned>(c - 'a' + 10);
      } else if (c >= 'A' && c <= 'F') {
        value |= static_cast<unsigned>(c - 'A' + 10);
      } else {
        return std::nullopt;
      }
    }
    out[i] = static_cast<uint8_t>(value);
  }
  return out;
}
}  // namespace

std::set<ParticipantPrefix> endpoint_hold_exempt(
  const std::map<std::string, ParticipantData> & participants,
  const std::set<ParticipantPrefix> & own)
{
  std::set<ParticipantPrefix> out = own;
  for (const auto & [key, data] : participants) {
    if (data.discovery_protocol != "SERVER" && data.discovery_protocol != "BACKUP" &&
      data.name != "fastdds_transport_viz")
    {
      continue;
    }
    if (const auto prefix = parse_dotted_prefix(key)) {out.insert(*prefix);}
  }
  return out;
}

std::set<ParticipantPrefix> unsecured_participants(
  const std::map<std::string, ParticipantData> & participants)
{
  std::set<ParticipantPrefix> out;
  for (const auto & [key, data] : participants) {
    if (is_secured_prefix(key, data.vendor)) {continue;}
    if (const auto prefix = parse_dotted_prefix(key)) {out.insert(*prefix);}
  }
  return out;
}

size_t participants_without_endpoints(
  const std::set<ParticipantPrefix> & live_participants,
  const std::vector<Endpoint> & discovered,
  const std::set<ParticipantPrefix> & exempt)
{
  std::set<ParticipantPrefix> with_endpoints;
  for (const auto & e : discovered) {
    ParticipantPrefix participant{};
    std::copy_n(e.guid_bytes.begin(), participant.size(), participant.begin());
    with_endpoints.insert(participant);
  }
  size_t count = 0;
  for (const auto & p : live_participants) {
    if (exempt.count(p) == 0 && with_endpoints.count(p) == 0) {++count;}
  }
  return count;
}

bool others_discovered(
  const std::set<ParticipantPrefix> & live_participants,
  const std::set<ParticipantPrefix> & own)
{
  return std::any_of(
    live_participants.begin(), live_participants.end(),
    [&own](const ParticipantPrefix & p) {return own.count(p) == 0;});
}

double min_observation_seconds(bool watch)
{
  return watch ? 0.0 : kMinObservationSeconds;
}

std::string need_security_warning(const DiscoveryStatus & status)
{
  const size_t locked = std::min(
    status.participants_need_security, status.participants_without_endpoints);
  if (locked == 0) {return {};}
  return "warning: " + std::to_string(locked) +
         (locked == 1 ? " participant uses" : " participants use") +
         " DDS Security and the tool does not, so " + (locked == 1 ? "its" : "their") +
         " endpoints are not shown; run the tool with ROS_SECURITY_ENABLE, ROS_SECURITY_STRATEGY "
         "and ROS_SECURITY_KEYSTORE as the nodes have them, and with an enclave of its own in "
         "ROS_SECURITY_ENCLAVE_OVERRIDE";
}

std::string incomplete_discovery_warning(
  const DiscoveryStatus & status, double quiet, double timeout, bool stats)
{
  if (!status.complete.has_value() || *status.complete) {return {};}
  // #649: no longer run shows the endpoints of these, so they get a line of their own
  const size_t locked = std::min(
    status.participants_need_security, status.participants_without_endpoints);
  const size_t bare = status.participants_without_endpoints - locked;
  std::string security = need_security_warning(status);
  if (locked > 0) {
    if (status.announced_not_discovered == 0 && bare == 0) {return security;}
    security += "\n";
  }
  auto longer = [](double current, int64_t least) {
      return std::to_string(std::max(least, static_cast<int64_t>(std::ceil(current * 2.0))));
    };
  std::ostringstream out;
  out << security << "warning: discovery was still in progress (";
  if (status.announced_not_discovered > 0) {
    out << status.announced_not_discovered << " of " << status.announced_by_incomplete
        << " endpoints announced by " << status.participants_incomplete
        << (status.participants_incomplete == 1 ? " participant" : " participants")
        << " were not seen";
    if (bare > 0) {out << "; ";}
  }
  // #405: a participant was discovered, but none of its endpoints
  if (bare > 0) {
    out << bare << (bare == 1 ? " participant" : " participants")
        << " had no endpoint discovered";
  }
  out << "); ";
  // --stats stops on quiet too since #168 (once the counter writers are heard), so the same
  // advice holds; only the cap it may have hit is its own, longer one.
  if (stats) {
    out << "pass --quiet " << longer(quiet, 3) << " or --timeout " << longer(timeout, 60);
  } else if (quiet > 0) {
    out << "pass --quiet " << longer(quiet, 3) << " or --timeout " << longer(timeout, 10);
  } else {
    out << "pass --timeout " << longer(timeout, 10);
  }
  out << " for a complete view";
  // #405: an unreachable participant, or one that creates no endpoint, stays without endpoints
  // however long the run waits, so the advice above cannot be promised for it
  if (bare > 0) {
    out << ", unless a participant without endpoints is unreachable or creates none";
  }
  return out.str();
}

bool stats_settled(
  bool discovery_quiet, double elapsed_seconds, size_t writers_announced, size_t writers_heard,
  size_t measurable_pairs, size_t measured_instances, double measured_quiet_seconds,
  double quiet_window_seconds)
{
  return discovery_quiet && elapsed_seconds >= kStatsSettleMinSeconds &&
         writers_heard >= writers_announced &&
         (writers_announced == 0 || measurable_pairs == 0 || measured_instances > 0) &&
         measured_quiet_seconds >= quiet_window_seconds;
}

size_t count_measurable_pairs(
  const std::vector<Endpoint> & endpoints, const std::set<std::string> & own_prefixes)
{
  // Per DDS topic: every writer x reader pair, less those whose two ends live in one process.
  // Counted per process group so that a large system costs one pass over the endpoints
  // instead of one over the pairs; an endpoint of another vendor is a group of its own (it
  // shares a process with nobody, as far as intra-process delivery is concerned).
  struct TopicCounts
  {
    size_t writers{0};
    size_t readers{0};
    std::map<std::string, std::pair<size_t, size_t>> by_process;
  };
  std::map<std::string, TopicCounts> topics;
  for (const auto & e : endpoints) {
    if (own_prefixes.count(e.participant_guid_prefix) > 0) {continue;}
    const bool eprosima = e.guid_bytes[0] == 0x01 && e.guid_bytes[1] == 0x0f;
    const std::string key = eprosima ?
      std::string(reinterpret_cast<const char *>(e.guid_bytes.data()), 8) : e.guid;
    auto & t = topics[e.dds_topic];
    auto & counts = t.by_process[key];
    if (e.is_writer) {
      ++t.writers;
      ++counts.first;
    } else {
      ++t.readers;
      ++counts.second;
    }
  }
  size_t out = 0;
  for (const auto & kv : topics) {
    size_t same_process = 0;
    for (const auto & pc : kv.second.by_process) {
      same_process += pc.second.first * pc.second.second;
    }
    out += kv.second.writers * kv.second.readers - same_process;
  }
  return out;
}

namespace
{

bool is_multicast(const Locator & l)
{
  if (l.kind == LocatorKind::UDPv4) {
    const int first = std::atoi(l.address.c_str());
    return first >= 224 && first <= 239;
  }
  return l.kind == LocatorKind::UDPv6 &&
         (l.address.rfind("ff", 0) == 0 || l.address.rfind("FF", 0) == 0);
}

/// eProsima's GUID prefix layout, see intra_process_pair(): "01.0f", host, process.
bool is_eprosima_prefix(const std::string & prefix)
{
  return prefix.size() == 35 && prefix.rfind("01.0f.", 0) == 0;
}

/// The host of a participant for what stays on a host. resolve_hosts() found that of one with
/// DDS Security on (#648). A prefix that does not carry it (a
/// Discovery Server started with -i) belongs to the tool's host when it announces loopback, or
/// nothing but addresses of this host: one of several may be a docker0 that every host has.
HostId sender_host(const Participant & p, const Snapshot & snap)
{
  if (is_eprosima_prefix(p.guid_prefix) || is_secured_prefix(p.guid_prefix, p.vendor)) {
    return p.host_id;
  }
  size_t addresses = 0;
  size_t local = 0;
  for (const auto & l : p.metatraffic_locators) {
    if (is_loopback(l.address)) {return snap.local_host_id;}
    if (l.kind == LocatorKind::SHM) {continue;}
    ++addresses;
    local += snap.stats.local_addresses.count(l.address);
  }
  return addresses > 0 && local == addresses ? snap.local_host_id : p.host_id;
}

/// The multicast of SPDP, 239.255.0.1. Fast DDS does not announce it unless
/// avoid_builtin_multicast is off, so it is known by its value; UDPv6 has none told here.
/// The port is the tool's own (from its port parameters; 7400 + 250 x domain when unknown):
/// a participant found by multicast uses the same (#476).
bool is_spdp_multicast(const Locator & l, const Snapshot & snap)
{
  const uint32_t port = snap.discovery_inputs.spdp_port.value_or(
    7400U + 250U * static_cast<uint32_t>(snap.domain));
  return l.kind == LocatorKind::UDPv4 && l.address == "239.255.0.1" && l.port == port;
}

/// Tells what an RTPS_SENT destination is. Locators are indexed by kind and port.
class DestinationClassifier
{
public:
  enum class What {MetatrafficMulticast, MetatrafficUnicast, MetatrafficToTool, User, Unknown};

  explicit DestinationClassifier(const Snapshot & snap)
  : snap_(snap)
  {
    for (const auto & p : snap.participants) {
      for (const auto & l : p.metatraffic_locators) {add(p, l, true);}
      for (const auto & l : p.metatraffic_multicast_locators) {add(p, l, true);}
      const auto user = snap.discovery_inputs.user_locators.find(p.guid_prefix);
      if (user == snap.discovery_inputs.user_locators.end()) {continue;}
      for (const auto & l : user->second) {
        add(p, l, false);
        if (p.own) {own_user_ports_.emplace(l.kind, l.port);}
      }
    }
  }

  What classify(const HostId & source_host, const Locator & dst) const
  {
    bool user = false;
    bool own = false;
    bool others = false;
    const auto announced = announced_.find({dst.kind, dst.port});
    if (announced != announced_.end()) {
      for (const auto & a : announced->second) {
        if (!can_mean(source_host, dst, a)) {continue;}
        if (!a.metatraffic) {
          user = true;
        } else if (a.own) {
          own = true;
        } else {
          others = true;
        }
      }
    }
    if (is_multicast(dst)) {
      others = others || is_spdp_multicast(dst, snap_);
      return user ? (own || others ? What::Unknown : What::User) :
             own || others ? What::MetatrafficMulticast : What::Unknown;
    }
    // The tool's discovery participant announces its locators to everybody but itself. What
    // its process listens on and is no port of its readers is for its metatraffic.
    const auto & ports = snap_.discovery_inputs.own_udp_ports;
    const bool here = is_loopback(dst.address) ? source_host == snap_.local_host_id :
      snap_.stats.local_addresses.count(dst.address) > 0;
    if (here && ports && ports->count({dst.kind, dst.port}) > 0 &&
      own_user_ports_.count({dst.kind, dst.port}) == 0)
    {
      own = true;
    }
    if (user) {return own || others ? What::Unknown : What::User;}
    return others ? What::MetatrafficUnicast : own ? What::MetatrafficToTool : What::Unknown;
  }

private:
  struct Announced
  {
    HostId host_id;
    std::string address;
    bool own;
    bool metatraffic;
  };

  void add(const Participant & p, const Locator & l, bool metatraffic)
  {
    announced_[{l.kind, l.port}].push_back(
      {sender_host(p, snap_), l.address, p.own, metatraffic});
  }

  /// Same kind and port; loopback and shared memory stay on the sender's host, whatever the
  /// address the participant announced to the tool.
  bool can_mean(const HostId & source_host, const Locator & dst, const Announced & a) const
  {
    if (dst.kind == LocatorKind::SHM || is_loopback(dst.address)) {
      return a.host_id == source_host;
    }
    return a.address == dst.address ||
           (is_loopback(a.address) && a.host_id == snap_.local_host_id &&
           snap_.stats.local_addresses.count(dst.address) > 0);
  }

  const Snapshot & snap_;
  std::map<std::pair<LocatorKind, uint32_t>, std::vector<Announced>> announced_;
  std::set<std::pair<LocatorKind, uint32_t>> own_user_ports_;
};

struct ClassifiedTraffic
{
  std::map<std::string, DiscoveryTraffic> by_participant;
  std::map<std::string, size_t> locators;   // reported per participant
  bool unknown{false};                      // some packets could not be classified
};

ClassifiedTraffic classify_traffic(const Snapshot & snap)
{
  using What = DestinationClassifier::What;
  ClassifiedTraffic out;
  if (!snap.stats.enabled) {return out;}
  const DestinationClassifier classifier(snap);
  std::map<std::string, const Participant *> sources;
  for (const auto & p : snap.participants) {
    if (!p.own) {sources[p.guid_prefix] = &p;}
  }
  for (const auto & s : snap.stats.traffic) {
    const auto source = sources.find(s.src_participant_prefix);
    if (source == sources.end()) {continue;}
    ++out.locators[s.src_participant_prefix];
    auto & traffic = out.by_participant[s.src_participant_prefix];
    const uint64_t packets = s.packets > s.packets_first ? s.packets - s.packets_first : 0;
    const double bytes = std::max(0.0, s.bytes - s.bytes_first);
    const What what = classifier.classify(
      sender_host(*source->second, snap), s.dst);
    if (what == What::Unknown && packets > 0) {out.unknown = true;}
    SentTraffic & sum = what == What::MetatrafficMulticast ? traffic.multicast :
      what == What::MetatrafficUnicast ? traffic.unicast :
      what == What::MetatrafficToTool ? traffic.to_tool : traffic.other;
    sum.packets += packets;
    sum.bytes += bytes;
    sum.bytes_total += s.bytes;
  }
  return out;
}

void add_traffic(SentTraffic & sum, const SentTraffic & t)
{
  sum.packets += t.packets;
  sum.bytes += t.bytes;
  sum.bytes_total += t.bytes_total;
}

}  // namespace

std::map<std::string, DiscoveryTraffic> discovery_traffic(const Snapshot & snapshot)
{
  return classify_traffic(snapshot).by_participant;
}

DiscoveryLoad discovery_load(const Snapshot & snapshot)
{
  DiscoveryLoad load;
  struct HostSum
  {
    size_t participants{0};
    size_t endpoints{0};
    std::set<std::string> processes;
    bool known{true};   // every prefix carries the process
    bool host_known{true};
  };
  std::map<HostId, HostSum> hosts;
  size_t simple = 0;
  for (const auto & p : snapshot.participants) {
    if (p.own) {
      ++load.own_participants;
      continue;
    }
    ++load.participants;
    ++load.protocols[p.discovery_protocol];
    if (p.discovery_protocol == "SIMPLE") {++simple;}
    const size_t endpoints = p.endpoints ? p.endpoints->writers + p.endpoints->readers : 0;
    load.endpoints += endpoints;
    load.max_endpoints_per_participant = std::max(load.max_endpoints_per_participant, endpoints);
    auto & host = hosts[p.host_id];
    ++host.participants;
    host.endpoints += endpoints;
    if (is_eprosima_prefix(p.guid_prefix)) {
      host.processes.insert(p.guid_prefix.substr(0, 23));   // 8 bytes
    } else {
      host.known = false;
      // DDS Security hides the process only: resolve_hosts() found the host, unless it made
      // the id from the addresses (#648)
      if (!is_secured_prefix(p.guid_prefix, p.vendor) ||
        (p.host_id != snapshot.local_host_id && !(p.host_id[0] == 0x01 && p.host_id[1] == 0x0f)))
      {
        host.host_known = false;
      }
    }
  }
  load.participant_pairs = simple > 0 ? static_cast<uint64_t>(simple) * (simple - 1) : 0;
  if (simple >= kDiscoveryParticipantsHigh) {
    load.warnings.push_back("discovery-participants-high");
  }
  // Multicast discovery over Wi-Fi: what the participant announces (SIMPLE) and what the
  // kernel says: the socket behind its unicast metatraffic port, and a socket that is not the
  // tool's on the multicast port of SPDP, which Fast DDS does not announce by default. Fast
  // DDS rewrites the addresses of a participant of this host to loopback in what the tool
  // receives, so the address only says "of this host".
  // UDPv4 and UDPv6 alike, each with the sockets and addresses of its own family (#387).
  // The multicast port is the tool's own: a participant found by multicast uses the same.
  if (const auto & here = snapshot.discovery_inputs.wireless;
    here && (!here->udp_ports.empty() || !here->udp6_ports.empty()))
  {
    const uint32_t spdp = snapshot.discovery_inputs.spdp_port.value_or(
      7400U + 250U * static_cast<uint32_t>(snapshot.domain));
    const auto over_wifi_by = [&](const Participant & p, LocatorKind kind) {
        const bool v6 = kind == LocatorKind::UDPv6;
        const auto & ports = v6 ? here->udp6_ports : here->udp_ports;
        const auto & addresses = v6 ? here->local_addresses6 : here->local_addresses;
        const auto & multicast = p.metatraffic_multicast_locators;
        const bool listens = (v6 ? here->multicast6_ports : here->multicast_ports).count(spdp) >
          0 || std::any_of(
          multicast.begin(), multicast.end(), [&](const Locator & l) {
            return l.kind == kind && is_multicast(l);
          });
        return listens && std::any_of(
          p.metatraffic_locators.begin(), p.metatraffic_locators.end(),
          [&](const Locator & l) {
            if (l.kind != kind || ports.count(l.port) == 0) {
              return false;
            }
            return is_loopback(l.address) || addresses.count(l.address) > 0;
          });
      };
    const auto over_wifi = [&](const Participant & p) {
        if (p.own || p.discovery_protocol != "SIMPLE" || p.host_id != snapshot.local_host_id) {
          return false;
        }
        return over_wifi_by(p, LocatorKind::UDPv4) || over_wifi_by(p, LocatorKind::UDPv6);
      };
    if (std::any_of(snapshot.participants.begin(), snapshot.participants.end(), over_wifi)) {
      load.warnings.push_back("discovery-multicast-over-wifi");
    }
  }
  size_t processes = 0;
  bool known = true;
  bool hosts_known = true;
  for (const auto & kv : hosts) {
    DiscoveryLoad::Host host;
    host.host_id = kv.first;
    host.participants = kv.second.participants;
    host.endpoints = kv.second.endpoints;
    if (kv.second.known) {host.processes = kv.second.processes.size();}
    known = known && kv.second.known;
    hosts_known = hosts_known && kv.second.host_known;
    processes += kv.second.processes.size();
    load.per_host.push_back(host);
  }
  if (hosts_known) {load.hosts = hosts.size();}
  if (known) {load.processes = processes;}
  const ClassifiedTraffic classified = classify_traffic(snapshot);
  if (classified.by_participant.empty()) {return load;}
  auto & traffic = load.traffic.emplace();
  traffic.window_s = snapshot.observation_seconds;
  traffic.participants_reporting = classified.by_participant.size();
  for (const auto & kv : classified.by_participant) {
    add_traffic(traffic.sent.multicast, kv.second.multicast);
    add_traffic(traffic.sent.unicast, kv.second.unicast);
    add_traffic(traffic.sent.to_tool, kv.second.to_tool);
    add_traffic(traffic.sent.other, kv.second.other);
  }
  // exactly as many locators as the limit allows: more would have shown that there is none
  const bool limited = snapshot.stats.writer_instance_limit && std::any_of(
    classified.locators.begin(), classified.locators.end(),
    [](const auto & kv) {return kv.second == kStatsWriterInstanceLimit;});
  traffic.lower_bound = traffic.participants_reporting < load.participants || limited ||
    classified.unknown || statistics_counter_samples_lost(snapshot.stats) > 0 ||
    snapshot.stats.samples_rejected > 0;
  // Discovery dominates: more metatraffic than everything else together, which is user data
  // and more (the statistics topics the tool asks for, what cannot be told), so `other` can
  // only be too high for this. What was sent to the tool is there because the tool runs and is
  // on neither side. A lower bound says nothing about which side is the larger one.
  const double metatraffic = traffic.sent.multicast.bytes + traffic.sent.unicast.bytes;
  if (!traffic.lower_bound && traffic.window_s > 0.0 &&
    metatraffic / traffic.window_s >= kDiscoveryTrafficDominantMinBytesPerSecond &&
    metatraffic > traffic.sent.other.bytes)
  {
    load.warnings.push_back("discovery-traffic-dominant");
  }
  return load;
}

void apply_discovery_load(Snapshot & snapshot)
{
  snapshot.discovery_load = discovery_load(snapshot);
  if (!snapshot.stats.enabled) {return;}
  const auto traffic = discovery_traffic(snapshot);
  for (auto & p : snapshot.participants) {
    const auto it = traffic.find(p.guid_prefix);
    if (it != traffic.end()) {p.discovery_traffic = it->second;}
  }
}

ReaderDestinations reader_destinations(
  const std::vector<Endpoint> & endpoints, const std::set<std::string> & own_prefixes)
{
  ReaderDestinations out;
  for (const auto & e : endpoints) {
    if (e.is_writer || own_prefixes.count(e.participant_guid_prefix) > 0) {continue;}
    for (const auto & l : e.unicast) {
      out.unicast_ports.emplace(l.kind, l.port);
    }
    for (const auto & l : e.multicast) {
      out.multicast_locators.emplace(l.kind, l.address, l.port);
    }
  }
  return out;
}

bool measures_a_pair(const TrafficSample & traffic, const ReaderDestinations & readers)
{
  if (traffic.packets <= traffic.packets_first) {return false;}
  const Locator & dst = traffic.dst;
  return readers.unicast_ports.count({dst.kind, dst.port}) > 0 ||
         readers.multicast_locators.count({dst.kind, dst.address, dst.port}) > 0;
}

bool watch_ready(bool discovery_quiet, double elapsed_seconds, bool stats)
{
  return discovery_quiet && (!stats || elapsed_seconds >= kStatsSettleMinSeconds);
}

bool statistics_late_join_window_open(
  bool any_writer_matched, double seconds_since_last_writer_match)
{
  // The window follows the matches instead of closing once, and it is wide because the burst
  // is announced late: a writer says what its history dropped with one of its next heartbeats,
  // measured up to 1.2 s (Jazzy) and 3.9 s (Lyrical) after the match on a quiet five-node
  // system. Before the first match there is no "last match" to measure the grace period from.
  return !any_writer_matched || seconds_since_last_writer_match < kStatisticsLateJoinGraceSeconds;
}

uint64_t statistics_counter_samples_lost(const StatsData & stats)
{
  return stats.samples_lost > stats.samples_lost_latency ?
         stats.samples_lost - stats.samples_lost_latency : 0;
}

bool statistics_samples_were_lost(const StatsData & stats)
{
  // HISTORY_LATENCY is received best-effort by design (#141), so its reader reports every
  // sequence gap. Counting those here would warn that the tool cannot keep up on systems
  // where it measures every pair. The same goes for counter loss that costs nothing (#147):
  // 925130 of 1040228 samples lost and every pair measured was one and the same run.
  return statistics_counter_samples_lost(stats) + stats.samples_rejected > 0 &&
         stats.pairs_delivered_unmeasured > stats.pairs_delivered_absent;
}

std::string statistics_loss_warning(const StatsData & stats)
{
  if (!statistics_samples_were_lost(stats)) {return {};}
  const uint64_t lost = statistics_counter_samples_lost(stats) + stats.samples_rejected;
  std::ostringstream out;
  // Everything the readers should have had: what arrived plus what did not.
  out << "warning: " << lost << " of " << lost + stats.samples
      << " statistics samples were lost (the tool could not keep up) and "
      << stats.pairs_delivered_unmeasured - stats.pairs_delivered_absent << " of "
      << stats.pairs_delivered
      << " pairs with proven deliveries show no measured packet - enable statistics on fewer "
    "nodes, or keep "
    "FASTDDS_STATISTICS to the aliases you need (e.g. RTPS_SENT_TOPIC;RTPS_LOST_TOPIC)";
  return out.str();
}

std::string rtps_sent_absent_warning(const StatsData & stats)
{
  if (stats.pairs_delivered_absent == 0) {return {};}
  std::ostringstream out;
  out << "warning: " << stats.pairs_delivered_absent << " of " << stats.pairs_delivered
      << " pairs with proven deliveries show no measured packet and no lost statistics sample "
    "explains it (RTPS_SENT did not arrive) - the statistics writers default to pull mode on "
    "every Fast DDS version, so their samples wait for the next heartbeat; start the observed "
    "nodes with the shipped config/statistics.xml (FASTRTPS_DEFAULT_PROFILES_FILE on Humble "
    "and Jazzy, FASTDDS_DEFAULT_PROFILES_FILE on Kilted and later)";
  return out.str();
}

void note_unmeasured_pairs(const std::vector<TopicSummary> & topics, StatsData & stats)
{
  stats.pairs_delivered = 0;
  stats.pairs_delivered_unmeasured = 0;
  stats.pairs_delivered_absent = 0;
  // #152: a lost sample can only explain a pair whose RTPS_SENT instance the tool has seen.
  // Without any loss nothing the tool did explains an unmeasured pair at all.
  const bool lost = statistics_counter_samples_lost(stats) + stats.samples_rejected > 0;
  for (const auto & t : topics) {
    for (const auto & p : t.pairs) {
      const auto & m = p.measured;
      const auto & w = p.verdict.warnings;
      const auto & r = p.verdict.reasons;
      auto has = [&w](const char * code) {return std::find(w.begin(), w.end(), code) != w.end();};
      // An intra-process pair (#201) produces no RTPS_SENT by construction, exactly as a
      // data-sharing pair does: counting it would make every such run report a lost
      // measurement and prescribe a statistics profile that cannot help.
      const bool intra = std::find(r.begin(), r.end(), "intra-process") != r.end();
      if (!m.available || !m.delivered || p.verdict.transport == Transport::DataSharing ||
        intra || has("qos-incompatible") || has("shm-ipc-namespace-split") ||
        has("stats-writer-instance-limit-suspected"))
      {
        continue;
      }
      ++stats.pairs_delivered;
      if (m.packets == 0) {
        ++stats.pairs_delivered_unmeasured;
        if (!lost || m.packets_total == 0) {++stats.pairs_delivered_absent;}
      }
    }
  }
  auto & codes = stats.warnings;
  codes.erase(std::remove(codes.begin(), codes.end(), "stats-samples-lost"), codes.end());
  if (statistics_samples_were_lost(stats)) {codes.push_back("stats-samples-lost");}
  codes.erase(std::remove(codes.begin(), codes.end(), "rtps-sent-absent"), codes.end());
  if (stats.pairs_delivered_absent > 0) {codes.push_back("rtps-sent-absent");}
}

PairKey pair_key(const TopicSummary & topic, const Pair & pair)
{
  return PairKey{topic.display_topic, pair.writer->guid, pair.reader->guid,
    pair.writer->node_name, pair.reader->node_name};
}

PairState pair_state(const Pair & pair)
{
  PairState s;
  s.transport = pair.verdict.transport;
  s.confidence = pair.verdict.confidence;
  s.measured = pair.measured.transports;
  s.locator = pair.verdict.locator;
  for (const auto & ml : pair.measured.locators) {
    s.measured_locators.push_back(ml.locator);
  }
  s.warnings = pair.verdict.warnings;
  return s;
}

std::map<PairKey, PairState> pair_states(const Snapshot & snap)
{
  std::map<PairKey, PairState> out;
  for (const auto & t : snap.topics) {
    for (const auto & p : t.pairs) {
      out[pair_key(t, p)] = pair_state(p);
    }
  }
  return out;
}

Changes diff(
  const std::map<PairKey, PairState> & previous, const std::map<PairKey, PairState> & current)
{
  Changes c;
  for (const auto & kv : current) {
    auto it = previous.find(kv.first);
    if (it == previous.end()) {
      c.added.push_back(kv.first);
    } else if (it->second != kv.second) {
      c.changed.push_back(PairChange{kv.first, it->second, kv.second, it->first});
    }
  }
  for (const auto & kv : previous) {
    if (!current.count(kv.first)) {
      c.removed.push_back(kv.first);
    }
  }
  return c;
}

namespace
{
/// The pairs of a snapshot under the node key: (topic, writer identity, reader identity)
/// with the identity "<node>#<n>" (n-th endpoint of that node on the topic, in GUID
/// order) or "guid:<guid>" for an endpoint without a node name.
std::map<PairKey, std::pair<PairKey, PairState>> node_keyed(const Snapshot & snap)
{
  std::map<PairKey, std::pair<PairKey, PairState>> out;
  for (const auto & t : snap.topics) {
    // ordinal of every endpoint within its node on this topic
    std::map<std::string, std::vector<std::string>> by_node;   // node -> guids
    for (const auto * lists : {&t.writers, &t.readers}) {
      for (const auto * e : *lists) {
        if (!e->node_name.empty()) {by_node[e->node_name].push_back(e->guid);}
      }
    }
    for (auto & kv : by_node) {
      std::sort(kv.second.begin(), kv.second.end());
    }
    auto identity = [&](const Endpoint & e) {
        if (e.node_name.empty()) {return "guid:" + e.guid;}
        const auto & guids = by_node[e.node_name];
        auto pos = std::find(guids.begin(), guids.end(), e.guid) - guids.begin();
        return e.node_name + "#" + std::to_string(pos);
      };
    for (const auto & p : t.pairs) {
      PairKey ident{t.display_topic, identity(*p.writer), identity(*p.reader)};
      out[ident] = {pair_key(t, p), pair_state(p)};
    }
  }
  return out;
}

/// PairState equality for the node key: a restart renumbers the ports of a participant's
/// locators (7413, 7415, ... by participant id), which says nothing about how the pair
/// talks, so the port numbers of the selected and measured locators are left out. The
/// kinds and addresses still count.
bool same_ignoring_ports(const PairState & a, const PairState & b)
{
  auto strip = [](PairState s) {
      s.locator.port = 0;
      for (auto & l : s.measured_locators) {
        l.port = 0;
      }
      return s;
    };
  return strip(a) == strip(b);
}
}  // namespace

Changes diff_snapshots(const Snapshot & before, const Snapshot & after, KeyMode mode)
{
  Changes c;
  c.key = mode;
  if (mode == KeyMode::Guid) {
    auto by_guid = diff(pair_states(before), pair_states(after));
    c.added = std::move(by_guid.added);
    c.removed = std::move(by_guid.removed);
    c.changed = std::move(by_guid.changed);
    return c;
  }
  const auto prev = node_keyed(before);
  const auto cur = node_keyed(after);
  for (const auto & kv : cur) {
    auto it = prev.find(kv.first);
    if (it == prev.end()) {
      c.added.push_back(kv.second.first);
    } else if (!same_ignoring_ports(it->second.second, kv.second.second)) {
      c.changed.push_back(
        PairChange{kv.second.first, it->second.second, kv.second.second, it->second.first});
    }
  }
  for (const auto & kv : prev) {
    if (!cur.count(kv.first)) {
      c.removed.push_back(kv.second.first);
    }
  }
  return c;
}

namespace
{
/// Description ("what happened") and remedy ("what to change") of a code. Every code has
/// a remedy or an explicit std::nullopt: a normal state (same-host-guid), a measured fact
/// (measured-shm-traffic) or a request for a bug report has nothing to change.
///
/// The severity of `transport_viz doctor` (#247) is stated on every entry too: Error when the
/// pair cannot communicate, Warning when it communicates worse than it could or the
/// environment needs attention, Info for a normal state and for the limits of the observation
/// itself (measurement codes whose remedy is to observe differently).
struct CodeInfo
{
  CodeInfo(std::string d, std::optional<std::string> r, Severity s)
  : description(std::move(d)), remedy(std::move(r)), severity(s) {}
  std::string description;
  std::optional<std::string> remedy;
  Severity severity;
};

const char kStatsEnv[] =
  "FASTDDS_STATISTICS=\"RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;"
  "PHYSICAL_DATA_TOPIC;DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;"
  "HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC\"";

const std::map<std::string, CodeInfo> & explanations()
{
  static const std::map<std::string, CodeInfo> m = {
    // ---- transport selection
    {"same-host-guid", {
        "Writer and reader GUID prefixes share the same first 4 bytes, which is how Fast DDS "
        "decides both participants run on the same host.",
        std::nullopt, Severity::Info}},
    {"different-host", {
        "GUID prefixes differ in the first 4 bytes, so Fast DDS treats the endpoints as being on "
        "different hosts; shared memory is not an option.",
        "For SHM between containers on one machine, run them in the host's network and IPC "
        "namespaces (--network host --ipc host); between machines only network transports "
        "apply.", Severity::Info}},
    {"both-shm-locators", {
        "Both endpoints announce a SHM locator. On the same host Fast DDS then uses the shared "
        "memory transport exclusively for user data (discovery still goes over UDP).",
        std::nullopt, Severity::Info}},
    {"writer-no-shm-locator", {
        "The writer's participant announces no SHM locator: SHM transport is not instantiated on "
        "its side (e.g. FASTDDS_BUILTIN_TRANSPORTS=UDPv4, or an XML profile without SHM).",
        "Enable SHM on the writer's participant: unset FASTDDS_BUILTIN_TRANSPORTS or set it to "
        "DEFAULT / LARGE_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add "
        "a SHM <transport_descriptor> to its XML participant profile.", Severity::Warning}},
    {"reader-no-shm-locator", {
        "The reader's participant announces no SHM locator: SHM transport is not instantiated on "
        "its side (e.g. FASTDDS_BUILTIN_TRANSPORTS=UDPv4, or an XML profile without SHM).",
        "Enable SHM on the reader's participant: unset FASTDDS_BUILTIN_TRANSPORTS or set it to "
        "DEFAULT / LARGE_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add "
        "a SHM <transport_descriptor> to its XML participant profile.", Severity::Warning}},
    {"shm-locators-ignored-across-hosts", {
        "Both endpoints announce SHM locators, but they are on different hosts so the SHM "
        "locators are discarded.",
        std::nullopt, Severity::Info}},
    {"host-inferred-from-addresses", {
        "With DDS Security, the GUID prefix does not carry the host, and at least one endpoint of "
        "this pair shows no SHM locator that would tell it. The tool tells the hosts apart by "
        "their IP addresses, and these two share some of them but not all. Usually that is an "
        "address every host has, such as that of docker0; if both run on one host, the verdict is "
        "wrong.",
        "Run the tool on the host of one of the two endpoints; there it knows that host.",
        Severity::Info}},
    {"shm-ipc-namespace-split", {
        "The writer and the reader have the same host id, but their shared-memory ports or "
        "data-sharing segments are in different IPC namespaces: Fast DDS still selects SHM or "
        "data-sharing and every sample between them is lost.",
        "Put both nodes in one IPC namespace (ipc: host on both containers, or the same "
        "container), or disable SHM and data-sharing on one side (FASTDDS_BUILTIN_TRANSPORTS="
        "UDPv4 on Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+, or an XML transport "
        "profile, and data_sharing OFF in its QoS profile).", Severity::Error}},
    {"shm-port-collision", {
        "The writer's and the reader's participants announce the same SHM port number. Only one "
        "participant per IPC namespace can listen on a port, so the two use different /dev/shm. "
        "Not counted when both participants' SHM ports are open in the tool's IPC namespace "
        "and both participants' processes hold the shared port's lock there: a Fast DDS "
        "release that removes a held lock file hands one number to two participants.",
        std::nullopt, Severity::Info}},
    {"shm-reader-port-not-visible", {
        "The writer's SHM ports are open in the tool's IPC namespace and a port of the reader's "
        "is not (no lock file here, or it is one of the tool's own ports), so the two use "
        "different /dev/shm.",
        std::nullopt, Severity::Info}},
    {"shm-writer-port-not-visible", {
        "The reader's SHM ports are open in the tool's IPC namespace and a port of the writer's "
        "is not (no lock file here, or it is one of the tool's own ports), so the two use "
        "different /dev/shm.",
        std::nullopt, Severity::Info}},
    {"datasharing-reader-segment-not-visible", {
        "The writer's data-sharing history is in the tool's /dev/shm and the reader's "
        "notification segment is not, so the two use different /dev/shm: the reader cannot "
        "open the writer's history and rejects the writer.",
        std::nullopt, Severity::Info}},
    {"datasharing-writer-segment-not-visible", {
        "The reader's data-sharing notification segment is in the tool's /dev/shm and the "
        "writer's history is not, so the two use different /dev/shm: the reader cannot open "
        "the writer's history and rejects the writer.",
        std::nullopt, Severity::Info}},
    {"shm-ipc-namespace-split-but-delivered", {
        "HISTORY_LATENCY statistics prove that samples reached the reader although the writer and "
        "the reader were judged to be in different IPC namespaces: the tool's split detection is "
        "wrong for this setup. Please report this with the --json output.",
        std::nullopt, Severity::Warning}},
    {"shm-ipc-namespace-split-but-non-shm-traffic", {
        "RTPS_SENT statistics show non-SHM packets from the writer's participant to the "
        "reader's locators during the observation, although both announce SHM and were judged "
        "to be in different IPC namespaces: Fast DDS sends same-host traffic over SHM only, so "
        "the split detection may be wrong for this setup. Please report this with the --json "
        "output.",
        std::nullopt, Severity::Warning}},
    {"common-udpv4-locator", {
        "The reader announces a UDPv4 locator and the writer speaks UDPv4.", std::nullopt,
        Severity::Info}},
    {"common-udpv6-locator", {
        "The reader announces a UDPv6 locator and the writer speaks UDPv6.", std::nullopt,
        Severity::Info}},
    {"common-tcpv4-locator", {
        "The reader announces a TCPv4 locator and the writer speaks TCPv4.", std::nullopt,
        Severity::Info}},
    {"common-tcpv6-locator", {
        "The reader announces a TCPv6 locator and the writer speaks TCPv6.", std::nullopt,
        Severity::Info}},
    {"no-common-transport", {
        "No locator kind is shared by both endpoints; user data cannot flow between them.",
        "Give both participants a transport in common: the same FASTDDS_BUILTIN_TRANSPORTS "
        "value on both nodes (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or "
        "matching <transport_descriptor> entries in both XML participant profiles.",
        Severity::Error}},
    {"host-id-match-but-ip-differs", {
        "The endpoints share a host id but announce no common IP address. Either their host ids "
        "collide (a 16-bit hash) and they can be on different hosts, where SHM cannot work, or "
        "they are on one host and announce addresses other than those the host id is made from. "
        "With a UDPv6-only transport against UDPv4, they do not discover each other. With an "
        "interface whitelist on one or both sides, they may or may not discover each other, and "
        "the tool, which sees both, cannot tell: a side that shows 127.0.0.1 only has either no "
        "whitelist (in the tests it then exchanged data over SHM with one limited to eth0) or is "
        "limited to lo (then it did not); two whitelists with no interface in common do not "
        "discover each other, even with initial peers. With statistics, measured-shm-traffic "
        "shows that data flows, and no-traffic-observed on a topic that is published points to a "
        "pair that never matched. "
        "The pair gets shm-ipc-namespace-split when the tool can tell that they do not share "
        "/dev/shm.",
        "If no data flows, give both a common interface and IP family; in containers, share "
        "/dev/shm (--ipc host on both, or --ipc container:<name>); on different machines, disable "
        "SHM and data-sharing on one side (FASTDDS_BUILTIN_TRANSPORTS=UDPv4 on Fast DDS 2.6.7+, "
        "2.10.3+, 2.11.3+, 2.12.2+ or 2.13+, and data_sharing OFF).",
        Severity::Warning}},
    {"same-host-locators-hidden", {
        "Fast DDS below 2.10 (ROS 2 Humble) announces only the SHM locator of a participant on the "
        "same host to this tool, so the network locators of one side are not visible. The other "
        "side has no SHM locator, and both keep the builtin UDPv4 transport, so Fast DDS falls "
        "back to UDPv4 between them; the tool cannot see it in discovery data.",
        "Observe with Fast DDS >= 2.10 (ROS 2 Jazzy or newer) to see the network locators of "
        "same-host participants; on Humble the verdict stays 'likely'.", Severity::Info}},
    {"local-locators-hidden", {
        "The endpoints are on different hosts. Fast DDS below 2.10 (ROS 2 Humble) announces only "
        "the SHM locator of an endpoint on this tool's host to the tool, so the network locators "
        "of that end are not visible. The builtin transports of Fast DDS are UDPv4 and SHM, and "
        "the end on the other host announces a UDP locator, so Fast DDS uses UDP between them; "
        "the tool cannot see it in discovery data.",
        "Observe with Fast DDS >= 2.10 (ROS 2 Jazzy or newer) to see the network locators of "
        "endpoints on this host; on Humble the verdict stays 'likely'.", Severity::Info}},
    {"remote-udpv6-only", {
        "The end on the other host announces UDPv6 locators and no UDPv4 one. UDPv6 is not a "
        "builtin transport, so the verdict UDPv6 assumes that the end on this host has UDPv6 "
        "configured as well; its locators are hidden, so the tool cannot check it.", std::nullopt,
        Severity::Info}},
    // ---- data-sharing (prediction)
    {"datasharing-disabled-writer", {
        "The writer announces data-sharing OFF (explicitly disabled, or AUTO resolved to OFF "
        "because the type is unbounded / the history memory policy is not preallocated).",
        "Enable data-sharing on the writer: <data_sharing><kind>AUTOMATIC</kind> in its "
        "data_writer XML profile, a bounded (fixed-size) message type and a PREALLOCATED or "
        "PREALLOCATED_WITH_REALLOC <historyMemoryPolicy>.", Severity::Info}},
    {"datasharing-disabled-reader", {
        "The reader announces data-sharing OFF (explicitly disabled, or AUTO resolved to OFF "
        "because the type is unbounded / the history memory policy is not preallocated).",
        "Enable data-sharing on the reader: <data_sharing><kind>AUTOMATIC</kind> in its "
        "data_reader XML profile, a bounded (fixed-size) message type and a PREALLOCATED or "
        "PREALLOCATED_WITH_REALLOC <historyMemoryPolicy>.", Severity::Info}},
    {"type-unbounded", {
        "The message type has a string (bounded or not) or an unbounded sequence, listed on the "
        "endpoint, so Fast DDS cannot use data-sharing for it, and AUTO resolves to OFF.",
        "Accept SHM, or use a type with only fixed-size fields and arrays and no @key (bounded "
        "sequences also allow data-sharing, but not loaned messages); never set data-sharing ON "
        "in a default profile, with which endpoints of unbounded types fail to start.",
        Severity::Info}},
    {"datasharing-qos-unknown", {
        "The data-sharing QoS of at least one endpoint could not be read from discovery data.",
        std::nullopt, Severity::Info}},
    {"datasharing-qos-enabled-both", {
        "Both endpoints announce data-sharing ON or AUTO. Fast DDS resolves AUTO before "
        "discovery, so this means both sides consider themselves data-sharing capable.",
        std::nullopt, Severity::Info}},
    {"datasharing-domain-ids-match", {
        "The data-sharing domain ids announced by writer and reader intersect, which is required "
        "for zero-copy delivery to be matched.",
        std::nullopt, Severity::Info}},
    {"datasharing-domain-ids-unknown", {
        "At least one side announced no data-sharing domain id; matching cannot be confirmed "
        "from discovery data alone.",
        std::nullopt, Severity::Info}},
    {"datasharing-domain-ids-mismatch", {
        "Both sides are data-sharing capable but their domain ids do not intersect, so Fast DDS "
        "falls back to the transports.",
        "Make the <data_sharing><domain_ids> lists of writer and reader intersect, or leave both "
        "empty so that Fast DDS derives the id from the host.", Severity::Warning}},
    {"datasharing-unverified-by-traffic", {
        "Zero-copy delivery produces no RTPS traffic, so discovery data alone cannot tell whether "
        "user data is sent over a transport for this pair.",
        "Run the tool with --stats (the observed nodes need FASTDDS_STATISTICS, see --help) to "
        "confirm that no user data crosses a transport.", Severity::Info}},
    {"intra-process", {
        "Writer and reader live in one process (the first 8 bytes of their GUID prefixes are "
        "equal), so Fast DDS hands every sample over inside the process and sends no packet at "
        "all. That path beats data-sharing too: the writer still fills its shared-memory "
        "history, but it never notifies the reader through the segment. The statistics follow: "
        "HISTORY_LATENCY and PUBLICATION_THROUGHPUT are published, RTPS_SENT and DATA_COUNT are "
        "not, which is why such a pair shows a delivery proof and no measured packet. The "
        "transport column keeps what the locators would carry if the two ended up in different "
        "processes.",
        std::nullopt, Severity::Info}},
    // ---- data-sharing (measured)
    {"datasharing-confirmed-no-traffic", {
        "HISTORY_LATENCY statistics prove samples reached the reader while no RTPS packets went to "
        "any of its locators: zero-copy data-sharing delivery is confirmed.",
        std::nullopt, Severity::Info}},
    {"datasharing-confirmed-no-data-submessages", {
        "HISTORY_LATENCY statistics prove samples reached the reader while the writer's DATA_COUNT "
        "did not grow: no DATA submessage left through a transport, so zero-copy data-sharing "
        "delivery is confirmed (needs DATA_COUNT_TOPIC on the observed nodes).",
        std::nullopt, Severity::Info}},
    {"datasharing-ambiguous-mixed-readers", {
        "The writer also serves readers without data-sharing, so its DATA_COUNT mixes both "
        "delivery paths and cannot confirm zero-copy for this pair.",
        "To confirm zero-copy, observe while every reader of this writer announces data-sharing "
        "(stop or --node-filter the others), or enable data-sharing on those readers too.",
        Severity::Info}},
    {"datasharing-data-submessages-sent", {
        "Every reader of this writer announces data-sharing, yet the writer sent DATA submessages "
        "through a transport during the observation: Fast DDS did not use zero-copy delivery.",
        "Check that writer and reader share a data-sharing domain id and that the sample fits the "
        "preallocated payload of the writer's history; otherwise Fast DDS falls back to the "
        "transport.", Severity::Warning}},
    {"datasharing-not-used", {
        "Data-sharing was announced by both sides but the writer's DATA_COUNT grew while it only "
        "had data-sharing readers; the verdict shows the transport that was measured instead.",
        std::nullopt, Severity::Info}},
    {"datasharing-ambiguous-participant-traffic", {
        "The writer's participant did send packets to the reader's locators. Statistics are per "
        "participant, and reliable data-sharing endpoints still exchange heartbeats/acknacks over "
        "the transport, so this does not disprove zero-copy delivery; it just cannot confirm it.",
        "Enable DATA_COUNT_TOPIC in FASTDDS_STATISTICS on the observed nodes so that DATA "
        "submessages can be told from heartbeats and acknacks, or use BEST_EFFORT reliability on "
        "the pair.", Severity::Info}},
    {"datasharing-no-delivery-observed", {
        "No HISTORY_LATENCY sample for this pair yet (needs HISTORY_LATENCY_TOPIC enabled and at "
        "least one published sample), so data-sharing remains unconfirmed.",
        "Start the observed nodes with HISTORY_LATENCY_TOPIC in FASTDDS_STATISTICS and let the "
        "writer publish at least one sample during the observation (longer --timeout).",
        Severity::Info}},
    // ---- QoS request/offer
    {"qos-incompatible-reliability", {
        "The writer offers BEST_EFFORT while the reader requests RELIABLE; Fast DDS does not "
        "match them.",
        "Offer RELIABLE on the writer or request BEST_EFFORT on the reader: the reliability of the "
        "QoS profile passed to create_publisher / create_subscription in ROS 2.", Severity::Error}},
    {"qos-incompatible-durability", {
        "The writer offers a weaker durability (VOLATILE < TRANSIENT_LOCAL < TRANSIENT < "
        "PERSISTENT) than the reader requests; Fast DDS does not match them.",
        "Offer at least the requested durability on the writer (e.g. TRANSIENT_LOCAL) or request "
        "VOLATILE on the reader: the durability of the ROS 2 QoS profile.", Severity::Error}},
    {"qos-incompatible-deadline", {
        "The writer's deadline period is longer than the one the reader requests; Fast DDS does "
        "not match them.",
        "Shorten the writer's deadline period to at most the reader's, or lengthen the reader's "
        "request: the deadline of the ROS 2 QoS profile.", Severity::Error}},
    {"qos-incompatible-liveliness", {
        "The writer's liveliness kind is weaker "
        "(AUTOMATIC < MANUAL_BY_PARTICIPANT < MANUAL_BY_TOPIC) "
        "or its lease duration longer than the reader requests; Fast DDS does not match them.",
        "Offer at least the requested liveliness kind and a lease no longer than requested on the "
        "writer, or relax the reader's request: liveliness / liveliness_lease_duration of the "
        "ROS 2 QoS profile.", Severity::Error}},
    {"qos-incompatible-ownership", {
        "Writer and reader announce different ownership kinds (SHARED / EXCLUSIVE); Fast DDS does "
        "not match them.",
        "Use the same ownership kind (SHARED or EXCLUSIVE) on both sides; ROS 2 does not expose "
        "it, so check the <ownership> element of the nodes' XML profiles.", Severity::Error}},
    {"qos-incompatible-partition", {
        "No partition name of the writer matches one of the reader (an empty list is the default "
        "partition); Fast DDS does not match them.",
        "Give writer and reader a common partition name, or none on both; ROS 2 does not set "
        "partitions, so check the <partition> element of the nodes' XML profiles.",
        Severity::Error}},
    {"qos-incompatible", {
        "The pair's QoS are incompatible, so the endpoints are never matched and no data flows; "
        "the ROS 2 side reports this as an incompatible QoS event.",
        std::nullopt, Severity::Error}},
    {"qos-incompatible-but-delivered", {
        "HISTORY_LATENCY statistics prove that samples reached the reader although the QoS were "
        "judged incompatible: the tool's matching rules disagree with this Fast DDS version. "
        "Please report this with the --json output.",
        std::nullopt, Severity::Warning}},
    // ---- type
    {"type-name-mismatch", {
        "The writer and the reader announce different type names, so Fast DDS never matches "
        "them and no data flows.",
        "Use the same message type (package and name) on both sides of the topic; ROS 2 "
        "announces it as <pkg>::msg::dds_::<Name>_.", Severity::Error}},
    {"type-name-mismatch-but-delivered", {
        "HISTORY_LATENCY statistics prove that samples reached the reader although the two "
        "announce different type names: the tool's matching rules disagree with this Fast DDS "
        "version. Please report this with the --json output.",
        std::nullopt, Severity::Warning}},
    {"type-hash-mismatch", {
        "Both sides announce the same type name but a different ROS 2 type hash (REP-2011), so "
        "their message definitions differ. The subscription receives nothing. Fast DDS 2.x "
        "matches the pair and delivers the samples, which the rmw then drops, so there the "
        "transport of this row is what the wire does, not what the application gets. Fast DDS "
        "3.x does not match the pair at all, which the reason type-information-mismatch says.",
        "Rebuild and reinstall every node against the same version of the message package "
        "(a stale install or a different distribution on one side is the usual cause); "
        "`ros2 topic info --verbose <topic>` prints the type hash of each endpoint.",
        Severity::Error}},
    {"type-information-mismatch", {
        "The writer and the reader announce the same type name, but their XTypes "
        "TypeInformation describes different types: neither the complete nor the minimal type "
        "identifiers agree. Fast DDS 3.x matches on those identifiers when both sides announce "
        "them, so it never matches this pair and no data flows. A peer created with "
        "fastdds.type_propagation=minimal_bandwidth announces only the minimal identifier, which "
        "leaves out type names and annotations but not the member layout.",
        "Build both sides from the same type definition - the same members with the same names, "
        "types and order, and the same extensibility (ROS 2 generates FINAL types; a DynamicType "
        "registered in Fast DDS is APPENDABLE unless the builder says otherwise).",
        Severity::Error}},
    {"type-information-mismatch-but-delivered", {
        "HISTORY_LATENCY statistics prove that samples reached the reader although the "
        "TypeInformation of the two describes different types: the tool's matching rules "
        "disagree with this Fast DDS version. Please report this with the --json output.",
        std::nullopt, Severity::Warning}},
    {"type-names-differ-same-type", {
        "The writer and the reader announce different type names, but their XTypes "
        "TypeInformation describes the same type (the complete or the minimal type identifiers "
        "agree). Fast DDS 3.x matches on those identifiers when both sides announce them and "
        "ignores the names, so the pair is matched.",
        std::nullopt, Severity::Info}},
    // ---- what-if (#250)
    {"whatif-setting", {
        "This verdict is what the decision rules give for a setting passed to "
        "'transport_viz whatif'; it was not observed.", std::nullopt, Severity::Info}},
    // ---- topics without pairs
    {"no-matching-writer", {
        "No publisher was discovered for this topic.",
        "Start a publisher on this topic, or check the topic name, namespace and remappings of "
        "the node expected to publish it.", Severity::Info}},
    {"no-matching-reader", {
        "No subscription was discovered for this topic.",
        "Start a subscription on this topic, or check the topic name, namespace and remappings of "
        "the node expected to subscribe to it.", Severity::Info}},
    // ---- rmw native-buffer companion topics
    {"buffer-companion-folded", {
        "rmw_fastrtps_cpp (ROS 2 Lyrical and later) gives a writer or reader of a type with an "
        "unbounded uint8[] field a companion on the hidden topic <topic>/_buf_cpu and sends the "
        "samples there whenever every subscription supports native buffers; the statistics "
        "counters of the companions are added to this pair.",
        std::nullopt, Severity::Info}},
    {"buffer-companion", {
        "This is a native-buffer companion topic (<topic>/_buf_cpu) of rmw_fastrtps_cpp: its "
        "endpoints belong to the writers and readers of the parent topic in the same "
        "participants, whose pairs also count its statistics. The default view hides it; --all "
        "shows it with its own counters.",
        std::nullopt, Severity::Info}},
    {"buffer-companion-unmatched", {
        "An endpoint on this <topic>/_buf_cpu topic has no single writer or reader of the parent "
        "topic with the same type in its participant, so its statistics counters are not added "
        "to a parent pair.",
        "Nothing needs to change in the nodes: read the counters of this topic together with "
        "those of the writer or reader of the parent topic (the name without /_buf_cpu) in the "
        "same participant.", Severity::Info}},
    // ---- measured traffic
    {"measured-udpv4-traffic", {
        "Statistics show RTPS packets from the writer's participant to the reader's UDPv4 "
        "locator.", std::nullopt, Severity::Info}},
    {"measured-udpv6-traffic", {
        "Statistics show RTPS packets from the writer's participant to the reader's UDPv6 "
        "locator.", std::nullopt, Severity::Info}},
    {"measured-tcpv4-traffic", {
        "Statistics show RTPS packets from the writer's participant to the reader's TCPv4 "
        "locator.", std::nullopt, Severity::Info}},
    {"measured-tcpv6-traffic", {
        "Statistics show RTPS packets from the writer's participant to the reader's TCPv6 "
        "locator.", std::nullopt, Severity::Info}},
    {"measured-shm-traffic", {
        "Statistics show RTPS packets from the writer's participant to the reader's SHM "
        "locator.", std::nullopt, Severity::Info}},
    {"measured-unknown-traffic", {
        "Statistics show RTPS packets to a locator of unknown kind.", std::nullopt,
        Severity::Info}},
    {"measured-transport-mismatch", {
        "The transport predicted from discovery data differs from the locator kind(s) that "
        "actually carried packets. Please report this with the --json output.",
        std::nullopt, Severity::Warning}},
    {"measured-locator-mismatch", {
        "The locator the tool selected from the reader's announced locators carried no packets; "
        "the traffic went to another locator of the same kind that the reader also announced - "
        "for example a multi-homed host reached over a different interface.",
        "If one interface is intended, restrict the reader's participant to it with an "
        "<interfaceWhiteList> in the <transport_descriptor> of its XML profile; otherwise nothing "
        "needs to change.", Severity::Warning}},
    // ---- statistics availability
    {"stats-writer-instance-limit-suspected", {
        "The writer's participant reports traffic to 10 or more locators but none to this reader. "
        "Before Fast DDS 3.5 the statistics DataWriter keeps the default resource limit of 10 "
        "instances (one per destination locator), so counters for further locators are never "
        "published.",
        "Start the observed nodes with FASTRTPS_DEFAULT_PROFILES_FILE on Humble and Jazzy "
        "(Fast DDS 2.x) or FASTDDS_DEFAULT_PROFILES_FILE on Kilted and later (Fast DDS 3.x) "
        "pointing at this package's config/statistics.xml (a data_writer profile per "
        "statistics alias whose <resourceLimitsQos> sets max_instances to 0).", Severity::Info}},
    {"delivered-without-measured-traffic", {
        "HISTORY_LATENCY statistics prove that samples reached the reader, but RTPS_SENT reported "
        "no packets to any of the reader's locators during the observation, so the transport that "
        "carried them could not be measured (seen with large samples over SHM on slow machines).",
        "Repeat with a longer --timeout so that RTPS_SENT catches up with the delivery; if it "
        "persists, the transport of this pair cannot be measured.", Severity::Info}},
    {"no-traffic-observed", {
        "The writer's participant publishes statistics but sent no packets to any locator of the "
        "reader during the observation window. On a large system it can also mean that the tool "
        "did not receive the samples that would have shown the traffic: the document-level "
        "stats-samples-lost warning and stats.samples_lost say whether any were lost (the "
        "counters are shared by all statistics readers, so the loss cannot be attributed to "
        "this pair).",
        "Make the writer publish during the observation (an idle topic has nothing to measure), "
        "or use a longer --timeout.", Severity::Info}},
    {"stats-not-enabled-on-writer", {
        "No statistics were received from the writer's participant: it was started without "
        "FASTDDS_STATISTICS, its Fast DDS has no statistics module (ROS 2 Humble), or it has "
        "no transport in common with the tool's statistics readers, which announce no SHM "
        "locator (a participant with the SHM transport only).",
        std::string("Start the writer's node with ") + kStatsEnv +
        " set before it creates its participant.", Severity::Info}},
    {"latency-clock-skew-suspected", {
        "The mean HISTORY_LATENCY of this pair is negative: the reader's host clock is behind the "
        "writer's. The latency is write time on the writer's host minus notification time on the "
        "reader's host, so across hosts it includes their clock offset.",
        "Synchronize the clocks of the two hosts (chrony / PTP), or read the latency only between "
        "nodes on one host.", Severity::Info}},
    {"rtps-packets-lost", {
        "The reader's participant reported RTPS packets from the writer's participant to the "
        "reader's unicast locators as lost (RTPS_LOST, sequence-number gaps) during the "
        "observation: the link drops packets. The count covers all traffic between the two "
        "participants (other topics and discovery included), so every pair between them shows "
        "it. Reliable pairs recover the samples by resends (RESENT_DATAS), best-effort pairs "
        "lose them.",
        "Check the link (Wi-Fi, MTU, switch), raise the socket buffers (<sendBufferSize> / "
        "<receiveBufferSize> of the transport descriptor, net.core.rmem_max), and use RELIABLE "
        "reliability where samples must not be lost.", Severity::Warning}},
    {"rtps-sent-absent", {
        "Pairs whose deliveries HISTORY_LATENCY proves show no measured packet, and no lost "
        "statistics sample explains it (stats.pairs_delivered_absent of "
        "stats.pairs_delivered): the tool never saw an RTPS_SENT instance for the pair, or no "
        "counter sample was lost at all. The RTPS_SENT samples did not arrive in time: the "
        "statistics DataWriters are created in pull mode on every Fast DDS version, so they "
        "deliver on their periodic heartbeat (3 s by default) and the counters stall for "
        "seconds (#152, #201). The tool's readers cannot change that; the writers' profile "
        "can. Pairs that cannot be measured at all - data-sharing and intra-process - are not "
        "counted here.",
        "Start the observed nodes with this package's config/statistics.xml "
        "(FASTRTPS_DEFAULT_PROFILES_FILE on Humble and Jazzy, FASTDDS_DEFAULT_PROFILES_FILE "
        "on Kilted and later): it puts the statistics writers in push mode and shortens their "
        "heartbeat period. A longer --timeout also lets more of the stalled samples arrive.",
        Severity::Info}},
    {"stats-samples-lost", {
        "The tool's statistics readers lost counter samples: the writers' keep-last history "
        "overwrote them before the tool read them, or a reader resource limit refused them - "
        "and at least one pair whose deliveries HISTORY_LATENCY proves shows no measured packet "
        "(stats.pairs_delivered_unmeasured of stats.pairs_delivered). The counters are "
        "cumulative and a measurement is last - first, so a lost sample alone costs nothing; "
        "it costs a measurement when the RTPS_SENT samples of a pair's locators did not "
        "arrive, and only a delivery proof tells that from an idle pair. The JSON document "
        "counts the losses in stats.samples_lost and stats.samples_rejected whether they warn "
        "or not. Two parts are excluded and never "
        "warn: stats.samples_lost_at_start, the burst from before the readers had matched the "
        "writers, and stats.samples_lost_latency, the gaps HISTORY_LATENCY's best-effort "
        "reader reports (#141) - those coarsen the LATENCY of a pair instead of costing its "
        "measurement.",
        "Enable statistics on fewer nodes, or keep FASTDDS_STATISTICS to the aliases you need "
        "(for example RTPS_SENT_TOPIC;RTPS_LOST_TOPIC). A longer --timeout does not help: it "
        "collects more of the loss, not less.", Severity::Info}},
    // ---- shared memory of the environment
    {"shm-stale-files", {
        "Fast DDS files in the shared-memory directory whose lock nobody holds: their owner "
        "process ended without cleaning up (a crash or a kill). They keep consuming /dev/shm.",
        "Run 'fastdds shm clean' to remove the files whose owner is gone.", Severity::Warning}},
    {"shm-nearly-full", {
        "The shared-memory directory is at least 90% full, has less than 16 MB free, or has less "
        "free than one segment of the SHM transport (segment_size) the profile of the tool's "
        "environment asks for. Fast DDS cannot create its segment when /dev/shm is full, so "
        "participants fail to start or fall back to UDP.",
        "Free /dev/shm ('fastdds shm clean' removes stale Fast DDS files) or enlarge it; Docker's "
        "default is only 64 MB, so start the container with --shm-size or --ipc=host.",
        Severity::Warning}},
    {"shm-not-visible", {
        "Observed nodes announce SHM locators that are not open in this process's shared-memory "
        "directory (nobody holds the port's lock, the port number collides with the tool's own, "
        "or the node has another host id): they run in another IPC namespace or on another host, "
        "so the shared-memory figures describe this environment, not theirs, and SHM cannot be "
        "used between them and here. Nodes with the same host id in different IPC namespaces "
        "still pick SHM between themselves and lose every message; their pairs get "
        "shm-ipc-namespace-split when the nodes announce the same SHM port number or the tool "
        "shares the IPC namespace of one of them, and cannot be checked from here otherwise.",
        "Run the tool where the nodes run (same host and IPC namespace: the same container, or "
        "--ipc=host on both) if the shared-memory line should describe their /dev/shm.",
        Severity::Info}},
    // ---- kernel counters of the tool's network namespace (#252)
    {"udp-receive-buffer-overflow", {
        "A UDP socket of an observed participant dropped datagrams while the tool observed, "
        "because its receive buffer was full: they arrived faster than the process read them. "
        "The kernel counted it on the one socket here that has the announced port "
        "(/proc/net/udp); datagrams dropped for another reason are subtracted, so the number "
        "is a lower bound. RELIABLE writers send the data again, with BEST_EFFORT it is lost, "
        "and one lost datagram costs the whole sample it was a fragment of.",
        "Raise the socket's buffer: <receiveBufferSize> of the UDP transport descriptor, and "
        "'sysctl -w net.core.rmem_max=<bytes>' to at least as much on the host, as the kernel "
        "caps the request at it. A buffer only absorbs bursts: if the process is too slow, "
        "shorten its callbacks or send less.",
        Severity::Warning}},
    {"ip-reassembly-failed", {
        "The kernel gave up reassembling IP fragments in the tool's network namespace while "
        "the tool observed: a fragment was lost, or the fragment queue was full. The counter "
        "covers every program here, so it may not be DDS traffic.",
        "If it is DDS traffic, stop fragmenting: set the property fastdds.max_message_size of "
        "the sending participant to at most the path's MTU less 28 bytes (IPv4; 48 over IPv6), "
        "or use one MTU along the whole path. net.ipv4.ipfrag_high_thresh "
        "(net.ipv6.ip6frag_high_thresh) sizes the fragment queue.", Severity::Info}},
    {"host-counters-unreadable", {
        "Some of the kernel's network counters (/proc/net/snmp, /proc/net/udp) could not be "
        "read here, or went backwards while the tool observed: they are unknown, not 0.",
        "Run the tool on Linux with a readable /proc, in the network namespace of the nodes.",
        Severity::Info}},
    {"socket-buffer-too-small", {
        "The default participant profile of the tool's environment (FASTRTPS_DEFAULT_PROFILES_FILE "
        "on Fast DDS 2.x; FASTDDS_DEFAULT_PROFILES_FILE on 3.x, where the old name is also read "
        "only while rmw_fastrtps_cpp is older than 9.6.3) asks for a UDP socket buffer "
        "larger than this host allows: a receiveBufferSize of a UDP "
        "transport descriptor (listen_socket_buffer_size for the built-in transports) above "
        "net.core.rmem_max, or a sendBufferSize (send_socket_buffer_size) above "
        "net.core.wmem_max. The kernel caps the request at the maximum, so the sockets get less "
        "than the profile says and overflow sooner. It is proven for the tool's own participant; "
        "a node started with the same profile on this host gets the same cap. A request of 0 "
        "takes the kernel's default and is never this finding.",
        "Raise the maximum to the request, 'sysctl -w net.core.rmem_max=<bytes>' "
        "(net.core.wmem_max for a send buffer), and keep it in a file of /etc/sysctl.d; or lower "
        "the profile's value to the maximum.",
        Severity::Warning}},
    {"interface-whitelist-unknown", {
        "An entry of an interface whitelist (interfaceWhiteList, or the interface_allowlist that "
        "replaces it on Fast DDS 2.14 and later) of a UDP transport of the default participant "
        "profile of the tool's environment is an address or a name no running network "
        "interface of this host has with an address of the transport's family. Fast DDS "
        "leaves such an entry out; when no entry is left, the transport has no interface, logs "
        "'All whitelist interfaces were filtered out' and the participant does not communicate "
        "over it. Fast DDS before 2.13 (Humble's 2.6) takes addresses only, so there every name "
        "is such an entry. An address is said as it is, a name only by its position. It is "
        "proven for the tool's own participant; a node started with the same profile on this "
        "host has the same whitelist.",
        "Correct the entry to an address (or, on Fast DDS 2.13 and later, the name) of an "
        "interface of this host ('ip -brief address' lists them), or start the nodes after the "
        "interface is up.",
        Severity::Warning}},
    {"udp-fragmentation-heavy", {
        "A writer on the tool's host sends UDP datagrams to a reader that the kernel splits into "
        "8 or more IP fragments, at the MTU of the route to the reader's locator. One lost "
        "fragment loses the whole datagram: BEST_EFFORT loses the sample, RELIABLE sends the "
        "datagram again. The size is a mean, the pair's UDP bytes over the DATA and DATA_FRAG "
        "submessages the writer counted (DATA_COUNT), so it needs --stats and is about, and it "
        "can be too low and miss a writer that fragments; a destination on this host goes over "
        "loopback and a writer on another host is not looked at.",
        "Let Fast DDS fragment instead of IP: set the property fastdds.max_message_size of the "
        "writer's participant to at most the MTU less 28 bytes (IPv4; 48 over IPv6); a "
        "<maxMessageSize> of a transport also bounds what it receives. Or make the writer "
        "RELIABLE, or use one larger MTU along the whole path.",
        Severity::Info}},
    {"multicast-unavailable", {
        "The tool discovers by SIMPLE discovery, which finds the participants of other hosts by "
        "multicast (239.255.0.1), it sees no participant of another host, and of the network "
        "interfaces of this host that are up, loopback aside, none has the MULTICAST flag: a "
        "tunnel or VPN interface (WireGuard, tun) or one with the flag turned off. It is a sign, "
        "not a proof: the flag is what the interface says of itself, a host with no other host "
        "to find looks the same, and a network can drop multicast with the flag set. Nodes of "
        "this host find each other all the same. It is not reported with a Discovery Server, "
        "with a profile that names initial peers or another discovery protocol, or when the "
        "tool's environment, as rmw_fastrtps of this distribution reads it, names peers or "
        "keeps discovery on this host: ROS_LOCALHOST_ONLY=1 (Humble, Jazzy); from Jazzy on "
        "ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST or OFF (or a value it does not know), and "
        "ROS_STATIC_PEERS unless the range is SYSTEM_DEFAULT. Nor on a host with loopback "
        "only.",
        "Name the other hosts, ROS_STATIC_PEERS=<address>;... on every host (Jazzy and later, "
        "range not SYSTEM_DEFAULT; initial peers in a profile on Humble), or use a Discovery "
        "Server (ROS_DISCOVERY_SERVER). If the interface does carry multicast, turn its flag "
        "on: 'ip link set <interface> multicast on'.",
        Severity::Info}},
    {"discovery-participants-high", {
        "40 or more participants use SIMPLE discovery, the tool's own not counted. Each of "
        "them announces itself to every other one and exchanges its endpoints with it, so the "
        "discovery traffic, the memory it takes and the time a node needs after its start to "
        "see the others grow with the square of their number: the pairs of the discovery "
        "line. The 40 are from the scale verification of this tool (#74): the smallest "
        "synthetic system, 40 processes of one node each with 1000 topics on one 8-CPU host, "
        "in which a participant that had just started, the tool, finished discovering within "
        "3 s on none of Humble, Jazzy, Kilted and Lyrical (on Kilted it saw 37 of "
        "the 40); with 20 processes and 500 topics it finished on Jazzy and, in all runs but "
        "one, not on Lyrical. It is a sign, not a proof: nothing is measured for it, the count "
        "is of what the tool discovered, and a system of this size can work well. Clients of a "
        "Discovery Server are not counted.",
        "Have fewer participants (the nodes of one process share one: a component container, "
        "or a launch file that composes them), or use a Discovery Server, whose clients "
        "exchange discovery data with the server and not with each other: "
        "ROS_DISCOVERY_SERVER=<ip>:<port> on every node, or ROS2_EASY_MODE=<ip> on Kilted and "
        "later.",
        Severity::Warning}},
    {"discovery-multicast-over-wifi", {
        "A participant of this host uses SIMPLE discovery, the socket of its discovery traffic "
        "is bound to a wireless interface of this host that is up and carries multicast, or to "
        "every address while there is such an interface, and a process of this host other "
        "than the tool listens on the multicast port of discovery (the tool's own, from its "
        "port parameters: 7400 + 250 x domain by default; or the participant announces a "
        "multicast locator). Fast DDS sends the announcements of "
        "a participant with the default settings (SPDP) to 239.255.0.1 (ff1e::ffff:efff:1 over "
        "UDPv6) out of every interface "
        "it uses, so they go out over Wi-Fi, also when every node is on this host. On Wi-Fi "
        "multicast is commonly sent at a low rate and without retransmission, and some access "
        "points do not forward it: discovery between hosts can be slow or incomplete there. A "
        "sign, not a proof, and not a measurement: nothing was measured on the wireless link, "
        "what is seen is who listens and not who sends, and the listening socket is not tied "
        "to a participant. Wireless is what the kernel says of the interface "
        "(/sys/class/net/<interface>/wireless or phy80211); the sockets are those of "
        "/proc/net/udp, and /proc/net/udp6 for a participant that announces a UDPv6 locator. "
        "A socket bound to every address is not counted when /proc/net/igmp (igmp6) lists "
        "every wireless interface and none of them has joined the group; the table names no "
        "socket, so with the tool's own participants in the group this changes nothing. "
        "Only participants of the tool's host and network "
        "namespace: the interfaces of another host are unknown, and a container with its own "
        "network sees a virtual interface, not the Wi-Fi behind it. Never said when the "
        "interfaces, /sys, /proc/net/udp or the tool's own sockets cannot be read. No "
        "interface is named.",
        "Nothing to fix if discovery works; otherwise ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST "
        "(Jazzy and later; ROS_LOCALHOST_ONLY=1 on Humble) keeps discovery on this host, "
        "ROS_STATIC_PEERS adds the other hosts to it, and a Discovery Server or "
        "ROS2_EASY_MODE=<ip> (Kilted and later) uses no multicast.",
        Severity::Info}},
    {"discovery-traffic-dominant", {
        "With --stats, the participants sent more metatraffic (discovery: SPDP, EDP, "
        "liveliness, type lookup) than everything else together during the observation, and "
        "10 kB/s of it or more: the 'metatraffic' and 'other' of the discovery line. What "
        "they sent to this tool is on neither side. 'other' is the user data and more (the "
        "statistics the tool asks for, destinations that cannot be told), so discovery is "
        "rather more of the traffic than less. The 10 kB/s are meant to keep a small idle system "
        "silent, on which metatraffic is always most of the traffic; they are a choice above what "
        "two demo nodes were seen to send (at most 7.76 kB/s, see 'When discovery is the load' in "
        "docs/pitfalls.md), not a measured limit. It is not said when a number is a lower "
        "bound ('at least'). It says what the traffic is made of, not that something is "
        "wrong: 12 processes that published once in 20 s had it one second after their start "
        "and still more than a minute later, on Jazzy and on Lyrical, and the same 12 "
        "publishing at 10 Hz, with about as much metatraffic, did not (see docs/pitfalls.md). "
        "A system that sends little data by design keeps the code and can be fine.",
        "Nothing to fix when the nodes send little data by design: the code stays as long as "
        "they do. If more data was expected, look for what does not arrive. For less "
        "discovery, have fewer participants (compose nodes into one process) or use a "
        "Discovery Server (ROS_DISCOVERY_SERVER=<ip>:<port> on every node); measure again.",
        Severity::Info}},
  };
  return m;
}
}  // namespace

std::string explain(const std::string & code)
{
  const auto & m = explanations();
  auto it = m.find(code);
  return it == m.end() ? std::string("(no description)") : it->second.description;
}

std::optional<std::string> remedy(const std::string & code)
{
  const auto & m = explanations();
  auto it = m.find(code);
  return it == m.end() ? std::nullopt : it->second.remedy;
}

std::vector<std::string> known_codes()
{
  std::vector<std::string> out;
  for (const auto & kv : explanations()) {
    out.push_back(kv.first);
  }
  return out;
}

bool is_snapshot_code(const std::string & code)
{
  static const std::set<std::string> codes{
    "discovery-multicast-over-wifi", "discovery-participants-high",
    "discovery-traffic-dominant",
    "host-counters-unreadable", "interface-whitelist-unknown", "ip-reassembly-failed",
    "multicast-unavailable", "rtps-sent-absent", "shm-nearly-full", "shm-not-visible",
    "shm-stale-files",
    "socket-buffer-too-small", "stats-samples-lost", "udp-fragmentation-heavy",
    "udp-receive-buffer-overflow"};
  return codes.count(code) > 0;
}

Severity severity(const std::string & code)
{
  const auto & m = explanations();
  auto it = m.find(code);
  return it == m.end() ? Severity::Info : it->second.severity;
}

std::string to_string(Severity severity)
{
  switch (severity) {
    case Severity::Error: return "error";
    case Severity::Warning: return "warning";
    default: return "info";
  }
}

std::optional<Severity> DoctorReport::worst() const
{
  // problems are sorted by severity, the worst first
  if (problems.empty()) {return std::nullopt;}
  return problems.front().severity;
}

int DoctorReport::exit_code() const
{
  const auto w = worst();
  return !w ? 0 : *w == Severity::Error ? 2 : *w == Severity::Warning ? 1 : 0;
}

bool contradicted_by_delivery(const Verdict & v, const std::string & code)
{
  const auto delivered = [&v](const char * proof) {
      const auto has = [proof](const std::vector<std::string> & codes) {
          return std::find(codes.begin(), codes.end(), proof) != codes.end();
        };
      return has(v.reasons) || has(v.warnings);
    };
  if (code.compare(0, 16, "qos-incompatible") == 0) {
    return code != "qos-incompatible-but-delivered" &&
           delivered("qos-incompatible-but-delivered");
  }
  if (code == "type-name-mismatch" || code == "type-information-mismatch" ||
    code == "type-hash-mismatch")
  {
    return delivered("type-name-mismatch-but-delivered") ||
           delivered("type-information-mismatch-but-delivered");
  }
  return code == "shm-ipc-namespace-split" && delivered("shm-ipc-namespace-split-but-delivered");
}

std::set<std::string> doctor_codes(const Verdict & v)
{
  // A delivery proof overrides the error it contradicts: the pair does communicate, and
  // the *-but-delivered warning says the rules were wrong for it.
  std::set<std::string> codes;
  for (const auto * list : {&v.reasons, &v.warnings}) {
    for (const auto & c : *list) {
      if (!contradicted_by_delivery(v, c)) {codes.insert(c);}
    }
  }
  auto starts_with = [](const std::string & c, const std::string & prefix) {
      return c.compare(0, prefix.size(), prefix) == 0;
    };
  // One cause, two codes: the policy that does not match says more than the general
  // qos-incompatible, and the REP-2011 hash names the cause in ROS 2 terms where the
  // TypeInformation of Fast DDS 3.x says the same of the same definitions.
  if (std::any_of(
      codes.begin(), codes.end(), [&](const std::string & c) {
        return starts_with(c, "qos-incompatible-") && c != "qos-incompatible-but-delivered";
      }))
  {
    codes.erase("qos-incompatible");
  }
  if (codes.count("type-hash-mismatch")) {
    codes.erase("type-information-mismatch");
  }
  // The type is a cause that no data-sharing setting changes.
  if (codes.count("type-unbounded")) {
    codes.erase("datasharing-disabled-writer");
    codes.erase("datasharing-disabled-reader");
  }
  return codes;
}

std::string statistics_environment()
{
  return kStatsEnv;
}

DoctorReport doctor_report(const Snapshot & snap, bool stats)
{
  DoctorReport report;
  report.stats = stats;
  report.topics = snap.topics.size();
  struct Acc
  {
    size_t pairs{0};
    std::set<std::string> topics;
  };
  std::map<std::string, Acc> by_code;
  for (const auto & t : snap.topics) {
    for (const auto & p : t.pairs) {
      ++report.pairs;
      const auto codes = doctor_codes(p.verdict);
      bool info = false;
      for (const auto & c : codes) {
        auto & acc = by_code[c];
        ++acc.pairs;
        acc.topics.insert(t.display_topic);
        info = info || severity(c) == Severity::Info;
      }
      if (info) {++report.info_pairs;}
    }
    for (const auto & c : t.unmatched_reasons) {
      by_code[c].topics.insert(t.display_topic);
    }
  }
  // the document-level warnings: shared memory and kernel counters of this
  // environment, statistics losses, the discovery load
  static const std::vector<std::string> none;
  for (const auto * warnings : {&snap.shm.warnings, &snap.host.warnings, &snap.stats.warnings,
      snap.discovery_load ? &snap.discovery_load->warnings : &none})
  {
    for (const auto & c : *warnings) {
      by_code[c];
    }
  }
  for (auto & kv : by_code) {
    DoctorProblem problem;
    problem.code = kv.first;
    problem.severity = severity(kv.first);
    problem.pairs = kv.second.pairs;
    problem.topics.assign(kv.second.topics.begin(), kv.second.topics.end());
    problem.overflow = overflow_detail(kv.first, snap.host);
    report.problems.push_back(std::move(problem));
  }
  auto key = [](const DoctorProblem & p) {
      return std::make_tuple(
        -static_cast<int>(p.severity), -static_cast<int64_t>(p.pairs),
        -static_cast<int64_t>(p.topics.size()), p.code);
    };
  std::sort(
    report.problems.begin(), report.problems.end(),
    [&key](const DoctorProblem & a, const DoctorProblem & b) {return key(a) < key(b);});
  return report;
}

}  // namespace fastdds_transport_viz

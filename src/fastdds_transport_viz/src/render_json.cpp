// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <cmath>
#include <set>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/render.hpp"

#include "decision_rules_json.hpp"
#include "overflow_json.hpp"

namespace fastdds_transport_viz
{

namespace
{
using json = nlohmann::json;

json locator_json(const Locator & l)
{
  return {{"kind", to_string(l.kind)}, {"address", l.address}, {"port", l.port}};
}

json locators_json(const std::vector<Locator> & ls)
{
  json arr = json::array();
  for (const auto & l : ls) {
    arr.push_back(locator_json(l));
  }
  return arr;
}

/// The locator the verdict selected, or null when none was (a DATA_SHARING or NONE
/// verdict, or Fast DDS < 2.10 hiding a same-host peer's locators).
json selected_locator_json(const Verdict & v)
{
  if (v.locator.kind == LocatorKind::Invalid) {
    return json(nullptr);
  }
  json l = locator_json(v.locator);
  l["multicast"] = v.locator_multicast;
  return l;
}

json measured_locators_json(const std::vector<MeasuredLocator> & ls)
{
  json arr = json::array();
  for (const auto & ml : ls) {
    json l = locator_json(ml.locator);
    l["packets"] = ml.packets;
    l["bytes"] = ml.bytes;
    arr.push_back(l);
  }
  return arr;
}

json endpoint_json(const Snapshot & snap, const Endpoint & e, const RenderOptions & opt)
{
  json j{
    {"guid", e.guid},
    {"participant_guid_prefix", e.participant_guid_prefix},
    {"host_id", host_id_hex(e.host_id)},
    {"host", host_label(snap, e, opt)},
    {"node", e.node_name},
    {"host_name", e.host_name},
    {"process", e.process},
    {"dds_topic", e.dds_topic},
    {"dds_type", e.dds_type},
    {"ros_topic", e.ros_topic},
    {"ros_type", e.ros_type},
    {"type_hash", e.type_hash},
    {"type_bounded", e.type_bounded ? json(*e.type_bounded) : json(nullptr)},
    {"type_unbounded_members", e.type_unbounded_members},
    {"type_information_hash", e.type_information_hash},
    {"type_information_minimal_hash", e.type_information_minimal_hash},
    {"unicast_locators", locators_json(e.unicast)},
    {"multicast_locators", locators_json(e.multicast)},
    {"datasharing_history_bytes", e.datasharing_history_available ?
      json(e.datasharing_history_bytes) : json(nullptr)},
    {"datasharing_segment_visibility", to_string(e.datasharing_segment_visibility)},
    {"qos", {
        {"reliability", e.qos.reliability},
        {"durability", e.qos.durability},
        {"data_sharing", to_string(e.qos.data_sharing)},
        {"data_sharing_domain_ids", e.qos.data_sharing_domains},
        {"deadline_s", std::isinf(e.qos.deadline_s) ? json(nullptr) : json(e.qos.deadline_s)},
        {"liveliness", e.qos.liveliness},
        {"liveliness_lease_s",
          std::isinf(e.qos.liveliness_lease_s) ? json(nullptr) : json(e.qos.liveliness_lease_s)},
        {"ownership", e.qos.ownership},
        {"partitions", e.qos.partitions},
      }},
  };
  if (!e.buffer_parent_guid.empty()) {
    j["buffer_parent_guid"] = e.buffer_parent_guid;
  }
  return j;
}
}  // namespace

namespace
{
/// Packets sent (#253).
json sent_traffic_json(const SentTraffic & t)
{
  json out;
  out["packets"] = t.packets;
  out["bytes"] = t.bytes;
  out["bytes_total"] = t.bytes_total;
  return out;
}

json discovery_traffic_json(const DiscoveryTraffic & t)
{
  json out;
  out["multicast"] = sent_traffic_json(t.multicast);
  out["unicast"] = sent_traffic_json(t.unicast);
  out["to_tool"] = sent_traffic_json(t.to_tool);
  out["other"] = sent_traffic_json(t.other);
  return out;
}

/// `discovery_load` (#253). null is not knowable (hosts, processes) or not measured (traffic).
json discovery_load_json(const DiscoveryLoad & d)
{
  const auto number = [](const std::optional<size_t> & n) {
      return n ? json(*n) : json(nullptr);
    };
  json out;
  out["participants"] = d.participants;
  out["own_participants"] = d.own_participants;
  out["hosts"] = number(d.hosts);
  out["processes"] = number(d.processes);
  out["per_host"] = json::array();
  for (const auto & h : d.per_host) {
    json host;
    host["host_id"] = host_id_hex(h.host_id);
    host["participants"] = h.participants;
    host["processes"] = number(h.processes);
    host["endpoints"] = h.endpoints;
    out["per_host"].push_back(std::move(host));
  }
  out["protocols"] = json::object();
  for (const auto & kv : d.protocols) {
    out["protocols"][kv.first] = kv.second;
  }
  out["endpoints"] = d.endpoints;
  out["max_endpoints_per_participant"] = d.max_endpoints_per_participant;
  out["participant_pairs"] = d.participant_pairs;
  out["traffic"] = nullptr;
  if (d.traffic) {
    json traffic = discovery_traffic_json(d.traffic->sent);
    traffic["window_s"] = d.traffic->window_s;
    traffic["participants_reporting"] = d.traffic->participants_reporting;
    traffic["lower_bound"] = d.traffic->lower_bound;
    out["traffic"] = std::move(traffic);
  }
  out["warnings"] = d.warnings;
  return out;
}

/// Kernel counters of the tool's network namespace (#252); null is unknown, never 0.
json host_json(const HostCounters & h)
{
  const auto number = [](const std::optional<uint64_t> & n) {
      return n ? json(*n) : json(nullptr);
    };
  json out;
  out["window_s"] = h.window_s;
  out["sysctl"] = json::object();
  out["sysctl"]["rmem_max"] = number(h.rmem_max);
  out["sysctl"]["rmem_default"] = number(h.rmem_default);
  out["sysctl"]["wmem_max"] = number(h.wmem_max);
  out["sysctl"]["wmem_default"] = number(h.wmem_default);
  for (const auto * u : {&h.udp, &h.udp6}) {
    json section;
    section["rcvbuf_errors"] = number(u->rcvbuf_errors);
    section["sndbuf_errors"] = number(u->sndbuf_errors);
    out[u == &h.udp ? "udp" : "udp6"] = std::move(section);
  }
  for (const auto * i : {&h.ip, &h.ip6}) {
    json section;
    section["reasm_reqds"] = number(i->reasm_reqds);
    section["reasm_fails"] = number(i->reasm_fails);
    section["frag_creates"] = number(i->frag_creates);
    out[i == &h.ip ? "ip" : "ip6"] = std::move(section);
  }
  out["overflows"] = overflows_json(h.overflows);
  out["participants_checked"] = h.participants_checked;
  out["participants_unchecked"] = h.participants_unchecked;
  out["other_host_participants"] = h.other_host_participants;
  out["profile"] = nullptr;
  if (h.profile) {
    out["profile"] = {
      {"receive_buffer_bytes", number(h.profile->receive_buffer_bytes)},
      {"send_buffer_bytes", number(h.profile->send_buffer_bytes)},
      {"max_message_bytes", number(h.profile->max_message_bytes)},
      {"shm_segment_bytes", number(h.profile->shm_segment_bytes)},
      {"whitelist_entries", number(h.profile->whitelist_entries)},
      {"whitelist_unknown", nullptr}};
    if (h.profile->whitelist_unknown) {
      // an interface name is never written: only its position
      json unknown = json::array();
      for (const auto & e : *h.profile->whitelist_unknown) {
        unknown.push_back(
          {{"position", e.position},
            {"address", e.address.empty() ? json(nullptr) : json(e.address)}});
      }
      out["profile"]["whitelist_unknown"] = std::move(unknown);
    }
  }
  // null when the interfaces could not be listed; they are counted, never named
  out["multicast_interfaces"] = number(h.multicast_interfaces);
  // null without --stats; the route's interface is never named, only its MTU
  out["fragmentation"] = nullptr;
  if (h.fragmentation) {
    json rows = json::array();
    for (const auto & f : *h.fragmentation) {
      rows.push_back(
        {{"writer_guid", f.writer_guid}, {"reader_guid", f.reader_guid}, {"mtu", f.mtu},
          {"sample_bytes", f.sample_bytes}, {"ip_fragments", f.ip_fragments}});
    }
    out["fragmentation"] = std::move(rows);
  }
  out["warnings"] = h.warnings;
  return out;
}
}  // namespace

std::string render_json(const Snapshot & snap, const RenderOptions & opt)
{
  json root;
  root["schema_version"] = 1;
  root["domain"] = snap.domain;
  root["observed_at"] = snap.observed_at;
  // a key of its own, so schema_version stays 1 and a document of before #319 renders as it did
  if (snap.observed_at_ns) {root["observed_at_ns"] = *snap.observed_at_ns;}
  root["observation_seconds"] = snap.observation_seconds;
  root["local_host_id"] = host_id_hex(snap.local_host_id);
  // How complete the observation behind this document is (#133): `complete` is null when
  // no live participant announced its endpoints in ros_discovery_info. `stopped_on` is empty
  // only when there was no observation - `transport_viz diff` rendering documents whose own
  // `discovery` is absent - and then there is nothing to say.
  if (!snap.discovery.stopped_on.empty()) {
    root["discovery"] = {
      {"complete",
        snap.discovery.complete.has_value() ? json(*snap.discovery.complete) : json(nullptr)},
      {"stopped_on", snap.discovery.stopped_on},
      {"events", snap.discovery.events},
      {"endpoints", snap.discovery.endpoints},
      {"announced_not_discovered", snap.discovery.announced_not_discovered},
      // live participants none of whose endpoints was discovered (#405)
      {"participants_without_endpoints", snap.discovery.participants_without_endpoints},
      // the floor of the quiet stop: 3.5 for a one-shot run, 0 with --watch (#405, #433)
      {"min_observation_seconds", snap.discovery.min_observation_seconds},
      // how the tool itself took part in discovery (#86): SIMPLE, CLIENT or SUPER_CLIENT,
      // and the servers ROS_DISCOVERY_SERVER / ROS2_EASY_MODE named
      {"observer_protocol", snap.discovery.observer_protocol},
      {"discovery_servers", locators_json(snap.discovery.discovery_servers)},
      {"discovery_server_env", snap.discovery.discovery_server_env},
      {"easy_mode", snap.discovery.easy_mode},
    };
  }

  json topics = json::array();
  for (const auto & t : snap.topics) {
    json tj;
    tj["topic"] = t.display_topic;
    tj["dds_topic"] = t.dds_topic;
    tj["type"] = t.display_type;
    tj["is_ros_topic"] = t.is_ros_topic;
    // What this topic is in ROS terms, and the group it belongs to (#84). The raw rq/rr
    // topics stay entries of their own: the table collapses rows, the document loses nothing.
    tj["kind"] = to_string(t.kind);
    tj["group"] = t.group;
    tj["direction"] = to_string(t.direction);
    tj["unmatched_reasons"] = t.unmatched_reasons;
    // #137: PUBLICATION_THROUGHPUT was not a rate and is no longer subscribed; the key
    // stays, fixed to null, so documents keep their shape and schema_version stays 1
    tj["throughput_bytes_per_s"] = json(nullptr);
    // slowest pair's mean
    tj["latency_s"] = t.latency_available ? json(t.latency) : json(nullptr);
    tj["lost_packets"] = t.lost_available ? json(t.lost_packets) : json(nullptr);
    tj["resent_datas"] = t.reliability_available ? json(t.resent) : json(nullptr);
    json writers = json::array();
    for (const auto * w : t.writers) {
      writers.push_back(endpoint_json(snap, *w, opt));
    }
    json readers = json::array();
    for (const auto * r : t.readers) {
      readers.push_back(endpoint_json(snap, *r, opt));
    }
    tj["writers"] = writers;
    tj["readers"] = readers;
    json pairs = json::array();
    for (const auto & p : t.pairs) {
      pairs.push_back(
        {
          {"writer_guid", p.writer->guid},
          {"reader_guid", p.reader->guid},
          {"writer_node", p.writer->node_name},
          {"reader_node", p.reader->node_name},
          {"writer_host", host_label(snap, *p.writer, opt)},
          {"reader_host", host_label(snap, *p.reader, opt)},
          {"transport", to_string(p.verdict.transport)},
          {"locator", selected_locator_json(p.verdict)},
          {"confidence", to_string(p.verdict.confidence)},
          {"reasons", p.verdict.reasons},
          {"warnings", p.verdict.warnings},
          // what doctor counts for this pair (#256): reasons and warnings, each once, without
          // the ones a more telling code of the same pair stands for
          {"problem_codes", doctor_codes(p.verdict)},
          {"measured", {
              {"available", p.measured.available},
              {"transports", [&]() {
                  json arr = json::array();
                  for (auto t : p.measured.transports) {
                    arr.push_back(to_string(t));
                  }
                  return arr;
                }()},
              {"locators", measured_locators_json(p.measured.locators)},
              {"packets", p.measured.packets},
              {"bytes", p.measured.bytes},
              {"packets_total", p.measured.packets_total},
              {"bytes_total", p.measured.bytes_total},
              {"throughput_bytes_per_s", json(nullptr)},   // #137: removed, fixed to null
              {"latency_s", p.measured.latency_available ? json{
                  {"mean", p.measured.latency.mean()}, {"min", p.measured.latency.min},
                  {"max", p.measured.latency.max}, {"last", p.measured.latency.last},
                  {"samples", p.measured.latency.samples}} : json(nullptr)},
              {"reliability", p.measured.reliability.available ? json{
                  {"lost_packets", p.measured.reliability.lost_available ?
                    json(p.measured.reliability.lost_packets) : json(nullptr)},
                  {"resent_datas", p.measured.reliability.resent},
                  {"heartbeats", p.measured.reliability.heartbeats},
                  {"gaps", p.measured.reliability.gaps},
                  {"acknacks", p.measured.reliability.acknacks},
                  {"nackfrags", p.measured.reliability.nackfrags}} : json(nullptr)},
              {"delivered", p.measured.delivered},
              {"delivered_samples", p.measured.delivered_samples},
              // #143: samples per second inside the rate window, null below two samples
              {"delivered_per_s", p.measured.rate_available ?
                json(p.measured.delivered_per_s) : json(nullptr)},
              {"delivered_per_s_lower_bound", p.measured.rate_lower_bound},
              {"delivered_per_s_window_s", p.measured.rate_window_s > 0.0 ?
                p.measured.rate_window_s : snap.observation_seconds},
              {"data_submessages", p.measured.data_count_available ?
                json(p.measured.data_submessages) : json(nullptr)},
            }},
        });
    }
    tj["pairs"] = pairs;
    topics.push_back(tj);
  }
  root["topics"] = topics;

  // Every discovered participant with the inputs of the SHM split verdicts (#125): the
  // ports it announces, what their locks say here and how many participants announce
  // each number. Absent when nothing was discovered (a `diff` of old documents).
  if (!snap.participants.empty()) {
    json participants = json::array();
    for (const auto & p : snap.participants) {
      json ports = json::array();
      for (const auto & sp : p.shm_ports) {
        json port;
        port["port"] = sp.port;
        port["lock"] = to_string(sp.lock);
        port["announced_by"] = sp.announced_by;
        port["proof"] = sp.proof;
        if (sp.held_twice) {port["held_twice"] = true;}   // #616: only when it is
        ports.push_back(port);
      }
      json entry;
      entry["guid_prefix"] = p.guid_prefix;
      entry["host_id"] = host_id_hex(p.host_id);
      entry["host"] = host_label(snap, p.host_id, p.host_name, opt);
      entry["host_name"] = p.host_name;
      entry["own"] = p.own;
      // what the participant announced about discovery (#86): PARTICIPANT_TYPE verbatim
      // ("" when absent; Fast DDS 3.6 announces a CLIENT as SUPER_CLIENT), its name and
      // vendor, its metatraffic unicast locators, and the server it is a client of when
      // that can be told (a single SERVER, or the Easy Mode server of its host) - null
      // otherwise, the client's own list is not on the wire
      entry["discovery_protocol"] = p.discovery_protocol;
      entry["name"] = p.name;
      entry["vendor"] = p.vendor;
      entry["metatraffic_locators"] = locators_json(p.metatraffic_locators);
      entry["discovery_server"] =
        p.discovery_server.has_value() ? json(*p.discovery_server) : json(nullptr);
      // #253: absent in a document read back from before the keys
      if (p.endpoints) {
        entry["endpoints"] = json::object();
        entry["endpoints"]["writers"] = p.endpoints->writers;
        entry["endpoints"]["readers"] = p.endpoints->readers;
        entry["metatraffic_multicast_locators"] = locators_json(p.metatraffic_multicast_locators);
        entry["discovery_traffic"] =
          p.discovery_traffic ? discovery_traffic_json(*p.discovery_traffic) : json(nullptr);
      }
      entry["shm_visibility"] = to_string(p.shm_visibility);
      entry["shm_ports"] = ports;
      participants.push_back(entry);
    }
    root["participants"] = participants;
  }

  // Descriptions for every reason / warning code that appears in this document,
  // so that front-ends never have to duplicate the texts.
  std::set<std::string> codes;
  for (const auto & t : snap.topics) {
    for (const auto & r : t.unmatched_reasons) {
      codes.insert(r);
    }
    for (const auto & p : t.pairs) {
      for (const auto & r : p.verdict.reasons) {
        codes.insert(r);
      }
      for (const auto & w : p.verdict.warnings) {
        codes.insert(w);
      }
    }
  }
  for (const auto & w : snap.shm.warnings) {
    codes.insert(w);
  }
  for (const auto & w : snap.host.warnings) {
    codes.insert(w);
  }
  for (const auto & w : snap.stats.warnings) {
    codes.insert(w);
  }
  if (snap.discovery_load) {
    codes.insert(snap.discovery_load->warnings.begin(), snap.discovery_load->warnings.end());
  }
  json descriptions = json::object();
  json remedies = json::object();   // same keys; null where there is nothing to change
  json severities = json::object();   // same keys, as doctor rates them (#256)
  for (const auto & c : codes) {
    descriptions[c] = explain(c);
    auto r = remedy(c);
    remedies[c] = r ? json(*r) : json(nullptr);
    severities[c] = to_string(severity(c));
  }
  root["reason_code_descriptions"] = descriptions;
  root["reason_code_remedies"] = remedies;
  root["reason_code_severities"] = severities;
  if (snap.decision_rules_current) {
    root["decision_rules"] = decision_rules_json(decision_rules());
  }

  if (snap.has_changes) {
    auto key_json = [](const PairKey & k) {
        return json{
        {"topic", k.topic}, {"writer_guid", k.writer_guid}, {"reader_guid", k.reader_guid},
        {"writer_node", k.writer_node}, {"reader_node", k.reader_node}};
      };
    auto state_json = [](const PairState & st) {
        json measured = json::array();
        for (auto t : st.measured) {
          measured.push_back(to_string(t));
        }
        return json{
        {"transport", to_string(st.transport)}, {"confidence", to_string(st.confidence)},
        {"measured", measured},
        {"locator", st.locator.kind == LocatorKind::Invalid ?
          json(nullptr) : locator_json(st.locator)},
        {"measured_locators", locators_json(st.measured_locators)},
        {"warnings", st.warnings}};
      };
    json changes;
    changes["key"] = to_string(snap.changes.key);
    if (snap.changes.before) {
      changes["before"] = {
        {"observed_at", snap.changes.before->observed_at},
        {"domain", snap.changes.before->domain}};
    }
    changes["added_pairs"] = json::array();
    for (const auto & k : snap.changes.added) {
      changes["added_pairs"].push_back(key_json(k));
    }
    changes["removed_pairs"] = json::array();
    for (const auto & k : snap.changes.removed) {
      changes["removed_pairs"].push_back(key_json(k));
    }
    changes["changed_pairs"] = json::array();
    for (const auto & c : snap.changes.changed) {
      json cj = key_json(c.key);
      cj["from"] = state_json(c.from);
      // the pair's identity in the before frame: differs from the key's with `--key node`
      cj["from"]["writer_guid"] = c.before_key.writer_guid;
      cj["from"]["reader_guid"] = c.before_key.reader_guid;
      cj["to"] = state_json(c.to);
      changes["changed_pairs"].push_back(cj);
    }
    root["changes"] = changes;
  }

  json stats;
  stats["enabled"] = snap.stats.enabled;
  stats["samples"] = snap.stats.samples;
  {
    json dc = json::object();
    for (const auto & kv : snap.stats.data_count) {
      dc[kv.first] = {
        {"first", kv.second.first}, {"last", kv.second.last}, {"samples", kv.second.samples}};
    }
    stats["data_count"] = dc;   // writer guid -> cumulative DATA_COUNT at first/last sample
    stats["throughput"] = json::object();   // #137: always empty, no longer subscribed
  }
  stats["participants_with_stats"] = snap.stats.participants_with_stats;
  {
    // statistics writers seen in discovery (participant prefix, topic): tells whether a
    // node has statistics enabled even before any sample arrives
    json sw = json::array();
    for (const auto & kv : snap.stats.statistics_writers) {
      sw.push_back({{"participant_guid_prefix", kv.first}, {"topic", kv.second}});
    }
    stats["statistics_writers"] = sw;
  }
  json physical = json::object();
  for (const auto & kv : snap.stats.physical) {
    physical[kv.first] = {{"host", kv.second.host}, {"user", kv.second.user},
      {"process", kv.second.process}};
  }
  stats["physical"] = physical;
  json traffic = json::array();
  for (const auto & t : snap.stats.traffic) {
    traffic.push_back(
      {{"src_participant_guid_prefix", t.src_participant_prefix},
        {"dst_locator",
          {{"kind", to_string(t.dst.kind)}, {"address", t.dst.address}, {"port", t.dst.port}}},
        {"packets", t.packets}, {"bytes", t.bytes},
        {"packets_first", t.packets_first}, {"bytes_first", t.bytes_first}});
  }
  stats["traffic"] = traffic;
  json lost = json::array();
  for (const auto & t : snap.stats.lost) {
    lost.push_back(
      {{"reporter_participant_guid_prefix", t.reporter_participant_prefix},
        {"src_participant_guid_prefix", t.src_participant_prefix},
        {"dst_locator",
          {{"kind", to_string(t.dst.kind)}, {"address", t.dst.address}, {"port", t.dst.port}}},
        {"packets", t.packets}, {"bytes", t.bytes},
        {"packets_first", t.packets_first}, {"bytes_first", t.bytes_first}});
  }
  // RTPS_LOST: what the reporter missed from src, per its own locator src addressed
  stats["lost"] = lost;
  // What never reached the tool itself (#134) - not to be confused with "lost" above, which
  // is what the observed system lost. Cumulative, and always written so that a document
  // without --stats has the same shape.
  stats["samples_lost"] = snap.stats.samples_lost;
  stats["samples_lost_at_start"] = snap.stats.samples_lost_at_start;
  stats["samples_rejected"] = snap.stats.samples_rejected;
  // Writers, not samples: what never matched never published anything to count (#141).
  stats["writers_incompatible_qos"] = snap.stats.writers_incompatible_qos;
  // The settle rule of a --stats one-shot (#168): RTPS_SENT writers the reader matched, those
  // heard from, and when the run stopped on that (null: it hit --timeout first, or --watch).
  stats["writers_announced"] = snap.stats.writers_announced;
  stats["writers_heard"] = snap.stats.writers_heard;
  stats["measured_instances"] = snap.stats.measured_instances;
  // Pairs whose two ends are in different processes (#201): 0 means nothing can be measured.
  stats["measurable_pairs"] = snap.stats.measurable_pairs;
  stats["settled"] = snap.stats.settled;
  if (snap.stats.settled_at_s >= 0.0) {
    stats["settled_at_s"] = snap.stats.settled_at_s;
  } else {
    stats["settled_at_s"] = nullptr;
  }
  // Part of samples_lost, named apart because it costs no measurement (#141).
  stats["samples_lost_latency"] = snap.stats.samples_lost_latency;
  // The lost measurements themselves, which is what stats-samples-lost is about (#147).
  stats["pairs_delivered"] = snap.stats.pairs_delivered;
  stats["pairs_delivered_unmeasured"] = snap.stats.pairs_delivered_unmeasured;
  stats["pairs_delivered_absent"] = snap.stats.pairs_delivered_absent;
  stats["warnings"] = snap.stats.warnings;
  root["stats"] = stats;

  // Shared memory of the environment the tool runs in (see docs/how-it-works.md).
  json shm;
  shm["available"] = snap.shm.available;
  shm["path"] = snap.shm.path;
  if (snap.shm.available) {
    shm["total_bytes"] = snap.shm.total_bytes;
    shm["used_bytes"] = snap.shm.used_bytes;
    shm["free_bytes"] = snap.shm.free_bytes;
    shm["fastdds_bytes"] = snap.shm.fastdds_bytes;
    shm["segments"] = snap.shm.segments;
    shm["stale_segments"] = snap.shm.stale_segments;
    shm["ports"] = snap.shm.ports;
    shm["stale_ports"] = snap.shm.stale_ports;
    shm["datasharing_histories"] = snap.shm.datasharing_histories;
    shm["datasharing_unmatched"] = snap.shm.datasharing_unmatched;
    shm["datasharing_notifications"] = snap.shm.datasharing_notifications;
    shm["checked_ports"] = snap.shm.checked_ports;
    shm["missing_ports"] = snap.shm.missing_ports;
    shm["unknown_ports"] = snap.shm.unknown_ports;
    shm["other_host_participants"] = snap.shm.other_host_participants;
    shm["nodes_visible"] = snap.shm.nodes_visible;
  }
  shm["warnings"] = snap.shm.warnings;
  root["shm"] = shm;
  if (snap.host.present) {root["host"] = host_json(snap.host);}
  if (snap.discovery_load) {root["discovery_load"] = discovery_load_json(*snap.discovery_load);}
  return (opt.compact ? root.dump() : root.dump(2)) + "\n";
}

std::string render_doctor_json(const DoctorReport & report)
{
  json root;
  root["doctor_version"] = 1;
  const auto worst = report.worst();
  root["worst"] = worst ? to_string(*worst) : "none";
  root["pairs"] = report.pairs;
  root["topics"] = report.topics;
  root["stats"] = report.stats;
  json problems = json::array();
  for (const auto & p : report.problems) {
    json problem;
    problem["code"] = p.code;
    problem["severity"] = to_string(p.severity);
    problem["description"] = explain(p.code);
    const auto r = remedy(p.code);
    problem["remedy"] = r ? json(*r) : json(nullptr);
    problem["pairs"] = p.pairs;
    problem["topics"] = p.topics;
    if (p.overflow) {
      problem["overflows"] = overflows_json(p.overflow->overflows);
      problem["window_s"] = p.overflow->window_s;
    }
    problems.push_back(std::move(problem));
  }
  root["problems"] = std::move(problems);
  // a name off the wire need not be UTF-8
  return root.dump(2, ' ', false, json::error_handler_t::replace) + "\n";
}

std::string render_check_json(const CheckReport & report)
{
  json root;
  root["check_version"] = 1;
  root["domain_id"] = report.domain;
  root["ok"] = report.ok();
  root["rules_total"] = report.rules;
  root["discovery_complete"] =
    report.discovery_complete ? json(*report.discovery_complete) : json(nullptr);
  root["pairs"] = report.pairs;
  json violations = json::array();
  for (const auto & v : report.violations) {
    const auto pair_field = [&v](const std::string & s) {
        return v.has_pair ? json(s) : json(nullptr);
      };
    json entry = json::object();
    entry["rule"] = v.rule;
    entry["kind"] = v.kind;
    entry["topic"] = v.topic.empty() ? json(nullptr) : json(v.topic);
    entry["writer_node"] = pair_field(v.writer_node);
    entry["reader_node"] = pair_field(v.reader_node);
    entry["writer_guid"] = pair_field(v.writer_guid);
    entry["reader_guid"] = pair_field(v.reader_guid);
    entry["expected"] = v.expected;
    entry["actual"] = v.actual;
    violations.push_back(std::move(entry));
  }
  root["violations"] = std::move(violations);
  return root.dump(2) + "\n";
}

}  // namespace fastdds_transport_viz

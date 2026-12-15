// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
#include "fastdds_transport_viz/whatif.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

#include "fastdds_transport_viz/decision.hpp"

namespace fastdds_transport_viz
{

namespace
{

std::string upper(std::string s)
{
  std::transform(
    s.begin(), s.end(), s.begin(), [](unsigned char c) {
      return static_cast<char>(std::toupper(c));
    });
  return s;
}

[[noreturn]] void fail(const std::string & text, const std::string & what)
{
  throw WhatIfError("--set " + text + ": " + what);
}

/// The key and the value of a setting; `text` is the whole of it, for the messages.
void parse_key_value(
  const std::string & key, const std::string & value, const std::string & text, Setting & out)
{
  const std::string v = upper(value);
  if (key == "reliability") {
    if (v != "RELIABLE" && v != "BEST_EFFORT") {fail(text, "expected RELIABLE or BEST_EFFORT");}
    out.key = Setting::Key::Reliability;
    out.value = v;
  } else if (key == "durability") {
    if (v != "VOLATILE" && v != "TRANSIENT_LOCAL" && v != "TRANSIENT" && v != "PERSISTENT") {
      fail(text, "expected VOLATILE, TRANSIENT_LOCAL, TRANSIENT or PERSISTENT");
    }
    out.key = Setting::Key::Durability;
    out.value = v;
  } else if (key == "datasharing") {
    if (v == "AUTO" || v == "ON") {
      fail(
        text, "not simulated: whether Fast DDS enables data-sharing also depends on the type, "
        "the history size and the domain ids, which the document does not say (only off is)");
    }
    if (v != "OFF") {fail(text, "expected off");}
    out.key = Setting::Key::DataSharingOff;
  } else if (key == "builtin_transports") {
    static const std::set<std::string> others{
      "NONE", "DEFAULT", "DEFAULTV6", "SHM", "UDPV6", "LARGE_DATA", "LARGE_DATAV6", "P2P"};
    if (others.count(v)) {
      fail(
        text, "not simulated: it can add locators that nobody announced, and change who "
        "discovers whom (only UDPv4 is)");
    }
    if (v != "UDPV4") {fail(text, "expected UDPv4");}
    out.key = Setting::Key::BuiltinTransportsUdpv4;
  } else if (key == "ipc") {
    fail(
      text, "not simulated: in one IPC namespace the SHM ports that collide would be "
      "renumbered, to numbers the document does not say");
  } else if (key == "discovery_range") {
    fail(
      text, "not simulated: it changes who discovers whom, and the document does not say the "
      "present range");
  } else if (key == "move") {
    fail(
      text, "not simulated: the addresses and the ports on the other host are not in the "
      "document");
  } else {
    fail(text, "unknown key (reliability, durability, datasharing, builtin_transports)");
  }
}

bool announces(const Endpoint & e, LocatorKind kind)
{
  const auto is_kind = [kind](const Locator & l) {return l.kind == kind;};
  return std::any_of(e.unicast.begin(), e.unicast.end(), is_kind) ||
         std::any_of(e.multicast.begin(), e.multicast.end(), is_kind);
}

bool selected(const Endpoint & e, const Setting & s)
{
  if (s.writer && *s.writer != e.is_writer) {return false;}
  if (s.topic &&
    !std::regex_search(e.ros_topic.empty() ? e.dds_topic : e.ros_topic, *s.topic))
  {
    return false;
  }
  return !s.node || (!e.node_name.empty() && std::regex_search(e.node_name, *s.node));
}

void remove_shm(std::vector<Locator> & locators)
{
  locators.erase(
    std::remove_if(
      locators.begin(), locators.end(),
      [](const Locator & l) {return l.kind == LocatorKind::SHM;}),
    locators.end());
}

/// Fast DDS reads the setting per participant, and the locators that stay are the announced
/// ones, so every one of them must be known and come from the default transports.
void set_udpv4(Endpoint & e, const Setting & s)
{
  const std::string who = e.node_name.empty() ? e.participant_guid_prefix : e.node_name;
  if (!announces(e, LocatorKind::UDPv4)) {
    fail(
      s.text, who + " announces no UDPv4 locator in the document (hidden by Fast DDS < 2.10, "
      "or a participant with other transports): cannot tell what it would announce");
  }
  for (auto kind : {LocatorKind::UDPv6, LocatorKind::TCPv4, LocatorKind::TCPv6}) {
    if (announces(e, kind)) {
      fail(
        s.text, who + " announces a " + to_string(kind) + " locator in the document, which is "
        "not of the default transports: cannot tell whether it would stay");
    }
  }
  remove_shm(e.unicast);
  remove_shm(e.multicast);
  e.participant_shm_ports.clear();
  e.participant_shm_ports_held_twice.clear();
  e.participant_shm_visibility = ShmVisibility::Unprobed;
}

void set_endpoint(Endpoint & e, const Setting & s)
{
  switch (s.key) {
    case Setting::Key::Reliability:
      e.qos.reliability = s.value;
      break;
    case Setting::Key::Durability:
      e.qos.durability = s.value;
      break;
    case Setting::Key::DataSharingOff:
      e.qos.data_sharing = DataSharingKind::Off;
      e.qos.data_sharing_domains.clear();
      e.datasharing_segment_visibility = ShmVisibility::Unprobed;
      e.datasharing_history_available = false;
      e.datasharing_history_bytes = 0;
      break;
    case Setting::Key::BuiltinTransportsUdpv4:
      set_udpv4(e, s);
      break;
  }
}

bool contains(const std::vector<std::string> & codes, const char * code)
{
  return std::find(codes.begin(), codes.end(), code) != codes.end();
}

}  // namespace

Setting parse_setting(const std::string & text)
{
  Setting out;
  out.text = text;
  std::vector<std::string> parts;
  size_t start = 0;
  for (size_t at; (at = text.find('@', start)) != std::string::npos; start = at + 1) {
    parts.push_back(text.substr(start, at - start));
  }
  parts.push_back(text.substr(start));

  std::set<std::string> seen;
  for (size_t i = 0; i < parts.size(); ++i) {
    const auto eq = parts[i].find('=');
    const std::string key = parts[i].substr(0, eq);
    const std::string value = eq == std::string::npos ? "" : parts[i].substr(eq + 1);
    const bool selector = key == "topic" || key == "node" || key == "role";
    if (value.empty() || key.empty() || selector != (i > 0) || !seen.insert(key).second) {
      fail(text, "expected KEY=VALUE[@topic=REGEX][@node=REGEX][@role=writer|reader]");
    }
    if (i == 0) {
      parse_key_value(key, value, text, out);
    } else if (key == "role") {
      if (value != "writer" && value != "reader") {fail(text, "@role expects writer or reader");}
      out.writer = value == "writer";
    } else {
      try {
        (key == "topic" ? out.topic : out.node) = std::regex(value);
      } catch (const std::regex_error & e) {
        fail(text, "invalid regex '" + value + "': " + e.what());
      }
    }
  }
  if (out.key == Setting::Key::BuiltinTransportsUdpv4 && (out.topic || out.writer)) {
    fail(text, "a transport is set per participant: only @node= selects it");
  }
  return out;
}

void restore_decision_inputs(Snapshot & snap)
{
  std::map<std::string, const Participant *> by_prefix;
  for (const auto & p : snap.participants) {
    if (!p.own) {by_prefix[p.guid_prefix] = &p;}
  }
  bool hidden = false;
  for (const auto & t : snap.topics) {
    for (const auto & p : t.pairs) {
      hidden = hidden || contains(p.verdict.reasons, "same-host-locators-hidden") ||
        contains(p.verdict.reasons, "local-locators-hidden");
    }
  }
  for (auto & e : snap.endpoints) {
    const auto it = by_prefix.find(e.participant_guid_prefix);
    if (it != by_prefix.end()) {
      for (const auto & port : it->second->shm_ports) {
        e.participant_shm_ports.insert(port.port);
        if (port.held_twice) {e.participant_shm_ports_held_twice.insert(port.port);}
      }
      e.participant_shm_visibility = it->second->shm_visibility;
    }
    if (hidden) {e.same_host_locators_filtered = true;}
    e.on_tool_host = e.host_id == snap.local_host_id;
  }
}

size_t replay_mismatches(const Snapshot & snap, std::string & first)
{
  std::vector<TopicSummary> topics = snap.topics;
  repredict(topics);
  size_t count = 0;
  for (size_t t = 0; t < topics.size(); ++t) {
    for (size_t p = 0; p < topics[t].pairs.size(); ++p) {
      const Pair & stored = snap.topics[t].pairs[p];
      const Pair & now = topics[t].pairs[p];
      if (stored.verdict.transport == now.verdict.transport ||
        contains(stored.verdict.warnings, "datasharing-not-used"))
      {
        continue;
      }
      if (count++ == 0) {
        const auto name = [](const Endpoint & e) {
            return e.node_name.empty() ? e.guid : e.node_name;
          };
        first = topics[t].display_topic + " " + name(*now.writer) + " -> " + name(*now.reader) +
          ", stored " + to_string(stored.verdict.transport) + ", now " +
          to_string(now.verdict.transport);
      }
    }
  }
  return count;
}

void strip_measurements(Snapshot & snap)
{
  snap.stats = StatsData{};
  for (auto & t : snap.topics) {
    t.latency_available = t.reliability_available = t.lost_available = false;
    t.latency = 0.0;
    t.lost_packets = t.resent = 0;
    for (auto & p : t.pairs) {
      p.measured = Measurement{};
    }
  }
}

std::vector<SettingEffect> apply_settings(Snapshot & snap, const std::vector<Setting> & settings)
{
  std::vector<SettingEffect> out;
  for (const auto & s : settings) {
    const bool per_participant = s.key == Setting::Key::BuiltinTransportsUdpv4;
    std::set<std::string> prefixes;
    for (const auto & e : snap.endpoints) {
      if (selected(e, s)) {prefixes.insert(e.participant_guid_prefix);}
    }
    SettingEffect effect;
    effect.text = s.text;
    effect.participants = prefixes.size();
    for (auto & e : snap.endpoints) {
      if (per_participant ? !prefixes.count(e.participant_guid_prefix) : !selected(e, s)) {
        continue;
      }
      set_endpoint(e, s);
      ++effect.endpoints;
    }
    if (effect.endpoints == 0) {fail(s.text, "selects no endpoint of the document");}
    if (per_participant) {
      for (auto & p : snap.participants) {
        if (!prefixes.count(p.guid_prefix)) {continue;}
        p.shm_ports.clear();
        p.shm_visibility = ShmVisibility::Unprobed;
      }
    }
    out.push_back(effect);
  }
  return out;
}

std::vector<SettingEffect> what_if(Snapshot & snap, const std::vector<Setting> & settings)
{
  strip_measurements(snap);
  repredict(snap.topics);
  const auto before = pair_states(snap);

  auto out = apply_settings(snap, settings);
  repredict(snap.topics);
  snap.decision_rules_current = true;
  for (auto & t : snap.topics) {
    for (auto & p : t.pairs) {
      if (before.at(pair_key(t, p)) == pair_state(p)) {continue;}
      p.verdict.confidence = Confidence::Likely;
      p.verdict.reasons.push_back("whatif-setting");
    }
  }
  snap.has_changes = true;
  snap.changes = diff(before, pair_states(snap));
  snap.changes.before = SnapshotRef{snap.observed_at, snap.domain};
  return out;
}

size_t hidden_locator_doubts(const Snapshot & snap, const std::vector<Endpoint> & before)
{
  const auto network = [](const Locator & l) {return l.kind != LocatorKind::SHM;};
  std::set<HostId> shown;
  for (const auto & e : before) {
    if (announces(e, LocatorKind::SHM) &&
      std::any_of(e.unicast.begin(), e.unicast.end(), network))
    {
      shown.insert(e.host_id);
    }
  }
  const auto only_shm = [](const Endpoint & e) {
      const auto shm = [](const Locator & l) {return l.kind == LocatorKind::SHM;};
      return announces(e, LocatorKind::SHM) &&
             std::all_of(e.unicast.begin(), e.unicast.end(), shm) &&
             std::all_of(e.multicast.begin(), e.multicast.end(), shm);
    };
  size_t count = 0;
  for (const auto & t : snap.topics) {
    for (const auto & p : t.pairs) {
      const auto & reasons = p.verdict.reasons;
      if (contains(reasons, "whatif-setting") && contains(reasons, "no-common-transport") &&
        !contains(reasons, "different-host") && shown.count(p.writer->host_id) == 0 &&
        ((only_shm(*p.writer) && !announces(*p.reader, LocatorKind::SHM)) ||
        (only_shm(*p.reader) && !announces(*p.writer, LocatorKind::SHM))))
      {
        ++count;
      }
    }
  }
  return count;
}

}  // namespace fastdds_transport_viz

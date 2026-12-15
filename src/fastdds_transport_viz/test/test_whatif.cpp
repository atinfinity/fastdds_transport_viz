// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/model.hpp"
#include "fastdds_transport_viz/parse_json.hpp"
#include "fastdds_transport_viz/whatif.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{

std::string root() {return std::string(FTV_SOURCE_DIR);}

Snapshot load(const std::string & path)
{
  std::ifstream in(path, std::ios::binary);
  EXPECT_TRUE(in) << path;
  return parse_json(
    std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
}

Locator locator(LocatorKind kind, const std::string & address, uint32_t port)
{
  Locator l;
  l.kind = kind;
  l.address = address;
  l.port = port;
  return l;
}

Endpoint ep(bool writer, const std::string & guid, const std::string & node, uint8_t participant)
{
  Endpoint e;
  e.is_writer = writer;
  e.guid = guid;
  e.node_name = node;
  e.participant_guid_prefix = "p" + std::to_string(participant);
  e.guid_bytes[11] = participant;
  e.host_id = HostId{1, 2, 3, 4};
  e.dds_topic = "rt/chatter";
  e.dds_type = "std_msgs::msg::dds_::String_";
  e.ros_topic = "/chatter";
  e.unicast = {locator(LocatorKind::SHM, "", 7411u + participant),
    locator(LocatorKind::UDPv4, "192.168.1.5", 7411u + participant)};
  e.qos.reliability = "RELIABLE";
  e.qos.durability = "VOLATILE";
  e.participant_shm_ports = {7411u + participant};
  e.participant_shm_visibility = ShmVisibility::Visible;
  return e;
}

/// /chatter: /talker (p0) -> /listener (p1) and /talker -> /logger (p2), over SHM
Snapshot snapshot()
{
  Snapshot s;
  s.domain = 7;
  s.observed_at = "2026-12-01T00:00:00Z";
  s.endpoints = {ep(true, "W", "/talker", 0), ep(false, "R1", "/listener", 1),
    ep(false, "R2", "/logger", 2)};
  s.topics = summarize(s.endpoints);
  for (const auto & e : s.endpoints) {
    Participant p;
    p.guid_prefix = e.participant_guid_prefix;
    Participant::ShmPort port;
    port.port = *e.participant_shm_ports.begin();
    p.shm_ports = {port};
    p.shm_visibility = ShmVisibility::Visible;
    s.participants.push_back(p);
  }
  return s;
}

std::vector<Setting> settings(const std::vector<std::string> & texts)
{
  std::vector<Setting> out;
  for (const auto & t : texts) {
    out.push_back(parse_setting(t));
  }
  return out;
}

std::string parse_error(const std::string & text)
{
  try {
    parse_setting(text);
  } catch (const WhatIfError & e) {
    return e.what();
  }
  return "";
}

std::string apply_error(Snapshot s, const std::string & text)
{
  try {
    apply_settings(s, settings({text}));
  } catch (const WhatIfError & e) {
    return e.what();
  }
  return "";
}

bool has(const std::vector<std::string> & codes, const std::string & code)
{
  return std::find(codes.begin(), codes.end(), code) != codes.end();
}

const Pair & pair_to(const Snapshot & s, const std::string & reader)
{
  for (const auto & t : s.topics) {
    for (const auto & p : t.pairs) {
      if (p.reader->guid == reader) {return p;}
    }
  }
  throw std::runtime_error("no pair to " + reader);
}

const std::vector<std::string> kDocuments{
  "web/sample/diff.json", "web/sample/diff_after.json", "web/sample/diff_before.json",
  "web/sample/easy_mode.json", "web/sample/recording.jsonl", "web/sample/sample.json",
  "web/sample/sample_all.json", "web/sample/services.json", "web/sample/shm_split.json",
  "test/fixtures/buffer_companion.json",
  "test/fixtures/datasharing.json",
  "test/fixtures/host_overflow.json",
  "test/fixtures/participants.json"};

}  // namespace

TEST(WhatIf, ParsesTheSettings) {
  auto s = parse_setting("reliability=best_effort@topic=^/a=b$@node=^/n$@role=reader");
  EXPECT_EQ(s.key, Setting::Key::Reliability);
  EXPECT_EQ(s.value, "BEST_EFFORT");
  EXPECT_TRUE(s.topic && std::regex_search("/a=b", *s.topic));
  EXPECT_TRUE(s.node && std::regex_search("/n", *s.node));
  ASSERT_TRUE(s.writer);
  EXPECT_FALSE(*s.writer);

  s = parse_setting("durability=Transient_Local@role=writer");
  EXPECT_EQ(s.key, Setting::Key::Durability);
  EXPECT_EQ(s.value, "TRANSIENT_LOCAL");
  EXPECT_FALSE(s.topic || s.node);
  EXPECT_TRUE(s.writer && *s.writer);

  EXPECT_EQ(parse_setting("datasharing=OFF").key, Setting::Key::DataSharingOff);
  s = parse_setting("builtin_transports=udpv4@node=x");
  EXPECT_EQ(s.key, Setting::Key::BuiltinTransportsUdpv4);
  EXPECT_EQ(s.text, "builtin_transports=udpv4@node=x");
}

TEST(WhatIf, RejectsWhatItCannotPredictAndSaysWhy) {
  const std::vector<std::pair<std::string, std::string>> cases{
    {"", "expected KEY=VALUE"},
    {"reliability", "expected KEY=VALUE"},
    {"reliability=", "expected KEY=VALUE"},
    {"=RELIABLE", "expected KEY=VALUE"},
    {"@topic=x", "expected KEY=VALUE"},
    {"topic=x", "expected KEY=VALUE"},
    {"reliability=RELIABLE@", "expected KEY=VALUE"},
    {"reliability=RELIABLE@topic=", "expected KEY=VALUE"},
    {"reliability=RELIABLE@durability=VOLATILE", "expected KEY=VALUE"},
    {"reliability=RELIABLE@node=a@node=b", "expected KEY=VALUE"},
    {"reliability=RELIABLE@role=both", "@role expects writer or reader"},
    {"reliability=RELIABLE@topic=[", "invalid regex '['"},
    {"reliability=SOMETIMES", "expected RELIABLE or BEST_EFFORT"},
    {"durability=FOO", "expected VOLATILE, TRANSIENT_LOCAL, TRANSIENT or PERSISTENT"},
    {"datasharing=auto", "not simulated"},
    {"datasharing=on", "not simulated"},
    {"datasharing=maybe", "expected off"},
    {"builtin_transports=SHM", "not simulated"},
    {"builtin_transports=LARGE_DATA", "not simulated"},
    {"builtin_transports=UDP", "expected UDPv4"},
    {"builtin_transports=UDPv4@topic=x", "only @node= selects it"},
    {"builtin_transports=UDPv4@role=writer", "only @node= selects it"},
    {"ipc=shared", "not simulated"},
    {"discovery_range=LOCALHOST", "not simulated"},
    {"move=/talker", "not simulated"},
    {"foo=1", "unknown key"}};
  for (const auto & c : cases) {
    const std::string error = parse_error(c.first);
    EXPECT_EQ(error.rfind("--set " + c.first + ": ", 0), 0u) << c.first << " -> " << error;
    EXPECT_NE(error.find(c.second), std::string::npos) << c.first << " -> " << error;
  }
}

TEST(WhatIf, SelectsByTopicNodeAndRole) {
  auto s = snapshot();
  s.endpoints[2].node_name.clear();   // unknown: never matched by @node=
  const auto effects = apply_settings(
    s, settings(
      {"durability=PERSISTENT@node=.", "reliability=BEST_EFFORT@role=reader",
        "durability=TRANSIENT@topic=^/chat@node=^/talker$@role=writer"}));
  ASSERT_EQ(effects.size(), 3u);
  EXPECT_EQ(effects[0].endpoints, 2u);
  EXPECT_EQ(effects[0].participants, 2u);
  EXPECT_EQ(effects[1].endpoints, 2u);
  EXPECT_EQ(effects[2].endpoints, 1u);
  EXPECT_EQ(s.endpoints[0].qos.durability, "TRANSIENT");   // the last one wins
  EXPECT_EQ(s.endpoints[1].qos.durability, "PERSISTENT");
  EXPECT_EQ(s.endpoints[2].qos.durability, "VOLATILE");
  EXPECT_EQ(s.endpoints[0].qos.reliability, "RELIABLE");
  EXPECT_EQ(s.endpoints[1].qos.reliability, "BEST_EFFORT");

  EXPECT_NE(
    apply_error(s, "reliability=RELIABLE@topic=/nope").find("selects no endpoint"),
    std::string::npos);
  // a topic that is not a ROS one is matched by its DDS name
  s.endpoints[0].ros_topic.clear();
  EXPECT_EQ(apply_settings(s, settings({"datasharing=off@topic=^rt/chatter"}))[0].endpoints, 1u);
}

TEST(WhatIf, Udpv4IsPerParticipantAndTakesTheShmLocatorsOnly) {
  auto s = snapshot();
  s.endpoints[2].participant_guid_prefix = "p1";   // /logger in the participant of /listener
  s.endpoints[1].multicast = {locator(LocatorKind::SHM, "M", 7400),
    locator(LocatorKind::UDPv4, "239.255.0.1", 7400)};
  const auto effects = apply_settings(
    s, settings({"builtin_transports=UDPv4@node=^/listener$"}));
  EXPECT_EQ(effects[0].participants, 1u);
  EXPECT_EQ(effects[0].endpoints, 2u);
  for (size_t i : {1, 2}) {
    const auto & e = s.endpoints[i];
    ASSERT_EQ(e.unicast.size(), 1u);
    EXPECT_EQ(e.unicast[0].kind, LocatorKind::UDPv4);
    EXPECT_TRUE(e.participant_shm_ports.empty());
    EXPECT_EQ(e.participant_shm_visibility, ShmVisibility::Unprobed);
  }
  ASSERT_EQ(s.endpoints[1].multicast.size(), 1u);
  EXPECT_EQ(s.endpoints[1].multicast[0].kind, LocatorKind::UDPv4);
  EXPECT_EQ(s.endpoints[0].unicast.size(), 2u);
  EXPECT_TRUE(s.participants[1].shm_ports.empty());
  EXPECT_EQ(s.participants[1].shm_visibility, ShmVisibility::Unprobed);
  EXPECT_EQ(s.participants[0].shm_ports.size(), 1u);
}

TEST(WhatIf, Udpv4NeedsTheUdpv4LocatorsAndNoOtherNetworkTransport) {
  auto s = snapshot();
  s.endpoints[1].unicast.pop_back();   // SHM only, as Fast DDS < 2.10 shows a same-host peer
  EXPECT_NE(
    apply_error(s, "builtin_transports=UDPv4").find("/listener announces no UDPv4 locator"),
    std::string::npos);
  EXPECT_EQ(apply_error(s, "builtin_transports=UDPv4@node=/talker"), "");
  s.endpoints[1].unicast = {locator(LocatorKind::TCPv4, "192.168.1.5", 7411),
    locator(LocatorKind::UDPv4, "192.168.1.5", 7411)};
  EXPECT_NE(
    apply_error(s, "builtin_transports=UDPv4").find("/listener announces a TCPv4 locator"),
    std::string::npos);
}

TEST(WhatIf, MarksTheMovedPairsOnly) {
  auto s = snapshot();
  const auto before = pair_to(s, "R2").verdict;
  ASSERT_EQ(before.transport, Transport::SHM);
  what_if(s, settings({"builtin_transports=UDPv4@node=^/listener$"}));
  const auto & moved = pair_to(s, "R1").verdict;
  EXPECT_EQ(moved.transport, Transport::UDPv4);
  EXPECT_EQ(moved.confidence, Confidence::Likely);
  EXPECT_TRUE(has(moved.reasons, "reader-no-shm-locator"));
  EXPECT_TRUE(has(moved.reasons, "whatif-setting"));
  const auto & same = pair_to(s, "R2").verdict;
  EXPECT_EQ(same.transport, before.transport);
  EXPECT_EQ(same.confidence, before.confidence);
  EXPECT_EQ(same.reasons, before.reasons);

  EXPECT_TRUE(s.has_changes);
  EXPECT_TRUE(s.changes.added.empty() && s.changes.removed.empty());
  ASSERT_EQ(s.changes.changed.size(), 1u);
  EXPECT_EQ(s.changes.changed[0].key.reader_guid, "R1");
  EXPECT_EQ(s.changes.changed[0].from.transport, Transport::SHM);
  EXPECT_EQ(s.changes.changed[0].to.transport, Transport::UDPv4);
  EXPECT_EQ(s.changes.changed[0].to.confidence, Confidence::Likely);
  ASSERT_TRUE(s.changes.before);
  EXPECT_EQ(s.changes.before->observed_at, "2026-12-01T00:00:00Z");
  EXPECT_EQ(s.changes.before->domain, 7);
}

TEST(WhatIf, AQosThatNoLongerMatchesIsNone) {
  auto s = snapshot();
  what_if(s, settings({"reliability=BEST_EFFORT@role=writer"}));
  EXPECT_EQ(pair_to(s, "R1").verdict.transport, Transport::None);
  EXPECT_TRUE(
    has(pair_to(s, "R1").verdict.reasons, "qos-incompatible-reliability") ||
    has(pair_to(s, "R1").verdict.warnings, "qos-incompatible-reliability"));
  EXPECT_EQ(s.changes.changed.size(), 2u);
  // ... and one that does again talks
  what_if(s, settings({"reliability=BEST_EFFORT@role=reader@node=/logger"}));
  EXPECT_EQ(pair_to(s, "R1").verdict.transport, Transport::None);
  EXPECT_EQ(pair_to(s, "R2").verdict.transport, Transport::SHM);
  EXPECT_EQ(s.changes.changed.size(), 1u);
}

TEST(WhatIf, ASettingWithoutEffectIsNoChange) {
  auto s = snapshot();
  what_if(s, settings({"reliability=RELIABLE", "datasharing=off"}));
  EXPECT_TRUE(s.changes.empty());
  EXPECT_FALSE(has(pair_to(s, "R1").verdict.reasons, "whatif-setting"));
}

TEST(WhatIf, MeasurementsAreLeftOut) {
  auto s = snapshot();
  s.stats.enabled = true;
  s.topics[0].latency_available = s.topics[0].reliability_available = true;
  s.topics[0].lost_available = true;
  s.topics[0].latency = 1.0;
  s.topics[0].resent = s.topics[0].lost_packets = 3;
  auto & p = s.topics[0].pairs[0];
  p.measured.available = true;
  p.measured.transports = {Transport::UDPv4};
  p.verdict.warnings = {"measured-differs"};
  what_if(s, settings({"reliability=RELIABLE"}));
  EXPECT_FALSE(s.stats.enabled);
  EXPECT_FALSE(s.topics[0].latency_available || s.topics[0].reliability_available);
  EXPECT_FALSE(s.topics[0].lost_available);
  EXPECT_EQ(s.topics[0].lost_packets + s.topics[0].resent, 0u);
  EXPECT_EQ(s.topics[0].latency, 0.0);
  EXPECT_FALSE(p.measured.available);
  EXPECT_TRUE(p.measured.transports.empty());
  EXPECT_TRUE(p.verdict.warnings.empty());
  EXPECT_TRUE(s.changes.empty());
}

TEST(WhatIf, RestoresTheInputsThatAreNotOnTheEndpoints) {
  auto s = snapshot();
  for (auto & e : s.endpoints) {
    e.participant_shm_ports.clear();
    e.participant_shm_visibility = ShmVisibility::Unprobed;
  }
  s.participants[2].own = true;
  restore_decision_inputs(s);
  EXPECT_EQ(s.endpoints[0].participant_shm_ports, std::set<uint32_t>{7411});
  EXPECT_EQ(s.endpoints[0].participant_shm_visibility, ShmVisibility::Visible);
  EXPECT_TRUE(s.endpoints[2].participant_shm_ports.empty());
  EXPECT_TRUE(s.endpoints[0].participant_shm_ports_held_twice.empty());
  // #616: a port two processes hold in the tool's namespace
  s.participants[0].shm_ports[0].held_twice = true;
  restore_decision_inputs(s);
  EXPECT_EQ(s.endpoints[0].participant_shm_ports_held_twice, std::set<uint32_t>{7411});
  EXPECT_FALSE(s.endpoints[0].same_host_locators_filtered);

  s.topics[0].pairs[0].verdict.reasons.push_back("same-host-locators-hidden");
  restore_decision_inputs(s);
  for (const auto & e : s.endpoints) {
    EXPECT_TRUE(e.same_host_locators_filtered);
  }
  // ... and so does a pair across hosts whose end here shows nothing but SHM (#430)
  auto across = snapshot();
  across.topics[0].pairs[0].verdict.reasons.push_back("local-locators-hidden");
  restore_decision_inputs(across);
  for (const auto & e : across.endpoints) {
    EXPECT_TRUE(e.same_host_locators_filtered);
    EXPECT_FALSE(e.on_tool_host);   // the snapshot's local_host_id is not their host
  }
  // the end on the tool's host is found by its host id
  across.local_host_id = across.endpoints[0].host_id;
  across.endpoints[1].host_id = HostId{9, 9, 9, 9};
  restore_decision_inputs(across);
  EXPECT_TRUE(across.endpoints[0].on_tool_host);
  EXPECT_FALSE(across.endpoints[1].on_tool_host);
}

TEST(WhatIf, DoubtsANoneThatAHiddenLocatorMayExplain) {
  // Fast DDS 2.6: an SHM participant shows nothing but SHM, and no pair of the document has
  // same-host-locators-hidden, because the QoS decided first
  auto s = snapshot();
  for (auto & e : s.endpoints) {
    if (e.is_writer) {
      e.unicast = {locator(LocatorKind::SHM, "", 7411)};
      e.qos.reliability = "BEST_EFFORT";
    } else {
      e.unicast = {locator(LocatorKind::UDPv4, "127.0.0.1", 7413)};
      e.qos.reliability = "RELIABLE";
    }
  }
  const auto before = s.endpoints;
  what_if(s, settings({"reliability=RELIABLE@role=writer"}));
  size_t moved = 0;
  for (const auto & p : s.topics[0].pairs) {
    moved += p.verdict.transport == Transport::None;
  }
  ASSERT_GT(moved, 0u);
  EXPECT_EQ(hidden_locator_doubts(s, before), moved);

  // an endpoint of that host shows both: the writer is SHM-only, and it says so plainly
  auto both = before;
  both.push_back(ep(false, "R3", "/other", 3));
  EXPECT_EQ(hidden_locator_doubts(s, both), 0u);
  // on another host it shows nothing about this one
  both.back().host_id = HostId{9, 9, 9, 9};
  EXPECT_EQ(hidden_locator_doubts(s, both), moved);
}

TEST(WhatIf, CountsThePairsThisVersionPredictsDifferently) {
  auto s = snapshot();
  std::string first;
  EXPECT_EQ(replay_mismatches(s, first), 0u);
  EXPECT_EQ(first, "");
  s.topics[0].pairs[0].verdict.transport = Transport::UDPv6;
  s.topics[0].pairs[1].verdict.transport = Transport::DataSharing;
  EXPECT_EQ(replay_mismatches(s, first), 2u);
  EXPECT_EQ(first, "/chatter /talker -> /listener, stored UDPv6, now SHM");
  EXPECT_EQ(s.topics[0].pairs[0].verdict.transport, Transport::UDPv6);   // only compared
  // a measurement decided the transport of this one
  s.topics[0].pairs[0].verdict.warnings = {"datasharing-not-used"};
  EXPECT_EQ(replay_mismatches(s, first), 1u);
}

/// The document carries everything decide() reads: the stored transports come out again.
TEST(WhatIf, ReplaysEveryDocumentOfTheRepository) {
  for (const auto & path : kDocuments) {
    auto s = load(root() + "/" + path);
    restore_decision_inputs(s);
    std::string first;
    EXPECT_EQ(replay_mismatches(s, first), 0u) << path << ": " << first;
  }
}

/// what_if() decides every pair again, so its document carries the rules whatever the loaded
/// one did, and the codes of every pair lead to its transport (#257).
TEST(WhatIf, EveryPairOfItsDocumentHasADecisionPath) {
  for (const auto & path : kDocuments) {
    auto s = load(root() + "/" + path);
    s.decision_rules_current = false;
    restore_decision_inputs(s);
    what_if(s, settings({"reliability=BEST_EFFORT@role=writer"}));
    EXPECT_TRUE(s.decision_rules_current) << path;
    for (const auto & t : s.topics) {
      for (const auto & p : t.pairs) {
        std::set<std::string> codes(p.verdict.reasons.begin(), p.verdict.reasons.end());
        codes.insert(p.verdict.warnings.begin(), p.verdict.warnings.end());
        EXPECT_EQ(
          decision_path(decision_rules(), codes).end,
          std::optional<Transport>(p.verdict.transport)) << path << " " << t.dds_topic;
      }
    }
  }
}

/// A document that carries the rules has codes that lead where they say (#257); the viewer
/// draws these. datasharing-data-submessages-sent is a measurement replacing the prediction.
TEST(WhatIf, EveryPairOfADocumentWithTheRulesHasADecisionPath) {
  size_t documents = 0;
  for (const auto & path : kDocuments) {
    const auto s = load(root() + "/" + path);
    if (!s.decision_rules_current) {continue;}
    ++documents;
    for (const auto & t : s.topics) {
      for (const auto & p : t.pairs) {
        std::set<std::string> codes(p.verdict.reasons.begin(), p.verdict.reasons.end());
        codes.insert(p.verdict.warnings.begin(), p.verdict.warnings.end());
        const auto found = decision_path(decision_rules(), codes);
        EXPECT_EQ(found.unknown, "") << path << " " << t.dds_topic;
        if (codes.count("datasharing-data-submessages-sent")) {continue;}
        EXPECT_EQ(found.end, std::optional<Transport>(p.verdict.transport)) <<
          path << " " << t.dds_topic;
      }
    }
  }
  EXPECT_EQ(documents, 3u);   // sample, sample_all, shm_split
}

/// ... and a document with the rules and statistics has codes that lead through the measured
/// table too (#309), to an end that fits the pair: the transport of the predicted path kept
/// (and certain when confirmed), or another one.
TEST(WhatIf, EveryPairOfADocumentWithTheRulesAndStatsHasAMeasuredPath) {
  size_t documents = 0;
  std::set<std::string> ends;
  for (const auto & path : kDocuments) {
    const auto s = load(root() + "/" + path);
    if (!s.decision_rules_current || !s.stats.enabled) {continue;}
    ++documents;
    for (const auto & t : s.topics) {
      for (const auto & p : t.pairs) {
        std::set<std::string> codes(p.verdict.reasons.begin(), p.verdict.reasons.end());
        codes.insert(p.verdict.warnings.begin(), p.verdict.warnings.end());
        const auto found = measured_path(decision_rules(), codes);
        const auto what = path + " " + t.dds_topic;
        EXPECT_EQ(found.unknown, "") << what;
        ends.insert(found.verdict);
        const auto predicted = decision_path(decision_rules(), codes).end;
        const bool kept = predicted == std::optional<Transport>(p.verdict.transport);
        EXPECT_EQ(kept, found.verdict != "replaced") << what << " " << found.verdict;
        if (found.verdict != "unchanged") {
          EXPECT_EQ(p.verdict.confidence, Confidence::Certain) << what;
        }
      }
    }
  }
  EXPECT_EQ(documents, 2u);   // sample, sample_all
  EXPECT_EQ(ends, (std::set<std::string>{"confirmed", "unchanged"}));
}

TEST(WhatIf, DataSharingOffFallsBackToTheAnnouncedTransports) {
  auto s = load(std::string(FTV_SOURCE_DIR) + "/test/fixtures/datasharing.json");
  restore_decision_inputs(s);
  size_t zero_copy = 0;
  for (const auto & t : s.topics) {
    for (const auto & p : t.pairs) {
      zero_copy += p.verdict.transport == Transport::DataSharing;
    }
  }
  ASSERT_GT(zero_copy, 0u);
  what_if(s, settings({"datasharing=off@role=writer"}));
  EXPECT_EQ(s.changes.changed.size(), zero_copy);
  for (const auto & c : s.changes.changed) {
    EXPECT_EQ(c.from.transport, Transport::DataSharing);
    EXPECT_EQ(c.to.transport, Transport::SHM);
  }
  for (const auto & e : s.endpoints) {
    if (!e.is_writer) {continue;}
    EXPECT_EQ(e.qos.data_sharing, DataSharingKind::Off);
    EXPECT_TRUE(e.qos.data_sharing_domains.empty());
    EXPECT_FALSE(e.datasharing_history_available);
    EXPECT_EQ(e.datasharing_segment_visibility, ShmVisibility::Unprobed);
  }
}

/// A document is a view (here: saved with --node): its pairs are predicted, none is added.
TEST(WhatIf, AddsNoPair) {
  auto s = load(root() + "/web/sample/sample.json");
  restore_decision_inputs(s);
  auto & pairs = s.topics[0].pairs;
  ASSERT_FALSE(pairs.empty());
  pairs.pop_back();
  size_t before = 0;
  for (const auto & t : s.topics) {
    before += t.pairs.size();
  }
  what_if(s, settings({"builtin_transports=UDPv4"}));
  size_t after = 0;
  for (const auto & t : s.topics) {
    after += t.pairs.size();
  }
  EXPECT_EQ(after, before);
  EXPECT_TRUE(s.changes.added.empty() && s.changes.removed.empty());
}

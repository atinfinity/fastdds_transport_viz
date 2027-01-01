// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/model.hpp"
#include "fastdds_transport_viz/ros_names.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{

Locator udp4(const std::string & ip, uint32_t port = 7411)
{
  return Locator{LocatorKind::UDPv4, ip, port};
}
Locator shm(uint32_t port = 7411)
{
  return Locator{LocatorKind::SHM, "", port};
}

Endpoint make(
  bool writer, HostId host, std::vector<Locator> unicast,
  DataSharingKind ds = DataSharingKind::Off, std::vector<uint64_t> domains = {})
{
  static int counter = 0;
  Endpoint e;
  e.is_writer = writer;
  e.host_id = host;
  e.guid = (writer ? "w" : "r") + std::to_string(counter++);
  e.dds_topic = "rt/chatter";
  e.dds_type = "std_msgs::msg::dds_::String_";
  e.ros_topic = "/chatter";
  e.ros_type = "std_msgs/msg/String";
  e.unicast = std::move(unicast);
  e.qos.data_sharing = ds;
  e.qos.data_sharing_domains = std::move(domains);
  return e;
}

bool has(const std::vector<std::string> & v, const std::string & s)
{
  return std::find(v.begin(), v.end(), s) != v.end();
}

/// Put an endpoint in a process (#201). An eProsima GUID prefix is [0-1] vendor id,
/// [2-3] host id, [4-5] the low bytes of the pid, [6-7] a value std::random_device gives the
/// process once, [8-11] the participant id: two endpoints of one process share the first 8.
void in_process(Endpoint & e, uint8_t process, uint8_t participant)
{
  e.guid_bytes = {0x01, 0x0f, 0xaa, 0xbb, process, 0x00, 0x2a, process,
    0x00, 0x00, 0x00, participant, 0x00, 0x00, 0x01, 0x03};
  e.participant_guid_prefix = "01.0f.aa.bb.0" + std::to_string(process) + ".00.2a.0" +
    std::to_string(process) + ".00.00.00.0" + std::to_string(participant);
}

const HostId HOST_A{0x01, 0x0f, 0xaa, 0xbb};
const HostId HOST_B{0x01, 0x0f, 0xcc, 0xdd};

}  // namespace

TEST(Decision, SameHostBothShmGivesShm)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1"), shm()});
  auto r = make(false, HOST_A, {udp4("10.0.0.1"), shm()});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_TRUE(has(v.reasons, "same-host-guid"));
  EXPECT_TRUE(has(v.reasons, "both-shm-locators"));
  EXPECT_TRUE(has(v.reasons, "datasharing-disabled-writer"));
  EXPECT_TRUE(v.warnings.empty());
}

TEST(Decision, SameHostReaderWithoutShmFallsBackToUdp)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1"), shm()});
  auto r = make(false, HOST_A, {udp4("10.0.0.1")});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_TRUE(has(v.reasons, "reader-no-shm-locator"));
  EXPECT_FALSE(has(v.reasons, "writer-no-shm-locator"));
  EXPECT_TRUE(has(v.reasons, "common-udpv4-locator"));
}

TEST(Decision, SameHostWriterWithoutShmFallsBackToUdp)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1")});
  auto r = make(false, HOST_A, {udp4("10.0.0.1"), shm()});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_TRUE(has(v.reasons, "writer-no-shm-locator"));
}

TEST(Decision, DifferentHostIgnoresShm)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1"), shm()});
  auto r = make(false, HOST_B, {udp4("10.0.0.2"), shm()});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_TRUE(has(v.reasons, "different-host"));
  EXPECT_TRUE(has(v.reasons, "shm-locators-ignored-across-hosts"));
  EXPECT_FALSE(has(v.reasons, "same-host-guid"));
}

TEST(Decision, NoCommonTransport)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1")});
  auto r = make(false, HOST_B, {Locator{LocatorKind::UDPv6, "::1", 7411}});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_TRUE(has(v.reasons, "no-common-transport"));
}

TEST(Decision, ReaderLocatorOrderDecidesNetworkKind)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1"), Locator{LocatorKind::UDPv6, "::1", 7411}});
  auto r = make(false, HOST_B, {Locator{LocatorKind::UDPv6, "::2", 7411}, udp4("10.0.0.2")});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::UDPv6);
}

TEST(Decision, DataSharingLikelyWhenBothAnnounceMatchingDomains)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1"), shm()}, DataSharingKind::Auto, {42});
  auto r = make(false, HOST_A, {udp4("10.0.0.1"), shm()}, DataSharingKind::Auto, {42});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::DataSharing);
  EXPECT_EQ(v.confidence, Confidence::Likely);
  EXPECT_TRUE(has(v.reasons, "datasharing-qos-enabled-both"));
  EXPECT_TRUE(has(v.reasons, "datasharing-domain-ids-match"));
  EXPECT_TRUE(has(v.reasons, "datasharing-unverified-by-traffic"));
}

TEST(Decision, DataSharingDomainMismatchFallsBackToShm)
{
  auto w = make(true, HOST_A, {shm()}, DataSharingKind::On, {1});
  auto r = make(false, HOST_A, {shm()}, DataSharingKind::On, {2});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_TRUE(has(v.reasons, "datasharing-domain-ids-mismatch"));
}

TEST(Decision, DataSharingOffOnReaderGivesShm)
{
  auto w = make(true, HOST_A, {shm()}, DataSharingKind::Auto, {1});
  auto r = make(false, HOST_A, {shm()}, DataSharingKind::Off);
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_TRUE(has(v.reasons, "datasharing-disabled-reader"));
}

TEST(Decision, AnUnboundedTypeIsNamedWhereTheEndpointIsOff)
{
  using Reasons = std::vector<std::string>;
  const auto reasons = [](const Endpoint & w, const Endpoint & r) {
      const auto all = decide(w, r).reasons;
      return Reasons(all.begin(), all.begin() + 3);
    };
  auto w = make(true, HOST_A, {shm()}, DataSharingKind::Off);
  auto r = make(false, HOST_A, {shm()}, DataSharingKind::Off);
  for (const auto bounded : {std::optional<bool>(), std::optional<bool>(true)}) {
    w.type_bounded = r.type_bounded = bounded;
    EXPECT_FALSE(has(decide(w, r).reasons, "type-unbounded"));
  }
  w.type_bounded = r.type_bounded = false;
  EXPECT_EQ(
    reasons(w, r), (Reasons{"same-host-guid", "datasharing-disabled-writer", "type-unbounded"}));
  EXPECT_EQ(decide(w, r).transport, Transport::SHM);
  EXPECT_EQ(doctor_codes(decide(w, r)).count("datasharing-disabled-writer"), 0u);
  EXPECT_EQ(doctor_codes(decide(w, r)).count("type-unbounded"), 1u);
  // only the side whose OFF is reported speaks: the other one is of another hash, or unknown
  w.type_bounded = std::nullopt;
  EXPECT_FALSE(has(decide(w, r).reasons, "type-unbounded"));
  EXPECT_EQ(doctor_codes(decide(w, r)).count("datasharing-disabled-writer"), 1u);
  w.qos.data_sharing = DataSharingKind::Auto;
  EXPECT_EQ(
    reasons(w, r), (Reasons{"same-host-guid", "datasharing-disabled-reader", "type-unbounded"}));
  EXPECT_EQ(doctor_codes(decide(w, r)).count("datasharing-disabled-reader"), 0u);
  // announced: whatever is known of the type, the announcement wins
  r.qos.data_sharing = DataSharingKind::Auto;
  EXPECT_FALSE(has(decide(w, r).reasons, "type-unbounded"));
  // another host: data-sharing is not the subject
  r = make(false, HOST_B, {shm()}, DataSharingKind::Off);
  w.type_bounded = r.type_bounded = false;
  EXPECT_FALSE(has(decide(w, r).reasons, "type-unbounded"));
  EXPECT_EQ(severity("type-unbounded"), Severity::Info);
}

TEST(Decision, DataSharingNotUsedAcrossHosts)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1")}, DataSharingKind::Auto, {1});
  auto r = make(false, HOST_B, {udp4("10.0.0.2")}, DataSharingKind::Auto, {1});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::UDPv4);
}

TEST(Decision, SameHostIdButDifferentIpWarns)
{
  auto w = make(true, HOST_A, {udp4("172.18.0.2"), shm()});
  auto r = make(false, HOST_A, {udp4("172.18.0.3"), shm()});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_TRUE(has(v.warnings, "host-id-match-but-ip-differs"));

  // default transports or a lo whitelist on both sides: Fast DDS shows both at 127.0.0.1 only
  auto lw = make(true, HOST_A, {udp4("127.0.0.1"), shm()});
  auto lr = make(false, HOST_A, {udp4("127.0.0.1"), shm()});
  auto lv = decide(lw, lr);
  EXPECT_EQ(lv.transport, Transport::SHM);
  EXPECT_FALSE(has(lv.warnings, "host-id-match-but-ip-differs"));

  // 127.0.0.1 against another address still warns: the tool cannot tell a participant with
  // default transports, which exchanges data with this one, from one limited to lo, which
  // does not (#482)
  auto ev = decide(lw, make(false, HOST_A, {udp4("172.17.0.2"), shm()}));
  EXPECT_EQ(ev.transport, Transport::SHM);
  EXPECT_TRUE(has(ev.warnings, "host-id-match-but-ip-differs"));
}

TEST(Decision, SameShmPortOnTwoParticipantsIsAnIpcSplit)
{
  // two host-network containers without host IPC: each namespace hands out 7000 first
  auto w = make(true, HOST_A, {udp4("10.0.0.1"), shm(16161)});
  auto r = make(false, HOST_A, {udp4("10.0.0.1"), shm(16163)});
  w.participant_guid_prefix = "P1";
  r.participant_guid_prefix = "P2";
  w.participant_shm_ports = {7000, 16161};
  r.participant_shm_ports = {7000, 16163};
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_EQ(v.locator.kind, LocatorKind::Invalid);
  EXPECT_TRUE(has(v.reasons, "same-host-guid"));
  EXPECT_TRUE(has(v.reasons, "both-shm-locators"));
  EXPECT_TRUE(has(v.reasons, "shm-port-collision"));
  EXPECT_FALSE(has(v.reasons, "shm-reader-port-not-visible"));
  EXPECT_EQ(v.warnings, (std::vector<std::string>{"shm-ipc-namespace-split"}));

  // Humble: only the pid-based port, numbered per namespace, so the endpoint locators collide
  auto hw = make(true, HOST_A, {shm(16911)});
  auto hr = make(false, HOST_A, {shm(16911)});
  hw.participant_guid_prefix = "P1";
  hr.participant_guid_prefix = "P2";
  EXPECT_TRUE(has(decide(hw, hr).reasons, "shm-port-collision"));

  // one participant writing to itself shares its ports with itself
  hr.participant_guid_prefix = "P1";
  EXPECT_EQ(decide(hw, hr).transport, Transport::SHM);
}

TEST(Decision, OneSideVisibleFromTheToolIsAnIpcSplit)
{
  auto w = make(true, HOST_A, {shm(16163)});
  auto r = make(false, HOST_A, {shm(16165)});
  w.participant_guid_prefix = "P1";
  r.participant_guid_prefix = "P2";
  w.participant_shm_visibility = ShmVisibility::Visible;
  r.participant_shm_visibility = ShmVisibility::NotVisible;
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_TRUE(has(v.reasons, "shm-reader-port-not-visible"));
  EXPECT_FALSE(has(v.reasons, "shm-port-collision"));
  EXPECT_TRUE(has(v.warnings, "shm-ipc-namespace-split"));

  std::swap(w.participant_shm_visibility, r.participant_shm_visibility);
  v = decide(w, r);
  EXPECT_TRUE(has(v.reasons, "shm-writer-port-not-visible"));
  EXPECT_TRUE(has(v.warnings, "shm-ipc-namespace-split"));

  // both outside the tool's namespace, or not decidable: they may share another one
  for (auto [wv, rv] : {std::pair{ShmVisibility::NotVisible, ShmVisibility::NotVisible},
      std::pair{ShmVisibility::Visible, ShmVisibility::Visible},
      std::pair{ShmVisibility::Visible, ShmVisibility::Unprobed},
      std::pair{ShmVisibility::Unprobed, ShmVisibility::NotVisible}})
  {
    w.participant_shm_visibility = wv;
    r.participant_shm_visibility = rv;
    v = decide(w, r);
    EXPECT_EQ(v.transport, Transport::SHM);
    EXPECT_TRUE(v.warnings.empty());
  }
}

TEST(Decision, PortCollisionAndOneSideVisibleAreBothListed)
{
  // the tool in the talker's IPC namespace, both nodes on the reader's 7000 port: the talker's
  // own port is held here, the listener's is not, so both signals tell the split (#118)
  auto w = make(true, HOST_A, {shm(7413)});
  auto r = make(false, HOST_A, {shm(7415)});
  w.participant_guid_prefix = "P1";
  r.participant_guid_prefix = "P2";
  w.participant_shm_ports = {7000, 7413};
  r.participant_shm_ports = {7000, 7415};
  w.participant_shm_visibility = ShmVisibility::Visible;
  r.participant_shm_visibility = ShmVisibility::NotVisible;
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  auto pos = [&v](const std::string & reason) {
      return std::find(v.reasons.begin(), v.reasons.end(), reason) - v.reasons.begin();
    };
  ASSERT_TRUE(has(v.reasons, "shm-port-collision"));
  ASSERT_TRUE(has(v.reasons, "shm-reader-port-not-visible"));
  EXPECT_EQ(pos("shm-port-collision") + 1, pos("shm-reader-port-not-visible"));
  EXPECT_EQ(v.warnings, (std::vector<std::string>{"shm-ipc-namespace-split"}));
}

TEST(Decision, PortCollisionHeldTwiceInTheToolsNamespaceIsNoSplit)
{
  // talker and listener in the tool's IPC namespace on one 7000 port: a Fast DDS release
  // removed the talker's held lock file by name, so the listener took the number too, and
  // the scan found 7000 held by name and through the removed file (#616)
  auto w = make(true, HOST_A, {shm(7411)});
  auto r = make(false, HOST_A, {shm(7413)});
  w.participant_guid_prefix = "P1";
  r.participant_guid_prefix = "P2";
  w.participant_shm_ports = {7000, 7411};
  r.participant_shm_ports = {7000, 7413};
  w.participant_shm_ports_held_twice = {7000};
  r.participant_shm_ports_held_twice = {7000};
  w.participant_shm_visibility = ShmVisibility::Visible;
  r.participant_shm_visibility = ShmVisibility::Visible;
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_FALSE(has(v.reasons, "shm-port-collision"));
  EXPECT_TRUE(v.warnings.empty());

  // one side not proven here: the collision still tells the split, as before
  for (auto rv : {ShmVisibility::Unprobed, ShmVisibility::NotVisible}) {
    r.participant_shm_visibility = rv;
    v = decide(w, r);
    EXPECT_EQ(v.transport, Transport::None);
    EXPECT_TRUE(has(v.reasons, "shm-port-collision"));
    EXPECT_TRUE(has(v.warnings, "shm-ipc-namespace-split"));
  }

  // both visible but the number held once: the listener's 7413 may be held here by a
  // participant the tool does not discover, so the collision still says split (review of
  // #617)
  r.participant_shm_visibility = ShmVisibility::Visible;
  w.participant_shm_ports_held_twice.clear();
  r.participant_shm_ports_held_twice.clear();
  v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_TRUE(has(v.reasons, "shm-port-collision"));
  EXPECT_TRUE(has(v.warnings, "shm-ipc-namespace-split"));

  // another shared number held once still counts
  w.participant_shm_ports = r.participant_shm_ports = {7000, 7001};
  w.participant_shm_ports_held_twice = r.participant_shm_ports_held_twice = {7000};
  v = decide(w, r);
  EXPECT_TRUE(has(v.reasons, "shm-port-collision"));
}

TEST(Decision, IpcSplitRuleOrderAndScope)
{
  auto split_pair = [](DataSharingKind ds) {
      auto w = make(true, HOST_A, {shm(16911)}, ds);
      auto r = make(false, HOST_A, {shm(16911)}, ds);
      w.participant_guid_prefix = "P1";
      r.participant_guid_prefix = "P2";
      return std::pair{w, r};
    };

  // QoS incompatibility wins: the endpoints do not even match
  auto [w, r] = split_pair(DataSharingKind::Off);
  w.qos.reliability = "BEST_EFFORT";
  r.qos.reliability = "RELIABLE";
  auto v = decide(w, r);
  EXPECT_TRUE(has(v.warnings, "qos-incompatible"));
  EXPECT_FALSE(has(v.warnings, "shm-ipc-namespace-split"));
  EXPECT_FALSE(has(v.reasons, "shm-port-collision"));

  // data-sharing endpoints in two IPC namespaces lose every sample too (#110)
  std::tie(w, r) = split_pair(DataSharingKind::On);
  v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_TRUE(has(v.warnings, "shm-ipc-namespace-split"));
  EXPECT_TRUE(has(v.reasons, "datasharing-qos-enabled-both"));
  EXPECT_TRUE(has(v.reasons, "shm-port-collision"));
  EXPECT_FALSE(has(v.reasons, "datasharing-unverified-by-traffic"));

  // another host id: not an SHM pair at all
  std::tie(w, r) = split_pair(DataSharingKind::Off);
  r.host_id = HOST_B;
  v = decide(w, r);
  EXPECT_FALSE(has(v.warnings, "shm-ipc-namespace-split"));
  EXPECT_FALSE(has(v.reasons, "shm-port-collision"));

  // multicast SHM numbers are shared on purpose: only unicast ports collide
  w = make(true, HOST_A, {shm(16161)});
  r = make(false, HOST_A, {shm(16163)});
  w.participant_guid_prefix = "P1";
  r.participant_guid_prefix = "P2";
  w.multicast.push_back(shm(7400));
  r.multicast.push_back(shm(7400));
  v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_TRUE(v.warnings.empty());
}

TEST(Decision, DataSharingIpcSplit)
{
  // UDPv4 only: data-sharing does not need the SHM transport
  auto w = make(true, HOST_A, {udp4("10.0.0.1")}, DataSharingKind::On, {1});
  auto r = make(false, HOST_A, {udp4("10.0.0.1", 7413)}, DataSharingKind::On, {1});
  w.participant_guid_prefix = "P1";
  r.participant_guid_prefix = "P2";
  auto set = [&](ShmVisibility wv, ShmVisibility rv) {
      w.datasharing_segment_visibility = wv;
      r.datasharing_segment_visibility = rv;
      return decide(w, r);
    };

  // no listing, both segments here, or both elsewhere (a third namespace): no evidence
  using SV = ShmVisibility;
  for (auto [wv, rv] : {std::pair{SV::Unprobed, SV::Unprobed}, {SV::Visible, SV::Visible},
      {SV::NotVisible, SV::NotVisible}, {SV::Visible, SV::Unprobed}})
  {
    auto v = set(wv, rv);
    EXPECT_EQ(v.transport, Transport::DataSharing);
    EXPECT_EQ(v.confidence, Confidence::Likely);
    EXPECT_TRUE(has(v.reasons, "datasharing-unverified-by-traffic"));
    EXPECT_TRUE(v.warnings.empty());
  }

  // one segment here and the other not: two /dev/shm
  auto v = set(SV::Visible, SV::NotVisible);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_EQ(
    v.reasons, (std::vector<std::string>{"same-host-guid", "datasharing-qos-enabled-both",
      "datasharing-domain-ids-match", "datasharing-reader-segment-not-visible"}));
  EXPECT_EQ(v.warnings, (std::vector<std::string>{"shm-ipc-namespace-split"}));
  v = set(SV::NotVisible, SV::Visible);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_TRUE(has(v.reasons, "datasharing-writer-segment-not-visible"));

  // one participant has one /dev/shm
  r.participant_guid_prefix = "P1";
  v = set(SV::Visible, SV::NotVisible);
  EXPECT_EQ(v.transport, Transport::DataSharing);

  // data-sharing off: not a data-sharing pair, the segments say nothing
  r.participant_guid_prefix = "P2";
  r.qos.data_sharing = DataSharingKind::Off;
  v = set(SV::Visible, SV::NotVisible);
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_FALSE(has(v.warnings, "shm-ipc-namespace-split"));

  // with SHM on both sides, every signal that fires is listed after both-shm-locators
  w = make(true, HOST_A, {shm(7000)}, DataSharingKind::On, {1});
  r = make(false, HOST_A, {shm(7000)}, DataSharingKind::On, {1});
  w.participant_guid_prefix = "P1";
  r.participant_guid_prefix = "P2";
  v = set(SV::Visible, SV::NotVisible);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(
    v.reasons, (std::vector<std::string>{"same-host-guid", "datasharing-qos-enabled-both",
      "datasharing-domain-ids-match", "both-shm-locators", "shm-port-collision",
      "datasharing-reader-segment-not-visible"}));
  EXPECT_EQ(v.warnings, (std::vector<std::string>{"shm-ipc-namespace-split"}));
}

namespace
{
std::set<std::string> codes_of(const Verdict & v)
{
  std::set<std::string> out(v.reasons.begin(), v.reasons.end());
  out.insert(v.warnings.begin(), v.warnings.end());
  return out;
}

std::string joined(const std::set<std::string> & codes)
{
  std::string out;
  for (const auto & c : codes) {
    out += c + " ";
  }
  return out;
}
}  // namespace

TEST(Decision, RulesAreATableOfKnownCodesAndSteps)   // #257, #309
{
  const auto & rules = decision_rules();
  const auto known = known_codes();
  const auto expect_known = [&known](const std::vector<std::string> & codes) {
      for (const auto & c : codes) {
        EXPECT_NE(std::find(known.begin(), known.end(), c), known.end()) << c;
      }
    };
  // the predicted table ends in a transport, the measured one in what became of it
  const auto table = [&expect_known](
    const char * name, const std::string & start, const std::vector<DecisionStep> & steps,
    const std::vector<std::string> & end_notes, bool measured) {
      SCOPED_TRACE(name);
      std::set<std::string> ids;
      for (const auto & s : steps) {
        EXPECT_TRUE(ids.insert(s.id).second) << s.id;
      }
      EXPECT_TRUE(ids.count(start));
      expect_known(end_notes);
      for (const auto & s : steps) {
        SCOPED_TRACE(s.id);
        EXPECT_FALSE(s.question.empty());
        expect_known(s.notes);
        std::set<std::string> outcomes, proofs;
        size_t silent = 0;
        for (const auto & o : s.outcomes) {
          EXPECT_TRUE(outcomes.insert(o.id).second) << o.id;
          EXPECT_FALSE(o.label.empty());
          expect_known(o.codes);
          for (const auto & c : o.codes) {
            EXPECT_TRUE(proofs.insert(c).second) << c << " proves two outcomes";
          }
          silent += o.codes.empty();
          const bool ends = measured ? !o.verdict.empty() : o.end.has_value();
          EXPECT_NE(ends, ids.count(o.next) == 1) << o.id;
          EXPECT_FALSE(measured ? o.end.has_value() : !o.verdict.empty()) << o.id;
          if (measured && ends) {
            EXPECT_TRUE(
              o.verdict == "confirmed" || o.verdict == "replaced" || o.verdict == "unchanged") <<
              o.id << " " << o.verdict;
          }
        }
        EXPECT_LE(silent, 1u);
      }
    };
  table("predicted", rules.start, rules.steps, rules.end_notes, false);
  table("measured", rules.measured.start, rules.measured.steps, rules.measured.end_notes, true);
}

namespace
{
/// The endpoint pairs of RulesAreThoseOfDecide (#257), each with its decide() verdict and a
/// name for a failure message.
void for_each_decided_pair(const std::function<void(const std::string &, const Verdict &)> & f)
{
  using SV = ShmVisibility;
  struct Alter
  {
    const char * name;
    std::function<void(Endpoint &, Endpoint &)> apply;
  };
  const auto nothing = [](Endpoint &, Endpoint &) {};
  const std::vector<Alter> types{
    {"same type", nothing},
    {"type names", [](Endpoint &, Endpoint & r) {r.dds_type = "other";}},
    {"type information", [](Endpoint & w, Endpoint & r) {
        w.type_information_hash = "1";
        r.type_information_hash = "2";
        w.type_hash = "a";
        r.type_hash = "b";
      }},
    {"two names of one type", [](Endpoint & w, Endpoint & r) {
        r.dds_type = "other";
        w.type_information_hash = r.type_information_hash = "1";
      }},
    {"type hashes", [](Endpoint & w, Endpoint & r) {
        w.type_hash = "a";
        r.type_hash = "b";
      }}};
  const std::vector<Alter> qos{
    {"QoS", nothing},
    {"every policy", [](Endpoint & w, Endpoint & r) {
        w.qos.reliability = "BEST_EFFORT";
        r.qos.reliability = "RELIABLE";
        w.qos.durability = "VOLATILE";
        r.qos.durability = "TRANSIENT_LOCAL";
        w.qos.deadline_s = 2;
        r.qos.deadline_s = 1;
        w.qos.liveliness_lease_s = 2;
        r.qos.liveliness_lease_s = 1;
        w.qos.ownership = "EXCLUSIVE";
        w.qos.partitions = {"a"};
      }}};
  const std::vector<Alter> hosts{
    {"same host", nothing},
    {"same host, other address", [](Endpoint &, Endpoint & r) {
        for (auto & l : r.unicast) {
          if (l.kind != LocatorKind::SHM) {l.address = "10.9.9.9";}
        }
      }},
    {"other host", [](Endpoint &, Endpoint & r) {r.host_id = HOST_B;}}};
  const std::vector<Alter> data_sharing{
    {"off at the writer", [](Endpoint & w, Endpoint &) {
        w.qos.data_sharing = DataSharingKind::Off;
        w.type_bounded = false;
      }},
    {"off at the reader", [](Endpoint &, Endpoint & r) {
        r.qos.data_sharing = DataSharingKind::Off;
        r.type_bounded = false;
      }},
    {"unknown", [](Endpoint &, Endpoint & r) {
        r.qos.data_sharing = DataSharingKind::Unknown;
      }},
    {"on", nothing},
    {"no domains", [](Endpoint & w, Endpoint &) {w.qos.data_sharing_domains.clear();}},
    {"other domains", [](Endpoint & w, Endpoint &) {w.qos.data_sharing_domains = {2};}}};
  const std::vector<Alter> split{
    {"no split", nothing},
    {"same port", [](Endpoint & w, Endpoint & r) {
        w.participant_shm_ports = r.participant_shm_ports = {7999};
      }},
    {"reader's port", [](Endpoint & w, Endpoint & r) {
        w.participant_shm_visibility = SV::Visible;
        r.participant_shm_visibility = SV::NotVisible;
      }},
    {"writer's port", [](Endpoint & w, Endpoint & r) {
        w.participant_shm_visibility = SV::NotVisible;
        r.participant_shm_visibility = SV::Visible;
      }},
    {"reader's segment", [](Endpoint & w, Endpoint & r) {
        w.datasharing_segment_visibility = SV::Visible;
        r.datasharing_segment_visibility = SV::NotVisible;
      }},
    {"writer's segment", [](Endpoint & w, Endpoint & r) {
        w.datasharing_segment_visibility = SV::NotVisible;
        r.datasharing_segment_visibility = SV::Visible;
      }}};
  const std::vector<Alter> network{
    {"UDPv4", [](Endpoint & w, Endpoint & r) {
        w.unicast.push_back(udp4("10.0.0.1"));
        r.unicast.push_back(udp4("10.0.0.1"));
      }},
    {"UDPv6", [](Endpoint & w, Endpoint & r) {
        w.unicast.push_back({LocatorKind::UDPv6, "fe80::1", 7411});
        r.unicast.push_back({LocatorKind::UDPv6, "fe80::1", 7411});
      }},
    {"TCPv4", [](Endpoint & w, Endpoint & r) {
        w.unicast.push_back({LocatorKind::TCPv4, "10.0.0.1", 7411});
        r.unicast.push_back({LocatorKind::TCPv4, "10.0.0.1", 7411});
      }},
    {"TCPv6, multicast UDPv4", [](Endpoint & w, Endpoint & r) {
        w.unicast.push_back({LocatorKind::TCPv6, "fe80::1", 7411});
        r.unicast.push_back({LocatorKind::TCPv6, "fe80::1", 7411});
        r.multicast.push_back(udp4("239.255.0.1"));
      }},
    {"hidden", [](Endpoint & w, Endpoint &) {w.same_host_locators_filtered = true;}},
    {"hidden here, UDPv4 there", [](Endpoint & w, Endpoint & r) {
        w.same_host_locators_filtered = w.on_tool_host = true;
        r.unicast.push_back(udp4("10.0.0.2"));
      }},
    {"hidden here, UDPv6 there", [](Endpoint & w, Endpoint & r) {
        w.same_host_locators_filtered = w.on_tool_host = true;
        r.unicast.push_back({LocatorKind::UDPv6, "fe80::2", 7411});
      }},
    {"none", nothing}};
  for (const auto & type : types) {
    for (const auto & q : qos) {
      for (const auto & host : hosts) {
        for (const auto & ds : data_sharing) {
          for (const int shm_locators : {0, 1, 2, 3}) {
            for (const auto & ipc : split) {
              for (const auto & net : network) {
                for (const bool one_process : {false, true}) {
                  Endpoint w = make(true, HOST_A, {}, DataSharingKind::On, {1});
                  Endpoint r = make(false, HOST_A, {}, DataSharingKind::On, {1});
                  w.participant_guid_prefix = "P1";
                  r.participant_guid_prefix = "P2";
                  if (one_process) {
                    in_process(w, 1, 1);
                    in_process(r, 1, 2);
                  }
                  if (shm_locators & 1) {w.unicast.push_back(shm(7411));}
                  if (shm_locators & 2) {r.unicast.push_back(shm(7413));}
                  net.apply(w, r);
                  for (const auto * a : {&type, &q, &host, &ds, &ipc}) {
                    a->apply(w, r);
                  }
                  f(
                    std::string(type.name) + ", " + q.name + ", " + host.name + ", " +
                    ds.name + ", " + ipc.name + ", " + net.name, decide(w, r));
                }
              }
            }
          }
        }
      }
    }
  }
}
}  // namespace

/// The table and decide() say the same: the codes of every verdict lead through the table to
/// the transport of the verdict, and no code of it is left over (#257).
TEST(Decision, RulesAreThoseOfDecide)
{
  std::map<std::string, std::set<std::string>> taken;
  size_t verdicts = 0;
  for_each_decided_pair(
    [&taken, &verdicts](const std::string & name, const Verdict & v) {
      if (::testing::Test::HasFatalFailure()) {return;}   // one failure is enough to read
      const auto codes = codes_of(v);
      const auto path = decision_path(decision_rules(), codes);
      ++verdicts;
      const std::string what = name + ": " + joined(codes);
      ASSERT_EQ(path.unknown, "") << what;
      ASSERT_EQ(path.end, std::optional<Transport>(v.transport)) << what;
      ASSERT_EQ(path.claimed, codes) << what << "/ claimed " << joined(path.claimed);
      for (const auto & s : path.steps) {
        taken[s.first].insert(s.second);
      }
    });
  EXPECT_EQ(verdicts, 5u * 2 * 3 * 6 * 4 * 6 * 8 * 2);
  // ... and no outcome of the table is one decide() never takes
  for (const auto & s : decision_rules().steps) {
    for (const auto & o : s.outcomes) {
      EXPECT_TRUE(taken[s.id].count(o.id)) << s.id << " " << o.id;
    }
  }
}

/// The measured table and judge_measured() say the same (#309): every distinct verdict of the
/// grid above, judged on every combination of facts, has codes that lead through the measured
/// table to what became of the prediction, and the two paths leave no code over.
TEST(Decision, MeasuredRulesAreThoseOfJudge)
{
  // Verdicts are told apart by what judge_measured() reads of them, and by their predicted
  // path: two that agree in both are judged alike and walk the tables alike. The whole grid
  // would take minutes.
  const auto & rules = decision_rules();
  std::map<std::string, Verdict> verdicts;
  for_each_decided_pair(
    [&verdicts, &rules](const std::string &, const Verdict & v) {
      const auto has = [](const std::vector<std::string> & of, const char * code) {
        return std::find(of.begin(), of.end(), code) != of.end() ? "1" : "0";
      };
      std::string key = to_string(v.transport) + " " + to_string(v.confidence) +
      (v.locator.kind == LocatorKind::Invalid ? " -" : " locator") + " " +
      has(v.warnings, "qos-incompatible") + has(v.reasons, "type-name-mismatch") +
      has(v.reasons, "type-information-mismatch") +
      has(v.warnings, "shm-ipc-namespace-split") + has(v.reasons, "both-shm-locators") +
      has(v.reasons, "intra-process") + has(v.reasons, "datasharing-unverified-by-traffic") +
      " |";
      for (const auto & s : decision_path(rules, codes_of(v)).steps) {
        key += " " + s.first + "/" + s.second;
      }
      verdicts.emplace(key, v);
    });
  ASSERT_GT(verdicts.size(), 50u);
  std::map<std::string, std::set<std::string>> taken;
  size_t cases = 0;
  // many facts give one set of codes: walk each set once
  std::map<std::set<std::string>, std::pair<DecisionPath, std::set<std::string>>> walked;
  // a kind RTPS_SENT can name: the predicted one where it is one, SHM for the others
  const auto kind = [](Transport t) {
      return t == Transport::None || t == Transport::DataSharing ? Transport::SHM : t;
    };
  for (const auto & kv : verdicts) {
    const Verdict & before = kv.second;
    const Transport predicted = kind(before.transport);
    const Transport other = predicted == Transport::UDPv4 ? Transport::SHM : Transport::UDPv4;
    const std::vector<std::vector<Transport>> kinds{
      {}, {predicted}, {other}, {predicted, other}};
    for (const auto & transports : kinds) {
      for (unsigned bits = 0; bits < (1u << 11); ++bits) {
        MeasuredFacts f;
        f.transports = transports;
        bool * const flags[] = {
          &f.available, &f.delivered, &f.data_count_available, &f.data_submessages_zero,
          &f.packets_zero, &f.non_shm_packets_in_window, &f.instance_limit_suspected,
          &f.selected_locator_seen, &f.all_readers_datasharing, &f.packets_lost, &f.clock_skew};
        for (unsigned i = 0; i < 11; ++i) {
          *flags[i] = (bits >> i) & 1u;
        }
        Verdict after = before;
        judge_measured(after, f);
        ++cases;
        const auto codes = codes_of(after);
        auto it = walked.find(codes);
        if (it == walked.end()) {
          auto path = measured_path(rules, codes);
          // the predicted path and the measured one account for every code between them
          auto claimed = decision_path(rules, codes).claimed;
          claimed.insert(path.claimed.begin(), path.claimed.end());
          it = walked.emplace(codes, std::make_pair(std::move(path), std::move(claimed))).first;
        }
        const auto & path = it->second.first;
        const auto & claimed = it->second.second;
        const auto what = [&]() {
            return kv.first + " / transports " + std::to_string(transports.size()) +
                   ", facts " + std::to_string(bits) + ": " + joined(codes);
          };
        ASSERT_EQ(path.unknown, "") << what();
        ASSERT_FALSE(path.end.has_value()) << what();
        // what the end says became of the prediction is what did
        const bool kept = after.transport == before.transport;
        if (path.verdict == "replaced") {
          ASSERT_FALSE(kept) << what();
        } else if (path.verdict == "confirmed") {
          ASSERT_TRUE(kept) << what();
          ASSERT_EQ(after.confidence, Confidence::Certain) << what();
        } else {
          ASSERT_EQ(path.verdict, "unchanged") << what();
          ASSERT_TRUE(kept) << what();
          ASSERT_EQ(after.confidence, before.confidence) << what();
        }
        ASSERT_EQ(claimed, codes) << what() << "/ claimed " << joined(claimed);
        for (const auto & s : path.steps) {
          taken[s.first].insert(s.second);
        }
      }
    }
  }
  EXPECT_EQ(cases, verdicts.size() * 4 * 2048);
  RecordProperty("verdicts", static_cast<int>(verdicts.size()));
  RecordProperty("code_sets", static_cast<int>(walked.size()));
  // ... and no outcome of the table is one judge_measured() never takes
  for (const auto & s : rules.measured.steps) {
    for (const auto & o : s.outcomes) {
      EXPECT_TRUE(taken[s.id].count(o.id)) << s.id << " " << o.id;
    }
  }
}

/// The cases web/model.js walks too (#257): one walker, written twice.
TEST(Decision, PathOfTheSharedCases)
{
  std::ifstream in(
    std::string(FTV_SOURCE_DIR) + "/web/test/fixtures/decision_path/cases.json");
  ASSERT_TRUE(in);
  const auto cases = nlohmann::json::parse(in);
  ASSERT_FALSE(cases.empty());
  for (const auto & c : cases) {
    SCOPED_TRACE(c["name"].get<std::string>());
    const auto codes = c["codes"].get<std::set<std::string>>();
    const auto path = decision_path(decision_rules(), codes);
    auto steps = nlohmann::json::array();
    for (const auto & s : path.steps) {
      steps.push_back({s.first, s.second});
    }
    EXPECT_EQ(steps, c["steps"]);
    EXPECT_EQ(path.unknown, c["unknown"].get<std::string>());
    EXPECT_EQ(
      path.end ? nlohmann::json(to_string(*path.end)) : nlohmann::json(nullptr), c["end"]);
    std::set<std::string> rest;
    for (const auto & code : codes) {
      if (!path.claimed.count(code)) {rest.insert(code);}
    }
    EXPECT_EQ(rest, c["rest"].get<std::set<std::string>>());
  }
}

/// The measured cases (#309), which web/model.js walks too once it draws the measured path.
TEST(Decision, MeasuredPathOfTheSharedCases)
{
  std::ifstream in(
    std::string(FTV_SOURCE_DIR) + "/web/test/fixtures/decision_path/measured_cases.json");
  ASSERT_TRUE(in);
  const auto cases = nlohmann::json::parse(in);
  ASSERT_FALSE(cases.empty());
  for (const auto & c : cases) {
    SCOPED_TRACE(c["name"].get<std::string>());
    const auto codes = c["codes"].get<std::set<std::string>>();
    const auto path = measured_path(decision_rules(), codes);
    auto steps = nlohmann::json::array();
    for (const auto & s : path.steps) {
      steps.push_back({s.first, s.second});
    }
    EXPECT_EQ(steps, c["steps"]);
    EXPECT_EQ(path.unknown, c["unknown"].get<std::string>());
    EXPECT_EQ(
      path.verdict.empty() ? nlohmann::json(nullptr) : nlohmann::json(path.verdict), c["end"]);
    std::set<std::string> rest;
    for (const auto & code : codes) {
      if (!path.claimed.count(code)) {rest.insert(code);}
    }
    EXPECT_EQ(rest, c["rest"].get<std::set<std::string>>());
  }
}

TEST(Decision, EveryEmittedCodeHasAnExplanation)
{
  for (const auto & code : known_codes()) {
    EXPECT_NE(explain(code), "(no description)") << code;
  }
  EXPECT_EQ(explain("nonexistent-code"), "(no description)");
}

TEST(Summarize, RepredictDecidesThePairsAgain)   // #250
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm()}));
  eps.push_back(make(false, HOST_A, {shm()}));
  eps.push_back(make(false, HOST_B, {udp4("10.0.0.2")}));
  auto topics = summarize(eps);
  ASSERT_EQ(topics.size(), 1u);
  ASSERT_EQ(topics[0].pairs.size(), 2u);
  const auto before = topics[0].pairs;
  repredict(topics);
  ASSERT_EQ(topics[0].pairs.size(), 2u);
  for (size_t i = 0; i < before.size(); ++i) {
    EXPECT_EQ(topics[0].pairs[i].verdict.transport, before[i].verdict.transport);
    EXPECT_EQ(topics[0].pairs[i].verdict.confidence, before[i].verdict.confidence);
    EXPECT_EQ(topics[0].pairs[i].verdict.reasons, before[i].verdict.reasons);
    EXPECT_EQ(topics[0].pairs[i].verdict.warnings, before[i].verdict.warnings);
  }

  // what an observation added is gone, and a changed endpoint counts
  topics[0].pairs[0].verdict.reasons.push_back("measured-shm");
  eps[2].unicast = {udp4("10.0.0.3")};
  eps[1].qos.reliability = "RELIABLE";
  eps[0].qos.reliability = "BEST_EFFORT";
  repredict(topics);
  EXPECT_EQ(topics[0].pairs[0].verdict.transport, Transport::None);
  EXPECT_FALSE(has(topics[0].pairs[0].verdict.reasons, "measured-shm"));
  EXPECT_TRUE(has(topics[0].pairs[0].verdict.warnings, "qos-incompatible"));
}

TEST(Summarize, PairsWritersWithReadersAndFlagsUnmatched)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm()}));
  eps.push_back(make(false, HOST_A, {shm()}));
  eps.push_back(make(false, HOST_B, {udp4("10.0.0.2")}));
  Endpoint lonely = make(true, HOST_A, {shm()});
  lonely.dds_topic = "rt/lonely";
  lonely.ros_topic = "/lonely";
  eps.push_back(lonely);
  Endpoint mismatch = make(false, HOST_A, {shm()});
  mismatch.dds_type = "std_msgs::msg::dds_::Int32_";
  eps.push_back(mismatch);

  auto topics = summarize(eps);
  ASSERT_EQ(topics.size(), 2u);
  EXPECT_EQ(topics[0].display_topic, "/chatter");
  EXPECT_EQ(topics[0].writers.size(), 1u);
  EXPECT_EQ(topics[0].readers.size(), 3u);
  ASSERT_EQ(topics[0].pairs.size(), 3u);   // the Int32 reader is paired too, as NONE
  EXPECT_EQ(topics[0].pairs[2].reader, &eps[4]);
  EXPECT_EQ(topics[0].pairs[2].verdict.transport, Transport::None);
  EXPECT_TRUE(has(topics[0].pairs[2].verdict.reasons, "type-name-mismatch"));
  EXPECT_TRUE(topics[0].unmatched_reasons.empty());   // the mismatch is the pair's, not the topic's
  EXPECT_EQ(topics[1].display_topic, "/lonely");
  EXPECT_TRUE(topics[1].pairs.empty());
  EXPECT_TRUE(has(topics[1].unmatched_reasons, "no-matching-reader"));
}

TEST(FilterByNode, KeepsMatchingNodesTheirPartnersAndUnpairedEndpoints)
{
  auto ep = [](bool writer, const std::string & topic, const std::string & node) {
      Endpoint e = make(writer, HOST_A, {shm(), udp4("127.0.0.1")});
      e.dds_topic = "rt" + topic;
      e.ros_topic = topic;
      e.node_name = node;
      return e;
    };
  std::vector<Endpoint> eps;
  eps.push_back(ep(true, "/chatter", "/talker"));      // 0
  eps.push_back(ep(false, "/chatter", "/listener"));   // 1
  eps.push_back(ep(false, "/chatter", "/other"));      // 2
  eps.push_back(ep(true, "/solo", "/listener"));       // 3: no reader
  eps.push_back(ep(true, "/x", "/foo"));               // 4
  eps.push_back(ep(false, "/x", "/bar"));              // 5
  eps.push_back(ep(false, "/raw", ""));                // 6: no node name
  auto topics = summarize(eps);
  ASSERT_EQ(topics.size(), 4u);

  filter_by_node(topics, [](const Endpoint & e) {return e.node_name == "/listener";});

  ASSERT_EQ(topics.size(), 2u);
  const auto & chatter = topics[0];
  EXPECT_EQ(chatter.display_topic, "/chatter");
  ASSERT_EQ(chatter.pairs.size(), 1u);
  EXPECT_EQ(chatter.pairs[0].writer, &eps[0]);       // partner kept
  EXPECT_EQ(chatter.pairs[0].reader, &eps[1]);
  EXPECT_EQ(chatter.writers.size(), 1u);
  EXPECT_EQ(chatter.readers.size(), 1u);             // /other dropped
  EXPECT_TRUE(chatter.unmatched_reasons.empty());

  const auto & solo = topics[1];
  EXPECT_EQ(solo.display_topic, "/solo");
  EXPECT_TRUE(solo.pairs.empty());
  EXPECT_EQ(solo.writers.size(), 1u);
  EXPECT_TRUE(has(solo.unmatched_reasons, "no-matching-reader"));
}

TEST(FilterByNode, RecomputesUnmatchedWhenPartnersVanish)
{
  // writer of /talker paired with a reader of /other only: filtering on /talker keeps
  // the pair (and thus /other's reader); filtering on /other keeps it too. A reader of
  // another type is a pair of its own (#85), so its writer is kept as well - without the
  // partner the mismatch could not be read off the row.
  auto ep = [](bool writer, const std::string & node) {
      Endpoint e = make(writer, HOST_A, {shm(), udp4("127.0.0.1")});
      e.node_name = node;
      return e;
    };
  std::vector<Endpoint> eps;
  eps.push_back(ep(true, "/talker"));
  eps.push_back(ep(false, "/other"));
  Endpoint lonely = ep(false, "/lonely");
  lonely.dds_type = "other::type";       // type mismatch: paired as NONE
  eps.push_back(lonely);
  auto topics = summarize(eps);
  ASSERT_EQ(topics.size(), 1u);
  EXPECT_EQ(topics[0].pairs.size(), 2u);
  EXPECT_TRUE(topics[0].unmatched_reasons.empty());

  filter_by_node(topics, [](const Endpoint & e) {return e.node_name == "/lonely";});
  ASSERT_EQ(topics.size(), 1u);
  ASSERT_EQ(topics[0].pairs.size(), 1u);
  EXPECT_EQ(topics[0].pairs[0].writer, &eps[0]);       // partner kept
  EXPECT_EQ(topics[0].pairs[0].reader, &eps[2]);
  EXPECT_EQ(topics[0].pairs[0].verdict.transport, Transport::None);
  EXPECT_TRUE(has(topics[0].pairs[0].verdict.reasons, "type-name-mismatch"));
  EXPECT_EQ(topics[0].writers.size(), 1u);
  EXPECT_EQ(topics[0].readers.size(), 1u);
  EXPECT_TRUE(topics[0].unmatched_reasons.empty());
}

TEST(RosNames, DemangleTopics)
{
  EXPECT_EQ(demangle_topic("rt/chatter").kind, RosEntityKind::Topic);
  EXPECT_EQ(demangle_topic("rt/chatter").name, "/chatter");
  EXPECT_EQ(demangle_topic("rt/ns/chatter").name, "/ns/chatter");
  EXPECT_EQ(demangle_topic("rq/add_two_intsRequest").kind, RosEntityKind::ServiceRequest);
  EXPECT_EQ(demangle_topic("rq/add_two_intsRequest").name, "/add_two_ints");
  EXPECT_EQ(demangle_topic("rr/add_two_intsReply").kind, RosEntityKind::ServiceReply);
  EXPECT_EQ(demangle_topic("rr/add_two_intsReply").name, "/add_two_ints");
  EXPECT_EQ(demangle_topic("ros_discovery_info").kind, RosEntityKind::NotRos);
  EXPECT_EQ(demangle_topic("_fastdds_statistics_rtps_sent").kind, RosEntityKind::NotRos);
}

TEST(RosNames, DemangleTypes)
{
  EXPECT_EQ(demangle_type("std_msgs::msg::dds_::String_"), "std_msgs/msg/String");
  EXPECT_EQ(
    demangle_type("example_interfaces::srv::dds_::AddTwoInts_Request_"),
    "example_interfaces/srv/AddTwoInts_Request");
  EXPECT_EQ(demangle_type("HelloWorld"), "");
}

TEST(RosNames, UnknownNodeNameBecomesEmpty)
{
  // what rclcpp reports without the node's ros_discovery_info sample (#112)
  EXPECT_EQ(normalize_node_name("_NODE_NAMESPACE_UNKNOWN_/_NODE_NAME_UNKNOWN_"), "");
  EXPECT_EQ(normalize_node_name("/talker"), "/talker");
  EXPECT_EQ(normalize_node_name(""), "");
  EXPECT_EQ(fully_qualified_node_name("", "talker"), "/talker");
  EXPECT_EQ(fully_qualified_node_name("/", "talker"), "/talker");
  EXPECT_EQ(fully_qualified_node_name("/robot1", "talker"), "/robot1/talker");
  EXPECT_EQ(
    fully_qualified_node_name("_NODE_NAMESPACE_UNKNOWN_", "_NODE_NAME_UNKNOWN_"), kUnknownNodeName);
}

TEST(RosNames, GraphIsQueriedOnlyWhileItChanges)
{
  // the first frame, and the one-shot run, always query
  EXPECT_TRUE(should_refresh_graph(false, 0, 0, 60.0));
  // an endpoint or a ros_discovery_info sample since the last query
  EXPECT_TRUE(should_refresh_graph(true, 12, 11, 60.0));
  // the node names of the last endpoints may still be on their way
  EXPECT_TRUE(should_refresh_graph(true, 12, 12, kGraphRefreshGraceSeconds));
  // a quiet graph costs nothing
  EXPECT_FALSE(should_refresh_graph(true, 12, 12, kGraphRefreshGraceSeconds + 0.1));
}

TEST(RosNames, GraphNameWinsOverDiscoveryInfo)
{
  EXPECT_EQ(merge_node_name("/talker", "/other"), "/talker");
  EXPECT_EQ(merge_node_name("", "/talker"), "/talker");
  EXPECT_EQ(merge_node_name(kUnknownNodeName, "/talker"), "/talker");
  EXPECT_EQ(merge_node_name(kUnknownNodeName, ""), "");
  EXPECT_EQ(merge_node_name("", kUnknownNodeName), "");
}

TEST(RosNames, NodeNameTableReplacesAParticipantsEntries)
{
  const auto gid = [](uint8_t participant, uint8_t entity) {
      EndpointGid g{};
      g[0] = participant;
      g[15] = entity;
      return g;
    };
  const ParticipantPrefix p1{1}, p2{2};
  NodeNameTable table;
  table.update(p1, {{"", "talker", {gid(1, 4)}, {gid(1, 3)}}, {"/robot", "cam", {}, {gid(1, 7)}}});
  table.update(p2, {{"/", "listener", {gid(2, 4)}, {}}});
  EXPECT_EQ(table.size(), 4u);
  EXPECT_EQ(table.lookup(gid(1, 3)), "/talker");     // writer
  EXPECT_EQ(table.lookup(gid(1, 4)), "/talker");     // reader
  EXPECT_EQ(table.lookup(gid(1, 7)), "/robot/cam");
  EXPECT_EQ(table.lookup(gid(2, 4)), "/listener");
  EXPECT_EQ(table.lookup(gid(3, 4)), "");
  // the next sample of a participant lists all of its nodes: the camera node is gone
  table.update(p1, {{"", "talker", {gid(1, 4)}, {gid(1, 3), gid(1, 9)}}});
  EXPECT_EQ(table.size(), 4u);
  EXPECT_EQ(table.lookup(gid(1, 7)), "");
  EXPECT_EQ(table.lookup(gid(1, 9)), "/talker");
  EXPECT_EQ(table.lookup(gid(2, 4)), "/listener");   // other participants untouched
  table.update(p1, {});
  EXPECT_EQ(table.size(), 1u);
}

// ---- statistics overlay --------------------------------------------------------

namespace
{
StatsData stats_with(
  const Endpoint & w, std::vector<TrafficSample> traffic, bool delivered_to = false,
  const Endpoint * r = nullptr)
{
  StatsData s;
  s.enabled = true;
  s.participants_with_stats.insert(w.participant_guid_prefix);
  s.traffic = std::move(traffic);
  if (delivered_to && r) {
    s.delivered[{w.guid, r->guid}] = 1;
  }
  return s;
}
}  // namespace

/// A well-formed REP-2011 hash of `digit` repeated, as the rmw encodes it in USER_DATA.
std::string type_hash_of(char digit)
{
  return "RIHS01_" + std::string(64, digit);
}

TEST(Decision, TypeNameMismatchIsANonePairAndOutranksEverythingElse)
{
  const std::string HASH_A = type_hash_of('a');
  const std::string HASH_B = type_hash_of('b');
  Endpoint w = make(true, HOST_A, {shm(7415)});
  Endpoint r = make(false, HOST_A, {shm(7413)});
  r.dds_type = "std_msgs::msg::dds_::Int32_";
  // ... even where the QoS would not match either: the type name is checked first
  r.qos.reliability = "BEST_EFFORT";
  r.type_hash = HASH_B;
  w.type_hash = HASH_A;
  const Verdict v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_EQ(v.reasons, (std::vector<std::string>{"type-name-mismatch"}));
  EXPECT_TRUE(v.warnings.empty());   // no QoS and no hash code on top of it
}

TEST(Decision, TypeHashMismatchWarnsAndLeavesTheTransport)
{
  const std::string HASH_A = type_hash_of('a');
  const std::string HASH_B = type_hash_of('b');
  Endpoint w = make(true, HOST_A, {shm(7415)});
  Endpoint r = make(false, HOST_A, {shm(7413)});
  w.type_hash = HASH_A;
  r.type_hash = HASH_B;
  const Verdict v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);          // Fast DDS 2.x does carry the samples
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_TRUE(has(v.reasons, "both-shm-locators"));
  EXPECT_EQ(v.warnings, (std::vector<std::string>{"type-hash-mismatch"}));
}

TEST(Decision, TypeHashIsComparedOnlyWhenBothSidesAnnounceOne)
{
  const std::string HASH_A = type_hash_of('a');
  const std::string HASH_B = type_hash_of('b');
  Endpoint w = make(true, HOST_A, {shm(7415)});
  Endpoint r = make(false, HOST_A, {shm(7413)});
  EXPECT_TRUE(decide(w, r).warnings.empty());      // neither announces one (Humble)
  w.type_hash = HASH_A;
  EXPECT_TRUE(decide(w, r).warnings.empty());      // only the writer does
  r.type_hash = HASH_A;
  EXPECT_TRUE(decide(w, r).warnings.empty());      // the same hash
  r.type_hash = HASH_B;
  EXPECT_TRUE(has(decide(w, r).warnings, "type-hash-mismatch"));
}

/// An XTypes equivalence hash of `digit` repeated (14 bytes, lowercase hex).
std::string type_information_hash_of(char digit)
{
  return std::string(28, digit);
}

/// What a Fast DDS 3.x endpoint with a TypeObject announces: both identifiers.
void announce(Endpoint & e, char complete, char minimal)
{
  e.type_information_hash = type_information_hash_of(complete);
  e.type_information_minimal_hash = type_information_hash_of(minimal);
}

TEST(Decision, DifferingTypeInformationIsANonePairWhenOneSideAnnouncesNoRosHash)
{
  Endpoint w = make(true, HOST_A, {shm(7415)});
  Endpoint r = make(false, HOST_A, {shm(7413)});
  w.type_hash = type_hash_of('a');            // the ROS 2 side; the peer is not ROS
  announce(w, '1', '3');
  announce(r, '2', '4');
  const Verdict v = decide(w, r);
  // Fast DDS 3.x matches on the TypeInformation both announce, and never matches these (#213)
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_EQ(v.reasons, (std::vector<std::string>{"type-information-mismatch"}));
  EXPECT_TRUE(v.warnings.empty());
}

TEST(Decision, TypeInformationMatchesOnTheCompleteOrTheMinimalIdentifier)
{
  Endpoint w = make(true, HOST_A, {shm(7415)});
  Endpoint r = make(false, HOST_A, {shm(7413)});
  announce(w, '1', '3');
  announce(r, '1', '3');
  EXPECT_EQ(decide(w, r).transport, Transport::SHM);      // the same type
  announce(r, '2', '3');
  // only the type names or annotations differ: Fast DDS 3.x matches on the minimal one
  EXPECT_EQ(decide(w, r).transport, Transport::SHM);
  EXPECT_TRUE(decide(w, r).warnings.empty());
  announce(r, '1', '4');
  EXPECT_EQ(decide(w, r).transport, Transport::SHM);      // the complete one is enough
  announce(r, '2', '4');
  EXPECT_EQ(decide(w, r).transport, Transport::None);
}

TEST(Decision, AMinimalBandwidthPeerIsComparedOnTheMinimalIdentifier)
{
  Endpoint w = make(true, HOST_A, {shm(7415)});
  Endpoint r = make(false, HOST_A, {shm(7413)});
  announce(w, '1', '3');
  // fastdds.type_propagation=minimal_bandwidth: the complete identifier is TK_NONE
  r.type_information_minimal_hash = type_information_hash_of('3');
  EXPECT_EQ(decide(w, r).transport, Transport::SHM);
  r.type_information_minimal_hash = type_information_hash_of('4');
  EXPECT_EQ(decide(w, r).reasons, (std::vector<std::string>{"type-information-mismatch"}));
  // two minimal_bandwidth peers
  w.type_information_hash.clear();
  EXPECT_EQ(decide(w, r).transport, Transport::None);
  w.type_information_minimal_hash = type_information_hash_of('4');
  EXPECT_EQ(decide(w, r).transport, Transport::SHM);
}

TEST(Decision, TypeInformationIsComparedOnlyWhenBothSidesAnnounceOne)
{
  Endpoint w = make(true, HOST_A, {shm(7415)});
  Endpoint r = make(false, HOST_A, {shm(7413)});
  EXPECT_EQ(decide(w, r).transport, Transport::SHM);   // neither announces one (Fast DDS 2.x)
  announce(w, '1', '3');
  // only the writer does - a peer without a TypeObject, or of Fast DDS 2.x (#210): the type
  // name alone decides
  EXPECT_EQ(decide(w, r).transport, Transport::SHM);
  EXPECT_TRUE(decide(w, r).warnings.empty());
  r.dds_type = "other::msg::dds_::String_";
  EXPECT_EQ(decide(w, r).reasons, (std::vector<std::string>{"type-name-mismatch"}));
}

TEST(Decision, TheSameTypeUnderTwoNamesIsMatchedWhereBothAnnounceTypeInformation)
{
  Endpoint w = make(true, HOST_A, {shm(7415)});
  Endpoint r = make(false, HOST_A, {shm(7413)});
  r.dds_type = "other::msg::dds_::String_";
  announce(w, '1', '3');
  announce(r, '2', '3');              // the name is in the complete identifier only
  const Verdict v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_TRUE(has(v.reasons, "type-names-differ-same-type"));
  EXPECT_TRUE(v.warnings.empty());
  // different names and different types: the name says it in the user's terms (#85)
  announce(r, '2', '4');
  EXPECT_EQ(decide(w, r).reasons, (std::vector<std::string>{"type-name-mismatch"}));
}

TEST(Decision, TwoRosVersionsOfOneMessageAreANonePairOnFastDds3)
{
  Endpoint w = make(true, HOST_A, {shm(7415)});
  Endpoint r = make(false, HOST_A, {shm(7413)});
  w.type_hash = type_hash_of('a');
  r.type_hash = type_hash_of('b');
  // Fast DDS 2.x: no TypeInformation, the pair is matched and the rmw drops the samples
  Verdict v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_EQ(v.warnings, (std::vector<std::string>{"type-hash-mismatch"}));
  // Fast DDS 3.x: both identifiers differ with the REP-2011 hash (measured in #213)
  announce(w, '1', '3');
  announce(r, '2', '4');
  v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(v.reasons, (std::vector<std::string>{"type-information-mismatch"}));
  EXPECT_EQ(v.warnings, (std::vector<std::string>{"type-hash-mismatch"}));
  // one type: nothing to say
  r.type_hash = w.type_hash;
  announce(r, '1', '3');
  v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_TRUE(v.warnings.empty());
}

TEST(RosNames, TypeHashFromUserData)
{
  const std::string hash = "RIHS01_" +
    std::string("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
  EXPECT_EQ(parse_type_hash("typehash=" + hash + ";"), hash);
  EXPECT_EQ(parse_type_hash("key=value;typehash=" + hash + ";other=x;"), hash);
  EXPECT_EQ(parse_type_hash("typehash=" + hash), hash);          // no trailing separator
  EXPECT_EQ(parse_type_hash(""), "");
  EXPECT_EQ(parse_type_hash("key=value;"), "");                  // no such key
  EXPECT_EQ(parse_type_hash("mytypehash=" + hash + ";"), "");    // not the key either
  EXPECT_EQ(parse_type_hash("typehash=RIHS01_dead;"), "");       // too short
  EXPECT_EQ(parse_type_hash("typehash=RIHS02_" + hash.substr(7) + ";"), "");   // other version
  EXPECT_EQ(
    parse_type_hash("typehash=RIHS01_" + std::string(63, '0') + "X;"), "");    // not hex
  EXPECT_EQ(
    parse_type_hash("typehash=RIHS01_" + std::string(63, '0') + "A;"), "");    // uppercase
}

TEST(ApplyStats, TypeNameMismatchAttributesNoTrafficAndSaysSoWhenDelivered)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)}));
  eps[1].dds_type = "std_msgs::msg::dds_::Int32_";
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  ASSERT_EQ(topics[0].pairs.size(), 1u);
  // the participants do talk to each other - about other topics and about discovery
  auto stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 10, 1000.0}});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.verdict.transport, Transport::None);
  EXPECT_FALSE(has(p.verdict.reasons, "measured-shm-traffic"));
  EXPECT_TRUE(p.verdict.warnings.empty());

  // a delivery proof would mean Fast DDS matched them after all: never hidden
  topics = summarize(eps);
  stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 10, 1000.0}}, true, &eps[1]);
  apply_stats(topics, stats);
  EXPECT_TRUE(
    has(topics[0].pairs[0].verdict.warnings, "type-name-mismatch-but-delivered"));
}

TEST(ApplyStats, TypeInformationMismatchAttributesNoTrafficAndSaysSoWhenDelivered)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)}));
  announce(eps[0], '1', '3');
  announce(eps[1], '2', '4');
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  ASSERT_EQ(topics[0].pairs.size(), 1u);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 10, 1000.0}});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.verdict.transport, Transport::None);
  EXPECT_FALSE(has(p.verdict.reasons, "measured-shm-traffic"));
  EXPECT_TRUE(p.verdict.warnings.empty());

  topics = summarize(eps);
  stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 10, 1000.0}}, true, &eps[1]);
  apply_stats(topics, stats);
  EXPECT_EQ(
    topics[0].pairs[0].verdict.warnings,
    (std::vector<std::string>{"type-information-mismatch-but-delivered"}));
}

TEST(ApplyStats, MeasuredShmConfirmsPrediction)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  ASSERT_EQ(topics[0].pairs.size(), 1u);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 10, 1000.0}});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_TRUE(p.measured.available);
  ASSERT_EQ(p.measured.transports.size(), 1u);
  EXPECT_EQ(p.measured.transports[0], Transport::SHM);
  EXPECT_EQ(p.measured.packets, 10u);
  EXPECT_EQ(p.verdict.confidence, Confidence::Certain);
  EXPECT_TRUE(has(p.verdict.reasons, "measured-shm-traffic"));
  EXPECT_TRUE(p.verdict.warnings.empty());
}

TEST(ApplyStats, IpcSplitKeepsNoneDespiteShmTraffic)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(16161)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 16163), shm(16163)}));
  eps[0].participant_guid_prefix = "P1";
  eps[1].participant_guid_prefix = "P2";
  eps[0].participant_shm_visibility = ShmVisibility::Visible;
  eps[1].participant_shm_visibility = ShmVisibility::NotVisible;
  auto topics = summarize(eps);
  // the writer pushes into the reader's port in its own /dev/shm: counted, never delivered
  auto stats = stats_with(eps[0], {TrafficSample{"P1", shm(16163), 10, 1632.0}});
  apply_stats(topics, stats);
  auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.verdict.transport, Transport::None);
  EXPECT_EQ(p.verdict.confidence, Confidence::Certain);
  EXPECT_TRUE(has(p.verdict.reasons, "measured-shm-traffic"));
  EXPECT_EQ(p.verdict.warnings, (std::vector<std::string>{"shm-ipc-namespace-split"}));

  topics = summarize(eps);
  stats = stats_with(eps[0], {TrafficSample{"P1", shm(16163), 10, 1632.0}}, true, &eps[1]);
  apply_stats(topics, stats);
  EXPECT_TRUE(has(topics[0].pairs[0].verdict.warnings, "shm-ipc-namespace-split-but-delivered"));
  EXPECT_EQ(topics[0].pairs[0].verdict.transport, Transport::None);

  // nothing is expected to flow, so a writer without statistics is not worth a warning
  topics = summarize(eps);
  StatsData none;
  none.enabled = true;
  apply_stats(topics, none);
  EXPECT_EQ(
    topics[0].pairs[0].verdict.warnings, (std::vector<std::string>{"shm-ipc-namespace-split"}));
}

TEST(ApplyStats, IpcSplitWarnsAboutNonShmTrafficInTheWindow)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(16161)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 16163), shm(16163)}));
  eps[0].participant_guid_prefix = "P1";
  eps[1].participant_guid_prefix = "P2";
  eps[0].participant_shm_visibility = ShmVisibility::Visible;
  eps[1].participant_shm_visibility = ShmVisibility::NotVisible;
  const auto udp = udp4("10.0.0.1", 16163);
  const std::string split = "shm-ipc-namespace-split";
  const std::string non_shm = "shm-ipc-namespace-split-but-non-shm-traffic";
  auto verdict_with = [&eps](std::vector<TrafficSample> traffic, bool delivered) {
      auto topics = summarize(eps);
      const auto stats = stats_with(eps[0], std::move(traffic), delivered, &eps[1]);
      apply_stats(topics, stats);
      return topics[0].pairs[0].verdict;
    };

  // Fast DDS keeps same-host traffic of two SHM participants on SHM: UDP contradicts the split
  auto v = verdict_with(
    {TrafficSample{"P1", shm(16163), 10, 1632.0}, TrafficSample{"P1", udp, 4, 400.0}}, false);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_TRUE(has(v.reasons, "measured-udpv4-traffic"));
  EXPECT_EQ(v.warnings, (std::vector<std::string>{split, non_shm}));

  // UDP packets from before the observation only: the kind is measured, the link is quiet now
  v = verdict_with({TrafficSample{"P1", udp, 4, 400.0, 4, 400.0}}, false);
  EXPECT_TRUE(has(v.reasons, "measured-udpv4-traffic"));
  EXPECT_EQ(v.warnings, (std::vector<std::string>{split}));

  // SHM traffic alone is expected
  v = verdict_with({TrafficSample{"P1", shm(16163), 10, 1632.0}}, false);
  EXPECT_EQ(v.warnings, (std::vector<std::string>{split}));

  // a proven delivery is reported on its own
  v = verdict_with({TrafficSample{"P1", udp, 4, 400.0}}, true);
  EXPECT_EQ(
    v.warnings,
    (std::vector<std::string>{split, "shm-ipc-namespace-split-but-delivered", non_shm}));
  EXPECT_EQ(v.transport, Transport::None);

  // a data-sharing split whose reader has no SHM: the two participants' other endpoints use UDP
  std::vector<Endpoint> ds;
  ds.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}, DataSharingKind::On, {1}));
  ds.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7413)}, DataSharingKind::On, {1}));
  ds[0].participant_guid_prefix = "P1";
  ds[1].participant_guid_prefix = "P2";
  ds[0].datasharing_segment_visibility = ShmVisibility::Visible;
  ds[1].datasharing_segment_visibility = ShmVisibility::NotVisible;
  auto topics = summarize(ds);
  const auto stats = stats_with(ds[0], {TrafficSample{"P1", udp4("10.0.0.1", 7413), 4, 400.0}});
  apply_stats(topics, stats);
  const auto & dv = topics[0].pairs[0].verdict;
  EXPECT_EQ(dv.transport, Transport::None);
  EXPECT_FALSE(has(dv.reasons, "both-shm-locators"));
  EXPECT_TRUE(has(dv.reasons, "measured-udpv4-traffic"));
  EXPECT_EQ(dv.warnings, (std::vector<std::string>{split}));
}

TEST(ApplyStats, LoopbackReaderLocatorMatchesTrafficToLocalAddress)
{
  // A reader on the tool's host is announced with 127.0.0.1 (Fast DDS's localhost
  // transformation) while the remote writer's RTPS_SENT names the host's real address.
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_B, {udp4("192.168.1.6")}));
  eps.push_back(make(false, HOST_A, {udp4("127.0.0.1", 7413), shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  ASSERT_EQ(topics[0].pairs.size(), 1u);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", udp4("192.168.1.8", 7413), 7, 700.0}});
  apply_stats(topics, stats);   // without the host's addresses: nothing matches
  EXPECT_TRUE(topics[0].pairs[0].measured.transports.empty());
  EXPECT_TRUE(has(topics[0].pairs[0].verdict.warnings, "no-traffic-observed"));

  topics = summarize(eps);
  stats.local_addresses = {"192.168.1.8", "172.17.0.1"};
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.verdict.transport, Transport::UDPv4);
  ASSERT_EQ(p.measured.transports.size(), 1u);
  EXPECT_EQ(p.measured.transports[0], Transport::UDPv4);
  EXPECT_EQ(p.measured.packets, 7u);
  EXPECT_TRUE(has(p.verdict.reasons, "measured-udpv4-traffic"));
  EXPECT_FALSE(has(p.verdict.warnings, "no-traffic-observed"));
}

TEST(ApplyStats, MismatchWarnsWhenPacketsWentElsewhere)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  // predicted SHM, but packets only on the reader's UDPv4 locator
  auto stats = stats_with(eps[0], {TrafficSample{"P1", udp4("10.0.0.1", 7413), 5, 500.0}});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.verdict.transport, Transport::SHM);
  EXPECT_TRUE(has(p.verdict.reasons, "measured-udpv4-traffic"));
  EXPECT_TRUE(has(p.verdict.warnings, "measured-transport-mismatch"));
}

TEST(ApplyStats, TrafficToOtherLocatorsIsIgnored)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  // metatraffic port 7412 is not a locator of the reader; different source participant too
  auto stats = stats_with(
    eps[0], {
    TrafficSample{"P1", udp4("10.0.0.1", 7412), 5, 500.0},
    TrafficSample{"P9", shm(7413), 5, 500.0}});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_TRUE(p.measured.transports.empty());
  EXPECT_TRUE(has(p.verdict.warnings, "no-traffic-observed"));
  EXPECT_EQ(p.verdict.confidence, Confidence::Certain);   // prediction untouched
}

TEST(ApplyStats, NoStatsFromWriterParticipant)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  StatsData s;
  s.enabled = true;   // enabled but nobody publishes
  apply_stats(topics, s);
  const auto & p = topics[0].pairs[0];
  EXPECT_FALSE(p.measured.available);
  EXPECT_TRUE(has(p.verdict.warnings, "stats-not-enabled-on-writer"));
}

TEST(ApplyStats, DisabledStatsLeavesVerdictUntouched)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  auto topics = summarize(eps);
  StatsData s;
  apply_stats(topics, s);
  EXPECT_FALSE(topics[0].pairs[0].measured.available);
  EXPECT_TRUE(topics[0].pairs[0].verdict.warnings.empty());
}

TEST(ApplyStats, DataSharingConfirmedByDeliveryWithoutTraffic)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}, DataSharingKind::On, {1}));
  eps.push_back(make(false, HOST_A, {shm(7413)}, DataSharingKind::On, {1}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  ASSERT_EQ(topics[0].pairs[0].verdict.transport, Transport::DataSharing);
  auto stats = stats_with(eps[0], {}, true, &eps[1]);
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_TRUE(p.measured.delivered);
  EXPECT_EQ(p.verdict.confidence, Confidence::Certain);
  EXPECT_TRUE(has(p.verdict.reasons, "datasharing-confirmed-no-traffic"));
  EXPECT_FALSE(has(p.verdict.reasons, "datasharing-unverified-by-traffic"));
}

TEST(ApplyStats, DataSharingStaysLikelyWithParticipantTraffic)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}, DataSharingKind::On, {1}));
  eps.push_back(make(false, HOST_A, {shm(7413)}, DataSharingKind::On, {1}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 3, 300.0}}, true, &eps[1]);
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.verdict.transport, Transport::DataSharing);
  EXPECT_EQ(p.verdict.confidence, Confidence::Likely);
  EXPECT_TRUE(has(p.verdict.reasons, "datasharing-ambiguous-participant-traffic"));
}

TEST(ApplyStats, DataSharingConfirmedWhenDataCountDoesNotGrow)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}, DataSharingKind::On, {1}));
  eps.push_back(make(false, HOST_A, {shm(7413)}, DataSharingKind::On, {1}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  // heartbeats on the link, delivery proven, DATA_COUNT stayed at 5 during the window
  auto stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 3, 300.0}}, true, &eps[1]);
  stats.data_count[eps[0].guid] = DataCountSample{5, 5, 2};
  stats.statistics_writers.insert({"P1", kStatsDataCountTopic});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.verdict.transport, Transport::DataSharing);
  EXPECT_EQ(p.verdict.confidence, Confidence::Certain);
  EXPECT_TRUE(has(p.verdict.reasons, "datasharing-confirmed-no-data-submessages"));
  EXPECT_TRUE(p.measured.data_count_available);
  EXPECT_EQ(p.measured.data_submessages, 0u);
  EXPECT_EQ(p.measured.delivered_samples, 1u);
}

TEST(ApplyStats, DataSharingConfirmedWhenWriterNeverPublishedDataCount)
{
  // A writer that never sent a DATA submessage never publishes DATA_COUNT; the
  // discovered DATA_COUNT statistics writer of its participant stands in for "zero".
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}, DataSharingKind::On, {1}));
  eps.push_back(make(false, HOST_A, {shm(7413)}, DataSharingKind::On, {1}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 3, 300.0}}, true, &eps[1]);
  stats.statistics_writers.insert({"P1", kStatsDataCountTopic});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.verdict.confidence, Confidence::Certain);
  EXPECT_TRUE(has(p.verdict.reasons, "datasharing-confirmed-no-data-submessages"));
  EXPECT_EQ(p.measured.data_submessages, 0u);
}

TEST(ApplyStats, DataSharingNotUsedWhenDataSubmessagesWereSent)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}, DataSharingKind::On, {1}));
  eps.push_back(make(false, HOST_A, {shm(7413)}, DataSharingKind::On, {1}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 30, 30000.0}}, true, &eps[1]);
  stats.data_count[eps[0].guid] = DataCountSample{5, 25, 6};
  stats.statistics_writers.insert({"P1", kStatsDataCountTopic});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.verdict.transport, Transport::SHM);
  EXPECT_EQ(p.verdict.confidence, Confidence::Certain);
  EXPECT_TRUE(has(p.verdict.reasons, "datasharing-data-submessages-sent"));
  EXPECT_TRUE(has(p.verdict.reasons, "measured-shm-traffic"));
  EXPECT_TRUE(has(p.verdict.warnings, "datasharing-not-used"));
  EXPECT_EQ(p.measured.data_submessages, 20u);
}

TEST(ApplyStats, TwoDataSharingReadersGetTheSameVerdictInEitherPairOrder)   // #356
{
  for (const bool reversed : {false, true}) {
    SCOPED_TRACE(reversed ? "pairs reversed" : "pairs as summarized");
    std::vector<Endpoint> eps;
    eps.push_back(make(true, HOST_A, {shm(7415)}, DataSharingKind::On, {1}));
    eps.push_back(make(false, HOST_A, {shm(7413)}, DataSharingKind::On, {1}));
    eps.push_back(make(false, HOST_A, {shm(7417)}, DataSharingKind::On, {1}));
    eps[0].participant_guid_prefix = "P1";
    auto topics = summarize(eps);
    ASSERT_EQ(topics[0].pairs.size(), 2u);
    if (reversed) {std::reverse(topics[0].pairs.begin(), topics[0].pairs.end());}
    for (const auto & p : topics[0].pairs) {
      ASSERT_EQ(p.verdict.transport, Transport::DataSharing);
    }
    // delivery proven to both readers, SHM traffic to both, DATA_COUNT grew from 5 to 25
    auto stats = stats_with(
      eps[0],
      {TrafficSample{"P1", shm(7413), 30, 30000.0}, TrafficSample{"P1", shm(7417), 30, 30000.0}},
      true, &eps[1]);
    stats.delivered[{eps[0].guid, eps[2].guid}] = 1;
    stats.data_count[eps[0].guid] = DataCountSample{5, 25, 6};
    stats.statistics_writers.insert({"P1", kStatsDataCountTopic});
    apply_stats(topics, stats);
    // every reader of the writer was predicted data-sharing, so the DATA sent is a fact of
    // both pairs: judging the first one must not make the second one a mixed reader's
    for (const auto & p : topics[0].pairs) {
      SCOPED_TRACE(p.reader == &eps[1] ? "reader 7413" : "reader 7417");
      EXPECT_EQ(p.verdict.transport, Transport::SHM);
      EXPECT_EQ(p.verdict.confidence, Confidence::Certain);
      EXPECT_TRUE(has(p.verdict.reasons, "datasharing-data-submessages-sent"));
      EXPECT_TRUE(has(p.verdict.reasons, "measured-shm-traffic"));
      EXPECT_FALSE(has(p.verdict.reasons, "datasharing-ambiguous-mixed-readers"));
      EXPECT_TRUE(has(p.verdict.warnings, "datasharing-not-used"));
    }
    const auto & a = topics[0].pairs[0].verdict;
    const auto & b = topics[0].pairs[1].verdict;
    EXPECT_EQ(a.transport, b.transport);
    EXPECT_EQ(a.confidence, b.confidence);
    EXPECT_EQ(a.reasons, b.reasons);
    EXPECT_EQ(a.warnings, b.warnings);
  }
}

TEST(ApplyStats, DataSharingStaysLikelyWithMixedReaders)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}, DataSharingKind::On, {1}));
  eps.push_back(make(false, HOST_A, {shm(7413)}, DataSharingKind::On, {1}));
  eps.push_back(make(false, HOST_A, {shm(7417)}, DataSharingKind::Off));   // plain SHM reader
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  ASSERT_EQ(topics[0].pairs.size(), 2u);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 3, 300.0}}, true, &eps[1]);
  stats.data_count[eps[0].guid] = DataCountSample{5, 25, 6};   // DATA for the SHM reader
  stats.statistics_writers.insert({"P1", kStatsDataCountTopic});
  apply_stats(topics, stats);
  const auto & ds = *std::find_if(
    topics[0].pairs.begin(), topics[0].pairs.end(),
    [&](const Pair & q) {return q.reader == &eps[1];});
  EXPECT_EQ(ds.verdict.transport, Transport::DataSharing);
  EXPECT_EQ(ds.verdict.confidence, Confidence::Likely);
  EXPECT_TRUE(has(ds.verdict.reasons, "datasharing-ambiguous-mixed-readers"));
  EXPECT_TRUE(ds.verdict.warnings.empty());
}

TEST(ApplyStats, DataSharingSplitReaderGetsNoDataAndKeepsItsVerdict)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}, DataSharingKind::On, {1}));
  eps.push_back(make(false, HOST_A, {shm(7413)}, DataSharingKind::On, {1}));
  eps.push_back(make(false, HOST_A, {shm(7417)}, DataSharingKind::On, {1}));   // other /dev/shm
  eps[0].participant_guid_prefix = "P1";
  eps[1].participant_guid_prefix = "P2";
  eps[2].participant_guid_prefix = "P3";
  eps[0].datasharing_segment_visibility = ShmVisibility::Visible;
  eps[1].datasharing_segment_visibility = ShmVisibility::Visible;
  eps[2].datasharing_segment_visibility = ShmVisibility::NotVisible;
  auto topics = summarize(eps);
  ASSERT_EQ(topics[0].pairs.size(), 2u);
  // heartbeats to both readers, but no DATA through a transport
  auto stats = stats_with(
    eps[0], {TrafficSample{"P1", shm(7413), 3, 300.0}, TrafficSample{"P1", shm(7417), 3, 300.0}},
    true, &eps[1]);
  stats.data_count[eps[0].guid] = DataCountSample{5, 5, 6};
  stats.statistics_writers.insert({"P1", kStatsDataCountTopic});
  apply_stats(topics, stats);
  auto pair_of = [&](const Endpoint & reader) {
      return *std::find_if(
        topics[0].pairs.begin(), topics[0].pairs.end(),
        [&](const Pair & q) {return q.reader == &reader;});
    };
  // the split reader is not a transport reader: the other pair is still confirmed
  const auto ds = pair_of(eps[1]);
  EXPECT_EQ(ds.verdict.transport, Transport::DataSharing);
  EXPECT_EQ(ds.verdict.confidence, Confidence::Certain);
  EXPECT_TRUE(has(ds.verdict.reasons, "datasharing-confirmed-no-data-submessages"));
  // heartbeats to the split reader confirm nothing; it stays NONE
  const auto split = pair_of(eps[2]);
  EXPECT_EQ(split.verdict.transport, Transport::None);
  EXPECT_EQ(split.verdict.confidence, Confidence::Certain);
  EXPECT_EQ(split.verdict.warnings, (std::vector<std::string>{"shm-ipc-namespace-split"}));
  EXPECT_TRUE(has(split.verdict.reasons, "datasharing-reader-segment-not-visible"));
}

TEST(ApplyStats, DeliveredWithoutMeasuredTrafficIsItsOwnWarning)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  // traffic only to unrelated locators, but HISTORY_LATENCY proves delivery
  auto stats = stats_with(eps[0], {TrafficSample{"P1", shm(7001), 3, 300.0}}, true, &eps[1]);
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_TRUE(p.measured.delivered);
  EXPECT_TRUE(p.measured.transports.empty());
  EXPECT_TRUE(has(p.verdict.warnings, "delivered-without-measured-traffic"));
  EXPECT_FALSE(has(p.verdict.warnings, "no-traffic-observed"));
  EXPECT_EQ(p.verdict.confidence, Confidence::Certain);  // nothing measured, prediction stands
}

TEST(ApplyStats, DeliveredWithIdleLocatorsIsTheSameWarning)
{
  // #149: the reader's locator has RTPS_SENT samples from before the observation, none
  // during it, while HISTORY_LATENCY proves delivery: not idle, unmeasured.
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  TrafficSample t{"P1", shm(7413), 100, 10000.0};
  t.packets_first = 100;
  t.bytes_first = 10000.0;
  t.samples = 1;
  auto stats = stats_with(eps[0], {t}, true, &eps[1]);
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_TRUE(p.measured.delivered);
  EXPECT_EQ(p.measured.transports, (std::vector<Transport>{Transport::SHM}));
  EXPECT_EQ(p.measured.packets, 0u);
  EXPECT_TRUE(has(p.verdict.warnings, "delivered-without-measured-traffic"));
  EXPECT_EQ(p.verdict.confidence, Confidence::Certain);
  // without the proof the locator is simply idle
  auto quiet = summarize(eps);
  apply_stats(quiet, stats_with(eps[0], {t}));
  EXPECT_FALSE(has(quiet[0].pairs[0].verdict.warnings, "delivered-without-measured-traffic"));
}

TEST(ApplyStats, WindowDeltas)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(true, HOST_A, {shm(7419)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  eps[1].participant_guid_prefix = "P2";
  auto topics = summarize(eps);
  ASSERT_EQ(topics[0].pairs.size(), 2u);
  // cumulative 100 packets / 10000 bytes at the first sample, 130 / 13000 at the last
  TrafficSample t{"P1", shm(7413), 130, 13000.0};
  t.packets_first = 100;
  t.bytes_first = 10000.0;
  t.samples = 3;
  auto stats = stats_with(eps[0], {t});
  stats.participants_with_stats.insert("P2");
  apply_stats(topics, stats);
  const auto & topic = topics[0];
  const auto & p = *std::find_if(
    topic.pairs.begin(), topic.pairs.end(),
    [&](const Pair & q) {return q.writer == &eps[0];});
  EXPECT_EQ(p.measured.packets, 30u);            // during the observation
  EXPECT_DOUBLE_EQ(p.measured.bytes, 3000.0);
  EXPECT_EQ(p.measured.packets_total, 130u);     // since the participant started
  EXPECT_DOUBLE_EQ(p.measured.bytes_total, 13000.0);
  EXPECT_TRUE(has(p.verdict.reasons, "measured-shm-traffic"));
}

TEST(ApplyStats, WriterInstanceLimitSuspectedWhenTenLocatorsReported)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  std::vector<TrafficSample> traffic;
  for (uint32_t port = 8000; port < 8010; ++port) {   // 10 unrelated locators
    traffic.push_back(TrafficSample{"P1", udp4("10.0.0.1", port), 1, 100.0});
  }
  auto stats = stats_with(eps[0], traffic);
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_TRUE(p.measured.transports.empty());
  EXPECT_TRUE(has(p.verdict.warnings, "stats-writer-instance-limit-suspected"));
  EXPECT_FALSE(has(p.verdict.warnings, "no-traffic-observed"));
}

TEST(ApplyStats, NoWriterInstanceLimitSuspectedWithoutTheLimit)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  std::vector<TrafficSample> traffic;
  for (uint32_t port = 8000; port < 8010; ++port) {   // 10 unrelated locators
    traffic.push_back(TrafficSample{"P1", udp4("10.0.0.1", port), 1, 100.0});
  }
  auto stats = stats_with(eps[0], traffic);
  stats.writer_instance_limit = false;   // Fast DDS 3.5 and later
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_TRUE(p.measured.transports.empty());
  EXPECT_FALSE(has(p.verdict.warnings, "stats-writer-instance-limit-suspected"));
  EXPECT_TRUE(has(p.verdict.warnings, "no-traffic-observed"));
}

// ---- judge_measured(): the verdict half of apply_stats (#309) -------------------

namespace
{
Verdict predicted(
  Transport transport, std::vector<std::string> reasons = {},
  std::vector<std::string> warnings = {})
{
  Verdict v;
  v.transport = transport;
  v.confidence = Confidence::Likely;
  v.reasons = std::move(reasons);
  v.warnings = std::move(warnings);
  return v;
}

/// A writer with statistics; packets in the window when a kind carried them.
MeasuredFacts measured(std::vector<Transport> transports, bool delivered = false)
{
  MeasuredFacts f;
  f.available = true;
  f.delivered = delivered;
  f.transports = std::move(transports);
  f.packets_zero = f.transports.empty();
  return f;
}

using Codes = std::vector<std::string>;
}  // namespace

TEST(JudgeMeasured, LostPacketsAndClockSkewComeFirstWhateverTheVerdict)
{
  auto f = measured({}, true);
  f.packets_lost = true;
  f.clock_skew = true;
  auto none = predicted(Transport::None, {}, {"qos-incompatible"});
  judge_measured(none, f);
  EXPECT_EQ(
    none.warnings, (Codes{"qos-incompatible", "rtps-packets-lost", "latency-clock-skew-suspected",
      "qos-incompatible-but-delivered"}));
  auto g = measured({Transport::UDPv6});
  g.packets_lost = true;
  g.clock_skew = true;
  auto udp = predicted(Transport::UDPv4);
  judge_measured(udp, g);
  EXPECT_EQ(
    udp.warnings,
    (Codes{"rtps-packets-lost", "latency-clock-skew-suspected", "measured-transport-mismatch"}));
}

TEST(JudgeMeasured, APairFastDdsNeverMatchesOnlyReportsADelivery)
{
  const std::vector<std::pair<Verdict, std::string>> cases = {
    {predicted(Transport::None, {}, {"qos-incompatible"}), "qos-incompatible-but-delivered"},
    {predicted(Transport::None, {"type-name-mismatch"}), "type-name-mismatch-but-delivered"},
    {predicted(Transport::None, {"type-information-mismatch"}),
      "type-information-mismatch-but-delivered"},
    // the QoS first, then the name
    {predicted(Transport::None, {"type-name-mismatch"}, {"qos-incompatible"}),
      "qos-incompatible-but-delivered"},
  };
  for (const auto & [before, warning] : cases) {
    auto v = before;
    judge_measured(v, measured({Transport::SHM}));   // traffic alone says nothing
    EXPECT_EQ(v.transport, Transport::None);
    EXPECT_EQ(v.confidence, Confidence::Likely);
    EXPECT_EQ(v.reasons, before.reasons);
    EXPECT_EQ(v.warnings, before.warnings);
    judge_measured(v, measured({Transport::SHM}, true));
    Codes expected = before.warnings;
    expected.push_back(warning);
    EXPECT_EQ(v.reasons, before.reasons);
    EXPECT_EQ(v.warnings, expected);
  }
}

TEST(JudgeMeasured, AnIpcSplitStaysNoneAndOnlyAContradictionWarns)
{
  auto f = measured({Transport::SHM, Transport::UDPv4});
  f.non_shm_packets_in_window = true;
  auto one_shm = predicted(Transport::None, {}, {"shm-ipc-namespace-split"});
  judge_measured(one_shm, f);
  EXPECT_EQ(one_shm.transport, Transport::None);
  EXPECT_EQ(one_shm.reasons, (Codes{"measured-shm-traffic", "measured-udpv4-traffic"}));
  EXPECT_EQ(one_shm.warnings, (Codes{"shm-ipc-namespace-split"}));

  f.delivered = true;
  auto both_shm = predicted(Transport::None, {"both-shm-locators"}, {"shm-ipc-namespace-split"});
  judge_measured(both_shm, f);
  EXPECT_EQ(both_shm.transport, Transport::None);
  EXPECT_EQ(both_shm.confidence, Confidence::Likely);
  EXPECT_EQ(
    both_shm.warnings, (Codes{"shm-ipc-namespace-split", "shm-ipc-namespace-split-but-delivered",
      "shm-ipc-namespace-split-but-non-shm-traffic"}));
}

TEST(JudgeMeasured, AWriterWithoutStatisticsIsOnlyWarnedAbout)
{
  auto f = measured({Transport::SHM}, true);
  f.available = false;
  auto v = predicted(Transport::SHM, {"both-shm-locators"});
  judge_measured(v, f);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_EQ(v.confidence, Confidence::Likely);
  EXPECT_EQ(v.reasons, (Codes{"both-shm-locators"}));
  EXPECT_EQ(v.warnings, (Codes{"stats-not-enabled-on-writer"}));
}

TEST(JudgeMeasured, IntraProcessIsKeptWithoutPacketsAndDroppedWithThem)
{
  auto idle = predicted(Transport::SHM, {"intra-process"});
  judge_measured(idle, measured({}));
  EXPECT_EQ(idle.reasons, (Codes{"intra-process"}));
  EXPECT_EQ(idle.warnings, (Codes{"no-traffic-observed"}));

  auto delivered = predicted(Transport::SHM, {"intra-process"});
  judge_measured(delivered, measured({}, true));
  EXPECT_EQ(delivered.reasons, (Codes{"intra-process"}));
  EXPECT_TRUE(delivered.warnings.empty());
  EXPECT_EQ(delivered.confidence, Confidence::Likely);

  auto sent = predicted(Transport::SHM, {"intra-process"});
  judge_measured(sent, measured({Transport::UDPv4}));
  EXPECT_EQ(sent.reasons, (Codes{"measured-udpv4-traffic"}));
  EXPECT_EQ(sent.warnings, (Codes{"measured-transport-mismatch"}));
}

TEST(JudgeMeasured, DataSharingIsConfirmedReplacedOrKept)
{
  struct Case
  {
    MeasuredFacts facts;
    std::string reason;
    Confidence confidence;
  };
  auto with_data_count = [](bool all_readers_datasharing) {
      auto f = measured({Transport::SHM}, true);   // heartbeats
      f.data_count_available = true;
      f.all_readers_datasharing = all_readers_datasharing;
      return f;
    };
  const std::vector<Case> kept = {
    {measured({}, true), "datasharing-confirmed-no-traffic", Confidence::Certain},
    {with_data_count(false), "datasharing-ambiguous-mixed-readers", Confidence::Likely},
    {with_data_count(true), "datasharing-confirmed-no-data-submessages", Confidence::Certain},
    {measured({Transport::SHM}, true), "datasharing-ambiguous-participant-traffic",
      Confidence::Likely},
    {measured({Transport::SHM}), "datasharing-ambiguous-participant-traffic", Confidence::Likely},
    {measured({}), "datasharing-no-delivery-observed", Confidence::Likely},
  };
  for (const auto & c : kept) {
    auto v = predicted(Transport::DataSharing, {"datasharing-unverified-by-traffic"});
    judge_measured(v, c.facts);
    EXPECT_EQ(v.transport, Transport::DataSharing) << c.reason;
    EXPECT_EQ(v.confidence, c.confidence) << c.reason;
    EXPECT_EQ(v.reasons, (Codes{c.reason}));
    EXPECT_TRUE(v.warnings.empty()) << c.reason;
  }

  // DATA went through a transport although every reader is a data-sharing one
  auto f = measured({Transport::UDPv4}, true);
  f.data_count_available = true;
  f.all_readers_datasharing = true;
  f.data_submessages_zero = false;
  auto v = predicted(Transport::DataSharing, {"datasharing-unverified-by-traffic"});
  judge_measured(v, f);
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_EQ(v.reasons, (Codes{"datasharing-data-submessages-sent", "measured-udpv4-traffic"}));
  EXPECT_EQ(v.warnings, (Codes{"datasharing-not-used"}));
}

TEST(JudgeMeasured, NoTrafficAttributedSaysWhy)
{
  auto idle = predicted(Transport::UDPv4);
  judge_measured(idle, measured({}));
  EXPECT_EQ(idle.warnings, (Codes{"no-traffic-observed"}));
  auto delivered = predicted(Transport::UDPv4);
  judge_measured(delivered, measured({}, true));
  EXPECT_EQ(delivered.warnings, (Codes{"delivered-without-measured-traffic"}));
  auto f = measured({}, true);
  f.instance_limit_suspected = true;
  auto limited = predicted(Transport::UDPv4);
  judge_measured(limited, f);
  EXPECT_EQ(limited.warnings, (Codes{"stats-writer-instance-limit-suspected"}));
  for (const auto * v : {&idle, &delivered, &limited}) {
    EXPECT_EQ(v->confidence, Confidence::Likely);
    EXPECT_TRUE(v->reasons.empty());
  }
}

TEST(JudgeMeasured, TheMeasuredKindConfirmsOrContradicts)
{
  auto udp = [] {
      auto v = predicted(Transport::UDPv4);
      v.locator = udp4("10.0.0.2", 7413);
      return v;
    };
  auto f = measured({Transport::UDPv4});
  f.selected_locator_seen = true;
  auto confirmed = udp();
  judge_measured(confirmed, f);
  EXPECT_EQ(confirmed.confidence, Confidence::Certain);
  EXPECT_EQ(confirmed.reasons, (Codes{"measured-udpv4-traffic"}));
  EXPECT_TRUE(confirmed.warnings.empty());

  // the kind agrees, the selected locator carried nothing
  f.selected_locator_seen = false;
  auto elsewhere = udp();
  judge_measured(elsewhere, f);
  EXPECT_EQ(elsewhere.confidence, Confidence::Certain);
  EXPECT_EQ(elsewhere.warnings, (Codes{"measured-locator-mismatch"}));
  auto no_locator = predicted(Transport::UDPv4);   // none selected: nothing to compare
  judge_measured(no_locator, f);
  EXPECT_TRUE(no_locator.warnings.empty());

  // another kind: one warning, not also the locator's
  auto other = udp();
  judge_measured(other, measured({Transport::SHM}));
  EXPECT_EQ(other.confidence, Confidence::Likely);
  EXPECT_EQ(other.reasons, (Codes{"measured-shm-traffic"}));
  EXPECT_EQ(other.warnings, (Codes{"measured-transport-mismatch"}));

  // older RTPS_SENT samples name the kind, the window has no packet but a delivery
  auto g = measured({Transport::UDPv4}, true);
  g.packets_zero = true;
  g.selected_locator_seen = true;
  auto stale = udp();
  judge_measured(stale, g);
  EXPECT_EQ(stale.confidence, Confidence::Certain);
  EXPECT_EQ(stale.warnings, (Codes{"delivered-without-measured-traffic"}));
}

// ---- frame-to-frame diff (--watch) ----------------------------------------------

TEST(Diff, DetectsAddedRemovedAndChangedPairs)
{
  std::map<PairKey, PairState> prev, cur;
  PairState shm;
  shm.transport = Transport::SHM;
  PairState udp;
  udp.transport = Transport::UDPv4;
  PairState shm_measured = shm;
  shm_measured.measured = {Transport::SHM};

  prev[{"/a", "w1", "r1"}] = shm;   // unchanged
  prev[{"/a", "w1", "r2"}] = shm;   // changes transport
  prev[{"/b", "w2", "r3"}] = udp;   // removed
  cur[{"/a", "w1", "r1"}] = shm;
  cur[{"/a", "w1", "r2"}] = udp;
  cur[{"/c", "w3", "r4"}] = shm_measured;   // added

  auto c = diff(prev, cur);
  ASSERT_EQ(c.added.size(), 1u);
  EXPECT_EQ(c.added[0].topic, "/c");
  ASSERT_EQ(c.removed.size(), 1u);
  EXPECT_EQ(c.removed[0].reader_guid, "r3");
  ASSERT_EQ(c.changed.size(), 1u);
  EXPECT_EQ(c.changed[0].from.transport, Transport::SHM);
  EXPECT_EQ(c.changed[0].to.transport, Transport::UDPv4);
}

TEST(Diff, MeasuredAndWarningChangesCount)
{
  std::map<PairKey, PairState> prev, cur;
  PairState a;
  a.transport = Transport::SHM;
  PairState b = a;
  b.measured = {Transport::SHM};
  PairState c = a;
  c.warnings = {"no-traffic-observed"};
  prev[{"/t", "w", "r1"}] = a;
  prev[{"/t", "w", "r2"}] = a;
  cur[{"/t", "w", "r1"}] = b;
  cur[{"/t", "w", "r2"}] = c;
  auto d = diff(prev, cur);
  EXPECT_EQ(d.changed.size(), 2u);
  EXPECT_TRUE(d.added.empty());
  EXPECT_TRUE(d.removed.empty());
  EXPECT_TRUE(diff(cur, cur).empty());
}

TEST(Diff, PairStatesFromSnapshot)
{
  Snapshot snap;
  snap.endpoints.push_back(make(true, HOST_A, {shm()}));
  snap.endpoints.push_back(make(false, HOST_A, {shm()}));
  snap.topics = summarize(snap.endpoints);
  auto states = pair_states(snap);
  ASSERT_EQ(states.size(), 1u);
  EXPECT_EQ(states.begin()->first.topic, "/chatter");
  EXPECT_EQ(states.begin()->second.transport, Transport::SHM);
}

// ---- coverage of the remaining branches -----------------------------------------

namespace
{
Locator tcp4(const std::string & ip, uint32_t port = 7411)
{
  return Locator{LocatorKind::TCPv4, ip, port};
}
Locator tcp6(const std::string & ip, uint32_t port = 7411)
{
  return Locator{LocatorKind::TCPv6, ip, port};
}
Locator udp6(const std::string & ip, uint32_t port = 7411)
{
  return Locator{LocatorKind::UDPv6, ip, port};
}
}  // namespace

TEST(Decision, CrossHostTcpAndUdp6Locators)
{
  auto w4 = make(true, HOST_A, {tcp4("10.0.0.1"), shm()});
  auto r4 = make(false, HOST_B, {tcp4("10.0.0.2"), shm()});
  auto v = decide(w4, r4);
  EXPECT_EQ(v.transport, Transport::TCPv4);
  EXPECT_TRUE(has(v.reasons, "different-host"));
  EXPECT_TRUE(has(v.reasons, "common-tcpv4-locator"));
  EXPECT_TRUE(has(v.reasons, "shm-locators-ignored-across-hosts"));

  auto w6 = make(true, HOST_A, {tcp6("fd00::1")});
  auto r6 = make(false, HOST_B, {tcp6("fd00::2")});
  EXPECT_EQ(decide(w6, r6).transport, Transport::TCPv6);
  EXPECT_TRUE(has(decide(w6, r6).reasons, "common-tcpv6-locator"));

  auto wu6 = make(true, HOST_A, {udp6("fd00::1")});
  auto ru6 = make(false, HOST_B, {udp6("fd00::2")});
  EXPECT_EQ(decide(wu6, ru6).transport, Transport::UDPv6);
  EXPECT_TRUE(has(decide(wu6, ru6).reasons, "common-udpv6-locator"));
}

TEST(Decision, NoCommonTransportGivesNone)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1")});
  auto r = make(false, HOST_B, {tcp4("10.0.0.2")});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_TRUE(has(v.reasons, "no-common-transport"));
}

TEST(Decision, DataSharingQosBranches)
{
  // reader disabled
  auto w = make(true, HOST_A, {shm()}, DataSharingKind::Auto, {1});
  auto r = make(false, HOST_A, {shm()}, DataSharingKind::Off);
  EXPECT_TRUE(has(decide(w, r).reasons, "datasharing-disabled-reader"));
  EXPECT_EQ(decide(w, r).transport, Transport::SHM);
  // unknown on one side
  auto ru = make(false, HOST_A, {shm()}, DataSharingKind::Unknown);
  EXPECT_TRUE(has(decide(w, ru).reasons, "datasharing-qos-unknown"));
  // domain ids announced but disjoint: falls through to SHM
  auto rd = make(false, HOST_A, {shm()}, DataSharingKind::On, {2});
  auto v = decide(w, rd);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_TRUE(has(v.reasons, "datasharing-domain-ids-mismatch"));
  // one side without ids: still data-sharing, likely
  auto rn = make(false, HOST_A, {shm()}, DataSharingKind::On, {});
  auto vn = decide(w, rn);
  EXPECT_EQ(vn.transport, Transport::DataSharing);
  EXPECT_EQ(vn.confidence, Confidence::Likely);
  EXPECT_TRUE(has(vn.reasons, "datasharing-domain-ids-unknown"));
}

TEST(Decision, WriterWithoutShmLocatorOnSameHost)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1")});
  auto r = make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_TRUE(has(v.reasons, "writer-no-shm-locator"));
}

TEST(Model, ToStringCoversEveryValue)
{
  EXPECT_EQ(to_string(LocatorKind::TCPv4), "TCPv4");
  EXPECT_EQ(to_string(LocatorKind::TCPv6), "TCPv6");
  EXPECT_EQ(to_string(LocatorKind::UDPv6), "UDPv6");
  EXPECT_EQ(to_string(LocatorKind::Invalid), "INVALID");
  EXPECT_EQ(to_string(Transport::TCPv4), "TCPv4");
  EXPECT_EQ(to_string(Transport::TCPv6), "TCPv6");
  EXPECT_EQ(to_string(Transport::UDPv6), "UDPv6");
  EXPECT_EQ(to_string(Transport::DataSharing), "DATA_SHARING");
  EXPECT_EQ(to_string(Transport::None), "NONE");
  EXPECT_EQ(to_string(Confidence::Likely), "likely");
  EXPECT_EQ(to_string(DataSharingKind::On), "ON");
  EXPECT_EQ(to_string(DataSharingKind::Auto), "AUTO");
  EXPECT_EQ(to_string(DataSharingKind::Unknown), "UNKNOWN");
  EXPECT_EQ(host_id_hex(HostId{0x01, 0x0f, 0xaa, 0xbb}), "010faabb");
}

TEST(Codes, EveryKnownCodeHasADescriptionAndUnknownDoesNot)
{
  auto codes = known_codes();
  EXPECT_GT(codes.size(), 40u);
  for (const auto & c : codes) {
    EXPECT_NE(explain(c), "(no description)") << c;
  }
  EXPECT_EQ(explain("not-a-code"), "(no description)");
}

TEST(Codes, SnapshotCodesAreKnownAndFew)
{
  // check rejects these in forbid_codes: a code that moves to a pair must leave the list
  size_t snapshot = 0;
  for (const auto & c : known_codes()) {
    if (is_snapshot_code(c)) {++snapshot;}
  }
  EXPECT_EQ(snapshot, 15u);
  EXPECT_FALSE(is_snapshot_code("latency-clock-skew-suspected"));
  EXPECT_FALSE(is_snapshot_code("no-matching-reader"));
}

TEST(Codes, RemediesAreOneSentenceAndExplicitPerCode)
{
  // The table forces every entry to state a remedy or std::nullopt; here the content:
  // a remedy is one sentence that names what to change, a description no longer carries it.
  size_t with_remedy = 0;
  for (const auto & c : known_codes()) {
    auto r = remedy(c);
    if (!r) {continue;}
    ++with_remedy;
    EXPECT_FALSE(r->empty()) << c;
    EXPECT_EQ(r->back(), '.') << c << ": " << *r;
    EXPECT_LT(r->size(), 320u) << c << " is not a one-liner: " << *r;
  }
  EXPECT_GE(with_remedy, 25u);
  EXPECT_LT(with_remedy, known_codes().size()) << "some codes describe a normal state";
  EXPECT_FALSE(remedy("not-a-code").has_value());

  // codes that describe a normal state, a measured fact or ask for a bug report: nothing to fix
  for (const auto * c : {"same-host-guid", "both-shm-locators", "common-udpv4-locator",
      "measured-shm-traffic", "measured-transport-mismatch", "qos-incompatible-but-delivered",
      "qos-incompatible", "datasharing-confirmed-no-traffic", "shm-port-collision",
      "shm-reader-port-not-visible", "shm-writer-port-not-visible",
      "datasharing-reader-segment-not-visible", "datasharing-writer-segment-not-visible",
      "shm-ipc-namespace-split-but-delivered", "shm-ipc-namespace-split-but-non-shm-traffic",
      "buffer-companion-folded", "buffer-companion"})
  {
    EXPECT_FALSE(remedy(c).has_value()) << c;
  }
  // codes whose remedy is the whole point of --advise
  EXPECT_NE(remedy("shm-stale-files")->find("fastdds shm clean"), std::string::npos);
  EXPECT_NE(remedy("reader-no-shm-locator")->find("FASTDDS_BUILTIN_TRANSPORTS"), std::string::npos);
  EXPECT_NE(remedy("datasharing-disabled-writer")->find("data_sharing"), std::string::npos);
  EXPECT_NE(remedy("qos-incompatible-reliability")->find("create_subscription"), std::string::npos);
  EXPECT_NE(remedy("stats-not-enabled-on-writer")->find("FASTDDS_STATISTICS"), std::string::npos);
  EXPECT_NE(remedy("shm-ipc-namespace-split")->find("ipc: host"), std::string::npos);
  EXPECT_NE(remedy("shm-ipc-namespace-split")->find("data_sharing OFF"), std::string::npos);
  // the remedy moved out of the description: it is said once
  EXPECT_EQ(explain("shm-stale-files").find("fastdds shm clean"), std::string::npos);
  EXPECT_EQ(explain("shm-nearly-full").find("--shm-size"), std::string::npos);
  EXPECT_EQ(explain("no-traffic-observed").find("--timeout"), std::string::npos);
  EXPECT_EQ(explain("stats-not-enabled-on-writer").find("Start it"), std::string::npos);
}

TEST(Diff, AddedRemovedChanged)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  Snapshot a;
  a.endpoints = eps;
  a.topics = summarize(a.endpoints);
  auto before = pair_states(a);
  ASSERT_EQ(before.size(), 1u);

  // same pair measured on UDPv4 => changed; a second reader => added
  Snapshot b = a;
  b.endpoints.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7417)}));
  b.topics = summarize(b.endpoints);
  auto stats = stats_with(b.endpoints[0], {TrafficSample{"P1", udp4("10.0.0.1", 7413), 5, 500.0}});
  apply_stats(b.topics, stats);
  auto after = pair_states(b);
  ASSERT_EQ(after.size(), 2u);
  auto c = diff(before, after);
  EXPECT_EQ(c.added.size(), 1u);
  EXPECT_EQ(c.changed.size(), 1u);
  EXPECT_TRUE(c.removed.empty());
  EXPECT_FALSE(c.empty());
  EXPECT_EQ(c.changed[0].from.measured.size(), 0u);
  EXPECT_EQ(c.changed[0].to.measured.size(), 1u);
  EXPECT_TRUE(has(c.changed[0].to.warnings, "measured-transport-mismatch"));

  auto back = diff(after, before);
  EXPECT_EQ(back.removed.size(), 1u);
  EXPECT_EQ(back.changed.size(), 1u);
  EXPECT_TRUE(diff(after, after).empty());
}

TEST(ApplyStats, DataSharingNoDeliveryAndAmbiguousTraffic)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}, DataSharingKind::On, {1}));
  eps.push_back(make(false, HOST_A, {shm(7413)}, DataSharingKind::On, {1}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  ASSERT_EQ(topics[0].pairs[0].verdict.transport, Transport::DataSharing);
  // statistics available, nothing delivered, no traffic
  auto stats = stats_with(eps[0], {});
  apply_stats(topics, stats);
  EXPECT_TRUE(has(topics[0].pairs[0].verdict.reasons, "datasharing-no-delivery-observed"));
  EXPECT_EQ(topics[0].pairs[0].verdict.confidence, Confidence::Likely);
  // traffic on the link but no delivery proof and no DATA_COUNT
  topics = summarize(eps);
  stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 4, 400.0}});
  apply_stats(topics, stats);
  EXPECT_TRUE(has(topics[0].pairs[0].verdict.reasons, "datasharing-ambiguous-participant-traffic"));
  EXPECT_EQ(topics[0].pairs[0].verdict.transport, Transport::DataSharing);
}

TEST(ApplyStats, MeasuredTcpReasonAndDeliveredWithoutTraffic)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {tcp4("10.0.0.1")}));
  eps.push_back(make(false, HOST_B, {tcp4("10.0.0.2", 7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", tcp4("10.0.0.2", 7413), 3, 300.0}});
  apply_stats(topics, stats);
  EXPECT_TRUE(has(topics[0].pairs[0].verdict.reasons, "measured-tcpv4-traffic"));
  EXPECT_EQ(topics[0].pairs[0].verdict.confidence, Confidence::Certain);

  topics = summarize(eps);
  stats = stats_with(eps[0], {}, true, &eps[1]);
  apply_stats(topics, stats);
  EXPECT_TRUE(has(topics[0].pairs[0].verdict.warnings, "delivered-without-measured-traffic"));
  EXPECT_TRUE(topics[0].pairs[0].measured.delivered);
}

TEST(ApplyStats, MeasuredUdp6Tcp6AndUnknownLocatorKinds)
{
  using MakerT = std::function<Locator(const std::string &, uint32_t)>;
  for (auto [mk, code, tr] : std::vector<std::tuple<MakerT, std::string, Transport>>{
    {[](const std::string & ip, uint32_t port) {return udp6(ip, port);},
      "measured-udpv6-traffic", Transport::UDPv6},
    {[](const std::string & ip, uint32_t port) {return tcp6(ip, port);},
      "measured-tcpv6-traffic", Transport::TCPv6}})
  {
    std::vector<Endpoint> eps;
    eps.push_back(make(true, HOST_A, {mk("fd00::1", 7411)}));
    eps.push_back(make(false, HOST_B, {mk("fd00::2", 7413)}));
    eps[0].participant_guid_prefix = "P1";
    auto topics = summarize(eps);
    auto stats = stats_with(eps[0], {TrafficSample{"P1", mk("fd00::2", 7413), 2, 200.0}});
    apply_stats(topics, stats);
    EXPECT_TRUE(has(topics[0].pairs[0].verdict.reasons, code)) << code;
    ASSERT_EQ(topics[0].pairs[0].measured.transports.size(), 1u);
    EXPECT_EQ(topics[0].pairs[0].measured.transports[0], tr);
  }
  // a locator of unknown kind announced by the reader and reported by RTPS_SENT
  std::vector<Endpoint> eps;
  Locator odd{LocatorKind::Invalid, "?", 1};
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1")}));
  eps.push_back(make(false, HOST_B, {odd, udp4("10.0.0.2", 7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", odd, 2, 200.0}});
  apply_stats(topics, stats);
  EXPECT_TRUE(has(topics[0].pairs[0].verdict.reasons, "measured-unknown-traffic"));
  EXPECT_TRUE(has(topics[0].pairs[0].verdict.warnings, "measured-transport-mismatch"));
}

TEST(ApplyStats, WriterWithoutStatisticsIsWarnedAndSkipped)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  StatsData stats;
  stats.enabled = true;
  stats.participants_with_stats.insert("P-other");   // statistics arrive, but not from P1
  stats.traffic.push_back(TrafficSample{"P1", shm(7413), 10, 1000.0});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_FALSE(p.measured.available);
  EXPECT_TRUE(has(p.verdict.warnings, "stats-not-enabled-on-writer"));
  EXPECT_TRUE(p.measured.transports.empty() || p.measured.transports.size() == 1u);
  EXPECT_FALSE(has(p.verdict.reasons, "measured-shm-traffic"));
}

// ---- QoS request / offer --------------------------------------------------------------

namespace
{
std::pair<Endpoint, Endpoint> shm_pair()
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)});
  auto r = make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)});
  w.qos.reliability = "RELIABLE"; r.qos.reliability = "RELIABLE";
  w.qos.durability = "VOLATILE"; r.qos.durability = "VOLATILE";
  return {w, r};
}
}  // namespace

TEST(QosMatching, CompatibleDefaults)
{
  auto [w, r] = shm_pair();
  EXPECT_TRUE(qos_incompatibilities(w, r).empty());
  EXPECT_EQ(decide(w, r).transport, Transport::SHM);
  // reliable writer, best-effort reader is fine; transient-local writer, volatile reader too
  r.qos.reliability = "BEST_EFFORT";
  w.qos.durability = "TRANSIENT_LOCAL";
  EXPECT_TRUE(qos_incompatibilities(w, r).empty());
}

TEST(QosMatching, ReliabilityAndDurability)
{
  auto [w, r] = shm_pair();
  w.qos.reliability = "BEST_EFFORT";
  EXPECT_EQ(qos_incompatibilities(w, r), (std::vector<std::string>{"reliability"}));
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_EQ(v.reasons, (std::vector<std::string>{"qos-incompatible-reliability"}));
  EXPECT_TRUE(has(v.warnings, "qos-incompatible"));

  w.qos.reliability = "RELIABLE";
  r.qos.durability = "TRANSIENT_LOCAL";
  EXPECT_EQ(qos_incompatibilities(w, r), (std::vector<std::string>{"durability"}));
  w.qos.durability = "TRANSIENT";
  EXPECT_TRUE(qos_incompatibilities(w, r).empty());
  r.qos.durability = "PERSISTENT";
  EXPECT_EQ(qos_incompatibilities(w, r), (std::vector<std::string>{"durability"}));
  r.qos.durability = "UNKNOWN";   // not judged
  EXPECT_TRUE(qos_incompatibilities(w, r).empty());
}

TEST(QosMatching, DeadlineLivelinessOwnershipPartition)
{
  auto [w, r] = shm_pair();
  r.qos.deadline_s = 0.5;          // reader wants 2 Hz, writer promises nothing (infinite)
  EXPECT_EQ(qos_incompatibilities(w, r), (std::vector<std::string>{"deadline"}));
  w.qos.deadline_s = 0.5;
  EXPECT_TRUE(qos_incompatibilities(w, r).empty());
  w.qos.deadline_s = 0.1;
  EXPECT_TRUE(qos_incompatibilities(w, r).empty());

  r.qos.liveliness = "MANUAL_BY_TOPIC";
  EXPECT_EQ(qos_incompatibilities(w, r), (std::vector<std::string>{"liveliness"}));
  w.qos.liveliness = "MANUAL_BY_TOPIC";
  EXPECT_TRUE(qos_incompatibilities(w, r).empty());
  r.qos.liveliness_lease_s = 1.0;   // writer lease infinite > reader lease
  EXPECT_EQ(qos_incompatibilities(w, r), (std::vector<std::string>{"liveliness"}));
  w.qos.liveliness_lease_s = 0.5;
  EXPECT_TRUE(qos_incompatibilities(w, r).empty());

  r.qos.ownership = "EXCLUSIVE";
  EXPECT_EQ(qos_incompatibilities(w, r), (std::vector<std::string>{"ownership"}));
  w.qos.ownership = "EXCLUSIVE";
  EXPECT_TRUE(qos_incompatibilities(w, r).empty());

  w.qos.partitions = {"robot1"};
  EXPECT_EQ(qos_incompatibilities(w, r), (std::vector<std::string>{"partition"}));
  r.qos.partitions = {"robot*"};    // pattern on either side
  EXPECT_TRUE(qos_incompatibilities(w, r).empty());
  r.qos.partitions = {"robot2", "other"};
  EXPECT_EQ(qos_incompatibilities(w, r), (std::vector<std::string>{"partition"}));
  w.qos.partitions = {};
  r.qos.partitions = {""};          // explicit default partition matches the empty list
  EXPECT_TRUE(qos_incompatibilities(w, r).empty());

  // several policies at once, in a fixed order
  w = shm_pair().first; r = shm_pair().second;
  w.qos.reliability = "BEST_EFFORT";
  r.qos.durability = "TRANSIENT_LOCAL";
  r.qos.ownership = "EXCLUSIVE";
  auto v = decide(w, r);
  EXPECT_EQ(
    v.reasons, (std::vector<std::string>{
    "qos-incompatible-reliability", "qos-incompatible-durability", "qos-incompatible-ownership"}));
}

TEST(ApplyStats, IncompatiblePairDeliveredIsReported)
{
  auto [w, r] = shm_pair();
  w.qos.reliability = "BEST_EFFORT";
  w.participant_guid_prefix = "P1";
  std::vector<Endpoint> eps{w, r};
  auto topics = summarize(eps);
  ASSERT_EQ(topics[0].pairs[0].verdict.transport, Transport::None);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", shm(7413), 5, 500.0}});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.verdict.transport, Transport::None);          // no measured-transport overlay
  EXPECT_FALSE(has(p.verdict.warnings, "measured-transport-mismatch"));
  EXPECT_FALSE(has(p.verdict.warnings, "qos-incompatible-but-delivered"));

  topics = summarize(eps);
  stats = stats_with(eps[0], {}, true, &eps[1]);
  apply_stats(topics, stats);
  EXPECT_TRUE(has(topics[0].pairs[0].verdict.warnings, "qos-incompatible-but-delivered"));
}

TEST(ApplyStats, LatencyPerPairTopicMaxAndClockSkew)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7417), shm(7417)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  ASSERT_EQ(topics[0].pairs.size(), 2u);
  auto stats = stats_with(
    eps[0], {TrafficSample{"P1", shm(7413), 3, 300.0}, TrafficSample{"P1", shm(7417), 3, 300.0}});
  LatencyStat a;
  a.add(0.0004); a.add(0.0006); a.add(0.0013);
  stats.latency[{eps[0].guid, eps[1].guid}] = a;
  stats.delivered[{eps[0].guid, eps[1].guid}] = 3;
  LatencyStat b;
  b.add(-0.002); b.add(-0.001);      // reader clock behind the writer's
  stats.latency[{eps[0].guid, eps[2].guid}] = b;
  apply_stats(topics, stats);
  const auto & p0 = topics[0].pairs[0];
  ASSERT_TRUE(p0.measured.latency_available);
  EXPECT_NEAR(p0.measured.latency.mean(), 0.0007666, 1e-6);
  EXPECT_DOUBLE_EQ(p0.measured.latency.max, 0.0013);
  EXPECT_DOUBLE_EQ(p0.measured.latency.min, 0.0004);
  EXPECT_DOUBLE_EQ(p0.measured.latency.last, 0.0013);
  EXPECT_EQ(p0.measured.latency.samples, 3u);
  EXPECT_FALSE(has(p0.verdict.warnings, "latency-clock-skew-suspected"));
  const auto & p1 = topics[0].pairs[1];
  EXPECT_TRUE(has(p1.verdict.warnings, "latency-clock-skew-suspected"));
  EXPECT_TRUE(topics[0].latency_available);
  EXPECT_NEAR(topics[0].latency, 0.0007666, 1e-6);   // the slowest pair's mean
  // no latency samples at all
  topics = summarize(eps);
  apply_stats(topics, stats_with(eps[0], {}));
  EXPECT_FALSE(topics[0].pairs[0].measured.latency_available);
  EXPECT_FALSE(topics[0].latency_available);
}

TEST(Decision, SameHostLocatorsHiddenOnOldFastDds)
{
  // what Fast DDS 2.6 shows of a same-host writer
  auto w = make(true, HOST_A, {shm(7411)});
  auto r = make(false, HOST_A, {udp4("127.0.0.1", 7413)});   // a UDP-only reader
  EXPECT_EQ(decide(w, r).transport, Transport::None);        // without the flag: no common kind
  w.same_host_locators_filtered = true;
  r.same_host_locators_filtered = true;
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_EQ(v.confidence, Confidence::Likely);
  EXPECT_TRUE(has(v.reasons, "same-host-locators-hidden"));
  // both sides SHM: still SHM; both UDP-only: still UDPv4 certain
  auto r2 = make(false, HOST_A, {shm(7413)});
  r2.same_host_locators_filtered = true;
  EXPECT_EQ(decide(w, r2).transport, Transport::SHM);
  auto w3 = make(true, HOST_A, {udp4("127.0.0.1", 7411)});
  w3.same_host_locators_filtered = true;
  EXPECT_EQ(decide(w3, r).transport, Transport::UDPv4);
  EXPECT_EQ(decide(w3, r).confidence, Confidence::Certain);
}

TEST(Decision, LocalLocatorsHiddenAcrossHostsOnOldFastDds)
{
  // #430: what Fast DDS 2.6 shows of an endpoint on the tool's host, its peer on another host
  auto local_r = make(false, HOST_A, {shm(21661)});
  auto remote_w = make(true, HOST_B, {udp4("10.0.0.2", 7411)});
  local_r.same_host_locators_filtered = remote_w.same_host_locators_filtered = true;
  local_r.on_tool_host = true;
  auto v = decide(remote_w, local_r);
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_EQ(v.confidence, Confidence::Likely);
  EXPECT_EQ(v.locator.kind, LocatorKind::Invalid);
  EXPECT_TRUE(has(v.reasons, "different-host"));
  EXPECT_TRUE(has(v.reasons, "local-locators-hidden"));
  EXPECT_FALSE(has(v.reasons, "no-common-transport"));
  EXPECT_FALSE(has(v.reasons, "remote-udpv6-only"));
  // the other direction: a writer here, a reader there
  auto local_w = make(true, HOST_A, {shm(21661)});
  auto remote_r = make(false, HOST_B, {udp4("10.0.0.2", 7413)});
  local_w.same_host_locators_filtered = remote_r.same_host_locators_filtered = true;
  local_w.on_tool_host = true;
  v = decide(local_w, remote_r);
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_EQ(v.confidence, Confidence::Likely);
  EXPECT_TRUE(has(v.reasons, "different-host"));
  EXPECT_TRUE(has(v.reasons, "local-locators-hidden"));
  EXPECT_FALSE(has(v.reasons, "no-common-transport"));
  // a peer with UDPv4 and UDPv6 gets UDPv4; one with UDPv6 alone gets UDPv6
  remote_r.unicast.push_back({LocatorKind::UDPv6, "fe80::2", 7413});
  EXPECT_EQ(decide(local_w, remote_r).transport, Transport::UDPv4);
  remote_r.unicast = {{LocatorKind::UDPv6, "fe80::2", 7413}};
  v = decide(local_w, remote_r);
  EXPECT_EQ(v.transport, Transport::UDPv6);
  EXPECT_EQ(v.confidence, Confidence::Likely);
  EXPECT_TRUE(has(v.reasons, "local-locators-hidden"));
  EXPECT_TRUE(has(v.reasons, "remote-udpv6-only"));
  // a peer with no UDP locator: nothing to fall back to
  remote_r.unicast = {{LocatorKind::TCPv4, "10.0.0.2", 7413}};
  EXPECT_EQ(decide(local_w, remote_r).transport, Transport::None);
}

TEST(Decision, LocalLocatorsShownAcrossHostsStayNone)
{
  // without the flag (Fast DDS >= 2.10), an SHM-only end has no network transport at all
  auto local_r = make(false, HOST_A, {shm(21661)});
  auto remote_w = make(true, HOST_B, {udp4("10.0.0.2", 7411)});
  auto v = decide(remote_w, local_r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_TRUE(has(v.reasons, "different-host"));
  EXPECT_TRUE(has(v.reasons, "no-common-transport"));
  EXPECT_FALSE(has(v.reasons, "local-locators-hidden"));
  // with the flag, but both ends show nothing but SHM: no network locator of either is known
  auto remote_shm = make(true, HOST_B, {shm(7411)});
  local_r.same_host_locators_filtered = remote_shm.same_host_locators_filtered = true;
  local_r.on_tool_host = true;
  EXPECT_EQ(decide(remote_shm, local_r).transport, Transport::None);
  // #430 review: on Humble the flag is on every endpoint; an end on another host that shows
  // only SHM (FASTDDS_BUILTIN_TRANSPORTS=SHM there) really has no network locator, so a pair
  // with a UDP-only end here stays NONE, in both directions
  auto local_udp_r = make(false, HOST_A, {udp4("10.0.0.1", 7413)});
  local_udp_r.same_host_locators_filtered = local_udp_r.on_tool_host = true;
  v = decide(remote_shm, local_udp_r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_TRUE(has(v.reasons, "no-common-transport"));
  EXPECT_FALSE(has(v.reasons, "local-locators-hidden"));
  auto remote_shm_r = make(false, HOST_B, {shm(7413)});
  auto local_udp_w = make(true, HOST_A, {udp4("10.0.0.1", 7411)});
  remote_shm_r.same_host_locators_filtered = true;
  local_udp_w.same_host_locators_filtered = local_udp_w.on_tool_host = true;
  v = decide(local_udp_w, remote_shm_r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_FALSE(has(v.reasons, "local-locators-hidden"));
}

TEST(ApplyStats, ReliabilityCountersAndLostPackets)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}));
  eps.push_back(make(false, HOST_B, {udp4("10.0.0.2", 7413)}));
  eps[0].participant_guid_prefix = "P1";
  eps[1].participant_guid_prefix = "P2";
  eps[1].multicast = {udp4("239.255.0.1", 7400)};
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", udp4("10.0.0.2", 7413), 50, 5000.0}});
  stats.statistics_writers.insert({"P2", kStatsRtpsLostTopic});
  // the reader's participant missed 3 packets from the writer's participant on its unicast
  // locator during the window
  stats.lost.push_back(TrafficSample{"P1", udp4("10.0.0.2", 7413), 7, 700.0, 4, 400.0, 2, "P2"});
  // not counted: the reversed shape (the writer's participant missing packets from the
  // reader's participant on its own locator) ...
  stats.lost.push_back(TrafficSample{"P2", udp4("10.0.0.1", 7411), 100, 0.0, 0, 0.0, 2, "P1"});
  // ... the reader's multicast locator ...
  stats.lost.push_back(
    TrafficSample{"P1", udp4("239.255.0.1", 7400), 100, 0.0, 0, 0.0, 2, "P2"});
  // ... and another receiver of the same locator
  stats.lost.push_back(TrafficSample{"P1", udp4("10.0.0.2", 7413), 100, 0.0, 0, 0.0, 2, "P9"});
  stats.resent_datas[eps[0].guid] = DataCountSample{10, 12, 2};
  stats.heartbeats[eps[0].guid] = DataCountSample{0, 40, 5};
  stats.gaps[eps[0].guid] = DataCountSample{1, 1, 2};
  stats.acknacks[eps[1].guid] = DataCountSample{5, 9, 3};
  stats.nackfrags[eps[1].guid] = DataCountSample{0, 0, 1};
  apply_stats(topics, stats);
  {
    const auto & r = topics[0].pairs[0].measured.reliability;
    EXPECT_TRUE(r.available);
    EXPECT_TRUE(r.lost_available);
    EXPECT_EQ(r.lost_packets, 3u);
    EXPECT_EQ(r.resent, 2u);
    EXPECT_EQ(r.heartbeats, 40u);
    EXPECT_EQ(r.gaps, 0u);
    EXPECT_EQ(r.acknacks, 4u);
    EXPECT_EQ(r.nackfrags, 0u);
    EXPECT_TRUE(has(topics[0].pairs[0].verdict.warnings, "rtps-packets-lost"));
    EXPECT_TRUE(topics[0].reliability_available);
    EXPECT_TRUE(topics[0].lost_available);
    EXPECT_EQ(topics[0].lost_packets, 3u);
    EXPECT_EQ(topics[0].resent, 2u);
  }

  // two pairs between the same participants: the loss belongs to the participant pair, so
  // both pairs show it and the topic counts it once
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}));
  eps[2].participant_guid_prefix = "P1";
  topics = summarize(eps);
  apply_stats(topics, stats);
  ASSERT_EQ(topics[0].pairs.size(), 2u);
  for (const auto & p : topics[0].pairs) {
    EXPECT_EQ(p.measured.reliability.lost_packets, 3u);
    EXPECT_TRUE(has(p.verdict.warnings, "rtps-packets-lost"));
  }
  EXPECT_EQ(topics[0].lost_packets, 3u);
  eps.pop_back();

  // loopback: the reader next to the tool is announced as 127.0.0.1, the remote writer
  // addresses its real address
  eps[1].unicast = {udp4("127.0.0.1", 7413)};
  topics = summarize(eps);
  stats.local_addresses = {"10.0.0.2"};
  apply_stats(topics, stats);
  EXPECT_EQ(topics[0].pairs[0].measured.reliability.lost_packets, 3u);

  // the reader's participant publishes RTPS_LOST but reported no gap: nothing lost
  stats.lost.clear();
  topics = summarize(eps);
  apply_stats(topics, stats);
  {
    const auto & r = topics[0].pairs[0].measured.reliability;
    EXPECT_TRUE(r.lost_available);
    EXPECT_EQ(r.lost_packets, 0u);
    EXPECT_FALSE(has(topics[0].pairs[0].verdict.warnings, "rtps-packets-lost"));
    EXPECT_TRUE(topics[0].lost_available);
    EXPECT_EQ(topics[0].lost_packets, 0u);
  }

  // without its RTPS_LOST writer the loss is unknown; the other counters stay
  stats.statistics_writers.clear();
  topics = summarize(eps);
  apply_stats(topics, stats);
  {
    const auto & r = topics[0].pairs[0].measured.reliability;
    EXPECT_TRUE(r.available);
    EXPECT_FALSE(r.lost_available);
    EXPECT_EQ(r.resent, 2u);
    EXPECT_EQ(r.acknacks, 4u);
    EXPECT_TRUE(topics[0].reliability_available);
    EXPECT_FALSE(topics[0].lost_available);
    EXPECT_EQ(topics[0].resent, 2u);
  }

  // no counters at all
  topics = summarize(eps);
  apply_stats(topics, stats_with(eps[0], {}));
  EXPECT_FALSE(topics[0].pairs[0].measured.reliability.available);
  EXPECT_FALSE(topics[0].pairs[0].measured.reliability.lost_available);
  EXPECT_FALSE(topics[0].reliability_available);
  EXPECT_FALSE(topics[0].lost_available);
  EXPECT_FALSE(has(topics[0].pairs[0].verdict.warnings, "rtps-packets-lost"));
}

TEST(Decision, SelectedLocatorIsTheMatchingReaderLocator)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1")});
  auto r = make(false, HOST_B, {udp4("10.0.0.2", 7413)});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_TRUE(v.locator == udp4("10.0.0.2", 7413));
  EXPECT_FALSE(v.locator_multicast);
}

TEST(Decision, ShmVerdictSelectsTheReadersShmLocator)
{
  // The reader's SHM locator names the /dev/shm port the writer writes into, so it is
  // selected the same way a network locator is.
  auto w = make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)});
  auto r = make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)});
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_TRUE(v.locator == shm(7413));
  EXPECT_FALSE(v.locator_multicast);
}

TEST(Decision, NoSelectedLocatorWhenThereIsNoPath)
{
  auto w6 = make(true, HOST_A, {udp4("10.0.0.1")});
  auto r6 = make(false, HOST_B, {Locator{LocatorKind::UDPv6, "::1", 7411}});
  auto none_verdict = decide(w6, r6);
  EXPECT_EQ(none_verdict.transport, Transport::None);
  EXPECT_EQ(none_verdict.locator.kind, LocatorKind::Invalid);
}

TEST(Decision, SelectedLocatorCanBeMulticast)
{
  auto w = make(true, HOST_A, {udp4("10.0.0.1")});
  auto r = make(false, HOST_B, {});
  r.multicast.push_back(udp4("239.255.0.1", 7400));
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_TRUE(v.locator == udp4("239.255.0.1", 7400));
  EXPECT_TRUE(v.locator_multicast);
}

TEST(ApplyStats, MeasuredLocatorsBreakDownTheTraffic)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  auto stats = stats_with(
    eps[0], {TrafficSample{"P1", shm(7413), 10, 1000.0},
      TrafficSample{"P1", udp4("10.0.0.1", 7413), 4, 400.0}});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  ASSERT_EQ(p.measured.locators.size(), 2u);
  uint64_t packets = 0;
  double bytes = 0.0;
  for (const auto & ml : p.measured.locators) {
    packets += ml.packets;
    bytes += ml.bytes;
  }
  EXPECT_EQ(packets, p.measured.packets);   // the entries are a breakdown of the total
  EXPECT_DOUBLE_EQ(bytes, p.measured.bytes);
  EXPECT_EQ(p.measured.packets, 14u);
  // the SHM locator the verdict selected did carry packets
  EXPECT_TRUE(p.verdict.locator == shm(7413));
  EXPECT_FALSE(has(p.verdict.warnings, "measured-locator-mismatch"));
}

TEST(ApplyStats, TransportMismatchDoesNotAlsoReportALocatorMismatch)
{
  // Predicted SHM, packets only on the reader's UDPv4 locator: the kind is already
  // wrong, and saying the locator is wrong too would report one fact twice.
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)}));
  eps.push_back(make(false, HOST_A, {udp4("10.0.0.1", 7413), shm(7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", udp4("10.0.0.1", 7413), 5, 500.0}});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_TRUE(has(p.verdict.warnings, "measured-transport-mismatch"));
  EXPECT_FALSE(has(p.verdict.warnings, "measured-locator-mismatch"));
}

TEST(ApplyStats, LocatorMismatchWhenTheSelectedLocatorCarriedNothing)
{
  // Multi-homed reader: the prediction selects the first announced locator, the packets
  // went to the second one. The transport kind still agrees.
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_B, {udp4("192.168.1.6")}));
  eps.push_back(make(false, HOST_A, {udp4("192.168.1.20", 7413), udp4("10.0.0.5", 7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", udp4("10.0.0.5", 7413), 9, 900.0}});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_TRUE(p.verdict.locator == udp4("192.168.1.20", 7413));
  EXPECT_EQ(p.verdict.transport, Transport::UDPv4);
  EXPECT_FALSE(has(p.verdict.warnings, "measured-transport-mismatch"));
  EXPECT_TRUE(has(p.verdict.warnings, "measured-locator-mismatch"));
}

TEST(ApplyStats, NoLocatorMismatchWhenTheSelectedLocatorAlsoCarriedTraffic)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_B, {udp4("192.168.1.6")}));
  eps.push_back(make(false, HOST_A, {udp4("192.168.1.20", 7413), udp4("10.0.0.5", 7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  auto stats = stats_with(
    eps[0], {TrafficSample{"P1", udp4("192.168.1.20", 7413), 9, 900.0},
      TrafficSample{"P1", udp4("10.0.0.5", 7413), 3, 300.0}});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  ASSERT_EQ(p.measured.locators.size(), 2u);
  EXPECT_FALSE(has(p.verdict.warnings, "measured-locator-mismatch"));
}

TEST(ApplyStats, LoopbackRewriteIsNotALocatorMismatch)
{
  // The reader is announced as 127.0.0.1 while the remote writer's RTPS_SENT names the
  // host's real address: the same locator, spelled two ways.
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_B, {udp4("192.168.1.6")}));
  eps.push_back(make(false, HOST_A, {udp4("127.0.0.1", 7413)}));
  eps[0].participant_guid_prefix = "P1";
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {TrafficSample{"P1", udp4("192.168.1.8", 7413), 7, 700.0}});
  stats.local_addresses = {"192.168.1.8"};
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  ASSERT_EQ(p.measured.locators.size(), 1u);
  EXPECT_FALSE(has(p.verdict.warnings, "measured-locator-mismatch"));
}

TEST(Diff, GrowingLocatorCountersAreNotAChange)
{
  // PairState keeps locator identities only: MeasuredLocator's counters grow every frame
  // and would otherwise report every active pair as changed for as long as it is used.
  auto w = make(true, HOST_B, {udp4("192.168.1.6")});
  auto r = make(false, HOST_A, {udp4("10.0.0.5", 7413)});
  Pair pair;
  pair.writer = &w;
  pair.reader = &r;
  pair.verdict = decide(w, r);
  pair.measured.locators = {MeasuredLocator{udp4("10.0.0.5", 7413), 10, 1000.0}};
  const auto before = pair_state(pair);

  pair.measured.locators[0].packets = 999;
  pair.measured.locators[0].bytes = 99999.0;
  EXPECT_TRUE(pair_state(pair) == before);

  pair.measured.locators[0].locator = udp4("10.0.0.9", 7413);
  EXPECT_FALSE(pair_state(pair) == before);
}

// ---- two saved snapshots (transport_viz diff) -------------------------------------

namespace
{
Endpoint named(bool writer, const std::string & guid, const std::string & node)
{
  auto e = make(writer, HOST_A, {udp4("10.0.0.1"), shm()});
  e.guid = guid;
  e.node_name = node;
  return e;
}
Endpoint wr(const std::string & guid, const std::string & node) {return named(true, guid, node);}
Endpoint rd(const std::string & guid, const std::string & node) {return named(false, guid, node);}

template<class ... E>
Snapshot snapshot_of(E... eps)
{
  Snapshot s;
  s.endpoints = {eps ...};
  s.topics = summarize(s.endpoints);
  return s;
}
}  // namespace

TEST(DiffSnapshots, GuidKeySeesARestartAsRemovedPlusAdded)
{
  auto before = snapshot_of(wr("w1", "/talker"), rd("r1", "/listener"));
  auto after = snapshot_of(wr("w2", "/talker"), rd("r2", "/listener"));
  auto c = diff_snapshots(before, after, KeyMode::Guid);
  EXPECT_EQ(c.key, KeyMode::Guid);
  ASSERT_EQ(c.added.size(), 1u);
  ASSERT_EQ(c.removed.size(), 1u);
  EXPECT_TRUE(c.changed.empty());
  EXPECT_EQ(c.added[0].writer_guid, "w2");
  EXPECT_EQ(c.added[0].writer_node, "/talker");    // pair keys carry the node names
  EXPECT_EQ(c.removed[0].reader_guid, "r1");
  EXPECT_EQ(c.removed[0].reader_node, "/listener");
  EXPECT_FALSE(c.before.has_value());
}

TEST(DiffSnapshots, NodeKeySurvivesARestartAndReportsBothGuids)
{
  auto before = snapshot_of(wr("w1", "/talker"), rd("r1", "/listener"));
  auto after = snapshot_of(wr("w2", "/talker"), rd("r2", "/listener"));
  EXPECT_TRUE(diff_snapshots(before, after, KeyMode::Node).empty());

  // the listener lost its SHM locator: same nodes, the transport changed
  after.endpoints[1].unicast = {udp4("10.0.0.1")};
  after.topics = summarize(after.endpoints);
  auto c = diff_snapshots(before, after, KeyMode::Node);
  EXPECT_EQ(c.key, KeyMode::Node);
  EXPECT_TRUE(c.added.empty());
  EXPECT_TRUE(c.removed.empty());
  ASSERT_EQ(c.changed.size(), 1u);
  EXPECT_EQ(c.changed[0].key.writer_guid, "w2");           // the after identity ...
  EXPECT_EQ(c.changed[0].key.reader_guid, "r2");
  EXPECT_EQ(c.changed[0].before_key.writer_guid, "w1");    // ... and the before one
  EXPECT_EQ(c.changed[0].before_key.reader_guid, "r1");
  EXPECT_EQ(c.changed[0].from.transport, Transport::SHM);
  EXPECT_EQ(c.changed[0].to.transport, Transport::UDPv4);
}

TEST(DiffSnapshots, NodeKeyIgnoresRenumberedPortsButNotAddressesOrKinds)
{
  // the restarted listener got the next SHM port: not a change under the node key ...
  auto before = snapshot_of(wr("w1", "/talker"), rd("r1", "/listener"));
  auto after = snapshot_of(wr("w2", "/talker"), rd("r2", "/listener"));
  after.endpoints[1].unicast = {udp4("10.0.0.1", 7417), shm(7417)};
  after.topics = summarize(after.endpoints);
  EXPECT_EQ(after.topics[0].pairs[0].verdict.locator.port, 7417u);
  EXPECT_TRUE(diff_snapshots(before, after, KeyMode::Node).empty());
  // ... but under the GUID key the pairs are different ones anyway
  EXPECT_EQ(diff_snapshots(before, after, KeyMode::Guid).added.size(), 1u);
  // another address (a different interface) is a change under both keys
  auto other = snapshot_of(wr("w1", "/talker"), rd("r1", "/listener"));
  other.endpoints[1].unicast = {udp4("10.0.0.2", 7411)};   // UDPv4 only, other address
  other.topics = summarize(other.endpoints);
  auto udp = snapshot_of(wr("w1", "/talker"), rd("r1", "/listener"));
  udp.endpoints[1].unicast = {udp4("10.0.0.1", 7415)};
  udp.topics = summarize(udp.endpoints);
  EXPECT_EQ(diff_snapshots(udp, other, KeyMode::Guid).changed.size(), 1u);
  EXPECT_EQ(diff_snapshots(udp, other, KeyMode::Node).changed.size(), 1u);
  udp.endpoints[1].unicast = {udp4("10.0.0.2", 7419)};   // same address, another port
  udp.topics = summarize(udp.endpoints);
  EXPECT_TRUE(diff_snapshots(udp, other, KeyMode::Node).empty());
  EXPECT_EQ(diff_snapshots(udp, other, KeyMode::Guid).changed.size(), 1u);
}

TEST(DiffSnapshots, NodeKeyMatchesSeveralEndpointsOfOneNodeInGuidOrder)
{
  // one node with two writers on the topic, one reader: two pairs of the same node pair
  auto before = snapshot_of(wr("w1", "/multi"), wr("w2", "/multi"), rd("r1", "/sink"));
  auto after = snapshot_of(wr("w8", "/multi"), wr("w9", "/multi"), rd("r7", "/sink"));
  EXPECT_TRUE(diff_snapshots(before, after, KeyMode::Node).empty());
  // a third writer of the same node appears: one added pair, the others still match
  after.endpoints.push_back(wr("w7", "/multi"));
  after.topics = summarize(after.endpoints);
  auto c = diff_snapshots(before, after, KeyMode::Node);
  ASSERT_EQ(c.added.size(), 1u);
  EXPECT_TRUE(c.removed.empty());
  EXPECT_TRUE(c.changed.empty());
  EXPECT_EQ(c.added[0].writer_guid, "w9");   // the highest GUID is the new ordinal
}

TEST(DiffSnapshots, NodeKeyFallsBackToTheGuidWithoutANodeName)
{
  auto before = snapshot_of(wr("w1", ""), rd("r1", "/sink"));
  auto same = snapshot_of(wr("w1", ""), rd("r9", "/sink"));
  auto other = snapshot_of(wr("w2", ""), rd("r9", "/sink"));
  EXPECT_TRUE(diff_snapshots(before, same, KeyMode::Node).empty());
  auto c = diff_snapshots(before, other, KeyMode::Node);
  EXPECT_EQ(c.added.size(), 1u);
  EXPECT_EQ(c.removed.size(), 1u);
  EXPECT_EQ(c.removed[0].writer_guid, "w1");
}

TEST(DiffSnapshots, RemovedTopicAndAddedTopic)
{
  auto before = snapshot_of(wr("w1", "/a"), rd("r1", "/b"));
  auto after = snapshot_of(wr("w2", "/a"), rd("r2", "/b"));
  after.endpoints[0].ros_topic = "/other";
  after.endpoints[0].dds_topic = "rt/other";
  after.endpoints[1].ros_topic = "/other";
  after.endpoints[1].dds_topic = "rt/other";
  after.topics = summarize(after.endpoints);
  auto c = diff_snapshots(before, after, KeyMode::Node);
  ASSERT_EQ(c.added.size(), 1u);
  ASSERT_EQ(c.removed.size(), 1u);
  EXPECT_EQ(c.added[0].topic, "/other");
  EXPECT_EQ(c.removed[0].topic, "/chatter");
}

// ---- rmw native-buffer companions (<topic>/_buf_cpu) -------------------------------

namespace
{
/// An endpoint of participant `prefix` on `topic` with entity key `key` (GUID bytes 12..14).
Endpoint entity(
  bool writer, const std::string & topic, uint32_t key, const std::string & prefix = "P1")
{
  Endpoint e = make(writer, HOST_A, {shm()});
  e.participant_guid_prefix = prefix;
  e.dds_topic = "rt" + topic;
  e.ros_topic = topic;
  e.dds_type = "std_msgs::msg::dds_::UInt8MultiArray_";
  e.ros_type = "std_msgs/msg/UInt8MultiArray";
  e.guid_bytes[12] = static_cast<uint8_t>(key >> 16);
  e.guid_bytes[13] = static_cast<uint8_t>(key >> 8);
  e.guid_bytes[14] = static_cast<uint8_t>(key);
  e.guid_bytes[15] = writer ? 0x03 : 0x04;
  e.guid = prefix + "|" + std::to_string(key);
  return e;
}

// The names are views: a literal bound to `const std::string &` makes GCC 13 warn that the
// returned reference dangles (-Wdangling-reference).
const TopicSummary & topic_named(const std::vector<TopicSummary> & topics, std::string_view n)
{
  for (const auto & t : topics) {
    if (t.display_topic == n) {return t;}
  }
  throw std::runtime_error("no topic " + std::string(n));
}

/// The codes of a topic's pairs and those of the topic itself.
std::vector<std::string> all_codes(const TopicSummary & t)
{
  std::vector<std::string> out = t.unmatched_reasons;
  for (const auto & p : t.pairs) {
    out.insert(out.end(), p.verdict.reasons.begin(), p.verdict.reasons.end());
  }
  return out;
}

/// Parent and companion writer in P1, parent and companion reader in P2, as Lyrical creates them.
std::vector<Endpoint> lyrical_large_array()
{
  std::vector<Endpoint> eps;
  eps.push_back(entity(true, "/large_array", 1));
  eps.push_back(entity(true, "/large_array/_buf_cpu", 2));
  eps.push_back(entity(false, "/large_array", 1, "P2"));
  eps.push_back(entity(false, "/large_array/_buf_cpu", 2, "P2"));
  link_buffer_companions(eps);
  return eps;
}
}  // namespace

TEST(BufferCompanion, TheSingleCandidateIsTheParentAndTheCompanionTopicLeavesTheDefaultView)
{
  auto eps = lyrical_large_array();
  EXPECT_EQ(eps[1].buffer_parent_guid, eps[0].guid);
  EXPECT_EQ(eps[0].buffer_companion_guids, std::vector<std::string>{eps[1].guid});
  EXPECT_EQ(eps[3].buffer_parent_guid, eps[2].guid);
  EXPECT_EQ(eps[2].buffer_companion_guids, std::vector<std::string>{eps[3].guid});
  EXPECT_TRUE(eps[0].buffer_parent_guid.empty());

  link_buffer_companions(eps);   // linking again starts over
  EXPECT_EQ(eps[0].buffer_companion_guids.size(), 1u);

  auto topics = summarize(eps);
  const auto & parent = topic_named(topics, "/large_array");
  const auto & companion = topic_named(topics, "/large_array/_buf_cpu");
  ASSERT_EQ(parent.pairs.size(), 1u);
  ASSERT_EQ(companion.pairs.size(), 1u);
  EXPECT_TRUE(has(parent.pairs[0].verdict.reasons, "buffer-companion-folded"));
  EXPECT_FALSE(has(parent.pairs[0].verdict.reasons, "buffer-companion"));
  EXPECT_TRUE(has(companion.pairs[0].verdict.reasons, "buffer-companion"));
  EXPECT_FALSE(has(companion.pairs[0].verdict.reasons, "buffer-companion-folded"));
  EXPECT_EQ(parent.pairs[0].verdict.transport, decide(eps[0], eps[2]).transport);
  EXPECT_TRUE(in_default_view(parent));
  EXPECT_FALSE(in_default_view(companion));
}

TEST(BufferCompanion, SeveralCandidatesAreToldApartByTheEntityKey)
{
  std::vector<Endpoint> eps;
  eps.push_back(entity(true, "/large_array", 1));
  eps.push_back(entity(true, "/large_array", 3));
  eps.push_back(entity(true, "/large_array/_buf_cpu", 4));   // 3 + 1
  eps.push_back(entity(true, "/large_array/_buf_cpu", 9));   // no writer with key 8
  Endpoint other_kind = entity(true, "/large_array/_buf_cpu", 2);
  other_kind.guid_bytes[15] = 0x02;                          // key 1 + 1, another kind
  eps.push_back(other_kind);
  link_buffer_companions(eps);
  EXPECT_EQ(eps[2].buffer_parent_guid, eps[1].guid);
  EXPECT_TRUE(eps[3].buffer_parent_guid.empty());
  EXPECT_TRUE(eps[4].buffer_parent_guid.empty());
  EXPECT_TRUE(eps[0].buffer_companion_guids.empty());
  EXPECT_EQ(eps[1].buffer_companion_guids, std::vector<std::string>{eps[2].guid});

  // no reader: the codes go to the topic, and an unmatched companion keeps it visible
  auto topics = summarize(eps);
  const auto & companion = topic_named(topics, "/large_array/_buf_cpu");
  EXPECT_TRUE(companion.pairs.empty());
  EXPECT_TRUE(has(companion.unmatched_reasons, "no-matching-reader"));
  EXPECT_TRUE(has(companion.unmatched_reasons, "buffer-companion"));
  EXPECT_TRUE(has(companion.unmatched_reasons, "buffer-companion-unmatched"));
  EXPECT_TRUE(in_default_view(companion));
  EXPECT_TRUE(
    has(topic_named(topics, "/large_array").unmatched_reasons, "buffer-companion-folded"));
}

TEST(BufferCompanion, OnlyAWriterOrReaderOfTheParentTopicInTheSameParticipantWithTheSameType)
{
  std::vector<Endpoint> eps;
  eps.push_back(entity(true, "/a", 1));
  eps.push_back(entity(true, "/a/_buf_cpu", 2, "P2"));   // another participant
  eps.push_back(entity(false, "/a/_buf_cpu", 3));        // a reader for a writer
  Endpoint other_type = entity(true, "/a/_buf_cpu", 4);
  other_type.dds_type = "std_msgs::msg::dds_::String_";
  eps.push_back(other_type);
  eps.push_back(entity(true, "/b/_buf/0123456789abcdef0123456789abcdef", 5));   // accelerator
  eps.push_back(entity(true, "/_buf_cpu", 6));             // no parent name at all
  link_buffer_companions(eps);
  for (const auto & e : eps) {
    EXPECT_TRUE(e.buffer_parent_guid.empty()) << e.dds_topic;
    EXPECT_TRUE(e.buffer_companion_guids.empty()) << e.dds_topic;
  }
  auto topics = summarize(eps);
  EXPECT_TRUE(has(all_codes(topic_named(topics, "/a/_buf_cpu")), "buffer-companion-unmatched"));
  EXPECT_FALSE(has(all_codes(topic_named(topics, "/a")), "buffer-companion-folded"));
  const auto & accelerator = topic_named(topics, "/b/_buf/0123456789abcdef0123456789abcdef");
  const auto accelerator_codes = all_codes(accelerator);
  EXPECT_EQ(
    std::count_if(
      accelerator_codes.begin(), accelerator_codes.end(),
      [](const std::string & c) {return c.rfind("buffer-", 0) == 0;}), 0);
  EXPECT_TRUE(in_default_view(accelerator));
  EXPECT_TRUE(has(topic_named(topics, "/_buf_cpu").unmatched_reasons, "no-matching-reader"));
}

TEST(BufferCompanion, DefaultViewStillNeedsARosTopic)
{
  auto eps = lyrical_large_array();
  auto topics = summarize(eps);
  TopicSummary service = topic_named(topics, "/large_array");
  service.dds_topic = "rq/large_arrayRequest";
  EXPECT_FALSE(in_default_view(service));
  TopicSummary raw = topic_named(topics, "/large_array");
  raw.is_ros_topic = false;
  EXPECT_FALSE(in_default_view(raw));
}

TEST(BufferCompanion, FilterByNodeKeepsTheCodes)
{
  std::vector<Endpoint> eps;
  eps.push_back(entity(true, "/large_array", 1));
  eps.push_back(entity(true, "/large_array/_buf_cpu", 2));
  eps.push_back(entity(false, "/large_array", 1, "P2"));
  for (auto & e : eps) {
    e.node_name = e.is_writer ? "/pub" : "/sub";
  }
  link_buffer_companions(eps);
  auto topics = summarize(eps);
  filter_by_node(topics, [](const Endpoint & e) {return e.node_name == "/pub";});
  const auto & parent = topic_named(topics, "/large_array");
  ASSERT_EQ(parent.pairs.size(), 1u);
  EXPECT_TRUE(has(parent.pairs[0].verdict.reasons, "buffer-companion-folded"));
  const auto & companion = topic_named(topics, "/large_array/_buf_cpu");
  EXPECT_TRUE(has(companion.unmatched_reasons, "no-matching-reader"));
  EXPECT_TRUE(has(companion.unmatched_reasons, "buffer-companion"));
}

TEST(ApplyStats, BufferCompanionCountersAreAddedToTheParentPair)
{
  auto eps = lyrical_large_array();
  const std::string W = eps[0].guid, WB = eps[1].guid, R = eps[2].guid, RB = eps[3].guid;
  auto topics = summarize(eps);
  StatsData stats;
  stats.enabled = true;
  stats.participants_with_stats = {"P1", "P2"};
  // Lyrical with buffer-aware subscribers: the samples go on the companions only
  stats.data_count[W] = DataCountSample{0, 0, 2};
  stats.data_count[WB] = DataCountSample{10, 406, 5};
  stats.heartbeats[W] = DataCountSample{5, 5, 2};
  stats.heartbeats[WB] = DataCountSample{0, 242, 5};
  stats.acknacks[R] = DataCountSample{1, 2, 2};
  stats.acknacks[RB] = DataCountSample{0, 10, 5};
  stats.delivered[{WB, RB}] = 3;
  LatencyStat parent_latency;
  parent_latency.add(0.002);
  stats.latency[{W, R}] = parent_latency;
  LatencyStat companion_latency;
  companion_latency.add(0.001);
  companion_latency.add(0.004);
  companion_latency.add(0.003);
  stats.latency[{WB, RB}] = companion_latency;
  apply_stats(topics, stats);

  const auto & parent = topic_named(topics, "/large_array");
  const auto & m = parent.pairs[0].measured;
  EXPECT_TRUE(m.delivered);
  EXPECT_EQ(m.delivered_samples, 3u);
  EXPECT_TRUE(m.data_count_available);
  EXPECT_EQ(m.data_submessages, 396u);
  EXPECT_TRUE(m.reliability.available);
  EXPECT_EQ(m.reliability.heartbeats, 242u);
  EXPECT_EQ(m.reliability.acknacks, 11u);
  EXPECT_TRUE(m.latency_available);
  EXPECT_EQ(m.latency.samples, 4u);
  EXPECT_NEAR(m.latency.sum, 0.010, 1e-12);
  EXPECT_DOUBLE_EQ(m.latency.min, 0.001);
  EXPECT_DOUBLE_EQ(m.latency.max, 0.004);
  EXPECT_DOUBLE_EQ(m.latency.last, 0.003);   // the companions'
  EXPECT_NEAR(parent.latency, 0.0025, 1e-12);

  // the companion topic keeps its own numbers
  const auto & c = topic_named(topics, "/large_array/_buf_cpu").pairs[0].measured;
  EXPECT_EQ(c.delivered_samples, 3u);
  EXPECT_EQ(c.data_submessages, 396u);
  EXPECT_EQ(c.reliability.heartbeats, 242u);
  EXPECT_EQ(c.reliability.acknacks, 10u);
  EXPECT_EQ(c.latency.samples, 3u);
}

TEST(ApplyStats, WithoutCompanionsTheCountersAreThePairsOwn)
{
  // rmw_fastrtps_dynamic_cpp or a subscriber without native buffers: everything on the parent
  std::vector<Endpoint> eps;
  eps.push_back(entity(true, "/large_array", 1));
  eps.push_back(entity(false, "/large_array", 1, "P2"));
  link_buffer_companions(eps);
  auto topics = summarize(eps);
  EXPECT_FALSE(has(topics[0].pairs[0].verdict.reasons, "buffer-companion-folded"));
  StatsData stats;
  stats.enabled = true;
  stats.participants_with_stats = {"P1"};
  stats.data_count[eps[0].guid] = DataCountSample{3, 7, 2};
  stats.delivered[{eps[0].guid, eps[1].guid}] = 4;
  apply_stats(topics, stats);
  EXPECT_EQ(topics[0].pairs[0].measured.data_submessages, 4u);
  EXPECT_EQ(topics[0].pairs[0].measured.delivered_samples, 4u);
  EXPECT_FALSE(topics[0].pairs[0].measured.latency_available);
}

// Delivered rate (#143): HISTORY_LATENCY samples of the pair inside the rate window
TEST(ApplyStats, DeliveredRateIsSamplesMinusOneOverTheTimestampSpan)
{
  std::vector<Endpoint> eps;
  eps.push_back(entity(true, "/chatter", 1));
  eps.push_back(entity(false, "/chatter", 1, "P2"));
  auto topics = summarize(eps);
  StatsData stats;
  stats.enabled = true;
  stats.participants_with_stats = {"P1", "P2"};
  stats.delivered[{eps[0].guid, eps[1].guid}] = 11;
  stats.delivery_window[{eps[0].guid, eps[1].guid}] = DeliveryWindow{11, 100.0, 101.0};
  apply_stats(topics, stats);
  const auto & m = topics[0].pairs[0].measured;
  EXPECT_TRUE(m.rate_available);
  EXPECT_DOUBLE_EQ(m.delivered_per_s, 10.0);
  EXPECT_FALSE(m.rate_lower_bound);
  EXPECT_DOUBLE_EQ(m.rate_window_s, 0.0);   // one-shot: the whole observation

  // a gap in the statistics writer of the reader's participant marks its pairs
  stats.latency_gaps["P2"] = 3;
  stats.rate_window_s = 5.0;
  apply_stats(topics, stats);
  EXPECT_TRUE(topics[0].pairs[0].measured.rate_lower_bound);
  EXPECT_DOUBLE_EQ(topics[0].pairs[0].measured.rate_window_s, 5.0);
  // ... and not the pairs read elsewhere
  stats.latency_gaps.clear();
  stats.latency_gaps["P1"] = 3;
  apply_stats(topics, stats);
  EXPECT_FALSE(topics[0].pairs[0].measured.rate_lower_bound);
}

TEST(ApplyStats, DeliveredRateNeedsTwoSamplesApart)
{
  std::vector<Endpoint> eps;
  eps.push_back(entity(true, "/chatter", 1));
  eps.push_back(entity(false, "/chatter", 1, "P2"));
  auto topics = summarize(eps);
  StatsData stats;
  stats.enabled = true;
  stats.participants_with_stats = {"P1"};
  stats.delivery_window[{eps[0].guid, eps[1].guid}] = DeliveryWindow{1, 100.0, 100.0};
  stats.latency_gaps["P2"] = 1;
  apply_stats(topics, stats);
  EXPECT_FALSE(topics[0].pairs[0].measured.rate_available);
  EXPECT_FALSE(topics[0].pairs[0].measured.rate_lower_bound);
  // two samples with the same timestamp: no span, no rate
  stats.delivery_window[{eps[0].guid, eps[1].guid}] = DeliveryWindow{2, 100.0, 100.0};
  apply_stats(topics, stats);
  EXPECT_FALSE(topics[0].pairs[0].measured.rate_available);
  // no stats at all: nothing
  StatsData none;
  apply_stats(topics, none);
  EXPECT_FALSE(topics[0].pairs[0].measured.rate_available);
}

TEST(ApplyStats, DeliveredRateFoldsTheBufferCompanions)
{
  std::vector<Endpoint> eps;
  eps.push_back(entity(true, "/large_array", 1));
  eps.push_back(entity(false, "/large_array", 1, "P2"));
  eps.push_back(entity(true, "/large_array/_buf_cpu", 2));
  eps.push_back(entity(false, "/large_array/_buf_cpu", 2, "P2"));
  link_buffer_companions(eps);
  auto topics = summarize(eps);
  const std::string W = eps[0].guid, R = eps[1].guid, WB = eps[2].guid, RB = eps[3].guid;
  StatsData stats;
  stats.enabled = true;
  stats.participants_with_stats = {"P1", "P2"};
  stats.delivery_window[{W, R}] = DeliveryWindow{2, 100.0, 100.5};
  stats.delivery_window[{WB, RB}] = DeliveryWindow{5, 100.6, 102.0};
  apply_stats(topics, stats);
  const auto & m = topic_named(topics, "/large_array").pairs[0].measured;
  EXPECT_TRUE(m.rate_available);
  EXPECT_NEAR(m.delivered_per_s, 6.0 / 2.0, 1e-9);   // 7 samples over 100.0 .. 102.0
  const auto & c = topic_named(topics, "/large_array/_buf_cpu").pairs[0].measured;
  EXPECT_NEAR(c.delivered_per_s, 4.0 / 1.4, 1e-9);   // the companion keeps its own
}

// discovery_completeness() (#133): the endpoints the nodes announce in ros_discovery_info
// against the endpoints discovery actually delivered.

namespace
{

ParticipantPrefix prefix(uint8_t tag)
{
  ParticipantPrefix p{};
  p[0] = 1;
  p[11] = tag;
  return p;
}

EndpointGid gid(uint8_t participant_tag, uint8_t entity)
{
  EndpointGid g{};
  g[0] = 1;
  g[11] = participant_tag;
  g[15] = entity;
  return g;
}

Endpoint discovered(const EndpointGid & g)
{
  Endpoint e;
  e.guid_bytes = g;
  e.guid = "g" + std::to_string(g[11]) + "." + std::to_string(g[15]);
  return e;
}

}  // namespace

TEST(DiscoveryCompleteness, EveryAnnouncedEndpointDiscoveredIsComplete)
{
  const auto p = prefix(1);
  std::map<ParticipantPrefix, std::vector<EndpointGid>> announced{{p, {gid(1, 1), gid(1, 2)}}};
  std::vector<Endpoint> eps{discovered(gid(1, 1)), discovered(gid(1, 2))};
  const auto d = discovery_completeness(announced, {p}, eps);
  ASSERT_TRUE(d.complete.has_value());
  EXPECT_TRUE(*d.complete);
  EXPECT_EQ(d.announced_not_discovered, 0u);
  EXPECT_EQ(d.participants_incomplete, 0u);
  EXPECT_EQ(d.endpoints, 2u);
}

TEST(DiscoveryCompleteness, AnAnnouncedEndpointNeverDiscoveredIsIncomplete)
{
  const auto p1 = prefix(1);
  const auto p2 = prefix(2);
  std::map<ParticipantPrefix, std::vector<EndpointGid>> announced{
    {p1, {gid(1, 1), gid(1, 2)}},
    {p2, {gid(2, 1)}},
  };
  // p1's second endpoint is still on its way: the observation stopped too early
  std::vector<Endpoint> eps{discovered(gid(1, 1)), discovered(gid(2, 1))};
  const auto d = discovery_completeness(announced, {p1, p2}, eps);
  ASSERT_TRUE(d.complete.has_value());
  EXPECT_FALSE(*d.complete);
  EXPECT_EQ(d.announced_not_discovered, 1u);
  EXPECT_EQ(d.participants_incomplete, 1u);
  EXPECT_EQ(d.announced_by_incomplete, 2u);   // only the incomplete participant's
  EXPECT_EQ(d.endpoints, 2u);
}

TEST(DiscoveryCompleteness, AParticipantThatLeftIsNotCompared)
{
  const auto gone = prefix(9);
  // ros_discovery_info never evicts a departed participant, so its row outlives it
  std::map<ParticipantPrefix, std::vector<EndpointGid>> announced{{gone, {gid(9, 1)}}};
  const auto d = discovery_completeness(announced, {}, {});
  EXPECT_FALSE(d.complete.has_value());   // nothing left to compare: no judgement
  EXPECT_EQ(d.announced_not_discovered, 0u);
}

TEST(DiscoveryCompleteness, OnlyTheLivePartOfTheTableCounts)
{
  const auto live = prefix(1);
  const auto gone = prefix(9);
  std::map<ParticipantPrefix, std::vector<EndpointGid>> announced{
    {live, {gid(1, 1)}},
    {gone, {gid(9, 1), gid(9, 2)}},
  };
  std::vector<Endpoint> eps{discovered(gid(1, 1))};
  const auto d = discovery_completeness(announced, {live}, eps);
  ASSERT_TRUE(d.complete.has_value());
  EXPECT_TRUE(*d.complete);   // the departed participant's endpoints are not missing
}

// announcements_pending() (#331): a one-shot run that stops on quiet before a node's
// ros_discovery_info sample is read cannot judge completeness.

namespace
{

Endpoint announcer(uint8_t participant_tag, const std::string & prefix_text)
{
  Endpoint e = discovered(gid(participant_tag, 3));
  e.is_writer = true;
  e.dds_topic = "ros_discovery_info";
  e.participant_guid_prefix = prefix_text;
  return e;
}

}  // namespace

TEST(AnnouncementsPending, ALiveWriterWithoutASampleIsPending)
{
  EXPECT_TRUE(announcements_pending({}, {prefix(1)}, {announcer(1, "p1")}, {}));
}

TEST(AnnouncementsPending, AReadSampleIsNotPending)
{
  std::map<ParticipantPrefix, std::vector<EndpointGid>> announced{{prefix(1), {gid(1, 1)}}};
  EXPECT_FALSE(announcements_pending(announced, {prefix(1)}, {announcer(1, "p1")}, {}));
}

TEST(AnnouncementsPending, TheToolsOwnAndDepartedParticipantsAreNotWaitedFor)
{
  // the tool's own participants, the separate reader participant on Humble included
  EXPECT_FALSE(announcements_pending({}, {prefix(1)}, {announcer(1, "p1")}, {"p1"}));
  // a participant that left keeps no promise of a sample
  EXPECT_FALSE(announcements_pending({}, {}, {announcer(1, "p1")}, {}));
}

TEST(AnnouncementsPending, OnlyAWriterOnTheTopicCounts)
{
  Endpoint reader = announcer(1, "p1");
  reader.is_writer = false;
  Endpoint other = announcer(1, "p1");
  other.dds_topic = "rt/chatter";
  EXPECT_FALSE(announcements_pending({}, {prefix(1)}, {reader, other}, {}));
  // a participant without that writer (not a ROS process) is never waited for
  std::map<ParticipantPrefix, std::vector<EndpointGid>> announced{{prefix(1), {gid(1, 1)}}};
  const std::vector<Endpoint> eps{announcer(1, "p1"), discovered(gid(2, 1))};
  EXPECT_FALSE(announcements_pending(announced, {prefix(1), prefix(2)}, eps, {}));
}

// participants_without_endpoints() (#405): over a slow link a participant is discovered more
// than --quiet before its first endpoint, and a run that stopped then missed its pairs.

TEST(ParticipantsWithoutEndpoints, ALiveParticipantWithNoEndpointCounts)
{
  EXPECT_EQ(participants_without_endpoints({prefix(1)}, {}, {}), 1u);
}

TEST(ParticipantsWithoutEndpoints, OneWithAnEndpointDoesNot)
{
  EXPECT_EQ(participants_without_endpoints({prefix(1)}, {discovered(gid(1, 1))}, {}), 0u);
}

TEST(ParticipantsWithoutEndpoints, AnExemptParticipantDoesNot)
{
  EXPECT_EQ(participants_without_endpoints({prefix(1)}, {}, {prefix(1)}), 0u);
}

TEST(ParticipantsWithoutEndpoints, ADepartedParticipantDoesNot)
{
  // its endpoints are gone with it, and it is no longer live: nothing to wait for
  EXPECT_EQ(participants_without_endpoints({prefix(2)}, {discovered(gid(2, 1))}, {}), 0u);
  EXPECT_EQ(participants_without_endpoints({}, {}, {}), 0u);
}

TEST(ParticipantsWithoutEndpoints, TheCountIsPerParticipant)
{
  const std::vector<Endpoint> eps{
    discovered(gid(1, 1)), discovered(gid(1, 2)), discovered(gid(3, 1))};
  const std::set<ParticipantPrefix> live{prefix(1), prefix(2), prefix(3), prefix(4)};
  EXPECT_EQ(participants_without_endpoints(live, eps, {}), 2u);
  EXPECT_EQ(participants_without_endpoints(live, eps, {prefix(4)}), 1u);
}

TEST(EndpointHoldExempt, TheToolsOwnServersAndOtherObservers)
{
  auto data = [](const std::string & protocol, const std::string & name) {
      ParticipantData d;
      d.discovery_protocol = protocol;
      d.name = name;
      return d;
    };
  const std::map<std::string, ParticipantData> participants{
    {"01.00.00.00.00.00.00.00.00.00.00.02", data("SERVER", "")},
    {"01.00.00.00.00.00.00.00.00.00.00.03", data("BACKUP", "")},
    {"01.00.00.00.00.00.00.00.00.00.00.04", data("SIMPLE", "fastdds_transport_viz")},
    {"01.00.00.00.00.00.00.00.00.00.00.05", data("SIMPLE", "")},         // a node
    {"01.00.00.00.00.00.00.00.00.00.00.06", data("CLIENT", "talker")},   // a client
    {"01.00.00.00.00.00.00.00.00.00.00.07", data("", "")},               // another vendor
    {"not a prefix", data("SERVER", "")},
  };
  EXPECT_EQ(
    endpoint_hold_exempt(participants, {prefix(1)}),
    (std::set<ParticipantPrefix>{prefix(1), prefix(2), prefix(3), prefix(4)}));
  // upper-case hex is the same prefix
  EXPECT_EQ(
    endpoint_hold_exempt({{"01.00.00.00.00.00.00.00.00.00.00.0A", data("SERVER", "")}}, {}),
    (std::set<ParticipantPrefix>{prefix(10)}));
}

// others_discovered() (#296): the tool's own participants alone never let a run stop on quiet.

TEST(OthersDiscovered, TheToolsOwnParticipantsAloneAreNotEnough)
{
  // the rclcpp participant and the observer's: what a run sees before any node answers
  EXPECT_FALSE(others_discovered({prefix(1), prefix(2)}, {prefix(1), prefix(2)}));
  EXPECT_FALSE(others_discovered({}, {prefix(1)}));
}

TEST(OthersDiscovered, AnotherLiveParticipantIs)
{
  EXPECT_TRUE(others_discovered({prefix(1), prefix(2), prefix(3)}, {prefix(1), prefix(2)}));
  EXPECT_TRUE(others_discovered({prefix(3)}, {}));
}

// min_observation_seconds() (#405, #433): every one-shot run observes for one announcement
// period and a margin before it may stop on quiet.

TEST(MinObservationSeconds, EveryOneShotRunIsHeld)
{
  EXPECT_DOUBLE_EQ(min_observation_seconds(false), kMinObservationSeconds);
  EXPECT_DOUBLE_EQ(kMinObservationSeconds, 3.5);
  // the default --timeout is above it
  EXPECT_DOUBLE_EQ(kDefaultTimeoutSeconds, 6.0);
  EXPECT_GT(kDefaultTimeoutSeconds, kMinObservationSeconds);
}

TEST(MinObservationSeconds, NoFloorWithWatch)
{
  EXPECT_DOUBLE_EQ(min_observation_seconds(true), 0.0);
}

// ROS_DISCOVERY_SERVER parsed with Fast DDS's rules (#86)
TEST(DiscoveryServerEnv, DefaultsThePortAndReadsADomainIdBelow420)
{
  const auto servers = parse_discovery_server_env("127.0.0.1;10.0.0.2:11812;10.0.0.3:1");
  ASSERT_EQ(servers.size(), 3u);
  EXPECT_EQ(servers[0].kind, LocatorKind::UDPv4);
  EXPECT_EQ(servers[0].address, "127.0.0.1");
  EXPECT_EQ(servers[0].port, 11811u);
  EXPECT_EQ(servers[1].port, 11812u);
  EXPECT_EQ(servers[2].port, 7400u + 250u + 2u);   // domain 1 on Fast DDS 3.x
}

TEST(DiscoveryServerEnv, PlaceholdersHostNamesAndPrefixedForms)
{
  const auto servers =
    parse_discovery_server_env(";server.local:11811;UDPv4:[10.0.0.4]:11813;TCPv4:[10.0.0.5]:42100");
  ASSERT_EQ(servers.size(), 3u);   // the leading empty entry keeps the ids and names nothing
  EXPECT_EQ(servers[0].address, "server.local");   // resolved by the caller
  EXPECT_EQ(servers[0].kind, LocatorKind::UDPv4);
  EXPECT_EQ(servers[1].address, "10.0.0.4");
  EXPECT_EQ(servers[1].port, 11813u);
  EXPECT_EQ(servers[2].kind, LocatorKind::TCPv4);
  EXPECT_EQ(servers[2].address, "10.0.0.5");
  EXPECT_EQ(servers[2].port, 42100u);
}

TEST(DiscoveryServerEnv, IPv6AndRejectedEntries)
{
  const auto servers = parse_discovery_server_env("[::1]:11811;::1;bad entry;10.0.0.1:99999");
  ASSERT_EQ(servers.size(), 2u);
  EXPECT_EQ(servers[0].kind, LocatorKind::UDPv6);
  EXPECT_EQ(servers[0].address, "::1");
  EXPECT_EQ(servers[1].address, "::1");
  EXPECT_EQ(servers[1].port, 11811u);
  EXPECT_TRUE(parse_discovery_server_env("").empty());
}

namespace
{
Participant participant_of(
  const std::string & prefix, const std::string & protocol, uint8_t host = 1,
  const std::string & name = "")
{
  Participant p;
  p.guid_prefix = prefix;
  p.discovery_protocol = protocol;
  p.host_id = HostId{host, 0, 0, 0};
  p.name = name;
  return p;
}
}  // namespace

// which server serves whom (#86): the client's list is not on the wire, so only what the
// discovered servers make certain is said
TEST(DiscoveryServerAttribution, ASingleServerServesEveryClient)
{
  std::vector<Participant> ps{
    participant_of("44.53.00.5f", "SERVER"), participant_of("01.0f.aa", "CLIENT"),
    participant_of("01.0f.bb", "SUPER_CLIENT"), participant_of("01.0f.cc", "SIMPLE"),
    participant_of("01.0f.dd", "")};
  ps.push_back(participant_of("01.0f.ee", "SUPER_CLIENT"));
  ps.back().own = true;   // the tool's own participant is not reported as a client
  attribute_discovery_servers(ps, false);
  EXPECT_FALSE(ps[0].discovery_server.has_value());
  ASSERT_TRUE(ps[1].discovery_server.has_value());
  EXPECT_EQ(*ps[1].discovery_server, "44.53.00.5f");
  EXPECT_EQ(ps[2].discovery_server, "44.53.00.5f");
  EXPECT_FALSE(ps[3].discovery_server.has_value());
  EXPECT_FALSE(ps[4].discovery_server.has_value());
  EXPECT_FALSE(ps[5].discovery_server.has_value());
}

TEST(DiscoveryServerAttribution, TwoServersOutsideEasyModeSayNothing)
{
  std::vector<Participant> ps{
    participant_of("44.53.00.5f", "SERVER"), participant_of("44.53.01.5f", "SERVER"),
    participant_of("01.0f.aa", "CLIENT")};
  attribute_discovery_servers(ps, false);
  EXPECT_FALSE(ps[2].discovery_server.has_value());
  std::vector<Participant> none{participant_of("01.0f.aa", "CLIENT")};
  attribute_discovery_servers(none, false);
  EXPECT_FALSE(none[0].discovery_server.has_value());
}

TEST(DiscoveryServerAttribution, EasyModeAttributesByHost)
{
  std::vector<Participant> ps{
    participant_of("01.0f.01", "SERVER", 1, "DiscoveryServerAuto"),
    participant_of("01.0f.02", "SERVER", 2, "DiscoveryServerAuto"),
    participant_of("01.0f.aa", "SUPER_CLIENT", 1), participant_of("01.0f.bb", "SUPER_CLIENT", 2),
    participant_of("01.0f.cc", "SUPER_CLIENT", 3),
    participant_of("44.53.00.5f", "SERVER", 1)};   // a legacy server on host 1 is not it
  attribute_discovery_servers(ps, true);
  EXPECT_EQ(ps[2].discovery_server, "01.0f.01");
  EXPECT_EQ(ps[3].discovery_server, "01.0f.02");
  EXPECT_FALSE(ps[4].discovery_server.has_value());   // no auto server seen on host 3
  EXPECT_FALSE(ps[5].discovery_server.has_value());
}

TEST(DiscoveryServerAttribution, ARerunClearsAStaleAnswer)
{
  std::vector<Participant> ps{participant_of("01.0f.aa", "CLIENT")};
  ps[0].discovery_server = "gone";
  attribute_discovery_servers(ps, false);
  EXPECT_FALSE(ps[0].discovery_server.has_value());
}

TEST(DiscoveryCompleteness, NoAnnouncementAtAllLeavesItUnset)
{
  // no ros_discovery_info sample (or the reader could not be created): the endpoints
  // discovery delivered say nothing about what was not delivered
  const auto d = discovery_completeness({}, {prefix(1)}, {discovered(gid(1, 1))});
  EXPECT_FALSE(d.complete.has_value());
  EXPECT_EQ(d.endpoints, 1u);
}

TEST(DiscoveryCompleteness, DiscoveredEndpointsOutsideTheTableDoNotCount)
{
  // a raw DDS writer of a non-ROS participant is discovered but announces nothing
  const auto p = prefix(1);
  std::map<ParticipantPrefix, std::vector<EndpointGid>> announced{{p, {gid(1, 1)}}};
  std::vector<Endpoint> eps{discovered(gid(1, 1)), discovered(gid(7, 1))};
  const auto d = discovery_completeness(announced, {p}, eps);
  ASSERT_TRUE(d.complete.has_value());
  EXPECT_TRUE(*d.complete);
  EXPECT_EQ(d.endpoints, 2u);
}

TEST(IncompleteDiscoveryWarning, ACompleteOrUnjudgedViewSaysNothing)
{
  DiscoveryStatus d;
  EXPECT_EQ(incomplete_discovery_warning(d, 1.0, 3.0, false), "");   // complete unset
  d.complete = true;
  EXPECT_EQ(incomplete_discovery_warning(d, 1.0, 3.0, false), "");
}

TEST(IncompleteDiscoveryWarning, NamesTheNumbersAndLongerSettings)
{
  DiscoveryStatus d;
  d.complete = false;
  d.announced_not_discovered = 12;
  d.announced_by_incomplete = 40;
  d.participants_incomplete = 3;
  EXPECT_EQ(
    incomplete_discovery_warning(d, 1.0, 3.0, false),
    "warning: discovery was still in progress (12 of 40 endpoints announced by 3 participants "
    "were not seen); pass --quiet 3 or --timeout 10 for a complete view");
}

TEST(IncompleteDiscoveryWarning, OneParticipantIsSingular)
{
  DiscoveryStatus d;
  d.complete = false;
  d.announced_not_discovered = 1;
  d.announced_by_incomplete = 6;
  d.participants_incomplete = 1;
  EXPECT_NE(
    incomplete_discovery_warning(d, 1.0, 3.0, false).find("by 1 participant were not seen"),
    std::string::npos);
}

TEST(IncompleteDiscoveryWarning, TheAdviceIsAlwaysLongerThanWhatTheRunUsed)
{
  DiscoveryStatus d;
  d.complete = false;
  d.announced_not_discovered = 2;
  d.announced_by_incomplete = 5;
  d.participants_incomplete = 1;
  // already generous settings: double them rather than advise less
  EXPECT_NE(
    incomplete_discovery_warning(d, 4.0, 30.0, false).find("--quiet 8 or --timeout 60"),
    std::string::npos);
  // --quiet 0 (the window is off): only a timeout is worth advising
  const auto no_quiet = incomplete_discovery_warning(d, 0.0, 3.0, false);
  EXPECT_EQ(no_quiet.find("--quiet"), std::string::npos) << no_quiet;
  EXPECT_NE(no_quiet.find("pass --timeout 10"), std::string::npos) << no_quiet;
  // --stats stops on quiet too since #168, with its own, longer cap
  const auto with_stats = incomplete_discovery_warning(d, 1.0, 30.0, true);
  EXPECT_NE(with_stats.find("pass --quiet 3 or --timeout 60"), std::string::npos) << with_stats;
}

TEST(IncompleteDiscoveryWarning, SecuredParticipantsNeedCredentialsNotTime)   // #649
{
  DiscoveryStatus d;
  d.complete = false;
  d.participants_without_endpoints = 2;
  d.participants_need_security = 2;
  const auto line = incomplete_discovery_warning(d, 1.0, 10.0, false);
  EXPECT_EQ(line.rfind("warning: 2 participants use DDS Security and the tool does not", 0), 0u);
  EXPECT_NE(line.find("ROS_SECURITY_ENCLAVE_OVERRIDE"), std::string::npos) << line;
  EXPECT_EQ(line.find("--timeout"), std::string::npos) << line;
  // one of three is only late: both lines, each with its own number
  d.participants_without_endpoints = 3;
  const auto both = incomplete_discovery_warning(d, 1.0, 10.0, false);
  EXPECT_EQ(both.rfind(line + "\n", 0), 0u) << both;
  EXPECT_NE(both.find("(1 participant had no endpoint discovered)"), std::string::npos) << both;
}

TEST(UnsecuredParticipants, LeavesOutThoseWithDdsSecurity)   // #649
{
  std::map<std::string, ParticipantData> participants;
  participants["01.0f.40.ec.ee.00.64.83.00.00.00.00"].vendor = "eProsima";
  participants["c1.0f.40.ec.ee.00.64.83.00.00.00.00"].vendor = "eProsima";
  const auto plain = unsecured_participants(participants);
  ASSERT_EQ(plain.size(), 1u);
  EXPECT_EQ((*plain.begin())[0], 0x01);
}

TEST(IncompleteDiscoveryWarning, NamesAParticipantWithoutEndpoints)
{
  // #405: nothing announced is missing, a participant had no endpoint at all
  DiscoveryStatus d;
  d.complete = false;
  d.participants_without_endpoints = 1;
  const auto line = incomplete_discovery_warning(d, 1.0, 10.0, false);
  EXPECT_EQ(
    line,
    "warning: discovery was still in progress (1 participant had no endpoint discovered); "
    "pass --quiet 3 or --timeout 20 for a complete view, unless a participant without "
    "endpoints is unreachable or creates none");
  EXPECT_EQ(line.find("0 of 0"), std::string::npos) << line;
  d.participants_without_endpoints = 2;
  EXPECT_NE(
    incomplete_discovery_warning(d, 1.0, 10.0, false).find(
      "(2 participants had no endpoint discovered)"),
    std::string::npos);
}

TEST(IncompleteDiscoveryWarning, NamesBothCauses)
{
  DiscoveryStatus d;
  d.complete = false;
  d.announced_not_discovered = 2;
  d.announced_by_incomplete = 5;
  d.participants_incomplete = 1;
  d.participants_without_endpoints = 1;
  EXPECT_EQ(
    incomplete_discovery_warning(d, 1.0, 3.0, false),
    "warning: discovery was still in progress (2 of 5 endpoints announced by 1 participant "
    "were not seen; 1 participant had no endpoint discovered); pass --quiet 3 or "
    "--timeout 10 for a complete view, unless a participant without endpoints is "
    "unreachable or creates none");
}

TEST(StatsSettled, WaitsForQuietTheMinimumEveryMatchedWriterAndStillMeasuredInstances)
{
  // all four: quiet, past the minimum, every matched writer heard from, measured instances
  // unchanged for the --quiet window
  EXPECT_TRUE(stats_settled(true, kStatsSettleMinSeconds, 20, 20, 100, 800, 1.0, 1.0));
  EXPECT_TRUE(stats_settled(true, 12.0, 20, 20, 100, 800, 3.5, 1.0));
  // nothing matched is nothing to wait for: a system without statistics takes the minimum
  EXPECT_TRUE(stats_settled(true, kStatsSettleMinSeconds, 0, 0, 100, 0, 5.0, 1.0));
  // not quiet: discovery is still delivering endpoints, whose writers are not matched yet
  EXPECT_FALSE(stats_settled(false, 12.0, 20, 20, 100, 800, 3.5, 1.0));
  // the counters need a window of two samples per instance, whatever the writers say
  EXPECT_FALSE(stats_settled(true, kStatsSettleMinSeconds - 0.1, 20, 20, 100, 800, 3.5, 1.0));
  // a writer that matched but has not handed over its history yet is a pair reading (idle)
  EXPECT_FALSE(stats_settled(true, 12.0, 20, 19, 100, 800, 3.5, 1.0));
  // every writer heard from, but the handoffs are still producing measured instances: at
  // medium that is the state at 9 s, with a sixth of the pairs measured
  EXPECT_FALSE(stats_settled(true, 12.0, 20, 20, 100, 300, 0.4, 1.0));
  EXPECT_FALSE(stats_settled(true, 12.0, 20, 20, 100, 300, 2.0, 3.0));
  // every writer heard from and nothing measured yet: not quiet, nothing has begun (Lyrical
  // medium at 8 s)
  EXPECT_FALSE(stats_settled(true, 8.0, 20, 20, 100, 0, 3.0, 3.0));
}

TEST(StatsSettled, NothingMeasurableIsNothingToWaitFor)
{
  // #201: every pair of the system is delivered inside one process (or there is no pair at
  // all), so no RTPS_SENT will ever arrive and waiting for one burns --timeout on every run.
  EXPECT_TRUE(stats_settled(true, kStatsSettleMinSeconds, 20, 20, 0, 0, 3.0, 3.0));
  // one measurable pair is enough to keep the strict rule: the run waits for its measurement
  EXPECT_FALSE(stats_settled(true, kStatsSettleMinSeconds, 20, 20, 1, 0, 3.0, 3.0));
  // the other conditions still hold with nothing measurable
  EXPECT_FALSE(stats_settled(false, 12.0, 20, 20, 0, 0, 3.0, 3.0));
  EXPECT_FALSE(stats_settled(true, 12.0, 20, 19, 0, 0, 3.0, 3.0));
  EXPECT_FALSE(stats_settled(true, kStatsSettleMinSeconds - 0.1, 20, 20, 0, 0, 3.0, 3.0));
}

TEST(IntraProcess, TheFirstEightPrefixBytesOfAnEprosimaGuid)
{
  // #201: what RTPSDomainImpl::should_intraprocess_between() compares, byte for byte
  Endpoint w = make(true, HOST_A, {shm(7415)});
  Endpoint r = make(false, HOST_A, {shm(7413)});
  in_process(w, 1, 1);
  in_process(r, 1, 2);
  EXPECT_TRUE(intra_process_pair(w, r));   // different participants of one process
  in_process(r, 2, 2);
  EXPECT_FALSE(intra_process_pair(w, r));  // another pid and random value
  // the same pid in another process: the [6-7] random value is what tells them apart
  in_process(r, 1, 2);
  r.guid_bytes[7] = 0x77;
  EXPECT_FALSE(intra_process_pair(w, r));
  // another host: the prefix carries the host id in [2-3]
  in_process(r, 1, 2);
  r.guid_bytes[3] = 0xcd;
  EXPECT_FALSE(intra_process_pair(w, r));
  // another vendor lays its prefix out differently, and Fast DDS delivers intra-process
  // between its own participants only
  in_process(r, 1, 2);
  w.guid_bytes[0] = 0x01;
  w.guid_bytes[1] = 0x03;
  r.guid_bytes[0] = 0x01;
  r.guid_bytes[1] = 0x03;
  EXPECT_FALSE(intra_process_pair(w, r));
}

TEST(Decision, IntraProcessPairKeepsItsTransportAndSaysWhyNothingIsSent)
{
  // #201: the locators still say what the pair would use from another process
  Endpoint w = make(true, HOST_A, {udp4("10.0.0.1"), shm(7415)});
  Endpoint r = make(false, HOST_A, {udp4("10.0.0.1"), shm(7413)});
  in_process(w, 1, 1);
  in_process(r, 1, 2);
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::SHM);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_TRUE(has(v.reasons, "intra-process"));
  EXPECT_TRUE(v.warnings.empty());
  // two processes: nothing is added
  in_process(r, 2, 2);
  EXPECT_FALSE(has(decide(w, r).reasons, "intra-process"));
}

TEST(Decision, IntraProcessBeatsDataSharingAndReplacesItsUnverifiedReason)
{
  // ReaderLocator::start clears is_datasharing for a local reader: the writer fills its
  // segment and never notifies the reader through it, so no traffic can ever verify it (#201)
  Endpoint w = make(true, HOST_A, {shm(7415)}, DataSharingKind::On, {1});
  Endpoint r = make(false, HOST_A, {shm(7413)}, DataSharingKind::On, {1});
  in_process(w, 1, 1);
  in_process(r, 1, 2);
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::DataSharing);
  EXPECT_EQ(v.confidence, Confidence::Likely);
  EXPECT_TRUE(has(v.reasons, "intra-process"));
  EXPECT_FALSE(has(v.reasons, "datasharing-unverified-by-traffic"));
}

TEST(Decision, IntraProcessSaysNothingAboutAPairFastDdsNeverMatches)
{
  // an incompatible QoS delivers nothing, in or out of the process
  Endpoint w = make(true, HOST_A, {shm(7415)});
  Endpoint r = make(false, HOST_A, {shm(7413)});
  r.qos.reliability = "RELIABLE";
  w.qos.reliability = "BEST_EFFORT";
  in_process(w, 1, 1);
  in_process(r, 1, 2);
  auto v = decide(w, r);
  EXPECT_EQ(v.transport, Transport::None);
  EXPECT_FALSE(has(v.reasons, "intra-process"));
  EXPECT_TRUE(has(v.warnings, "qos-incompatible"));
}

TEST(ApplyStats, IntraProcessDeliveryIsNotALostMeasurement)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  in_process(eps[0], 1, 1);
  in_process(eps[1], 1, 2);
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {}, true, &eps[1]);
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_TRUE(p.measured.delivered);
  EXPECT_TRUE(p.measured.transports.empty());
  EXPECT_TRUE(has(p.verdict.reasons, "intra-process"));
  // the deliveries are proven and no packet is missing: nothing to warn about (#201)
  EXPECT_FALSE(has(p.verdict.warnings, "delivered-without-measured-traffic"));
  EXPECT_FALSE(has(p.verdict.warnings, "no-traffic-observed"));
  EXPECT_EQ(p.verdict.confidence, Confidence::Certain);   // prediction untouched
}

TEST(ApplyStats, IntraProcessPairWithoutADeliveryIsStillIdle)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  in_process(eps[0], 1, 1);
  in_process(eps[1], 1, 2);
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_TRUE(has(p.verdict.reasons, "intra-process"));
  EXPECT_TRUE(has(p.verdict.warnings, "no-traffic-observed"));
}

TEST(ApplyStats, MeasuredPacketsBeatTheIntraProcessPrediction)
{
  // a custom <prefix>, a build with intra-process delivery off, or a multicast group shared
  // with readers elsewhere: what the counters show wins (#201)
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  in_process(eps[0], 1, 1);
  in_process(eps[1], 1, 2);
  auto topics = summarize(eps);
  ASSERT_TRUE(has(topics[0].pairs[0].verdict.reasons, "intra-process"));
  auto stats = stats_with(
    eps[0], {TrafficSample{eps[0].participant_guid_prefix, shm(7413), 10, 1000.0}}, true,
    &eps[1]);
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.measured.packets, 10u);
  EXPECT_FALSE(has(p.verdict.reasons, "intra-process"));
  EXPECT_TRUE(has(p.verdict.reasons, "measured-shm-traffic"));
}

TEST(ApplyStats, IntraProcessDataSharingIsNotConfirmedByASilentDataCount)
{
  // DATA_COUNT stays 0 for the opposite reason: the samples never reach the data-sharing
  // path at all, so it confirms nothing about zero-copy delivery (#201)
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}, DataSharingKind::On, {1}));
  eps.push_back(make(false, HOST_A, {shm(7413)}, DataSharingKind::On, {1}));
  in_process(eps[0], 1, 1);
  in_process(eps[1], 1, 2);
  auto topics = summarize(eps);
  auto stats = stats_with(eps[0], {}, true, &eps[1]);
  stats.statistics_writers.insert({eps[0].participant_guid_prefix, kStatsDataCountTopic});
  apply_stats(topics, stats);
  const auto & p = topics[0].pairs[0];
  EXPECT_EQ(p.verdict.confidence, Confidence::Likely);
  EXPECT_TRUE(has(p.verdict.reasons, "intra-process"));
  EXPECT_FALSE(has(p.verdict.reasons, "datasharing-confirmed-no-data-submessages"));
  EXPECT_FALSE(has(p.verdict.reasons, "datasharing-confirmed-no-traffic"));
}

TEST(NoteUnmeasuredPairs, IntraProcessPairsAreLeftOutAsDataSharingPairsAre)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));    // intra-process pair
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  in_process(eps[0], 1, 1);
  in_process(eps[1], 1, 2);
  eps.push_back(make(true, HOST_A, {shm(7417)}));    // pair across two processes
  eps.push_back(make(false, HOST_A, {shm(7419)}));
  in_process(eps[2], 3, 1);
  in_process(eps[3], 4, 1);
  for (size_t i = 2; i < 4; ++i) {
    eps[i].dds_topic = "rt/other";
    eps[i].ros_topic = "/other";
  }
  auto topics = summarize(eps);
  StatsData stats;
  stats.enabled = true;
  stats.participants_with_stats = {eps[0].participant_guid_prefix,
    eps[2].participant_guid_prefix};
  stats.delivered[{eps[0].guid, eps[1].guid}] = 1;
  stats.delivered[{eps[2].guid, eps[3].guid}] = 1;
  apply_stats(topics, stats);
  note_unmeasured_pairs(topics, stats);
  // only the pair that had to send something counts as a lost measurement (#201)
  EXPECT_EQ(stats.pairs_delivered, 1u);
  EXPECT_EQ(stats.pairs_delivered_unmeasured, 1u);
  EXPECT_EQ(stats.pairs_delivered_absent, 1u);
  EXPECT_TRUE(has(stats.warnings, "rtps-sent-absent"));

  // without it, an intra-process-only system reports nothing and prescribes nothing
  // the pairs point into the endpoints: a temporary vector would leave them dangling
  const std::vector<Endpoint> intra_eps{eps[0], eps[1]};
  auto intra_only = summarize(intra_eps);
  StatsData s2;
  s2.enabled = true;
  s2.participants_with_stats = {eps[0].participant_guid_prefix};
  s2.delivered[{eps[0].guid, eps[1].guid}] = 1;
  apply_stats(intra_only, s2);
  note_unmeasured_pairs(intra_only, s2);
  EXPECT_EQ(s2.pairs_delivered, 0u);
  EXPECT_EQ(s2.pairs_delivered_absent, 0u);
  EXPECT_FALSE(has(s2.warnings, "rtps-sent-absent"));
  EXPECT_TRUE(rtps_sent_absent_warning(s2).empty());
}

TEST(CountMeasurablePairs, PairsWhoseTwoEndsAreInDifferentProcesses)
{
  std::vector<Endpoint> eps;
  eps.push_back(make(true, HOST_A, {shm(7415)}));
  eps.push_back(make(false, HOST_A, {shm(7413)}));
  in_process(eps[0], 1, 1);
  in_process(eps[1], 1, 2);
  // one process: every delivery is intra-process, nothing can ever be measured (#201)
  EXPECT_EQ(count_measurable_pairs(eps, {}), 0u);
  // a second reader in another process makes one pair measurable
  eps.push_back(make(false, HOST_A, {shm(7417)}));
  in_process(eps[2], 2, 1);
  EXPECT_EQ(count_measurable_pairs(eps, {}), 1u);
  // ... and it is the tool's own reader that is not counted, as in reader_destinations()
  EXPECT_EQ(count_measurable_pairs(eps, {eps[2].participant_guid_prefix}), 0u);
  // endpoints of another topic are not paired
  eps.push_back(make(true, HOST_A, {shm(7419)}));
  in_process(eps[3], 5, 1);
  eps[3].dds_topic = "rt/other";
  EXPECT_EQ(count_measurable_pairs(eps, {}), 1u);
  // a publisher-only system has nothing to send to, and settles for the same reason
  EXPECT_EQ(count_measurable_pairs({eps[0], eps[3]}, {}), 0u);
  // another vendor shares a process with nobody: its writer x reader pairs all count
  std::vector<Endpoint> other;
  other.push_back(make(true, HOST_A, {udp4("10.0.0.1")}));
  other.push_back(make(false, HOST_A, {udp4("10.0.0.2")}));
  in_process(other[0], 1, 1);
  in_process(other[1], 1, 2);
  other[0].guid_bytes[1] = 0x03;
  other[1].guid_bytes[1] = 0x03;
  EXPECT_EQ(count_measurable_pairs(other, {}), 1u);
}

TEST(ReaderDestinations, LocatorsOfDiscoveredReadersOutsideTheToolsOwnParticipants)
{
  // #179: the writers' locators and the tool's own reader never count
  // #196: a group a reader announces does count, whole - the pairs of a multicast-only reader
  // are measured through nothing else
  auto reader = make(false, HOST_A, {shm(7411), udp4("10.0.0.5", 7411)});
  reader.participant_guid_prefix = "01.0f.aa.bb.00.00.00.00.00.00.00.01";
  reader.multicast = {Locator{LocatorKind::UDPv4, "239.255.0.7", 7900}};
  auto writer = make(true, HOST_A, {shm(7413), udp4("10.0.0.5", 7413)});
  writer.participant_guid_prefix = "01.0f.aa.bb.00.00.00.00.00.00.00.02";
  writer.multicast = {Locator{LocatorKind::UDPv4, "239.255.0.8", 7900}};
  auto own = make(false, HOST_A, {shm(7453), udp4("10.0.0.5", 7453)});
  own.participant_guid_prefix = "01.0f.aa.bb.00.00.00.00.00.00.00.09";
  own.multicast = {Locator{LocatorKind::UDPv4, "239.255.0.9", 7900}};
  const auto dst = reader_destinations({reader, writer, own}, {own.participant_guid_prefix});
  const std::set<std::pair<LocatorKind, uint32_t>> expected_unicast{
    {LocatorKind::SHM, 7411}, {LocatorKind::UDPv4, 7411}};
  const std::set<std::tuple<LocatorKind, std::string, uint32_t>> expected_multicast{
    {LocatorKind::UDPv4, "239.255.0.7", 7900}};
  EXPECT_EQ(dst.unicast_ports, expected_unicast);
  EXPECT_EQ(dst.multicast_locators, expected_multicast);
  EXPECT_FALSE(dst.empty());
}

TEST(MeasuresAPair, ADeltaTowardsALocatorADiscoveredReaderReceivesOn)
{
  // #179: the Lyrical medium run at 8 s had 47 instances with a delta, every one of them
  // metatraffic (multicast 7400, SHM 7000-7019) or the tool's own port (SHM 7453), and
  // settled with no pair measured; the reader ports of the load were 7411-7449
  // #196: the group a multicast-only reader announces is the one destination its pairs have
  ReaderDestinations readers;
  readers.unicast_ports = {{LocatorKind::SHM, 7411}, {LocatorKind::UDPv4, 7411}};
  readers.multicast_locators = {{LocatorKind::UDPv4, "239.255.0.7", 7900}};
  auto uc = [](LocatorKind kind, uint32_t port, uint64_t first, uint64_t last) {
      TrafficSample t;
      t.dst = Locator{kind, kind == LocatorKind::SHM ? "" : "10.0.0.5", port};
      t.packets_first = first;
      t.packets = last;
      return t;
    };
  auto mc = [](const std::string & address, uint32_t port, uint64_t first, uint64_t last) {
      TrafficSample t;
      t.dst = Locator{LocatorKind::UDPv4, address, port};
      t.packets_first = first;
      t.packets = last;
      return t;
    };
  EXPECT_TRUE(measures_a_pair(uc(LocatorKind::SHM, 7411, 10, 12), readers));
  EXPECT_TRUE(measures_a_pair(uc(LocatorKind::UDPv4, 7411, 10, 12), readers));
  // the group the reader announced: the only destination a multicast-only pair ever has
  EXPECT_TRUE(measures_a_pair(mc("239.255.0.7", 7900, 10, 12), readers));
  // a reader destination with only its first sample is not measured yet
  EXPECT_FALSE(measures_a_pair(uc(LocatorKind::SHM, 7411, 10, 10), readers));
  EXPECT_FALSE(measures_a_pair(mc("239.255.0.7", 7900, 10, 10), readers));
  // metatraffic and the tool's own port move first, and prove nothing about a pair
  EXPECT_FALSE(measures_a_pair(mc("239.255.0.1", 7400, 10, 40), readers));
  EXPECT_FALSE(measures_a_pair(uc(LocatorKind::SHM, 7000, 10, 40), readers));
  EXPECT_FALSE(measures_a_pair(uc(LocatorKind::SHM, 7453, 10, 40), readers));
  // a group nobody announced is another group: the whole locator is the key, the port alone
  // is shared with every other group in the domain
  EXPECT_FALSE(measures_a_pair(mc("239.255.0.8", 7900, 10, 12), readers));
  // the kind is part of the key: the same number on another transport is another port
  EXPECT_FALSE(measures_a_pair(uc(LocatorKind::UDPv6, 7411, 10, 12), readers));
  // without a reader set nothing counts
  EXPECT_FALSE(measures_a_pair(uc(LocatorKind::SHM, 7411, 10, 12), {}));
}

TEST(WatchReady, QuietAloneWithoutStatsQuietAndTheMinimumWithStats)
{
  // without --stats the first frame follows discovery, however early
  EXPECT_TRUE(watch_ready(true, 1.0, false));
  EXPECT_FALSE(watch_ready(false, 12.0, false));
  // with --stats the first frame needs a counter window, but not the settle rule: at medium
  // that rule takes 16-23 s, which are frames the run does not draw (#177)
  EXPECT_TRUE(watch_ready(true, kStatsSettleMinSeconds, true));
  EXPECT_TRUE(watch_ready(true, 12.0, true));
  EXPECT_FALSE(watch_ready(true, kStatsSettleMinSeconds - 0.1, true));
  EXPECT_FALSE(watch_ready(false, 12.0, true));
}

TEST(StatisticsLossWarning, NothingLostSaysNothing)
{
  StatsData s;
  EXPECT_FALSE(statistics_samples_were_lost(s));
  EXPECT_EQ(statistics_loss_warning(s), "");
  s.samples = 1000;
  s.samples_lost_at_start = 4000;   // the burst from before the readers matched is not the tool
  EXPECT_FALSE(statistics_samples_were_lost(s));
  EXPECT_EQ(statistics_loss_warning(s), "");
}

TEST(StatisticsLossWarning, NamesTheLossAgainstEverythingThatShouldHaveArrived)
{
  StatsData s;
  s.samples = 8529;
  s.samples_lost = 682142;
  s.samples_lost_at_start = 120;   // out of both the numerator and the denominator
  s.pairs_delivered = 2400;
  s.pairs_delivered_unmeasured = 37;
  EXPECT_TRUE(statistics_samples_were_lost(s));
  EXPECT_EQ(
    statistics_loss_warning(s),
    "warning: 682142 of 690671 statistics samples were lost (the tool could not keep up) and "
    "37 of 2400 pairs with proven deliveries show no measured packet - enable statistics on "
    "fewer nodes, or keep FASTDDS_STATISTICS to the aliases you need "
    "(e.g. RTPS_SENT_TOPIC;RTPS_LOST_TOPIC)");
}

TEST(StatisticsLossWarning, LossThatCostsNoMeasurementSaysNothing)
{
  // #147: the counters are cumulative and the tool prints last - first, so a sample lost
  // between two that arrived changes nothing. The large rung of #141 lost 925130 of 1040228
  // samples and measured every pair.
  StatsData s;
  s.samples = 115098;
  s.samples_lost = 925130;
  s.samples_rejected = 3;
  EXPECT_FALSE(statistics_samples_were_lost(s));
  EXPECT_EQ(statistics_loss_warning(s), "");
}

TEST(StatisticsLossWarning, AnUnmeasuredPairWithoutLossIsNotTheToolFallingBehind)
{
  // large samples over SHM on a slow machine (delivered-without-measured-traffic): nothing lost
  StatsData s;
  s.samples = 1000;
  s.pairs_delivered = 10;
  s.pairs_delivered_unmeasured = 4;
  s.samples_lost_at_start = 4000;
  EXPECT_FALSE(statistics_samples_were_lost(s));
  EXPECT_EQ(statistics_loss_warning(s), "");
}

namespace
{
Pair delivered_pair(uint64_t packets)
{
  Pair p;
  p.measured.available = true;
  p.measured.delivered = true;
  p.measured.packets = packets;
  p.verdict.transport = Transport::SHM;
  return p;
}
}  // namespace

TEST(StatisticsLossWarning, CountsThePairsADeliveryProofShowsUnmeasured)
{
  TopicSummary t;
  t.pairs.push_back(delivered_pair(12));   // measured
  t.pairs.push_back(delivered_pair(0));    // delivered, no packet: the lost measurement
  // no delivery proof: idle and starved look the same, so it is in neither number
  t.pairs.push_back(delivered_pair(0));
  t.pairs.back().measured.delivered = false;
  // no RTPS trace by design
  t.pairs.push_back(delivered_pair(0));
  t.pairs.back().verdict.transport = Transport::DataSharing;
  // explained by the writer side's instance limit, not by the tool's loss
  t.pairs.push_back(delivered_pair(0));
  t.pairs.back().verdict.warnings = {"stats-writer-instance-limit-suspected"};
  // the writer's participant publishes no statistics
  t.pairs.push_back(delivered_pair(0));
  t.pairs.back().measured.available = false;

  StatsData s;
  s.samples = 100;
  note_unmeasured_pairs({t}, s);
  EXPECT_EQ(s.pairs_delivered, 2u);
  EXPECT_EQ(s.pairs_delivered_unmeasured, 1u);
  // #152: nothing was lost, so nothing the tool did explains the pair
  EXPECT_EQ(s.pairs_delivered_absent, 1u);
  EXPECT_EQ(s.warnings, std::vector<std::string>{"rtps-sent-absent"});

  // its RTPS_SENT instance was seen and samples were lost: that loss explains it
  t.pairs[1].measured.packets_total = 40;
  s.samples_lost = 5;
  note_unmeasured_pairs({t}, s);
  note_unmeasured_pairs({t}, s);     // every --watch frame: one code, not one per frame
  EXPECT_EQ(s.warnings, std::vector<std::string>{"stats-samples-lost"});

  // the second RTPS_SENT sample arrived: the measurement is back and the warning goes
  t.pairs[1].measured.packets = 3;
  note_unmeasured_pairs({t}, s);
  EXPECT_EQ(s.pairs_delivered_unmeasured, 0u);
  EXPECT_TRUE(s.warnings.empty());
}

TEST(RtpsSentAbsentWarning, SplitsTheUnmeasuredPairsByWhatALossCanExplain)
{
  // #152: Fast DDS 3.6 statistics writers stall between periodic heartbeats. A pair whose
  // RTPS_SENT instance never arrived is not explained by a lost sample, whatever was lost.
  TopicSummary t;
  t.pairs.push_back(delivered_pair(0));   // no instance at all
  t.pairs.push_back(delivered_pair(0));   // instance seen, no delta
  t.pairs.back().measured.packets_total = 7;
  t.pairs.push_back(delivered_pair(9));

  StatsData s;
  s.samples = 100;
  note_unmeasured_pairs({t}, s);
  EXPECT_EQ(s.pairs_delivered_unmeasured, 2u);
  EXPECT_EQ(s.pairs_delivered_absent, 2u);   // no loss: both
  EXPECT_EQ(s.warnings, std::vector<std::string>{"rtps-sent-absent"});
  EXPECT_EQ(statistics_loss_warning(s), "");
  EXPECT_NE(rtps_sent_absent_warning(s).find("2 of 3 pairs"), std::string::npos);
  // the variable of each distribution (#329)
  EXPECT_NE(
    rtps_sent_absent_warning(s).find("FASTRTPS_DEFAULT_PROFILES_FILE on Humble and Jazzy"),
    std::string::npos);
  EXPECT_NE(
    rtps_sent_absent_warning(s).find("FASTDDS_DEFAULT_PROFILES_FILE on Kilted and later"),
    std::string::npos);

  s.samples_rejected = 1;   // both fire, each counting its own pairs
  note_unmeasured_pairs({t}, s);
  EXPECT_EQ(s.pairs_delivered_absent, 1u);
  EXPECT_EQ(s.warnings, (std::vector<std::string>{"stats-samples-lost", "rtps-sent-absent"}));
  EXPECT_NE(statistics_loss_warning(s).find("and 1 of 3 pairs"), std::string::npos);
  EXPECT_NE(rtps_sent_absent_warning(s).find("1 of 3 pairs"), std::string::npos);

  t.pairs[0].measured.packets = 1;
  t.pairs[1].measured.packets = 1;
  note_unmeasured_pairs({t}, s);
  EXPECT_TRUE(s.warnings.empty());
  EXPECT_EQ(rtps_sent_absent_warning(s), "");
  EXPECT_FALSE(remedy("rtps-sent-absent")->empty());
}

TEST(StatisticsLossWarning, BestEffortLatencyLossIsNotTheToolFallingBehind)
{
  // #141: the HISTORY_LATENCY reader is best-effort by design, so it reports every sequence
  // gap in the loudest topic there is. Those samples coarsen a percentile the pair still
  // shows; they cost no pair its measurement, so they must not raise the warning.
  StatsData s;
  s.samples = 8529;
  s.samples_lost = 248312;
  s.samples_lost_latency = 248312;
  s.pairs_delivered_unmeasured = 1;
  EXPECT_EQ(statistics_counter_samples_lost(s), 0u);
  EXPECT_FALSE(statistics_samples_were_lost(s));
  EXPECT_EQ(statistics_loss_warning(s), "");

  // only the counter part is named, and it alone decides the warning
  s.samples_lost_latency = 248300;
  EXPECT_EQ(statistics_counter_samples_lost(s), 12u);
  EXPECT_TRUE(statistics_samples_were_lost(s));
  EXPECT_NE(
    statistics_loss_warning(s).find("12 of 8541 statistics samples"),
    std::string::npos) << statistics_loss_warning(s);

  // a document written before #141 carries no latency part: everything counts, as it did
  s.samples_lost_latency = 0;
  EXPECT_EQ(statistics_counter_samples_lost(s), 248312u);

  // hand-edited or truncated: the subtraction saturates instead of wrapping around
  s.samples_lost_latency = 999999;
  EXPECT_EQ(statistics_counter_samples_lost(s), 0u);
  EXPECT_FALSE(statistics_samples_were_lost(s));
}

TEST(StatisticsLossWarning, ASingleRejectedSampleIsEnough)
{
  StatsData s;
  s.samples = 10;
  s.samples_rejected = 1;
  EXPECT_FALSE(statistics_samples_were_lost(s));   // #147: harmless until it costs a measurement
  s.pairs_delivered_unmeasured = 1;
  EXPECT_TRUE(statistics_samples_were_lost(s));
  // rejected samples share the count and the code: one number for what is missing
  EXPECT_NE(statistics_loss_warning(s).find("1 of 11 statistics samples"), std::string::npos);
  // a longer run collects more of the loss rather than less, so the stderr line never
  // offers --timeout, and the remedy says outright that it does not help
  EXPECT_EQ(statistics_loss_warning(s).find("--timeout"), std::string::npos);
  EXPECT_NE(statistics_loss_warning(s).find("FASTDDS_STATISTICS"), std::string::npos);
  EXPECT_NE(remedy("stats-samples-lost")->find("--timeout does not help"), std::string::npos);
}

TEST(StatisticsLateJoinWindow, FollowsEveryWriterMatch)
{
  EXPECT_TRUE(statistics_late_join_window_open(true, 0.0));
  EXPECT_TRUE(statistics_late_join_window_open(true, kStatisticsLateJoinGraceSeconds / 2));
  // five seconds after the last match the burst is over: a node that joins mid-run excuses
  // that much loss, never the losses that keep coming after it
  EXPECT_FALSE(statistics_late_join_window_open(true, kStatisticsLateJoinGraceSeconds));
  EXPECT_FALSE(statistics_late_join_window_open(true, 60.0));

  // The window has to be this wide because a writer announces what its history dropped with
  // one of its next heartbeats: up to 3.9 s after the match on Lyrical. Before the first
  // match of all there is no match for the grace period to run from.
  EXPECT_TRUE(statistics_late_join_window_open(false, 0.0));
  EXPECT_TRUE(statistics_late_join_window_open(false, 60.0));
}

// ---- service and action grouping (#84) --------------------------------------

namespace
{

/// One endpoint of a service or action member topic, in a participant of its own.
Endpoint member_ep(
  bool writer, const std::string & dds_topic, const std::string & dds_type, uint8_t participant)
{
  Endpoint e = make(writer, HOST_A, {udp4("10.0.0.1"), shm()});
  e.dds_topic = dds_topic;
  e.dds_type = dds_type;
  const RosName ros = demangle_topic(dds_topic);
  e.ros_topic = ros.kind == RosEntityKind::NotRos ? "" : ros.name;
  e.ros_type = demangle_type(dds_type);
  in_process(e, participant, participant);
  return e;
}

constexpr char kSrvReq[] = "example_interfaces::srv::dds_::AddTwoInts_Request_";
constexpr char kSrvRes[] = "example_interfaces::srv::dds_::AddTwoInts_Response_";

/// The eight endpoints of one service call: the client in participant 2, the server in 1.
std::vector<Endpoint> service_endpoints(uint8_t client = 2, uint8_t server = 1)
{
  return {
    member_ep(true, "rq/add_two_intsRequest", kSrvReq, client),
    member_ep(false, "rq/add_two_intsRequest", kSrvReq, server),
    member_ep(true, "rr/add_two_intsReply", kSrvRes, server),
    member_ep(false, "rr/add_two_intsReply", kSrvRes, client),
  };
}

/// The client side alone, for a second caller of a service somebody else offers.
std::vector<Endpoint> service_client_endpoints(uint8_t client)
{
  return {
    member_ep(true, "rq/add_two_intsRequest", kSrvReq, client),
    member_ep(false, "rr/add_two_intsReply", kSrvRes, client),
  };
}

/// The sixteen endpoints of one action: three services and two topics, client 2, server 1.
std::vector<Endpoint> action_endpoints(const std::string & action = "fibonacci")
{
  const std::string a = "example_interfaces::action::dds_::Fibonacci_";
  const std::string rq = "rq/" + action + "/_action/";
  const std::string rr = "rr/" + action + "/_action/";
  const std::string rt = "rt/" + action + "/_action/";
  std::vector<Endpoint> out;
  using Str = const std::string &;
  const auto service = [&](Str suffix, Str req, Str res) {
      out.push_back(member_ep(true, rq + suffix + "Request", req, 2));
      out.push_back(member_ep(false, rq + suffix + "Request", req, 1));
      out.push_back(member_ep(true, rr + suffix + "Reply", res, 1));
      out.push_back(member_ep(false, rr + suffix + "Reply", res, 2));
    };
  service("send_goal", a + "SendGoal_Request_", a + "SendGoal_Response_");
  service(
    "cancel_goal", "action_msgs::srv::dds_::CancelGoal_Request_",
    "action_msgs::srv::dds_::CancelGoal_Response_");
  service("get_result", a + "GetResult_Request_", a + "GetResult_Response_");
  out.push_back(member_ep(true, rt + "feedback", a + "FeedbackMessage_", 1));
  out.push_back(member_ep(false, rt + "feedback", a + "FeedbackMessage_", 2));
  out.push_back(member_ep(true, rt + "status", "action_msgs::msg::dds_::GoalStatusArray_", 1));
  out.push_back(member_ep(false, rt + "status", "action_msgs::msg::dds_::GoalStatusArray_", 2));
  return out;
}

const TopicSummary & topic_by_dds(
  const std::vector<TopicSummary> & topics, std::string_view dds)
{
  for (const auto & t : topics) {
    if (t.dds_topic == dds) {
      return t;
    }
  }
  throw std::runtime_error("no topic " + std::string(dds));
}

}  // namespace

TEST(Grouping, RequestAndReplyAreOneServiceInBothDirections)
{
  const auto endpoints = service_endpoints();
  const auto topics = summarize(endpoints);
  ASSERT_EQ(topics.size(), 2u);
  const auto & req = topic_by_dds(topics, "rq/add_two_intsRequest");
  const auto & res = topic_by_dds(topics, "rr/add_two_intsReply");
  EXPECT_EQ(req.kind, TopicKind::Service);
  EXPECT_EQ(res.kind, TopicKind::Service);
  EXPECT_EQ(req.group, "/add_two_ints");
  EXPECT_EQ(res.group, "/add_two_ints");
  EXPECT_EQ(req.direction, GroupDirection::ToServer);
  EXPECT_EQ(res.direction, GroupDirection::ToClient);
  EXPECT_EQ(member_label(req), "request");
  EXPECT_EQ(member_label(res), "reply");
}

TEST(DisplayRows, AServiceCallIsOneRowWithOneMemberPairEachWay)
{
  const auto endpoints = service_endpoints();
  const auto topics = summarize(endpoints);
  const auto rows = display_rows(topics);
  ASSERT_EQ(rows.size(), 1u);
  const auto & row = rows[0];
  EXPECT_EQ(row.kind, TopicKind::Service);
  EXPECT_EQ(row.name, "/add_two_ints");
  // the display type is the common stem: "_Request" / "_Response" are what the rmw added
  EXPECT_EQ(row.type, "example_interfaces/srv/AddTwoInts");
  EXPECT_EQ(row.to_server.size(), 1u);
  EXPECT_EQ(row.to_client.size(), 1u);
  EXPECT_EQ(row.members.size(), 2u);
  EXPECT_TRUE(row.unpaired_members.empty());
  ASSERT_NE(row.client, nullptr);
  ASSERT_NE(row.server, nullptr);
  EXPECT_EQ(row.requester, row.client->participant_guid_prefix);
  EXPECT_EQ(row.replier, row.server->participant_guid_prefix);
  // the client writes the request and reads the reply
  EXPECT_EQ(row.to_server[0].second->writer->participant_guid_prefix, row.requester);
  EXPECT_EQ(row.to_client[0].second->reader->participant_guid_prefix, row.requester);
}

TEST(DisplayRows, AnActionIsOneRowWithThreePairsToTheServerAndFiveBack)
{
  const auto endpoints = action_endpoints();
  const auto topics = summarize(endpoints);
  ASSERT_EQ(topics.size(), 8u);
  for (const auto & t : topics) {
    EXPECT_EQ(t.kind, TopicKind::Action) << t.dds_topic;
    EXPECT_EQ(t.group, "/fibonacci") << t.dds_topic;
  }
  const auto rows = display_rows(topics);
  ASSERT_EQ(rows.size(), 1u);
  const auto & row = rows[0];
  EXPECT_EQ(row.kind, TopicKind::Action);
  EXPECT_EQ(row.name, "/fibonacci");
  // cancel_goal and status carry action_msgs types every action shares: they would print
  // boilerplate, so the row is named after send_goal, get_result and feedback alone
  EXPECT_EQ(row.type, "example_interfaces/action/Fibonacci");
  EXPECT_EQ(row.to_server.size(), 3u);
  EXPECT_EQ(row.to_client.size(), 5u);
  EXPECT_EQ(row.members.size(), 8u);
  EXPECT_EQ(member_label(topic_by_dds(topics, "rt/fibonacci/_action/feedback")), "feedback");
  EXPECT_EQ(
    member_label(topic_by_dds(topics, "rq/fibonacci/_action/send_goalRequest")), "send_goal");
}

TEST(DisplayRows, EveryClientOfOneServiceGetsItsOwnRow)
{
  auto endpoints = service_endpoints(2, 1);
  for (auto & e : service_client_endpoints(3)) {
    endpoints.push_back(e);
  }
  const auto topics = summarize(endpoints);
  const auto rows = display_rows(topics);
  // two clients, one server: two rows that differ only in the requester, never one row
  // carrying both -- the table has no node column to tell them apart afterwards
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0].name, "/add_two_ints");
  EXPECT_EQ(rows[1].name, "/add_two_ints");
  EXPECT_NE(rows[0].requester, rows[1].requester);
  EXPECT_EQ(rows[0].replier, rows[1].replier);
  for (const auto & row : rows) {
    EXPECT_EQ(row.to_server.size(), 1u);
    EXPECT_EQ(row.to_client.size(), 1u);
  }
}

TEST(DisplayRows, AServiceNobodyCallsStillGetsARow)
{
  // what every node's own parameter services look like: the server, and no client at all
  const std::vector<Endpoint> endpoints = {
    member_ep(false, "rq/talker/get_parametersRequest", kSrvReq, 1),
    member_ep(true, "rr/talker/get_parametersReply", kSrvRes, 1),
  };
  const auto topics = summarize(endpoints);
  const auto rows = display_rows(topics);
  ASSERT_EQ(rows.size(), 1u);
  const auto & row = rows[0];
  EXPECT_EQ(row.name, "/talker/get_parameters");
  EXPECT_TRUE(row.to_server.empty());
  EXPECT_TRUE(row.to_client.empty());
  EXPECT_EQ(row.client, nullptr);
  ASSERT_NE(row.server, nullptr);
  EXPECT_EQ(row.unpaired_members.size(), 2u);
  EXPECT_EQ(row.unpaired_endpoints.size(), 2u);
  EXPECT_EQ(row.type, "example_interfaces/srv/AddTwoInts");
}

TEST(DisplayRows, NoEndpointAndNoPairOfAGroupIsLeftWithoutARow)
{
  auto endpoints = service_endpoints(2, 1);
  for (auto & e : service_client_endpoints(3)) {
    endpoints.push_back(e);
  }
  // a client of a service nobody offers, and a service nobody calls
  endpoints.push_back(member_ep(true, "rq/lonelyRequest", kSrvReq, 4));
  endpoints.push_back(member_ep(false, "rr/lonelyReply", kSrvRes, 4));
  endpoints.push_back(member_ep(false, "rq/offeredRequest", kSrvReq, 5));
  endpoints.push_back(member_ep(true, "rr/offeredReply", kSrvRes, 5));
  const auto topics = summarize(endpoints);
  std::set<const Endpoint *> seen;
  std::set<const Pair *> pairs;
  size_t placements = 0;
  for (const auto & row : display_rows(topics)) {
    for (const auto * dir : {&row.to_server, &row.to_client}) {
      for (const auto & m : *dir) {
        ++placements;
        pairs.insert(m.second);
        seen.insert(m.second->writer);
        seen.insert(m.second->reader);
      }
    }
    for (const auto * e : row.unpaired_endpoints) {
      seen.insert(e);
    }
  }
  // nothing vanishes: a row for every endpoint, paired or not. A server shared by two
  // clients is in both their rows -- but each of its pairs is in one row and one only, so
  // no traffic is counted twice either.
  EXPECT_EQ(seen.size(), endpoints.size());
  size_t total_pairs = 0;
  for (const auto & t : topics) {
    total_pairs += t.pairs.size();
  }
  EXPECT_EQ(pairs.size(), total_pairs);
  EXPECT_EQ(placements, total_pairs);
}

TEST(ActionMember, TheNameAloneNeverMakesAnAction)
{
  // "/_action/" is not reserved, and every one of these reached the wire when measured
  const auto kind_of = [](const std::vector<Endpoint> & endpoints, const std::string & dds) {
      return topic_by_dds(summarize(endpoints), dds).kind;
    };

  // a service under an action's namespace whose last segment is not one of the five
  const std::string bar = "rq/foo/_action/barRequest";
  EXPECT_EQ(kind_of({member_ep(false, bar, kSrvReq, 1)}, bar), TopicKind::Service);

  // byte-for-byte an action's goal service, carrying somebody else's type
  const std::string twin = "rq/fibonacci2/_action/send_goalRequest";
  EXPECT_EQ(kind_of({member_ep(false, twin, kSrvReq, 1)}, twin), TopicKind::Service);

  // no action name in front of the separator
  const std::string headless = "rq/_action/send_goalRequest";
  EXPECT_EQ(kind_of({member_ep(false, headless, kSrvReq, 1)}, headless), TopicKind::Service);

  // the separator without a member behind it
  EXPECT_EQ(
    kind_of({member_ep(false, "rq/foo/_actionRequest", kSrvReq, 1)}, "rq/foo/_actionRequest"),
    TopicKind::Service);
}

TEST(ActionMember, StatusAndFeedbackAloneCannotEstablishAnAction)
{
  // `ros2 action list` reports "/baz" for exactly this, two bare publishers. cancel_goal and
  // status are action_msgs types anyone can publish, and feedback here is not an action type,
  // so nothing in the set names an action: plain topics.
  const std::vector<Endpoint> endpoints = {
    member_ep(true, "rt/baz/_action/status", "action_msgs::msg::dds_::GoalStatusArray_", 1),
    member_ep(true, "rt/baz/_action/feedback", "std_msgs::msg::dds_::String_", 1),
  };
  const auto topics = summarize(endpoints);
  EXPECT_EQ(topic_by_dds(topics, "rt/baz/_action/status").kind, TopicKind::Topic);
  EXPECT_EQ(topic_by_dds(topics, "rt/baz/_action/feedback").kind, TopicKind::Topic);
}

TEST(ActionMember, OneWrongTypeDisqualifiesTheWholeAction)
{
  auto endpoints = action_endpoints();
  for (auto & e : endpoints) {
    if (e.dds_topic == "rt/fibonacci/_action/status") {
      e.dds_type = "std_msgs::msg::dds_::String_";
      e.ros_type = demangle_type(e.dds_type);
    }
  }
  const auto topics = summarize(endpoints);
  // the six service topics fall back to services, the two plain topics to topics: never a
  // half-recognised action, whose row would claim more than the wire proved
  for (const auto & t : topics) {
    EXPECT_NE(t.kind, TopicKind::Action) << t.dds_topic;
  }
  EXPECT_EQ(topic_by_dds(topics, "rt/fibonacci/_action/status").kind, TopicKind::Topic);
  EXPECT_EQ(
    topic_by_dds(topics, "rq/fibonacci/_action/send_goalRequest").kind, TopicKind::Service);
}

TEST(ActionMember, TheActionNameEndsAtTheLastSeparator)
{
  const auto endpoints = action_endpoints("a/_action/b");
  const auto topics = summarize(endpoints);
  for (const auto & t : topics) {
    EXPECT_EQ(t.kind, TopicKind::Action) << t.dds_topic;
    EXPECT_EQ(t.group, "/a/_action/b") << t.dds_topic;
  }
}

TEST(ActionMember, ParsesTheFiveMembersAndNothingElse)
{
  const std::string a = "example_interfaces::action::dds_::Fibonacci_";
  const auto m = parse_action_member(
    "rq/fibonacci/_action/send_goalRequest", a + "SendGoal_Request_");
  EXPECT_TRUE(m.matched);
  EXPECT_TRUE(m.type_ok);
  EXPECT_EQ(m.action, "/fibonacci");
  EXPECT_EQ(m.suffix, "send_goal");
  EXPECT_EQ(m.action_type, "example_interfaces/action/Fibonacci");

  // cancel_goal and status match and type-check, but name no action of their own
  const auto c = parse_action_member(
    "rq/fibonacci/_action/cancel_goalRequest", "action_msgs::srv::dds_::CancelGoal_Request_");
  EXPECT_TRUE(c.matched);
  EXPECT_TRUE(c.type_ok);
  EXPECT_TRUE(c.action_type.empty());

  // a request where a reply belongs
  const auto swapped =
    parse_action_member("rq/fibonacci/_action/send_goalRequest", a + "SendGoal_Response_");
  EXPECT_TRUE(swapped.matched);
  EXPECT_FALSE(swapped.type_ok);

  EXPECT_FALSE(parse_action_member("rt/chatter", "std_msgs::msg::dds_::String_").matched);
}

TEST(Severity, EveryKnownCodeHasOneAndTheErrorsAreThePairsThatCannotTalk)
{
  // error: the pair cannot communicate; warning: it does worse than it could, or the
  // environment needs attention; info: a normal state or an observation limit (#247)
  std::set<std::string> errors, warnings;
  for (const auto & c : known_codes()) {
    const auto s = severity(c);
    if (s == Severity::Error) {errors.insert(c);}
    if (s == Severity::Warning) {warnings.insert(c);}
    if (c.size() > 14 && c.compare(c.size() - 14, 14, "-but-delivered") == 0) {
      EXPECT_EQ(s, Severity::Warning) << c;
    }
  }
  EXPECT_EQ(
    errors, (std::set<std::string>{
    "no-common-transport", "shm-ipc-namespace-split", "qos-incompatible",
    "qos-incompatible-reliability", "qos-incompatible-durability",
    "qos-incompatible-deadline", "qos-incompatible-liveliness", "qos-incompatible-ownership",
    "qos-incompatible-partition", "type-name-mismatch", "type-hash-mismatch",
    "type-information-mismatch"}));
  for (const auto * c : {"shm-stale-files", "shm-nearly-full", "reader-no-shm-locator",
      "writer-no-shm-locator", "rtps-packets-lost", "measured-transport-mismatch"})
  {
    EXPECT_EQ(severity(c), Severity::Warning) << c;
  }
  // normal states and observation limits stay info even with a remedy
  for (const auto * c : {"different-host", "no-matching-reader", "no-matching-writer",
      "stats-not-enabled-on-writer", "both-shm-locators", "shm-not-visible"})
  {
    EXPECT_EQ(severity(c), Severity::Info) << c;
  }
  EXPECT_EQ(severity("not-a-code"), Severity::Info);
  EXPECT_EQ(to_string(Severity::Error), "error");
  EXPECT_EQ(to_string(Severity::Warning), "warning");
  EXPECT_EQ(to_string(Severity::Info), "info");
}

namespace
{
TopicSummary doctor_topic(
  const std::string & name, const std::vector<std::vector<std::string>> & pair_codes)
{
  TopicSummary t;
  t.display_topic = name;
  for (const auto & codes : pair_codes) {
    Pair p;
    p.verdict.reasons = codes;
    t.pairs.push_back(p);
  }
  return t;
}
}  // namespace

TEST(DoctorReport, GroupsByCodeAndSortsBySeverityThenPairs)
{
  Snapshot snap;
  snap.topics.push_back(
    doctor_topic(
      "/scan", {{"qos-incompatible-reliability"}, {"qos-incompatible-reliability"},
        {"both-shm-locators"}}));
  snap.topics.push_back(doctor_topic("/a", {{"reader-no-shm-locator"}}));
  snap.topics.push_back(doctor_topic("/b", {{"reader-no-shm-locator"}}));
  snap.topics.push_back(doctor_topic("/c", {{"writer-no-shm-locator"}}));
  snap.topics.back().pairs[0].verdict.warnings.push_back("writer-no-shm-locator");  // once
  TopicSummary lonely;
  lonely.display_topic = "/lonely";
  lonely.unmatched_reasons.push_back("no-matching-reader");
  snap.topics.push_back(lonely);
  snap.shm.warnings.push_back("shm-stale-files");

  const auto r = doctor_report(snap, false);
  EXPECT_EQ(r.pairs, 6u);
  EXPECT_EQ(r.topics, 5u);
  EXPECT_FALSE(r.stats);
  EXPECT_EQ(r.info_pairs, 1u);
  std::vector<std::string> order;
  for (const auto & p : r.problems) {
    order.push_back(p.code);
  }
  EXPECT_EQ(
    order, (std::vector<std::string>{"qos-incompatible-reliability", "reader-no-shm-locator",
      "writer-no-shm-locator", "shm-stale-files", "both-shm-locators", "no-matching-reader"}));
  EXPECT_EQ(r.problems[0].pairs, 2u);
  EXPECT_EQ(r.problems[0].topics, (std::vector<std::string>{"/scan"}));
  EXPECT_EQ(r.problems[1].topics, (std::vector<std::string>{"/a", "/b"}));
  EXPECT_EQ(r.problems[2].pairs, 1u);
  EXPECT_EQ(r.problems[3].pairs, 0u);
  EXPECT_TRUE(r.problems[3].topics.empty());
  EXPECT_EQ(r.problems[5].pairs, 0u);
  EXPECT_EQ(r.problems[5].topics, (std::vector<std::string>{"/lonely"}));
  EXPECT_EQ(r.worst(), Severity::Error);
  EXPECT_EQ(r.exit_code(), 2);
}

TEST(DoctorReport, ExitCodeFollowsTheWorstSeverity)
{
  Snapshot snap;
  EXPECT_EQ(doctor_report(snap, true).worst(), std::nullopt);
  EXPECT_EQ(doctor_report(snap, true).exit_code(), 0);
  snap.topics.push_back(doctor_topic("/x", {{"both-shm-locators"}}));
  EXPECT_EQ(doctor_report(snap, true).worst(), Severity::Info);
  EXPECT_EQ(doctor_report(snap, true).exit_code(), 0);
  snap.stats.warnings.push_back("rtps-packets-lost");
  EXPECT_EQ(doctor_report(snap, true).exit_code(), 1);
  snap.topics[0].pairs[0].verdict.reasons.push_back("no-common-transport");
  EXPECT_EQ(doctor_report(snap, true).exit_code(), 2);
}

TEST(DoctorReport, CountsOneProblemOnceOnRealVerdicts)
{
  auto codes_of = [](const DoctorReport & r) {
      std::vector<std::string> out;
      for (const auto & p : r.problems) {
        out.push_back(p.code);
      }
      return out;
    };
  // decide() says qos-incompatible-<policy> and qos-incompatible: the policy is the problem
  auto [w, r] = shm_pair();
  w.qos.reliability = "BEST_EFFORT";
  w.participant_guid_prefix = "P1";
  Snapshot snap;
  snap.endpoints = {w, r};
  snap.topics = summarize(snap.endpoints);
  ASSERT_TRUE(has(snap.topics[0].pairs[0].verdict.warnings, "qos-incompatible"));
  auto report = doctor_report(snap, false);
  EXPECT_EQ(report.problems.front().code, "qos-incompatible-reliability");
  EXPECT_FALSE(has(codes_of(report), "qos-incompatible"));
  EXPECT_EQ(report.exit_code(), 2);

  // delivered anyway: the warning replaces the error
  auto stats = stats_with(snap.endpoints[0], {}, true, &snap.endpoints[1]);
  apply_stats(snap.topics, stats);
  ASSERT_TRUE(has(snap.topics[0].pairs[0].verdict.warnings, "qos-incompatible-but-delivered"));
  report = doctor_report(snap, true);
  EXPECT_EQ(report.problems.front().code, "qos-incompatible-but-delivered");
  EXPECT_FALSE(has(codes_of(report), "qos-incompatible-reliability"));
  EXPECT_EQ(report.exit_code(), 1);

  // Fast DDS 3.x: type-information-mismatch and type-hash-mismatch for one definition change
  Endpoint tw = make(true, HOST_A, {shm(7415)});
  Endpoint tr = make(false, HOST_A, {shm(7413)});
  tw.type_hash = type_hash_of('a');
  tr.type_hash = type_hash_of('b');
  announce(tw, '1', '3');
  announce(tr, '2', '4');
  Snapshot types;
  types.endpoints = {tw, tr};
  types.topics = summarize(types.endpoints);
  ASSERT_TRUE(has(types.topics[0].pairs[0].verdict.reasons, "type-information-mismatch"));
  ASSERT_TRUE(has(types.topics[0].pairs[0].verdict.warnings, "type-hash-mismatch"));
  report = doctor_report(types, false);
  EXPECT_EQ(report.problems.front().code, "type-hash-mismatch");
  EXPECT_EQ(report.problems.front().pairs, 1u);
  EXPECT_FALSE(has(codes_of(report), "type-information-mismatch"));
}

namespace
{
const char LOAD_A[] = "01.0f.aa.aa.01.00.11.11.00.00.00.00";
const char LOAD_B[] = "01.0f.aa.aa.02.00.22.22.00.00.00.00";
const char LOAD_B2[] = "01.0f.aa.aa.02.00.22.22.01.00.00.00";   // the process of B
const char LOAD_OWN[] = "01.0f.aa.aa.09.00.99.99.01.00.00.00";
const HostId LOAD_HOST{0x01, 0x0f, 0xaa, 0xaa};
const HostId LOAD_REMOTE{0x01, 0x0f, 0xbb, 0xbb};

Participant load_participant(
  const std::string & prefix, uint32_t metatraffic_port, const HostId & host = LOAD_HOST,
  const std::string & address = "127.0.0.1")
{
  Participant p;
  p.guid_prefix = prefix;
  p.host_id = host;
  p.discovery_protocol = "SIMPLE";
  p.endpoints = Participant::EndpointCounts{20, 10};
  p.metatraffic_locators = {udp4(address, metatraffic_port)};
  return p;
}

/// A and B of one host, B with a second participant, and the tool's rmw participant; the
/// tool's discovery participant is only known by its UDP port 7414.
Snapshot load_snapshot()
{
  Snapshot s;
  s.local_host_id = LOAD_HOST;
  s.observation_seconds = 8.0;
  auto own = load_participant(LOAD_OWN, 7416);
  own.own = true;
  s.participants = {
    load_participant(LOAD_A, 7410), load_participant(LOAD_B, 7412),
    load_participant(LOAD_B2, 7418), own};
  auto & user = s.discovery_inputs.user_locators;
  user[LOAD_A] = {udp4("127.0.0.1", 7411), shm(7411)};
  user[LOAD_B] = {udp4("127.0.0.1", 7413), shm(7413)};
  user[LOAD_OWN] = {udp4("127.0.0.1", 7417), shm(7417)};
  s.discovery_inputs.own_udp_ports.emplace();
  for (const uint32_t port : {7414u, 7416u, 7417u}) {
    s.discovery_inputs.own_udp_ports->emplace(LocatorKind::UDPv4, port);
  }
  s.stats.enabled = true;
  s.stats.local_addresses = {"127.0.0.1", "10.0.0.1"};
  return s;
}

void sent(Snapshot & s, const std::string & from, const Locator & to, uint64_t packets = 1)
{
  s.stats.traffic.push_back(
    TrafficSample{from, to, 100 + packets, 1000.0 + 10.0 * packets, 100, 1000.0, 2});
}

/// The part that counted the one packet A sent to `to`: "multicast", "unicast", ...
std::string part_of(Snapshot s, const Locator & to, const std::string & from = LOAD_A)
{
  s.stats.traffic.clear();
  sent(s, from, to);
  const auto load = discovery_load(s);
  const auto & t = load.traffic->sent;
  std::string out;
  if (t.multicast.packets > 0) {out += "multicast";}
  if (t.unicast.packets > 0) {out += "unicast";}
  if (t.to_tool.packets > 0) {out += "to_tool";}
  if (t.other.packets > 0) {out += "other";}
  return out;
}

bool lower_bound_of(Snapshot s, const Locator & to)
{
  s.stats.traffic.clear();
  for (const auto & p : s.participants) {
    if (!p.own) {sent(s, p.guid_prefix, udp4("127.0.0.1", 7410));}
  }
  EXPECT_FALSE(discovery_load(s).traffic->lower_bound);
  sent(s, LOAD_A, to);
  return discovery_load(s).traffic->lower_bound;
}
}  // namespace

TEST(DiscoveryLoad, CountsWithoutTheToolsOwnParticipants)
{
  auto s = load_snapshot();
  s.stats.enabled = false;
  auto load = discovery_load(s);
  EXPECT_EQ(load.participants, 3u);
  EXPECT_EQ(load.own_participants, 1u);
  EXPECT_EQ(load.hosts, 1u);
  EXPECT_EQ(load.processes, 2u);
  EXPECT_EQ(load.endpoints, 90u);
  EXPECT_EQ(load.max_endpoints_per_participant, 30u);
  EXPECT_EQ(load.participant_pairs, 6u);
  EXPECT_EQ(load.protocols, (std::map<std::string, size_t>{{"SIMPLE", 3}}));
  ASSERT_EQ(load.per_host.size(), 1u);
  EXPECT_EQ(load.per_host[0].participants, 3u);
  EXPECT_EQ(load.per_host[0].processes, 2u);
  EXPECT_EQ(load.per_host[0].endpoints, 90u);
  EXPECT_FALSE(load.traffic);   // not measured is not 0

  // a server with a prefix of its own: neither its host nor its process is known
  auto server = load_participant("44.53.00.5f.45.50.52.4f.53.49.4d.41", 11811, {0x44, 0x53, 0, 1});
  server.discovery_protocol = "SERVER";
  server.endpoints = Participant::EndpointCounts{};
  s.participants.push_back(server);
  s.participants[0].discovery_protocol = "CLIENT";
  s.participants[1].discovery_protocol = "";
  load = discovery_load(s);
  EXPECT_FALSE(load.hosts);
  EXPECT_FALSE(load.processes);
  ASSERT_EQ(load.per_host.size(), 2u);
  EXPECT_EQ(load.per_host[0].processes, 2u);
  EXPECT_FALSE(load.per_host[1].processes);
  EXPECT_EQ(load.participant_pairs, 0u);   // one SIMPLE participant is left
  EXPECT_EQ(
    load.protocols,
    (std::map<std::string, size_t>{{"", 1}, {"CLIENT", 1}, {"SERVER", 1}, {"SIMPLE", 1}}));

  // #648: DDS Security hides the process but not the host, unless only the addresses told it
  s = load_snapshot();
  auto secured = load_participant("f7.1c.47.9d.11.22.33.44.55.66.77.88", 7420, s.local_host_id);
  secured.vendor = "eProsima";
  s.participants.push_back(secured);
  load = discovery_load(s);
  EXPECT_EQ(load.hosts, 1u);
  EXPECT_FALSE(load.processes);
  s.participants.back().host_id = {0xff, 1, 2, 3};
  EXPECT_FALSE(discovery_load(s).hosts);

  load = discovery_load(Snapshot{});
  EXPECT_EQ(load.participants, 0u);
  EXPECT_EQ(load.participant_pairs, 0u);
  EXPECT_EQ(load.hosts, 0u);
}

TEST(DiscoveryLoad, WarnsAtManySimpleParticipants)   // #253
{
  EXPECT_EQ(kDiscoveryParticipantsHigh, 40u);   // the texts of the code say 40
  auto s = load_snapshot();   // 3 SIMPLE participants and the tool's own
  s.stats.enabled = false;
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  const auto many = [&s](size_t simple) {
      s.participants.resize(4);
      for (size_t i = 3; i < simple; ++i) {
        const std::string n = (i < 10 ? "0" : "") + std::to_string(i);
        s.participants.push_back(
          load_participant("01.0f.aa.aa." + n + ".00.00.00.00.00.00.00", 7500 + 2 * i));
      }
    };
  many(39);
  EXPECT_EQ(discovery_load(s).participant_pairs, 39u * 38u);
  EXPECT_TRUE(discovery_load(s).warnings.empty());   // the tool's own is not counted
  many(40);
  const std::vector<std::string> high{"discovery-participants-high"};
  EXPECT_EQ(discovery_load(s).participant_pairs, 40u * 39u);
  EXPECT_EQ(discovery_load(s).warnings, high);
  s.stats.enabled = true;   // with and without the measured traffic
  EXPECT_EQ(discovery_load(s).warnings, high);
  sent(s, LOAD_A, udp4("127.0.0.1", 7412));
  ASSERT_TRUE(discovery_load(s).traffic);
  EXPECT_EQ(discovery_load(s).warnings, high);

  // a warning with a remedy, of no pair: doctor says it and exits 1
  EXPECT_EQ(severity("discovery-participants-high"), Severity::Warning);
  EXPECT_TRUE(is_snapshot_code("discovery-participants-high"));
  ASSERT_TRUE(remedy("discovery-participants-high"));
  EXPECT_NE(remedy("discovery-participants-high")->find("Discovery Server"), std::string::npos);
  EXPECT_NE(remedy("discovery-participants-high")->find("component"), std::string::npos);
  apply_discovery_load(s);
  auto report = doctor_report(s, true);
  EXPECT_EQ(report.exit_code(), 1);
  ASSERT_EQ(report.problems.size(), 1u);
  EXPECT_EQ(report.problems[0].code, "discovery-participants-high");
  EXPECT_EQ(report.problems[0].severity, Severity::Warning);

  // clients of a Discovery Server do not discover each other
  for (auto & p : s.participants) {
    if (!p.own) {p.discovery_protocol = "CLIENT";}
  }
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  // a participant that does not say its type is not counted either
  for (auto & p : s.participants) {
    if (!p.own) {p.discovery_protocol = "";}
  }
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  apply_discovery_load(s);
  EXPECT_EQ(doctor_report(s, true).exit_code(), 0);
}

TEST(DiscoveryLoad, SaysWhenMetatrafficIsMostOfTheTraffic)   // #253
{
  // the texts of the code say 10 kB/s
  EXPECT_EQ(kDiscoveryTrafficDominantMinBytesPerSecond, 10000.0);
  const std::vector<std::string> dominant{"discovery-traffic-dominant"};
  // sent() counts 10 bytes a packet, and the observation is 8 s: 8000 packets are 10 kB/s.
  // All three participants report, or the numbers would be a lower bound.
  const auto system = [](uint64_t multicast, uint64_t unicast, uint64_t other) {
      auto s = load_snapshot();
      sent(s, LOAD_A, udp4("239.255.0.1", 7400), multicast);
      sent(s, LOAD_B, udp4("127.0.0.1", 7410), unicast);
      sent(s, LOAD_B2, shm(7411), other);   // user data of A
      return s;
    };
  auto load = discovery_load(system(5000, 3000, 7999));
  ASSERT_TRUE(load.traffic);
  EXPECT_FALSE(load.traffic->lower_bound);
  EXPECT_EQ(load.traffic->sent.multicast.bytes + load.traffic->sent.unicast.bytes, 80000.0);
  EXPECT_EQ(load.traffic->sent.other.bytes, 79990.0);
  EXPECT_EQ(load.warnings, dominant);

  // an idle system: metatraffic is nearly all of it, and little
  EXPECT_TRUE(discovery_load(system(5000, 2999, 1)).warnings.empty());
  // as much of everything else, or more: discovery does not dominate
  EXPECT_TRUE(discovery_load(system(5000, 3000, 8000)).warnings.empty());
  EXPECT_TRUE(discovery_load(system(50000, 30000, 90000)).warnings.empty());
  EXPECT_EQ(discovery_load(system(50000, 30000, 1)).warnings, dominant);

  // what the nodes sent to the tool is there because the tool runs: on neither side
  auto s = system(5000, 2999, 1);
  sent(s, LOAD_A, udp4("127.0.0.1", 7414), 100000);
  load = discovery_load(s);
  EXPECT_EQ(load.traffic->sent.to_tool.packets, 100000u);
  EXPECT_TRUE(load.warnings.empty());
  s = system(5000, 3000, 7999);
  sent(s, LOAD_A, udp4("127.0.0.1", 7414), 100000);
  EXPECT_EQ(discovery_load(s).warnings, dominant);

  // the discovery multicast is on the tool's own port: in domain 3 with portBase 9000 and
  // domainIDGain 100 it is 9300, and 8150 is no longer known by its value (#476)
  const auto custom = [](uint32_t port) {
      auto s = load_snapshot();
      s.domain = 3;
      s.discovery_inputs.spdp_port = 9300U;
      sent(s, LOAD_A, udp4("239.255.0.1", port), 5000);
      sent(s, LOAD_B, udp4("127.0.0.1", 7410), 3000);
      sent(s, LOAD_B2, shm(7411), 7999);
      return s;
    };
  load = discovery_load(custom(9300U));
  ASSERT_TRUE(load.traffic);
  EXPECT_EQ(load.traffic->sent.multicast.bytes, 50000.0);
  EXPECT_EQ(load.warnings, dominant);
  load = discovery_load(custom(8150U));
  ASSERT_TRUE(load.traffic);
  EXPECT_EQ(load.traffic->sent.multicast.bytes, 0.0);
  EXPECT_TRUE(load.warnings.empty());

  // a lower bound does not say which side is the larger one: a participant that does not
  // report, a destination that cannot be told, statistics samples that were lost
  s = system(5000, 3000, 7999);
  s.participants.insert(
    s.participants.begin(), load_participant("01.0f.aa.aa.03.00.33.33.00.00.00.00", 7420));
  load = discovery_load(s);
  EXPECT_TRUE(load.traffic->lower_bound);
  EXPECT_TRUE(load.warnings.empty());
  s = system(5000, 3000, 7999);
  s.stats.samples_rejected = 1;
  EXPECT_TRUE(discovery_load(s).traffic->lower_bound);
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  // no length of the observation, no rate
  s = system(5000, 3000, 7999);
  s.observation_seconds = 0.0;
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  // a longer observation of the same bytes is a lower rate
  s.observation_seconds = 8.1;
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  // not measured (no --stats, Humble): nothing to compare
  s = system(5000, 3000, 7999);
  s.stats.enabled = false;
  EXPECT_FALSE(discovery_load(s).traffic);
  EXPECT_TRUE(discovery_load(s).warnings.empty());

  // whatever the discovery protocol: clients of a server have metatraffic too
  s = system(5000, 3000, 7999);
  for (auto & p : s.participants) {
    if (!p.own) {p.discovery_protocol = "CLIENT";}
  }
  EXPECT_EQ(discovery_load(s).warnings, dominant);

  // an information with a remedy, of no pair: it never changes the exit status of doctor,
  // a system that sends little data by design keeps it
  EXPECT_EQ(severity("discovery-traffic-dominant"), Severity::Info);
  EXPECT_TRUE(is_snapshot_code("discovery-traffic-dominant"));
  ASSERT_TRUE(remedy("discovery-traffic-dominant"));
  EXPECT_NE(remedy("discovery-traffic-dominant")->find("Discovery Server"), std::string::npos);
  EXPECT_NE(remedy("discovery-traffic-dominant")->find("by design"), std::string::npos);
  apply_discovery_load(s);
  ASSERT_TRUE(s.discovery_load);
  EXPECT_EQ(s.discovery_load->warnings, dominant);
  auto report = doctor_report(s, true);
  EXPECT_EQ(report.exit_code(), 0);
  for (const auto & p : report.problems) {
    EXPECT_NE(p.severity, Severity::Warning) << p.code;
    EXPECT_NE(p.severity, Severity::Error) << p.code;
  }
  s = system(5000, 3000, 8000);
  apply_discovery_load(s);
  EXPECT_EQ(doctor_report(s, true).exit_code(), 0);
}

TEST(DiscoveryLoad, SaysWhenSimpleParticipantsAreBoundToAWirelessInterface)   // #253
{
  const std::vector<std::string> wifi{"discovery-multicast-over-wifi"};
  // A, B and B2 of the tool's host as the tool receives them: SIMPLE, the unicast locator
  // rewritten to loopback, no multicast locator (Fast DDS does not announce the default one).
  // The kernel says the sockets on 7410 (A) and 7400 are bound to a wireless interface, and
  // that a process other than the tool listens on 7400, the multicast port of domain 0.
  const auto system = [] {
      auto s = load_snapshot();
      s.stats.enabled = false;
      auto & here = s.discovery_inputs.wireless.emplace();
      here.local_addresses = {"127.0.0.1", "192.168.1.5", "192.168.7.7"};
      here.udp_ports = {7400, 7410};
      here.multicast_ports = {7400, 7410};
      return s;
    };
  EXPECT_EQ(discovery_load(system()).warnings, wifi);

  // never on a guess: the kernel was not read (also a document read back, a test's snapshot)
  auto s = system();
  s.discovery_inputs.wireless.reset();
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  EXPECT_TRUE(discovery_load(load_snapshot()).warnings.empty());
  // no wireless interface, or no socket bound to it: read, and nothing to say
  s = system();
  s.discovery_inputs.wireless->udp_ports.clear();
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  // the sockets of the participants are bound elsewhere (an interface whitelist); the
  // multicast port 7400, which every participant shares, is no evidence of any of them
  s = system();
  s.discovery_inputs.wireless->udp_ports = {7400, 7411, 7413, 7420};
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  // the tool's own participant does not count (7416 is its port)
  s.discovery_inputs.wireless->udp_ports = {7416};
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  // one participant is enough, here the second of B
  s.discovery_inputs.wireless->udp_ports = {7418};
  EXPECT_EQ(discovery_load(s).warnings, wifi);

  const auto only_a = [&](const std::function<void(Participant &)> & change) {
      auto one = system();
      change(one.participants[0]);
      return discovery_load(one).warnings;
    };
  EXPECT_EQ(only_a([](Participant &) {}), wifi);
  // not SIMPLE: a client of a Discovery Server (Easy Mode too), another vendor
  EXPECT_TRUE(only_a([](Participant & p) {p.discovery_protocol = "CLIENT";}).empty());
  EXPECT_TRUE(only_a([](Participant & p) {p.discovery_protocol = "SUPER_CLIENT";}).empty());
  EXPECT_TRUE(only_a([](Participant & p) {p.discovery_protocol.clear();}).empty());
  // nobody but the tool listens on the multicast port of discovery (the range LOCALHOST,
  // the shipped unicast_discovery.xml): 7410 is not that port, nor is the port of domain 1
  const auto deaf = [&](const std::function<void(Participant &)> & change) {
      auto one = system();
      one.discovery_inputs.wireless->multicast_ports = {7410, 7650};
      change(one.participants[0]);
      return discovery_load(one).warnings;
    };
  EXPECT_TRUE(deaf([](Participant &) {}).empty());
  s = system();
  s.domain = 1;
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  s.discovery_inputs.wireless->multicast_ports = {7650};
  EXPECT_EQ(discovery_load(s).warnings, wifi);
  // the tool's own SPDP port, from custom port parameters, and not the default (8150 in
  // domain 3); unset (a document read back), the default (#387)
  s = system();
  s.domain = 3;
  s.discovery_inputs.spdp_port = 9300;
  s.discovery_inputs.wireless->multicast_ports = {9300};
  EXPECT_EQ(discovery_load(s).warnings, wifi);
  s.discovery_inputs.wireless->multicast_ports = {8150};
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  s.discovery_inputs.spdp_port.reset();
  EXPECT_EQ(discovery_load(s).warnings, wifi);
  // ... unless the participant announces a multicast locator for discovery; a unicast
  // address in that list, or an IPv6 group, is not one
  EXPECT_EQ(
    deaf(
      [](Participant & p) {
        p.metatraffic_multicast_locators = {udp4("239.255.0.9", 7999)};
      }), wifi);
  EXPECT_TRUE(
    deaf(
      [](Participant & p) {
        p.metatraffic_multicast_locators = {udp4("192.168.7.7", 7400)};
      }).empty());
  EXPECT_TRUE(
    deaf(
      [](Participant & p) {
        Locator l;
        l.kind = LocatorKind::UDPv6;
        l.address = "ff02::1";
        l.port = 7400;
        p.metatraffic_multicast_locators = {l};
      }).empty());
  // a participant of another host: its interfaces are not this host's, whatever its port
  EXPECT_TRUE(only_a([](Participant & p) {p.host_id = LOAD_REMOTE;}).empty());
  // the host id of the tool at an address that is none of this network namespace (another
  // container of the machine): the socket with its port here is not its socket
  EXPECT_TRUE(
    only_a(
      [](Participant & p) {
        p.metatraffic_locators = {udp4("172.17.0.3", 7410)};
      }).empty());
  // an address of this host that Fast DDS did not rewrite is one of this host all the same
  EXPECT_EQ(
    only_a([](Participant & p) {p.metatraffic_locators = {udp4("192.168.1.5", 7410)};}),
    wifi);
  // no UDPv4 unicast locator for discovery: nothing to look the socket up by
  EXPECT_TRUE(only_a([](Participant & p) {p.metatraffic_locators = {shm(7410)};}).empty());
  EXPECT_TRUE(only_a([](Participant & p) {p.metatraffic_locators.clear();}).empty());

  // with the other two codes of the load, in the order they are judged
  s = system();
  for (size_t i = 0; i < kDiscoveryParticipantsHigh; ++i) {
    char prefix[40];
    std::snprintf(prefix, sizeof(prefix), "01.0f.aa.aa.%02zx.00.44.44.00.00.00.00", i + 16);
    s.participants.push_back(load_participant(prefix, 7500 + 2 * static_cast<uint32_t>(i)));
  }
  EXPECT_EQ(
    discovery_load(s).warnings,
    (std::vector<std::string>{"discovery-participants-high", "discovery-multicast-over-wifi"}));

  // an information with a remedy, of no pair: doctor says it and ends with 0
  EXPECT_EQ(severity("discovery-multicast-over-wifi"), Severity::Info);
  EXPECT_TRUE(is_snapshot_code("discovery-multicast-over-wifi"));
  ASSERT_TRUE(remedy("discovery-multicast-over-wifi"));
  for (const char * word : {"ROS_STATIC_PEERS", "ROS_LOCALHOST_ONLY=1", "Discovery Server",
      "ROS2_EASY_MODE", "ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST", "Nothing to fix"})
  {
    EXPECT_NE(remedy("discovery-multicast-over-wifi")->find(word), std::string::npos) << word;
  }
  EXPECT_NE(
    explain("discovery-multicast-over-wifi").find("A sign, not a proof"),
    std::string::npos);
  s = system();
  apply_discovery_load(s);
  ASSERT_TRUE(s.discovery_load);
  EXPECT_EQ(s.discovery_load->warnings, wifi);
  const auto report = doctor_report(s, true);
  EXPECT_EQ(report.exit_code(), 0);
  ASSERT_EQ(report.problems.size(), 1u);
  EXPECT_EQ(report.problems[0].code, "discovery-multicast-over-wifi");
  EXPECT_EQ(report.problems[0].severity, Severity::Info);
}

TEST(DiscoveryLoad, SaysItOfParticipantsThatUseUdpv6)   // #387
{
  const std::vector<std::string> wifi{"discovery-multicast-over-wifi"};
  // A, B and B2 with a UDPv6 transport only: the unicast locator rewritten to ::1. The kernel
  // says the sockets on 7410 (A) and 7400 are bound to "::" in /proc/net/udp6 while a
  // wireless interface has an IPv6 address, and that another process listens on 7400 there.
  const auto system = [] {
      auto s = load_snapshot();
      s.stats.enabled = false;
      for (auto & p : s.participants) {
        p.metatraffic_locators = {udp6("::1", p.metatraffic_locators.at(0).port)};
      }
      auto & here = s.discovery_inputs.wireless.emplace();
      here.local_addresses = {"127.0.0.1"};
      here.local_addresses6 = {"::1", "2001:db8::7"};
      here.udp6_ports = {7400, 7410};
      here.multicast6_ports = {7400};
      return s;
    };
  EXPECT_EQ(discovery_load(system()).warnings, wifi);

  // the same ports in /proc/net/udp only: an IPv4 socket is not that of a UDPv6 locator
  auto s = system();
  auto & here = *s.discovery_inputs.wireless;
  here.udp_ports = here.udp6_ports;
  here.multicast_ports = here.multicast6_ports;
  here.udp6_ports.clear();
  here.multicast6_ports.clear();
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  // the unicast socket over IPv6 and the listener over IPv4 only: nobody listens on IPv6
  s = system();
  s.discovery_inputs.wireless->multicast6_ports.clear();
  s.discovery_inputs.wireless->multicast_ports = {7400};
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  // ... unless the participant announces an IPv6 multicast locator for discovery
  Locator group;
  group.kind = LocatorKind::UDPv6;
  group.address = "ff1e::ffff:efff:1";
  group.port = 7400;
  s.participants[0].metatraffic_multicast_locators = {group};
  EXPECT_EQ(discovery_load(s).warnings, wifi);
  // an address of this host that Fast DDS did not rewrite; one that is not of this host
  const auto only_a = [&](const std::string & address) {
      auto one = system();
      for (auto & p : one.participants) {
        if (p.guid_prefix != LOAD_A) {p.metatraffic_locators.clear();}
      }
      one.participants[0].metatraffic_locators = {udp6(address, 7410)};
      return discovery_load(one).warnings;
    };
  EXPECT_EQ(only_a("::1"), wifi);
  EXPECT_EQ(only_a("2001:db8::7"), wifi);
  EXPECT_TRUE(only_a("2001:db8::99").empty());
  // no IPv6 port at all and no IPv4 port: read, and nothing to say
  s = system();
  s.discovery_inputs.wireless->udp6_ports.clear();
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  // the tool's own SPDP port over UDPv6 too: 9300 in domain 3, not the default 8150
  s = system();
  s.domain = 3;
  s.discovery_inputs.spdp_port = 9300;
  s.discovery_inputs.wireless->multicast6_ports = {9300};
  EXPECT_EQ(discovery_load(s).warnings, wifi);
  s.discovery_inputs.wireless->multicast6_ports = {8150};
  EXPECT_TRUE(discovery_load(s).warnings.empty());
  s.discovery_inputs.spdp_port.reset();
  EXPECT_EQ(discovery_load(s).warnings, wifi);
}

TEST(DiscoveryLoad, SumsWhatWasSentDuringTheObservation)
{
  auto s = load_snapshot();
  EXPECT_FALSE(discovery_load(s).traffic);   // statistics on, nobody reports (Humble)
  sent(s, LOAD_A, udp4("239.255.0.1", 7400), 3);
  sent(s, LOAD_A, udp4("127.0.0.1", 7412), 4);
  sent(s, LOAD_A, udp4("127.0.0.1", 7414), 5);
  sent(s, LOAD_A, shm(7413), 6);
  sent(s, LOAD_B, udp4("127.0.0.1", 7410), 7);
  sent(s, LOAD_OWN, udp4("127.0.0.1", 7410), 8);   // the tool's own, and a stranger
  sent(s, "01.0f.cc.cc.01.00.11.11.00.00.00.00", udp4("127.0.0.1", 7410), 9);
  const auto load = discovery_load(s);
  ASSERT_TRUE(load.traffic);
  EXPECT_EQ(load.traffic->window_s, 8.0);
  EXPECT_EQ(load.traffic->participants_reporting, 2u);
  EXPECT_TRUE(load.traffic->lower_bound);   // B2 reports nothing
  const auto & t = load.traffic->sent;
  EXPECT_EQ(t.multicast.packets, 3u);
  EXPECT_EQ(t.multicast.bytes, 30.0);
  EXPECT_EQ(t.multicast.bytes_total, 1030.0);
  EXPECT_EQ(t.unicast.packets, 11u);
  EXPECT_EQ(t.to_tool.packets, 5u);
  EXPECT_EQ(t.other.packets, 6u);

  apply_discovery_load(s);
  ASSERT_TRUE(s.discovery_load);
  ASSERT_TRUE(s.participants[0].discovery_traffic);
  EXPECT_EQ(s.participants[0].discovery_traffic->unicast.packets, 4u);
  ASSERT_TRUE(s.participants[1].discovery_traffic);
  EXPECT_FALSE(s.participants[2].discovery_traffic);   // reported nothing
  EXPECT_FALSE(s.participants[3].discovery_traffic);   // the tool's own

  // a counter that restarted is not a negative amount
  s.stats.traffic = {TrafficSample{LOAD_A, shm(7413), 1, 10.0, 5, 50.0, 2}};
  EXPECT_EQ(discovery_load(s).traffic->sent.other.packets, 0u);
  EXPECT_EQ(discovery_load(s).traffic->sent.other.bytes, 0.0);
}

TEST(DiscoveryLoad, WhatADestinationIs)
{
  const auto s = load_snapshot();
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7412)), "unicast");
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7413)), "other");   // user data
  EXPECT_EQ(part_of(s, shm(7413)), "other");
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7414)), "to_tool");   // its discovery participant
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7416)), "to_tool");   // its rmw participant
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7417)), "other");     // the statistics it receives
  EXPECT_EQ(part_of(s, udp4("10.0.0.1", 7412)), "unicast");    // an address of this host
  EXPECT_EQ(part_of(s, udp4("10.0.0.2", 7412)), "other");      // of nobody known
  EXPECT_EQ(part_of(s, udp4("239.255.0.1", 7400)), "multicast");
  EXPECT_EQ(part_of(s, udp4("239.255.0.1", 7650)), "other");   // another domain's
  EXPECT_EQ(part_of(s, udp4("239.255.0.7", 7400)), "other");

  auto domain = s;
  domain.domain = 1;
  EXPECT_EQ(part_of(domain, udp4("239.255.0.1", 7650)), "multicast");
  auto announced = s;
  announced.participants[1].metatraffic_multicast_locators = {udp4("239.255.0.7", 7900)};
  EXPECT_EQ(part_of(announced, udp4("239.255.0.7", 7900)), "multicast");
  // a group of user data is not metatraffic, and one that is both cannot be told
  announced.discovery_inputs.user_locators[LOAD_B].push_back(udp4("239.255.0.8", 7900));
  EXPECT_EQ(part_of(announced, udp4("239.255.0.8", 7900)), "other");
  EXPECT_FALSE(lower_bound_of(announced, udp4("239.255.0.8", 7900)));
  announced.discovery_inputs.user_locators[LOAD_B].push_back(udp4("239.255.0.1", 7400));
  EXPECT_EQ(part_of(announced, udp4("239.255.0.1", 7400)), "other");
  EXPECT_TRUE(lower_bound_of(announced, udp4("239.255.0.1", 7400)));
}

TEST(DiscoveryLoad, ALocatorOfSeveralParticipants)
{
  // Port 7410 exists in every container: a remote A announces it at its address
  const char remote[] = "01.0f.bb.bb.01.00.11.11.00.00.00.00";
  auto s = load_snapshot();
  s.participants.push_back(load_participant(remote, 7410, LOAD_REMOTE, "10.0.0.9"));
  s.discovery_inputs.user_locators[remote] = {udp4("10.0.0.9", 7411), shm(7412)};
  EXPECT_EQ(part_of(s, udp4("10.0.0.9", 7410)), "unicast");
  EXPECT_EQ(part_of(s, udp4("10.0.0.9", 7411)), "other");
  // the remote's own loopback is not this host's: 7412 and 7414 there are unknown
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7410), remote), "unicast");
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7412), remote), "other");
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7414), remote), "other");
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7416), remote), "other");
  // it reaches the tool at an address of the tool's host
  EXPECT_EQ(part_of(s, udp4("10.0.0.1", 7414), remote), "to_tool");
  EXPECT_EQ(part_of(s, udp4("10.0.0.1", 7416), remote), "to_tool");

  // a Discovery Server whose prefix carries no host, seen on loopback: sender and destination
  const char server[] = "44.53.00.5f.45.50.52.4f.53.49.4d.41";
  s = load_snapshot();
  s.participants.push_back(load_participant(server, 11811, {0x44, 0x53, 0, 0x5f}));
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 11811)), "unicast");
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7412), server), "unicast");
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7414), server), "to_tool");
  // ... and one seen at another address: where its loopback is, is not known
  s.participants.back().metatraffic_locators = {udp4("10.0.0.9", 11811)};
  EXPECT_EQ(part_of(s, udp4("10.0.0.9", 11811)), "unicast");
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7412), server), "other");
  // ... unless all it announces are addresses of this host
  s.participants.back().metatraffic_locators = {udp4("10.0.0.1", 11811)};
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 11811)), "unicast");
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7412), server), "unicast");
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7414), server), "to_tool");
  s.participants.back().metatraffic_locators.push_back(udp4("10.0.0.9", 11811));
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7412), server), "other");
  s.participants.back().metatraffic_locators.clear();
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7412), server), "other");

  // DDS Security: the host is the one resolve_hosts() found, whatever address is announced
  // (Fast DDS 2.6 shows the address that all hosts have as loopback, #650)
  const char secured[] = "f7.1c.47.9d.01.00.11.11.00.00.00.00";
  s = load_snapshot();
  s.participants.push_back(load_participant(secured, 7420, LOAD_REMOTE));
  s.participants.back().vendor = "eProsima";
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7412), secured), "other");
  s.participants.back().host_id = s.local_host_id;
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7412), secured), "unicast");

  // a metatraffic port of one container is a user port of another with the same host id
  s = load_snapshot();
  s.discovery_inputs.user_locators[LOAD_B].push_back(udp4("127.0.0.1", 7410));
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7410)), "other");
  // ... and the tool's port is the metatraffic port of a node as well: counted with the nodes
  s = load_snapshot();
  s.participants[1].metatraffic_locators = {udp4("127.0.0.1", 7416)};
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7416)), "unicast");
  // without /proc the discovery participant's port is nobody's
  s = load_snapshot();
  s.discovery_inputs.own_udp_ports.reset();
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7414)), "other");
  EXPECT_TRUE(lower_bound_of(s, udp4("127.0.0.1", 7414)));
  EXPECT_EQ(part_of(s, udp4("127.0.0.1", 7416)), "to_tool");
}

TEST(DiscoveryLoad, WhenTheTrafficIsALowerBound)
{
  auto s = load_snapshot();
  EXPECT_FALSE(lower_bound_of(s, shm(7413)));
  EXPECT_TRUE(lower_bound_of(s, udp4("10.0.0.2", 7400)));   // a static peer, say

  for (const auto & p : s.participants) {
    if (!p.own) {sent(s, p.guid_prefix, udp4("127.0.0.1", 7410));}
  }
  ASSERT_FALSE(discovery_load(s).traffic->lower_bound);
  // a destination nobody knows costs nothing while nothing is sent there
  sent(s, LOAD_A, udp4("10.0.0.2", 7400), 0);
  EXPECT_FALSE(discovery_load(s).traffic->lower_bound);

  auto lossy = s;
  lossy.stats.samples_lost = 1;
  EXPECT_TRUE(discovery_load(lossy).traffic->lower_bound);
  lossy = s;
  lossy.stats.samples_rejected = 1;
  EXPECT_TRUE(discovery_load(lossy).traffic->lower_bound);

  // exactly the ten instances of a 2.14 writer without the shipped profile
  for (uint32_t i = 0; i < 8; ++i) {
    sent(s, LOAD_A, shm(7000 + i), 0);
  }
  s.stats.writer_instance_limit = true;
  EXPECT_TRUE(discovery_load(s).traffic->lower_bound);
  s.stats.writer_instance_limit = false;
  EXPECT_FALSE(discovery_load(s).traffic->lower_bound);
  s.stats.writer_instance_limit = true;
  sent(s, LOAD_A, shm(7008), 0);   // an eleventh: there is no limit
  EXPECT_FALSE(discovery_load(s).traffic->lower_bound);
}

namespace
{
// docs/troubleshooting{,.ja}.md: for every `## ... {#anchor}` section, the backticked words
// in the second column of the table rows are the reason codes the page lists.
using DocSections = std::map<std::string, std::set<std::string>>;

std::optional<DocSections> read_troubleshooting(const std::string & name)
{
  std::ifstream in(std::string(FTV_SOURCE_DIR) + "/../../docs/" + name);
  if (!in) {
    return std::nullopt;
  }
  DocSections out;
  std::string section;
  std::string line;
  while (std::getline(in, line)) {
    if (line.rfind("## ", 0) == 0) {
      const auto open = line.find("{#");
      const auto close = line.rfind('}');
      section = (open != std::string::npos && close != std::string::npos && close > open) ?
        line.substr(open + 2, close - open - 2) : std::string();
      EXPECT_FALSE(section.empty()) << "docs/" << name << ": the heading \"" << line <<
        "\" has no {#anchor}, so its table rows would not be compared";
      if (!section.empty()) {
        out[section];
      }
      continue;
    }
    if (section.empty() || line.empty() || line[0] != '|') {
      continue;
    }
    const auto first = line.find('|', 1);
    if (first == std::string::npos) {
      continue;
    }
    auto second = line.find('|', first + 1);
    if (second == std::string::npos) {
      second = line.size();
    }
    const auto cell = line.substr(first + 1, second - first - 1);
    for (size_t i = cell.find('`'); i != std::string::npos; ) {
      const auto end = cell.find('`', i + 1);
      if (end == std::string::npos) {
        break;
      }
      out[section].insert(cell.substr(i + 1, end - i - 1));
      i = cell.find('`', end + 1);
    }
  }
  return out;
}

std::set<std::string> all_codes_of(const DocSections & d)
{
  std::set<std::string> out;
  for (const auto & kv : d) {
    out.insert(kv.second.begin(), kv.second.end());
  }
  return out;
}
}  // namespace

TEST(Troubleshooting, EveryCodeIsListedAndNothingElse)
{
  const auto codes = known_codes();
  const std::set<std::string> known(codes.begin(), codes.end());
  for (const std::string name : {"troubleshooting.md", "troubleshooting.ja.md"}) {
    const auto doc = read_troubleshooting(name);
    if (!doc) {
      GTEST_SKIP() << "docs/" << name << " is not next to the sources";
    }
    const auto listed = all_codes_of(*doc);
    ASSERT_FALSE(listed.empty()) << name << ": no code found in the second column of a table";
    for (const auto & c : known) {
      EXPECT_TRUE(listed.count(c)) << "code " << c << " is missing from docs/" << name;
    }
    for (const auto & c : listed) {
      EXPECT_TRUE(known.count(c)) << "docs/" << name << " lists " << c << ", which is no code";
    }
  }
}

TEST(Troubleshooting, EnglishAndJapaneseListTheSameCodesPerSection)
{
  const auto en = read_troubleshooting("troubleshooting.md");
  const auto ja = read_troubleshooting("troubleshooting.ja.md");
  if (!en || !ja) {
    GTEST_SKIP() << "docs/troubleshooting{,.ja}.md is not next to the sources";
  }
  ASSERT_FALSE(en->empty());
  for (const auto & kv : *en) {
    const auto it = ja->find(kv.first);
    ASSERT_TRUE(it != ja->end()) << "section {#" << kv.first << "} is not in troubleshooting.ja.md";
    for (const auto & c : kv.second) {
      EXPECT_TRUE(it->second.count(c)) << c << " is missing from {#" << kv.first <<
        "} of troubleshooting.ja.md";
    }
    for (const auto & c : it->second) {
      EXPECT_TRUE(kv.second.count(c)) << c << " is missing from {#" << kv.first <<
        "} of troubleshooting.md";
    }
  }
  for (const auto & kv : *ja) {
    EXPECT_TRUE(en->count(kv.first)) << "section {#" << kv.first <<
      "} is not in troubleshooting.md";
  }
}

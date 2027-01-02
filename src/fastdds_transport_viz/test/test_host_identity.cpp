// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The host of a participant whose GUID prefix was made by DDS Security (#648).

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/host_identity.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{

const HostId TOOL_HOST{0x01, 0x0f, 0xaa, 0xbb};
const HostId OTHER_HOST{0x01, 0x0f, 0xcc, 0xdd};
// two participants of one enclave: the first 6 bytes are equal wherever they run
const char A[] = "f7.1c.47.9d.3a.20.11.11.11.11.11.11";
const char B[] = "f7.1c.47.9d.3a.20.22.22.22.22.22.22";
const char OTHER_ENCLAVE[] = "9e.05.11.22.33.44.33.33.33.33.33.33";
const char PLAIN[] = "01.0f.cc.dd.12.34.56.78.00.00.00.00";

/// The participants and endpoints of an observation, as the discovery observer hands them over.
struct Graph
{
  std::map<std::string, ParticipantData> participants;
  std::vector<Endpoint> endpoints;
  std::set<std::string> own;
  std::set<std::string> local{"127.0.0.1", "10.0.0.1", "172.17.0.1"};
  HostId local_host{TOOL_HOST};

  void add(
    const std::string & prefix, const std::vector<std::string> & addresses,
    std::optional<HostId> shm_host = std::nullopt, const std::string & vendor = "eProsima")
  {
    HostId id{};
    for (size_t i = 0; i < 4; ++i) {
      id[i] = static_cast<uint8_t>(std::stoul(prefix.substr(3 * i, 2), nullptr, 16));
    }
    ParticipantData p;
    p.host_id = id;
    p.vendor = vendor;
    Endpoint e;
    e.is_writer = endpoints.empty();
    e.participant_guid_prefix = prefix;
    std::copy(id.begin(), id.end(), e.guid_bytes.begin());
    e.host_id = id;
    e.dds_topic = "rt/chatter";
    e.dds_type = "std_msgs::msg::dds_::String_";
    e.qos.reliability = "RELIABLE";
    e.qos.durability = "VOLATILE";
    e.qos.data_sharing = DataSharingKind::Off;   // not allowed with security
    for (const auto & a : addresses) {
      p.metatraffic_locators.push_back(Locator{LocatorKind::UDPv4, a, 7410});
      e.unicast.push_back(Locator{LocatorKind::UDPv4, a, 7411});
    }
    // one port for two participants would be a split IPC namespace
    const uint32_t port = 7411 + 2 * static_cast<uint32_t>(endpoints.size());
    if (shm_host) {
      e.unicast.push_back(Locator{LocatorKind::SHM, "", port});
      e.shm_host_id = shm_host;
    }
    participants[prefix] = p;
    endpoints.push_back(e);
  }

  HostId resolve()
  {
    const auto here = resolve_hosts(endpoints, participants, own, local, local_host);
    for (auto & e : endpoints) {
      e.on_tool_host = e.host_id == here;
      const auto p = participants.find(e.participant_guid_prefix);
      if (p != participants.end()) {EXPECT_EQ(e.host_id, p->second.host_id);}
    }
    return here;
  }

  Verdict verdict() const {return decide(endpoints.at(0), endpoints.at(1));}
};

bool has(const std::vector<std::string> & codes, const std::string & code)
{
  return std::find(codes.begin(), codes.end(), code) != codes.end();
}

}  // namespace

TEST(HostIdentity, SecuredPrefix)
{
  EXPECT_TRUE(is_secured_prefix(A, "eProsima"));
  EXPECT_FALSE(is_secured_prefix(A, "Eclipse Cyclone DDS"));   // its prefix is its own affair
  EXPECT_FALSE(is_secured_prefix(PLAIN, "eProsima"));
  EXPECT_FALSE(is_secured_prefix("44.53.00.5f.45.50.52.4f.53.49.4d.41", "eProsima"));
  EXPECT_FALSE(is_secured_prefix("", "eProsima"));
}

TEST(HostIdentity, OneHostInTwoEnclavesIsOneHostBySharedMemory)
{
  Graph g;
  g.add(A, {"127.0.0.1"}, TOOL_HOST);
  g.add(OTHER_ENCLAVE, {"127.0.0.1"}, TOOL_HOST);
  EXPECT_EQ(g.verdict().transport, Transport::UDPv4);   // what the prefixes alone say
  EXPECT_EQ(g.resolve(), TOOL_HOST);
  EXPECT_EQ(g.verdict().transport, Transport::SHM);
  EXPECT_EQ(g.endpoints[0].host_id, TOOL_HOST);
}

TEST(HostIdentity, HumbleShowsOnlyTheShmLocator)
{
  Graph g;
  g.add(A, {}, TOOL_HOST);
  g.add(OTHER_ENCLAVE, {}, TOOL_HOST);
  EXPECT_EQ(g.verdict().transport, Transport::None);
  g.resolve();
  EXPECT_EQ(g.verdict().transport, Transport::SHM);
}

TEST(HostIdentity, OneEnclaveOnTwoHostsIsTwoHosts)
{
  Graph g;
  g.add(A, {"10.0.0.2"});
  g.add(B, {"10.0.0.3"});
  EXPECT_TRUE(has(g.verdict().reasons, "same-host-guid"));
  g.resolve();
  const auto v = g.verdict();
  EXPECT_TRUE(has(v.reasons, "different-host"));
  EXPECT_FALSE(has(v.reasons, "host-inferred-from-addresses"));
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_EQ(v.confidence, Confidence::Certain);
  EXPECT_TRUE(v.warnings.empty());
  EXPECT_TRUE(host_from_addresses(g.endpoints[0]));
}

TEST(HostIdentity, TheAddressesTellTheHost)
{
  Graph g;
  g.add(A, {"10.0.0.2", "172.17.0.1"});
  g.add(OTHER_ENCLAVE, {"10.0.0.2", "172.17.0.1"});
  g.resolve();
  EXPECT_TRUE(has(g.verdict().reasons, "same-host-guid"));
  EXPECT_NE(g.endpoints[0].host_id, TOOL_HOST);   // docker0 alone does not make it this host

  // loopback, and nothing but addresses of this host
  Graph here;
  here.add(A, {"127.0.0.1"});
  here.add(OTHER_ENCLAVE, {"10.0.0.1", "172.17.0.1"});
  here.resolve();
  EXPECT_EQ(here.endpoints[0].host_id, TOOL_HOST);
  EXPECT_EQ(here.endpoints[1].host_id, TOOL_HOST);

  // Fast DDS 2.6 rewrites the docker0 address of another host as well, when this host has it
  Graph humble;
  humble.add(A, {"10.0.0.2", "127.0.0.1"});
  humble.add(B, {"10.0.0.3", "127.0.0.1"});
  humble.resolve();
  EXPECT_NE(humble.endpoints[0].host_id, TOOL_HOST);
  EXPECT_NE(humble.endpoints[1].host_id, TOOL_HOST);
  EXPECT_TRUE(has(humble.verdict().reasons, "different-host"));

  // a participant without security tells the host of the other
  Graph mixed;
  mixed.add(PLAIN, {"10.0.0.2"});
  mixed.add(A, {"10.0.0.2"});
  mixed.resolve();
  EXPECT_EQ(mixed.endpoints[1].host_id, OTHER_HOST);

  // the SHM locator of the one tells the host of the other
  Graph shm;
  shm.add(A, {"10.0.0.2"}, OTHER_HOST);
  shm.add(OTHER_ENCLAVE, {"10.0.0.2"});
  shm.resolve();
  EXPECT_EQ(shm.endpoints[1].host_id, OTHER_HOST);

  // the SHM locator goes before the addresses
  Graph both;
  both.add(A, {"10.0.0.1"}, OTHER_HOST);
  both.resolve();
  EXPECT_EQ(both.endpoints[0].host_id, OTHER_HOST);
}

TEST(HostIdentity, SomeAddressesInCommonIsOnlyLikely)
{
  Graph g;
  g.add(A, {"10.0.0.2", "172.17.0.1"});
  g.add(B, {"10.0.0.3", "172.17.0.1"});
  g.resolve();
  const auto v = g.verdict();
  EXPECT_TRUE(has(v.reasons, "different-host"));
  EXPECT_TRUE(has(v.reasons, "host-inferred-from-addresses"));
  EXPECT_EQ(v.transport, Transport::UDPv4);
  EXPECT_EQ(v.confidence, Confidence::Likely);

  // seen from the host of the writer there is no doubt: the reader has an address it has not
  Graph here;
  here.add(A, {"10.0.0.1", "172.17.0.1"}, TOOL_HOST);
  here.add(B, {"10.0.0.3", "172.17.0.1"});
  here.resolve();
  const auto w = here.verdict();
  EXPECT_TRUE(has(w.reasons, "different-host"));
  EXPECT_FALSE(has(w.reasons, "host-inferred-from-addresses"));
  EXPECT_EQ(w.confidence, Confidence::Certain);
}

TEST(HostIdentity, AKnownHostElsewhereIsOnlyLikelyToo)
{
  // the unsecured participant names the host of A, but B may run there too, started after that
  // host got another address (#651)
  Graph g;
  g.add(A, {"10.0.0.2"});
  g.add(B, {"10.0.0.2", "10.9.0.2"});
  g.add(PLAIN, {"10.0.0.2"});
  g.resolve();
  EXPECT_EQ(g.endpoints[0].host_id, OTHER_HOST);
  const auto v = g.verdict();
  EXPECT_TRUE(has(v.reasons, "host-inferred-from-addresses"));
  EXPECT_EQ(v.confidence, Confidence::Likely);

  // no address in common
  Graph apart;
  apart.add(A, {"10.0.0.2"});
  apart.add(B, {"10.9.0.2"});
  apart.add(PLAIN, {"10.0.0.2"});
  apart.resolve();
  EXPECT_EQ(apart.verdict().confidence, Confidence::Certain);
}

TEST(HostIdentity, WithoutAnyAddressEachIsOnItsOwn)
{
  Graph g;
  g.add(A, {});
  g.add(B, {});
  g.resolve();
  EXPECT_NE(g.endpoints[0].host_id, g.endpoints[1].host_id);
  EXPECT_NE(g.endpoints[0].host_id, TOOL_HOST);
}

TEST(HostIdentity, TheToolItselfSecured)
{
  Graph g;
  g.local_host = {0xf7, 0x1c, 0x47, 0x9d};
  g.own = {A, B};
  g.add(A, {"10.0.0.1"}, TOOL_HOST);
  g.add(B, {});
  g.participants.erase(B);   // the observer, which does not discover itself
  g.add(OTHER_ENCLAVE, {"127.0.0.1"});
  EXPECT_EQ(g.resolve(), TOOL_HOST);
  EXPECT_EQ(g.participants.count(B), 0u);
  for (const auto & e : g.endpoints) {
    EXPECT_EQ(e.host_id, TOOL_HOST);
  }

  // no SHM locator of its own: the id it has, and its host is told apart all the same
  Graph udp;
  udp.local_host = g.local_host;
  udp.own = {A};
  udp.add(A, {"10.0.0.1"});
  udp.add(OTHER_ENCLAVE, {"127.0.0.1"});
  udp.add(B, {"10.0.0.2"});
  EXPECT_EQ(udp.resolve(), udp.local_host);
  EXPECT_EQ(udp.endpoints[1].host_id, udp.local_host);
  EXPECT_NE(udp.endpoints[2].host_id, udp.local_host);   // the tool's enclave on another host
}

// #651: over a slow link the observer ended before it authenticated the tool's ROS node, so no
// SHM locator of the tool's own is known, and the nodes beside it were shown on another host.
TEST(HostIdentity, TheToolsHostFromANodeBesideIt)
{
  Graph g;
  g.local_host = {0xf7, 0x1c, 0x47, 0x9d};
  g.own = {A};
  g.add(A, {});
  g.participants.erase(A);
  g.add(OTHER_ENCLAVE, {"10.0.0.1"}, TOOL_HOST);
  EXPECT_EQ(g.resolve(), TOOL_HOST);
  EXPECT_EQ(g.endpoints[0].host_id, TOOL_HOST);
  EXPECT_TRUE(g.endpoints[1].on_tool_host);

  // a node with an address this host does not have is elsewhere, and says nothing about it
  Graph far;
  far.local_host = g.local_host;
  far.own = {A};
  far.add(A, {});
  far.add(OTHER_ENCLAVE, {"10.0.0.2", "172.17.0.1"}, OTHER_HOST);
  EXPECT_EQ(far.resolve(), far.local_host);
  EXPECT_FALSE(far.endpoints[1].on_tool_host);
}

TEST(HostIdentity, UnsecuredParticipantsKeepTheirHostId)
{
  Graph g;
  g.add(PLAIN, {"10.0.0.1"}, TOOL_HOST);   // would be this host by both rules
  g.add("44.53.00.5f.45.50.52.4f.53.49.4d.41", {"127.0.0.1"});
  g.add(A, {"10.0.0.2"}, std::nullopt, "Eclipse Cyclone DDS");
  g.add(OTHER_ENCLAVE, {"10.0.0.3"});
  EXPECT_EQ(g.resolve(), TOOL_HOST);
  EXPECT_EQ(g.endpoints[0].host_id, OTHER_HOST);
  EXPECT_EQ(g.endpoints[1].host_id, (HostId{0x44, 0x53, 0x00, 0x5f}));
  EXPECT_EQ(g.endpoints[2].host_id, (HostId{0xf7, 0x1c, 0x47, 0x9d}));
  EXPECT_TRUE(host_from_addresses(g.endpoints[3]));
  for (size_t i = 0; i < 3; ++i) {
    EXPECT_FALSE(host_from_addresses(g.endpoints[i])) << i;
  }
}

TEST(HostIdentity, AHostIdThatStartsLikeAnInferredOne)
{
  // the prefix of another vendor can start with ff: that is its host id, not an inferred one
  Endpoint e;
  e.guid_bytes[0] = e.host_id[0] = 0xff;
  EXPECT_FALSE(host_from_addresses(e));
  e.host_id[1] = 1;
  EXPECT_TRUE(host_from_addresses(e));
}

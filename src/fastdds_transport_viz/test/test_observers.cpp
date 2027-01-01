// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The Fast DDS-facing helpers and the observers' error paths with real participants
// (domains 96-101, clear of the launch tests' domains 10-95; none above 101, whose RTPS
// ports fall in Linux's ephemeral range, #554).

#include <unistd.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/fastdds_compat.hpp"

#include <fastdds/dds/domain/DomainParticipant.hpp>
#include <fastdds/dds/domain/DomainParticipantFactory.hpp>
#include <fastdds/dds/log/Log.hpp>
#include <fastdds/dds/topic/TypeSupport.hpp>

#if FTV_FASTDDS_3
#include <fastdds/rtps/transport/UDPv4TransportDescriptor.hpp>
#include <fastdds/rtps/transport/shared_mem/SharedMemTransportDescriptor.hpp>
#include <fastdds/utils/IPLocator.hpp>
#include "typesPubSubTypes.hpp"   // vendored statistics types (Fast DDS 3.x)
#else
#include <fastdds/rtps/transport/UDPv4TransportDescriptor.h>
#include <fastdds/rtps/transport/shared_mem/SharedMemTransportDescriptor.h>
#include <fastrtps/utils/IPLocator.h>
#include "typesPubSubTypes.h"     // vendored statistics types (Fast DDS 2.14)
#endif

#include "fastdds_transport_viz/discovery_observer.hpp"
#include "fastdds_transport_viz/fastdds_util.hpp"
#include "fastdds_transport_viz/ros_discovery_info_observer.hpp"
#include "fastdds_transport_viz/stats_observer.hpp"

#include <fastdds/dds/publisher/DataWriter.hpp>
#include <fastdds/dds/publisher/Publisher.hpp>
#include <fastdds/dds/publisher/qos/DataWriterQos.hpp>
#include <rmw_dds_common/msg/participant_entities_info.hpp>

using namespace fastdds_transport_viz;  // NOLINT
namespace fdds = eprosima::fastdds::dds;

#if FTV_LOCAL_READER_MAY_DANGLE
// The participants of a test match each other inside the process, and Fast DDS below 2.14.4
// keeps the pointer to a matched reader after its participant is deleted (#215): the next
// delete_datareader of another participant announces the removal to that deleted reader and
// crashes, about once in 160 runs of ReadsWhatAnRmwWrites on a loaded host (#346). Off here as
// in the tool, by the same disable_intraprocess_delivery() (#390), before the first participant.
// Only below 2.14.4: on 3.x that function also turns the delivery off, and the tests there keep
// the default of Fast DDS.
class NoIntraprocessDelivery : public ::testing::Environment
{
public:
  void SetUp() override
  {
    disable_intraprocess_delivery();
  }
};

const auto * const no_intraprocess_delivery =
  ::testing::AddGlobalTestEnvironment(new NoIntraprocessDelivery);
#endif

TEST(FastDdsUtil, ConvertLocatorKinds)
{
  ftv_rtps::Locator_t l;
  l.kind = LOCATOR_KIND_UDPv4;
  ftv_rtps::IPLocator::setIPv4(l, "10.0.0.1");
  l.port = 7411;
  auto c = convert_locator(l);
  EXPECT_EQ(c.kind, LocatorKind::UDPv4);
  EXPECT_EQ(c.address, "10.0.0.1");
  EXPECT_EQ(c.port, 7411u);

  l.kind = LOCATOR_KIND_UDPv6;
  ftv_rtps::IPLocator::setIPv6(l, "fd00::1");
  EXPECT_EQ(convert_locator(l).kind, LocatorKind::UDPv6);
  EXPECT_EQ(convert_locator(l).address, "fd00::1");

  l.kind = LOCATOR_KIND_TCPv4;
  ftv_rtps::IPLocator::setIPv4(l, "10.0.0.2");
  ftv_rtps::IPLocator::setPhysicalPort(l, 7500);
  EXPECT_EQ(convert_locator(l).kind, LocatorKind::TCPv4);
  EXPECT_EQ(convert_locator(l).port, 7500u);

  l.kind = LOCATOR_KIND_TCPv6;
  ftv_rtps::IPLocator::setIPv6(l, "fd00::2");
  EXPECT_EQ(convert_locator(l).kind, LocatorKind::TCPv6);
  EXPECT_EQ(convert_locator(l).address, "fd00::2");

  l.kind = LOCATOR_KIND_SHM;
  l.port = 7413;
  EXPECT_EQ(convert_locator(l).kind, LocatorKind::SHM);
  EXPECT_EQ(convert_locator(l).port, 7413u);

  l.kind = 99;
  EXPECT_EQ(convert_locator(l).kind, LocatorKind::Invalid);
}

TEST(FastDdsUtil, NonShmUnicastLocators)
{
  ftv_rtps::Locator_t shm;
  shm.kind = LOCATOR_KIND_SHM;
  shm.port = 7411;
  ftv_rtps::Locator_t udp;
  udp.kind = LOCATOR_KIND_UDPv4;
  ftv_rtps::IPLocator::setIPv4(udp, "10.0.0.1");
  udp.port = 7413;
  ftv_rtps::Locator_t multicast = udp;
  ftv_rtps::IPLocator::setIPv4(multicast, "239.255.0.1");
  ftv_rtps::Locator_t tcp;
  tcp.kind = LOCATOR_KIND_TCPv4;
  ftv_rtps::IPLocator::setIPv4(tcp, "10.0.0.2");
  ftv_rtps::IPLocator::setPhysicalPort(tcp, 7500);

  eprosima::fastdds::rtps::LocatorList listening;
  for (const auto & l : {shm, udp, multicast, tcp}) {
    listening.push_back(l);
  }
  const auto kept = non_shm_unicast_locators(listening);
  const std::vector<ftv_rtps::Locator_t> out(kept.begin(), kept.end());
  ASSERT_EQ(out.size(), 2u);
  EXPECT_EQ(out[0], udp);
  EXPECT_EQ(out[1], tcp);

  eprosima::fastdds::rtps::LocatorList only_shm;
  only_shm.push_back(shm);
  EXPECT_TRUE(non_shm_unicast_locators(only_shm).empty());
}

TEST(FastDdsUtil, QosMapping)
{
  fdds::ReliabilityQosPolicy rel;
  rel.kind = fdds::RELIABLE_RELIABILITY_QOS;
  EXPECT_EQ(reliability_to_string(rel), "RELIABLE");
  rel.kind = fdds::BEST_EFFORT_RELIABILITY_QOS;
  EXPECT_EQ(reliability_to_string(rel), "BEST_EFFORT");

  fdds::DurabilityQosPolicy dur;
  for (auto [kind, text] : {
    std::pair{fdds::VOLATILE_DURABILITY_QOS, "VOLATILE"},
    std::pair{fdds::TRANSIENT_LOCAL_DURABILITY_QOS, "TRANSIENT_LOCAL"},
    std::pair{fdds::TRANSIENT_DURABILITY_QOS, "TRANSIENT"},
    std::pair{fdds::PERSISTENT_DURABILITY_QOS, "PERSISTENT"}})
  {
    dur.kind = kind;
    EXPECT_EQ(durability_to_string(dur), text);
  }
  dur.kind = static_cast<fdds::DurabilityQosPolicyKind>(42);
  EXPECT_EQ(durability_to_string(dur), "UNKNOWN");

  fdds::DataSharingQosPolicy ds;
  EndpointQos out;
  ds.off();
  fill_data_sharing(ds, out);
  EXPECT_EQ(out.data_sharing, DataSharingKind::Off);
  ds.on("", {7, 8});
  fill_data_sharing(ds, out);
  EXPECT_EQ(out.data_sharing, DataSharingKind::On);
  EXPECT_EQ(out.data_sharing_domains, (std::vector<uint64_t>{7, 8}));
  ds.automatic();
  fill_data_sharing(ds, out);
  EXPECT_EQ(out.data_sharing, DataSharingKind::Auto);
}

TEST(FastDdsUtil, GuidStrings)
{
  ftv_rtps::GUID_t g;
  for (int i = 0; i < 12; ++i) {
    g.guidPrefix.value[i] = static_cast<uint8_t>(i);
  }
  g.entityId.value[0] = 0;
  g.entityId.value[1] = 0;
  g.entityId.value[2] = 0x14;
  g.entityId.value[3] = 0x03;
  EXPECT_EQ(guid_to_string(g), "00.01.02.03.04.05.06.07.08.09.0a.0b|00.00.14.03");
  EXPECT_EQ(prefix_to_string(g.guidPrefix), "00.01.02.03.04.05.06.07.08.09.0a.0b");
}

TEST(DiscoveryObserver, ParticipantCreationFailureThrows)
{
  // A default participant profile whose lease duration is shorter than its announcement
  // period: RTPSDomain rejects the attributes, create_participant() returns nullptr. The
  // profile is read by the DomainParticipantFactory once per process, so this runs in a
  // child process.
  ::testing::FLAGS_gtest_death_test_style = "fast";   // no participant exists yet: fork is safe
  EXPECT_EXIT(
  {
    char path[] = "/tmp/ftv_broken_XXXXXX.xml";
    int fd = ::mkstemps(path, 4);
    const char * xml =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" ?>\n"
    "<dds xmlns=\"http://www.eprosima.com/XMLSchemas/fastRTPS_Profiles\"><profiles>\n"
    "<participant profile_name=\"broken\" is_default_profile=\"true\"><rtps><builtin>\n"
    "<discovery_config><leaseDuration><sec>1</sec></leaseDuration>\n"
    "<leaseAnnouncement><sec>5</sec></leaseAnnouncement></discovery_config>\n"
    "</builtin></rtps></participant>\n"
    "</profiles></dds>\n";
    (void)!::write(fd, xml, std::strlen(xml));
    ::close(fd);
    ::setenv("FASTRTPS_DEFAULT_PROFILES_FILE", path, 1);
    auto * factory = fdds::DomainParticipantFactory::get_instance();
    factory->load_XML_profiles_file(path);
    fdds::DomainParticipantQos broken;
    factory->get_participant_qos_from_profile("broken", broken);
    factory->set_default_participant_qos(broken);     // what the observer uses
    const auto lease =
    factory->get_default_participant_qos().wire_protocol().builtin.discovery_config
    .leaseDuration;
    std::fprintf(stderr, "child: default lease %d s\n", static_cast<int>(lease.seconds));
    try {
      DiscoveryObserver obs(98);
    } catch (const std::runtime_error & e) {
      std::fprintf(stderr, "caught: %s\n", e.what());
      ::unlink(path);
      std::exit(7);
    }
    ::unlink(path);
    std::exit(0);
  }, ::testing::ExitedWithCode(7), "failed to create Fast DDS DomainParticipant");
}

TEST(DiscoveryObserver, ValidDomainStartsEmpty)
{
  DiscoveryObserver obs(96);
  ASSERT_NE(obs.participant(), nullptr);
  EXPECT_EQ(obs.event_count(), 0u);
  EXPECT_TRUE(obs.snapshot().empty());
  // The default port parameters (#387): 7400 + 250 x domain.
  EXPECT_EQ(obs.spdp_multicast_port(), 7400u + 250u * 96u);
  const auto id = obs.local_host_id();
  EXPECT_EQ(id[0], obs.participant()->guid().guidPrefix.value[0]);
  EXPECT_EQ(id[3], obs.participant()->guid().guidPrefix.value[3]);
  EXPECT_LE(obs.last_event(), std::chrono::steady_clock::now());
}

#if FTV_HAS_DISCOVERY_OPTIONS
namespace
{

/// Discovery options as rcl hands them to the rmw: a range and the peers of ROS_STATIC_PEERS.
/// The peers live in the object, so it is not copied.
struct DiscoveryOptions
{
  DiscoveryOptions(rmw_automatic_discovery_range_t range, const std::vector<std::string> & names)
  : peers(names.size())
  {
    for (size_t i = 0; i < names.size(); ++i) {
      std::snprintf(peers[i].peer_address, sizeof(peers[i].peer_address), "%s", names[i].c_str());
    }
    options.automatic_discovery_range = range;
    options.static_peers = peers.empty() ? nullptr : peers.data();
    options.static_peers_count = peers.size();
  }
  DiscoveryOptions(const DiscoveryOptions &) = delete;
  DiscoveryOptions & operator=(const DiscoveryOptions &) = delete;

  std::vector<rmw_peer_address_t> peers;
  rmw_discovery_options_t options{};
};

/// A QoS with something in every field apply_discovery_options() may touch, as a profile
/// could set it: one multicast metatraffic locator and one initial peer.
fdds::DomainParticipantQos profile_qos()
{
  fdds::DomainParticipantQos qos;
  ftv_rtps::Locator_t multicast;
  ftv_rtps::IPLocator::setIPv4(multicast, 239, 255, 0, 1);
  multicast.port = 7400;
  qos.wire_protocol().builtin.metatrafficMulticastLocatorList.push_back(multicast);
  ftv_rtps::Locator_t peer;
  ftv_rtps::IPLocator::setIPv4(peer, "198.51.100.9");
  peer.port = 7412;
  qos.wire_protocol().builtin.initialPeersList.push_back(peer);
  return qos;
}

/// "address:port" of every initial peer, in order.
std::vector<std::string> initial_peers(const fdds::DomainParticipantQos & qos)
{
  std::vector<std::string> out;
  for (const auto & l : qos.wire_protocol().builtin.initialPeersList) {
    EXPECT_EQ(l.kind, LOCATOR_KIND_UDPv4);
    out.push_back(ftv_rtps::IPLocator::toIPv4string(l) + ":" + std::to_string(l.port));
  }
  return out;
}

}  // namespace

TEST(DiscoveryOptions, RangesThatLeaveTheProfileAlone)
{
  using Peers = std::vector<std::string>;
  const fdds::DomainParticipantQos profile = profile_qos();
  // SYSTEM_DEFAULT is "nothing to do" in rmw_fastrtps, and its peers are not read; OFF is
  // left alone on purpose (room for one participant would hide every other from the tool);
  // NOT_SET and an unknown number are not what rcl hands over
  const std::vector<std::pair<int, Peers>> cases = {
    {RMW_AUTOMATIC_DISCOVERY_RANGE_SYSTEM_DEFAULT, {"192.0.2.7"}},
    {RMW_AUTOMATIC_DISCOVERY_RANGE_OFF, {"192.0.2.7"}},
    {RMW_AUTOMATIC_DISCOVERY_RANGE_NOT_SET, {"192.0.2.7"}},
    {99, {"192.0.2.7"}},
  };
  for (const auto & c : cases) {
    SCOPED_TRACE("range " + std::to_string(c.first));
    const DiscoveryOptions o(static_cast<rmw_automatic_discovery_range_t>(c.first), c.second);
    fdds::DomainParticipantQos qos = profile;
    apply_discovery_options(qos, o.options);
    EXPECT_TRUE(qos == profile);
    EXPECT_NE(qos.allocation().participants.maximum, 1u);
  }
  // SUBNET without static peers, the default environment: nothing on a QoS without initial
  // peers
  const DiscoveryOptions subnet(RMW_AUTOMATIC_DISCOVERY_RANGE_SUBNET, {});
  fdds::DomainParticipantQos plain;
  apply_discovery_options(plain, subnet.options);
  EXPECT_TRUE(plain == fdds::DomainParticipantQos());
}

TEST(DiscoveryOptions, LocalhostIsUnicastOnLoopbackWithItsOwnTransports)
{
  namespace transport = eprosima::fastdds::rtps;
  for (const bool with_peers : {false, true}) {
    SCOPED_TRACE(with_peers ? "with peers" : "without peers");
    const DiscoveryOptions o(
      RMW_AUTOMATIC_DISCOVERY_RANGE_LOCALHOST,
      with_peers ? std::vector<std::string>{"192.0.2.7", "192.0.2.8"} :
      std::vector<std::string>{});
    fdds::DomainParticipantQos qos = profile_qos();
    apply_discovery_options(qos, o.options);
    const auto & builtin = qos.wire_protocol().builtin;
    EXPECT_TRUE(builtin.metatrafficMulticastLocatorList.empty());
    // one default locator: it keeps Fast DDS from adding the default multicast one
    ASSERT_EQ(builtin.metatrafficUnicastLocatorList.size(), 1u);
    EXPECT_TRUE(*builtin.metatrafficUnicastLocatorList.begin() == ftv_rtps::Locator_t());
    EXPECT_FALSE(qos.transport().use_builtin_transports);
    const auto & user = qos.transport().user_transports;
    ASSERT_EQ(user.size(), 2u);
    EXPECT_NE(std::dynamic_pointer_cast<transport::SharedMemTransportDescriptor>(user[0]), nullptr);
    const auto udp = std::dynamic_pointer_cast<transport::UDPv4TransportDescriptor>(user[1]);
    ASSERT_NE(udp, nullptr);
    EXPECT_EQ(udp->maxInitialPeersRange, 32u);
    // after the profile's peer: the static peers, port 0 (every participant id is tried),
    // then loopback
    std::vector<std::string> expected{"198.51.100.9:7412", "127.0.0.1:0"};
    if (with_peers) {
      expected = {"198.51.100.9:7412", "192.0.2.7:0", "192.0.2.8:0", "127.0.0.1:0"};
    }
    EXPECT_EQ(initial_peers(qos), expected);
    EXPECT_NE(qos.allocation().participants.maximum, 1u);
  }
}

TEST(DiscoveryOptions, SubnetAddsThePeersAndTheMulticastAddress)
{
  const DiscoveryOptions o(RMW_AUTOMATIC_DISCOVERY_RANGE_SUBNET, {"192.0.2.7", "localhost"});
  fdds::DomainParticipantQos qos = profile_qos();
  apply_discovery_options(qos, o.options);
  // a name is resolved to its first IPv4 address; 239.255.0.1 last, since Fast DDS stops
  // announcing to it by itself once there are initial peers
  const std::vector<std::string> peers{
    "198.51.100.9:7412", "192.0.2.7:0", "127.0.0.1:0", "239.255.0.1:0"};
  EXPECT_EQ(initial_peers(qos), peers);
  // nothing else: the multicast locator and the builtin transports stay
  fdds::DomainParticipantQos expected = profile_qos();
  expected.wire_protocol().builtin.initialPeersList =
    qos.wire_protocol().builtin.initialPeersList;
  EXPECT_TRUE(qos == expected);

  // peers alone, on a QoS without any: the same two additions
  const DiscoveryOptions one(RMW_AUTOMATIC_DISCOVERY_RANGE_SUBNET, {"192.0.2.7"});
  fdds::DomainParticipantQos plain;
  apply_discovery_options(plain, one.options);
  EXPECT_EQ(initial_peers(plain), (std::vector<std::string>{"192.0.2.7:0", "239.255.0.1:0"}));

  // no static peer, but the profile names one: rmw_fastrtps looks at the whole list, so
  // the multicast address is added here too
  const DiscoveryOptions none(RMW_AUTOMATIC_DISCOVERY_RANGE_SUBNET, {});
  fdds::DomainParticipantQos profile = profile_qos();
  apply_discovery_options(profile, none.options);
  EXPECT_EQ(
    initial_peers(profile), (std::vector<std::string>{"198.51.100.9:7412", "239.255.0.1:0"}));
}

TEST(DiscoveryOptions, APeerThatDoesNotResolveThrowsAndChangesNothing)
{
  // not a host name (a space): the resolver refuses it without asking a name server
  for (const auto range :
    {RMW_AUTOMATIC_DISCOVERY_RANGE_LOCALHOST, RMW_AUTOMATIC_DISCOVERY_RANGE_SUBNET})
  {
    const DiscoveryOptions o(range, {"192.0.2.7", "no host"});
    const fdds::DomainParticipantQos profile = profile_qos();
    fdds::DomainParticipantQos qos = profile;
    try {
      apply_discovery_options(qos, o.options);
      ADD_FAILURE() << "no exception";
    } catch (const std::runtime_error & e) {
      EXPECT_STREQ(e.what(), "unable to resolve peer no host");
    }
    EXPECT_TRUE(qos == profile);
  }
}

TEST(DiscoveryObserver, TakesTheDiscoveryOptions)
{
  const DiscoveryOptions o(RMW_AUTOMATIC_DISCOVERY_RANGE_SUBNET, {"192.0.2.7"});
  DiscoveryObserver obs(96, o.options);
  ASSERT_NE(obs.participant(), nullptr);
  const auto peers = initial_peers(obs.participant()->get_qos());
  EXPECT_NE(std::find(peers.begin(), peers.end(), "192.0.2.7:0"), peers.end());
  EXPECT_NE(std::find(peers.begin(), peers.end(), "239.255.0.1:0"), peers.end());
  EXPECT_TRUE(initial_peers(DiscoveryObserver(97).participant()->get_qos()).empty());
}
#endif

TEST(DiscoveryObserver, TakesTheSecurityPropertiesOfTheNode)   // #649
{
  using Qos = eprosima::fastdds::dds::DomainParticipantQos;
  const auto names = [](const Qos & qos) {
      std::vector<std::string> out;
      for (const auto & p : qos.properties().properties()) {
        // Fast DDS 2.14 and newer start with fastdds.physical_data.* of their own
        if (p.name().find("physical_data") == std::string::npos) {
          out.push_back(p.name() + "=" + p.value());
        }
      }
      return out;
    };
  Qos node;
  Qos observer;
  observer.properties().properties().emplace_back("dds.sec.auth.plugin", "of the profile");
  observer.properties().properties().emplace_back("fastdds.other", "kept");
  const auto before = names(observer);
  node.properties().properties().emplace_back("fastdds.node", "its own");
  EXPECT_FALSE(copy_security_properties(node, observer));
  EXPECT_EQ(names(observer), before);

  node.properties().properties().emplace_back("dds.sec.auth.plugin", "builtin.PKI-DH");
  node.properties().properties().emplace_back("dds.sec.crypto.plugin", "builtin.AES-GCM-GMAC");
  EXPECT_TRUE(copy_security_properties(node, observer));
  EXPECT_EQ(
    names(observer), (std::vector<std::string>{
    "fastdds.other=kept", "dds.sec.auth.plugin=builtin.PKI-DH",
    "dds.sec.crypto.plugin=builtin.AES-GCM-GMAC"}));
}

TEST(StatsObserver, ReusesAnExistingTopicAndRejectsANonTopicDescription)
{
  DiscoveryObserver obs(97);
  auto * participant = obs.participant();
  ASSERT_NE(participant, nullptr);

  // A topic of the right type already exists (what Fast DDS does with FASTDDS_STATISTICS
  // set in the tool's environment): the observer must reuse it.
  fdds::TypeSupport traffic_type(
    new eprosima::fastdds::statistics::Entity2LocatorTrafficPubSubType());
  traffic_type.register_type(participant);
  auto * existing = participant->create_topic(
    "_fastdds_statistics_rtps_sent", traffic_type.get_type_name(), fdds::TOPIC_QOS_DEFAULT);
  ASSERT_NE(existing, nullptr);
  {
    StatsObserver stats(participant);
    EXPECT_EQ(stats.snapshot().samples, 0u);
    stats.poll();
    // The observer drains on a thread of its own (#141), so a run that never calls poll()
    // still empties the readers. Nothing publishes statistics here, so what can be checked
    // is that the thread keeps going: it is still counting nothing several intervals later,
    // and it survives the observer being destroyed while it runs.
    std::this_thread::sleep_for(std::chrono::milliseconds(3 * kStatsDrainIntervalMs));
    EXPECT_EQ(stats.drain_errors(), 0u);
    EXPECT_EQ(stats.snapshot().samples, 0u);
  }
  // still usable after the observer released its readers
  EXPECT_NE(participant->lookup_topicdescription("_fastdds_statistics_rtps_sent"), nullptr);

  // A description with a statistics topic name that is not a Topic: creation fails.
  auto * base = participant->create_topic(
    "some_base", traffic_type.get_type_name(), fdds::TOPIC_QOS_DEFAULT);
  ASSERT_NE(base, nullptr);
  auto * filtered = participant->create_contentfilteredtopic(
    "_fastdds_statistics_history2history_latency", base, "", {});
  ASSERT_NE(filtered, nullptr);
  EXPECT_THROW(StatsObserver{participant}, std::runtime_error);
}

TEST(StatsObserver, ReadersAnnounceNoShmLocator)
{
  // a same-host writer in another IPC namespace would pick SHM and lose its statistics (#106)
  DiscoveryObserver obs(98);
  StatsObserver stats(obs.participant());
  std::vector<fdds::DataReader *> readers;
  ASSERT_NE(stats.subscriber(), nullptr);
  ASSERT_TRUE(retcode_ok(stats.subscriber()->get_datareaders(readers)));
  EXPECT_EQ(readers.size(), 10u);   // the probe reader is gone, and PUBLICATION_THROUGHPUT (#137)
  for (auto * r : readers) {
    eprosima::fastdds::rtps::LocatorList locators;
    ASSERT_TRUE(retcode_ok(r->get_listening_locators(locators)));
    EXPECT_FALSE(locators.empty());
    const std::string name = r->get_topicdescription()->get_name();
    for (const auto & l : locators) {
      EXPECT_NE(l.kind, LOCATOR_KIND_SHM) << name;
    }
    // The QoS each topic gets is a decision, not a default, so it is pinned here (#141).
    const auto qos = r->get_qos();
    EXPECT_EQ(qos.history().kind, fdds::KEEP_LAST_HISTORY_QOS) << name;
    if (name == "_fastdds_statistics_history2history_latency") {
      // the loudest topic, and the only one that never reads the sample from before the run
      EXPECT_EQ(qos.reliability().kind, fdds::BEST_EFFORT_RELIABILITY_QOS) << name;
      EXPECT_EQ(qos.durability().kind, fdds::VOLATILE_DURABILITY_QOS) << name;
      // ... and the one whose samples are counted per pair: depth 100 keeps 1000/s (#143)
      EXPECT_EQ(qos.history().depth, kStatsLatencyHistoryDepth) << name;
      EXPECT_EQ(qos.history().depth, 100) << name;
    } else if (name == "_fastdds_statistics_physical_data") {
      // published once per participant: one slot is the whole topic
      EXPECT_EQ(qos.reliability().kind, fdds::RELIABLE_RELIABILITY_QOS) << name;
      EXPECT_EQ(qos.durability().kind, fdds::TRANSIENT_LOCAL_DURABILITY_QOS) << name;
      EXPECT_EQ(qos.history().depth, 1) << name;
    } else {
      // the cumulative counters: last - first, so `first` has to survive
      EXPECT_EQ(qos.reliability().kind, fdds::RELIABLE_RELIABILITY_QOS) << name;
      EXPECT_EQ(qos.durability().kind, fdds::TRANSIENT_LOCAL_DURABILITY_QOS) << name;
      EXPECT_EQ(qos.history().depth, 1) << name;
    }
    // unlimited instances and no total cap: a rejection is the loss this is to prevent
    EXPECT_EQ(qos.resource_limits().max_instances, 0) << name;
    EXPECT_EQ(qos.resource_limits().max_samples, 0) << name;
    EXPECT_EQ(qos.resource_limits().max_samples_per_instance, qos.history().depth) << name;
  }
}

TEST(RosDiscoveryInfoObserver, ReaderAnnouncesNoShmLocator)
{
  // a same-host node in another IPC namespace would write its samples into its own /dev/shm
  DiscoveryObserver obs(99);
  RosDiscoveryInfoObserver names(obs.participant());
  ASSERT_NE(names.reader(), nullptr);
#if FTV_SAME_HOST_LOCATORS_FILTERED
  // Fast DDS 2.6 would give the raw participant only a same-host node's SHM locator
  EXPECT_NE(names.participant(), obs.participant());
  EXPECT_EQ(names.participant()->get_domain_id(), 99u);
#else
  EXPECT_EQ(names.participant(), obs.participant());
#endif
  eprosima::fastdds::rtps::LocatorList locators;
  ASSERT_TRUE(retcode_ok(names.reader()->get_listening_locators(locators)));
  EXPECT_FALSE(locators.empty());
  for (const auto & l : locators) {
    EXPECT_NE(l.kind, LOCATOR_KIND_SHM);
  }
  const auto qos = names.reader()->get_qos();
  EXPECT_EQ(qos.reliability().kind, fdds::RELIABLE_RELIABILITY_QOS);
  EXPECT_EQ(qos.durability().kind, fdds::TRANSIENT_LOCAL_DURABILITY_QOS);
  EXPECT_EQ(qos.history().kind, fdds::KEEP_ALL_HISTORY_QOS);
}

TEST(DiscoveryObserver, TheShmLocatorCarriesTheHostIdOfThePrefix)   // #648
{
  // What resolve_hosts() relies on for a participant under DDS Security, whose prefix is a hash:
  // checked where the prefix still has the host id.
  DiscoveryObserver obs(97);
  auto * factory = fdds::DomainParticipantFactory::get_instance();
  auto * node = factory->create_participant(97, fdds::PARTICIPANT_QOS_DEFAULT);
  ASSERT_NE(node, nullptr);
  auto type = RosDiscoveryInfoObserver::make_type_support();
  type.register_type(node);
  auto * topic = node->create_topic(
    "ftv_test_shm_host_id", RosDiscoveryInfoObserver::kTypeName, fdds::TOPIC_QOS_DEFAULT);
  ASSERT_NE(topic, nullptr);
  auto * writer = node->create_publisher(fdds::PUBLISHER_QOS_DEFAULT)->create_datawriter(
    topic, fdds::DATAWRITER_QOS_DEFAULT);
  ASSERT_NE(writer, nullptr);

  const std::string guid = guid_to_string(writer->guid());
  std::vector<Endpoint> found;
  for (int i = 0; i < 300 && found.empty(); ++i) {   // up to 30 s, as ReadsWhatAnRmwWrites
    usleep(100 * 1000);
    for (const auto & e : obs.snapshot()) {
      if (e.guid == guid) {found.push_back(e);}
    }
  }
  ASSERT_EQ(found.size(), 1u);
  EXPECT_EQ(found[0].host_id, obs.local_host_id());
  ASSERT_TRUE(found[0].shm_host_id);
  EXPECT_EQ(*found[0].shm_host_id, found[0].host_id);

  ASSERT_TRUE(retcode_ok(node->delete_contained_entities()));
  ASSERT_TRUE(retcode_ok(factory->delete_participant(node)));
}

TEST(FastDdsUtil, SamplePublisherPrefix)
{
  fdds::SampleInfo info;
  ftv_rtps::GUID_t writer;
  const unsigned char prefix[12] = {1, 0x0f, 0xba, 0, 0x1a, 0, 0x33, 0x0e, 1, 0, 0, 0};
  std::memcpy(writer.guidPrefix.value, prefix, sizeof(prefix));
  writer.entityId.value[3] = 0xc2;
  info.sample_identity.writer_guid(writer);
  EXPECT_EQ(sample_publisher_prefix(info), "01.0f.ba.00.1a.00.33.0e.01.00.00.00");
}

TEST(StatsObserver, SourcesArePublishersNotParticipantsNamedInASample)
{
#if !FTV_HAS_STATISTICS
  GTEST_SKIP() << "Fast DDS built without the statistics module";
#else
  DiscoveryObserver obs(101);
  StatsObserver stats(obs.participant());

  // a writer on a participant without statistics, its reader on one with HISTORY_LATENCY:
  // the reader's reports name the writer, which must not count as a statistics source
  auto * factory = fdds::DomainParticipantFactory::get_instance();
  auto * plain = factory->create_participant(101, fdds::PARTICIPANT_QOS_DEFAULT);
  fdds::DomainParticipantQos stats_qos = fdds::PARTICIPANT_QOS_DEFAULT;
  stats_qos.properties().properties().emplace_back(
    "fastdds.statistics", "HISTORY_LATENCY_TOPIC;RTPS_LOST_TOPIC");
  auto * reporting = factory->create_participant(101, stats_qos);
  ASSERT_NE(plain, nullptr);
  ASSERT_NE(reporting, nullptr);

  const std::string topic_name = "ftv_test_statistics_sources";
  fdds::DataWriterQos wqos = fdds::DATAWRITER_QOS_DEFAULT;
  wqos.reliability().kind = fdds::RELIABLE_RELIABILITY_QOS;
  fdds::DataReaderQos rqos = fdds::DATAREADER_QOS_DEFAULT;
  rqos.reliability().kind = fdds::RELIABLE_RELIABILITY_QOS;
  auto type_w = RosDiscoveryInfoObserver::make_type_support();
  type_w.register_type(plain);
  auto * topic_w = plain->create_topic(
    topic_name, RosDiscoveryInfoObserver::kTypeName, fdds::TOPIC_QOS_DEFAULT);
  auto type_r = RosDiscoveryInfoObserver::make_type_support();
  type_r.register_type(reporting);
  auto * topic_r = reporting->create_topic(
    topic_name, RosDiscoveryInfoObserver::kTypeName, fdds::TOPIC_QOS_DEFAULT);
  ASSERT_NE(topic_w, nullptr);
  ASSERT_NE(topic_r, nullptr);
  auto * writer =
    plain->create_publisher(fdds::PUBLISHER_QOS_DEFAULT)->create_datawriter(topic_w, wqos);
  auto * reader =
    reporting->create_subscriber(fdds::SUBSCRIBER_QOS_DEFAULT)->create_datareader(topic_r, rqos);
  ASSERT_NE(writer, nullptr);
  ASSERT_NE(reader, nullptr);

  const auto pair = std::make_pair(
    guid_to_string(writer->guid()), guid_to_string(reader->guid()));
  rmw_dds_common::msg::ParticipantEntitiesInfo msg;
  msg.gid.data.fill(0);
  StatsData data;
  // Up to 30 s: within a second locally, but three times over 10 s on CI runners running 8
  // tests at a time (#347), as ReadsWhatAnRmwWrites was (#333). The match status is read only
  // afterwards, to tell discovery from the statistics reports.
  for (int i = 0; i < 300 && !data.delivered.count(pair); ++i) {
    static_cast<void>(writer->write(&msg, fdds::HANDLE_NIL));
    usleep(100 * 1000);
    data = stats.snapshot();
  }
  fdds::PublicationMatchedStatus matched;
  ASSERT_TRUE(retcode_ok(writer->get_publication_matched_status(matched)));
  ASSERT_TRUE(data.delivered.count(pair)) << "no HISTORY_LATENCY sample for the pair; readers " <<
    "matched: " << matched.current_count << ", pairs with a sample: " << data.delivered.size() <<
    ", participants with statistics: " << data.participants_with_stats.size();
  const auto & sources = data.participants_with_stats;
  EXPECT_TRUE(sources.count(prefix_to_string(reporting->guid().guidPrefix)));
  EXPECT_FALSE(sources.count(prefix_to_string(plain->guid().guidPrefix)));
  EXPECT_FALSE(sources.count(prefix_to_string(obs.participant()->guid().guidPrefix)));

  // #143: the delivery window counts the same samples with their timestamp span, and the
  // reporting participant's statistics writer skipped none of them
  for (int i = 0; i < 100 && data.delivered[pair] < 5; ++i) {
    static_cast<void>(writer->write(&msg, fdds::HANDLE_NIL));
    usleep(100 * 1000);
    data = stats.snapshot();
  }
  ASSERT_GE(data.delivered[pair], 5u);
  ASSERT_TRUE(data.delivery_window.count(pair));
  EXPECT_EQ(data.delivery_window[pair].samples, data.delivered[pair]);
  EXPECT_GT(data.delivery_window[pair].last_s, data.delivery_window[pair].first_s);
  EXPECT_FALSE(data.latency_gaps.count(prefix_to_string(reporting->guid().guidPrefix)));
  EXPECT_DOUBLE_EQ(data.rate_window_s, 0.0);

  ASSERT_TRUE(retcode_ok(plain->delete_contained_entities()));
  ASSERT_TRUE(retcode_ok(reporting->delete_contained_entities()));
  ASSERT_TRUE(retcode_ok(factory->delete_participant(plain)));
  ASSERT_TRUE(retcode_ok(factory->delete_participant(reporting)));
#endif
}

TEST(RosDiscoveryInfoObserver, ReadsWhatAnRmwWrites)
{
  DiscoveryObserver obs(100);
  RosDiscoveryInfoObserver names(obs.participant());

  // a stand-in for another process's rmw: same topic, type and QoS as rmw_dds_common's writer
  auto * factory = fdds::DomainParticipantFactory::get_instance();
  auto * node = factory->create_participant(100, fdds::PARTICIPANT_QOS_DEFAULT);
  ASSERT_NE(node, nullptr);
  auto type = RosDiscoveryInfoObserver::make_type_support();
  type.register_type(node);
  auto * topic = node->create_topic(
    RosDiscoveryInfoObserver::kTopicName, RosDiscoveryInfoObserver::kTypeName,
    fdds::TOPIC_QOS_DEFAULT);
  ASSERT_NE(topic, nullptr);
  auto * publisher = node->create_publisher(fdds::PUBLISHER_QOS_DEFAULT);
  fdds::DataWriterQos wqos = fdds::DATAWRITER_QOS_DEFAULT;
  wqos.reliability().kind = fdds::RELIABLE_RELIABILITY_QOS;
  wqos.durability().kind = fdds::TRANSIENT_LOCAL_DURABILITY_QOS;
  wqos.history().kind = fdds::KEEP_LAST_HISTORY_QOS;
  wqos.history().depth = 1;
  auto * writer = publisher->create_datawriter(topic, wqos);
  ASSERT_NE(writer, nullptr);

  rmw_dds_common::msg::ParticipantEntitiesInfo msg;
  msg.gid.data.fill(0);
  msg.gid.data[0] = 0x42;
  rmw_dds_common::msg::NodeEntitiesInfo talker;
  talker.node_namespace = "/robot";
  talker.node_name = "talker";
  auto gid = msg.gid;
  gid.data[15] = 0x03;
  talker.writer_gid_seq.push_back(gid);
  msg.node_entities_info_seq.push_back(talker);
  ASSERT_TRUE(retcode_ok(writer->write(&msg, fdds::HANDLE_NIL)));   // 2.x: write(data) is bool

  EndpointGid wanted{};
  wanted[0] = 0x42;
  wanted[15] = 0x03;
  std::string name;
  // Up to 30 s for discovery and delivery: about 1.5 s at most locally even with every core
  // busy, but once over 10 s on a CI runner running 8 tests at a time (#333). The writer's match
  // status is read only afterwards, to tell which of the two did not happen.
  for (int i = 0; i < 300 && name.empty(); ++i) {
    usleep(100 * 1000);
    names.poll();
    name = names.node_for_guid(wanted);
  }
  fdds::PublicationMatchedStatus matched;
  EXPECT_TRUE(retcode_ok(writer->get_publication_matched_status(matched)));
  EXPECT_EQ(name, "/robot/talker") << "readers matched: " << matched.current_count <<
    ", samples taken: " << names.samples_taken();
  EXPECT_EQ(names.table().size(), 1u);

  ASSERT_TRUE(retcode_ok(node->delete_contained_entities()));
  ASSERT_TRUE(retcode_ok(factory->delete_participant(node)));
}

TEST(FastDdsUtil, LivelinessOwnershipAndDurations)
{
  fdds::LivelinessQosPolicy liv;
  liv.kind = fdds::AUTOMATIC_LIVELINESS_QOS;
  EXPECT_EQ(liveliness_to_string(liv), "AUTOMATIC");
  liv.kind = fdds::MANUAL_BY_PARTICIPANT_LIVELINESS_QOS;
  EXPECT_EQ(liveliness_to_string(liv), "MANUAL_BY_PARTICIPANT");
  liv.kind = fdds::MANUAL_BY_TOPIC_LIVELINESS_QOS;
  EXPECT_EQ(liveliness_to_string(liv), "MANUAL_BY_TOPIC");
  liv.kind = static_cast<fdds::LivelinessQosPolicyKind>(9);
  EXPECT_EQ(liveliness_to_string(liv), "UNKNOWN");

  fdds::OwnershipQosPolicy own;
  own.kind = fdds::SHARED_OWNERSHIP_QOS;
  EXPECT_EQ(ownership_to_string(own), "SHARED");
  own.kind = fdds::EXCLUSIVE_OWNERSHIP_QOS;
  EXPECT_EQ(ownership_to_string(own), "EXCLUSIVE");

  EXPECT_TRUE(std::isinf(duration_seconds(liv.lease_duration)));   // default: infinite
  liv.lease_duration.seconds = 2;
  liv.lease_duration.nanosec = 500000000u;
  EXPECT_DOUBLE_EQ(duration_seconds(liv.lease_duration), 2.5);
}

TEST(FastDdsUtil, AProfileWithInitialPeersOrAServerFindsByUnicast)   // #252
{
  auto * factory = fdds::DomainParticipantFactory::get_instance();
  const std::string file = std::string(FTV_SOURCE_DIR) + "/test/fixtures/profile_discovery.xml";
  ASSERT_TRUE(retcode_ok(factory->load_XML_profiles_file(file)));
  fdds::DomainParticipantQos qos;
  EXPECT_FALSE(profile_finds_by_unicast(qos));
  ASSERT_TRUE(retcode_ok(factory->get_participant_qos_from_profile("ftv_initial_peers", qos)));
  EXPECT_TRUE(profile_finds_by_unicast(qos));
  for (const char * name : {"ftv_client", "ftv_server", "ftv_super_client"}) {
    ASSERT_TRUE(retcode_ok(factory->get_participant_qos_from_profile(name, qos))) << name;
    EXPECT_TRUE(profile_finds_by_unicast(qos)) << name;
  }
  ASSERT_TRUE(retcode_ok(factory->get_participant_qos_from_profile("ftv_simple", qos)));
  EXPECT_FALSE(profile_finds_by_unicast(qos));
}

TEST(FastDdsUtil, ProfileLimitsFromAnXmlProfile)   // #252
{
  auto * factory = fdds::DomainParticipantFactory::get_instance();
  const std::string file = std::string(FTV_SOURCE_DIR) + "/test/fixtures/profile_limits.xml";
  ASSERT_TRUE(retcode_ok(factory->load_XML_profiles_file(file)));
  fdds::DomainParticipantQos qos;
  ASSERT_TRUE(retcode_ok(factory->get_participant_qos_from_profile("ftv_user_transports", qos)));
  auto limits = profile_limits(qos);
  // the largest of the two UDP transports; a value left out is Fast DDS's default
  EXPECT_EQ(limits.receive_buffer_bytes, 8388608u);
  EXPECT_EQ(limits.send_buffer_bytes, 1048576u);
  EXPECT_EQ(limits.max_message_bytes, 65500u);
  EXPECT_EQ(limits.shm_segment_bytes, 33554432u);

  ASSERT_TRUE(retcode_ok(factory->get_participant_qos_from_profile("ftv_builtin_sockets", qos)));
  limits = profile_limits(qos);
  // the built-in UDPv4 takes the sockets of the QoS; the built-in SHM is there too
  EXPECT_EQ(limits.receive_buffer_bytes, 4194304u);
  EXPECT_EQ(limits.send_buffer_bytes, 2097152u);
  EXPECT_EQ(limits.max_message_bytes, 65500u);
  EXPECT_TRUE(limits.shm_segment_bytes);

  // the property fastdds.max_message_size bounds what the participant sends below its
  // transports' size; a larger one, or one that is no number, changes nothing
  const std::vector<std::pair<std::string, uint64_t>> properties{
    {"1472", 1472}, {"70000", 65500}, {"many", 65500}};
  for (const auto & [value, bytes] : properties) {
    fdds::DomainParticipantQos with = qos;
    with.properties().properties().emplace_back("fastdds.max_message_size", value);
    EXPECT_EQ(profile_limits(with).max_message_bytes, bytes) << value;
    EXPECT_EQ(profile_limits(with).receive_buffer_bytes, 4194304u);
  }

  // no UDP transport: nothing is asked of the kernel's socket buffers
  qos = fdds::DomainParticipantQos{};
  qos.transport().use_builtin_transports = false;
  EXPECT_EQ(profile_limits(qos), ProfileLimits{});

  // the default participant profile: none, unless the environment names one
  const auto unset = [](const char * name) {
      const char * value = std::getenv(name);
      return value == nullptr || *value == '\0';
    };
  if (unset("FASTDDS_DEFAULT_PROFILES_FILE") && unset("FASTRTPS_DEFAULT_PROFILES_FILE")) {
    EXPECT_FALSE(default_profile_limits());
  }
  ASSERT_TRUE(retcode_ok(factory->get_participant_qos_from_profile("ftv_builtin_sockets", qos)));
  ASSERT_TRUE(retcode_ok(factory->set_default_participant_qos(qos)));
  const auto from_default = default_profile_limits();
  ASSERT_TRUE(retcode_ok(factory->set_default_participant_qos(fdds::PARTICIPANT_QOS_DEFAULT)));
  ASSERT_TRUE(from_default);
  EXPECT_EQ(from_default->receive_buffer_bytes, 4194304u);
  // a receive buffer alone is a profile too
  ASSERT_TRUE(retcode_ok(factory->get_participant_qos_from_profile("ftv_listen_only", qos)));
  ASSERT_TRUE(retcode_ok(factory->set_default_participant_qos(qos)));
  const auto listen_only = default_profile_limits();
  ASSERT_TRUE(retcode_ok(factory->set_default_participant_qos(fdds::PARTICIPANT_QOS_DEFAULT)));
  ASSERT_TRUE(listen_only);
  EXPECT_EQ(listen_only->receive_buffer_bytes, 4194304u);
  EXPECT_EQ(listen_only->send_buffer_bytes, 0u);
}

TEST(FastDdsUtil, TheWhitelistOfAnXmlProfile)   // #252
{
  auto * factory = fdds::DomainParticipantFactory::get_instance();
  const std::string dir = std::string(FTV_SOURCE_DIR) + "/test/fixtures/";
  ASSERT_TRUE(retcode_ok(factory->load_XML_profiles_file(dir + "profile_whitelist.xml")));
  fdds::DomainParticipantQos qos;
  ASSERT_TRUE(retcode_ok(factory->get_participant_qos_from_profile("ftv_whitelist", qos)));
  // each entry once per family, in the order of the transports
  EXPECT_EQ(
    profile_whitelist(qos),
    (std::vector<ProfileWhitelistEntry>{{"127.0.0.1", false}, {"10.9.9.9", false},
      {"lo", false}, {"ftv_no_such_if", false}, {"::1", true}, {"10.9.9.9", true}}));
  EXPECT_EQ(profile_limits(qos).whitelist_entries, 6u);
  EXPECT_FALSE(profile_limits(qos).whitelist_unknown);   // that needs the host's interfaces

  ASSERT_TRUE(retcode_ok(factory->get_participant_qos_from_profile("ftv_no_whitelist", qos)));
  EXPECT_TRUE(profile_whitelist(qos).empty());
  EXPECT_EQ(profile_limits(qos).whitelist_entries, 0u);
  // the built-in transports have no whitelist; no UDP transport, no count
  qos = fdds::DomainParticipantQos{};
  EXPECT_EQ(profile_limits(qos).whitelist_entries, 0u);
  qos.transport().use_builtin_transports = false;
  EXPECT_FALSE(profile_limits(qos).whitelist_entries);

#if FTV_HAS_INTERFACE_ALLOWLIST
  // the allowlist of Fast DDS 2.14 and later: a transport with one ignores its whitelist
  ASSERT_TRUE(retcode_ok(factory->load_XML_profiles_file(dir + "profile_allowlist.xml")));
  ASSERT_TRUE(retcode_ok(factory->get_participant_qos_from_profile("ftv_allowlist", qos)));
  EXPECT_EQ(
    profile_whitelist(qos),
    (std::vector<ProfileWhitelistEntry>{{"lo", false}, {"10.9.9.9", false},
      {"127.0.0.1", false}}));
  EXPECT_EQ(profile_limits(qos).whitelist_entries, 3u);
#endif
}

namespace
{

/// The messages Fast DDS logs, kept for a test.
class KeepLog : public fdds::LogConsumer
{
public:
  struct Kept
  {
    std::mutex mutex;
    std::vector<std::string> messages;
  };
  explicit KeepLog(std::shared_ptr<Kept> kept)
  : kept_(std::move(kept)) {}
  void Consume(const fdds::Log::Entry & entry) override
  {
    std::lock_guard<std::mutex> lock(kept_->mutex);
    kept_->messages.push_back(entry.message);
  }

private:
  std::shared_ptr<Kept> kept_;
};

/// Whether Fast DDS finds no interface for any entry of `whitelist`, the one whitelist of a
/// UDPv4 transport of a participant it creates: it logs that it has filtered them all out.
bool all_filtered_out(const std::shared_ptr<KeepLog::Kept> & kept, const std::string & whitelist)
{
  {
    std::lock_guard<std::mutex> lock(kept->mutex);
    kept->messages.clear();
  }
  auto * factory = fdds::DomainParticipantFactory::get_instance();
  fdds::DomainParticipantQos qos;
  qos.transport().use_builtin_transports = false;
  auto udp = std::make_shared<eprosima::fastdds::rtps::UDPv4TransportDescriptor>();
  udp->interfaceWhiteList.push_back(whitelist);
  qos.transport().user_transports.push_back(udp);
  auto * participant = factory->create_participant(101, qos);
  if (participant != nullptr) {factory->delete_participant(participant);}
  fdds::Log::Flush();
  std::lock_guard<std::mutex> lock(kept->mutex);
  return std::any_of(
    kept->messages.begin(), kept->messages.end(), [](const std::string & m) {
      return m.find("All whitelist interfaces were filtered out") != std::string::npos;
    });
}

}  // namespace

// A suite of its own, defined last, so that it runs last: the participants it creates leave
// Fast DDS threads, after which the death test above could not fork safely.
TEST(FastDdsWhitelist, ANameIsTakenFromFastDds213)   // #252
{
  // FTV_WHITELIST_NAMES says whether the Fast DDS this is built with matches a whitelist entry
  // with the name of an interface (2.13 and later); here Fast DDS itself answers. The loopback
  // is up in every network namespace, also a container with --network none.
  auto kept = std::make_shared<KeepLog::Kept>();
  fdds::Log::RegisterConsumer(std::unique_ptr<fdds::LogConsumer>(new KeepLog(kept)));
  EXPECT_FALSE(all_filtered_out(kept, "127.0.0.1"));   // an address: every version
  EXPECT_EQ(all_filtered_out(kept, "lo"), FTV_WHITELIST_NAMES == 0);
  EXPECT_TRUE(all_filtered_out(kept, "ftv_no_such_if"));
  // 2.13 took names, 2.14 brought the allowlist: the two macros agree on the Fast DDS of every
  // ROS 2 distribution this supports (2.6, 2.14, 3.x), not on 2.13
  EXPECT_EQ(FTV_WHITELIST_NAMES, FTV_HAS_INTERFACE_ALLOWLIST);
}

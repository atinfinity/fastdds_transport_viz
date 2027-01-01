// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/discovery_observer.hpp"

#include <stdlib.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include <fastdds/dds/core/policy/QosPolicies.hpp>
#include <fastdds/dds/domain/DomainParticipantFactory.hpp>
#include <fastdds/dds/domain/qos/DomainParticipantQos.hpp>
#include <fastdds/dds/subscriber/DataReader.hpp>

#include "fastdds_transport_viz/fastdds_compat.hpp"
#include "fastdds_transport_viz/fastdds_util.hpp"
#include "fastdds_transport_viz/rmw_check.hpp"
#include "fastdds_transport_viz/ros_names.hpp"
#include "fastdds_transport_viz/type_bounds.hpp"

#if FTV_FASTDDS_3
#include <fastdds/LibrarySettings.hpp>
#include <fastdds/rtps/transport/UDPTransportDescriptor.hpp>
#include <fastdds/rtps/transport/UDPv4TransportDescriptor.hpp>
#include <fastdds/rtps/transport/UDPv6TransportDescriptor.hpp>
#include <fastdds/rtps/transport/shared_mem/SharedMemTransportDescriptor.hpp>
#include <fastdds/utils/IPLocator.hpp>
#else
#include <fastdds/rtps/transport/UDPTransportDescriptor.h>
#include <fastdds/rtps/transport/UDPv4TransportDescriptor.h>
#include <fastdds/rtps/transport/UDPv6TransportDescriptor.h>
#include <fastdds/rtps/transport/shared_mem/SharedMemTransportDescriptor.h>
#include <fastrtps/utils/IPLocator.h>
#endif
#if FTV_LOCAL_READER_MAY_DANGLE
#include <fastrtps/xmlparser/XMLProfileManager.h>
#endif

namespace fastdds_transport_viz
{

namespace dds = eprosima::fastdds::dds;
namespace rtps = ftv_rtps;

std::string guid_to_string(const rtps::GUID_t & guid)
{
  char buf[64];
  int n = 0;
  for (int i = 0; i < 12; ++i) {
    n += std::snprintf(
      buf + n, sizeof(buf) - n, "%02x%s", guid.guidPrefix.value[i], i < 11 ? "." : "|");
  }
  for (int i = 0; i < 4; ++i) {
    n += std::snprintf(
      buf + n, sizeof(buf) - n, "%02x%s", guid.entityId.value[i], i < 3 ? "." : "");
  }
  return buf;
}

std::string prefix_to_string(const rtps::GuidPrefix_t & prefix)
{
  char buf[48];
  int n = 0;
  for (int i = 0; i < 12; ++i) {
    n += std::snprintf(buf + n, sizeof(buf) - n, "%02x%s", prefix.value[i], i < 11 ? "." : "");
  }
  return buf;
}

std::string sample_publisher_prefix(const dds::SampleInfo & info)
{
  return prefix_to_string(info.sample_identity.writer_guid().guidPrefix);
}

Locator convert_locator(const rtps::Locator_t & l)
{
  Locator out;
  out.port = l.port;
  switch (l.kind) {
    case LOCATOR_KIND_UDPv4:
      out.kind = LocatorKind::UDPv4;
      out.address = rtps::IPLocator::toIPv4string(l);
      break;
    case LOCATOR_KIND_UDPv6:
      out.kind = LocatorKind::UDPv6;
      out.address = rtps::IPLocator::toIPv6string(l);
      break;
    case LOCATOR_KIND_TCPv4:
      out.kind = LocatorKind::TCPv4;
      out.address = rtps::IPLocator::toIPv4string(l);
      out.port = rtps::IPLocator::getPhysicalPort(l);
      break;
    case LOCATOR_KIND_TCPv6:
      out.kind = LocatorKind::TCPv6;
      out.address = rtps::IPLocator::toIPv6string(l);
      out.port = rtps::IPLocator::getPhysicalPort(l);
      break;
    case LOCATOR_KIND_SHM:
      out.kind = LocatorKind::SHM;
      break;
    default:
      out.kind = LocatorKind::Invalid;
      break;
  }
  return out;
}

eprosima::fastdds::rtps::LocatorList non_shm_unicast_locators(
  const eprosima::fastdds::rtps::LocatorList & listening)
{
  eprosima::fastdds::rtps::LocatorList out;
  for (const auto & l : listening) {
    if (l.kind != LOCATOR_KIND_SHM && !rtps::IPLocator::isMulticast(l)) {
      out.push_back(l);
    }
  }
  return out;
}

eprosima::fastdds::rtps::LocatorList probe_non_shm_unicast_locators(
  dds::Subscriber * subscriber, dds::Topic * topic, const dds::DataReaderQos & qos)
{
  eprosima::fastdds::rtps::LocatorList out;
  if (auto * probe = subscriber->create_datareader(topic, qos); probe != nullptr) {
    eprosima::fastdds::rtps::LocatorList listening;
    if (retcode_ok(probe->get_listening_locators(listening))) {
      out = non_shm_unicast_locators(listening);
    }
    subscriber->delete_datareader(probe);
  }
  return out;
}

namespace
{

/// The larger of `field` and `value`; `value` when `field` is unset.
void keep_largest(std::optional<uint64_t> & field, uint64_t value)
{
  field = field ? std::max(*field, value) : value;
}

}  // namespace

std::vector<ProfileWhitelistEntry> profile_whitelist(const dds::DomainParticipantQos & qos)
{
  namespace transport = eprosima::fastdds::rtps;
  std::vector<ProfileWhitelistEntry> out;
  const auto add = [&out](const ProfileWhitelistEntry & entry) {
      if (std::find(out.begin(), out.end(), entry) == out.end()) {out.push_back(entry);}
    };
  for (const auto & d : qos.transport().user_transports) {
    const auto udp = std::dynamic_pointer_cast<transport::UDPTransportDescriptor>(d);
    if (!udp) {continue;}
    // the family whose addresses UDPv6Transport / UDPv4Transport look the entries up among
    const bool ipv6 = std::dynamic_pointer_cast<transport::UDPv6TransportDescriptor>(d) != nullptr;
#if FTV_HAS_INTERFACE_ALLOWLIST
    // UDPv4Transport.cpp of 2.14 and 3.x: a non-empty allowlist is used, the whitelist ignored
    if (!udp->interface_allowlist.empty()) {
      for (const auto & entry : udp->interface_allowlist) {
        add({entry.name, ipv6});
      }
      continue;
    }
#endif
    for (const auto & entry : udp->interfaceWhiteList) {
      add({entry, ipv6});
    }
  }
  return out;
}

std::vector<ProfileWhitelistEntry> default_profile_whitelist()
{
  auto * factory = dds::DomainParticipantFactory::get_instance();
  factory->load_profiles();
  return profile_whitelist(factory->get_default_participant_qos());
}

namespace
{

/// The property fastdds.max_message_size of `qos`, as Fast DDS parses it (std::stoul); unset
/// when it is absent or no number.
std::optional<uint64_t> profile_max_message_size(const dds::DomainParticipantQos & qos)
{
  for (const auto & p : qos.properties().properties()) {
    if (p.name() != "fastdds.max_message_size") {continue;}
    try {
      return std::stoul(p.value());
    } catch (const std::exception &) {
      return std::nullopt;
    }
  }
  return std::nullopt;
}

}  // namespace

ProfileLimits profile_limits(const dds::DomainParticipantQos & qos)
{
  namespace transport = eprosima::fastdds::rtps;
  const auto & t = qos.transport();
  ProfileLimits out;
  for (const auto & d : t.user_transports) {
    const auto udp = std::dynamic_pointer_cast<transport::UDPTransportDescriptor>(d);
    const auto shm = std::dynamic_pointer_cast<transport::SharedMemTransportDescriptor>(d);
    if (udp) {
      keep_largest(out.receive_buffer_bytes, udp->receiveBufferSize);
      keep_largest(out.send_buffer_bytes, udp->sendBufferSize);
      keep_largest(out.max_message_bytes, udp->maxMessageSize);
    } else if (shm) {
      keep_largest(out.shm_segment_bytes, shm->segment_size());
    }
  }
  if (out.receive_buffer_bytes) {out.whitelist_entries = profile_whitelist(qos).size();}
  if (t.use_builtin_transports) {
    // UDPv4 and SHM, the socket buffers from the QoS (RTPSParticipantImpl), else defaults
    const transport::UDPv4TransportDescriptor udp;
    const transport::SharedMemTransportDescriptor shm;
    keep_largest(out.receive_buffer_bytes, t.listen_socket_buffer_size);
    keep_largest(out.send_buffer_bytes, t.send_socket_buffer_size);
    keep_largest(out.max_message_bytes, udp.maxMessageSize);
    keep_largest(out.shm_segment_bytes, shm.segment_size());
    // the built-in UDPv4 has no whitelist
    if (!out.whitelist_entries) {out.whitelist_entries = 0;}
  }
  // what the participant sends is the smaller of its transports' size and the property
  // (RTPSParticipantImpl::setup_output_traffic); the receive side keeps the transports' size
  const auto property = profile_max_message_size(qos);
  if (property && out.max_message_bytes && *property < *out.max_message_bytes) {
    out.max_message_bytes = property;
  }
  return out;
}

std::optional<ProfileLimits> default_profile_limits()
{
  auto * factory = dds::DomainParticipantFactory::get_instance();
  factory->load_profiles();   // once per process; the default QoS is only set by it
  const auto & t = factory->get_default_participant_qos().transport();
  if (t.use_builtin_transports && t.user_transports.empty() &&
    t.listen_socket_buffer_size == 0 && t.send_socket_buffer_size == 0 &&
    !profile_max_message_size(factory->get_default_participant_qos()))
  {
    return std::nullopt;
  }
  return profile_limits(factory->get_default_participant_qos());
}

bool profile_finds_by_unicast(const dds::DomainParticipantQos & qos)
{
  const auto & builtin = qos.wire_protocol().builtin;
  using Protocol = std::remove_cv_t<decltype(builtin.discovery_config.discoveryProtocol)>;
  return !builtin.initialPeersList.empty() ||
         builtin.discovery_config.discoveryProtocol != Protocol::SIMPLE;
}

bool default_profile_finds_by_unicast()
{
  auto * factory = dds::DomainParticipantFactory::get_instance();
  factory->load_profiles();
  return profile_finds_by_unicast(factory->get_default_participant_qos());
}

#if FTV_FASTDDS_3
namespace
{

// The version of the rmw_fastrtps_cpp of this environment's ament index (AMENT_PREFIX_PATH),
// from its package.xml; std::nullopt when it is not installed or the file has no version.
// Read at run time, not at build time: apt can upgrade the rmw without rebuilding the tool.
std::optional<PackageVersion> installed_rmw_fastrtps_version()
{
  const std::string share = ament_share_directory("rmw_fastrtps_cpp");
  if (share.empty()) {
    return std::nullopt;
  }
  std::ifstream in(share + "/package.xml");
  if (!in) {
    return std::nullopt;
  }
  std::ostringstream text;
  text << in.rdbuf();
  return parse_package_version(text.str());
}

}  // namespace
#endif

void disable_intraprocess_delivery()
{
#if FTV_FASTDDS_3
  auto factory = dds::DomainParticipantFactory::get_instance();
  // rmw_fastrtps on Fast DDS 3.x before 9.6.3 loads FASTRTPS_DEFAULT_PROFILES_FILE and then
  // calls load_profiles(), which takes the default participant profile and runs once only; the
  // one here comes first, so that file is loaded here, in the same order. From 9.6.3 the rmw
  // ignores the variable (ros2/rmw_fastrtps#986), and so does the tool (#329).
  // The variable is then dropped either way: Fast DDS skips a file it already parsed only if
  // that file had profiles, so a file with just a <library_settings> would be parsed again by
  // the rmw and turn the delivery back on.
  const char * legacy = std::getenv("FASTRTPS_DEFAULT_PROFILES_FILE");
  if (legacy != nullptr && *legacy != '\0') {
    const auto rmw = installed_rmw_fastrtps_version();
    if (rmw_has_legacy_profiles_fallback(rmw)) {
      std::cerr << "warning: FASTRTPS_DEFAULT_PROFILES_FILE is used for participant "
        "configuration, but it is deprecated; use FASTDDS_DEFAULT_PROFILES_FILE instead\n";
      factory->load_XML_profiles_file(legacy);
    } else {
      std::cerr << "warning: FASTRTPS_DEFAULT_PROFILES_FILE is set, but rmw_fastrtps_cpp " <<
        to_string(*rmw) << " ignores it (ros2/rmw_fastrtps#986); transport_viz ignores it "
        "too. Use FASTDDS_DEFAULT_PROFILES_FILE.\n";
    }
    ::unsetenv("FASTRTPS_DEFAULT_PROFILES_FILE");
  }
  factory->load_profiles();
  eprosima::fastdds::LibrarySettings settings;
  factory->get_library_settings(settings);
  settings.intraprocess_delivery = eprosima::fastdds::INTRAPROCESS_OFF;
  if (!retcode_ok(factory->set_library_settings(settings))) {
    std::cerr << "warning: could not turn off the intra-process delivery of Fast DDS; "
      "transport_viz may hang at exit (#327)\n";
  }
#elif FTV_LOCAL_READER_MAY_DANGLE
  dds::DomainParticipantFactory::get_instance()->load_profiles();
  using eprosima::fastrtps::xmlparser::XMLProfileManager;
  auto settings = XMLProfileManager::library_settings();
  settings.intraprocess_delivery = eprosima::fastrtps::INTRAPROCESS_OFF;
  XMLProfileManager::library_settings(settings);
#endif
}

namespace
{

void fill_locators(const rtps::RemoteLocatorList & list, Endpoint & e)
{
  for (const auto & l : list.unicast) {
    e.unicast.push_back(convert_locator(l));
    if (l.kind == LOCATOR_KIND_SHM) {
      // SHMLocator::create_locator(): 'U' or 'M', then the 16-bit host id, low byte first.
      // It is what the GUID prefix carries after the vendor id, and DDS Security does not
      // change it there (#648)
      e.shm_host_id = HostId{0x01, 0x0f, l.address[1], l.address[2]};
    }
  }
  for (const auto & l : list.multicast) {
    e.multicast.push_back(convert_locator(l));
  }
}

}  // namespace

std::string reliability_to_string(const dds::ReliabilityQosPolicy & q)
{
  return q.kind == dds::RELIABLE_RELIABILITY_QOS ? "RELIABLE" : "BEST_EFFORT";
}

std::string durability_to_string(const dds::DurabilityQosPolicy & q)
{
  switch (q.kind) {
    case dds::VOLATILE_DURABILITY_QOS: return "VOLATILE";
    case dds::TRANSIENT_LOCAL_DURABILITY_QOS: return "TRANSIENT_LOCAL";
    case dds::TRANSIENT_DURABILITY_QOS: return "TRANSIENT";
    case dds::PERSISTENT_DURABILITY_QOS: return "PERSISTENT";
    default: return "UNKNOWN";
  }
}

std::string liveliness_to_string(const dds::LivelinessQosPolicy & q)
{
  switch (q.kind) {
    case dds::AUTOMATIC_LIVELINESS_QOS: return "AUTOMATIC";
    case dds::MANUAL_BY_PARTICIPANT_LIVELINESS_QOS: return "MANUAL_BY_PARTICIPANT";
    case dds::MANUAL_BY_TOPIC_LIVELINESS_QOS: return "MANUAL_BY_TOPIC";
    default: return "UNKNOWN";
  }
}

std::string ownership_to_string(const dds::OwnershipQosPolicy & q)
{
  return q.kind == dds::EXCLUSIVE_OWNERSHIP_QOS ? "EXCLUSIVE" : "SHARED";
}

void fill_data_sharing(const dds::DataSharingQosPolicy & q, EndpointQos & out)
{
  switch (q.kind()) {
    case dds::OFF: out.data_sharing = DataSharingKind::Off; break;
    case dds::ON: out.data_sharing = DataSharingKind::On; break;
    case dds::AUTO: out.data_sharing = DataSharingKind::Auto; break;
    default: out.data_sharing = DataSharingKind::Unknown; break;
  }
  out.data_sharing_domains = q.domain_ids();
}

namespace
{

ParticipantPrefix to_participant_prefix(const rtps::GuidPrefix_t & prefix)
{
  ParticipantPrefix out{};
  for (size_t i = 0; i < out.size(); ++i) {
    out[i] = prefix.value[i];
  }
  return out;
}

/// The participant's own announcement: PARTICIPANT_TYPE property, name, vendor and the
/// locators of its discovery traffic (#86). 2.x ParticipantProxyData, 3.x
/// ParticipantBuiltinTopicData; the members differ in name only.
template<typename ProxyData>
ParticipantData make_participant_data(const ProxyData & data)
{
  ParticipantData d;
  const auto & prefix = disc_participant_prefix(data);
  for (int i = 0; i < 4; ++i) {
    d.host_id[i] = prefix.value[i];
  }
  for (const auto & prop : disc_participant_properties(data)) {
    if (prop.first() == "PARTICIPANT_TYPE") {
      d.discovery_protocol = prop.second();
    }
  }
  d.name = disc_participant_name(data);
  const auto & vendor = disc_participant_vendor(data);
  if (vendor[0] == 0x01 && vendor[1] == 0x0F) {
    d.vendor = "eProsima";
  } else {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%02x.%02x", vendor[0], vendor[1]);
    d.vendor = buf;
  }
  for (const auto & l : disc_participant_metatraffic(data).unicast) {
    d.metatraffic_locators.push_back(convert_locator(l));
  }
  for (const auto & l : disc_participant_metatraffic(data).multicast) {
    d.metatraffic_multicast_locators.push_back(convert_locator(l));
  }
  return d;
}

template<typename ProxyData>
Endpoint make_endpoint(const ProxyData & data, bool is_writer)
{
  Endpoint e;
  e.is_writer = is_writer;
  const auto & guid = disc_guid(data);
  e.guid = guid_to_string(guid);
  for (int i = 0; i < 12; ++i) {
    e.guid_bytes[i] = guid.guidPrefix.value[i];
  }
  for (int i = 0; i < 4; ++i) {
    e.guid_bytes[12 + i] = guid.entityId.value[i];
    e.host_id[i] = guid.guidPrefix.value[i];
  }
  e.participant_guid_prefix = prefix_to_string(guid.guidPrefix);
  e.dds_topic = disc_topic(data);
  e.dds_type = disc_type(data);
  auto ros = demangle_topic(e.dds_topic);
  if (ros.kind != RosEntityKind::NotRos) {
    e.ros_topic = ros.name;
  }
  e.ros_type = demangle_type(e.dds_type);
  const auto & user_data = disc_user_data(data);
  e.type_hash = parse_type_hash(std::string(user_data.begin(), user_data.end()));
  e.type_information_hash = disc_type_information_hash(data);
  e.type_information_minimal_hash = disc_type_information_minimal_hash(data);
  fill_locators(disc_locators(data), e);
  e.qos.reliability = reliability_to_string(disc_reliability(data));
  e.qos.durability = durability_to_string(disc_durability(data));
  fill_data_sharing(disc_data_sharing(data), e.qos);
  e.qos.deadline_s = duration_seconds(disc_deadline(data).period);
  e.qos.liveliness = liveliness_to_string(disc_liveliness(data));
  e.qos.liveliness_lease_s = duration_seconds(disc_liveliness(data).lease_duration);
  e.qos.ownership = ownership_to_string(disc_ownership(data));
  e.qos.partitions = disc_partition(data).names();
  e.same_host_locators_filtered = FTV_SAME_HOST_LOCATORS_FILTERED;
  return e;
}

}  // namespace

#if FTV_HAS_DISCOVERY_OPTIONS
void apply_discovery_options(
  dds::DomainParticipantQos & qos, const rmw_discovery_options_t & options)
{
  namespace transport = eprosima::fastdds::rtps;
  const auto range = options.automatic_discovery_range;
  const bool localhost = range == RMW_AUTOMATIC_DISCOVERY_RANGE_LOCALHOST;
  const bool subnet = range == RMW_AUTOMATIC_DISCOVERY_RANGE_SUBNET;
  if (!localhost && !subnet) {
    return;   // SYSTEM_DEFAULT reads no peers; OFF and an unset range: see the header
  }
  // resolved before `qos` is touched, so that a peer that does not resolve leaves it as it was
  std::vector<rtps::Locator_t> peers;
  for (size_t i = 0; i < options.static_peers_count; ++i) {
    const char * address = options.static_peers[i].peer_address;
    const auto resolved = rtps::IPLocator::resolveNameDNS(address);
    if (resolved.first.empty()) {
      throw std::runtime_error(std::string("unable to resolve peer ") + address);
    }
    rtps::Locator_t peer;
    rtps::IPLocator::setIPv4(peer, *resolved.first.begin());
    peers.push_back(peer);
  }
  auto & builtin = qos.wire_protocol().builtin;
  if (localhost) {
    builtin.metatrafficMulticastLocatorList.clear();
    builtin.metatrafficUnicastLocatorList.push_back(rtps::Locator_t());
    qos.transport().use_builtin_transports = false;
    qos.transport().user_transports.push_back(
      std::make_shared<transport::SharedMemTransportDescriptor>());
    auto udp = std::make_shared<transport::UDPv4TransportDescriptor>();
    udp->maxInitialPeersRange = 32;
    qos.transport().user_transports.push_back(udp);
  }
  for (const auto & peer : peers) {
    builtin.initialPeersList.push_back(peer);
  }
  if (localhost) {
    rtps::Locator_t loopback;
    rtps::IPLocator::setIPv4(loopback, "127.0.0.1");
    builtin.initialPeersList.push_back(loopback);
  } else if (builtin.initialPeersList.size() > 0) {
    // with initial peers Fast DDS no longer announces to the multicast address by itself;
    // the peers of the profile count, as in rmw_fastrtps
    rtps::Locator_t multicast;
    rtps::IPLocator::setIPv4(multicast, 239, 255, 0, 1);
    builtin.initialPeersList.push_back(multicast);
  }
}

namespace
{

dds::DomainParticipantQos with_discovery_options(
  dds::DomainParticipantQos qos, const rmw_discovery_options_t & options)
{
  apply_discovery_options(qos, options);
  return qos;
}

}  // namespace

DiscoveryObserver::DiscoveryObserver(int domain_id, const rmw_discovery_options_t & options)
: DiscoveryObserver(domain_id, with_discovery_options(
      dds::DomainParticipantFactory::get_instance()->get_default_participant_qos(), options))
{
}
#endif

bool copy_security_properties(
  const dds::DomainParticipantQos & from, dds::DomainParticipantQos & to)
{
  const auto is_security = [](const rtps::Property & p) {
      return p.name().rfind("dds.sec.", 0) == 0;
    };
  const auto & source = from.properties().properties();
  if (std::none_of(source.begin(), source.end(), is_security)) {
    return false;
  }
  auto & target = to.properties().properties();
  target.erase(std::remove_if(target.begin(), target.end(), is_security), target.end());
  std::copy_if(source.begin(), source.end(), std::back_inserter(target), is_security);
  return true;
}

// The factory default honours the default participant profile of the profiles file
// (FASTRTPS_DEFAULT_PROFILES_FILE on Fast DDS 2.x; FASTDDS_DEFAULT_PROFILES_FILE on 3.x, and
// the FASTRTPS_ one, which disable_intraprocess_delivery() loads first as rmw_fastrtps does
// before 9.6.3, ros2/rmw_fastrtps#986, #329; PARTICIPANT_QOS_DEFAULT is the built-in constant).
// rmw_fastrtps starts a node's participant from the same QoS and then applies the discovery
// options of the context to it (ROS_AUTOMATIC_DISCOVERY_RANGE, ROS_STATIC_PEERS; Iron and
// later). Only the constructor that takes those options does the same: with the profile
// alone the observer has no static peer, and under unicast discovery it finds a participant
// of another host only if that one's peers happen to reach the observer's port (#397).
DiscoveryObserver::DiscoveryObserver(int domain_id)
: DiscoveryObserver(
    domain_id, dds::DomainParticipantFactory::get_instance()->get_default_participant_qos())
{
}

DiscoveryObserver::DiscoveryObserver(int domain_id, dds::DomainParticipantQos qos)
: last_event_(std::chrono::steady_clock::now())
{
  auto * factory = dds::DomainParticipantFactory::get_instance();
  qos.name("fastdds_transport_viz");
  // Under DDS Security (#649): rmw turned ROS_SECURITY_* into properties of the participant of
  // the node, which exists by now. Without them the nodes do not authenticate this one, and it
  // sees their participants but no endpoint.
  for (const auto * other :
    factory->lookup_participants(static_cast<dds::DomainId_t>(domain_id)))
  {
    secured_ = copy_security_properties(other->get_qos(), qos);
    if (secured_) {break;}
  }
  participant_ = factory->create_participant(
    static_cast<dds::DomainId_t>(domain_id), qos, this, dds::StatusMask::none());
  if (participant_ == nullptr) {
    throw std::runtime_error("failed to create Fast DDS DomainParticipant");
  }
  const auto & prefix = participant_->guid().guidPrefix;
  for (int i = 0; i < 4; ++i) {
    local_host_id_[i] = prefix.value[i];
  }
}

uint32_t DiscoveryObserver::spdp_multicast_port() const
{
  return participant_->get_qos().wire_protocol().port.getMulticastPort(
    static_cast<uint32_t>(participant_->get_domain_id()));
}

DiscoveryObserver::~DiscoveryObserver()
{
  if (participant_ != nullptr) {
    // detach this (the listener) first, so no callback can reach a half-destroyed observer
    warn_if_failed("set_listener(nullptr)", participant_->set_listener(nullptr));
    warn_if_failed(
      "delete_participant",
      dds::DomainParticipantFactory::get_instance()->delete_participant(participant_));
  }
}

std::vector<Endpoint> DiscoveryObserver::snapshot() const
{
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<Endpoint> out;
  out.reserve(endpoints_.size());
  for (const auto & kv : endpoints_) {
    out.push_back(kv.second);
  }
  return out;
}

std::chrono::steady_clock::time_point DiscoveryObserver::last_event() const
{
  std::lock_guard<std::mutex> lock(mutex_);
  return last_event_;
}

size_t DiscoveryObserver::event_count() const
{
  std::lock_guard<std::mutex> lock(mutex_);
  return event_count_;
}

std::set<ParticipantPrefix> DiscoveryObserver::live_participants() const
{
  std::lock_guard<std::mutex> lock(mutex_);
  std::set<ParticipantPrefix> out;
  for (const auto & kv : participants_) {
    out.insert(kv.first);
  }
  return out;
}

std::map<std::string, ParticipantData> DiscoveryObserver::participant_data() const
{
  std::lock_guard<std::mutex> lock(mutex_);
  std::map<std::string, ParticipantData> out;
  for (const auto & kv : participants_) {
    rtps::GuidPrefix_t prefix;
    for (size_t i = 0; i < kv.first.size(); ++i) {
      prefix.value[i] = kv.first[i];
    }
    out[prefix_to_string(prefix)] = kv.second;
  }
  return out;
}

HostId DiscoveryObserver::local_host_id() const
{
  return local_host_id_;
}

void DiscoveryObserver::touch()
{
  last_event_ = std::chrono::steady_clock::now();
  ++event_count_;
}

void DiscoveryObserver::upsert(Endpoint && e)
{
  std::lock_guard<std::mutex> lock(mutex_);
  endpoints_[e.guid] = std::move(e);
  touch();
}

void DiscoveryObserver::erase(const std::string & guid)
{
  std::lock_guard<std::mutex> lock(mutex_);
  endpoints_.erase(guid);
  touch();
}

#if FTV_FASTDDS_3
void DiscoveryObserver::on_participant_discovery(
  dds::DomainParticipant *, rtps::ParticipantDiscoveryStatus reason,
  const rtps::ParticipantBuiltinTopicData & info, bool & should_be_ignored)
{
  should_be_ignored = false;
  std::lock_guard<std::mutex> lock(mutex_);
  const auto prefix = to_participant_prefix(info.guid.guidPrefix);
  switch (reason) {
    case rtps::ParticipantDiscoveryStatus::DISCOVERED_PARTICIPANT:
    case rtps::ParticipantDiscoveryStatus::CHANGED_QOS_PARTICIPANT:
      participants_[prefix] = make_participant_data(info);
      break;
    case rtps::ParticipantDiscoveryStatus::REMOVED_PARTICIPANT:
    case rtps::ParticipantDiscoveryStatus::DROPPED_PARTICIPANT:
    case rtps::ParticipantDiscoveryStatus::IGNORED_PARTICIPANT:
      participants_.erase(prefix);
      break;
    default:
      break;
  }
  touch();
}

void DiscoveryObserver::on_data_reader_discovery(
  dds::DomainParticipant *, rtps::ReaderDiscoveryStatus reason,
  const rtps::SubscriptionBuiltinTopicData & info, bool & should_be_ignored)
{
  should_be_ignored = false;
  switch (reason) {
    case rtps::ReaderDiscoveryStatus::DISCOVERED_READER:
    case rtps::ReaderDiscoveryStatus::CHANGED_QOS_READER:
      upsert(make_endpoint(info, false));
      break;
    case rtps::ReaderDiscoveryStatus::REMOVED_READER:
      erase(guid_to_string(info.guid));
      break;
    default:
      break;
  }
}

void DiscoveryObserver::on_data_writer_discovery(
  dds::DomainParticipant *, rtps::WriterDiscoveryStatus reason,
  const rtps::PublicationBuiltinTopicData & info, bool & should_be_ignored)
{
  should_be_ignored = false;
  switch (reason) {
    case rtps::WriterDiscoveryStatus::DISCOVERED_WRITER:
    case rtps::WriterDiscoveryStatus::CHANGED_QOS_WRITER:
      upsert(make_endpoint(info, true));
      break;
    case rtps::WriterDiscoveryStatus::REMOVED_WRITER:
      erase(guid_to_string(info.guid));
      break;
    default:
      break;
  }
}
#else
void DiscoveryObserver::on_participant_discovery(
  dds::DomainParticipant *, rtps::ParticipantDiscoveryInfo && info)
{
  std::lock_guard<std::mutex> lock(mutex_);
  const auto prefix = to_participant_prefix(info.info.m_guid.guidPrefix);
  switch (info.status) {
    case rtps::ParticipantDiscoveryInfo::DISCOVERED_PARTICIPANT:
    case rtps::ParticipantDiscoveryInfo::CHANGED_QOS_PARTICIPANT:
      participants_[prefix] = make_participant_data(info.info);
      break;
    case rtps::ParticipantDiscoveryInfo::REMOVED_PARTICIPANT:
    case rtps::ParticipantDiscoveryInfo::DROPPED_PARTICIPANT:
      participants_.erase(prefix);
      break;
    default:
      break;
  }
  touch();
}

void DiscoveryObserver::on_subscriber_discovery(
  dds::DomainParticipant *, rtps::ReaderDiscoveryInfo && info)
{
  switch (info.status) {
    case rtps::ReaderDiscoveryInfo::DISCOVERED_READER:
    case rtps::ReaderDiscoveryInfo::CHANGED_QOS_READER:
      upsert(make_endpoint(info.info, false));
      break;
    case rtps::ReaderDiscoveryInfo::REMOVED_READER:
      erase(guid_to_string(info.info.guid()));
      break;
    default:
      break;
  }
}

void DiscoveryObserver::on_publisher_discovery(
  dds::DomainParticipant *, rtps::WriterDiscoveryInfo && info)
{
  switch (info.status) {
    case rtps::WriterDiscoveryInfo::DISCOVERED_WRITER:
    case rtps::WriterDiscoveryInfo::CHANGED_QOS_WRITER:
      upsert(make_endpoint(info.info, true));
      break;
    case rtps::WriterDiscoveryInfo::REMOVED_WRITER:
      erase(guid_to_string(info.info.guid()));
      break;
    default:
      break;
  }
}

#endif

}  // namespace fastdds_transport_viz

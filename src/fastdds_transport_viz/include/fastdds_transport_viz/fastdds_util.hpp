// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Conversions between Fast DDS RTPS types and the plain model.

#ifndef FASTDDS_TRANSPORT_VIZ__FASTDDS_UTIL_HPP_
#define FASTDDS_TRANSPORT_VIZ__FASTDDS_UTIL_HPP_

#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <fastdds/dds/core/policy/QosPolicies.hpp>
#include <fastdds/dds/domain/qos/DomainParticipantQos.hpp>
#include <fastdds/dds/subscriber/SampleInfo.hpp>
#include <fastdds/dds/subscriber/Subscriber.hpp>
#include <fastdds/dds/subscriber/qos/DataReaderQos.hpp>
#include <fastdds/dds/topic/Topic.hpp>
#include <fastdds/rtps/common/LocatorList.hpp>

#include "fastdds_transport_viz/fastdds_compat.hpp"
#include "fastdds_transport_viz/model.hpp"

namespace fastdds_transport_viz
{

/// "xx.xx.(12 bytes)|xx.xx.xx.xx" - same format everywhere in the tool.
std::string guid_to_string(const ftv_rtps::GUID_t & guid);
std::string prefix_to_string(const ftv_rtps::GuidPrefix_t & prefix);
/// Prefix of the participant whose DataWriter published a taken sample.
std::string sample_publisher_prefix(const eprosima::fastdds::dds::SampleInfo & info);
Locator convert_locator(const ftv_rtps::Locator_t & l);
/// The unicast locators of `listening` that are not SHM (what the statistics readers announce).
eprosima::fastdds::rtps::LocatorList non_shm_unicast_locators(
  const eprosima::fastdds::rtps::LocatorList & listening);
/// The non-SHM unicast locators a reader of `topic` with `qos` listens on, read from a
/// probe reader that is deleted again; empty when there is none or the probe fails.
/// A same-host writer in another IPC namespace picks SHM when a reader announces it and
/// writes into its own /dev/shm, so the tool's readers announce only these.
eprosima::fastdds::rtps::LocatorList probe_non_shm_unicast_locators(
  eprosima::fastdds::dds::Subscriber * subscriber, eprosima::fastdds::dds::Topic * topic,
  const eprosima::fastdds::dds::DataReaderQos & qos);

/// What a participant with `qos` asks of its transports (#252): see ProfileLimits. Its
/// whitelist_unknown stays unset: that needs the interfaces of the host (host_info.hpp).
ProfileLimits profile_limits(const eprosima::fastdds::dds::DomainParticipantQos & qos);
/// The distinct entries of the interface whitelists of the UDP transports of `qos`, in order,
/// each with the family of its transport (#252). A transport's interface_allowlist (Fast DDS 2.14
/// and later) when it is not empty, else its interfaceWhiteList: Fast DDS ignores the whitelist
/// of a transport with an allowlist.
std::vector<ProfileWhitelistEntry> profile_whitelist(
  const eprosima::fastdds::dds::DomainParticipantQos & qos);
/// profile_whitelist() of the default participant QoS, after the profiles are loaded.
std::vector<ProfileWhitelistEntry> default_profile_whitelist();
/// profile_limits() of the default participant QoS, after the profiles of the environment are
/// loaded (FASTDDS_DEFAULT_PROFILES_FILE, ...); unset when it leaves the transports as Fast DDS
/// builds them in: no profile, or one that sets nothing of them.
std::optional<ProfileLimits> default_profile_limits();
/// Whether a participant with `qos` finds the others without multicast (#252): it names
/// initial peers (`initialPeersList`), or its discovery protocol is not SIMPLE (CLIENT,
/// SERVER, SUPER_CLIENT, BACKUP, NONE).
bool profile_finds_by_unicast(const eprosima::fastdds::dds::DomainParticipantQos & qos);
/// profile_finds_by_unicast() of the default participant QoS, after the profiles are loaded.
bool default_profile_finds_by_unicast();

/// Turns off the intra-process delivery of Fast DDS in this process; call it before the first
/// participant is created. It does nothing on a 2.x from 2.14.4, which has neither defect.
///
/// The participants of the tool match each other and Fast DDS delivers between them by calling
/// the reader of the other one. Two defects of Fast DDS are on that path:
/// - below 2.14.4 the pointer to that reader is kept after its participant is deleted: at exit the
///   next participant to go, announcing the removal of its endpoints, called a deleted reader and
///   crashed after the output was written (#215);
/// - on 3.x the type lookup services of two participants of one process can wait for each other's
///   locks forever, which stalls discovery on their threads and hangs the tool when it deletes a
///   reader (#327, eProsima/Fast-DDS#6193; seen on 3.6.2, and by the sources 3.2.6 and 3.6.3 no
///   longer hold the lock involved). It stays off on every 3.x: the library found at run time can
///   be older than the headers.
/// What the tool reads about other processes never goes through this delivery, so it is off in
/// this process, whatever a profile says (the profiles are loaded first: they would set it again).
void disable_intraprocess_delivery();

/// Announced QoS -> model strings / kinds.
std::string reliability_to_string(const eprosima::fastdds::dds::ReliabilityQosPolicy & q);
std::string durability_to_string(const eprosima::fastdds::dds::DurabilityQosPolicy & q);
void fill_data_sharing(const eprosima::fastdds::dds::DataSharingQosPolicy & q, EndpointQos & out);
std::string liveliness_to_string(const eprosima::fastdds::dds::LivelinessQosPolicy & q);
std::string ownership_to_string(const eprosima::fastdds::dds::OwnershipQosPolicy & q);
/// Seconds of a Fast DDS duration; infinity for c_TimeInfinite.
template<typename Duration>
double duration_seconds(const Duration & d)
{
  if (d.seconds == 0x7fffffff || d.nanosec == 0xffffffffu) {
    return std::numeric_limits<double>::infinity();
  }
  return static_cast<double>(d.seconds) + static_cast<double>(d.nanosec) / 1e9;
}

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__FASTDDS_UTIL_HPP_

// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// A raw Fast DDS DomainParticipant whose listener records every discovered
// writer / reader together with its announced locators and QoS.

#ifndef FASTDDS_TRANSPORT_VIZ__DISCOVERY_OBSERVER_HPP_
#define FASTDDS_TRANSPORT_VIZ__DISCOVERY_OBSERVER_HPP_

#include <chrono>
#include <cstddef>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <fastdds/dds/domain/DomainParticipant.hpp>
#include <fastdds/dds/domain/DomainParticipantListener.hpp>

#include "fastdds_transport_viz/fastdds_compat.hpp"
#include "fastdds_transport_viz/model.hpp"
#include "fastdds_transport_viz/ros_names.hpp"

/// Whether rmw has discovery options (ROS_AUTOMATIC_DISCOVERY_RANGE, ROS_STATIC_PEERS): Iron
/// and later. Humble has neither the variables nor the header.
#if __has_include(<rmw/discovery_options.h>)
#include <rmw/discovery_options.h>
#define FTV_HAS_DISCOVERY_OPTIONS 1
#else
#define FTV_HAS_DISCOVERY_OPTIONS 0
#endif

namespace fastdds_transport_viz
{

#if FTV_HAS_DISCOVERY_OPTIONS
/// Changes `qos` as rmw_fastrtps changes the QoS of a node's participant for `options`
/// (rmw_fastrtps_shared_cpp participant.cpp, the same on Jazzy, Kilted and Lyrical), so that
/// the tool's participant announces itself where the nodes do (#397):
/// - LOCALHOST: no multicast metatraffic locator, one default unicast one (which keeps Fast
///   DDS from adding the default multicast one), SHM and a UDPv4 transport with
///   maxInitialPeersRange 32 in place of the builtin transports, and the static peers and then
///   127.0.0.1 as initial peers;
/// - SUBNET: the static peers as initial peers and, when the list then has any (the
///   profile's count), 239.255.0.1 after them; nothing when it is empty;
/// - SYSTEM_DEFAULT: nothing, the peers are not read;
/// - OFF: nothing, unlike rmw_fastrtps, which leaves room for the node's own participant
///   only and removes the multicast locator. A participant with that limit discovers no other,
///   and the tool's would see nothing either; left as the profile says, it still sees the
///   participants that were not started with OFF, as before #397. main.cpp warns about OFF;
/// - a range rcl does not set (NOT_SET, an unknown number): nothing.
/// A peer is resolved to its first IPv4 address and its port is left 0: Fast DDS then tries
/// the ports of the first maxInitialPeersRange participant ids. Throws std::runtime_error for
/// a peer that does not resolve (rmw_fastrtps creates no participant then), `qos` unchanged.
void apply_discovery_options(
  eprosima::fastdds::dds::DomainParticipantQos & qos, const rmw_discovery_options_t & options);

#endif

/// Give `to` the DDS Security configuration of `from` (#649): its `dds.sec.*` properties, in
/// place of those `to` has (from an XML profile). False, and `to` unchanged, when `from` has none.
bool copy_security_properties(
  const eprosima::fastdds::dds::DomainParticipantQos & from,
  eprosima::fastdds::dds::DomainParticipantQos & to);

class DiscoveryObserver : public eprosima::fastdds::dds::DomainParticipantListener
{
public:
  /// A participant with the default participant QoS of the factory, which is the default
  /// participant profile of the profiles file. Under DDS Security it takes the credentials of
  /// a participant this process already has in the domain (copy_security_properties()).
  explicit DiscoveryObserver(int domain_id);
#if FTV_HAS_DISCOVERY_OPTIONS
  /// The same with apply_discovery_options(): what rmw_fastrtps gives a node whose context
  /// has `options`.
  DiscoveryObserver(int domain_id, const rmw_discovery_options_t & options);
#endif
  ~DiscoveryObserver() override;

  DiscoveryObserver(const DiscoveryObserver &) = delete;
  DiscoveryObserver & operator=(const DiscoveryObserver &) = delete;

  /// Copy of every currently known remote endpoint (excluding this participant).
  std::vector<Endpoint> snapshot() const;

  std::chrono::steady_clock::time_point last_event() const;
  size_t event_count() const;

  /// GUID prefixes of the remote participants currently alive: those discovered, minus those
  /// that left or were dropped. Used to tell an announcement that is still on its way from one
  /// whose participant is gone (see discovery_completeness()).
  std::set<ParticipantPrefix> live_participants() const;

  /// What every live remote participant announced about itself (#86), by prefix string.
  std::map<std::string, ParticipantData> participant_data() const;

  /// Host id (first 4 bytes of our GUID prefix) - "local" for display purposes.
  HostId local_host_id() const;

  /// Whether the participant has DDS Security on. Without it a secured participant is
  /// discovered, but none of its endpoints.
  bool secured() const {return secured_;}

  /// The UDP port the observer's participant receives SPDP multicast on: the port parameters
  /// of its QoS (portBase + domainIDGain x domain + offsetd0), custom ones included (#387).
  uint32_t spdp_multicast_port() const;

  /// The underlying participant (used by StatsObserver to add readers).
  eprosima::fastdds::dds::DomainParticipant * participant() const {return participant_;}

#if FTV_FASTDDS_3
  void on_participant_discovery(
    eprosima::fastdds::dds::DomainParticipant * participant,
    eprosima::fastdds::rtps::ParticipantDiscoveryStatus reason,
    const eprosima::fastdds::rtps::ParticipantBuiltinTopicData & info,
    bool & should_be_ignored) override;

  void on_data_reader_discovery(
    eprosima::fastdds::dds::DomainParticipant * participant,
    eprosima::fastdds::rtps::ReaderDiscoveryStatus reason,
    const eprosima::fastdds::rtps::SubscriptionBuiltinTopicData & info,
    bool & should_be_ignored) override;

  void on_data_writer_discovery(
    eprosima::fastdds::dds::DomainParticipant * participant,
    eprosima::fastdds::rtps::WriterDiscoveryStatus reason,
    const eprosima::fastdds::rtps::PublicationBuiltinTopicData & info,
    bool & should_be_ignored) override;
#else
  void on_participant_discovery(
    eprosima::fastdds::dds::DomainParticipant * participant,
    eprosima::fastrtps::rtps::ParticipantDiscoveryInfo && info) override;

  void on_subscriber_discovery(
    eprosima::fastdds::dds::DomainParticipant * participant,
    eprosima::fastrtps::rtps::ReaderDiscoveryInfo && info) override;

  void on_publisher_discovery(
    eprosima::fastdds::dds::DomainParticipant * participant,
    eprosima::fastrtps::rtps::WriterDiscoveryInfo && info) override;
#endif

private:
  DiscoveryObserver(int domain_id, eprosima::fastdds::dds::DomainParticipantQos qos);
  void upsert(Endpoint && e);
  void erase(const std::string & guid);
  void touch();

  eprosima::fastdds::dds::DomainParticipant * participant_{nullptr};
  HostId local_host_id_{};
  bool secured_{false};
  mutable std::mutex mutex_;
  std::map<std::string, Endpoint> endpoints_;
  std::map<ParticipantPrefix, ParticipantData> participants_;
  std::chrono::steady_clock::time_point last_event_;
  size_t event_count_{0};
};

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__DISCOVERY_OBSERVER_HPP_

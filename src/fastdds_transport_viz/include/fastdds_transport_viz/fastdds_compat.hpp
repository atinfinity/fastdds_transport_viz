// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Fast DDS 2.14 (ROS 2 Jazzy) / 3.x (Lyrical, Rolling) compatibility: header names,
// namespaces, return codes and the discovery listener API differ between the two.
#ifndef FASTDDS_TRANSPORT_VIZ__FASTDDS_COMPAT_HPP_
#define FASTDDS_TRANSPORT_VIZ__FASTDDS_COMPAT_HPP_

#include <cstdint>
#include <cstdio>
#include <string>

#if __has_include(<fastdds/config.hpp>)
#include <fastdds/config.hpp>          // Fast DDS 3.x: FASTDDS_VERSION_MAJOR
#else
#include <fastrtps/config.h>           // Fast DDS 2.x
#define FASTDDS_VERSION_MAJOR FASTRTPS_VERSION_MAJOR
#endif

#if FASTDDS_VERSION_MAJOR >= 3
#define FTV_FASTDDS_MINOR FASTDDS_VERSION_MINOR
#else
#define FTV_FASTDDS_MINOR FASTRTPS_VERSION_MINOR
#endif

#define FTV_FASTDDS_3 (FASTDDS_VERSION_MAJOR >= 3)

#if FTV_FASTDDS_3
#include <fastdds/dds/core/ReturnCode.hpp>
#include <fastdds/rtps/attributes/ResourceManagement.hpp>
#include <fastdds/rtps/builtin/data/ParticipantBuiltinTopicData.hpp>
#include <fastdds/rtps/builtin/data/PublicationBuiltinTopicData.hpp>
#include <fastdds/rtps/builtin/data/SubscriptionBuiltinTopicData.hpp>
#include <fastdds/rtps/common/Guid.hpp>
#include <fastdds/rtps/common/Locator.hpp>
#include <fastdds/rtps/common/RemoteLocators.hpp>
#include <fastdds/rtps/participant/ParticipantDiscoveryInfo.hpp>
#include <fastdds/rtps/reader/ReaderDiscoveryStatus.hpp>
#include <fastdds/rtps/writer/WriterDiscoveryStatus.hpp>
#include <fastdds/utils/IPLocator.hpp>
#else
#include <fastdds/rtps/common/Guid.h>
#include <fastdds/rtps/common/Locator.h>
#include <fastdds/rtps/participant/ParticipantDiscoveryInfo.h>
#include <fastdds/rtps/reader/ReaderDiscoveryInfo.h>
#include <fastdds/rtps/writer/WriterDiscoveryInfo.h>
#include <fastrtps/types/TypesBase.h>   // ReturnCode_t
#include <fastrtps/utils/IPLocator.h>
#include <fastdds/rtps/common/RemoteLocators.hpp>
#endif

/// Fast DDS 3.x always ships the statistics module; 2.x only when built with
/// FASTDDS_STATISTICS (ROS 2 Jazzy: yes; Humble's 2.6 binary: no).
#if FTV_FASTDDS_3 || defined(FASTDDS_STATISTICS)
#define FTV_HAS_STATISTICS 1
#else
#define FTV_HAS_STATISTICS 0
#endif

/// Fast DDS before 3.5 creates the statistics DataWriters with the default resource limit
/// of 10 instances; 3.5 made the resource limits unlimited by default (Fast-DDS#6261).
#if FTV_FASTDDS_3 && (FASTDDS_VERSION_MAJOR > 3 || FASTDDS_VERSION_MINOR >= 5)
#define FTV_STATS_WRITER_INSTANCE_LIMIT 0
#else
#define FTV_STATS_WRITER_INSTANCE_LIMIT 1
#endif

/// Fast DDS below 2.10 delivers only the SHM locator of a participant on the same host
/// (its UDP locators are filtered out of the discovery data the tool receives).
#if !FTV_FASTDDS_3 && (FASTRTPS_VERSION_MAJOR < 2 || \
  (FASTRTPS_VERSION_MAJOR == 2 && FASTRTPS_VERSION_MINOR < 10))
#define FTV_SAME_HOST_LOCATORS_FILTERED 1
#else
#define FTV_SAME_HOST_LOCATORS_FILTERED 0
#endif

/// Fast DDS below 2.14.4 keeps a raw pointer to each reader it delivers to inside the process,
/// also after the reader is deleted; 2.14.4 guards it (LocalReaderPointer), and so do the 3.x of
/// the supported distributions (#215).
#if !FTV_FASTDDS_3 && (FASTRTPS_VERSION_MAJOR < 2 || \
  (FASTRTPS_VERSION_MAJOR == 2 && (FASTRTPS_VERSION_MINOR < 14 || \
  (FASTRTPS_VERSION_MINOR == 14 && FASTRTPS_VERSION_MICRO < 4))))
#define FTV_LOCAL_READER_MAY_DANGLE 1
#else
#define FTV_LOCAL_READER_MAY_DANGLE 0
#endif

/// Fast DDS 2.13 and later match an entry of interfaceWhiteList against the interface names
/// too; 2.6 (Humble) against the addresses only (#252: a name filters out every interface
/// there). test_observers asks Fast DDS itself.
#if FTV_FASTDDS_3 || (FASTRTPS_VERSION_MAJOR == 2 && FASTRTPS_VERSION_MINOR >= 13)
#define FTV_WHITELIST_NAMES 1
#else
#define FTV_WHITELIST_NAMES 0
#endif
/// Fast DDS 2.14 and later have interface_allowlist (AllowedNetworkInterface.hpp), which
/// replaces interfaceWhiteList where it is set. One release after the names: the two macros
/// differ on 2.13 alone, which no ROS 2 distribution ships.
#if FTV_FASTDDS_3 || (FASTRTPS_VERSION_MAJOR == 2 && FASTRTPS_VERSION_MINOR >= 14)
#define FTV_HAS_INTERFACE_ALLOWLIST 1
#else
#define FTV_HAS_INTERFACE_ALLOWLIST 0
#endif

/// Fast DDS 3.x before 3.6.3 (3.2.x: before 3.2.6) can SIGSEGV while a participant is deleted:
/// ~TypeLookupManager deletes its endpoints before the reply thread is stopped. Fixed upstream
/// by 3b4966787c (v3.6.3, v3.2.6). Where this is set, a SIGSEGV during the teardown at exit
/// ends the process with the run's status and a warning (#559). Remove when the distributed
/// packages carry the fix.
#if FASTDDS_VERSION_MAJOR == 3 && ((FASTDDS_VERSION_MINOR == 2 && FASTDDS_VERSION_MICRO < 6) || \
  (FASTDDS_VERSION_MINOR != 2 && (FASTDDS_VERSION_MINOR < 6 || \
  (FASTDDS_VERSION_MINOR == 6 && FASTDDS_VERSION_MICRO < 3))))
#define FTV_TYPELOOKUP_TEARDOWN_RACE 1
#else
#define FTV_TYPELOOKUP_TEARDOWN_RACE 0
#endif

/// Fast DDS 2.6 (Humble) with rmw_fastrtps_dynamic_cpp and DDS Security: a process that had
/// matched a secured peer prints "Failed to delete participant" and SIGSEGVs in its teardown,
/// a demo_nodes_cpp listener too. Handled as the race above (#649).
#if !FTV_FASTDDS_3 && FASTRTPS_VERSION_MAJOR == 2 && FASTRTPS_VERSION_MINOR < 10
#define FTV_SECURED_TEARDOWN_SEGV 1
#else
#define FTV_SECURED_TEARDOWN_SEGV 0
#endif

namespace fastdds_transport_viz
{

#if FTV_FASTDDS_3
namespace ftv_rtps = eprosima::fastdds::rtps;
inline bool retcode_ok(eprosima::fastdds::dds::ReturnCode_t code)
{
  return code == eprosima::fastdds::dds::RETCODE_OK;
}
inline int retcode_value(eprosima::fastdds::dds::ReturnCode_t code)
{
  return static_cast<int>(code);
}
#else
namespace ftv_rtps = eprosima::fastrtps::rtps;
inline bool retcode_ok(const eprosima::fastrtps::types::ReturnCode_t & code)
{
  return code == eprosima::fastrtps::types::ReturnCode_t::RETCODE_OK;
}
inline int retcode_value(const eprosima::fastrtps::types::ReturnCode_t & code)
{
  return static_cast<int>(code());
}
#endif

/// Print one stderr line when a Fast DDS call made during teardown does not return OK.
/// Never throws, so destructors can use it.
template<typename ReturnCode>
void warn_if_failed(const char * what, const ReturnCode & ret)
{
  if (!retcode_ok(ret)) {
    std::fprintf(
      stderr, "warning: %s failed at exit (return code %d)\n", what, retcode_value(ret));
  }
}

/// Accessors over the discovery data of a remote endpoint (2.x: WriterProxyData /
/// ReaderProxyData; 3.x: PublicationBuiltinTopicData / SubscriptionBuiltinTopicData).
#if FTV_FASTDDS_3
template<typename D> const ftv_rtps::GUID_t & disc_guid(const D & d) {return d.guid;}
template<typename D> std::string disc_topic(const D & d) {return d.topic_name.to_string();}
template<typename D> std::string disc_type(const D & d) {return d.type_name.to_string();}
template<typename D> const auto & disc_locators(const D & d) {return d.remote_locators;}
template<typename D> const auto & disc_reliability(const D & d) {return d.reliability;}
template<typename D> const auto & disc_durability(const D & d) {return d.durability;}
template<typename D> const auto & disc_data_sharing(const D & d) {return d.data_sharing;}
template<typename D> const auto & disc_deadline(const D & d) {return d.deadline;}
template<typename D> const auto & disc_liveliness(const D & d) {return d.liveliness;}
template<typename D> const auto & disc_ownership(const D & d) {return d.ownership;}
template<typename D> const auto & disc_partition(const D & d) {return d.partition;}
template<typename D> const auto & disc_user_data(const D & d) {return d.user_data.data_vec();}
/// The XTypes equivalence hash of one kind (EK_COMPLETE or EK_MINIMAL) the endpoint
/// announced in its TypeInformation, as lowercase hex; empty when it announced none, or
/// announced that kind as TK_NONE (a `minimal_bandwidth` peer sends no complete one, #213).
template<typename D> std::string disc_type_information_hash_of(const D & d, uint8_t kind)
{
  namespace xt = eprosima::fastdds::dds::xtypes;
  const auto & tip = d.type_information;
  if (!tip.assigned()) {
    return {};
  }
  const auto & ti = tip.type_information;
  const auto & tid = kind == xt::EK_COMPLETE ?
    ti.complete().typeid_with_size().type_id() : ti.minimal().typeid_with_size().type_id();
  if (tid._d() != kind) {
    return {};                          // TK_NONE: nothing of that kind on that side
  }
  const auto & hash = tid.equivalence_hash();
  static const char digits[] = "0123456789abcdef";
  std::string out;
  out.reserve(hash.size() * 2);
  for (const auto byte : hash) {
    const auto b = static_cast<uint8_t>(byte);
    out.push_back(digits[b >> 4]);
    out.push_back(digits[b & 0x0f]);
  }
  return out;
}
/// Fast DDS 3.x matches two endpoints that both announce TypeInformation when their
/// complete or their minimal identifiers agree (`is_same_type`), whatever their type
/// names (#206, #213).
template<typename D> std::string disc_type_information_hash(const D & d)
{
  return disc_type_information_hash_of(d, eprosima::fastdds::dds::xtypes::EK_COMPLETE);
}
template<typename D> std::string disc_type_information_minimal_hash(const D & d)
{
  return disc_type_information_hash_of(d, eprosima::fastdds::dds::xtypes::EK_MINIMAL);
}
// ... and of a remote participant (3.x ParticipantBuiltinTopicData)
template<typename D> const auto & disc_participant_prefix(const D & d) {return d.guid.guidPrefix;}
template<typename D> const auto & disc_participant_properties(const D & d) {return d.properties;}
template<typename D> std::string disc_participant_name(const D & d)
{
  return d.participant_name.to_string();
}
template<typename D> const auto & disc_participant_vendor(const D & d) {return d.vendor_id;}
template<typename D> const auto & disc_participant_metatraffic(const D & d)
{
  return d.metatraffic_locators;
}
#else
template<typename D> const ftv_rtps::GUID_t & disc_guid(const D & d) {return d.guid();}
template<typename D> std::string disc_topic(const D & d) {return d.topicName().to_string();}
template<typename D> std::string disc_type(const D & d) {return d.typeName().to_string();}
template<typename D> const auto & disc_locators(const D & d) {return d.remote_locators();}
template<typename D> const auto & disc_reliability(const D & d) {return d.m_qos.m_reliability;}
template<typename D> const auto & disc_durability(const D & d) {return d.m_qos.m_durability;}
template<typename D> const auto & disc_data_sharing(const D & d) {return d.m_qos.data_sharing;}
template<typename D> const auto & disc_deadline(const D & d) {return d.m_qos.m_deadline;}
template<typename D> const auto & disc_liveliness(const D & d) {return d.m_qos.m_liveliness;}
template<typename D> const auto & disc_ownership(const D & d) {return d.m_qos.m_ownership;}
template<typename D> const auto & disc_partition(const D & d) {return d.m_qos.m_partition;}
template<typename D> const auto & disc_user_data(const D & d)
{
  return d.m_qos.m_userData.data_vec();
}
/// 2.x announces no TypeInformation under rmw_fastrtps: the rmw TypeSupport is not a
/// DynamicPubSubType, so the TypeObjectFactory stays empty and Humble/Jazzy send neither
/// TypeIdV1/TypeObjectV1 nor TypeInformation (measured in #193).
template<typename D> std::string disc_type_information_hash(const D &) {return {};}
template<typename D> std::string disc_type_information_minimal_hash(const D &) {return {};}
// ... and of a remote participant (2.x ParticipantProxyData)
template<typename D> const auto & disc_participant_prefix(const D & d) {return d.m_guid.guidPrefix;}
template<typename D> const auto & disc_participant_properties(const D & d) {return d.m_properties;}
template<typename D> std::string disc_participant_name(const D & d)
{
  return d.m_participantName.to_string();
}
template<typename D> const auto & disc_participant_vendor(const D & d) {return d.m_VendorId;}
template<typename D> const auto & disc_participant_metatraffic(const D & d)
{
  return d.metatraffic_locators;
}
#endif

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__FASTDDS_COMPAT_HPP_

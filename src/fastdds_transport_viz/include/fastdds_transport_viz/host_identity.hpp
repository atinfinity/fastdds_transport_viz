// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The host of a participant under DDS Security (#648). Fast DDS takes the host id from the
// GUID prefix, and so does the tool, but with security on the first 6 bytes of the prefix are
// a hash of the subject name of the participant's certificate. The host is then told by the
// SHM locator, which carries the same host id, or by the addresses. Pure data, no DDS.

#ifndef FASTDDS_TRANSPORT_VIZ__HOST_IDENTITY_HPP_
#define FASTDDS_TRANSPORT_VIZ__HOST_IDENTITY_HPP_

#include <array>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "fastdds_transport_viz/model.hpp"

namespace fastdds_transport_viz
{

/// The prefix of a Fast DDS participant with DDS Security on: the first bit is set, where an
/// unsecured one starts with the vendor id 01.0f. `vendor` is ParticipantData::vendor.
bool is_secured_prefix(const std::string & guid_prefix, const std::string & vendor);

/// Whether the host id of this endpoint was made from its addresses by resolve_hosts(), because
/// nothing it announces carries the host.
bool host_from_addresses(const Endpoint & e);

/// Set the host id of every secured participant and of its endpoints, and return the tool's own
/// host id: `local_host` unless the tool itself is secured; then the one in the SHM locator of its
/// own participants or, without that, of a node on this host. The others are left as they are.
///  1. the host id in the SHM locator of an endpoint,
///  2. the tool's host for its own participants and for one that shows nothing but loopback (Fast
///     DDS rewrites the addresses of its own host) and `local_addresses`,
///  3. the host of a participant of step 1, or of one without security, with the same addresses,
///  4. an id made from that set, so that the same set is the same host.
HostId resolve_hosts(
  std::vector<Endpoint> & endpoints, std::map<std::string, ParticipantData> & participants,
  const std::set<std::string> & own_prefixes, const std::set<std::string> & local_addresses,
  const HostId & local_host);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__HOST_IDENTITY_HPP_

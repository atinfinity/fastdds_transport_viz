// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/host_identity.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace fastdds_transport_viz
{

namespace
{

/// The first byte of an id made from addresses. One that Fast DDS makes starts with 01.0f.
constexpr uint8_t kFromAddresses = 0xff;

/// FNV-1a: the same addresses give the same id in every run.
HostId id_from(const std::set<std::string> & parts)
{
  uint32_t hash = 2166136261u;
  const auto add = [&hash](uint8_t byte) {hash = (hash ^ byte) * 16777619u;};
  for (const auto & part : parts) {
    for (const char c : part) {
      add(static_cast<uint8_t>(c));
    }
    add(0);
  }
  return {kFromAddresses, static_cast<uint8_t>(hash >> 16), static_cast<uint8_t>(hash >> 8),
    static_cast<uint8_t>(hash)};
}

struct Evidence
{
  std::optional<HostId> host;   // what the SHM locator, or a prefix without security, says
  std::set<std::string> addresses;
};

bool is_loopback(const std::string & address)
{
  return address == "::1" || address.rfind("127.", 0) == 0;
}

void add_addresses(const std::vector<Locator> & locators, std::set<std::string> & out)
{
  for (const auto & l : locators) {
    if (l.kind != LocatorKind::SHM && !l.address.empty()) {out.insert(l.address);}
  }
}

}  // namespace

bool is_secured_prefix(const std::string & guid_prefix, const std::string & vendor)
{
  // adjust_participant_key() of Fast DDS sets the first bit
  return vendor == "eProsima" && guid_prefix.size() == 35 &&
         std::strtoul(guid_prefix.substr(0, 2).c_str(), nullptr, 16) >= 0x80;
}

bool host_from_addresses(const Endpoint & e)
{
  // the host id of another vendor's participant is the start of its prefix, whatever that is
  return e.host_id[0] == kFromAddresses &&
         !std::equal(e.host_id.begin(), e.host_id.end(), e.guid_bytes.begin());
}

HostId resolve_hosts(
  std::vector<Endpoint> & endpoints, std::map<std::string, ParticipantData> & participants,
  const std::set<std::string> & own_prefixes, const std::set<std::string> & local_addresses,
  const HostId & local_host)
{
  std::map<std::string, Evidence> secured;
  std::map<std::string, Evidence> plain;   // no security: the prefix carries the host
  for (const auto & kv : participants) {
    if (is_secured_prefix(kv.first, kv.second.vendor)) {
      add_addresses(kv.second.metatraffic_locators, secured[kv.first].addresses);
    } else if (kv.second.host_id[0] == 0x01 && kv.second.host_id[1] == 0x0f) {
      plain[kv.first].host = kv.second.host_id;
      add_addresses(kv.second.metatraffic_locators, plain[kv.first].addresses);
    }
  }
  // the observer does not discover itself, so its participant is known by its endpoints only
  for (const auto & e : endpoints) {
    const auto & prefix = e.participant_guid_prefix;
    if (own_prefixes.count(prefix) && is_secured_prefix(prefix, "eProsima")) {secured[prefix];}
  }
  if (secured.empty()) {return local_host;}   // the usual graph: nothing to resolve
  for (const auto & e : endpoints) {
    const auto p = plain.find(e.participant_guid_prefix);
    if (p != plain.end()) {add_addresses(e.unicast, p->second.addresses);}
    const auto it = secured.find(e.participant_guid_prefix);
    if (it == secured.end()) {continue;}
    if (e.shm_host_id) {it->second.host = e.shm_host_id;}
    add_addresses(e.unicast, it->second.addresses);
  }

  // All of them: Fast DDS 2.6 rewrites any address this host has too to loopback, so a
  // participant of another host with a docker0 shows one beside its own address.
  const auto is_here = [&local_addresses](const std::set<std::string> & addresses) {
      return !addresses.empty() && std::all_of(
        addresses.begin(), addresses.end(), [&](const std::string & a) {
          return is_loopback(a) || local_addresses.count(a) > 0;
        });
    };
  // The tool's own participants know it best. Over a slow link the observer can end before it
  // authenticated the tool's ROS node; then ask a node with no address but this host's (#651).
  std::optional<HostId> own_host;
  std::optional<HostId> neighbour_host;
  bool own_secured = false;
  for (const auto & kv : secured) {
    const bool own = own_prefixes.count(kv.first) > 0;
    own_secured = own_secured || own;
    if (!kv.second.host) {continue;}
    if (own) {
      own_host = kv.second.host;
    } else if (is_here(kv.second.addresses)) {
      neighbour_host = kv.second.host;
    }
  }
  HostId here = local_host;
  if (own_host) {
    here = *own_host;
  } else if (own_secured && neighbour_host) {
    here = *neighbour_host;
  }
  // the hosts that are known, by the addresses their participants announce
  std::map<std::set<std::string>, HostId> known;
  for (const auto * all : {&secured, &plain}) {
    for (const auto & kv : *all) {
      if (kv.second.host) {known.emplace(kv.second.addresses, *kv.second.host);}
    }
  }
  std::map<std::string, HostId> hosts;
  for (const auto & kv : secured) {
    const auto & addresses = kv.second.addresses;
    if (own_prefixes.count(kv.first)) {
      hosts[kv.first] = here;
    } else if (kv.second.host) {
      hosts[kv.first] = *kv.second.host;
    } else if (is_here(addresses)) {
      hosts[kv.first] = here;
    } else if (addresses.empty()) {
      hosts[kv.first] = id_from({kv.first});
    } else {
      const auto same = known.find(addresses);
      hosts[kv.first] = same != known.end() ? same->second : id_from(addresses);
    }
  }
  for (auto & kv : participants) {
    const auto it = hosts.find(kv.first);
    if (it != hosts.end()) {kv.second.host_id = it->second;}
  }
  for (auto & e : endpoints) {
    const auto it = hosts.find(e.participant_guid_prefix);
    if (it != hosts.end()) {e.host_id = it->second;}
  }
  return here;
}

}  // namespace fastdds_transport_viz

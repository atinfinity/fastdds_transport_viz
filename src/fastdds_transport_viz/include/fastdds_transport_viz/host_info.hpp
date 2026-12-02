// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The kernel's UDP and IP counters of the network namespace the tool runs in (#252): what
// changed while the tool observed, and which observed participant's socket lost datagrams to
// a full receive buffer. Pure POSIX; no DDS runtime needed, so it is unit-tested on a fake
// /proc.

#ifndef FASTDDS_TRANSPORT_VIZ__HOST_INFO_HPP_
#define FASTDDS_TRANSPORT_VIZ__HOST_INFO_HPP_

#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/model.hpp"

namespace fastdds_transport_viz
{

/// --watch: a frame reports the counters of at least about this many seconds (fewer at first).
inline constexpr double kHostWindowSeconds = 10.0;

/// One row of /proc/net/udp or /proc/net/udp6.
struct UdpSocket
{
  uint32_t port{0};
  uint64_t inode{0};
  uint64_t drops{0};   // sk_drops: receive-buffer overflows, and checksum / filter / memory drops
};

/// Name -> value: "Udp.RcvbufErrors" (/proc/net/snmp), "Udp6RcvbufErrors" (/proc/net/snmp6).
using KernelCounters = std::map<std::string, uint64_t>;

struct HostSample
{
  std::chrono::steady_clock::time_point at;
  // The counters are read before and after the sockets: the window from one sample's `before`
  // to a later one's `after` encloses the window of the sockets.
  KernelCounters before;
  KernelCounters after;
  std::optional<std::vector<UdpSocket>> udp;    // unset: the file could not be read
  std::optional<std::vector<UdpSocket>> udp6;
  std::optional<std::set<uint64_t>> own_inodes;   // the tool's own sockets; unset: unknown
  std::optional<uint64_t> rmem_max, rmem_default, wmem_max, wmem_default;
};

/// Reads /proc below `root`. Anything that cannot be read stays unset or absent.
HostSample sample_host(const std::string & root = "");

/// Parsers of the files above. A row that cannot be parsed makes the whole table unset: a
/// socket missing from it would look like one that does not exist.
KernelCounters parse_snmp(const std::string & text);
KernelCounters parse_snmp6(const std::string & text);
std::optional<std::vector<UdpSocket>> parse_udp_sockets(const std::string & text);

/// The UDP ports sockets of the tool's process are bound to; unset when a file of the sample
/// could not be read (a missing udp6 is no IPv6).
std::optional<std::set<std::pair<LocatorKind, uint32_t>>> own_udp_ports(const HostSample & s);

/// What discovery knows about a participant that is not the tool's own.
struct HostParticipant
{
  std::string guid_prefix;
  bool same_host{false};             // the host id of the tool
  bool ports_hidden{false};          // Fast DDS < 2.10 hid UDP ports of it from the tool
  std::set<std::string> nodes;
  std::vector<Locator> unicast;      // of its endpoints and of its discovery traffic
};

/// The counters' change from `base` to `end`, without any attribution.
HostCounters host_delta(const HostSample & base, const HostSample & end);

/// The endpoint's UDP ports, if any, are not in the discovery data the tool received.
bool udp_ports_hidden(const Endpoint & e);

/// Adds the overflows that can be laid to one participant, and counts the ones checked.
/// A participant is checked when every UDP unicast locator it announces has an address of
/// `local_addresses`, a port no other participant announces, and exactly one socket here,
/// which existed at both samples and is not the tool's own, and none of its ports is hidden.
void attribute_overflows(
  HostCounters & host, const HostSample & base, const HostSample & end,
  const std::vector<HostParticipant> & participants,
  const std::set<std::string> & local_addresses);

/// One IPv4 or IPv6 address of a network interface of this host (#252).
struct LocalInterface
{
  std::string name;      // "eth0"
  std::string address;   // "192.168.1.5", "fe80::1%eth0": getnameinfo NI_NUMERICHOST, as Fast DDS
  bool ipv6{false};
  bool running{false};   // IFF_RUNNING: Fast DDS (IPFinder) skips an interface that is not
};

/// The IPv4 and IPv6 addresses of the interfaces of this network namespace (getifaddrs); unset
/// when they cannot be listed. An interface without an address has no row.
std::optional<std::vector<LocalInterface>> local_interfaces();

/// The entries of `whitelist` (each once, in order) that Fast DDS finds no interface for (#252),
/// as its UDPv4Transport / UDPv6Transport do: among the running interfaces with an address of the
/// family of the entry, an address matches by its text (an IPv6 one up to a '%'), a name the name
/// of one when `names` (Fast DDS 2.13 and later take names; 2.6 takes addresses only).
std::vector<ProfileLimits::WhitelistEntry> unknown_whitelist_entries(
  const std::vector<ProfileWhitelistEntry> & whitelist,
  const std::vector<LocalInterface> & interfaces, bool names);

/// Sets the document-level warning codes from the figures, socket-buffer-too-small when
/// `host.profile` requests a socket buffer above net.core.rmem_max / wmem_max of `host`, and
/// interface-whitelist-unknown when it has whitelist entries no interface here has.
void set_host_warnings(HostCounters & host);

/// The baseline of every --watch frame.
class HostWindow
{
public:
  void start(HostSample sample);
  /// The newest earlier sample that is kHostWindowSeconds old, else the oldest; keeps `now`.
  HostSample baseline(const HostSample & now);

private:
  std::deque<HostSample> samples_;
};

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__HOST_INFO_HPP_

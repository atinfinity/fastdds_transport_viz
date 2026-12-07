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
#include <functional>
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
  /// The address it is bound to: of /proc/net/udp the IPv4 address, "0.0.0.0" for every
  /// address (#253); of /proc/net/udp6 the IPv6 address as inet_ntop writes it, "::" for every
  /// address (#387). "" when the column is neither 8 nor 32 hex digits.
  std::string local;
};

/// Name -> value: "Udp.RcvbufErrors" (/proc/net/snmp), "Udp6RcvbufErrors" (/proc/net/snmp6).
using KernelCounters = std::map<std::string, uint64_t>;

/// /proc/net/igmp or /proc/net/igmp6: interface name -> the multicast groups joined on it, each
/// as inet_ntop writes it ("239.255.0.1", "ff1e::ffff:efff:1") (#387). The kernel does not say
/// which socket joined a group.
using MulticastMemberships = std::map<std::string, std::set<std::string>>;

struct HostSample
{
  std::chrono::steady_clock::time_point at;
  // The counters are read before and after the sockets: the window from one sample's `before`
  // to a later one's `after` encloses the window of the sockets.
  KernelCounters before;
  KernelCounters after;
  std::optional<std::vector<UdpSocket>> udp;    // unset: the file could not be read
  std::optional<std::vector<UdpSocket>> udp6;
  std::optional<MulticastMemberships> igmp;    // unset: the file could not be read or parsed
  std::optional<MulticastMemberships> igmp6;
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
/// /proc/net/igmp: an interface line "2\twlan0     :     3      V3", then a line per group
/// whose first column is the network-order address printed as a u32 of this host with %08X
/// (224.0.0.1 is 010000E0 on little endian). /proc/net/igmp6: "3    wlan0           <32 hex
/// digits> users flags timer" per group. Unset when a line cannot be parsed.
std::optional<MulticastMemberships> parse_igmp(const std::string & text);
std::optional<MulticastMemberships> parse_igmp6(const std::string & text);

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
  bool up{false};          // IFF_UP
  bool loopback{false};    // IFF_LOOPBACK
  bool multicast{false};   // IFF_MULTICAST: the interface says it carries multicast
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

/// The IP fragments Linux sends a UDP datagram of `udp_payload` bytes in through an interface
/// of `mtu` (ip_output.c, ip6_output.c): one if it fits with its IP and UDP headers, else every
/// fragment but the last carries the MTU less the IP header (and the 8-byte fragment header
/// over IPv6), rounded down to 8 bytes, of the UDP datagram. 0 for an MTU too small to say.
uint64_t ip_fragments(uint64_t udp_payload, uint64_t mtu, bool ipv6);

/// The MTU Linux fragments a datagram to `destination` at: that of the route, with a path MTU
/// the kernel has cached, as getsockopt IP_MTU / IPV6_MTU says it on a UDP socket connected to
/// it (connect() sends nothing). It is the size ip_setup_cork / ip6_setup_cork take for a socket
/// that leaves path MTU discovery at its default, as Fast DDS does. Unset when there is no
/// route or it is not a UDP locator. No interface is named.
std::optional<uint64_t> route_mtu(const Locator & destination);

/// What pair_fragmentation() needs of this host, injected for the tests.
struct FragmentationHost
{
  HostId host_id{};                         // the tool's
  std::set<std::string> local_addresses;   // a destination among them is reached over loopback
  std::function<std::optional<uint64_t>(const Locator &)> route_mtu;
};

/// The pairs of a writer with the tool's host id whose UDP datagrams to the reader leave this
/// host in two or more IP fragments (#252): the mean datagram is the pair's bytes to the
/// reader's remote UDP unicast locators over the writer's DATA_COUNT delta, the MTU that of the
/// route to such a locator (the one with the most fragments is kept). A mean above the largest
/// UDP payload cannot be one datagram of the pair (another writer of the participant sent to
/// the same locator) and has no row; nor has a pair without a measurement, DATA_COUNT, or a
/// route. Sorted by writer and reader.
std::vector<HostCounters::Fragmentation> pair_fragmentation(
  const std::vector<TopicSummary> & topics, const FragmentationHost & host);

/// Whether the tool's participant finds the participants of other hosts by multicast alone
/// (#252): SIMPLE discovery (`observer_protocol`), no profile that names initial peers or
/// another discovery protocol (`profile_finds_by_unicast`), and an environment that, as rcl
/// and rmw_fastrtps of the distribution of Fast DDS `fastdds_major`.`fastdds_minor` read it,
/// neither keeps discovery on this host nor adds named peers:
/// - before 2.10 (Humble): only ROS_LOCALHOST_ONLY=1 counts; ROS_STATIC_PEERS and
///   ROS_AUTOMATIC_DISCOVERY_RANGE are not read (rcl humble init.c:156-160, localhost.c:44-47);
/// - 2.10 to 2.x (Iron, Jazzy): ROS_LOCALHOST_ONLY=1 is the range LOCALHOST without peers (rcl
///   jazzy init.c:188-194), else the range of ROS_AUTOMATIC_DISCOVERY_RANGE: unset is SUBNET,
///   a value rcl does not know is LOCALHOST (discovery_options.c:61-83); OFF and LOCALHOST stay
///   on this host; ROS_STATIC_PEERS become initial peers with SUBNET only, not with
///   SYSTEM_DEFAULT (rmw_fastrtps jazzy participant.cpp:222-224);
/// - 3.x (Kilted, Lyrical): the same without ROS_LOCALHOST_ONLY, which rcl no longer reads
///   (rcl kilted and lyrical init.c; rmw_fastrtps participant.cpp:244-246).
/// `env` is getenv, injected for the tests; unset is "".
bool relies_on_multicast(
  const std::string & observer_protocol,
  const std::function<std::string(const char *)> & env,
  int fastdds_major, int fastdds_minor, bool profile_finds_by_unicast);

/// What set_multicast() needs of this host, injected for the tests.
struct MulticastHost
{
  std::function<std::optional<std::vector<LocalInterface>>()> interfaces;   // local_interfaces
  bool relies_on_multicast{false};
};

/// Sets `host.multicast_interfaces`, the interfaces (by name) that are up and running, not
/// loopback, and have IFF_MULTICAST, and whether multicast-unavailable holds (#252): discovery
/// relies on multicast, `host.other_host_participants` is 0, and of the interfaces that are up
/// and running and not loopback, at least one, none has the flag. A host with no such
/// interface at all (only lo) has no network to find another host on and is no finding. Call
/// it after attribute_overflows() and before set_host_warnings().
void set_multicast(HostCounters & host, const MulticastHost & here);

/// Whether the kernel says the network interface `name` is a wireless one (#253): its
/// directory /sys/class/net/<name> below `root` has `wireless` (wireless extensions) or
/// `phy80211` (cfg80211). Unset when the directory cannot be read (no sysfs, an interface that
/// is gone, a name that is no file name): unknown is never "not wireless".
std::optional<bool> is_wireless_interface(const std::string & name, const std::string & root = "");

/// What wireless_sockets() needs of this host, injected for the tests.
struct WirelessHost
{
  std::function<std::optional<std::vector<LocalInterface>>()> interfaces;   // local_interfaces
  std::function<std::optional<bool>(const std::string &)> wireless;   // is_wireless_interface
};

/// The UDPv4 ports of this network namespace with a socket, not one of the tool's own, bound
/// to an IPv4 address of a wireless interface that is up and running, not loopback and has
/// IFF_MULTICAST, or to every address (0.0.0.0) while there is such an interface, and the IPv4
/// addresses of every interface (#253): what discovery_load() needs for
/// discovery-multicast-over-wifi. Fast DDS binds the sockets of a participant without an
/// interface whitelist to 0.0.0.0 and sends multicast out of every interface; with a
/// whitelist it binds them to the addresses of the whitelist. It binds a unicast port without
/// address reuse, so a participant of this namespace never has its port in a socket of the
/// tool's: a port only the tool holds is left out, and a participant announced on it with this
/// host id is not in this namespace (#387). Also the ports on which a socket of another
/// process can receive multicast (bound to 0.0.0.0 or to a group address, 224.0.0.0/4): a
/// participant that listens for the announcements of the others has one on
/// 7400 + 250 x domain, which it does not announce by default. The same of IPv6 (#387), from
/// /proc/net/udp6 and the IPv6 addresses of the interfaces (without their scope): every
/// address is "::", a group address is in ff00::/8.
/// A veto on a socket bound to every address (#387): it is not counted as listening for
/// multicast when /proc/net/igmp (igmp6) was read and parsed, has every wireless interface
/// counted here, and none of them has joined 239.255.0.1 (ff1e::ffff:efff:1), the group of
/// SPDP. Fast DDS joins it when it listens for multicast discovery; a socket bound to every
/// address need not be in any group. The table says no socket: the tool's own participants
/// join the group too, so the veto works only when the tool has not joined it on the
/// wireless interfaces. A socket bound to a group address is counted as before.
/// No port when no interface is wireless. Unset, and the code never said, when the
/// interfaces, /proc/net/udp or the tool's own sockets could not be read, or the kernel did
/// not say of an interface that could carry the multicast whether it is wireless; a
/// /proc/net/udp6 that cannot be read is no IPv6, and gives no IPv6 port, and so does an
/// unknown answer of /sys asked of an IPv6 address only: what was said of IPv4 before #387
/// stays said.
std::optional<DiscoveryLoadInputs::Wireless> wireless_sockets(
  const HostSample & sample, const WirelessHost & here);

/// Sets the document-level warning codes from the figures, socket-buffer-too-small when
/// `host.profile` requests a socket buffer above net.core.rmem_max / wmem_max of `host`, and
/// interface-whitelist-unknown when it has whitelist entries no interface here has, and
/// udp-fragmentation-heavy when a pair of `host.fragmentation` has kHeavyIpFragments or more,
/// and multicast-unavailable when set_multicast() found it.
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

// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
#include "fastdds_transport_viz/host_info.hpp"

#include <arpa/inet.h>
#include <dirent.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <tuple>
#include <utility>

namespace fastdds_transport_viz
{
namespace
{

std::optional<std::string> read_file(const std::string & path)
{
  std::ifstream in(path);
  if (!in) {return std::nullopt;}
  // read(), not an istreambuf_iterator: a read error sets badbit here instead of throwing
  std::string text;
  char part[4096];
  do {
    in.read(part, sizeof(part));
    text.append(part, static_cast<size_t>(in.gcount()));
  } while (in);
  if (in.bad()) {return std::nullopt;}
  return text;
}

std::optional<uint64_t> number(const std::string & text, int base = 10)
{
  const char * digits = base == 16 ? "0123456789abcdefABCDEF" : "0123456789";
  if (text.empty() || text.find_first_not_of(digits) != std::string::npos) {return std::nullopt;}
  return std::strtoull(text.c_str(), nullptr, base);
}

std::vector<std::string> words(const std::string & line)
{
  std::istringstream in(line);
  return {std::istream_iterator<std::string>(in), std::istream_iterator<std::string>()};
}

std::optional<uint64_t> read_number(const std::string & path)
{
  const auto text = read_file(path);
  if (!text) {return std::nullopt;}
  const auto w = words(*text);
  return w.size() == 1 ? number(w[0]) : std::nullopt;
}

KernelCounters read_counters(const std::string & root)
{
  KernelCounters out;
  if (const auto text = read_file(root + "/proc/net/snmp")) {out = parse_snmp(*text);}
  if (const auto text = read_file(root + "/proc/net/snmp6")) {
    const auto v6 = parse_snmp6(*text);
    out.insert(v6.begin(), v6.end());
  }
  return out;
}

std::optional<std::vector<UdpSocket>> read_sockets(const std::string & path)
{
  const auto text = read_file(path);
  return text ? parse_udp_sockets(*text) : std::nullopt;
}

std::optional<std::set<uint64_t>> read_own_inodes(const std::string & dir_path)
{
  DIR * dir = ::opendir(dir_path.c_str());
  if (dir == nullptr) {return std::nullopt;}
  const std::string prefix = "socket:[";
  std::set<uint64_t> out;
  while (const auto * entry = ::readdir(dir)) {
    char target[64] = {};
    const std::string path = dir_path + "/" + entry->d_name;
    const ssize_t n = ::readlink(path.c_str(), target, sizeof(target) - 1);
    const std::string t(target, n > 0 ? static_cast<size_t>(n) : 0);
    if (t.rfind(prefix, 0) != 0 || t.back() != ']') {continue;}
    if (auto inode = number(t.substr(prefix.size(), t.size() - prefix.size() - 1))) {
      out.insert(*inode);
    }
  }
  ::closedir(dir);
  return out;
}

/// Change of one counter; unset when a value is missing or the counter went backwards.
std::optional<uint64_t> delta(
  const HostSample & base, const HostSample & end, const std::string & name,
  bool * backwards = nullptr)
{
  const auto a = base.before.find(name);
  const auto b = end.after.find(name);
  if (a == base.before.end() || b == end.after.end()) {return std::nullopt;}
  if (b->second < a->second) {
    if (backwards != nullptr) {*backwards = true;}
    return std::nullopt;
  }
  return b->second - a->second;
}

/// Datagrams of the family dropped for another reason than a full receive buffer.
std::optional<uint64_t> other_drops(
  const HostSample & base, const HostSample & end, const std::string & prefix)
{
  const auto errors = delta(base, end, prefix + "InErrors");
  const auto full = delta(base, end, prefix + "RcvbufErrors");
  if (!errors || !full) {return std::nullopt;}
  return *errors > *full ? *errors - *full : 0;
}

const UdpSocket * only_socket(
  const std::optional<std::vector<UdpSocket>> & sockets, uint32_t port)
{
  const UdpSocket * found = nullptr;
  if (!sockets) {return found;}
  for (const auto & s : *sockets) {
    if (s.port != port) {continue;}
    if (found != nullptr) {return nullptr;}
    found = &s;
  }
  return found;
}

bool is_udp(const Locator & l)
{
  return l.kind == LocatorKind::UDPv4 || l.kind == LocatorKind::UDPv6;
}

bool is_loopback(const std::string & address)
{
  return address == "::1" || address.rfind("127.", 0) == 0;
}

}  // namespace

KernelCounters parse_snmp(const std::string & text)
{
  // two lines per protocol: "Udp: InDatagrams NoPorts ..." and "Udp: 1144 0 ..."
  KernelCounters out;
  std::istringstream in(text);
  std::string head, values;
  while (std::getline(in, head) && std::getline(in, values)) {
    const auto names = words(head);
    const auto row = words(values);
    if (names.empty() || names.size() != row.size() || names[0] != row[0]) {continue;}
    const std::string protocol = names[0].substr(0, names[0].size() - 1);
    for (size_t i = 1; i < names.size(); ++i) {
      // some columns are signed (Tcp MaxConn is -1)
      if (const auto n = number(row[i])) {out[protocol + "." + names[i]] = *n;}
    }
  }
  return out;
}

KernelCounters parse_snmp6(const std::string & text)
{
  KernelCounters out;
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    const auto w = words(line);
    if (w.size() != 2) {continue;}
    if (const auto n = number(w[1])) {out[w[0]] = *n;}
  }
  return out;
}

std::optional<std::vector<UdpSocket>> parse_udp_sockets(const std::string & text)
{
  // sl local_address rem_address st tx:rx tr:tm retrnsmt uid timeout inode ref pointer drops
  std::istringstream in(text);
  std::string line;
  if (!std::getline(in, line)) {return std::nullopt;}
  const auto head = words(line);
  if (head.empty() || head.back() != "drops") {return std::nullopt;}
  std::vector<UdpSocket> out;
  while (std::getline(in, line)) {
    const auto w = words(line);
    if (w.empty()) {continue;}
    if (w.size() < 13) {return std::nullopt;}
    const auto colon = w[1].rfind(':');
    if (colon == std::string::npos) {return std::nullopt;}
    const auto port = number(w[1].substr(colon + 1), 16);
    const auto inode = number(w[9]);
    const auto drops = number(w[12]);
    if (!port || *port > 65535 || !inode || !drops) {return std::nullopt;}
    UdpSocket socket{static_cast<uint32_t>(*port), *inode, *drops, ""};
    // the __be32 as the kernel prints it with %08X: its value is the s_addr of this host
    const auto address = colon == 8 ? number(w[1].substr(0, colon), 16) : std::nullopt;
    if (address && *address <= 0xffffffffu) {
      struct in_addr in;
      in.s_addr = static_cast<in_addr_t>(*address);
      char buf[INET_ADDRSTRLEN] = {};
      if (::inet_ntop(AF_INET, &in, buf, sizeof(buf)) != nullptr) {socket.local = buf;}
    }
    // /proc/net/udp6: the 4 32-bit words of the in6_addr, each as %08X of its value on this
    // host (#387)
    if (colon == 32) {
      struct in6_addr in6;
      bool read = true;
      for (size_t k = 0; k < 4 && read; ++k) {
        const auto word = number(w[1].substr(8 * k, 8), 16);
        read = word && *word <= 0xffffffffu;
        if (read) {
          const auto value = static_cast<uint32_t>(*word);
          std::memcpy(&in6.s6_addr[4 * k], &value, sizeof(value));
        }
      }
      char buf[INET6_ADDRSTRLEN] = {};
      if (read && ::inet_ntop(AF_INET6, &in6, buf, sizeof(buf)) != nullptr) {socket.local = buf;}
    }
    out.push_back(std::move(socket));
  }
  return out;
}

std::optional<MulticastMemberships> parse_igmp(const std::string & text)
{
  // Idx\tDevice    :  Count Querier\tGroup    Users Timer\tReporter
  // 2\twlan0     :     3      V3
  // \t\t\t\t010000E0     1 0:00000000\t\t0
  std::istringstream in(text);
  std::string line;
  if (!std::getline(in, line) || line.rfind("Idx", 0) != 0) {return std::nullopt;}
  MulticastMemberships out;
  std::set<std::string> * groups = nullptr;
  while (std::getline(in, line)) {
    if (line.find_first_not_of(" \t") == std::string::npos) {continue;}
    if (line[0] != ' ' && line[0] != '\t') {
      // an interface: no name has a ':' or white space
      const auto tab = line.find('\t');
      const auto colon = line.find(':');
      if (tab == std::string::npos || colon == std::string::npos || colon < tab ||
        !number(line.substr(0, tab)))
      {
        return std::nullopt;
      }
      const auto name = words(line.substr(tab + 1, colon - tab - 1));
      if (name.size() != 1) {return std::nullopt;}
      groups = &out[name[0]];
      continue;
    }
    const auto w = words(line);
    if (groups == nullptr || w[0].size() != 8) {return std::nullopt;}
    const auto value = number(w[0], 16);
    if (!value) {return std::nullopt;}
    // the __be32 printed as a u32 of this host: its value is the s_addr of this host
    struct in_addr address;
    address.s_addr = static_cast<in_addr_t>(*value);
    char buf[INET_ADDRSTRLEN] = {};
    if (::inet_ntop(AF_INET, &address, buf, sizeof(buf)) == nullptr) {return std::nullopt;}
    groups->insert(buf);
  }
  return out;
}

std::optional<MulticastMemberships> parse_igmp6(const std::string & text)
{
  // 3    wlan0           ff1e0000000000000000ffffefff0001     1 00000004 0
  std::istringstream in(text);
  std::string line;
  MulticastMemberships out;
  while (std::getline(in, line)) {
    const auto w = words(line);
    if (w.empty()) {continue;}
    if (w.size() < 3 || !number(w[0]) || w[2].size() != 32 || !number(w[2], 16)) {
      return std::nullopt;
    }
    struct in6_addr address;
    for (size_t k = 0; k < 16; ++k) {
      address.s6_addr[k] = static_cast<uint8_t>(*number(w[2].substr(2 * k, 2), 16));
    }
    char buf[INET6_ADDRSTRLEN] = {};
    if (::inet_ntop(AF_INET6, &address, buf, sizeof(buf)) == nullptr) {return std::nullopt;}
    out[w[1]].insert(buf);
  }
  return out;
}

HostSample sample_host(const std::string & root)
{
  HostSample s;
  s.at = std::chrono::steady_clock::now();
  s.before = read_counters(root);
  s.udp = read_sockets(root + "/proc/net/udp");
  s.udp6 = read_sockets(root + "/proc/net/udp6");
  if (const auto text = read_file(root + "/proc/net/igmp")) {s.igmp = parse_igmp(*text);}
  if (const auto text = read_file(root + "/proc/net/igmp6")) {s.igmp6 = parse_igmp6(*text);}
  s.after = read_counters(root);
  s.own_inodes = read_own_inodes(root + "/proc/self/fd");
  const std::string core = root + "/proc/sys/net/core/";
  s.rmem_max = read_number(core + "rmem_max");
  s.rmem_default = read_number(core + "rmem_default");
  s.wmem_max = read_number(core + "wmem_max");
  s.wmem_default = read_number(core + "wmem_default");
  return s;
}

HostCounters host_delta(const HostSample & base, const HostSample & end)
{
  HostCounters h;
  h.present = true;
  h.window_s = std::chrono::duration<double>(end.at - base.at).count();
  h.rmem_max = end.rmem_max;
  h.rmem_default = end.rmem_default;
  h.wmem_max = end.wmem_max;
  h.wmem_default = end.wmem_default;
  bool backwards = false;
  h.udp.rcvbuf_errors = delta(base, end, "Udp.RcvbufErrors", &backwards);
  h.udp.sndbuf_errors = delta(base, end, "Udp.SndbufErrors", &backwards);
  h.udp6.rcvbuf_errors = delta(base, end, "Udp6RcvbufErrors", &backwards);
  h.udp6.sndbuf_errors = delta(base, end, "Udp6SndbufErrors", &backwards);
  h.ip.reasm_reqds = delta(base, end, "Ip.ReasmReqds", &backwards);
  h.ip.reasm_fails = delta(base, end, "Ip.ReasmFails", &backwards);
  h.ip.frag_creates = delta(base, end, "Ip.FragCreates", &backwards);
  h.ip6.reasm_reqds = delta(base, end, "Ip6ReasmReqds", &backwards);
  h.ip6.reasm_fails = delta(base, end, "Ip6ReasmFails", &backwards);
  h.ip6.frag_creates = delta(base, end, "Ip6FragCreates", &backwards);
  // IPv6 may be off here, then its files are absent; IPv4's counters are always there
  h.unreadable = backwards || !h.udp.rcvbuf_errors || !h.ip.reasm_fails || !base.udp || !end.udp;
  return h;
}

std::optional<std::set<std::pair<LocatorKind, uint32_t>>> own_udp_ports(const HostSample & s)
{
  if (!s.udp || !s.own_inodes) {return std::nullopt;}
  std::set<std::pair<LocatorKind, uint32_t>> out;
  const auto add = [&](const std::vector<UdpSocket> & sockets, LocatorKind kind) {
      for (const auto & socket : sockets) {
        if (s.own_inodes->count(socket.inode) > 0) {out.emplace(kind, socket.port);}
      }
    };
  add(*s.udp, LocatorKind::UDPv4);
  if (s.udp6) {add(*s.udp6, LocatorKind::UDPv6);}
  return out;
}

bool udp_ports_hidden(const Endpoint & e)
{
  return e.same_host_locators_filtered &&
         std::none_of(e.unicast.begin(), e.unicast.end(), is_udp);
}

void attribute_overflows(
  HostCounters & host, const HostSample & base, const HostSample & end,
  const std::vector<HostParticipant> & participants,
  const std::set<std::string> & local_addresses)
{
  using Port = std::pair<LocatorKind, uint32_t>;
  std::map<Port, std::set<std::string>> announced_by;
  for (const auto & p : participants) {
    if (!p.same_host) {continue;}
    for (const auto & l : p.unicast) {
      if (is_udp(l)) {announced_by[{l.kind, l.port}].insert(p.guid_prefix);}
    }
  }
  // With nothing but loopback an address proves nothing: every namespace has that one.
  const bool addressed = std::any_of(
    local_addresses.begin(), local_addresses.end(),
    [](const std::string & a) {return !is_loopback(a);});
  const auto other_v4 = other_drops(base, end, "Udp.");
  const auto other_v6 = other_drops(base, end, "Udp6");

  for (const auto & p : participants) {
    if (!p.same_host) {
      ++host.other_host_participants;
      continue;
    }
    std::set<Port> ports;
    bool local = addressed && base.own_inodes && end.own_inodes;
    for (const auto & l : p.unicast) {
      if (!is_udp(l)) {continue;}
      ports.insert({l.kind, l.port});
      local = local && (is_loopback(l.address) || local_addresses.count(l.address) > 0);
    }
    if (!local || ports.empty()) {
      ++host.participants_unchecked;
      continue;
    }
    bool checked = !p.ports_hidden;
    for (const auto & port : ports) {
      const bool v6 = port.first == LocatorKind::UDPv6;
      const UdpSocket * a = only_socket(v6 ? base.udp6 : base.udp, port.second);
      const UdpSocket * b = only_socket(v6 ? end.udp6 : end.udp, port.second);
      // a dual-stack socket also drops IPv4 datagrams
      const bool bounded = other_v4 && (!v6 || other_v6);
      if (!bounded || announced_by[port].size() != 1 || a == nullptr || b == nullptr ||
        a->inode != b->inode || base.own_inodes->count(a->inode) > 0 ||
        end.own_inodes->count(b->inode) > 0 || b->drops < a->drops)
      {
        checked = false;
        continue;
      }
      const uint64_t drops = b->drops - a->drops;
      const uint64_t other = *other_v4 + (v6 ? *other_v6 : 0);
      if (drops > other) {
        HostCounters::Overflow o;
        o.guid_prefix = p.guid_prefix;
        o.nodes.assign(p.nodes.begin(), p.nodes.end());
        o.kind = port.first;
        o.port = port.second;
        o.drops = drops - other;
        host.overflows.push_back(std::move(o));
      } else if (drops > 0) {
        checked = false;   // dropped, but not provably for a full buffer
      }
    }
    ++(checked ? host.participants_checked : host.participants_unchecked);
  }
}

namespace
{

/// A request the kernel caps: above a known maximum. 0 asks for the kernel's default.
bool capped(const std::optional<uint64_t> & request, const std::optional<uint64_t> & max)
{
  return request && max && *request > 0 && *request > *max;
}

}  // namespace

std::string profile_excess_text(const HostCounters & host)
{
  std::string out;
  if (!host.profile) {return out;}
  const auto add = [&out](
    const char * what, const std::optional<uint64_t> & request,
    const char * sysctl, const std::optional<uint64_t> & max) {
      if (!capped(request, max)) {return;}
      out += (out.empty() ? "" : ", ") + std::string(what) + " " + std::to_string(*request) +
        " > " + sysctl + " " + std::to_string(*max);
    };
  add("receive", host.profile->receive_buffer_bytes, "rmem_max", host.rmem_max);
  add("send", host.profile->send_buffer_bytes, "wmem_max", host.wmem_max);
  return out;
}

std::string whitelist_unknown_text(const HostCounters & host)
{
  std::string out;
  if (!host.profile || !host.profile->whitelist_unknown) {return out;}
  const auto total = host.profile->whitelist_entries;
  for (const auto & e : *host.profile->whitelist_unknown) {
    out += out.empty() ? "" : ", ";
    out += !e.address.empty() ? e.address : "entry " + std::to_string(e.position) +
      (total ? " of " + std::to_string(*total) : std::string());
  }
  return out;
}

std::optional<std::vector<LocalInterface>> local_interfaces()
{
  struct ifaddrs * ifs = nullptr;
  if (::getifaddrs(&ifs) != 0) {return std::nullopt;}
  std::vector<LocalInterface> out;
  for (auto * ifa = ifs; ifa != nullptr; ifa = ifa->ifa_next) {
    if (ifa->ifa_addr == nullptr) {continue;}
    const int family = ifa->ifa_addr->sa_family;
    if (family != AF_INET && family != AF_INET6) {continue;}
    LocalInterface i;
    i.name = ifa->ifa_name ? ifa->ifa_name : "";
    i.ipv6 = family == AF_INET6;
    i.running = (ifa->ifa_flags & IFF_RUNNING) != 0;
    i.up = (ifa->ifa_flags & IFF_UP) != 0;
    i.loopback = (ifa->ifa_flags & IFF_LOOPBACK) != 0;
    i.multicast = (ifa->ifa_flags & IFF_MULTICAST) != 0;
    // the text Fast DDS's IPFinder compares the whitelist with
    char buf[NI_MAXHOST] = {};
    const socklen_t len = i.ipv6 ? sizeof(struct sockaddr_in6) : sizeof(struct sockaddr_in);
    if (::getnameinfo(ifa->ifa_addr, len, buf, sizeof(buf), nullptr, 0, NI_NUMERICHOST) != 0) {
      continue;
    }
    i.address = buf;
    out.push_back(std::move(i));
  }
  ::freeifaddrs(ifs);
  return out;
}

namespace
{

/// Whether `text` is an IPv4 or IPv6 address, which may be printed; anything else is a name
/// (#252).
bool is_ip_address(const std::string & text)
{
  unsigned char bytes[sizeof(struct in6_addr)];
  return ::inet_pton(AF_INET, text.c_str(), bytes) == 1 ||
         ::inet_pton(AF_INET6, text.c_str(), bytes) == 1;
}

/// An IPv6 address up to its '%': UDPv6Transport::compare_ips of Fast DDS.
std::string without_scope(const std::string & address)
{
  return address.substr(0, address.find('%'));
}

}  // namespace

std::vector<ProfileLimits::WhitelistEntry> unknown_whitelist_entries(
  const std::vector<ProfileWhitelistEntry> & whitelist,
  const std::vector<LocalInterface> & interfaces, bool names)
{
  std::vector<ProfileLimits::WhitelistEntry> out;
  std::vector<ProfileWhitelistEntry> seen;
  size_t position = 0;
  for (const auto & w : whitelist) {
    if (std::find(seen.begin(), seen.end(), w) != seen.end()) {continue;}
    seen.push_back(w);
    ++position;
    const bool address = is_ip_address(w.entry);
    bool known = false;
    for (const auto & i : interfaces) {
      if (!i.running || i.ipv6 != w.ipv6) {continue;}
      known = (names && i.name == w.entry) ||
        (w.ipv6 ? without_scope(i.address) == without_scope(w.entry) : i.address == w.entry);
      if (known) {break;}
    }
    if (!known) {out.push_back({position, address ? w.entry : std::string()});}
  }
  return out;
}

uint64_t ip_fragments(uint64_t udp_payload, uint64_t mtu, bool ipv6)
{
  const uint64_t headers = ipv6 ? 40 + 8 : 20;   // IPv6 adds a fragment header to each
  const uint64_t datagram = udp_payload + 8;    // with its UDP header
  if (mtu < headers + 8) {return 0;}
  if (datagram + (ipv6 ? 40 : 20) <= mtu) {return 1;}
  // ip_fragment / ip6_fragment: a fragment but the last carries a multiple of 8 bytes
  const uint64_t per_fragment = (mtu - headers) & ~uint64_t{7};
  return (datagram + per_fragment - 1) / per_fragment;
}

std::optional<uint64_t> route_mtu(const Locator & destination)
{
  if (!is_udp(destination) || destination.address.empty()) {return std::nullopt;}
  struct addrinfo hints = {};
  hints.ai_family = destination.kind == LocatorKind::UDPv6 ? AF_INET6 : AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
  // the port does not change the route; 0 would be refused by some kernels
  const std::string port = std::to_string(destination.port ? destination.port : 7400);
  struct addrinfo * found = nullptr;
  if (::getaddrinfo(destination.address.c_str(), port.c_str(), &hints, &found) != 0) {
    return std::nullopt;
  }
  std::optional<uint64_t> out;
  const int fd = ::socket(found->ai_family, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  if (fd >= 0) {
    // connect() on a UDP socket only picks the route: nothing is sent. The kernel then has
    // the route's MTU (ip_sockglue.c IP_MTU, ipv6_sockglue.c IPV6_MTU: the dst's MTU).
    const bool v6 = found->ai_family == AF_INET6;
    const int level = v6 ? IPPROTO_IPV6 : IPPROTO_IP;
    const int option = v6 ? IPV6_MTU : IP_MTU;
    int mtu = 0;
    socklen_t length = sizeof(mtu);
    if (::connect(fd, found->ai_addr, found->ai_addrlen) == 0 &&
      ::getsockopt(fd, level, option, &mtu, &length) == 0 && mtu > 0)
    {
      out = static_cast<uint64_t>(mtu);
    }
    ::close(fd);
  }
  ::freeaddrinfo(found);
  return out;
}

namespace
{

bool is_multicast_address(const Locator & l)
{
  if (l.kind == LocatorKind::UDPv4) {
    const int first = std::atoi(l.address.c_str());
    return first >= 224 && first <= 239;
  }
  return l.address.rfind("ff", 0) == 0 || l.address.rfind("FF", 0) == 0;
}

}  // namespace

std::vector<HostCounters::Fragmentation> pair_fragmentation(
  const std::vector<TopicSummary> & topics, const FragmentationHost & host)
{
  std::vector<HostCounters::Fragmentation> out;
  for (const auto & t : topics) {
    for (const auto & p : t.pairs) {
      const Measurement & m = p.measured;
      // the kernel of another host fragments the datagrams of a writer there
      if (!p.writer || !p.reader || p.writer->host_id != host.host_id) {continue;}
      if (!m.data_count_available || m.data_submessages == 0) {continue;}
      double bytes = 0.0;
      std::vector<const Locator *> remote;
      for (const auto & ml : m.locators) {
        const Locator & l = ml.locator;
        // a local destination goes over loopback; a multicast one by a route not looked up
        if (!is_udp(l) || ml.packets == 0 || is_multicast_address(l) ||
          is_loopback(l.address) || host.local_addresses.count(l.address))
        {
          continue;
        }
        bytes += ml.bytes;
        remote.push_back(&l);
      }
      if (remote.empty()) {continue;}
      // DATA_COUNT counts one per DATA or DATA_FRAG submessage and destination locator, and
      // a datagram carries at least one: at most the bytes of one datagram. It counts the
      // locators of every reader, SHM and loopback ones too, which lowers it further.
      const auto sample = static_cast<uint64_t>(
        std::llround(bytes / static_cast<double>(m.data_submessages)));
      if (sample == 0) {continue;}
      std::optional<HostCounters::Fragmentation> row;
      for (const auto * l : remote) {
        const bool v6 = l->kind == LocatorKind::UDPv6;
        // RTPS_SENT counts every writer of the participant: a mean no datagram can have is
        // another writer's bytes, not this pair's
        if (sample > (v6 ? kMaxUdpPayloadV6 : kMaxUdpPayloadV4)) {continue;}
        const auto mtu = host.route_mtu ? host.route_mtu(*l) : std::nullopt;
        if (!mtu) {continue;}
        const uint64_t fragments = ip_fragments(sample, *mtu, v6);
        if (fragments < 2 || (row && row->ip_fragments >= fragments)) {continue;}
        row = HostCounters::Fragmentation{p.writer->guid, p.reader->guid, *mtu, sample, fragments};
      }
      if (row) {out.push_back(std::move(*row));}
    }
  }
  // a pair said twice keeps its most fragments
  std::sort(
    out.begin(), out.end(), [](const auto & a, const auto & b) {
      const auto left = std::tie(a.writer_guid, a.reader_guid, b.ip_fragments);
      const auto right = std::tie(b.writer_guid, b.reader_guid, a.ip_fragments);
      return left < right;
    });
  out.erase(
    std::unique(
      out.begin(), out.end(), [](const auto & a, const auto & b) {
        return a.writer_guid == b.writer_guid && a.reader_guid == b.reader_guid;
      }), out.end());
  return out;
}

std::string fragmentation_text(const HostCounters & host)
{
  if (!host.fragmentation) {return "";}
  size_t pairs = 0;
  const HostCounters::Fragmentation * most = nullptr;
  for (const auto & f : *host.fragmentation) {
    if (f.ip_fragments < kHeavyIpFragments) {continue;}
    ++pairs;
    if (!most || f.ip_fragments > most->ip_fragments) {most = &f;}
  }
  if (!most) {return "";}
  return std::to_string(pairs) + " pair(s), the most about " +
         std::to_string(most->sample_bytes) + " B in " + std::to_string(most->ip_fragments) +
         " IP fragments at MTU " + std::to_string(most->mtu);
}

bool relies_on_multicast(
  const std::string & observer_protocol,
  const std::function<std::string(const char *)> & env,
  int fastdds_major, int fastdds_minor, bool profile_finds_by_unicast)
{
  if (observer_protocol != "SIMPLE" || profile_finds_by_unicast) {return false;}
  const bool localhost_only = fastdds_major < 3 && env("ROS_LOCALHOST_ONLY") == "1";
  // Humble: rcl reads nothing else
  if (fastdds_major < 2 || (fastdds_major == 2 && fastdds_minor < 10)) {return !localhost_only;}
  if (localhost_only) {return false;}
  const std::string range = env("ROS_AUTOMATIC_DISCOVERY_RANGE");
  if (range == "SYSTEM_DEFAULT") {return true;}   // rmw adds no peer: Fast DDS's defaults
  // a value rcl does not know is LOCALHOST for it
  if (!range.empty() && range != "SUBNET") {return false;}
  // SUBNET, also when unset: named peers are found by unicast
  return env("ROS_STATIC_PEERS").find_first_not_of(';') == std::string::npos;
}

void set_multicast(HostCounters & host, const MulticastHost & here)
{
  host.multicast_interfaces.reset();
  host.multicast_unavailable = false;
  const auto interfaces = here.interfaces ? here.interfaces() : std::nullopt;
  if (!interfaces) {return;}
  // an interface has a row per address: counted once, by its name
  std::set<std::string> networked, carrying;
  for (const auto & i : *interfaces) {
    if (!i.up || !i.running || i.loopback) {continue;}
    networked.insert(i.name);
    if (i.multicast) {carrying.insert(i.name);}
  }
  host.multicast_interfaces = carrying.size();
  host.multicast_unavailable = here.relies_on_multicast && host.other_host_participants == 0 &&
    !networked.empty() && carrying.empty();
}

std::optional<bool> is_wireless_interface(const std::string & name, const std::string & root)
{
  if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos) {
    return std::nullopt;
  }
  const std::string dir = root + "/sys/class/net/" + name;
  struct stat st;
  if (::stat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {return std::nullopt;}
  for (const char * mark : {"/wireless", "/phy80211"}) {
    if (::lstat((dir + mark).c_str(), &st) == 0) {return true;}
    if (errno != ENOENT) {return std::nullopt;}
  }
  return false;
}

std::optional<DiscoveryLoadInputs::Wireless> wireless_sockets(
  const HostSample & sample, const WirelessHost & here)
{
  if (!here.interfaces || !here.wireless || !sample.udp || !sample.own_inodes) {
    return std::nullopt;
  }
  const auto interfaces = here.interfaces();
  if (!interfaces) {return std::nullopt;}
  DiscoveryLoadInputs::Wireless out;
  std::set<std::string> wireless, wireless6;
  std::set<std::string> wireless_names, wireless6_names;   // without an alias suffix
  bool ipv6_known = true;
  for (const auto & i : *interfaces) {
    // an IPv6 address may carry its scope, "fe80::1%wlan0"; a locator and udp6 do not
    const std::string address = i.ipv6 ? without_scope(i.address) : i.address;
    (i.ipv6 ? out.local_addresses6 : out.local_addresses).insert(address);
    if (!i.up || !i.running || i.loopback || !i.multicast) {continue;}
    // an IPv4 alias has the label "wlan0:1", and /sys has the interface only: "wlan0"
    const std::string name = i.name.substr(0, i.name.find(':'));
    const auto is = here.wireless(name);
    // unknown: nothing is said about any of them; of an IPv6 address (a veth with a
    // link-local address only, gone before /sys was read) nothing of IPv6, and IPv4 as before
    if (!is && !i.ipv6) {return std::nullopt;}
    if (!is) {
      ipv6_known = false;
      continue;
    }
    if (*is) {
      (i.ipv6 ? wireless6 : wireless).insert(address);
      (i.ipv6 ? wireless6_names : wireless_names).insert(name);
    }
  }
  const auto is_group = [](const std::string & address) {   // 224.0.0.0/4
      in_addr in{};
      return ::inet_pton(AF_INET, address.c_str(), &in) == 1 &&
             (ntohl(in.s_addr) >> 28) == 0xEU;
    };
  const auto is_group6 = [](const std::string & address) {   // ff00::/8
      in6_addr in{};
      return ::inet_pton(AF_INET6, address.c_str(), &in) == 1 && in.s6_addr[0] == 0xff;
    };
  // The veto on a socket bound to every address: the table of the family was read and
  // parsed, has every wireless interface, and none of them has joined the group of SPDP.
  // By the address: "ff1e::ffff:efff:1" may be written otherwise.
  const auto vetoed = [](
    const std::optional<MulticastMemberships> & table, const std::set<std::string> & names,
    int family, const char * spdp_group) {
      if (!table) {return false;}
      in6_addr want{};
      if (::inet_pton(family, spdp_group, &want) != 1) {return false;}
      for (const auto & name : names) {
        const auto it = table->find(name);
        if (it == table->end()) {return false;}
        for (const auto & joined : it->second) {
          in6_addr have{};
          if (::inet_pton(family, joined.c_str(), &have) == 1 &&
            std::memcmp(&have, &want, sizeof(have)) == 0)
          {
            return false;
          }
        }
      }
      return true;
    };
  const auto add = [&](
    const std::vector<UdpSocket> & sockets, const std::set<std::string> & bound,
    const std::string & any_address, const std::function<bool(const std::string &)> & group,
    bool any_vetoed, std::set<uint32_t> & udp_ports, std::set<uint32_t> & multicast_ports) {
      for (const auto & socket : sockets) {
        // the tool's own sockets are left out: Fast DDS binds a unicast port without address
        // reuse, so a participant of this namespace never has its port in a socket of the tool's,
        // and one announced on a port only the tool holds is not in this namespace
        if (sample.own_inodes->count(socket.inode) > 0) {continue;}
        const bool any = socket.local == any_address;
        if (any || bound.count(socket.local) > 0) {
          udp_ports.insert(socket.port);
        }
        if ((any && !any_vetoed) || group(socket.local)) {
          multicast_ports.insert(socket.port);
        }
      }
    };
  if (!wireless.empty()) {
    add(
      *sample.udp, wireless, "0.0.0.0", is_group,
      vetoed(sample.igmp, wireless_names, AF_INET, "239.255.0.1"), out.udp_ports,
      out.multicast_ports);
  }
  // a missing /proc/net/udp6 is no IPv6 here
  if (ipv6_known && !wireless6.empty() && sample.udp6) {
    add(
      *sample.udp6, wireless6, "::", is_group6,
      vetoed(sample.igmp6, wireless6_names, AF_INET6, "ff1e::ffff:efff:1"), out.udp6_ports,
      out.multicast6_ports);
  }
  return out;
}

std::string multicast_text(const HostCounters & host)
{
  const bool said = std::find(
    host.warnings.begin(), host.warnings.end(), "multicast-unavailable") != host.warnings.end();
  return said ? std::to_string(host.multicast_interfaces.value_or(0)) : "";
}

void set_host_warnings(HostCounters & host)
{
  host.warnings.clear();
  if (!host.overflows.empty()) {host.warnings.push_back("udp-receive-buffer-overflow");}
  if (!profile_excess_text(host).empty()) {host.warnings.push_back("socket-buffer-too-small");}
  if (!whitelist_unknown_text(host).empty()) {
    host.warnings.push_back("interface-whitelist-unknown");
  }
  if (!fragmentation_text(host).empty()) {host.warnings.push_back("udp-fragmentation-heavy");}
  if (host.multicast_unavailable) {host.warnings.push_back("multicast-unavailable");}
  if (host.ip.reasm_fails.value_or(0) > 0 || host.ip6.reasm_fails.value_or(0) > 0) {
    host.warnings.push_back("ip-reassembly-failed");
  }
  if (host.unreadable) {host.warnings.push_back("host-counters-unreadable");}
}

std::optional<OverflowDetail> overflow_detail(
  const std::string & code, const HostCounters & host)
{
  if (code != "udp-receive-buffer-overflow") {return std::nullopt;}
  return OverflowDetail{host.overflows, host.window_s};
}

std::string overflow_text(const HostCounters::Overflow & overflow)
{
  std::string who;
  for (const auto & node : overflow.nodes) {
    who += (who.empty() ? "" : ", ") + node;
  }
  if (who.empty()) {who = "participant " + overflow.guid_prefix;}
  return who + " lost at least " + std::to_string(overflow.drops) + " datagram(s) on " +
         to_string(overflow.kind) + " port " + std::to_string(overflow.port);
}

std::string overflow_text(const HostCounters::Overflow & overflow, double window_s)
{
  char window[64];
  std::snprintf(window, sizeof(window), " (over %.1f s)", window_s);
  return overflow_text(overflow) + window;
}

void HostWindow::start(HostSample sample)
{
  samples_.clear();
  samples_.push_back(std::move(sample));
}

HostSample HostWindow::baseline(const HostSample & now)
{
  const auto old_enough = [&now](const HostSample & s) {
      return std::chrono::duration<double>(now.at - s.at).count() >= kHostWindowSeconds;
    };
  while (samples_.size() > 1 && old_enough(samples_[1])) {
    samples_.pop_front();
  }
  HostSample base = samples_.empty() ? now : samples_.front();
  samples_.push_back(now);
  return base;
}

}  // namespace fastdds_transport_viz

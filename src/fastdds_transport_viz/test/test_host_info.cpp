// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The kernel counters of the tool's network namespace (#252), over a fake /proc: nothing here
// depends on the counters of the machine the test runs on.

#include <gtest/gtest.h>

#include <arpa/inet.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/host_info.hpp"
#include "fastdds_transport_viz/parse_json.hpp"
#include "fastdds_transport_viz/render.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{

const char kSnmp[] =
  "Ip: Forwarding ReasmReqds ReasmOKs ReasmFails FragOKs FragFails FragCreates\n"
  "Ip: 1 40 18 2 0 0 7\n"
  "Tcp: RtoAlgorithm MaxConn\n"
  "Tcp: 1 -1\n"
  "Udp: InDatagrams NoPorts InErrors OutDatagrams RcvbufErrors SndbufErrors InCsumErrors\n"
  "Udp: 1144 0 12 1110 11 3 1\n";
const char kSnmp6[] =
  "Ip6ReasmReqds                   \t5\n"
  "Ip6ReasmFails                   \t0\n"
  "Ip6FragCreates                  \t0\n"
  "Udp6InErrors                    \t0\n"
  "Udp6RcvbufErrors                \t0\n"
  "Udp6SndbufErrors                \t0\n";
const char kUdp[] =
  "   sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout "
  "inode ref pointer drops            \n"
  " 1118: 020011AC:C215 00000000:0000 07 00000000:00000000 00:00000000 00000000  1000        0 "
  "18343668 2 0000000000000000 0      \n"
  " 8000: 00000000:1CF7 00000000:0000 07 00000000:00000000 00:00000000 00000000  1000        0 "
  "18343682 2 0000000000000000 1290   \n";

bool has(const std::vector<std::string> & v, const std::string & s)
{
  return std::find(v.begin(), v.end(), s) != v.end();
}

class FakeProc : public ::testing::Test
{
protected:
  void SetUp() override
  {
    char tmpl[] = "/tmp/ftv_proc_XXXXXX";
    ASSERT_NE(::mkdtemp(tmpl), nullptr);
    root = tmpl;
    for (const char * d : {"/proc", "/proc/net", "/proc/self", "/proc/self/fd", "/proc/sys",
        "/proc/sys/net", "/proc/sys/net/core"})
    {
      ASSERT_EQ(::mkdir((root + d).c_str(), 0700), 0);
      dirs.push_back(root + d);
    }
    write("/proc/net/snmp", kSnmp);
    write("/proc/net/snmp6", kSnmp6);
    write("/proc/net/udp", kUdp);
    write("/proc/net/udp6", kUdp);
    write("/proc/sys/net/core/rmem_max", "212992\n");
    ASSERT_EQ(::symlink("socket:[77]", (root + "/proc/self/fd/3").c_str()), 0);
    ASSERT_EQ(::symlink("/dev/null", (root + "/proc/self/fd/0").c_str()), 0);
    files.insert({root + "/proc/self/fd/3", root + "/proc/self/fd/0"});
  }
  void TearDown() override
  {
    for (const auto & f : files) {
      ::unlink(f.c_str());
    }
    for (auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
      ::rmdir(it->c_str());
    }
    ::rmdir(root.c_str());
  }
  void write(const std::string & path, const std::string & text)
  {
    std::ofstream(root + path) << text;
    files.insert(root + path);
  }
  void remove(const std::string & path) {::unlink((root + path).c_str());}

  std::string root;
  std::vector<std::string> dirs;
  std::set<std::string> files;
};

/// A sample without files: one socket on each of two ports.
HostSample sample(
  double at, uint64_t drops, uint64_t rcvbuf_errors, uint64_t in_errors)
{
  HostSample s;
  s.at += std::chrono::milliseconds(static_cast<int64_t>(at * 1000));
  s.before = {{"Udp.InErrors", in_errors}, {"Udp.RcvbufErrors", rcvbuf_errors},
    {"Udp.SndbufErrors", 0}, {"Ip.ReasmReqds", 0}, {"Ip.ReasmFails", 0}, {"Ip.FragCreates", 0},
    {"Udp6InErrors", 0}, {"Udp6RcvbufErrors", 0}};
  s.after = s.before;
  s.udp = std::vector<UdpSocket>{{7410, 1, 0, ""}, {7411, 2, drops, ""}};
  s.udp6 = std::vector<UdpSocket>{};
  s.own_inodes = std::set<uint64_t>{};
  return s;
}

HostParticipant participant()
{
  HostParticipant p;
  p.guid_prefix = "P1";
  p.same_host = true;
  p.nodes = {"/slow"};
  p.unicast = {
    {LocatorKind::UDPv4, "127.0.0.1", 7410}, {LocatorKind::UDPv4, "127.0.0.1", 7411},
    {LocatorKind::SHM, "", 7411}};
  return p;
}

const std::set<std::string> kLocal{"127.0.0.1", "172.17.0.2", "::1"};

HostCounters attribute(
  const HostSample & base, const HostSample & end,
  const std::vector<HostParticipant> & participants = {participant()},
  const std::set<std::string> & local = kLocal)
{
  auto h = host_delta(base, end);
  attribute_overflows(h, base, end, participants, local);
  set_host_warnings(h);
  return h;
}

/// Nothing is said about the one participant.
void expect_unchecked(const HostCounters & h)
{
  EXPECT_TRUE(h.overflows.empty());
  EXPECT_EQ(h.participants_checked, 0u);
  EXPECT_EQ(h.participants_unchecked, 1u);
  EXPECT_FALSE(has(h.warnings, "udp-receive-buffer-overflow"));
}

}  // namespace

TEST_F(FakeProc, ReadsEveryFile)
{
  const auto s = sample_host(root);
  EXPECT_EQ(s.before.at("Udp.RcvbufErrors"), 11u);
  EXPECT_EQ(s.before.at("Udp.InErrors"), 12u);
  EXPECT_EQ(s.after.at("Ip.ReasmFails"), 2u);
  EXPECT_EQ(s.after.at("Ip6ReasmReqds"), 5u);
  EXPECT_EQ(s.before.count("Tcp.MaxConn"), 0u);   // -1 is not a count
  ASSERT_TRUE(s.udp);
  ASSERT_EQ(s.udp->size(), 2u);
  EXPECT_EQ((*s.udp)[1].port, 7415u);
  EXPECT_EQ((*s.udp)[1].inode, 18343682u);
  EXPECT_EQ((*s.udp)[1].drops, 1290u);
  // the address a socket is bound to, as the kernel prints its bytes (#253)
  EXPECT_EQ((*s.udp)[0].local, "172.17.0.2");
  EXPECT_EQ((*s.udp)[1].local, "0.0.0.0");
  ASSERT_TRUE(s.udp6);
  ASSERT_TRUE(s.own_inodes);
  EXPECT_EQ(*s.own_inodes, std::set<uint64_t>{77});
  EXPECT_EQ(s.rmem_max, 212992u);
  EXPECT_FALSE(s.rmem_default);   // absent here: not 0
}

TEST_F(FakeProc, ReadsTheGroupsOfEachInterface)   // #387
{
  // absent (no IPv6, or no multicast in the kernel): unset
  auto s = sample_host(root);
  EXPECT_FALSE(s.igmp);
  EXPECT_FALSE(s.igmp6);
  write("/proc/net/igmp", "Idx\tDevice    : Count Querier\tGroup    Users Timer\tReporter\n");
  write(
    "/proc/net/igmp6", "3    wlan0           ff1e0000000000000000ffffefff0001     1 00000004 0\n");
  s = sample_host(root);
  EXPECT_EQ(s.igmp, MulticastMemberships{});
  EXPECT_EQ(s.igmp6, (MulticastMemberships{{"wlan0", {"ff1e::ffff:efff:1"}}}));
  // a line that cannot be parsed: unset
  write("/proc/net/igmp6", "3    wlan0\n");
  EXPECT_FALSE(sample_host(root).igmp6);
}

TEST_F(FakeProc, CountsTheChangeAndWarnsOnlyForAFailedReassembly)
{
  const auto base = sample_host(root);
  auto h = attribute(base, sample_host(root), {});
  EXPECT_EQ(h.udp.rcvbuf_errors, 0u);
  EXPECT_EQ(h.ip.reasm_fails, 0u);
  EXPECT_EQ(h.ip6.reasm_fails, 0u);
  EXPECT_TRUE(h.warnings.empty());

  std::string snmp = kSnmp;
  snmp.replace(snmp.find("Udp: 1144 0 12 1110 11 3"), 24, "Udp: 1144 0 32 1110 31 5");
  write("/proc/net/snmp", snmp);
  h = attribute(base, sample_host(root), {});
  EXPECT_EQ(h.udp.rcvbuf_errors, 20u);
  EXPECT_EQ(h.udp.sndbuf_errors, 2u);
  EXPECT_EQ(h.udp6.rcvbuf_errors, 0u);
  // the drops of the whole namespace, any program: a figure, no warning
  EXPECT_TRUE(h.warnings.empty());

  snmp.replace(snmp.find("Ip: 1 40 18 2"), 13, "Ip: 1 44 18 4");
  write("/proc/net/snmp", snmp);
  h = attribute(base, sample_host(root), {});
  EXPECT_EQ(h.ip.reasm_reqds, 4u);
  EXPECT_EQ(h.ip.reasm_fails, 2u);
  EXPECT_EQ(h.warnings, std::vector<std::string>{"ip-reassembly-failed"});

  std::string snmp6 = kSnmp6;
  snmp6.replace(
    snmp6.find("Ip6ReasmFails                   \t0"), 34,
    "Ip6ReasmFails                   \t3");
  write("/proc/net/snmp", kSnmp);
  write("/proc/net/snmp6", snmp6);
  h = attribute(base, sample_host(root), {});
  EXPECT_EQ(h.ip6.reasm_fails, 3u);
  EXPECT_EQ(h.warnings, std::vector<std::string>{"ip-reassembly-failed"});
}

TEST_F(FakeProc, WhatCannotBeReadIsUnknown)
{
  const auto full = sample_host(root);
  // no IPv6 here: unknown, but nothing is wrong
  remove("/proc/net/snmp6");
  remove("/proc/net/udp6");
  auto h = attribute(sample_host(root), sample_host(root), {});
  EXPECT_FALSE(h.udp6.rcvbuf_errors);
  EXPECT_FALSE(h.ip6.reasm_fails);
  EXPECT_EQ(h.udp.rcvbuf_errors, 0u);
  EXPECT_TRUE(h.warnings.empty());

  // a column that is not there
  std::string snmp = kSnmp;
  snmp.replace(snmp.find("RcvbufErrors"), 12, "RcvbufOthers");
  write("/proc/net/snmp", snmp);
  h = attribute(full, sample_host(root), {});
  EXPECT_FALSE(h.udp.rcvbuf_errors);
  EXPECT_EQ(h.udp.sndbuf_errors, 0u);
  EXPECT_EQ(h.warnings, std::vector<std::string>{"host-counters-unreadable"});

  remove("/proc/net/snmp");
  h = attribute(full, sample_host(root), {});
  EXPECT_FALSE(h.udp.rcvbuf_errors);
  EXPECT_FALSE(h.ip.reasm_fails);
  EXPECT_EQ(h.warnings, std::vector<std::string>{"host-counters-unreadable"});

  write("/proc/net/snmp", kSnmp);
  remove("/proc/net/udp");
  EXPECT_FALSE(sample_host(root).udp);
  h = attribute(full, sample_host(root), {});
  EXPECT_EQ(h.udp.rcvbuf_errors, 0u);
  EXPECT_EQ(h.warnings, std::vector<std::string>{"host-counters-unreadable"});
}

TEST_F(FakeProc, AReadErrorIsUnknown)
{
  const auto full = sample_host(root);
  // a directory opens, then every read of it fails
  for (const char * f : {"/proc/net/udp", "/proc/net/udp6", "/proc/net/snmp", "/proc/net/snmp6",
      "/proc/sys/net/core/rmem_max"})
  {
    remove(f);
    ASSERT_EQ(::mkdir((root + f).c_str(), 0700), 0);
    dirs.push_back(root + f);
  }
  const auto s = sample_host(root);
  EXPECT_FALSE(s.udp);
  EXPECT_FALSE(s.udp6);
  EXPECT_TRUE(s.before.empty());
  EXPECT_FALSE(s.rmem_max);
  EXPECT_EQ(
    attribute(full, s, {}).warnings, std::vector<std::string>{"host-counters-unreadable"});
}

TEST_F(FakeProc, AFileLongerThanOneReadIsWhole)
{
  std::string table = kUdp;
  for (int i = 0; i < 200; ++i) {
    table += " 1: 00000000:1CF8 00000000:0000 07 0:0 0:0 0 0 0 " + std::to_string(1000 + i) +
      " 2 0 0\n";
  }
  write("/proc/net/udp", table);
  const auto s = sample_host(root);
  ASSERT_TRUE(s.udp);
  ASSERT_EQ(s.udp->size(), 202u);
  EXPECT_EQ(s.udp->back().inode, 1199u);
}

TEST(HostParsers, DamagedTablesAreUnknown)
{
  EXPECT_FALSE(parse_udp_sockets(""));
  EXPECT_FALSE(parse_udp_sockets("  sl  local_address rem_address st\n"));   // no drops column
  const std::string table = kUdp;
  EXPECT_FALSE(parse_udp_sockets(table + " 1: 00000000:1CF7 short\n"));
  std::string bad = table;
  bad.replace(bad.find("1290"), 4, "-290");
  EXPECT_FALSE(parse_udp_sockets(bad));
  bad = table;
  bad.replace(bad.find(":1CF7"), 5, ":1CFX");
  EXPECT_FALSE(parse_udp_sockets(bad));
  EXPECT_TRUE(parse_snmp("Udp: RcvbufErrors InErrors\nUdp: 1\n").empty());
  EXPECT_TRUE(parse_snmp("Udp: RcvbufErrors\nIp: 1\n").empty());
  EXPECT_TRUE(parse_snmp6("Udp6RcvbufErrors many\n").empty());
}

TEST(HostParsers, TheAddressOfAnIpv6Socket)   // #387
{
  // /proc/net/udp6 prints the 4 32-bit words of the address, each as the value of its bytes
  // on this host (little-endian here): ::, ::1, ff1e::ffff:efff:1, 2001:db8::7
  const std::string table =
    "  sl  local_address                         remote_address                        st "
    "tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode ref pointer drops\n"
    "  1: 00000000000000000000000000000000:1CE8 00000000000000000000000000000000:0000 07 "
    "00000000:00000000 00:00000000 00000000  1000        0 101 2 0000000000000000 0\n"
    "  2: 00000000000000000000000001000000:1CF2 00000000000000000000000000000000:0000 07 "
    "00000000:00000000 00:00000000 00000000  1000        0 102 2 0000000000000000 0\n"
    "  3: 00001EFF00000000FFFF00000100FFEF:1CE8 00000000000000000000000000000000:0000 07 "
    "00000000:00000000 00:00000000 00000000  1000        0 103 2 0000000000000000 0\n"
    "  4: B80D0120000000000000000007000000:1CF4 00000000000000000000000000000000:0000 07 "
    "00000000:00000000 00:00000000 00000000  1000        0 104 2 0000000000000000 3\n";
  const auto sockets = parse_udp_sockets(table);
  ASSERT_TRUE(sockets);
  ASSERT_EQ(sockets->size(), 4u);
  const uint32_t one = 1;
  if (reinterpret_cast<const unsigned char *>(&one)[0] == 1) {   // the kernel's byte order
    EXPECT_EQ((*sockets)[0].local, "::");
    EXPECT_EQ((*sockets)[1].local, "::1");
    EXPECT_EQ((*sockets)[2].local, "ff1e::ffff:efff:1");
    EXPECT_EQ((*sockets)[3].local, "2001:db8::7");
  }
  EXPECT_EQ((*sockets)[1].port, 7410u);
  EXPECT_EQ((*sockets)[3].drops, 3u);
  // an address that is no hex is no address, and the row is still read
  std::string bad = table;
  bad.replace(bad.find("B80D0120"), 8, "B80D012X");
  const auto read = parse_udp_sockets(bad);
  ASSERT_TRUE(read);
  EXPECT_EQ((*read)[3].local, "");
  EXPECT_EQ((*read)[3].port, 7412u);
}

TEST(HostDelta, ABackwardsCounterIsUnknown)
{
  const auto base = sample(0, 0, 10, 10);
  const auto end = sample(5, 0, 4, 10);
  const auto h = attribute(base, end);
  EXPECT_DOUBLE_EQ(h.window_s, 5.0);
  EXPECT_FALSE(h.udp.rcvbuf_errors);
  EXPECT_TRUE(has(h.warnings, "host-counters-unreadable"));
  EXPECT_EQ(h.participants_unchecked, 1u);

  // another counter than the two the tool needs
  auto high = base;
  high.before["Udp.SndbufErrors"] = 3;
  const auto sndbuf = attribute(high, sample(5, 0, 10, 10));
  EXPECT_FALSE(sndbuf.udp.sndbuf_errors);
  EXPECT_EQ(sndbuf.udp.rcvbuf_errors, 0u);
  EXPECT_TRUE(has(sndbuf.warnings, "host-counters-unreadable"));
}

TEST(HostDelta, ABackwardsIPv6CounterIsShownAsUnknown)
{
  Snapshot snap;
  auto base = sample(0, 0, 10, 10);
  const auto end = sample(5, 0, 10, 10);
  snap.host = attribute(base, end);
  // no Udp6SndbufErrors at all: no IPv6, nothing to say
  auto out = render_table(snap, RenderOptions{});
  EXPECT_NE(out.find("drops 0 (IPv6 0), send-buffer errors 0, "), std::string::npos) << out;

  base.before["Udp6RcvbufErrors"] = 3;
  snap.host = attribute(base, end);
  EXPECT_EQ(snap.host.warnings, std::vector<std::string>{"host-counters-unreadable"});
  out = render_table(snap, RenderOptions{});
  EXPECT_NE(out.find("UDP receive-buffer drops 0 (IPv6 n/a), "), std::string::npos) << out;
  // the same of the saved document
  EXPECT_EQ(render_table(parse_json(render_json(snap, RenderOptions{})), RenderOptions{}), out);
}

TEST(HostDelta, TheCounterWindowEnclosesTheSockets)
{
  auto base = sample(0, 0, 10, 10);
  auto end = sample(5, 0, 10, 10);
  base.after["Udp.RcvbufErrors"] = 12;
  end.after["Udp.RcvbufErrors"] = 15;
  EXPECT_EQ(host_delta(base, end).udp.rcvbuf_errors, 5u);
}

TEST(HostOverflow, IsLaidToTheOneParticipantOfTheSocket)
{
  const auto h = attribute(sample(0, 5, 5, 5), sample(5, 105, 105, 105));
  ASSERT_EQ(h.overflows.size(), 1u);
  EXPECT_EQ(h.overflows[0].guid_prefix, "P1");
  EXPECT_EQ(h.overflows[0].nodes, std::vector<std::string>{"/slow"});
  EXPECT_EQ(h.overflows[0].kind, LocatorKind::UDPv4);
  EXPECT_EQ(h.overflows[0].port, 7411u);
  EXPECT_EQ(h.overflows[0].drops, 100u);
  EXPECT_EQ(h.participants_checked, 1u);
  EXPECT_EQ(h.warnings, std::vector<std::string>{"udp-receive-buffer-overflow"});
}

TEST(HostOverflow, NoDropsIsCheckedAndSilent)
{
  // the drops are older than the window; another program's socket overflowed in it
  const auto h = attribute(sample(0, 100, 100, 100), sample(5, 100, 900, 900));
  EXPECT_TRUE(h.overflows.empty());
  EXPECT_EQ(h.participants_checked, 1u);
  EXPECT_EQ(h.participants_unchecked, 0u);
  EXPECT_EQ(h.udp.rcvbuf_errors, 800u);
  EXPECT_TRUE(h.warnings.empty());
}

TEST(HostOverflow, OtherReasonsToDropAreSubtracted)
{
  // 30 of the namespace's errors were no overflow: at least 70 of the 100 drops were
  auto h = attribute(sample(0, 0, 0, 0), sample(5, 100, 70, 100));
  ASSERT_EQ(h.overflows.size(), 1u);
  EXPECT_EQ(h.overflows[0].drops, 70u);
  // all of them may have been checksum errors: neither an overflow nor proof of none
  expect_unchecked(attribute(sample(0, 0, 0, 0), sample(5, 100, 50, 150)));
  // ... and without the counter nothing can be subtracted
  auto base = sample(0, 0, 0, 0);
  base.before.erase("Udp.InErrors");
  expect_unchecked(attribute(base, sample(5, 100, 100, 100)));
}

TEST(HostOverflow, AnIPv6SocketSubtractsBothFamilies)
{
  auto p = participant();
  p.unicast = {{LocatorKind::UDPv6, "::1", 7411}};
  auto base = sample(0, 0, 0, 0);
  auto end = sample(5, 0, 0, 5);
  base.udp6 = std::vector<UdpSocket>{{7411, 9, 0, ""}};
  end.udp6 = std::vector<UdpSocket>{{7411, 9, 100, ""}};
  end.after["Udp6InErrors"] = 100;
  end.after["Udp6RcvbufErrors"] = 90;
  const auto h = attribute(base, end, {p});
  ASSERT_EQ(h.overflows.size(), 1u);
  EXPECT_EQ(h.overflows[0].kind, LocatorKind::UDPv6);
  EXPECT_EQ(h.overflows[0].drops, 85u);
  // a number no subtraction would use up: the missing counter alone decides
  end.udp6 = std::vector<UdpSocket>{{7411, 9, UINT64_MAX, ""}};
  end.after.erase("Udp6InErrors");
  expect_unchecked(attribute(base, end, {p}));
}

TEST(HostOverflow, WhatIsNotProvenIsNotChecked)
{
  const auto base = sample(0, 0, 0, 0);
  const auto end = sample(5, 100, 100, 100);

  auto p = participant();
  p.unicast = {{LocatorKind::SHM, "", 7411}};   // no UDP locator in sight (Fast DDS < 2.10)
  expect_unchecked(attribute(base, end, {p}));

  p = participant();
  p.unicast.push_back({LocatorKind::UDPv4, "10.0.0.9", 7411});   // an address not of here
  expect_unchecked(attribute(base, end, {p}));
  p.unicast.back().address = "172.17.0.2";
  EXPECT_EQ(attribute(base, end, {p}).overflows.size(), 1u);

  // nothing but loopback: 127.0.0.1 is every namespace's
  expect_unchecked(attribute(base, end, {participant()}, {"127.0.0.1", "::1"}));

  // two participants announce the port: one of them is in another namespace
  auto q = participant();
  q.guid_prefix = "P2";
  auto h = attribute(base, end, {participant(), q});
  EXPECT_TRUE(h.overflows.empty());
  EXPECT_EQ(h.participants_unchecked, 2u);

  auto changed = end;
  changed.udp = std::vector<UdpSocket>{{7410, 1, 0, ""}};   // no such socket here
  expect_unchecked(attribute(base, changed));
  // shared
  changed.udp = std::vector<UdpSocket>{{7410, 1, 0, ""}, {7411, 2, 100, ""}, {7411, 3, 0, ""}};
  expect_unchecked(attribute(base, changed));
  changed.udp = std::vector<UdpSocket>{{7410, 1, 0, ""}, {7411, 3, 0, ""}, {7411, 2, 100, ""}};
  expect_unchecked(attribute(base, changed));
  // another socket by now
  changed.udp = std::vector<UdpSocket>{{7410, 1, 0, ""}, {7411, 3, 100, ""}};
  expect_unchecked(attribute(base, changed));
  auto reset = base;
  reset.udp = std::vector<UdpSocket>{{7410, 1, 0, ""}, {7411, 2, 101, ""}};   // backwards
  expect_unchecked(attribute(reset, end));
  changed = end;
  changed.own_inodes = std::set<uint64_t>{2};   // the tool's own socket has that number here
  expect_unchecked(attribute(base, changed));
  auto own = base;
  own.own_inodes = std::set<uint64_t>{2};
  expect_unchecked(attribute(own, end));
  changed.own_inodes.reset();
  expect_unchecked(attribute(base, changed));
  changed = end;
  changed.udp.reset();
  expect_unchecked(attribute(base, changed));
}

TEST(HostOverflow, OneUnprovenSocketLeavesTheOthersFinding)
{
  auto base = sample(0, 0, 0, 0);
  auto end = sample(5, 100, 100, 100);
  (*end.udp)[0].inode = 99;   // 7410 is another socket by now; 7411 did overflow
  const auto h = attribute(base, end);
  ASSERT_EQ(h.overflows.size(), 1u);
  EXPECT_EQ(h.overflows[0].port, 7411u);
  EXPECT_EQ(h.participants_checked, 0u);
  EXPECT_EQ(h.participants_unchecked, 1u);
}

TEST(HostOverflow, AHiddenPortLeavesTheParticipantUnchecked)
{
  // Fast DDS < 2.10: discovery's ports are announced, the endpoints' UDP ports are not
  auto p = participant();
  p.ports_hidden = true;
  expect_unchecked(attribute(sample(0, 0, 0, 0), sample(5, 0, 0, 0), {p}));
  // what is announced and did overflow is still named
  const auto h = attribute(sample(0, 0, 0, 0), sample(5, 100, 100, 100), {p});
  EXPECT_EQ(h.overflows.size(), 1u);
  EXPECT_EQ(h.participants_checked, 0u);

  Endpoint e;
  e.unicast = {{LocatorKind::SHM, "", 7411}};
  EXPECT_FALSE(udp_ports_hidden(e));
  e.same_host_locators_filtered = true;
  EXPECT_TRUE(udp_ports_hidden(e));
  e.unicast.push_back({LocatorKind::UDPv4, "127.0.0.1", 7411});
  EXPECT_FALSE(udp_ports_hidden(e));
}

TEST(HostOverflow, AnotherHostIsOnlyCounted)
{
  auto p = participant();
  p.same_host = false;
  const auto h = attribute(sample(0, 0, 0, 0), sample(5, 100, 100, 100), {p});
  EXPECT_TRUE(h.overflows.empty());
  EXPECT_EQ(h.other_host_participants, 1u);
  EXPECT_EQ(h.participants_checked + h.participants_unchecked, 0u);
}

TEST(HostWindow, KeepsAboutTenSeconds)
{
  HostWindow w;
  w.start(sample(0, 0, 0, 0));
  const auto at = [&w](double t) {
      const auto now = sample(t, 0, 0, 0);
      return std::chrono::duration<double>(now.at - w.baseline(now).at).count();
    };
  EXPECT_DOUBLE_EQ(at(2), 2.0);    // all there is
  EXPECT_DOUBLE_EQ(at(4), 4.0);
  EXPECT_DOUBLE_EQ(at(4.1), 4.1);  // a key press does not shorten the window
  EXPECT_DOUBLE_EQ(at(11), 11.0);
  EXPECT_DOUBLE_EQ(at(13), 11.0);  // since 2
  EXPECT_DOUBLE_EQ(at(60), 47.0);  // --interval 47: since the last frame
}

namespace
{

Snapshot overflow_snapshot()
{
  Snapshot snap;
  snap.host = attribute(sample(0, 0, 0, 0), sample(5, 100, 100, 100));
  snap.host.rmem_max = 212992;
  snap.host.other_host_participants = 1;
  return snap;
}

}  // namespace

TEST(HostRender, Table)
{
  auto snap = overflow_snapshot();
  auto out = render_table(snap, RenderOptions{});
  EXPECT_NE(
    out.find(
      "host: this network namespace over 5.0 s: UDP receive-buffer drops 100 (IPv6 0), "
      "send-buffer errors 0, failed IP reassemblies 0 | net.core.rmem_max 212992 | "
      "sockets of 1 of 1 participant(s) checked; 1 on another host id: run the tool there\n"
      "  !udp-receive-buffer-overflow: /slow lost at least 100 datagram(s) on UDPv4 port 7411\n"),
    std::string::npos) << out;
  snap.host.overflows[0].nodes.clear();
  snap.host.rmem_max.reset();
  snap.host.udp.rcvbuf_errors.reset();
  snap.host.warnings.push_back("ip-reassembly-failed");
  snap.host.warnings.push_back("host-counters-unreadable");
  RenderOptions opt;
  opt.explain = true;
  out = render_table(snap, opt);
  EXPECT_NE(out.find("UDP receive-buffer drops n/a"), std::string::npos) << out;
  EXPECT_NE(out.find("net.core.rmem_max unreadable here"), std::string::npos);
  EXPECT_NE(out.find("!udp-receive-buffer-overflow: participant P1 lost"), std::string::npos);
  EXPECT_NE(out.find("!ip-reassembly-failed: may not be DDS traffic\n"), std::string::npos);
  EXPECT_NE(
    out.find("!host-counters-unreadable: n/a is unknown, not 0\n"), std::string::npos);
  EXPECT_NE(
    out.find("\n  ip-reassembly-failed\n      " + explain("ip-reassembly-failed")),
    std::string::npos);
  EXPECT_EQ(render_table(Snapshot{}, opt).find("host: "), std::string::npos);
}

TEST(HostRender, JsonRoundTrip)
{
  auto snap = overflow_snapshot();
  snap.host.warnings.push_back("host-counters-unreadable");
  snap.host.ip.reasm_fails = 3;
  const auto text = render_json(snap, RenderOptions{});
  EXPECT_NE(text.find("\"rcvbuf_errors\": 100"), std::string::npos) << text;
  EXPECT_NE(text.find("\"rmem_default\": null"), std::string::npos) << text;
  for (const auto & code : snap.host.warnings) {
    // explained in the document
    EXPECT_NE(text.find("\"" + code + "\": \"" + explain(code).substr(0, 20)), std::string::npos);
  }
  const auto parsed = parse_json(text);
  EXPECT_TRUE(parsed.host.present);
  EXPECT_FALSE(parsed.host.rmem_default);
  EXPECT_FALSE(parsed.host.udp6.sndbuf_errors);   // null stays unknown
  EXPECT_EQ(parsed.host.udp6.rcvbuf_errors, 0u);
  ASSERT_EQ(parsed.host.overflows.size(), 1u);
  EXPECT_EQ(parsed.host.overflows[0].drops, 100u);
  EXPECT_EQ(render_json(parsed, RenderOptions{}), text);

  // what is no count is an error, not another number
  const auto broken = [&text](const std::string & from, const std::string & to) {
      std::string bad = text;
      const auto at = bad.find(from);
      EXPECT_NE(at, std::string::npos) << from;
      return bad.replace(at, from.size(), to);
    };
  const std::pair<const char *, const char *> cases[] = {
    {"\"drops\": 100", "\"drops\": -1"}, {"\"drops\": 100", "\"drops\": 1.5"},
    {"\"drops\": 100", "\"drops\": 0"}, {"\"drops\": 100", "\"drops\": true"},
    {"\"drops\": 100", "\"dropped\": 100"},
    {"\"port\": 7411", "\"port\": -1"}, {"\"port\": 7411", "\"port\": 65536"},
    {"\"port\": 7411", "\"port\": 0"}, {"\"port\": 7411", "\"ports\": 7411"},
    {"\"kind\": \"UDPv4\"", "\"kind\": \"SHM\""},
    {"\"kind\": \"UDPv4\"", "\"sort\": \"UDPv4\""},
    {"\"guid_prefix\": \"P1\"", "\"prefix\": \"P1\""},
    {"\"overflows\": [", "\"overflows\": {}, \"x\": ["},
    {"\"rcvbuf_errors\": 100", "\"rcvbuf_errors\": -1"},
    {"\"rmem_max\": 212992", "\"rmem_max\": -1"},
    {"\"reasm_fails\": 3", "\"reasm_fails\": -3"},
    {"\"participants_checked\": 1", "\"participants_checked\": -1"},
    {"\"participants_checked\": 1", "\"participants_seen\": 1"},
    {"\"participants_unchecked\": 0", "\"participants_unchecked\": -1"},
    {"\"other_host_participants\": 1", "\"other_host_participants\": -1"},
    {"\"window_s\": 5.0", "\"window_s\": -5.0"},
  };
  for (const auto & c : cases) {
    EXPECT_THROW(parse_json(broken(c.first, c.second)), ParseError) << c.first << c.second;
  }

  // a document from before #252, or one without the object, says nothing
  const auto old = render_json(Snapshot{}, RenderOptions{});
  EXPECT_EQ(old.find("\"host\":"), std::string::npos);
  EXPECT_FALSE(parse_json(old).host.present);
}

TEST(HostDoctor, OnlyTheAttributedOverflowChangesTheExitCode)
{
  Snapshot snap;
  snap.host.warnings = {"ip-reassembly-failed", "host-counters-unreadable"};
  auto r = doctor_report(snap, false);
  EXPECT_EQ(r.problems.size(), 2u);
  EXPECT_EQ(r.exit_code(), 0);
  snap.host.warnings.push_back("udp-receive-buffer-overflow");
  r = doctor_report(snap, false);
  EXPECT_EQ(r.problems.size(), 3u);
  EXPECT_EQ(r.exit_code(), 1);
}

TEST(HostDoctor, NamesTheNodeThePortTheCountAndTheWindow)
{
  auto snap = overflow_snapshot();
  snap.shm.warnings = {"shm-stale-files"};
  auto two = snap.host.overflows[0];
  two.nodes = {"/a", "/b"};
  two.kind = LocatorKind::UDPv6;
  two.port = 7413;
  two.drops = 3;
  snap.host.overflows.push_back(two);
  const auto saved = parse_json(render_json(snap, RenderOptions{}));
  for (const Snapshot & s : std::vector<Snapshot>{snap, saved}) {
    const auto report = doctor_report(s, false);
    const auto text = render_doctor(report, 10, false);
    EXPECT_NE(
      text.find(
        "udp-receive-buffer-overflow  environment\n"
        "         /slow lost at least 100 datagram(s) on UDPv4 port 7411 (over 5.0 s)\n"
        "         /a, /b lost at least 3 datagram(s) on UDPv6 port 7413 (over 5.0 s)\n"
        "         fix: "), std::string::npos) << text;
    for (const auto & p : report.problems) {
      EXPECT_EQ(p.overflow.has_value(), p.code == "udp-receive-buffer-overflow") << p.code;
    }
  }
  EXPECT_EQ(
    render_doctor_json(doctor_report(saved, false)),
    render_doctor_json(doctor_report(snap, false)));

  snap.host.overflows.resize(1);
  snap.host.overflows[0].nodes.clear();
  EXPECT_NE(
    render_doctor(doctor_report(snap, false), 10, false).find(
      "\n         participant P1 lost at least 100 datagram(s) on UDPv4 port 7411 (over 5.0 s)\n"),
    std::string::npos);
  // a name off the wire need not be UTF-8
  snap.host.overflows[0].nodes = {"/\xff"};
  EXPECT_NO_THROW(render_doctor_json(doctor_report(snap, false)));
}

TEST(OwnUdpPorts, ThoseOfTheToolsSockets)   // #253
{
  HostSample s;
  EXPECT_FALSE(own_udp_ports(s));
  s.udp = std::vector<UdpSocket>{{7414, 1, 0, ""}, {7410, 2, 0, ""}};
  EXPECT_FALSE(own_udp_ports(s));   // whose they are is not known
  s.own_inodes = std::set<uint64_t>{1, 3};
  ASSERT_TRUE(own_udp_ports(s));
  using Ports = std::set<std::pair<LocatorKind, uint32_t>>;
  Ports expected;
  expected.emplace(LocatorKind::UDPv4, 7414);
  EXPECT_EQ(*own_udp_ports(s), expected);
  s.udp6 = std::vector<UdpSocket>{{7416, 3, 0, ""}, {7418, 4, 0, ""}};
  expected.emplace(LocatorKind::UDPv6, 7416);
  EXPECT_EQ(*own_udp_ports(s), expected);
}

namespace
{

/// A profile that asks only for socket buffers (#252).
ProfileLimits buffers(uint64_t receive, uint64_t send)
{
  ProfileLimits p;
  p.receive_buffer_bytes = receive;
  p.send_buffer_bytes = send;
  p.max_message_bytes = 65500;
  return p;
}

}  // namespace

TEST_F(FakeProc, AProfileAboveTheKernelsMaximumIsSaid)   // #252
{
  write("/proc/sys/net/core/rmem_max", "4194304\n");
  write("/proc/sys/net/core/wmem_max", "212992\n");
  const auto s = sample_host(root);
  auto h = host_delta(s, s);
  set_host_warnings(h);
  EXPECT_FALSE(has(h.warnings, "socket-buffer-too-small"));   // no profile, nothing to compare
  h.profile = buffers(8388608, 0);
  set_host_warnings(h);
  EXPECT_TRUE(has(h.warnings, "socket-buffer-too-small"));
  EXPECT_EQ(profile_excess_text(h), "receive 8388608 > rmem_max 4194304");
  h.profile = buffers(4194304, 212993);   // equal is granted, one byte more is not
  set_host_warnings(h);
  EXPECT_EQ(profile_excess_text(h), "send 212993 > wmem_max 212992");
  h.profile = buffers(8388608, 1048576);
  EXPECT_EQ(
    profile_excess_text(h), "receive 8388608 > rmem_max 4194304, send 1048576 > wmem_max 212992");
  h.profile = buffers(4194304, 212992);
  set_host_warnings(h);
  EXPECT_FALSE(has(h.warnings, "socket-buffer-too-small"));
}

TEST_F(FakeProc, AKernelDefaultOrAnUnknownMaximumIsNoFinding)   // #252
{
  remove("/proc/sys/net/core/rmem_max");
  files.erase(root + "/proc/sys/net/core/rmem_max");
  write("/proc/sys/net/core/wmem_max", "212992\n");
  const auto s = sample_host(root);
  auto h = host_delta(s, s);
  EXPECT_FALSE(h.rmem_max);
  h.profile = buffers(8388608, 0);   // rmem_max unknown; 0 takes the kernel's default
  set_host_warnings(h);
  EXPECT_FALSE(has(h.warnings, "socket-buffer-too-small"));
  EXPECT_EQ(profile_excess_text(h), "");
  h.profile = ProfileLimits{};   // a profile without UDP: nothing is requested
  set_host_warnings(h);
  EXPECT_FALSE(has(h.warnings, "socket-buffer-too-small"));
}

TEST(HostProfile, WarnsInDoctorAndRendersInTableAndJson)   // #252
{
  auto snap = overflow_snapshot();
  snap.host.rmem_max = 4194304;
  snap.host.wmem_max = 212992;
  snap.host.profile = buffers(8388608, 0);
  snap.host.profile->shm_segment_bytes = 524288;
  set_host_warnings(snap.host);
  ASSERT_TRUE(has(snap.host.warnings, "socket-buffer-too-small"));
  const auto out = render_table(snap, RenderOptions{});
  EXPECT_NE(
    out.find(
      "| net.core.rmem_max 4194304 | profile requests receive 8388608 > rmem_max 4194304 | "
      "sockets of "), std::string::npos) << out;
  EXPECT_NE(
    out.find("  !socket-buffer-too-small: the kernel caps the request, the sockets get less\n"),
    std::string::npos) << out;

  const auto text = render_json(snap, RenderOptions{});
  for (const char * field : {"\"max_message_bytes\": 65500", "\"receive_buffer_bytes\": 8388608",
      "\"send_buffer_bytes\": 0", "\"shm_segment_bytes\": 524288"})
  {
    EXPECT_NE(text.find(field), std::string::npos) << field << text;
  }
  const auto parsed = parse_json(text);
  ASSERT_TRUE(parsed.host.profile);
  EXPECT_EQ(*parsed.host.profile, *snap.host.profile);
  EXPECT_EQ(render_json(parsed, RenderOptions{}), text);
  EXPECT_EQ(render_table(parsed, RenderOptions{}), out);

  const auto report = doctor_report(parsed, false);
  EXPECT_EQ(report.exit_code(), 1);
  const auto doctor = render_doctor(report, 10, false);
  EXPECT_NE(doctor.find("socket-buffer-too-small      environment\n"), std::string::npos) << doctor;

  // without a profile: null, and nothing said
  snap.host.profile.reset();
  set_host_warnings(snap.host);
  const auto none = render_json(snap, RenderOptions{});
  EXPECT_NE(none.find("\"profile\": null"), std::string::npos) << none;
  EXPECT_FALSE(parse_json(none).host.profile);
  EXPECT_EQ(render_table(snap, RenderOptions{}).find("profile requests"), std::string::npos);
  // an unknown value stays unknown; what is no size is an error
  snap.host.profile = ProfileLimits{};
  const auto unknown = render_json(snap, RenderOptions{});
  EXPECT_FALSE(parse_json(unknown).host.profile->receive_buffer_bytes);
  for (const char * bad : {"\"profile\": 4", "\"profile\": {\"receive_buffer_bytes\": -1}",
      "\"profile\": {\"receive_buffer_bytes\": 1.5}"})
  {
    std::string broken = unknown;
    const auto at = broken.find("\"profile\": {");
    ASSERT_NE(at, std::string::npos);
    broken.replace(at, broken.find('}', at) + 1 - at, bad);
    EXPECT_THROW(parse_json(broken), ParseError) << bad;
  }
}

namespace
{

/// The addresses of a host with a loopback, an Ethernet with IPv4 and IPv6 and a Wi-Fi that is
/// down (not running) with its old address; an interface without an address has no row.
std::vector<LocalInterface> interfaces()
{
  return {{"lo", "127.0.0.1", false, true}, {"lo", "::1", true, true},
    {"eth0", "192.168.1.5", false, true}, {"eth0", "fe80::1%eth0", true, true},
    {"wlan0", "192.168.7.7", false, false}};
}

/// `entries` in the whitelist of a UDPv4 transport, or of a UDPv6 one.
std::vector<ProfileWhitelistEntry> v4(const std::vector<std::string> & entries, bool ipv6 = false)
{
  std::vector<ProfileWhitelistEntry> out;
  for (const auto & e : entries) {
    out.push_back({e, ipv6});
  }
  return out;
}
std::vector<ProfileWhitelistEntry> v6(const std::vector<std::string> & entries)
{
  return v4(entries, true);
}

using Entry = ProfileLimits::WhitelistEntry;

}  // namespace

TEST(Whitelist, AnEntryNoInterfaceHasIsUnknown)   // #252
{
  // an address of a running interface as getnameinfo writes it (IPv6 up to its '%', as
  // UDPv6Transport::compare_ips), or the name of one
  EXPECT_TRUE(
    unknown_whitelist_entries(v4({"192.168.1.5", "127.0.0.1", "eth0", "lo"}), interfaces(), true)
    .empty());
  EXPECT_TRUE(
    unknown_whitelist_entries(
      v6({"::1", "fe80::1", "fe80::1%eth0", "fe80::1%7", "eth0", "lo"}), interfaces(), true)
    .empty());
  // Fast DDS compares the text: another spelling of an address is not it
  EXPECT_EQ(
    unknown_whitelist_entries(v6({"0:0:0:0:0:0:0:1", "FE80::1"}), interfaces(), true),
    (std::vector<Entry>{{1, "0:0:0:0:0:0:0:1"}, {2, "FE80::1"}}));
  // an interface that is not running, or has no address, is not one IPFinder lists
  EXPECT_EQ(
    unknown_whitelist_entries(v4({"wlan0", "192.168.7.7", "wlan1"}), interfaces(), true),
    (std::vector<Entry>{{1, ""}, {2, "192.168.7.7"}, {3, ""}}));
  // a transport looks among the addresses of its own family
  EXPECT_EQ(
    unknown_whitelist_entries(v4({"::1", "fe80::1"}), interfaces(), true),
    (std::vector<Entry>{{1, "::1"}, {2, "fe80::1"}}));
  EXPECT_EQ(
    unknown_whitelist_entries(v6({"127.0.0.1", "192.168.1.5"}), interfaces(), true),
    (std::vector<Entry>{{1, "127.0.0.1"}, {2, "192.168.1.5"}}));
  EXPECT_EQ(
    unknown_whitelist_entries(
      v6({"eth0"}), {{"eth0", "192.168.1.5", false, true}}, true),
    (std::vector<Entry>{{1, ""}}));
  // an unknown address is said as it is, an unknown name only by its position, and an IPv6
  // address with its scope holds a name
  EXPECT_EQ(
    unknown_whitelist_entries(
      v4({"192.168.1.5", "10.9.9.9", "enp7s0"}), interfaces(), true),
    (std::vector<Entry>{{2, "10.9.9.9"}, {3, ""}}));
  EXPECT_EQ(
    unknown_whitelist_entries(v6({"fd00::9", "fe80::9%enp7s0"}), interfaces(), true),
    (std::vector<Entry>{{1, "fd00::9"}, {2, ""}}));
  // Fast DDS before 2.13 takes no names: every name is unknown, an address is not
  EXPECT_EQ(
    unknown_whitelist_entries(v4({"eth0", "192.168.1.5", "lo"}), interfaces(), false),
    (std::vector<Entry>{{1, ""}, {3, ""}}));
  EXPECT_EQ(
    unknown_whitelist_entries(v6({"eth0", "fe80::1"}), interfaces(), false),
    (std::vector<Entry>{{1, ""}}));
  // an entry is counted once per family, as profile_whitelist() lists it
  auto twice = v4({"10.9.9.9", "10.9.9.9"});
  twice.push_back({"10.9.9.9", true});
  twice.push_back({"eth1", false});
  EXPECT_EQ(
    unknown_whitelist_entries(twice, interfaces(), true),
    (std::vector<Entry>{{1, "10.9.9.9"}, {2, "10.9.9.9"}, {3, ""}}));
  EXPECT_TRUE(unknown_whitelist_entries({}, {}, true).empty());
}

TEST(Whitelist, TheInterfacesOfThisHost)   // #252
{
  const auto list = local_interfaces();
  ASSERT_TRUE(list);
  // every Linux network namespace has its loopback, also a container with --network none
  EXPECT_TRUE(
    std::any_of(
      list->begin(), list->end(),
      [](const LocalInterface & i) {
        return i.name == "lo" && i.address == "127.0.0.1" && !i.ipv6 && i.running;
      }));
  EXPECT_TRUE(unknown_whitelist_entries(v4({"127.0.0.1", "lo"}), *list, true).empty());
  // no row without an address
  for (const auto & i : *list) {
    EXPECT_FALSE(i.address.empty()) << i.name;
  }
}

TEST(Whitelist, WarnsInDoctorAndNeverWritesAName)   // #252
{
  auto snap = overflow_snapshot();
  snap.host.profile = buffers(0, 0);
  snap.host.profile->whitelist_entries = 3;
  snap.host.profile->whitelist_unknown = unknown_whitelist_entries(
    v4({"192.168.1.5", "10.9.9.9", "enp7s0"}), interfaces(), true);
  set_host_warnings(snap.host);
  ASSERT_TRUE(has(snap.host.warnings, "interface-whitelist-unknown"));
  EXPECT_EQ(whitelist_unknown_text(snap.host), "10.9.9.9, entry 3 of 3");
  const auto out = render_table(snap, RenderOptions{});
  EXPECT_NE(
    out.find(
      " | unknown in the profile's interface whitelist: 10.9.9.9, entry 3 of 3 | sockets of "),
    std::string::npos) << out;
  EXPECT_NE(
    out.find(
      "  !interface-whitelist-unknown: no interface here has the entry, Fast DDS leaves it out\n"),
    std::string::npos) << out;
  EXPECT_EQ(out.find("enp7s0"), std::string::npos);

  const auto text = render_json(snap, RenderOptions{});
  EXPECT_NE(text.find("\"whitelist_entries\": 3"), std::string::npos) << text;
  EXPECT_NE(text.find("\"address\": \"10.9.9.9\""), std::string::npos) << text;
  EXPECT_NE(text.find("\"address\": null"), std::string::npos) << text;
  EXPECT_EQ(text.find("enp7s0"), std::string::npos);
  const auto parsed = parse_json(text);
  ASSERT_TRUE(parsed.host.profile);
  EXPECT_EQ(*parsed.host.profile, *snap.host.profile);
  EXPECT_EQ(render_json(parsed, RenderOptions{}), text);
  EXPECT_EQ(render_table(parsed, RenderOptions{}), out);

  const auto report = doctor_report(parsed, false);
  EXPECT_EQ(report.exit_code(), 1);
  const auto doctor = render_doctor(report, 10, false);
  EXPECT_NE(doctor.find("interface-whitelist-unknown"), std::string::npos) << doctor;
  EXPECT_NE(doctor.find("environment"), std::string::npos) << doctor;

  // every entry known, no UDP transport, or no list of the interfaces: nothing said
  for (const auto & unknown :
    {std::optional<std::vector<Entry>>(std::vector<Entry>{}),
      std::optional<std::vector<Entry>>()})
  {
    snap.host.profile->whitelist_unknown = unknown;
    set_host_warnings(snap.host);
    EXPECT_FALSE(has(snap.host.warnings, "interface-whitelist-unknown"));
    const auto none = render_table(snap, RenderOptions{});
    EXPECT_EQ(none.find("interface whitelist"), std::string::npos) << none;
    EXPECT_EQ(*parse_json(render_json(snap, RenderOptions{})).host.profile, *snap.host.profile);
  }
  EXPECT_NE(
    render_json(snap, RenderOptions{}).find("\"whitelist_unknown\": null"), std::string::npos);
}

TEST(Whitelist, ADocumentOfAnEarlierVersionOrABrokenOne)   // #252
{
  auto snap = overflow_snapshot();
  snap.host.profile = buffers(0, 0);
  snap.host.profile->whitelist_entries = 2;
  snap.host.profile->whitelist_unknown = std::vector<Entry>{{2, "10.9.9.9"}};
  const auto text = render_json(snap, RenderOptions{});
  const auto at = text.find("\"whitelist_entries\"");
  ASSERT_NE(at, std::string::npos);
  const auto end = text.find(']', at) + 1;
  // without the two keys (PR 1 of #252): unknown, nothing said
  std::string earlier = text;
  const auto comma = text.rfind(',', at);
  earlier.erase(comma, end - comma);
  ASSERT_EQ(earlier.find("whitelist"), std::string::npos) << earlier;
  const auto parsed = parse_json(earlier).host.profile;
  ASSERT_TRUE(parsed);
  EXPECT_FALSE(parsed->whitelist_entries);
  EXPECT_FALSE(parsed->whitelist_unknown);
  // the position of a name with an unknown total
  snap.host.profile->whitelist_entries.reset();
  snap.host.profile->whitelist_unknown = std::vector<Entry>{{2, ""}};
  EXPECT_EQ(whitelist_unknown_text(snap.host), "entry 2");
  for (const char * bad : {"\"whitelist_unknown\": 4", "\"whitelist_unknown\": [4]",
      "\"whitelist_unknown\": [{\"position\": 0, \"address\": null}]",
      "\"whitelist_unknown\": [{\"position\": 1, \"address\": \"\"}]",
      "\"whitelist_unknown\": [{\"position\": 1, \"address\": 7}]",
      "\"whitelist_unknown\": [{\"address\": null}]",
      "\"whitelist_unknown\": [{\"position\": -1, \"address\": null}]",
      // beyond the entries, or one entry twice
      "\"whitelist_unknown\": [{\"position\": 3, \"address\": null}]",
      "\"whitelist_unknown\": [{\"position\": 1, \"address\": null}, "
      "{\"position\": 1, \"address\": \"10.9.9.9\"}]"})
  {
    std::string broken = text;
    broken.replace(at, end - at, std::string("\"whitelist_entries\": 2, ") + bad);
    EXPECT_THROW(parse_json(broken), ParseError) << bad;
  }
}

// ---- IP fragmentation of the datagrams of a writer here (#252)

TEST(Fragmentation, TheFragmentsLinuxSendsADatagramIn)   // #252
{
  // IPv4: up to MTU - 28 bytes in one; else (MTU - 20) & ~7 of the UDP datagram per fragment
  EXPECT_EQ(ip_fragments(1472, 1500, false), 1u);
  EXPECT_EQ(ip_fragments(1473, 1500, false), 2u);
  EXPECT_EQ(ip_fragments(2952, 1500, false), 2u);   // 2960 = 2 x 1480: not ceil(2952 / 1472)
  EXPECT_EQ(ip_fragments(2953, 1500, false), 3u);
  EXPECT_EQ(ip_fragments(10352, 1500, false), 7u);
  EXPECT_EQ(ip_fragments(10353, 1500, false), 8u);
  EXPECT_EQ(ip_fragments(64000, 1500, false), 44u);
  EXPECT_EQ(ip_fragments(65000, 9000, false), 8u);    // 8976 per fragment
  EXPECT_EQ(ip_fragments(64000, 65536, false), 1u);   // loopback
  EXPECT_EQ(ip_fragments(100, 1001, false), 1u);
  EXPECT_EQ(ip_fragments(1000, 1001, false), 2u);     // 976 per fragment, not 981
  // IPv6: up to MTU - 48 in one; else (MTU - 48) & ~7 per fragment, with its fragment header
  EXPECT_EQ(ip_fragments(1452, 1500, true), 1u);
  EXPECT_EQ(ip_fragments(1453, 1500, true), 2u);
  EXPECT_EQ(ip_fragments(64000, 1500, true), 45u);
  EXPECT_EQ(ip_fragments(64000, 1280, true), 52u);    // 1232 per fragment
  // an MTU that cannot carry one
  EXPECT_EQ(ip_fragments(100, 20, false), 0u);
  EXPECT_EQ(ip_fragments(100, 27, false), 0u);
  EXPECT_EQ(ip_fragments(100, 28, false), 14u);       // 8 bytes a fragment
  EXPECT_EQ(ip_fragments(100, 55, true), 0u);
  EXPECT_EQ(ip_fragments(0, 0, false), 0u);
}

TEST(Fragmentation, TheMtuOfTheRoute)   // #252
{
  // connect() sends nothing: the loopback, which every network namespace has; its route has
  // the MTU of the interface, but at most IP_MAX_MTU, 65535 (ipv4_mtu, route.c)
  const auto lo = route_mtu({LocatorKind::UDPv4, "127.0.0.1", 7400});
  ASSERT_TRUE(lo);
  EXPECT_GE(*lo, 68u);
  EXPECT_EQ(route_mtu({LocatorKind::UDPv4, "127.0.0.1", 0}), lo);
  std::ifstream sys("/sys/class/net/lo/mtu");
  uint64_t lo_mtu = 0;
  if (sys >> lo_mtu) {EXPECT_EQ(*lo, std::min<uint64_t>(lo_mtu, 65535));}
  // ::1 where the namespace has IPv6
  if (const auto v6 = route_mtu({LocatorKind::UDPv6, "::1", 7400})) {EXPECT_GE(*v6, 1280u);}
  // not a UDP locator, or not an address of its family
  EXPECT_FALSE(route_mtu({LocatorKind::SHM, "", 7400}));
  EXPECT_FALSE(route_mtu({LocatorKind::TCPv4, "127.0.0.1", 7400}));
  EXPECT_FALSE(route_mtu({LocatorKind::UDPv4, "::1", 7400}));
  EXPECT_FALSE(route_mtu({LocatorKind::UDPv4, "eth0", 7400}));
  EXPECT_FALSE(route_mtu({LocatorKind::UDPv4, "", 7400}));
}

namespace
{

/// An endpoint of host `host`.
Endpoint fragment_endpoint(const std::string & guid, uint8_t host)
{
  Endpoint e;
  e.guid = guid;
  e.host_id = {1, 2, 3, host};
  return e;
}

/// A pair that sent `bytes` in `submessages` DATA / DATA_FRAG to `address`.
Pair fragment_pair(
  const Endpoint & writer, const Endpoint & reader, const std::string & address, double bytes,
  uint64_t submessages, LocatorKind kind = LocatorKind::UDPv4)
{
  Pair p;
  p.writer = &writer;
  p.reader = &reader;
  p.measured.available = true;
  p.measured.data_count_available = true;
  p.measured.data_submessages = submessages;
  p.measured.locators.push_back({{kind, address, 7411}, submessages, bytes});
  p.measured.packets = submessages;
  p.measured.bytes = bytes;
  return p;
}

/// This host: the LAN 192.168.1.0/24 and an IPv6 one have routes of MTU 1500, 172.16.0.0/16
/// one of 9000, 10.1.1.1 one of loopback's; 10.9.9.9 has no route.
FragmentationHost fragment_host()
{
  FragmentationHost h;
  h.host_id = {1, 2, 3, 4};
  h.local_addresses = {"127.0.0.1", "192.168.1.5", "::1", "fe80::1"};
  h.route_mtu = [](const Locator & l) -> std::optional<uint64_t> {
      if (l.address.rfind("192.168.1.", 0) == 0) {return 1500;}
      if (l.address.rfind("fe80::", 0) == 0) {return 1500;}
      if (l.address.rfind("172.16.", 0) == 0) {return 9000;}
      if (l.address == "10.1.1.1") {return 65536;}
      return std::nullopt;
    };
  return h;
}

}  // namespace

TEST(Fragmentation, OnlyAWriterHereToAKnownRouteHasARow)   // #252
{
  const auto w = fragment_endpoint("W", 4);
  const auto r = fragment_endpoint("R", 9);
  const auto remote_writer = fragment_endpoint("V", 9);
  const auto r2 = fragment_endpoint("S", 9);
  TopicSummary t;
  t.pairs.push_back(fragment_pair(w, r, "192.168.1.20", 6400000, 100));       // 64000 B: 44
  t.pairs.push_back(fragment_pair(w, r2, "192.168.1.21", 400000, 100));       // 4000 B: 3
  t.pairs.push_back(fragment_pair(w, r2, "fe80::9", 6400000, 100, LocatorKind::UDPv6));
  // the kernel of another host fragments it
  t.pairs.push_back(fragment_pair(remote_writer, r, "192.168.1.20", 6400000, 100));
  // fits one datagram
  t.pairs.push_back(fragment_pair(w, r, "192.168.1.22", 147200, 100));
  // a destination of this host goes over loopback
  for (const char * local : {"192.168.1.5", "127.0.0.1", "127.0.1.1", "::1"}) {
    t.pairs.push_back(fragment_pair(w, r, local, 6400000, 100));
  }
  // multicast, no route, a route of loopback's MTU
  for (const char * other : {"239.255.0.1", "10.9.9.9", "10.1.1.1"}) {
    t.pairs.push_back(fragment_pair(w, r, other, 6400000, 100));
  }
  t.pairs.push_back(fragment_pair(w, r, "ff02::1", 6400000, 100, LocatorKind::UDPv6));
  // no DATA_COUNT, none counted, no bytes, or another transport
  auto no_count = fragment_pair(w, r, "192.168.1.20", 6400000, 100);
  no_count.measured.data_count_available = false;
  auto shm = fragment_pair(w, r, "", 6400000, 100, LocatorKind::SHM);
  for (const auto & p : {no_count, fragment_pair(w, r, "192.168.1.20", 6400000, 0),
      fragment_pair(w, r, "192.168.1.20", 0, 100), shm, Pair{}})
  {
    t.pairs.push_back(p);
  }
  const auto rows = pair_fragmentation({t}, fragment_host());
  using F = HostCounters::Fragmentation;
  // sorted by writer and reader; a pair twice (two locators) is one row, its worst
  EXPECT_EQ(
    rows, (std::vector<F>{{"W", "R", 1500, 64000, 44}, {"W", "S", 1500, 64000, 45}}));
  // without the IPv6 pair: the smaller one of S
  t.pairs.erase(t.pairs.begin() + 2);
  EXPECT_EQ(
    pair_fragmentation({t}, fragment_host()),
    (std::vector<F>{{"W", "R", 1500, 64000, 44}, {"W", "S", 1500, 4000, 3}}));
  // nothing known of the routes: no row
  auto blind = fragment_host();
  blind.route_mtu = nullptr;
  EXPECT_TRUE(pair_fragmentation({t}, blind).empty());
  // the MTU of the route: 64000 B in 8 fragments of 8976 B at 9000
  TopicSummary jumbo;
  jumbo.pairs.push_back(fragment_pair(w, r, "172.16.0.9", 6400000, 100));
  EXPECT_EQ(
    pair_fragmentation({jumbo}, fragment_host()), (std::vector<F>{{"W", "R", 9000, 64000, 8}}));
  // a mean above the largest UDP payload is not one datagram of the pair: RTPS_SENT counts
  // every writer of the participant, here one of 3 MB samples beside a small one
  TopicSummary inflated;
  inflated.pairs.push_back(fragment_pair(w, r, "192.168.1.20", 300000000, 100));
  inflated.pairs.push_back(fragment_pair(w, r2, "192.168.1.20", 6550700, 100));      // 65507
  inflated.pairs.push_back(fragment_pair(w, r2, "192.168.1.21", 6550800, 100));      // 65508
  inflated.pairs.push_back(
    fragment_pair(w, r, "fe80::9", 6552700, 100, LocatorKind::UDPv6));               // 65527
  inflated.pairs.push_back(
    fragment_pair(w, r2, "fe80::9", 6552800, 100, LocatorKind::UDPv6));              // 65528
  EXPECT_EQ(
    pair_fragmentation({inflated}, fragment_host()),
    (std::vector<F>{{"W", "R", 1500, 65527, 46}, {"W", "S", 1500, 65507, 45}}));
  // the bytes to every remote UDP locator of the pair, over the writer's DATA_COUNT
  auto two = fragment_pair(w, r, "192.168.1.20", 3000000, 100);
  two.measured.locators.push_back({{LocatorKind::UDPv4, "192.168.1.30", 7411}, 100, 3000000});
  two.measured.locators.push_back({{LocatorKind::SHM, "", 7411}, 100, 9000000});
  TopicSummary t2;
  t2.pairs.push_back(two);
  EXPECT_EQ(
    pair_fragmentation({t2}, fragment_host()), (std::vector<F>{{"W", "R", 1500, 60000, 41}}));
}

TEST(Fragmentation, WarnsAsInformationAndNeverNamesTheInterface)   // #252
{
  Snapshot snap;
  snap.host.present = true;
  snap.host.window_s = 5.0;
  snap.host.fragmentation = std::vector<HostCounters::Fragmentation>{
    {"W1", "R1", 1500, 4000, 3}, {"W2", "R2", 1500, 10353, 8}, {"W3", "R3", 1500, 64000, 44}};
  set_host_warnings(snap.host);
  EXPECT_EQ(snap.host.warnings, std::vector<std::string>{"udp-fragmentation-heavy"});
  EXPECT_EQ(
    fragmentation_text(snap.host),
    "2 pair(s), the most about 64000 B in 44 IP fragments at MTU 1500");
  EXPECT_EQ(severity("udp-fragmentation-heavy"), Severity::Info);
  EXPECT_TRUE(is_snapshot_code("udp-fragmentation-heavy"));
  EXPECT_TRUE(remedy("udp-fragmentation-heavy"));

  const auto out = render_table(snap, RenderOptions{});
  EXPECT_NE(
    out.find(
      " | UDP datagrams in many IP fragments: 2 pair(s), the most about 64000 B in 44 IP "
      "fragments at MTU 1500 | sockets of "), std::string::npos) << out;
  EXPECT_NE(
    out.find("  !udp-fragmentation-heavy: one lost fragment loses the whole datagram\n"),
    std::string::npos) << out;

  const auto text = render_json(snap, RenderOptions{});
  EXPECT_NE(text.find("\"fragmentation\": ["), std::string::npos) << text;
  EXPECT_NE(text.find("\"ip_fragments\": 44,"), std::string::npos) << text;
  EXPECT_NE(text.find("\"sample_bytes\": 64000,"), std::string::npos) << text;
  for (const auto & s : {out, text}) {
    EXPECT_EQ(s.find("eth0"), std::string::npos);
    EXPECT_EQ(s.find("\"interface"), std::string::npos);
  }
  const auto parsed = parse_json(text);
  EXPECT_EQ(parsed.host.fragmentation, snap.host.fragmentation);
  EXPECT_EQ(render_json(parsed, RenderOptions{}), text);
  EXPECT_EQ(render_table(parsed, RenderOptions{}), out);

  // information: doctor says it among the environment, the exit code stays 0
  const auto report = doctor_report(parsed, true);
  EXPECT_EQ(report.exit_code(), 0);
  ASSERT_EQ(report.problems.size(), 1u);
  EXPECT_EQ(report.problems[0].code, "udp-fragmentation-heavy");
  EXPECT_EQ(report.problems[0].severity, Severity::Info);

  // below 8 fragments, none, or no --stats: nothing said
  for (const auto & rows :
    {std::optional<std::vector<HostCounters::Fragmentation>>(
        std::vector<HostCounters::Fragmentation>{{"W1", "R1", 1500, 10352, 7}}),
      std::optional<std::vector<HostCounters::Fragmentation>>(
        std::vector<HostCounters::Fragmentation>{}),
      std::optional<std::vector<HostCounters::Fragmentation>>()})
  {
    snap.host.fragmentation = rows;
    set_host_warnings(snap.host);
    EXPECT_TRUE(snap.host.warnings.empty());
    const auto none = render_table(snap, RenderOptions{});
    EXPECT_EQ(none.find("IP fragments"), std::string::npos) << none;
    EXPECT_EQ(parse_json(render_json(snap, RenderOptions{})).host.fragmentation, rows);
  }
  EXPECT_NE(
    render_json(snap, RenderOptions{}).find("\"fragmentation\": null"), std::string::npos);
}

TEST(Fragmentation, ADocumentOfAnEarlierVersionOrABrokenOne)   // #252
{
  Snapshot snap;
  snap.host.present = true;
  snap.host.fragmentation = std::vector<HostCounters::Fragmentation>{{"W", "R", 1500, 64000, 44}};
  const auto text = render_json(snap, RenderOptions{});
  const auto at = text.find("\"fragmentation\"");
  ASSERT_NE(at, std::string::npos);
  const auto end = text.find(']', at) + 1;
  // without the key (PR 2 of #252): unknown, nothing said
  std::string earlier = text;
  earlier.erase(at, text.find('"', end) - at);
  ASSERT_EQ(earlier.find("fragmentation"), std::string::npos) << earlier;
  EXPECT_FALSE(parse_json(earlier).host.fragmentation);
  const std::string row =
    "\"writer_guid\": \"W\", \"reader_guid\": \"R\", \"mtu\": 1500, \"sample_bytes\": 64000";
  for (const std::string & bad : std::vector<std::string>{"4", "{}", "[4]", "[null]", "[{}]",
      "[{" + row + "}]", "[{" + row + ", \"ip_fragments\": 1}]",
      "[{" + row + ", \"ip_fragments\": -44}]", "[{" + row + ", \"ip_fragments\": 4.5}]",
      "[{" + row + ", \"ip_fragments\": \"44\"}]",
      "[{\"writer_guid\": \"\", \"reader_guid\": \"R\", \"mtu\": 1500, \"sample_bytes\": 1, "
      "\"ip_fragments\": 2}]",
      "[{\"writer_guid\": \"W\", \"reader_guid\": 7, \"mtu\": 1500, \"sample_bytes\": 1, "
      "\"ip_fragments\": 2}]",
      "[{\"writer_guid\": \"W\", \"reader_guid\": \"R\", \"mtu\": 67, \"sample_bytes\": 1, "
      "\"ip_fragments\": 2}]",
      "[{\"writer_guid\": \"W\", \"reader_guid\": \"R\", \"mtu\": 1500, \"sample_bytes\": 0, "
      "\"ip_fragments\": 2}]",
      // more than one UDP datagram can carry
      "[{\"writer_guid\": \"W\", \"reader_guid\": \"R\", \"mtu\": 1500, \"sample_bytes\": 65528, "
      "\"ip_fragments\": 46}]",
      // one pair twice
      "[{" + row + ", \"ip_fragments\": 44}, {" + row + ", \"ip_fragments\": 44}]"})
  {
    std::string broken = text;
    broken.replace(at, end - at, "\"fragmentation\": " + bad);
    EXPECT_THROW(parse_json(broken), ParseError) << bad;
  }
}

namespace
{

/// A host whose discovery relies on multicast, with these interfaces (unset: not listable).
MulticastHost multicast_host(std::optional<std::vector<LocalInterface>> interfaces)
{
  MulticastHost here;
  here.interfaces = [interfaces] {return interfaces;};
  here.relies_on_multicast = true;
  return here;
}

/// name, address, IPv6, running, up, loopback, multicast
const LocalInterface kLo{"lo", "127.0.0.1", false, true, true, true, false};
const LocalInterface kEth{"eth0", "192.168.1.5", false, true, true, false, true};
const LocalInterface kEth6{"eth0", "fe80::1%eth0", true, true, true, false, true};
const LocalInterface kWg{"wg0", "10.8.0.2", false, true, true, false, false};
const LocalInterface kTun{"tun0", "10.9.0.2", false, true, true, false, false};
// a cable that is out: up, not running, the flag set
const LocalInterface kUnplugged{"eth1", "192.168.2.5", false, false, true, false, true};
const LocalInterface kDown{"eth2", "192.168.3.5", false, false, false, false, true};

}  // namespace

TEST(Multicast, CountsTheInterfacesThatAreUpAndCarryIt)   // #252
{
  HostCounters host;
  const auto count = [&host](std::optional<std::vector<LocalInterface>> interfaces) {
      set_multicast(host, multicast_host(std::move(interfaces)));
      return host.multicast_interfaces;
    };
  // an interface has a row per address and is counted once
  EXPECT_EQ(count(std::vector<LocalInterface>{kLo, kEth, kEth6}), 1u);
  EXPECT_FALSE(host.multicast_unavailable);
  // only a tunnel beside loopback: a network, none of it carries multicast
  EXPECT_EQ(count(std::vector<LocalInterface>{kLo, kWg}), 0u);
  EXPECT_TRUE(host.multicast_unavailable);
  EXPECT_EQ(count(std::vector<LocalInterface>{kLo, kWg, kTun, kUnplugged, kDown}), 0u);
  EXPECT_TRUE(host.multicast_unavailable);
  // one that carries it is enough
  EXPECT_EQ(count(std::vector<LocalInterface>{kLo, kWg, kEth}), 1u);
  EXPECT_FALSE(host.multicast_unavailable);
  // loopback only (docker run --network none), or nothing up: no network to find a host on
  for (const auto & none : {std::vector<LocalInterface>{kLo}, std::vector<LocalInterface>{},
      std::vector<LocalInterface>{kLo, kUnplugged, kDown}})
  {
    EXPECT_EQ(count(none), 0u);
    EXPECT_FALSE(host.multicast_unavailable);
  }
  // a loopback with the flag (ip link set lo multicast on) reaches no other host
  LocalInterface lo = kLo;
  lo.multicast = true;
  EXPECT_EQ(count(std::vector<LocalInterface>{lo, kWg}), 0u);
  EXPECT_TRUE(host.multicast_unavailable);
  // the interfaces cannot be listed: unknown, and what was known is forgotten
  EXPECT_FALSE(count(std::nullopt));
  EXPECT_FALSE(host.multicast_unavailable);
  host.multicast_interfaces = 3;
  set_multicast(host, MulticastHost{});
  EXPECT_FALSE(host.multicast_interfaces);
}

TEST(Multicast, OnlyWhenDiscoveryReliesOnItAndNoOtherHostIsSeen)   // #252
{
  HostCounters host;
  auto here = multicast_host(std::vector<LocalInterface>{kLo, kWg});
  set_multicast(host, here);
  EXPECT_TRUE(host.multicast_unavailable);
  // a participant of another host id was found: multicast, or whatever found it, works
  host.other_host_participants = 1;
  set_multicast(host, here);
  EXPECT_FALSE(host.multicast_unavailable);
  EXPECT_EQ(host.multicast_interfaces, 0u);
  host.other_host_participants = 0;
  here.relies_on_multicast = false;
  set_multicast(host, here);
  EXPECT_FALSE(host.multicast_unavailable);
  EXPECT_EQ(host.multicast_interfaces, 0u);
}

namespace
{
using MulticastEnv = std::map<std::string, std::string>;

// relies_on_multicast() of SIMPLE discovery without a profile, for Fast DDS major.minor
bool relies(int major, int minor, const MulticastEnv & env, bool profile = false)
{
  return relies_on_multicast(
    "SIMPLE", [&env](const char * name) {
      const auto it = env.find(name);
      return it == env.end() ? std::string() : it->second;
    }, major, minor, profile);
}

const char kRange[] = "ROS_AUTOMATIC_DISCOVERY_RANGE";
const char kPeers[] = "ROS_STATIC_PEERS";
const char kLocalhost[] = "ROS_LOCALHOST_ONLY";
}  // namespace

TEST(Multicast, ADiscoveryServerOrAProfileThatNamesPeersDoesNotRelyOnIt)   // #252
{
  const auto none = [](const char *) {return std::string();};
  for (const auto & version : {std::pair<int, int>{2, 6}, {2, 14}, {3, 6}}) {
    EXPECT_TRUE(relies(version.first, version.second, {}));
    EXPECT_FALSE(relies(version.first, version.second, {}, true));
    for (const char * protocol : {"CLIENT", "SUPER_CLIENT", "SERVER", ""}) {
      EXPECT_FALSE(
        relies_on_multicast(protocol, none, version.first, version.second, false)) << protocol;
    }
  }
}

TEST(Multicast, HumbleReadsOnlyLocalhostOnly)   // #252
{
  // rcl of Humble has neither ROS_STATIC_PEERS nor ROS_AUTOMATIC_DISCOVERY_RANGE
  EXPECT_TRUE(relies(2, 6, {{kPeers, "192.168.1.9"}}));
  EXPECT_TRUE(relies(2, 6, {{kRange, "LOCALHOST"}}));
  EXPECT_TRUE(relies(2, 6, {{kRange, "OFF"}}));
  EXPECT_TRUE(relies(2, 6, {{kLocalhost, "0"}}));
  EXPECT_TRUE(relies(2, 6, {{kLocalhost, "true"}}));   // only "1" enables it
  EXPECT_FALSE(relies(2, 6, {{kLocalhost, "1"}}));
}

TEST(Multicast, JazzyAddsStaticPeersOnlyInTheRangesLocalhostAndSubnet)   // #252
{
  EXPECT_TRUE(relies(2, 14, {{kRange, "SUBNET"}}));
  EXPECT_TRUE(relies(2, 14, {{kRange, "SYSTEM_DEFAULT"}}));
  EXPECT_TRUE(relies(2, 14, {{kLocalhost, "0"}}));
  EXPECT_TRUE(relies(2, 14, {{kPeers, ""}}));
  EXPECT_TRUE(relies(2, 14, {{kPeers, ";"}}));
  // unset is SUBNET, where rmw makes the peers initial peers
  EXPECT_FALSE(relies(2, 14, {{kPeers, "192.168.1.9"}}));
  EXPECT_FALSE(relies(2, 14, {{kPeers, "192.168.1.9"}, {kRange, "SUBNET"}}));
  // SYSTEM_DEFAULT leaves Fast DDS's defaults: the peers are not added
  EXPECT_TRUE(relies(2, 14, {{kPeers, "192.168.1.9"}, {kRange, "SYSTEM_DEFAULT"}}));
  // discovery kept on this host; a value rcl does not know is LOCALHOST for it
  EXPECT_FALSE(relies(2, 14, {{kRange, "LOCALHOST"}}));
  EXPECT_FALSE(relies(2, 14, {{kRange, "OFF"}}));
  EXPECT_FALSE(relies(2, 14, {{kRange, "localhost"}}));
  EXPECT_FALSE(relies(2, 14, {{kRange, "subnet"}}));
  // ROS_LOCALHOST_ONLY=1 prevails over the range and the peers
  EXPECT_FALSE(relies(2, 14, {{kLocalhost, "1"}}));
  EXPECT_FALSE(relies(2, 14, {{kLocalhost, "1"}, {kRange, "SYSTEM_DEFAULT"}}));
  // Iron (Fast DDS 2.10) reads as Jazzy does
  EXPECT_FALSE(relies(2, 10, {{kPeers, "192.168.1.9"}}));
}

TEST(Multicast, KiltedAndLyricalDoNotReadLocalhostOnly)   // #252
{
  for (const int minor : {2, 6}) {
    EXPECT_TRUE(relies(3, minor, {{kLocalhost, "1"}}));
    EXPECT_TRUE(relies(3, minor, {{kRange, "SYSTEM_DEFAULT"}, {kPeers, "192.168.1.9"}}));
    EXPECT_FALSE(relies(3, minor, {{kPeers, "192.168.1.9"}}));
    EXPECT_FALSE(relies(3, minor, {{kRange, "LOCALHOST"}}));
    EXPECT_FALSE(relies(3, minor, {{kRange, "OFF"}}));
    EXPECT_FALSE(relies(3, minor, {{kRange, "localhost"}}));
  }
}

TEST(Multicast, IsInformationOnTheHostLineAndNeverNamesAnInterface)   // #252
{
  Snapshot snap;
  snap.host.present = true;
  snap.host.window_s = 5.0;
  set_multicast(snap.host, multicast_host(std::vector<LocalInterface>{kLo, kWg}));
  set_host_warnings(snap.host);
  EXPECT_EQ(snap.host.warnings, std::vector<std::string>{"multicast-unavailable"});
  EXPECT_EQ(multicast_text(snap.host), "0");
  EXPECT_EQ(severity("multicast-unavailable"), Severity::Info);
  EXPECT_TRUE(is_snapshot_code("multicast-unavailable"));
  ASSERT_TRUE(remedy("multicast-unavailable"));
  EXPECT_NE(remedy("multicast-unavailable")->find("ROS_STATIC_PEERS"), std::string::npos);
  EXPECT_NE(remedy("multicast-unavailable")->find("Discovery Server"), std::string::npos);
  EXPECT_NE(
    remedy("multicast-unavailable")->find("ip link set <interface> multicast on"),
    std::string::npos);

  const auto out = render_table(snap, RenderOptions{});
  EXPECT_NE(
    out.find(" | interfaces that carry multicast: 0 | sockets of "), std::string::npos) << out;
  EXPECT_NE(
    out.find("  !multicast-unavailable: SIMPLE discovery finds other hosts by multicast\n"),
    std::string::npos) << out;
  const auto text = render_json(snap, RenderOptions{});
  EXPECT_NE(text.find("\"multicast_interfaces\": 0,"), std::string::npos) << text;
  for (const auto & s : {out, text}) {
    EXPECT_EQ(s.find("wg0"), std::string::npos);
    EXPECT_EQ(s.find("10.8.0.2"), std::string::npos);
    EXPECT_EQ(s.find("\"interface\""), std::string::npos);
  }
  const auto parsed = parse_json(text);
  EXPECT_EQ(parsed.host.multicast_interfaces, 0u);
  EXPECT_EQ(parsed.host.warnings, snap.host.warnings);
  EXPECT_EQ(render_json(parsed, RenderOptions{}), text);
  EXPECT_EQ(render_table(parsed, RenderOptions{}), out);

  // information: doctor says it, the exit code stays 0
  const auto report = doctor_report(parsed, true);
  EXPECT_EQ(report.exit_code(), 0);
  ASSERT_EQ(report.problems.size(), 1u);
  EXPECT_EQ(report.problems[0].code, "multicast-unavailable");
  EXPECT_EQ(report.problems[0].severity, Severity::Info);

  // a count without the code is no finding and is not said: 0 on a host with loopback only,
  // 2 on one with two interfaces, unknown
  for (const auto & interfaces :
    {std::optional<std::vector<LocalInterface>>(std::vector<LocalInterface>{kLo}),
      std::optional<std::vector<LocalInterface>>(std::vector<LocalInterface>{kLo, kEth, kWg}),
      std::optional<std::vector<LocalInterface>>()})
  {
    set_multicast(snap.host, multicast_host(interfaces));
    set_host_warnings(snap.host);
    EXPECT_TRUE(snap.host.warnings.empty());
    EXPECT_EQ(multicast_text(snap.host), "");
    const auto none = render_table(snap, RenderOptions{});
    EXPECT_EQ(none.find("multicast"), std::string::npos) << none;
    const auto document = render_json(snap, RenderOptions{});
    EXPECT_EQ(parse_json(document).host.multicast_interfaces, snap.host.multicast_interfaces);
    EXPECT_NE(
      document.find(
        std::string("\"multicast_interfaces\": ") +
        (interfaces ? (interfaces->size() == 1 ? "0," : "1,") : "null,")),
      std::string::npos) << document;
  }
}

TEST(Multicast, ADocumentOfAnEarlierVersionOrABrokenOne)   // #252
{
  Snapshot snap;
  snap.host.present = true;
  snap.host.multicast_interfaces = 2;
  const auto text = render_json(snap, RenderOptions{});
  const std::string key = "\"multicast_interfaces\": 2,";
  const auto at = text.find(key);
  ASSERT_NE(at, std::string::npos) << text;
  // without the key (PR 3 of #252): unknown, nothing said
  std::string earlier = text;
  earlier.erase(at, key.size());
  ASSERT_EQ(earlier.find("multicast_interfaces"), std::string::npos);
  EXPECT_FALSE(parse_json(earlier).host.multicast_interfaces);
  for (const std::string & bad : std::vector<std::string>{"-1", "1.5", "\"2\"", "[]", "{}",
      "true"})
  {
    std::string broken = text;
    broken.replace(at, key.size(), "\"multicast_interfaces\": " + bad + ",");
    EXPECT_THROW(parse_json(broken), ParseError) << bad;
  }
}

TEST(Multicast, TheInterfacesOfThisHostHaveTheirFlags)   // #252
{
  // whatever the machine of the test has: a loopback is up, and is one by its flag
  const auto interfaces = local_interfaces();
  ASSERT_TRUE(interfaces);
  bool loopback = false;
  for (const auto & i : *interfaces) {
    if (i.address == "127.0.0.1") {
      loopback = true;
      EXPECT_TRUE(i.loopback);
      EXPECT_TRUE(i.up);
    }
    EXPECT_TRUE(!i.running || i.up) << i.name;
  }
  EXPECT_TRUE(loopback);
  HostCounters host;
  MulticastHost here;
  here.interfaces = local_interfaces;
  here.relies_on_multicast = true;
  set_multicast(host, here);
  ASSERT_TRUE(host.multicast_interfaces);
  // only lo (docker run --network none): no finding, whatever its flag
  const bool only_loopback = std::all_of(
    interfaces->begin(), interfaces->end(), [](const LocalInterface & i) {return i.loopback;});
  if (only_loopback) {
    EXPECT_EQ(host.multicast_interfaces, 0u);
    EXPECT_FALSE(host.multicast_unavailable);
  }
}

namespace
{

/// name, address, IPv6, running, up, loopback, multicast
const LocalInterface kWlan{"wlan0", "192.168.7.7", false, true, true, false, true};
const LocalInterface kWlan6{"wlan0", "fe80::7%wlan0", true, true, true, false, true};
// a Wi-Fi that is switched on and not associated: up, not running
const LocalInterface kWlanIdle{"wlan1", "192.168.8.8", false, false, true, false, true};

/// A host with these interfaces, of which those named "wlan..." are wireless.
WirelessHost wireless_host(std::optional<std::vector<LocalInterface>> interfaces)
{
  WirelessHost here;
  here.interfaces = [interfaces] {return interfaces;};
  here.wireless = [](const std::string & name) {
      return std::optional<bool>(name.rfind("wlan", 0) == 0);
    };
  return here;
}

/// Sockets as Fast DDS binds them: a participant without a whitelist (7400 and 7410, every
/// address), one whitelisted to the Wi-Fi (7412), to the Ethernet (7414) and to loopback
/// (7416, with the multicast socket Fast DDS then binds to the group); the tool's own are
/// those of the inodes 8 and 9 (7650, the multicast port of another domain, and 7420).
HostSample sockets()
{
  HostSample s;
  s.udp = std::vector<UdpSocket>{
    {7400, 1, 0, "0.0.0.0"}, {7410, 2, 0, "0.0.0.0"}, {7412, 3, 0, "192.168.7.7"},
    {7414, 4, 0, "192.168.1.5"}, {7416, 5, 0, "127.0.0.1"}, {7400, 6, 0, "239.255.0.1"},
    {7418, 7, 0, ""}, {7650, 8, 0, "0.0.0.0"}, {7420, 9, 0, "0.0.0.0"}};
  s.own_inodes = std::set<uint64_t>{8, 9};
  return s;
}

}  // namespace

TEST(Wireless, TheKernelSaysWhichInterfaceIsOne)   // #253
{
  char tmpl[] = "/tmp/ftv_sys_XXXXXX";
  ASSERT_NE(::mkdtemp(tmpl), nullptr);
  const std::string root = tmpl;
  std::vector<std::string> dirs;
  const auto mkdir = [&](const std::string & d) {
      ASSERT_EQ(::mkdir((root + d).c_str(), 0700), 0) << d;
      dirs.push_back(root + d);
    };
  // no sysfs at all: unknown, never "not wireless"
  EXPECT_FALSE(is_wireless_interface("wlan0", root));
  mkdir("/sys");
  mkdir("/sys/class");
  mkdir("/sys/class/net");
  EXPECT_FALSE(is_wireless_interface("wlan0", root));   // no such interface
  // an Ethernet; a Wi-Fi with the directory of the wireless extensions; one with the link
  // cfg80211 makes (it may point anywhere, also nowhere)
  mkdir("/sys/class/net/eth0");
  mkdir("/sys/class/net/wlan0");
  mkdir("/sys/class/net/wlan0/wireless");
  mkdir("/sys/class/net/wlp2s0");
  const std::string link = root + "/sys/class/net/wlp2s0/phy80211";
  ASSERT_EQ(::symlink("../../ieee80211/phy0", link.c_str()), 0);
  EXPECT_EQ(is_wireless_interface("eth0", root), std::optional<bool>(false));
  EXPECT_EQ(is_wireless_interface("wlan0", root), std::optional<bool>(true));
  EXPECT_EQ(is_wireless_interface("wlp2s0", root), std::optional<bool>(true));
  // the name decides nothing
  mkdir("/sys/class/net/wlan9");
  EXPECT_EQ(is_wireless_interface("wlan9", root), std::optional<bool>(false));
  // what is no name of an interface is not looked up
  for (const char * name : {"", ".", "..", "eth0/wireless", "../net/wlan0"}) {
    EXPECT_FALSE(is_wireless_interface(name, root)) << name;
  }
  // a file where the directory of an interface should be
  std::ofstream(root + "/sys/class/net/odd") << "x";
  EXPECT_FALSE(is_wireless_interface("odd", root));
  ::unlink((root + "/sys/class/net/odd").c_str());
  ::unlink(link.c_str());
  for (auto it = dirs.rbegin(); it != dirs.rend(); ++it) {
    ::rmdir(it->c_str());
  }
  ::rmdir(root.c_str());

  // this host: every Linux network namespace has lo, which is not wireless; without /sys
  // nothing is known
  const auto lo = is_wireless_interface("lo");
  if (lo) {EXPECT_FALSE(*lo);}
}

TEST(Wireless, TheSocketsBoundToAWirelessInterface)   // #253
{
  using Interfaces = std::vector<LocalInterface>;
  // every address with a Wi-Fi that is up, and the address of the Wi-Fi itself; not a
  // socket of another interface, of loopback, of the multicast group, of unknown address, or
  // of the tool (7420 and 7650, #387)
  auto here = wireless_sockets(sockets(), wireless_host(Interfaces{kLo, kEth, kEth6, kWlan}));
  ASSERT_TRUE(here);
  EXPECT_EQ(here->udp_ports, (std::set<uint32_t>{7400, 7410, 7412}));
  EXPECT_EQ(
    here->local_addresses, (std::set<std::string>{"127.0.0.1", "192.168.1.5", "192.168.7.7"}));
  // who can receive multicast: bound to every address or to a group, and not the tool
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400, 7410}));
  auto alone = sockets();
  alone.own_inodes = std::set<uint64_t>{1, 6, 8, 9};
  here = wireless_sockets(alone, wireless_host(Interfaces{kLo, kEth, kEth6, kWlan}));
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7410}));

  // no wireless interface: known, and no port
  here = wireless_sockets(sockets(), wireless_host(Interfaces{kLo, kEth, kEth6}));
  ASSERT_TRUE(here);
  EXPECT_TRUE(here->udp_ports.empty());
  EXPECT_EQ(here->local_addresses, (std::set<std::string>{"127.0.0.1", "192.168.1.5"}));
  // a Wi-Fi that is not associated, is down, or has no IPv4 address (no IPv4 port)
  auto off = kWlan;
  off.up = false;
  off.running = false;
  auto no_flag = kWlan;
  no_flag.multicast = false;
  for (const auto & interfaces : {Interfaces{kLo, kEth, kWlanIdle}, Interfaces{kLo, kEth, off},
      Interfaces{kLo, kEth, no_flag}, Interfaces{kLo, kEth, kWlan6}, Interfaces{kLo}})
  {
    here = wireless_sockets(sockets(), wireless_host(interfaces));
    ASSERT_TRUE(here);
    EXPECT_TRUE(here->udp_ports.empty());
    EXPECT_TRUE(here->multicast_ports.empty());
  }

  // nothing is said on a guess: the interfaces cannot be listed, the sockets cannot be read,
  // the kernel does not say of an interface that could carry it whether it is wireless
  EXPECT_FALSE(wireless_sockets(sockets(), wireless_host(std::nullopt)));
  EXPECT_FALSE(wireless_sockets(sockets(), WirelessHost{}));
  HostSample unread;
  EXPECT_FALSE(wireless_sockets(unread, wireless_host(Interfaces{kLo, kEth, kWlan})));
  auto whose = sockets();
  whose.own_inodes.reset();   // which sockets are the tool's is not known
  EXPECT_FALSE(wireless_sockets(whose, wireless_host(Interfaces{kLo, kEth, kWlan})));
  auto unknown = wireless_host(Interfaces{kLo, kEth, kWlan});
  unknown.wireless = [](const std::string & name) {
      return name == "eth0" ? std::nullopt : std::optional<bool>(true);
    };
  EXPECT_FALSE(wireless_sockets(sockets(), unknown));
  // ... but an interface that cannot carry it anyway is not asked about
  unknown.wireless = [](const std::string & name) {
      return name == "lo" || name == "wlan1" ? std::nullopt : std::optional<bool>(name != "eth0");
    };
  unknown.interfaces = [] {
      return std::optional<Interfaces>(Interfaces{kLo, kEth, kWlanIdle, kWlan});
    };
  here = wireless_sockets(sockets(), unknown);
  ASSERT_TRUE(here);
  EXPECT_EQ(here->udp_ports, (std::set<uint32_t>{7400, 7410, 7412}));
}

TEST(Wireless, TheSocketsOfIpv6)   // #387
{
  using Interfaces = std::vector<LocalInterface>;
  const LocalInterface wlan6{"wlan0", "2001:db8::7", true, true, true, false, true};
  const LocalInterface eth6{"eth0", "2001:db8::5", true, true, true, false, true};
  // /proc/net/udp6 as participants with a UDPv6 transport only bind it: 7400 and 7410 to
  // every address, a whitelisted one to the Wi-Fi (7412), to the Ethernet (7414), to
  // loopback (7416) and to the group (7400); 7420 is the tool's own
  auto sample = sockets();
  sample.udp6 = std::vector<UdpSocket>{
    {7400, 11, 0, "::"}, {7410, 12, 0, "::"}, {7412, 13, 0, "2001:db8::7"},
    {7414, 14, 0, "2001:db8::5"}, {7416, 15, 0, "::1"}, {7400, 16, 0, "ff1e::ffff:efff:1"},
    {7418, 17, 0, ""}, {7420, 18, 0, "::"}};
  sample.own_inodes = std::set<uint64_t>{8, 9, 18};
  // a Wi-Fi with IPv6 addresses only: no IPv4 port, the IPv6 ones by the same rules
  auto here = wireless_sockets(sample, wireless_host(Interfaces{kLo, kEth, eth6, kWlan6, wlan6}));
  ASSERT_TRUE(here);
  EXPECT_TRUE(here->udp_ports.empty());
  EXPECT_TRUE(here->multicast_ports.empty());
  EXPECT_EQ(here->udp6_ports, (std::set<uint32_t>{7400, 7410, 7412}));
  EXPECT_EQ(here->multicast6_ports, (std::set<uint32_t>{7400, 7410}));
  // the addresses without their scope, apart from those of IPv4
  EXPECT_EQ(
    here->local_addresses6, (std::set<std::string>{"2001:db8::5", "2001:db8::7", "fe80::7"}));
  EXPECT_EQ(here->local_addresses, (std::set<std::string>{"127.0.0.1", "192.168.1.5"}));
  // the link-local address alone is enough for a socket on "::"
  here = wireless_sockets(sample, wireless_host(Interfaces{kLo, kEth, kWlan6}));
  ASSERT_TRUE(here);
  EXPECT_EQ(here->udp6_ports, (std::set<uint32_t>{7400, 7410}));
  // both families on the Wi-Fi
  here = wireless_sockets(sample, wireless_host(Interfaces{kLo, kEth, kWlan, wlan6}));
  ASSERT_TRUE(here);
  EXPECT_EQ(here->udp_ports, (std::set<uint32_t>{7400, 7410, 7412}));
  EXPECT_EQ(here->udp6_ports, (std::set<uint32_t>{7400, 7410, 7412}));
  // a Wi-Fi with an IPv4 address only: the IPv6 sockets are not on it
  here = wireless_sockets(sample, wireless_host(Interfaces{kLo, kEth, eth6, kWlan}));
  ASSERT_TRUE(here);
  EXPECT_FALSE(here->udp_ports.empty());
  EXPECT_TRUE(here->udp6_ports.empty());
  EXPECT_TRUE(here->multicast6_ports.empty());
  // /proc/net/udp6 cannot be read: no IPv6 here, and IPv4 is still said
  auto no_udp6 = sample;
  no_udp6.udp6.reset();
  here = wireless_sockets(no_udp6, wireless_host(Interfaces{kLo, kEth, kWlan, wlan6}));
  ASSERT_TRUE(here);
  EXPECT_EQ(here->udp_ports, (std::set<uint32_t>{7400, 7410, 7412}));
  EXPECT_TRUE(here->udp6_ports.empty());
  // the kernel does not say whether an interface with IPv6 addresses only is wireless: no
  // IPv6 port, and IPv4 is still said, as before #387
  const LocalInterface veth6{"veth1", "fe80::9%veth1", true, true, true, false, true};
  auto unknown = wireless_host(Interfaces{kLo, kEth, kWlan, wlan6, veth6});
  unknown.wireless = [](const std::string & name) {
      return name == "veth1" ? std::nullopt : std::optional<bool>(name == "wlan0");
    };
  here = wireless_sockets(sample, unknown);
  ASSERT_TRUE(here);
  EXPECT_EQ(here->udp_ports, (std::set<uint32_t>{7400, 7410, 7412}));
  EXPECT_TRUE(here->udp6_ports.empty());
  EXPECT_TRUE(here->multicast6_ports.empty());
  // ... and of an interface with an IPv4 address too: unknown, also when its IPv6 row comes
  // first
  unknown = wireless_host(Interfaces{kLo, kEth, wlan6, kWlan});
  unknown.wireless = [](const std::string & name) {
      return name == "wlan0" ? std::nullopt : std::optional<bool>(false);
    };
  EXPECT_FALSE(wireless_sockets(sample, unknown));
}

TEST(Wireless, TheToolsOwnSocketsAreLeftOut)   // #387
{
  using Interfaces = std::vector<LocalInterface>;
  const LocalInterface wlan6{"wlan0", "2001:db8::7", true, true, true, false, true};
  // a port only the tool holds is gone: a participant announced on it with this host id is
  // not in this namespace, as Fast DDS binds a unicast port without address reuse
  auto sample = sockets();
  sample.udp6 = std::vector<UdpSocket>{{7400, 11, 0, "::"}, {7420, 18, 0, "::"}};
  sample.own_inodes = std::set<uint64_t>{8, 9, 18};
  auto here = wireless_sockets(sample, wireless_host(Interfaces{kLo, kEth, kWlan, wlan6}));
  ASSERT_TRUE(here);
  EXPECT_EQ(here->udp_ports.count(7420), 0u);
  EXPECT_EQ(here->udp_ports.count(7650), 0u);
  EXPECT_EQ(here->udp6_ports, (std::set<uint32_t>{7400}));
  // a port with a socket of the tool and one of another process stays, of either family (a
  // synthetic pair: without address reuse the kernel refuses it next to the tool's socket on
  // every address, 0.0.0.0 or ::)
  sample.udp->push_back({7420, 19, 0, "192.168.7.7"});
  sample.udp6->push_back({7420, 20, 0, "::"});
  here = wireless_sockets(sample, wireless_host(Interfaces{kLo, kEth, kWlan, wlan6}));
  ASSERT_TRUE(here);
  EXPECT_EQ(here->udp_ports, (std::set<uint32_t>{7400, 7410, 7412, 7420}));
  EXPECT_EQ(here->udp6_ports, (std::set<uint32_t>{7400, 7420}));
  // the multicast ports have the other process's socket only when it is on every address
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400, 7410}));
  EXPECT_EQ(here->multicast6_ports, (std::set<uint32_t>{7400, 7420}));
}

namespace
{

/// A group as /proc/net/igmp prints it on this host: the network-order address as a u32 of
/// this host, %08X.
std::string igmp_hex(const char * group)
{
  in_addr in{};
  EXPECT_EQ(::inet_pton(AF_INET, group, &in), 1) << group;
  char buf[9] = {};
  std::snprintf(buf, sizeof(buf), "%08X", static_cast<unsigned>(in.s_addr));
  return buf;
}

/// /proc/net/igmp with these interfaces, each with 224.0.0.1 and the groups given.
std::string igmp(const std::vector<std::pair<std::string, std::vector<const char *>>> & rows)
{
  std::string out = "Idx\tDevice    : Count Querier\tGroup    Users Timer\tReporter\n";
  int index = 1;
  for (const auto & row : rows) {
    char head[64] = {};
    std::snprintf(
      head, sizeof(head), "%d\t%-10s: %5zu %7s\n", index++, row.first.c_str(),
      row.second.size() + 1, "V3");
    out += head;
    std::vector<const char *> groups{"224.0.0.1"};
    groups.insert(groups.end(), row.second.begin(), row.second.end());
    for (const char * g : groups) {
      out += "\t\t\t\t" + igmp_hex(g) + "     1 0:00000000\t\t0\n";
    }
  }
  return out;
}

}  // namespace

TEST(Wireless, TheGroupsOfIgmp)   // #387
{
  // as a little-endian host prints them: the bytes of the address reversed
  const std::string little =
    "Idx\tDevice    : Count Querier\tGroup    Users Timer\tReporter\n"
    "1\tlo        :     1      V3\n"
    "\t\t\t\t010000E0     1 0:00000000\t\t0\n"
    "2\twlan0     :     3      V3\n"
    "\t\t\t\t0100FFEF     2 0:00000000\t\t0\n"
    "\t\t\t\tFB0000E0     1 0:00000000\t\t0\n"
    "\t\t\t\t010000E0     1 0:00000000\t\t0\n"
    "3\tlongname15chars:     1      V3\n"
    "\t\t\t\t010000E0     1 0:00000000\t\t0\n";
  if (htonl(1) != 1) {
    EXPECT_EQ(igmp_hex("239.255.0.1"), "0100FFEF");
    const auto table = parse_igmp(little);
    ASSERT_TRUE(table);
    EXPECT_EQ(
      *table, (MulticastMemberships{{"lo", {"224.0.0.1"}},
        {"wlan0", {"239.255.0.1", "224.0.0.251", "224.0.0.1"}},
        {"longname15chars", {"224.0.0.1"}}}));
  }
  // as this host prints them, whatever its byte order
  const auto table = parse_igmp(igmp({{"eth0", {}}, {"wlan0", {"239.255.0.1"}}}));
  ASSERT_TRUE(table);
  EXPECT_EQ(
    *table, (MulticastMemberships{{"eth0", {"224.0.0.1"}},
      {"wlan0", {"224.0.0.1", "239.255.0.1"}}}));
  // no interface; a line that cannot be parsed leaves the whole table unset
  EXPECT_EQ(
    parse_igmp("Idx\tDevice    : Count Querier\tGroup    Users Timer\tReporter\n"),
    MulticastMemberships{});
  EXPECT_FALSE(parse_igmp(""));
  EXPECT_FALSE(parse_igmp("2\twlan0     :     3      V3\n"));   // no header
  // a group of no interface, of 7 digits, not hexadecimal; an interface without an index, a
  // tab or a colon
  const std::vector<std::string> unparsed{
    "\t\t\t\t010000E0     1 0:00000000\t\t0\n",
    "2\twlan0     :     3      V3\n\t\t\t\t10000E0     1 0:0\t\t0\n",
    "2\twlan0     :     3      V3\n\t\t\t\tG10000E0     1 0:0\t\t0\n",
    "x\twlan0     :     3      V3\n",
    "2 wlan0     :     3      V3\n",
    "2\twlan0          3      V3\n"};
  for (const auto & bad : unparsed) {
    EXPECT_FALSE(parse_igmp(little.substr(0, little.find('\n') + 1) + bad)) << bad;
  }
}

TEST(Wireless, TheGroupsOfIgmp6)   // #387
{
  const auto table = parse_igmp6(
    "1    lo              ff020000000000000000000000000001     1 0000000C 0\n"
    "3    wlan0           ff1e0000000000000000ffffefff0001     1 00000004 0\n"
    "3    wlan0           ff020000000000000000000000000001     1 0000000C 0\n");
  ASSERT_TRUE(table);
  EXPECT_EQ(
    *table, (MulticastMemberships{{"lo", {"ff02::1"}},
      {"wlan0", {"ff1e::ffff:efff:1", "ff02::1"}}}));
  EXPECT_EQ(parse_igmp6(""), MulticastMemberships{});
  const std::vector<std::string> unparsed{
    "3    wlan0           ff1e0000000000000000ffffefff001     1 00000004 0\n",
    "3    wlan0           ff1e0000000000000000ffffefff000g     1 00000004 0\n",
    "x    wlan0           ff1e0000000000000000ffffefff0001     1 00000004 0\n",
    "3    wlan0\n"};
  for (const auto & bad : unparsed) {
    EXPECT_FALSE(parse_igmp6(bad)) << bad;
  }
}

TEST(Wireless, NoGroupOnTheWifiVetoesASocketOnEveryAddress)   // #387
{
  using Interfaces = std::vector<LocalInterface>;
  const LocalInterface wlan6{"wlan0", "2001:db8::7", true, true, true, false, true};
  const LocalInterface eth6{"eth0", "2001:db8::5", true, true, true, false, true};
  auto sample = sockets();
  sample.udp6 = std::vector<UdpSocket>{
    {7400, 11, 0, "::"}, {7410, 12, 0, "::"}, {7400, 16, 0, "ff1e::ffff:efff:1"}};
  const auto host = wireless_host(Interfaces{kLo, kEth, eth6, kWlan, wlan6});
  // the group on the Wi-Fi: as without the table
  sample.igmp = parse_igmp(igmp({{"lo", {}}, {"eth0", {}}, {"wlan0", {"239.255.0.1"}}}));
  sample.igmp6 = MulticastMemberships{
    {"lo", {"ff02::1"}}, {"eth0", {"ff02::1"}}, {"wlan0", {"ff02::1", "ff1e::ffff:efff:1"}}};
  ASSERT_TRUE(sample.igmp);
  auto here = wireless_sockets(sample, host);
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400, 7410}));
  EXPECT_EQ(here->multicast6_ports, (std::set<uint32_t>{7400, 7410}));
  // ... written otherwise, the same address
  sample.igmp6 = MulticastMemberships{{"wlan0", {"ff1e:0::ffff:efff:0001"}}};
  here = wireless_sockets(sample, host);
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast6_ports, (std::set<uint32_t>{7400, 7410}));
  // the group on the Ethernet only: a socket on every address is not counted, one on the
  // group is; the unicast ports stay
  sample.igmp = parse_igmp(igmp({{"lo", {}}, {"eth0", {"239.255.0.1"}}, {"wlan0", {}}}));
  sample.igmp6 = MulticastMemberships{
    {"eth0", {"ff02::1", "ff1e::ffff:efff:1"}}, {"wlan0", {"ff02::1"}}};
  here = wireless_sockets(sample, host);
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400}));   // the socket on the group
  EXPECT_EQ(here->multicast6_ports, (std::set<uint32_t>{7400}));
  EXPECT_EQ(here->udp_ports, (std::set<uint32_t>{7400, 7410, 7412}));
  EXPECT_EQ(here->udp6_ports, (std::set<uint32_t>{7400, 7410}));
  // each family by its own table: the IPv4 group joined, the IPv6 one not
  sample.igmp = parse_igmp(igmp({{"wlan0", {"239.255.0.1"}}}));
  here = wireless_sockets(sample, host);
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400, 7410}));
  EXPECT_EQ(here->multicast6_ports, (std::set<uint32_t>{7400}));
  // another group on the Wi-Fi is not the one of SPDP
  sample.igmp = parse_igmp(igmp({{"wlan0", {"239.255.0.2", "224.0.0.251"}}}));
  here = wireless_sockets(sample, host);
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400}));
  // an alias is its interface
  const LocalInterface wlan_alias{"wlan0:1", "192.168.9.9", false, true, true, false, true};
  here = wireless_sockets(sample, wireless_host(Interfaces{kLo, kEth, wlan_alias}));
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400}));

  // no veto: a table that cannot be read or parsed, or without a wireless interface
  sample.igmp.reset();
  sample.igmp6.reset();
  here = wireless_sockets(sample, host);
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400, 7410}));
  EXPECT_EQ(here->multicast6_ports, (std::set<uint32_t>{7400, 7410}));
  sample.igmp = parse_igmp(igmp({{"lo", {}}, {"eth0", {}}}) + "\t\t\t\tbad\n");
  EXPECT_FALSE(sample.igmp);
  sample.igmp = parse_igmp(igmp({{"lo", {}}, {"eth0", {"239.255.0.1"}}}));
  sample.igmp6 = MulticastMemberships{{"eth0", {"ff1e::ffff:efff:1"}}};
  here = wireless_sockets(sample, host);
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400, 7410}));
  EXPECT_EQ(here->multicast6_ports, (std::set<uint32_t>{7400, 7410}));
  // one of two Wi-Fis missing from the table is enough
  const LocalInterface wlan2{"wlan2", "192.168.10.10", false, true, true, false, true};
  sample.igmp = parse_igmp(igmp({{"wlan0", {}}}));
  here = wireless_sockets(sample, wireless_host(Interfaces{kLo, kEth, kWlan, wlan2}));
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400, 7410}));
  sample.igmp = parse_igmp(igmp({{"wlan0", {}}, {"wlan2", {}}}));
  here = wireless_sockets(sample, wireless_host(Interfaces{kLo, kEth, kWlan, wlan2}));
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400}));
  // the group on one of the two Wi-Fis: no veto
  sample.igmp = parse_igmp(igmp({{"wlan0", {}}, {"wlan2", {"239.255.0.1"}}}));
  here = wireless_sockets(sample, wireless_host(Interfaces{kLo, kEth, kWlan, wlan2}));
  ASSERT_TRUE(here);
  EXPECT_EQ(here->multicast_ports, (std::set<uint32_t>{7400, 7410}));
}

/// What /sys says: "wlan0" and "eth0" only, and nothing of any other name.
std::optional<bool> only_the_interfaces(const std::string & name)
{
  if (name == "wlan0") {return true;}
  if (name == "eth0") {return false;}
  return std::nullopt;
}

TEST(Wireless, AnAliasIsTheInterfaceOfItsLabel)   // #253
{
  using Interfaces = std::vector<LocalInterface>;
  // getifaddrs() gives a second IPv4 address under a label, "wlan0:1"; /sys has "wlan0" only
  const LocalInterface wlan_alias{"wlan0:1", "192.168.9.9", false, true, true, false, true};
  const LocalInterface eth_alias{"eth0:backup", "10.0.0.5", false, true, true, false, true};
  auto sample = sockets();
  sample.udp->push_back({7430, 10, 0, "192.168.9.9"});
  // the alias of a Wi-Fi is wireless: its address, and every address while it is up
  auto here = wireless_host(Interfaces{kLo, kEth, wlan_alias});
  here.wireless = only_the_interfaces;
  auto found = wireless_sockets(sample, here);
  ASSERT_TRUE(found);
  EXPECT_EQ(found->udp_ports, (std::set<uint32_t>{7400, 7410, 7430}));
  EXPECT_EQ(found->local_addresses.count("192.168.9.9"), 1u);
  // the alias of an Ethernet is known not to be: the host is not silenced, and has no port
  here = wireless_host(Interfaces{kLo, kEth, eth_alias});
  here.wireless = only_the_interfaces;
  found = wireless_sockets(sample, here);
  ASSERT_TRUE(found);
  EXPECT_TRUE(found->udp_ports.empty());
  // both, with the Wi-Fi itself
  here = wireless_host(Interfaces{kLo, kEth, eth_alias, kWlan, wlan_alias});
  here.wireless = only_the_interfaces;
  found = wireless_sockets(sample, here);
  ASSERT_TRUE(found);
  EXPECT_EQ(found->udp_ports, (std::set<uint32_t>{7400, 7410, 7412, 7430}));
}

TEST(Wireless, TheSocketsOfThisHost)   // #253
{
  // the real files: whatever this host has, the function answers or says it does not know,
  // and a container with loopback only has no wireless port
  WirelessHost here;
  here.interfaces = local_interfaces;
  here.wireless = [](const std::string & name) {return is_wireless_interface(name);};
  const auto sample = sample_host();
  const auto found = wireless_sockets(sample, here);
  const auto interfaces = local_interfaces();
  ASSERT_TRUE(interfaces);
  const bool only_loopback = std::all_of(
    interfaces->begin(), interfaces->end(), [](const LocalInterface & i) {return i.loopback;});
  if (only_loopback && sample.udp) {
    ASSERT_TRUE(found);
    EXPECT_TRUE(found->udp_ports.empty());
    EXPECT_EQ(found->local_addresses.count("127.0.0.1"), 1u);
  }
}

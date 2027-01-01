// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/model.hpp"
#include "fastdds_transport_viz/parse_json.hpp"
#include "fastdds_transport_viz/render.hpp"
#include "fastdds_transport_viz/verdict.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{
Endpoint ep(bool writer, const std::string & guid, const std::string & node, LocatorKind kind)
{
  Endpoint e;
  e.is_writer = writer;
  e.guid = guid;
  e.node_name = node;
  e.host_id = {1, 2, 3, 4};
  e.dds_topic = "rt/chatter";
  e.dds_type = "std_msgs::msg::dds_::String_";
  e.ros_topic = "/chatter";
  e.ros_type = "std_msgs/msg/String";
  e.unicast.push_back(Locator{kind, kind == LocatorKind::SHM ? "" : "10.0.0.1", 7411});
  e.qos.data_sharing = DataSharingKind::Off;
  return e;
}

Snapshot snapshot()
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  s.endpoints.push_back(ep(true, "W1", "/talker", LocatorKind::SHM));
  s.endpoints.push_back(ep(false, "R1", "/listener", LocatorKind::SHM));
  s.topics = summarize(s.endpoints);
  return s;
}
}  // namespace

TEST(VisibleWidth, IgnoresEscapesAndCountsUtf8)
{
  EXPECT_EQ(visible_width("abc"), 3u);
  EXPECT_EQ(visible_width("\033[32mabc\033[0m"), 3u);
  EXPECT_EQ(visible_width("a…b"), 3u);
}

TEST(TruncateVisible, CutsAndKeepsEscapes)
{
  EXPECT_EQ(truncate_visible("abcdef", 0), "abcdef");
  EXPECT_EQ(truncate_visible("abc", 5), "abc");
  auto t = truncate_visible("\033[32mabcdef\033[0m", 4);
  EXPECT_EQ(visible_width(t), 4u);
  EXPECT_NE(t.find("\033[32m"), std::string::npos);
  EXPECT_EQ(t.substr(t.size() - 4), "\033[0m");   // always reset at the end
}

TEST(RenderTable, PlainHasNoEscapes)
{
  auto out = render_table(snapshot(), RenderOptions{});
  EXPECT_EQ(out.find('\033'), std::string::npos);
  EXPECT_NE(out.find("/chatter"), std::string::npos);
  EXPECT_NE(out.find("SHM x1"), std::string::npos);
}

TEST(RenderTable, ColorPaintsTransports)
{
  RenderOptions opt;
  opt.color = true;
  auto out = render_table(snapshot(), opt);
  EXPECT_NE(out.find("\033[32mSHM\033[0m x1"), std::string::npos);
}

TEST(RenderTable, WatchMarksGhostsAndSummary)
{
  auto snap = snapshot();
  WatchDecorations w;
  w.marks[pair_key(snap.topics[0], snap.topics[0].pairs[0])] = '+';
  w.ghosts.push_back(
    GhostPair{PairKey{"/chatter", "W1", "R9"}, "std_msgs/msg/String",
      "/talker@local", "/old_listener@local", "UDPv4"});
  w.ghosts.push_back(
    GhostPair{PairKey{"/gone", "W5", "R5"}, "std_msgs/msg/Int32",
      "/a@local", "/b@local", "SHM"});
  w.summary = "+1 pair  -2 pairs";
  RenderOptions opt;
  opt.verbose = true;
  opt.watch = &w;
  auto out = render_table(snap, opt);
  EXPECT_NE(out.find("+  /chatter"), std::string::npos);          // topic row marked
  EXPECT_NE(out.find("/old_listener@local"), std::string::npos);  // ghost pair under its topic
  EXPECT_NE(out.find("(removed)"), std::string::npos);
  EXPECT_NE(out.find("/gone"), std::string::npos);                // orphan ghost topic row
  EXPECT_NE(out.find("changes: +1 pair  -2 pairs"), std::string::npos);
  EXPECT_EQ(out.find('\033'), std::string::npos);                  // no color requested
}

TEST(RenderTable, MaxWidthTruncatesEveryLine)
{
  RenderOptions opt;
  opt.verbose = true;
  opt.explain = true;
  opt.max_width = 30;
  auto snap = snapshot();
  snap.stats.enabled = true;               // footer lines must be cut as well
  snap.shm.available = true;
  snap.shm.path = "/dev/shm";
  snap.shm.total_bytes = 1000000;
  snap.shm.warnings = {"shm-stale-files"};
  snap.shm.stale_segments = 3;
  WatchDecorations w;
  w.summary = "+1 pair  -1 pair  ~1 changed and a very long summary";
  opt.watch = &w;
  auto out = render_table(snap, opt);
  EXPECT_NE(out.find("shared memory:"), std::string::npos);
  size_t start = 0;
  while (start < out.size()) {
    size_t end = out.find('\n', start);
    if (end == std::string::npos) {end = out.size();}
    EXPECT_LE(visible_width(out.substr(start, end - start)), 30u);
    start = end + 1;
  }
}

// ---- statistics cells, footers and legend ------------------------------------------

namespace
{
Snapshot stats_snapshot()
{
  Snapshot s = snapshot();
  s.stats.enabled = true;
  s.stats.samples = 12;
  s.stats.participants_with_stats.insert("P1");
  s.endpoints[0].participant_guid_prefix = "P1";
  s.endpoints[1].unicast[0].port = 7413;   // another participant, so another SHM port
  s.topics = summarize(s.endpoints);
  return s;
}
Pair & only_pair(Snapshot & s) {return s.topics[0].pairs[0];}
}  // namespace

TEST(RenderTable, MeasuredCellValues)
{
  RenderOptions opt;
  opt.verbose = true;
  auto s = stats_snapshot();
  // n/a: the writer's participant publishes no statistics
  only_pair(s).measured.available = false;
  EXPECT_NE(render_table(s, opt).find("measured=n/a"), std::string::npos);
  // none / none(delivered)
  only_pair(s).measured.available = true;
  EXPECT_NE(render_table(s, opt).find("measured=none "), std::string::npos);
  only_pair(s).measured.delivered = true;
  EXPECT_NE(render_table(s, opt).find("measured=none(delivered)"), std::string::npos);
  // transports known, no packets in the window: unmeasured with a delivery proof (#149),
  // idle without one
  only_pair(s).measured.transports = {Transport::SHM};
  EXPECT_NE(
    render_table(s, opt).find("measured=SHM (unmeasured, delivered)"), std::string::npos);
  only_pair(s).measured.delivered = false;
  EXPECT_NE(render_table(s, opt).find("measured=SHM (idle)"), std::string::npos);
  only_pair(s).measured.delivered = true;
  // packets and bytes with SI formatting
  only_pair(s).measured.packets = 148;
  only_pair(s).measured.bytes = 7.63e6;
  auto out = render_table(s, opt);
  EXPECT_NE(out.find("measured=SHM 148pkt 7.63 MB"), std::string::npos);
  EXPECT_NE(out.find("statistics: 12 samples from 1 participant(s)"), std::string::npos);
}

TEST(RenderTable, StatisticsFooterCountsWhatTheToolLost)
{
  auto s = stats_snapshot();
  s.stats.samples_lost = 40;
  s.stats.samples_rejected = 2;
  // not the tool falling behind: out of the count and out of the warning
  s.stats.samples_lost_at_start = 900;
  s.stats.pairs_delivered = 40;
  s.stats.pairs_delivered_unmeasured = 3;
  s.stats.warnings = {"stats-samples-lost"};
  auto out = render_table(s, RenderOptions{});
  EXPECT_NE(
    out.find("statistics: 12 samples from 1 participant(s), 42 sample(s) lost"),
    std::string::npos) << out;
  EXPECT_NE(
    out.find(
      "!stats-samples-lost: 3 of 40 pairs with proven deliveries show no measured packet"),
    std::string::npos) << out;
  EXPECT_EQ(out.find("900"), std::string::npos) << out;

  // #152: the pairs no lost sample explains are named by their own warning
  s.stats.pairs_delivered_absent = 2;
  s.stats.warnings = {"stats-samples-lost", "rtps-sent-absent"};
  out = render_table(s, RenderOptions{});
  EXPECT_NE(out.find("!stats-samples-lost: 1 of 40 pairs"), std::string::npos) << out;
  EXPECT_NE(
    out.find(
      "!rtps-sent-absent: 2 of 40 pairs with proven deliveries show no measured packet and "
      "no lost sample explains it"),
    std::string::npos) << out;
  s.stats.pairs_delivered_absent = 0;
  s.stats.warnings = {"stats-samples-lost"};

  // a document written before #147 warns without the count
  s.stats.pairs_delivered_unmeasured = 0;
  out = render_table(s, RenderOptions{});
  EXPECT_NE(
    out.find("!stats-samples-lost: a pair can show no measurement although it carries traffic"),
    std::string::npos) << out;

  // #147: the loss is still reported when it cost no measurement, the warning is not
  s.stats.warnings.clear();
  out = render_table(s, RenderOptions{});
  EXPECT_NE(out.find("42 sample(s) lost"), std::string::npos) << out;
  EXPECT_EQ(out.find("stats-samples-lost"), std::string::npos) << out;

  // nothing lost: no number, no warning line
  s.stats.samples_lost = 0;
  s.stats.samples_rejected = 0;
  s.stats.warnings.clear();
  out = render_table(s, RenderOptions{});
  EXPECT_NE(out.find("statistics: 12 samples from 1 participant(s)"), std::string::npos) << out;
  EXPECT_EQ(out.find("sample(s) lost"), std::string::npos) << out;
  EXPECT_EQ(out.find("stats-samples-lost"), std::string::npos) << out;
}

TEST(RenderTable, StatisticsFooterNamesTheLatencyLossApart)
{
  // #141: best-effort by design, so the number is reported but is not the tool falling behind
  auto s = stats_snapshot();
  s.stats.samples_lost = 1040;
  s.stats.samples_lost_latency = 1000;
  s.stats.samples_rejected = 2;
  auto out = render_table(s, RenderOptions{});
  EXPECT_NE(
    out.find(
      "statistics: 12 samples from 1 participant(s), 42 sample(s) lost, "
      "1000 latency sample(s) lost"),
    std::string::npos) << out;
  // no warning: nothing here says a pair went unmeasured
  EXPECT_EQ(out.find("stats-samples-lost"), std::string::npos) << out;
}

TEST(RenderTable, StatisticsHintWhenNoParticipantPublishes)
{
  auto s = stats_snapshot();
  s.stats.participants_with_stats.clear();
  auto out = render_table(s, RenderOptions{});
  EXPECT_NE(out.find("start the observed nodes with FASTDDS_STATISTICS"), std::string::npos);
}

// #86: the Discovery Server line, verbose only
TEST(RenderTable, DiscoveryFooterNamesTheServersAndTheirClients)
{
  auto s = snapshot();
  Participant server;
  server.guid_prefix = "44.53.00.5f";
  server.discovery_protocol = "SERVER";
  server.name = "DiscoveryServerAuto";
  server.metatraffic_locators = {Locator{LocatorKind::UDPv4, "127.0.0.1", 11811}};
  Participant client;
  client.guid_prefix = "01.0f.aa";
  client.discovery_protocol = "SUPER_CLIENT";
  client.discovery_server = "44.53.00.5f";
  Participant unattributed;
  unattributed.guid_prefix = "01.0f.bb";
  unattributed.discovery_protocol = "SUPER_CLIENT";
  s.participants = {server, client, unattributed};
  s.discovery.observer_protocol = "SUPER_CLIENT";
  s.discovery.easy_mode = "127.0.0.1";
  EXPECT_EQ(render_table(s, RenderOptions{}).find("discovery:"), std::string::npos);
  RenderOptions opt;
  opt.verbose = true;
  const auto out = render_table(s, opt);
  EXPECT_NE(
    out.find(
      "discovery: SUPER_CLIENT (Easy Mode, ROS2_EASY_MODE=127.0.0.1); servers: "
      "DiscoveryServerAuto (44.53.00.5f, UDPv4 127.0.0.1:11811) serving 1 participant(s)"),
    std::string::npos) << out;
  // a client of ROS_DISCOVERY_SERVER names the servers it was given, and a nameless server
  s.discovery.easy_mode.clear();
  s.discovery.discovery_servers = {Locator{LocatorKind::UDPv4, "10.0.0.1", 11811}};
  s.participants[0].name.clear();
  const auto ds = render_table(s, opt);
  EXPECT_NE(
    ds.find("discovery: SUPER_CLIENT of UDPv4 10.0.0.1:11811; servers: Discovery Server ("),
    std::string::npos) << ds;
  // a plain observation of a server-less system says nothing, an old document neither
  s.participants.clear();
  s.discovery.observer_protocol = "SIMPLE";
  s.discovery.discovery_servers.clear();
  EXPECT_EQ(render_table(s, opt).find("discovery:"), std::string::npos);
  s.discovery.observer_protocol = "CLIENT";
  EXPECT_NE(
    render_table(s, opt).find("discovery: CLIENT; no server discovered"),
    std::string::npos);
}

TEST(RenderTable, SharedMemoryFooterAndWarnings)
{
  auto s = snapshot();
  s.shm.available = true;
  s.shm.path = "/dev/shm";
  s.shm.total_bytes = 16668618752ull;
  s.shm.used_bytes = 396000000ull;
  s.shm.free_bytes = s.shm.total_bytes - s.shm.used_bytes;
  s.shm.fastdds_bytes = 63400000ull;
  s.shm.segments = 114; s.shm.stale_segments = 110;
  s.shm.ports = 14; s.shm.stale_ports = 7;
  s.shm.datasharing_histories = 1; s.shm.datasharing_unmatched = 1;
  s.shm.datasharing_notifications = 2;
  s.shm.checked_ports = {7411, 7413}; s.shm.missing_ports = {7413};
  s.shm.other_host_participants = 2;
  s.shm.nodes_visible = false;
  s.shm.warnings = {"shm-not-visible", "shm-stale-files", "shm-nearly-full"};
  RenderOptions opt;
  opt.color = true;
  opt.explain = true;
  auto out = render_table(s, opt);
  EXPECT_NE(
    out.find("shared memory: \033[0m/dev/shm 396 MB used of 16.7 GB (16.3 GB free)"),
    std::string::npos);
  EXPECT_NE(
    out.find(
      "63.4 MB in 114 segment(s) (110 stale), 14 port(s) (7 stale), "
      "1 data-sharing history (1 unmatched), 2 data-sharing notification(s)"),
    std::string::npos);
  EXPECT_NE(
    out.find(
      "\033[33m!shm-stale-files\033[0m: 117 file(s) without a living owner, "
      "run 'fastdds shm clean'"),
    std::string::npos);
  EXPECT_NE(
    out.find(
      "  !shm-not-visible: 1 of 2 SHM port(s) of the nodes not open here "
      "(other IPC namespace), 2 participant(s) on another host id"),
    std::string::npos);
  EXPECT_NE(
    out.find(
      "\033[33m!shm-nearly-full\033[0m: Fast DDS cannot create segments when /dev/shm is full"),
    std::string::npos);
  EXPECT_EQ(out.find("SHM segment of the profile"), std::string::npos);
  // the profile's segment that no longer fits (#252); one that fits is not said
  s.host.profile = ProfileLimits{};
  s.host.profile->shm_segment_bytes = s.shm.free_bytes;
  EXPECT_EQ(render_table(s, opt).find("SHM segment of the profile"), std::string::npos);
  s.host.profile->shm_segment_bytes = 17179869184ull;
  EXPECT_NE(
    render_table(s, opt).find(
      "is full; less is free than one SHM segment of the profile (17.2 GB)\n"),
    std::string::npos);
  // the legend lists the shm warnings and the pair's reason codes
  EXPECT_NE(out.find("Reason codes:"), std::string::npos);
  EXPECT_NE(out.find("  shm-stale-files\n"), std::string::npos);
  EXPECT_NE(out.find("  both-shm-locators\n"), std::string::npos);
  EXPECT_NE(out.find("Legend: '?' after a transport"), std::string::npos);

  s.shm.available = false;
  EXPECT_EQ(render_table(s, RenderOptions{}).find("shared memory:"), std::string::npos);
}

TEST(RenderTable, GhostRowsCarryStatsCellAndEmptyTopicsMessage)
{
  auto s = stats_snapshot();
  WatchDecorations w;
  w.ghosts.push_back(
    GhostPair{PairKey{"/chatter", "W1", "R9"}, "std_msgs/msg/String",
      "/talker@local", "/old@local", "SHM"});
  RenderOptions opt;
  opt.verbose = true;
  opt.watch = &w;
  auto out = render_table(s, opt);
  EXPECT_NE(out.find("/old@local"), std::string::npos);
  EXPECT_NE(out.find("(removed)"), std::string::npos);

  Snapshot empty;
  empty.domain = 7;
  EXPECT_NE(
    render_table(empty, RenderOptions{}).find("(no endpoints discovered in domain 7)"),
    std::string::npos);
}

TEST(RenderTable, HostLabelsAndWarningsInColor)
{
  auto s = snapshot();
  s.endpoints[0].host_id = {5, 5, 5, 5};   // writer on an unnamed other host
  s.endpoints[1].host_id = {9, 9, 9, 9};   // reader on a host known from PHYSICAL_DATA
  s.endpoints[1].host_name = "robot:123456";
  s.endpoints[1].process = "42";
  s.topics = summarize(s.endpoints);
  s.topics[0].pairs[0].verdict.warnings.push_back("some-warning");
  RenderOptions opt;
  opt.verbose = true;
  opt.color = true;
  opt.host_labels["09090909"] = "unused-when-host-name-known";
  auto out = render_table(s, opt);
  EXPECT_NE(out.find("/listener@robot(42)"), std::string::npos);
  EXPECT_NE(out.find("/talker@host:05050505"), std::string::npos);
  EXPECT_NE(out.find("!some-warning"), std::string::npos);
  EXPECT_EQ(out.find("m!some-warning"), std::string::npos) << "an unknown code is info: plain";
  opt.host_labels["05050505"] = "named-host";
  EXPECT_NE(render_table(s, opt).find("/talker@named-host"), std::string::npos);
}

TEST(RenderTable, TransportColorsLikelyMarkAndTopicMarkPriority)
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  auto w = ep(true, "W1", "/talker", LocatorKind::UDPv6);
  w.unicast.push_back(Locator{LocatorKind::TCPv4, "10.0.0.1", 7411});
  w.unicast.push_back(Locator{LocatorKind::SHM, "", 7411});
  w.qos.data_sharing = DataSharingKind::On;
  w.qos.data_sharing_domains = {1};
  auto r6 = ep(false, "R6", "/l6", LocatorKind::UDPv6);
  r6.host_id = {9, 9, 9, 9};
  auto rt = ep(false, "RT", "/lt", LocatorKind::TCPv4);
  rt.host_id = {8, 8, 8, 8};
  auto rd = ep(false, "RD", "/ld", LocatorKind::SHM);
  rd.qos.data_sharing = DataSharingKind::On;
  rd.qos.data_sharing_domains = {1};
  s.endpoints = {w, r6, rt, rd};
  s.topics = summarize(s.endpoints);
  ASSERT_EQ(s.topics[0].pairs.size(), 3u);
  WatchDecorations deco;
  deco.marks[pair_key(s.topics[0], s.topics[0].pairs[0])] = '~';
  deco.marks[pair_key(s.topics[0], s.topics[0].pairs[1])] = '-';
  RenderOptions opt;
  opt.color = true;
  opt.verbose = true;
  opt.watch = &deco;
  auto out = render_table(s, opt);
  EXPECT_NE(out.find("\033[36mUDPv6\033[0m"), std::string::npos);
  EXPECT_NE(out.find("\033[35mTCPv4\033[0m"), std::string::npos);
  EXPECT_NE(out.find("\033[33mDATA_SHARING?\033[0m"), std::string::npos);   // likely
  EXPECT_NE(out.find("\033[33m~\033[0m"), std::string::npos);               // changed mark
  EXPECT_NE(out.find("\033[2m-\033[0m"), std::string::npos);                // removed mark
  // the topic row carries '~' (no '+' among its pairs)
  // under the two lines of the head
  auto topic_row = out.substr(out.find("\n", out.find("WRITER -> READER")) + 1);
  EXPECT_EQ(topic_row.find("\033[33m~\033[0m"), 0u);
  deco.marks[pair_key(s.topics[0], s.topics[0].pairs[2])] = '+';
  out = render_table(s, opt);
  topic_row = out.substr(out.find("\n", out.find("WRITER -> READER")) + 1);
  EXPECT_EQ(topic_row.find("\033[32m+\033[0m"), 0u);
}

TEST(RenderTable, LatencyColumn)
{
  RenderOptions opt;
  opt.verbose = true;
  auto s = stats_snapshot();
  auto out = render_table(s, opt);
  EXPECT_NE(out.find("LATENCY  HZ  LOSS  REASON"), std::string::npos);
  EXPECT_EQ(out.find("RATE"), std::string::npos) << "#137: the RATE column is gone";
  // no values: a dash under LATENCY, blank under HZ (#284)
  EXPECT_NE(out.find("  SHM        -            "), std::string::npos) << out;
  only_pair(s).measured.latency_available = true;
  only_pair(s).measured.latency.add(0.0004);
  only_pair(s).measured.latency.add(0.0013);
  s.topics[0].latency_available = true;
  s.topics[0].latency = 0.00085;
  out = render_table(s, opt);
  // topic: slowest pair's mean
  EXPECT_NE(out.find("850 µs"), std::string::npos) << out;
  EXPECT_NE(out.find("850 µs (max 1.30 ms)"), std::string::npos) << out;  // pair: mean (max)
  only_pair(s).measured.latency = LatencyStat{};
  only_pair(s).measured.latency.add(-0.002);
  only_pair(s).measured.latency.add(2.5);
  out = render_table(s, opt);
  EXPECT_NE(out.find("1.25 s (max 2.50 s)"), std::string::npos) << out;
  only_pair(s).measured.latency = LatencyStat{};
  only_pair(s).measured.latency.add(-15e-9);
  out = render_table(s, opt);
  EXPECT_NE(out.find("-15.0 ns (max -15.0 ns)"), std::string::npos) << out;
}

TEST(RenderTable, RateColumn)
{
  RenderOptions opt;
  opt.verbose = true;
  auto s = stats_snapshot();
  auto out = render_table(s, opt);
  EXPECT_NE(out.find("LATENCY  HZ  LOSS  REASON"), std::string::npos);
  EXPECT_EQ(out.find("Hz"), std::string::npos) << out;
  only_pair(s).measured.rate_available = true;
  only_pair(s).measured.delivered_per_s = 9.96;
  out = render_table(s, opt);
  EXPECT_NE(out.find("  10.0  "), std::string::npos) << out;   // one decimal below 100
  only_pair(s).measured.delivered_per_s = 120.4;
  out = render_table(s, opt);
  EXPECT_NE(out.find("  120  "), std::string::npos) << out;    // integer from 100
  only_pair(s).measured.rate_lower_bound = true;
  out = render_table(s, opt);
  EXPECT_NE(out.find("  \u2265120  "), std::string::npos) << out;
  // the topic row has none: the rate is per pair
  const auto topic_row = out.substr(0, out.find('\n', out.find("/chatter")));
  EXPECT_EQ(topic_row.find("120"), std::string::npos) << topic_row;
  // without --stats the column stays blank
  s.stats.enabled = false;
  out = render_table(s, opt);
  EXPECT_EQ(out.find("120"), std::string::npos) << out;
}

TEST(RenderTable, LossColumn)
{
  RenderOptions opt;
  opt.verbose = true;
  auto s = stats_snapshot();
  auto out = render_table(s, opt);
  EXPECT_NE(out.find("LATENCY  HZ  LOSS  REASON"), std::string::npos);
  only_pair(s).measured.reliability.available = true;
  only_pair(s).measured.reliability.lost_available = true;
  s.topics[0].reliability_available = true;
  s.topics[0].lost_available = true;
  out = render_table(s, opt);
  // counters present, nothing lost
  EXPECT_NE(out.find("  0  "), std::string::npos) << out;
  only_pair(s).measured.reliability.lost_packets = 3;
  only_pair(s).measured.reliability.resent = 2;
  s.topics[0].lost_packets = 3;
  out = render_table(s, opt);
  EXPECT_NE(out.find("3 lost, 2 resent"), std::string::npos) << out;
  EXPECT_NE(out.find("  3 lost  "), std::string::npos) << out;      // topic row: sums
  only_pair(s).measured.reliability.lost_packets = 0;
  out = render_table(s, opt);
  EXPECT_NE(out.find("  2 resent  "), std::string::npos) << out;
  // the reader's participant does not publish RTPS_LOST: only the lost part is unknown
  only_pair(s).measured.reliability.lost_available = false;
  s.topics[0].lost_available = false;
  out = render_table(s, opt);
  EXPECT_NE(out.find("- lost, 2 resent"), std::string::npos) << out;
  EXPECT_NE(out.find("  - lost  "), std::string::npos) << out;      // topic row
}

TEST(RenderTable, LocatorLineShapes)
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  auto w = ep(true, "W1", "/talker", LocatorKind::UDPv4);
  auto r = ep(false, "R1", "/listener", LocatorKind::UDPv4);
  r.host_id = {9, 9, 9, 9};                                  // different host: no SHM path
  r.unicast[0] = Locator{LocatorKind::UDPv4, "10.0.0.2", 7413};
  s.endpoints = {w, r};
  s.topics = summarize(s.endpoints);
  ASSERT_EQ(s.topics[0].pairs.size(), 1u);

  RenderOptions opt;
  opt.verbose = true;
  EXPECT_EQ(render_table(s, opt).find("locators:"), std::string::npos) <<
    "the line only appears with --locators";

  // no --stats: the selected locator alone, without the word "selected"
  opt.locators = true;
  EXPECT_NE(render_table(s, opt).find("locators: UDPv4 10.0.0.2:7413\n"), std::string::npos);

  // measured on the selected locator: said once
  auto & m = s.topics[0].pairs[0].measured;
  m.available = true;
  m.transports = {Transport::UDPv4};
  m.locators = {MeasuredLocator{Locator{LocatorKind::UDPv4, "10.0.0.2", 7413}, 55, 5500.0}};
  EXPECT_NE(
    render_table(s, opt).find("locators: UDPv4 10.0.0.2:7413 (selected = measured, 55 pkt)"),
    std::string::npos);

  // measured elsewhere: both sides, with the word "selected"
  m.locators = {MeasuredLocator{Locator{LocatorKind::UDPv4, "192.168.1.5", 7413}, 55, 5500.0}};
  EXPECT_NE(
    render_table(s, opt).find(
      "locators: selected UDPv4 10.0.0.2:7413 | measured UDPv4 192.168.1.5:7413 (55 pkt)"),
    std::string::npos);
}

TEST(RenderTable, LocatorLineForShmDataSharingMulticastAndHiddenLocators)
{
  // An SHM locator names a /dev/shm port rather than an address.
  auto s = snapshot();
  RenderOptions opt;
  opt.verbose = true;
  opt.locators = true;
  EXPECT_NE(render_table(s, opt).find("locators: SHM port 7411\n"), std::string::npos);
  auto & m = s.topics[0].pairs[0].measured;
  m.available = true;
  m.transports = {Transport::SHM};
  m.locators = {MeasuredLocator{Locator{LocatorKind::SHM, "", 7411}, 9, 900.0}};
  EXPECT_NE(
    render_table(s, opt).find("locators: SHM port 7411 (selected = measured, 9 pkt)"),
    std::string::npos);

  // DATA_SHARING carries no locator at all, which the line says rather than staying blank
  auto & v = s.topics[0].pairs[0].verdict;
  v.transport = Transport::DataSharing;
  v.locator = Locator{};
  m.available = false;
  m.transports.clear();
  m.locators.clear();
  EXPECT_NE(
    render_table(s, opt).find("locators: DATA_SHARING (no locator)"), std::string::npos);

  // Fast DDS < 2.10 predicts UDPv4 without ever showing the locator it would use
  v.transport = Transport::UDPv4;
  v.locator = Locator{};
  v.reasons = {"same-host-locators-hidden"};
  EXPECT_NE(
    render_table(s, opt).find("locators: UDPv4 (hidden by Fast DDS < 2.10)"), std::string::npos);
  // ... and so does a pair across hosts whose end here shows nothing but SHM (#430)
  v.reasons = {"different-host", "local-locators-hidden"};
  EXPECT_NE(
    render_table(s, opt).find("locators: UDPv4 (hidden by Fast DDS < 2.10)"), std::string::npos);

  // a multicast selection is marked, so a group address is not read as the reader's own
  v.reasons.clear();
  v.locator = Locator{LocatorKind::UDPv4, "239.255.0.1", 7400};
  v.locator_multicast = true;
  EXPECT_NE(
    render_table(s, opt).find("locators: UDPv4 239.255.0.1:7400 (multicast)"),
    std::string::npos);

  // NONE has no path at all: no line
  v.transport = Transport::None;
  EXPECT_EQ(render_table(s, opt).find("locators:"), std::string::npos);
}

TEST(RenderTable, LocatorLineDoesNotWidenThePairColumns)
{
  // The line is emitted raw, not as a row, so a long locator must not shift the columns.
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  auto w = ep(true, "W1", "/talker", LocatorKind::UDPv4);
  auto r = ep(false, "R1", "/listener", LocatorKind::UDPv4);
  r.host_id = {9, 9, 9, 9};
  r.unicast[0] = Locator{LocatorKind::UDPv6, "2001:0db8:0000:0000:0000:0000:0000:0001", 7413};
  w.unicast.push_back(Locator{LocatorKind::UDPv6, "::1", 7411});
  s.endpoints = {w, r};
  s.topics = summarize(s.endpoints);

  RenderOptions opt;
  opt.verbose = true;
  const auto without = render_table(s, opt);
  opt.locators = true;
  const auto with = render_table(s, opt);
  for (const auto & line : {std::string("/talker@local -> /listener@host:09090909")}) {
    EXPECT_NE(with.find(line), std::string::npos);
  }
  EXPECT_NE(with.find("locators: UDPv6 2001:0db8"), std::string::npos);
  // every line that is not the new one is unchanged
  std::string stripped;
  std::istringstream in(with);
  for (std::string line; std::getline(in, line); ) {
    if (line.find("locators:") == std::string::npos) {stripped += line + "\n";}
  }
  EXPECT_EQ(stripped, without);
}

TEST(RenderTable, AdviseLinesUnderPairsAndInTheLegend)
{
  // same host, writer with SHM, reader without: UDPv4 with reader-no-shm-locator (has a
  // remedy) next to same-host-guid and common-udpv4-locator (nothing to change)
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  auto w = ep(true, "W1", "/talker", LocatorKind::UDPv4);
  w.unicast.push_back(Locator{LocatorKind::SHM, "", 7411});
  auto r = ep(false, "R1", "/listener_udp", LocatorKind::UDPv4);
  s.endpoints = {w, r};
  s.topics = summarize(s.endpoints);
  ASSERT_EQ(s.topics[0].pairs.size(), 1u);
  ASSERT_EQ(s.topics[0].pairs[0].verdict.transport, Transport::UDPv4);

  RenderOptions opt;
  opt.verbose = true;
  opt.explain = true;
  const auto without = render_table(s, opt);
  EXPECT_EQ(without.find("    fix "), std::string::npos) << "fix lines only appear with --advise";
  EXPECT_EQ(without.find("      fix: "), std::string::npos);

  opt.advise = true;
  const auto with = render_table(s, opt);
  // one line per code with a remedy, under the pair row, prefixed with the code
  const auto pair_fix =
    with.find("    fix reader-no-shm-locator: Enable SHM on the reader's participant");
  ASSERT_NE(pair_fix, std::string::npos) << with;
  EXPECT_LT(with.find("/talker@local -> /listener_udp@local"), pair_fix);
  EXPECT_EQ(with.find("fix same-host-guid"), std::string::npos);
  EXPECT_EQ(with.find("fix common-udpv4-locator"), std::string::npos);
  // the legend carries the remedy under the code, right after its description
  const auto legend = with.find("\nReason codes:\n");
  ASSERT_NE(legend, std::string::npos);
  EXPECT_NE(
    with.find(
      "  reader-no-shm-locator\n      " + explain("reader-no-shm-locator") + "\n      fix: " +
      *remedy("reader-no-shm-locator") + "\n", legend),
    std::string::npos) << with;
  // and no fix line under a code without a remedy
  const std::string shg = "  same-host-guid\n      " + explain("same-host-guid") + "\n";
  ASSERT_NE(with.find(shg, legend), std::string::npos) << with;
  EXPECT_EQ(with.find(shg + "      fix:", legend), std::string::npos) << with;
}

TEST(RenderTable, AdviseLinesForNoneVerdictsAndNotForGhosts)
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  auto w = ep(true, "W1", "/talker", LocatorKind::UDPv4);
  auto r = ep(false, "R1", "/listener", LocatorKind::UDPv4);
  w.qos.reliability = "BEST_EFFORT";
  r.qos.reliability = "RELIABLE";
  s.endpoints = {w, r};
  s.topics = summarize(s.endpoints);
  ASSERT_EQ(s.topics[0].pairs[0].verdict.transport, Transport::None);

  RenderOptions opt;
  opt.advise = true;
  opt.verbose = true;
  const auto out = render_table(s, opt);
  EXPECT_NE(
    out.find("fix qos-incompatible-reliability: Offer RELIABLE on the writer"),
    std::string::npos) << out;
  EXPECT_EQ(out.find("fix qos-incompatible:"), std::string::npos) <<
    "the warning has no remedy of its own";

  // a ghost pair (removed, still displayed) is gone: nothing to fix
  WatchDecorations deco;
  deco.ghosts.push_back(
    GhostPair{PairKey{"/chatter", "W1", "R9"}, "std_msgs/msg/String",
      "/talker@local", "/gone@local", "UDPv4"});
  opt.watch = &deco;
  const auto watched = render_table(s, opt);
  size_t fixes = 0;
  for (size_t pos = watched.find("fix qos-incompatible-reliability"); pos != std::string::npos;
    pos = watched.find("fix qos-incompatible-reliability", pos + 1))
  {
    ++fixes;
  }
  EXPECT_EQ(fixes, 1u) << watched;
}

TEST(RenderTable, AdviseLinesDoNotWidenThePairColumns)
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  auto w = ep(true, "W1", "/talker", LocatorKind::UDPv4);
  w.unicast.push_back(Locator{LocatorKind::SHM, "", 7411});
  auto r = ep(false, "R1", "/listener_udp", LocatorKind::UDPv4);
  s.endpoints = {w, r};
  s.topics = summarize(s.endpoints);

  RenderOptions opt;
  opt.verbose = true;
  opt.explain = true;
  const auto without = render_table(s, opt);
  opt.advise = true;
  const auto with = render_table(s, opt);
  // every line that is not a fix line is unchanged
  std::string stripped;
  std::istringstream in(with);
  for (std::string line; std::getline(in, line); ) {
    if (line.find("    fix ") == std::string::npos &&
      line.find("      fix: ") == std::string::npos)
    {
      stripped += line + "\n";
    }
  }
  EXPECT_EQ(stripped, without);
}

// ---- decorations of a two-snapshot comparison (transport_viz diff) ---------------------

TEST(ChangesSummary, CountsAndPlurals)
{
  Changes c;
  EXPECT_EQ(changes_summary(c), "none");
  c.added.push_back(PairKey{"/a", "w", "r"});
  EXPECT_EQ(changes_summary(c), "+1 pair");
  c.added.push_back(PairKey{"/b", "w", "r"});
  c.removed.push_back(PairKey{"/c", "w", "r"});
  EXPECT_EQ(changes_summary(c), "+2 pairs  -1 pair");
  c.changed.push_back(PairChange{PairKey{"/d", "w", "r"}, PairState{}, PairState{}});
  EXPECT_EQ(changes_summary(c), "+2 pairs  -1 pair  ~1 changed");
}

TEST(DecorationsFor, MarksAddedAndChangedAndGhostsRemovedFromBefore)
{
  auto before = snapshot();
  before.endpoints.push_back(ep(false, "R2", "/gone", LocatorKind::SHM));
  before.topics = summarize(before.endpoints);
  auto after = snapshot();
  Changes c = diff_snapshots(before, after, KeyMode::Guid);
  ASSERT_EQ(c.removed.size(), 1u);
  c.changed.push_back(
    PairChange{pair_key(after.topics[0], after.topics[0].pairs[0]), PairState{}, PairState{}});
  RenderOptions opt;
  auto deco = decorations_for(c, before, opt);
  EXPECT_EQ(deco.marks.at(pair_key(after.topics[0], after.topics[0].pairs[0])), '~');
  ASSERT_EQ(deco.ghosts.size(), 1u);
  EXPECT_EQ(deco.ghosts[0].reader_label, "/gone@local");
  EXPECT_EQ(deco.ghosts[0].transport_label, "SHM");
  EXPECT_EQ(deco.summary, "-1 pair  ~1 changed");
  opt.verbose = true;
  opt.watch = &deco;
  auto out = render_table(after, opt);
  EXPECT_NE(out.find("~  /chatter"), std::string::npos);
  EXPECT_NE(out.find("/gone@local"), std::string::npos);
  EXPECT_NE(out.find("(removed)"), std::string::npos);
  EXPECT_NE(out.find("changes: -1 pair  ~1 changed"), std::string::npos);
}

TEST(KeepChangedTopics, DropsTopicsWithoutAMarkOrGhost)
{
  auto snap = snapshot();
  snap.endpoints.push_back(ep(true, "W2", "/other_pub", LocatorKind::SHM));
  snap.endpoints.push_back(ep(false, "R2", "/other_sub", LocatorKind::SHM));
  snap.endpoints[2].ros_topic = snap.endpoints[3].ros_topic = "/other";
  snap.endpoints[2].dds_topic = snap.endpoints[3].dds_topic = "rt/other";
  snap.topics = summarize(snap.endpoints);
  ASSERT_EQ(snap.topics.size(), 2u);
  WatchDecorations deco;
  keep_changed_topics(snap, deco);
  EXPECT_TRUE(snap.topics.empty());
  snap.topics = summarize(snap.endpoints);
  deco.marks[pair_key(snap.topics[1], snap.topics[1].pairs[0])] = '+';
  keep_changed_topics(snap, deco);
  ASSERT_EQ(snap.topics.size(), 1u);
  EXPECT_EQ(snap.topics[0].display_topic, "/other");
  // a ghost keeps its topic even without a mark
  snap.topics = summarize(snap.endpoints);
  deco.marks.clear();
  deco.ghosts.push_back(GhostPair{PairKey{"/chatter", "W1", "R9"}, "", "", "", ""});
  keep_changed_topics(snap, deco);
  ASSERT_EQ(snap.topics.size(), 1u);
  EXPECT_EQ(snap.topics[0].display_topic, "/chatter");
}

TEST(WatchState, GhostsComeFromTheFrameKeptByMove)
{
  RenderOptions opt;
  WatchState ws;
  auto first = snapshot();
  first.endpoints.push_back(ep(false, "R2", "/gone", LocatorKind::SHM));
  first.topics = summarize(first.endpoints);
  const Endpoint * writer_before = first.topics[0].pairs[0].writer;
  ws.diff(first, opt);
  EXPECT_EQ(ws.deco.summary, "first frame");
  EXPECT_TRUE(first.changes.removed.empty());
  ws.keep(std::move(first));
  // the summaries of the kept frame still point into its own endpoints (#135: the frame is
  // no longer copied and summarized again)
  ASSERT_EQ(ws.last_snapshot.topics.size(), 1u);
  EXPECT_EQ(ws.last_snapshot.topics[0].pairs[0].writer, writer_before);
  EXPECT_EQ(ws.last_snapshot.topics[0].pairs[0].writer, &ws.last_snapshot.endpoints[0]);

  auto second = snapshot();
  ws.diff(second, opt);
  ASSERT_EQ(second.changes.removed.size(), 1u);
  ASSERT_EQ(ws.deco.ghosts.size(), 1u);
  EXPECT_EQ(ws.deco.ghosts[0].reader_label, "/gone@local");
  EXPECT_EQ(ws.deco.ghosts[0].transport_label, "SHM");
  EXPECT_EQ(ws.deco.summary, "-1 pair");
  ws.keep(std::move(second));

  // the ghost is held for kHoldFrames frames, and a pair that comes back drops it at once
  auto third = snapshot();
  ws.diff(third, opt);
  EXPECT_EQ(ws.deco.ghosts.size(), 1u);
  EXPECT_EQ(ws.deco.summary, "none");
  ws.keep(std::move(third));
  auto fourth = snapshot();
  fourth.endpoints.push_back(ep(false, "R2", "/gone", LocatorKind::SHM));
  fourth.topics = summarize(fourth.endpoints);
  ws.diff(fourth, opt);
  EXPECT_TRUE(ws.deco.ghosts.empty());
  EXPECT_EQ(ws.deco.marks.count(PairKey{"/chatter", "W1", "R2"}), 1u);
}

// ---- service and action rows (#84) ------------------------------------------

namespace
{

Endpoint service_ep(
  bool writer, const std::string & guid, const std::string & node,
  const std::string & dds_topic, const std::string & dds_type,
  const std::string & participant, LocatorKind kind = LocatorKind::SHM, uint32_t port = 7411)
{
  Endpoint e = ep(writer, guid, node, kind);
  e.unicast[0].port = port;
  e.dds_topic = dds_topic;
  e.dds_type = dds_type;
  e.ros_topic = demangle_topic(dds_topic).name;
  e.ros_type = demangle_type(dds_type);
  e.participant_guid_prefix = participant;
  return e;
}

constexpr char kReq[] = "example_interfaces::srv::dds_::AddTwoInts_Request_";
constexpr char kRes[] = "example_interfaces::srv::dds_::AddTwoInts_Response_";
constexpr char kClientPrefix[] = "01.0f.00.00.02.00.2a.02.00.00.00.02";
constexpr char kServerPrefix[] = "01.0f.00.00.01.00.2a.01.00.00.00.01";

Snapshot service_snapshot()
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  // each participant owns an SHM port of its own, as a live pair does
  s.endpoints.push_back(
    service_ep(
      true, "W1", "/caller", "rq/add_two_intsRequest", kReq, kClientPrefix,
      LocatorKind::SHM, 7412));
  s.endpoints.push_back(
    service_ep(
      false, "R1", "/add_two_ints_server", "rq/add_two_intsRequest", kReq, kServerPrefix,
      LocatorKind::SHM, 7411));
  s.endpoints.push_back(
    service_ep(
      true, "W2", "/add_two_ints_server", "rr/add_two_intsReply", kRes, kServerPrefix,
      LocatorKind::UDPv4));
  s.endpoints.push_back(
    service_ep(
      false, "R2", "/caller", "rr/add_two_intsReply", kRes, kClientPrefix,
      LocatorKind::UDPv4));
  s.topics = summarize(s.endpoints);
  return s;
}

}  // namespace

TEST(RenderTable, AServiceIsOneRowNamingBothSides)
{
  const auto out = render_table(service_snapshot(), RenderOptions{});
  // #84: not two rows both reading "/add_two_ints", one per rq/rr topic
  const std::string row = "SERVICE /add_two_ints  /caller -> /add_two_ints_server";
  EXPECT_NE(out.find(row), std::string::npos) << out;
  EXPECT_NE(out.find("example_interfaces/srv/AddTwoInts"), std::string::npos) << out;
  EXPECT_EQ(out.find("_Request"), std::string::npos) << out;
  EXPECT_EQ(out.find("rq/"), std::string::npos) << out;
  // what goes out, and what comes back
  EXPECT_NE(out.find("SHM -> UDPv4"), std::string::npos) << out;
  std::istringstream in(out);
  std::string line;
  size_t rows = 0;
  while (std::getline(in, line)) {
    if (line.find("/add_two_ints") != std::string::npos) {
      ++rows;
    }
  }
  EXPECT_EQ(rows, 1u) << out;
}

TEST(RenderTable, ServiceMemberPairsAreNamedUnderVerbose)
{
  RenderOptions opt;
  opt.verbose = true;
  const auto out = render_table(service_snapshot(), opt);
  EXPECT_NE(out.find("request /caller"), std::string::npos) << out;
  EXPECT_NE(out.find("reply /add_two_ints_server"), std::string::npos) << out;
}

TEST(RenderTable, AServiceNobodyCallsKeepsItsRow)
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  s.endpoints.push_back(
    service_ep(false, "R1", "/talker", "rq/talker/get_parametersRequest", kReq, kServerPrefix));
  s.endpoints.push_back(
    service_ep(true, "W1", "/talker", "rr/talker/get_parametersReply", kRes, kServerPrefix));
  s.topics = summarize(s.endpoints);
  const auto out = render_table(s, RenderOptions{});
  // no pair, so no transport either way -- but the row is there, with the caller missing
  EXPECT_NE(out.find("SERVICE /talker/get_parameters  - -> /talker"), std::string::npos) << out;
  EXPECT_NE(out.find("- -> -"), std::string::npos) << out;
  EXPECT_NE(out.find("no-matching-writer"), std::string::npos) << out;
}

namespace
{
DoctorReport doctor_sample()
{
  DoctorReport r;
  r.pairs = 412;
  r.topics = 96;
  r.info_pairs = 395;
  r.problems.push_back({"qos-incompatible-reliability", Severity::Error, 3, {"/scan"}});
  r.problems.push_back(
    {"reader-no-shm-locator", Severity::Warning, 14, {"/image_raw", "/points", "/tf", "/tf2"}});
  r.problems.push_back({"shm-stale-files", Severity::Warning, 0, {}});
  r.problems.push_back({"no-matching-reader", Severity::Info, 0, {"/lonely"}});
  r.problems.push_back({"both-shm-locators", Severity::Info, 395, {"/chatter"}});
  return r;
}
}  // namespace

TEST(RenderDoctor, GroupsByCodeWithCountsTopicsAndRemedies)
{
  const std::string out = render_doctor(doctor_sample(), 10, false);
  const std::string expected =
    "transport_viz doctor: 1 error, 2 warnings (412 pairs, 96 topics)\n"
    "\n"
    "error    qos-incompatible-reliability   3 pairs on 1 topic\n"
    "         /scan\n"
    "         fix: " + *remedy("qos-incompatible-reliability") + "\n"
    "warning  reader-no-shm-locator         14 pairs on 4 topics\n"
    "         /image_raw, /points, /tf, +1 more\n"
    "         fix: " + *remedy("reader-no-shm-locator") + "\n"
    "warning  shm-stale-files               environment\n"
    "         fix: " + *remedy("shm-stale-files") + "\n"
    "info     2 codes on 395 pairs (see list -v --explain)\n"
    "for configuration to apply: transport_viz advise\n"
    "measurement not enabled (run with --stats)\n";
  EXPECT_EQ(out, expected);
}

TEST(RenderDoctor, TopCountsTheRestAndStatsDropsTheHint)
{
  auto r = doctor_sample();
  r.stats = true;
  const std::string out = render_doctor(r, 1, false);
  EXPECT_NE(out.find("qos-incompatible-reliability"), std::string::npos);
  EXPECT_EQ(out.find("reader-no-shm-locator"), std::string::npos);
  EXPECT_NE(out.find("         +2 more (raise --top)\n"), std::string::npos);
  EXPECT_EQ(out.find("--stats"), std::string::npos);
  EXPECT_NE(render_doctor(r, 10, true).find("\033[31merror\033[0m"), std::string::npos);
}

TEST(RenderDoctor, NothingFound)
{
  DoctorReport r;
  r.pairs = 1;
  r.topics = 1;
  r.stats = true;
  EXPECT_EQ(
    render_doctor(r, 10, false), "transport_viz doctor: no errors or warnings (1 pair, 1 topic)\n");
}

namespace
{
CheckReport check_sample()
{
  CheckReport r;
  r.rules = 3;
  r.pairs = 12;
  ExpectViolation v;
  v.rule = 1;
  v.selector = "topic ^/camera/";
  v.kind = "transport";
  v.topic = "/camera/image";
  v.has_pair = true;
  v.writer_node = "/cam";
  v.reader_node = "";
  v.expected = "one of SHM, DATA_SHARING";
  v.actual = "UDPv4";
  r.violations.push_back(v);
  ExpectViolation n;
  n.rule = 3;
  n.selector = "node ^/controller_server$";
  n.kind = "no-match";
  n.expected = "at least one pair";
  n.actual = "no pair";
  r.violations.push_back(n);
  return r;
}
}  // namespace

TEST(RenderCheck, OneLinePerViolation)
{
  EXPECT_EQ(
    render_check(check_sample(), false),
    "transport_viz check: 2 violations (3 rules, 12 pairs)\n"
    "\n"
    "rule 1 (topic ^/camera/) /camera/image /cam -> -: transport expected one of SHM, "
    "DATA_SHARING, got UDPv4\n"
    "rule 3 (node ^/controller_server$): no-match expected at least one pair, got no pair\n");
  EXPECT_NE(
    render_check(check_sample(), true).find(": \033[31mtransport\033[0m expected"),
    std::string::npos);
}

TEST(RenderCheck, NoViolations)
{
  CheckReport r;
  r.rules = 1;
  r.pairs = 1;
  EXPECT_EQ(render_check(r, false), "transport_viz check: no violations (1 rule, 1 pair)\n");
}

TEST(RenderTable, TheDiscoveryLoadIsOneLine)   // #253
{
  auto s = snapshot();
  EXPECT_EQ(render_table(s, RenderOptions{}).find("discovery: "), std::string::npos);
  s.discovery_load.emplace();
  auto & load = *s.discovery_load;
  load.participants = 5;
  load.hosts = 1;
  load.processes = 5;
  load.protocols = {{"SIMPLE", 5}};
  load.participant_pairs = 20;
  load.endpoints = 140;
  const std::string counts =
    "\ndiscovery: 5 participants (SIMPLE) in 5 processes on 1 host, 20 pairs, 140 endpoints";
  EXPECT_NE(render_table(s, RenderOptions{}).find(counts + "\n"), std::string::npos);

  s.stats.enabled = true;
  EXPECT_NE(
    render_table(s, RenderOptions{}).find(
      counts + " | metatraffic not measured: no participant reports RTPS_SENT\n"),
    std::string::npos);
  load.traffic.emplace();
  load.traffic->window_s = 8.0;
  load.traffic->participants_reporting = 5;
  load.traffic->sent.multicast.bytes = 7200.0;
  load.traffic->sent.unicast.bytes = 30400.0;
  load.traffic->sent.to_tool.bytes = 800.0;
  load.traffic->sent.other.bytes = 24000.0;
  EXPECT_NE(
    render_table(s, RenderOptions{}).find(
      counts + " | metatraffic 4.70 kB/s (multicast 900 B/s), to this tool 100 B/s, "
      "other 3.00 kB/s over 8.0 s\n"), std::string::npos);
  load.traffic->lower_bound = true;
  load.traffic->participants_reporting = 3;
  auto out = render_table(s, RenderOptions{});
  EXPECT_NE(out.find("| metatraffic at least 4.70 kB/s"), std::string::npos) << out;
  EXPECT_NE(out.find(" over 8.0 s, 3 of 5 reporting\n"), std::string::npos) << out;

  s.stats.enabled = false;
  load.traffic.reset();
  load.processes.reset();   // a custom GUID prefix
  load.protocols = {{"", 1}, {"CLIENT", 3}, {"SERVER", 1}};
  load.participant_pairs = 0;
  out = render_table(s, RenderOptions{});
  EXPECT_NE(
    out.find(
      "\ndiscovery: 5 participants (1 type not announced, 3 CLIENT, 1 SERVER), 0 pairs, "
      "140 endpoints\n"), std::string::npos) << out;
}

TEST(RenderTable, AWarningOfTheDiscoveryLoadIsALineUnderIt)   // #253
{
  auto s = snapshot();
  s.discovery_load.emplace();
  auto & load = *s.discovery_load;
  load.participants = 40;
  load.protocols = {{"SIMPLE", 40}};
  load.participant_pairs = 1560;
  load.endpoints = 2000;
  const std::string line = "\ndiscovery: 40 participants (SIMPLE), 1560 pairs, 2000 endpoints\n";
  const std::string note =
    "  !discovery-participants-high: 40 or more SIMPLE participants, each discovers every "
    "other one\n";
  auto out = render_table(s, RenderOptions{});
  EXPECT_NE(out.find(line), std::string::npos) << out;
  EXPECT_EQ(out.find("discovery-participants-high"), std::string::npos) << out;
  load.warnings = {"discovery-participants-high"};
  out = render_table(s, RenderOptions{});
  EXPECT_NE(out.find(line + note), std::string::npos) << out;

  // --explain describes a code that no pair carries
  RenderOptions explain;
  explain.explain = true;
  out = render_table(s, explain);
  EXPECT_NE(
    out.find("  discovery-participants-high\n      40 or more participants use SIMPLE discovery"),
    std::string::npos) << out;
  EXPECT_NE(out.find("the scale verification of this tool (#74)"), std::string::npos) << out;
}

TEST(RenderTable, DominantMetatrafficIsALineUnderTheDiscoveryLoad)   // #253
{
  auto s = snapshot();
  s.stats.enabled = true;
  s.discovery_load.emplace();
  auto & load = *s.discovery_load;
  load.participants = 2;
  load.protocols = {{"SIMPLE", 2}};
  load.participant_pairs = 2;
  load.endpoints = 58;
  auto & t = load.traffic.emplace();
  t.window_s = 8.0;
  t.participants_reporting = 2;
  t.sent.multicast.bytes = 16000.0;
  t.sent.unicast.bytes = 80000.0;
  t.sent.other.bytes = 8000.0;
  load.warnings = {"discovery-participants-high", "discovery-traffic-dominant"};
  auto out = render_table(s, RenderOptions{});
  EXPECT_NE(
    out.find(
      " | metatraffic 12.0 kB/s (multicast 2.00 kB/s), to this tool 0 B/s, other 1.00 kB/s "
      "over 8.0 s\n"
      "  !discovery-participants-high: 40 or more SIMPLE participants, each discovers every "
      "other one\n"
      "  !discovery-traffic-dominant: more metatraffic than everything else the nodes sent, "
      "10 kB/s or more\n"),
    std::string::npos) << out;

  RenderOptions explain;
  explain.explain = true;
  out = render_table(s, explain);
  EXPECT_NE(
    out.find("  discovery-traffic-dominant\n      With --stats, the participants sent more "),
    std::string::npos) << out;
}

TEST(RenderTableParts, TogetherTheyAreTheTable)   // #282
{
  WatchDecorations w;
  w.summary = "none";
  w.ghosts.push_back(
    GhostPair{PairKey{"/gone", "W5", "R5"}, "std_msgs/msg/Int32", "/a@local", "/b@local", "SHM"});
  auto full = stats_snapshot();
  full.shm.available = true;
  full.shm.path = "/dev/shm";
  full.host.present = true;
  full.discovery_load.emplace();
  for (const auto & snap : {snapshot(), full, service_snapshot(), Snapshot{}}) {
    for (int bits = 0; bits < 32; ++bits) {
      RenderOptions opt;
      opt.verbose = opt.locators = opt.advise = (bits & 1) != 0;
      opt.explain = (bits & 2) != 0;
      opt.watch = (bits & 4) != 0 ? &w : nullptr;
      opt.max_width = (bits & 8) != 0 ? 40 : 0;
      opt.fit_width = (bits & 16) != 0 ? 40 : 0;
      const auto parts = render_table_parts(snap, opt);
      std::string all;
      for (const auto * part : {&parts.head, &parts.body, &parts.foot, &parts.legend}) {
        for (const auto & line : *part) {
          EXPECT_EQ(line.find('\n'), std::string::npos) << line;
          all += line + "\n";
        }
      }
      EXPECT_EQ(all, render_table(snap, opt));
      // -v: the pair cells too (#284)
      const bool pairs = opt.verbose && !snap.topics.empty();
      // a terminal without --explain has one heading for the topic rows and the pair rows
      const bool reduced = opt.fit_width > 0 && !opt.explain;
      // no header over no row (#366); the ghost of --watch is one
      const bool rows = !snap.topics.empty() || opt.watch != nullptr;
      ASSERT_EQ(parts.head.size(), !rows ? 0u : pairs && !reduced ? 2u : 1u);
      EXPECT_EQ(parts.body.empty(), !rows);
      if (rows) {EXPECT_NE(parts.head[0].find("TOPIC"), std::string::npos);}
      if (pairs && !reduced && opt.max_width == 0) {
        EXPECT_EQ(parts.head[1].find(opt.watch != nullptr ? "       WRITER" : "    WRITER"), 0u);
      }
      EXPECT_EQ(parts.legend.empty(), !opt.explain);
      if (opt.watch != nullptr) {EXPECT_EQ(parts.foot[1], "changes: none");}
    }
  }
}

TEST(RenderTableParts, AnchorsNameTheBlocksOfTheBody)
{
  auto snap = snapshot();
  auto other = ep(true, "W2", "/talker", LocatorKind::SHM);
  other.dds_topic = "rt/zulu";
  other.ros_topic = "/zulu";
  snap.endpoints.push_back(other);
  other = ep(false, "R2", "/listener", LocatorKind::SHM);
  other.dds_topic = "rt/zulu";
  other.ros_topic = "/zulu";
  snap.endpoints.push_back(other);
  snap.topics = summarize(snap.endpoints);
  WatchDecorations w;
  w.marks[pair_key(snap.topics[0], snap.topics[0].pairs[0])] = '~';
  w.ghosts.push_back(
    GhostPair{PairKey{"/zulu", "W2", "R9"}, "std_msgs/msg/String", "/talker@local",
      "/old_listener@local", "UDPv4"});
  w.ghosts.push_back(
    GhostPair{PairKey{"/gone", "W5", "R5"}, "std_msgs/msg/Int32", "/a@local", "/b@local", "SHM"});
  RenderOptions opt;
  opt.watch = &w;
  auto parts = render_table_parts(snap, opt);
  ASSERT_EQ(parts.anchors.size(), 3u);
  ASSERT_EQ(parts.body.size(), 3u);
  EXPECT_EQ(parts.anchors[0].key, "/chatter");
  EXPECT_EQ(parts.anchors[1].key, "/zulu");
  EXPECT_FALSE(parts.anchors[1].gone);
  EXPECT_EQ(parts.anchors[2].key, "/gone");
  EXPECT_EQ(parts.marked, (std::vector<size_t>{0, 2}));   // the ghost pair is not shown
  EXPECT_TRUE(parts.anchors[2].gone);

  opt.verbose = true;
  parts = render_table_parts(snap, opt);
  ASSERT_EQ(parts.anchors.size(), 3u);
  EXPECT_EQ(parts.anchors[0].line, 0u);
  EXPECT_EQ(parts.anchors[1].line, 2u);     // /chatter and its pair
  EXPECT_EQ(parts.anchors[2].line, 5u);     // /zulu, its pair and the ghost pair
  EXPECT_EQ(parts.body.size(), 6u);
  // /chatter and its pair, the ghost pair of /zulu, /gone
  EXPECT_EQ(parts.marked, (std::vector<size_t>{0, 1, 4, 5}));
  EXPECT_NE(parts.body[2].find("/zulu"), std::string::npos);
  EXPECT_NE(parts.body[5].find("/gone"), std::string::npos);

  opt.fit_width = opt.max_width = 80;
  opt.explain = true;   // the whole table on a terminal
  parts = render_table_parts(snap, opt);
  ASSERT_EQ(parts.anchors.size(), 3u);
  EXPECT_EQ(parts.anchors[1].line, 3u);     // /chatter, its pair and the codes: line
  EXPECT_EQ(parts.anchors[2].line, 7u);     // a codes: line for the pair of /zulu, none for a ghost
  ASSERT_EQ(parts.body.size(), 8u);
  EXPECT_NE(parts.body[2].find("codes: "), std::string::npos);
  EXPECT_NE(parts.body[3].find("/zulu"), std::string::npos);
  EXPECT_NE(parts.body[7].find("/gone"), std::string::npos);

  // a service has one row for each client-server pair: the sides are part of the key
  parts = render_table_parts(service_snapshot(), RenderOptions{});
  ASSERT_EQ(parts.anchors.size(), 1u);
  EXPECT_EQ(
    parts.anchors[0].key, std::string("/add_two_ints ") + kClientPrefix + " " + kServerPrefix);
}

// ---- the REASON cell: order, colors, fitting to a width (#281) ----------------------

namespace
{
/// A pair that loses everything: an error, a warning and info codes, in the order the
/// decision could list them.
Snapshot split_snapshot()
{
  auto s = snapshot();
  auto & v = only_pair(s).verdict;
  v.transport = Transport::None;
  v.confidence = Confidence::Certain;
  v.reasons = {"same-host-guid", "reader-no-shm-locator", "both-shm-locators"};
  v.warnings = {"no-traffic-observed", "shm-ipc-namespace-split"};
  return s;
}

std::vector<std::string> lines_of(const std::string & text)
{
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line); ) {
    out.push_back(line);
  }
  return out;
}

const char kKept[] = "!shm-ipc-namespace-split,reader-no-shm-locator,!no-traffic-observed";
const char kPlain[] = "same-host-guid,both-shm-locators";
}  // namespace

TEST(RenderReason, ErrorsThenWarningsThenMarkedInfo)
{
  RenderOptions opt;
  opt.verbose = true;
  const auto lines = lines_of(render_table(split_snapshot(), opt));
  ASSERT_GE(lines.size(), 3u);
  const std::string all = std::string("  ") + kKept + "," + kPlain;
  for (const size_t i : {2u, 3u}) {    // the topic row and the pair row
    ASSERT_GE(lines[i].size(), all.size());
    EXPECT_EQ(lines[i].substr(lines[i].size() - all.size()), all);
  }
}

TEST(RenderReason, TheOrderInsideARankStays)
{
  auto s = split_snapshot();
  auto & v = only_pair(s).verdict;
  v.reasons = {"same-host-guid", "qos-incompatible-durability", "both-shm-locators",
    "qos-incompatible-reliability", "intra-process"};
  v.warnings = {"qos-incompatible"};
  const auto out = render_table(s, RenderOptions{});
  EXPECT_NE(
    out.find(
      "  qos-incompatible-durability,qos-incompatible-reliability,!qos-incompatible,"
      "same-host-guid,both-shm-locators,intra-process\n"), std::string::npos) << out;
}

TEST(RenderReason, ServiceRowsAreOrderedAndColoredToo)
{
  auto s = service_snapshot();
  auto & v = s.topics[0].pairs[0].verdict;
  v.transport = Transport::None;
  v.warnings = {"shm-ipc-namespace-split"};
  RenderOptions opt;
  opt.color = true;
  const auto row = lines_of(render_table(s, opt))[1];
  EXPECT_NE(row.find("\033[31mNONE"), std::string::npos) << row;
  EXPECT_NE(row.find("  \033[31m!shm-ipc-namespace-split\033[0m,"), std::string::npos) << row;
}

TEST(RenderReason, ColorsFollowTheSeverity)
{
  RenderOptions opt;
  opt.color = true;
  const auto out = render_table(split_snapshot(), opt);
  EXPECT_NE(
    out.find(
      std::string(
        "  \033[31m!shm-ipc-namespace-split\033[0m,"
        "\033[33mreader-no-shm-locator\033[0m,!no-traffic-observed,") + kPlain + "\n"),
    std::string::npos) << out;
}

TEST(RenderReason, NoneIsRedWithAnErrorAndNeverDim)
{
  RenderOptions opt;
  opt.color = true;
  opt.verbose = true;
  auto s = split_snapshot();
  auto out = render_table(s, opt);
  EXPECT_NE(out.find("\033[31mNONE\033[0m x1"), std::string::npos) << out;
  EXPECT_NE(out.find("  \033[31mNONE\033[0m  "), std::string::npos) << out;

  only_pair(s).verdict.warnings = {"no-traffic-observed"};
  out = render_table(s, opt);
  EXPECT_NE(out.find("  NONE x1"), std::string::npos) << out;
  EXPECT_NE(out.find("  NONE  "), std::string::npos) << out;
  EXPECT_EQ(out.find("\033[2m"), std::string::npos) << out;
  EXPECT_EQ(out.find("\033[31m"), std::string::npos) << out;

  // an error counts for the label of its own pair, also when that is not the first one
  s.endpoints.push_back(ep(false, "R2", "/listener2", LocatorKind::SHM));
  s.endpoints.push_back(ep(false, "R3", "/listener3", LocatorKind::SHM));
  s.topics = summarize(s.endpoints);
  auto & pairs = s.topics[0].pairs;
  ASSERT_EQ(pairs.size(), 3u);
  pairs[0].verdict.transport = pairs[1].verdict.transport = Transport::None;
  pairs[1].verdict.warnings = {"shm-ipc-namespace-split"};
  opt.verbose = false;
  out = render_table(s, opt);
  EXPECT_NE(
    out.find("\033[31mNONE\033[0m x2, \033[32mSHM\033[0m x1"), std::string::npos) << out;
}

TEST(RenderReason, AnErrorThatADeliveryProofOverridesIsNone)   // as in doctor_codes()
{
  auto s = split_snapshot();
  only_pair(s).verdict.warnings = {
    "shm-ipc-namespace-split", "shm-ipc-namespace-split-but-delivered"};
  RenderOptions opt;
  opt.color = true;
  opt.verbose = true;
  auto out = render_table(s, opt);
  const std::string codes = std::string(
    "  \033[33mreader-no-shm-locator\033[0m,"
    "\033[33m!shm-ipc-namespace-split-but-delivered\033[0m,!shm-ipc-namespace-split,") + kPlain;
  auto lines = lines_of(out);
  ASSERT_GE(lines.size(), 4u);
  for (const size_t i : {2u, 3u}) {
    EXPECT_NE(lines[i].find(codes), std::string::npos) << lines[i];
    EXPECT_NE(lines[i].find("  NONE"), std::string::npos) << lines[i];
  }

  // the error of another cause stays one, and says nothing of this one
  only_pair(s).verdict.warnings.push_back("type-hash-mismatch");
  out = render_table(s, opt);
  lines = lines_of(out);
  ASSERT_GE(lines.size(), 3u);
  EXPECT_NE(lines[2].find("\033[31m!type-hash-mismatch\033[0m,"), std::string::npos) << out;
  EXPECT_NE(lines[2].find(",!shm-ipc-namespace-split,"), std::string::npos) << out;

  // in the topic row it is an error again when another pair has it without a proof
  s.endpoints.push_back(ep(false, "R2", "/listener2", LocatorKind::SHM));
  s.topics = summarize(s.endpoints);
  auto & pairs = s.topics[0].pairs;
  ASSERT_EQ(pairs.size(), 2u);
  pairs[0].verdict.warnings = {
    "shm-ipc-namespace-split", "shm-ipc-namespace-split-but-delivered"};
  pairs[1].verdict.warnings = {"shm-ipc-namespace-split"};
  opt.verbose = false;
  out = render_table(s, opt);
  EXPECT_NE(out.find("  \033[31m!shm-ipc-namespace-split\033[0m,"), std::string::npos) << out;
}

TEST(RenderReason, ATopicRowCountsTheCodesItHasNoRoomFor)
{
  const auto s = split_snapshot();
  RenderOptions opt;
  opt.explain = true;   // the codes of every row; without it a terminal has only the problems
  const std::string full = lines_of(render_table(s, opt))[1];
  const size_t start = full.find(kKept);
  ASSERT_NE(start, std::string::npos);
  const auto cell = [&](size_t room) {
      opt.fit_width = start + room;
      return lines_of(render_table(s, opt))[1].substr(start);
    };
  const std::string kept = kKept;
  EXPECT_EQ(cell(full.size() - start), kept + "," + kPlain);
  EXPECT_EQ(cell(full.size() - start - 1), kept + ",same-host-guid,+1 code");
  const size_t one = kept.size() + std::string(",same-host-guid,+1 code").size();
  EXPECT_EQ(cell(one), kept + ",same-host-guid,+1 code");
  EXPECT_EQ(cell(one - 1), kept + ",+2 codes");
  EXPECT_EQ(cell(10), kept + ",+2 codes") << "the kept codes are never hidden";
  opt.fit_width = 1;
  EXPECT_EQ(lines_of(render_table(s, opt))[1].substr(start), kept + ",+2 codes");
  // nothing but plain codes, and no room for one
  auto plain = snapshot();
  EXPECT_NE(render_table(plain, opt).find("  +3 codes\n"), std::string::npos);
  opt.verbose = true;
  EXPECT_NE(render_table(plain, opt).find("  +3 codes\n"), std::string::npos) << "with -v too";
}

TEST(RenderReason, APairRowMovesItsPlainCodesToLinesBelow)
{
  auto s = split_snapshot();
  RenderOptions opt;
  opt.explain = true;
  opt.verbose = opt.locators = opt.advise = true;
  only_pair(s).verdict.transport = Transport::SHM;   // a locator to show
  only_pair(s).verdict.locator = Locator{LocatorKind::SHM, "", 7411};
  const auto wide = lines_of(render_table(s, opt));
  ASSERT_NE(wide[3].find(kPlain), std::string::npos);

  opt.fit_width = wide[3].size();
  auto lines = lines_of(render_table(s, opt));
  EXPECT_EQ(lines[3], wide[3]);
  EXPECT_NE(lines[4].find("    locators: "), std::string::npos);

  opt.fit_width = wide[3].size() - 1;
  lines = lines_of(render_table(s, opt));
  EXPECT_EQ(lines[3] + "," + kPlain, wide[3]) << "the kept codes stay on the row";
  EXPECT_EQ(lines[4], std::string("        codes: ") + kPlain);
  EXPECT_EQ(lines[5], wide[4]) << "then the locators";
  EXPECT_EQ(lines[6], wide[5]) << "then the fixes";
  EXPECT_EQ(lines[6].find("        fix "), 0u);

  opt.fit_width = 32;
  lines = lines_of(render_table(s, opt));
  EXPECT_EQ(lines[4], "        codes: same-host-guid,");
  EXPECT_EQ(lines[5], "               both-shm-locators");
  EXPECT_EQ(lines[6], wide[4]);

  // the last column counts, and one column less does not do
  opt.fit_width = std::string("        codes: ").size() + std::string(kPlain).size();
  EXPECT_EQ(lines_of(render_table(s, opt))[4], std::string("        codes: ") + kPlain);
  --opt.fit_width;
  EXPECT_EQ(lines_of(render_table(s, opt))[4], "        codes: same-host-guid,");
}

TEST(RenderReason, APairRowWithPlainCodesOnlyEndsBeforeReason)
{
  RenderOptions opt;
  opt.explain = true;
  opt.verbose = true;
  opt.fit_width = 60;
  const auto lines = lines_of(render_table(snapshot(), opt));
  ASSERT_GE(lines.size(), 6u);
  EXPECT_EQ(lines[3].find("same-host-guid"), std::string::npos);
  EXPECT_NE(lines[3].back(), ' ') << lines[3];
  EXPECT_EQ(lines[4], "        codes: same-host-guid,datasharing-disabled-writer,");
  EXPECT_EQ(lines[5], "               both-shm-locators");
}

TEST(RenderReason, AWidthThatIsEnoughChangesNothing)
{
  for (const auto & snap : {snapshot(), split_snapshot(), service_snapshot()}) {
    RenderOptions opt;
    opt.explain = true;
    opt.verbose = opt.locators = true;
    const auto wide = render_table(snap, opt);
    opt.fit_width = 1000;
    EXPECT_EQ(render_table(snap, opt), wide);
  }
}

// ---- the simple view (#299) -----------------------------------------------------------

namespace
{
RenderOptions simple_options()
{
  RenderOptions opt;
  opt.simple = true;
  return opt;
}
const char * kDetails =
  "details: -v  (pairs, types, reason codes; --explain says what they mean)\n";

/// One pair, with a verdict made up by the test.
Snapshot with_verdict(
  Transport transport, Confidence confidence, std::vector<std::string> reasons,
  std::vector<std::string> warnings)
{
  auto s = snapshot();
  auto & v = only_pair(s).verdict;
  v.transport = transport;
  v.confidence = confidence;
  v.reasons = std::move(reasons);
  v.warnings = std::move(warnings);
  return s;
}

void expect_width(const std::string & out, size_t width)
{
  for (const auto & line : lines_of(out)) {
    EXPECT_LE(visible_width(line), width) << line;
  }
}
}  // namespace

TEST(RenderSimple, AWorkingPairIsOneRow)
{
  EXPECT_EQ(
    render_table(snapshot(), simple_options()),
    std::string(
      "TOPIC     PUBS  SUBS  TRANSPORT  VERDICT\n"
      "/chatter  1     1     SHM x1     ok: shared memory\n\n") + kDetails);
  auto opt = simple_options();
  opt.hint = false;
  EXPECT_EQ(lines_of(render_table(snapshot(), opt)).size(), 2u) << "no empty footer";
}

TEST(RenderSimple, TheVerdictHasAColor)
{
  auto opt = simple_options();
  opt.color = true;
  EXPECT_NE(
    render_table(snapshot(), opt).find("\033[32mok: shared memory\033[0m"), std::string::npos);
  const auto s = with_verdict(
    Transport::UDPv4, Confidence::Certain, {"same-host-guid", "reader-no-shm-locator"}, {});
  const auto out = render_table(s, opt);
  EXPECT_NE(out.find("\033[33mwarning\033[0m"), std::string::npos) << out;
  EXPECT_NE(out.find("  \033[33m!\033[0m /talker@local -> "), std::string::npos) << out;
  EXPECT_NE(
    render_table(split_snapshot(), opt).find("\033[31mno communication\033[0m"),
    std::string::npos);
}

TEST(RenderSimple, ALikelyVerdictSaysSo)
{
  const auto s = with_verdict(
    Transport::DataSharing, Confidence::Likely,
    {"same-host-guid", "datasharing-unverified-by-traffic"}, {});
  const auto out = render_table(s, simple_options());
  EXPECT_NE(out.find("  ok?: zero-copy (data sharing)\n"), std::string::npos) << out;
  EXPECT_NE(
    out.find("\n?: likely, not certain; a measurement (--stats) can confirm it\n"),
    std::string::npos) << out;
  // no measurement to advise: measured already, a document, or not what --stats can tell
  const std::string why = "\n?: likely, not certain; --explain says why\n";
  // the row that --top hides is likely all the same (#366)
  auto cut = simple_options();
  cut.order.top = 0;
  EXPECT_EQ(
    render_table(s, cut),
    std::string(
      "+1 more row (raise --top)\n\n"
      "?: likely, not certain; a measurement (--stats) can confirm it\n") + kDetails);
  auto measured = s;
  measured.stats.enabled = true;
  EXPECT_NE(render_table(measured, simple_options()).find(why), std::string::npos);
  auto document = simple_options();
  document.live = false;
  EXPECT_NE(render_table(s, document).find(why), std::string::npos);
  const auto hidden = with_verdict(
    Transport::UDPv4, Confidence::Likely, {"same-host-locators-hidden"}, {});
  EXPECT_NE(render_table(hidden, simple_options()).find(why), std::string::npos);
  EXPECT_EQ(render_table(snapshot(), simple_options()).find("?:"), std::string::npos);
}

TEST(RenderSimple, AProblemIsNamedOnceWithItsFix)
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  s.endpoints.push_back(ep(true, "W1", "/talker", LocatorKind::SHM));
  s.endpoints.push_back(ep(false, "R1", "/a", LocatorKind::UDPv4));
  s.endpoints.push_back(ep(false, "R2", "/b", LocatorKind::UDPv4));
  s.endpoints.push_back(ep(false, "R3", "/c", LocatorKind::SHM));
  auto other = s.endpoints;
  for (auto & e : other) {
    e.guid += "o";
    e.dds_topic = "rt/other";
    e.ros_topic = "/other";
  }
  s.endpoints.insert(s.endpoints.end(), other.begin(), other.end());
  s.topics = summarize(s.endpoints);
  for (auto & t : s.topics) {
    for (auto & p : t.pairs) {
      if (p.reader->guid.rfind("R3", 0) == 0) {continue;}
      p.verdict.transport = Transport::UDPv4;
      p.verdict.warnings.clear();
      p.verdict.reasons = {"same-host-guid", "reader-no-shm-locator"};
    }
  }
  const auto out = render_table(s, simple_options());
  expect_width(out, 80);
  const auto lines = lines_of(out);
  EXPECT_NE(lines[1].find("  warning: 2 of 3 pairs"), std::string::npos) << out;
  EXPECT_EQ(lines[2].find("  ! /talker@local -> /a@local (+1 more pair): same host,"), 0u) << out;
  EXPECT_EQ(lines[3], "    shared memory transport (reader-no-shm-locator)") << out;
  EXPECT_EQ(lines[4].find("    fix: "), 0u) << out;
  size_t fixes = 0, problems = 0;
  for (const auto & line : lines) {
    fixes += line.find("fix: ") != std::string::npos;
    problems += line.find(" ! ") != std::string::npos;
  }
  EXPECT_EQ(problems, 2u) << out;
  EXPECT_EQ(fixes, 1u) << "a remedy is printed where its code comes up first\n" << out;

  auto wide = simple_options();
  wide.wrap_width = 0;
  EXPECT_NE(
    render_table(s, wide).find(
      "\n  ! /talker@local -> /a@local (+1 more pair): same host, but the reader has no shared "
      "memory transport (reader-no-shm-locator)\n    fix: "), std::string::npos);
}

TEST(RenderSimple, EveryErrorAndWarningOfAPairShows)
{
  for (const auto & code : known_codes()) {
    if (severity(code) == Severity::Info) {continue;}
    const auto s = with_verdict(Transport::UDPv4, Confidence::Certain, {}, {code});
    if (doctor_codes(only_pair(const_cast<Snapshot &>(s)).verdict).empty()) {continue;}
    const auto out = render_table(s, simple_options());
    EXPECT_NE(out.find("(" + code + ")"), std::string::npos) << out;
    EXPECT_NE(
      out.find(severity(code) == Severity::Error ? "no communication" : "warning"),
      std::string::npos) << out;
    expect_width(out, 80);
  }
}

TEST(RenderSimple, ACodeWithoutASentenceStandsForItself)
{
  // a document of a newer transport_viz: an unknown code is an info, hence a note
  const auto s = with_verdict(Transport::SHM, Confidence::Certain, {}, {"code-of-the-future"});
  const auto out = render_table(s, simple_options());
  EXPECT_NE(out.find("ok: shared memory"), std::string::npos) << out;
  EXPECT_NE(out.find("\nnote: 1 pair: code-of-the-future\n"), std::string::npos) << out;
}

TEST(RenderSimple, ErrorsComeBeforeWarnings)
{
  const auto s = with_verdict(
    Transport::None, Confidence::Certain, {},
    {"host-id-match-but-ip-differs", "shm-ipc-namespace-split"});
  const auto out = render_table(s, simple_options());
  EXPECT_LT(out.find("(shm-ipc-namespace-split)"), out.find("(host-id-match-but-ip-differs)"));
  EXPECT_NE(out.find("no communication\n"), std::string::npos) << out;
}

TEST(RenderSimple, AnInfoWarningIsANote)
{
  const auto s = with_verdict(
    Transport::SHM, Confidence::Certain, {"same-host-guid"}, {"no-traffic-observed"});
  const auto out = render_table(s, simple_options());
  EXPECT_NE(out.find("  ok: shared memory\n"), std::string::npos) << out;
  EXPECT_NE(
    out.find("\nnote: 1 pair: no packets seen while observing (no-traffic-observed)\n"),
    std::string::npos) << out;
}

TEST(RenderSimple, MachineFindings)
{
  auto s = snapshot();
  s.shm.available = true;
  s.shm.path = "/dev/shm";
  s.shm.warnings = {"shm-stale-files", "shm-not-visible"};
  auto out = render_table(s, simple_options());
  EXPECT_NE(
    out.find(
      "\n\n! shared memory: files of Fast DDS that nobody uses any more (shm-stale-files)\n"
      "  fix: "), std::string::npos) << out;
  EXPECT_NE(
    out.find(
      "\nnote: shared memory: the /dev/shm here is not the one of some nodes\n"
      "  (shm-not-visible)\n"), std::string::npos) << out;
  expect_width(out, 80);
  s.shm.warnings.clear();
  EXPECT_EQ(render_table(s, simple_options()).find("shared memory:"), std::string::npos)
    << "nothing to say about the machine";
}

TEST(RenderSimple, EveryCodeWithASentenceShowsAsOneOfTheMachine)
{
  for (const auto & code : known_codes()) {
    if (code_sentence(code).empty()) {continue;}
    for (const std::string block : {"statistics", "shared memory", "host"}) {
      auto s = snapshot();
      s.stats.enabled = s.shm.available = s.host.present = true;
      auto & warnings = block == "host" ? s.host.warnings :
        block == "statistics" ? s.stats.warnings : s.shm.warnings;
      warnings = {code};
      auto opt = simple_options();
      opt.wrap_width = 0;
      const auto out = render_table(s, opt);
      const std::string mark = severity(code) == Severity::Info ? "\nnote: " : "\n! ";
      EXPECT_NE(
        out.find(mark + block + ": " + code_sentence(code) + " (" + code + ")"),
        std::string::npos) << out;
    }
  }
}

TEST(RenderSimple, AnOverflowNamesTheSocket)
{
  auto s = snapshot();
  s.host.present = true;
  s.host.warnings = {"udp-receive-buffer-overflow"};
  HostCounters::Overflow overflow;
  overflow.port = 7411;
  overflow.drops = 3;
  s.host.overflows.push_back(overflow);
  const auto out = render_table(s, simple_options());
  EXPECT_NE(out.find("(udp-receive-buffer-overflow):"), std::string::npos) << out;
  EXPECT_NE(out.find("7411"), std::string::npos) << out;
}

TEST(RenderSimple, AProfileAboveTheKernelsMaximumSaysTheRequest)   // #252
{
  auto s = snapshot();
  s.host.present = true;
  s.host.rmem_max = 4194304;
  ProfileLimits profile;
  profile.receive_buffer_bytes = 8388608;
  s.host.profile = profile;
  s.host.warnings = {"socket-buffer-too-small"};
  const auto out = render_table(s, simple_options());
  EXPECT_NE(
    out.find("(socket-buffer-too-small): profile requests receive 8388608 > rmem_max 4194304"),
    std::string::npos) << out;
}

TEST(RenderSimple, AnUnknownWhitelistEntrySaysAnAddressAndThePositionOfAName)   // #252
{
  auto s = snapshot();
  s.host.present = true;
  ProfileLimits profile;
  profile.whitelist_entries = 3;
  profile.whitelist_unknown = std::vector<ProfileLimits::WhitelistEntry>{{2, "10.9.9.9"}, {3, ""}};
  s.host.profile = profile;
  s.host.warnings = {"interface-whitelist-unknown"};
  const auto out = render_table(s, simple_options());
  EXPECT_NE(
    out.find("(interface-whitelist-unknown): 10.9.9.9, entry 3 of 3"), std::string::npos) << out;
}

TEST(RenderSimple, HeavyFragmentationIsANoteWithTheWorstPair)   // #252
{
  auto s = snapshot();
  s.host.present = true;
  s.host.fragmentation = std::vector<HostCounters::Fragmentation>{
    {"W1", "R1", 1500, 64000, 44}, {"W2", "R2", 1500, 4000, 3}};
  s.host.warnings = {"udp-fragmentation-heavy"};
  const auto out = render_table(s, simple_options());
  // a note may be wrapped
  EXPECT_NE(out.find("(udp-fragmentation-heavy):"), std::string::npos) << out;
  EXPECT_NE(
    out.find("1 pair(s), the most about 64000 B in 44 IP fragments at MTU 1500"),
    std::string::npos) << out;
}

TEST(RenderSimple, ManyParticipantsAreAProblemOfTheMachine)   // #253
{
  auto s = snapshot();
  s.discovery_load.emplace();
  s.discovery_load->warnings = {"discovery-participants-high"};
  // the simple view has no discovery line; the warning is said with its sentence
  auto out = render_table(s, simple_options());
  EXPECT_NE(
    out.find(
      "\n! discovery: many participants discover each other (40 or more)\n"
      "  (discovery-participants-high)\n  fix: Have fewer participants"),
    std::string::npos) << out;
  EXPECT_EQ(out.find(" pairs, "), std::string::npos) << out;
  s.discovery_load->warnings.clear();
  out = render_table(s, simple_options());
  EXPECT_EQ(out.find("discovery-participants-high"), std::string::npos) << out;
}

TEST(RenderSimple, DominantMetatrafficIsANote)   // #253
{
  auto s = snapshot();
  s.discovery_load.emplace();
  s.discovery_load->warnings = {"discovery-traffic-dominant"};
  auto out = render_table(s, simple_options());
  // an information: a note, which may be wrapped, and neither a problem nor a fix
  EXPECT_NE(out.find("discovery: discovery is most of what the nodes send"), std::string::npos) <<
    out;
  EXPECT_NE(out.find("(discovery-traffic-dominant)"), std::string::npos) << out;
  EXPECT_EQ(out.find("! discovery:"), std::string::npos) << out;
  EXPECT_EQ(out.find("fix:"), std::string::npos) << out;
  s.discovery_load->warnings.clear();
  out = render_table(s, simple_options());
  EXPECT_EQ(out.find("discovery-traffic-dominant"), std::string::npos) << out;
}

TEST(RenderTable, MulticastOverWifiIsALineUnderTheDiscoveryLoad)   // #253
{
  auto s = snapshot();
  s.discovery_load.emplace();
  auto & load = *s.discovery_load;
  load.participants = 2;
  load.protocols = {{"SIMPLE", 2}};
  load.participant_pairs = 2;
  load.endpoints = 58;
  load.warnings = {"discovery-multicast-over-wifi"};
  auto out = render_table(s, RenderOptions{});
  EXPECT_NE(
    out.find(
      "58 endpoints\n"
      "  !discovery-multicast-over-wifi: SIMPLE participants of this host use multicast "
      "discovery on a Wi-Fi interface\n"),
    std::string::npos) << out;
  // no interface is named, by the tool or by a document
  EXPECT_EQ(out.find("wlan"), std::string::npos) << out;

  RenderOptions explain;
  explain.explain = true;
  out = render_table(s, explain);
  EXPECT_NE(
    out.find("  discovery-multicast-over-wifi\n      A participant of this host uses SIMPLE "),
    std::string::npos) << out;
  EXPECT_NE(out.find("A sign, not a proof, and not a measurement"), std::string::npos) << out;
}

TEST(RenderSimple, MulticastOverWifiIsANote)   // #253
{
  auto s = snapshot();
  s.discovery_load.emplace();
  s.discovery_load->warnings = {"discovery-multicast-over-wifi"};
  auto out = render_table(s, simple_options());
  // an information: a note, which may be wrapped, and neither a problem nor a fix
  EXPECT_NE(
    out.find("discovery: nodes here use multicast discovery on a Wi-Fi interface"),
    std::string::npos) << out;
  EXPECT_NE(out.find("(discovery-multicast-over-wifi)"), std::string::npos) << out;
  EXPECT_EQ(out.find("! discovery:"), std::string::npos) << out;
  EXPECT_EQ(out.find("fix:"), std::string::npos) << out;
  s.discovery_load->warnings.clear();
  out = render_table(s, simple_options());
  EXPECT_EQ(out.find("discovery-multicast-over-wifi"), std::string::npos) << out;
}

TEST(RenderSimple, NoMulticastFlagIsANote)   // #252
{
  auto s = snapshot();
  s.host.present = true;
  s.host.multicast_interfaces = 0;
  s.host.warnings = {"multicast-unavailable"};
  const auto out = render_table(s, simple_options());
  // a note may be wrapped
  EXPECT_NE(out.find("(multicast-unavailable)"), std::string::npos) << out;
  EXPECT_NE(out.find("no network interface here has the multicast flag"), std::string::npos) <<
    out;
  // without the code nothing is said
  s.host.warnings.clear();
  EXPECT_EQ(render_table(s, simple_options()).find("multicast"), std::string::npos);
}

TEST(RenderSimple, ATopicWithoutPairs)
{
  Snapshot s;
  s.endpoints.push_back(ep(true, "W1", "/talker", LocatorKind::SHM));
  s.topics = summarize(s.endpoints);
  EXPECT_NE(
    render_table(s, simple_options()).find("/chatter  1     0     -          no subscriber\n"),
    std::string::npos) << render_table(s, simple_options());
  s.endpoints[0].is_writer = false;
  s.topics = summarize(s.endpoints);
  EXPECT_NE(
    render_table(s, simple_options()).find("/chatter  0     1     -          no publisher\n"),
    std::string::npos) << render_table(s, simple_options());
}

TEST(RenderSimple, NothingDiscovered)
{
  Snapshot s;
  s.domain = 7;
  EXPECT_EQ(
    render_table(s, simple_options()),
    "(no endpoints discovered in domain 7)\n"
    "check: ROS_DOMAIN_ID, and RMW_IMPLEMENTATION=rmw_fastrtps_cpp on the nodes\n");
  s.discovery.participants_need_security = 2;   // #649
  const std::string secured =
    "check: 2 participants use DDS Security, the tool needs ROS_SECURITY_* too\n";
  EXPECT_EQ(
    render_table(s, simple_options()), "(no endpoints discovered in domain 7)\n" + secured);
  EXPECT_NE(render_table(s, RenderOptions{}).find(secured), std::string::npos);
  auto document = simple_options();
  document.live = false;
  EXPECT_EQ(render_table(s, document), "(no endpoints discovered in domain 7)\n");
  s.endpoints = snapshot().endpoints;   // filtered out
  EXPECT_EQ(
    render_table(s, simple_options()), "(no endpoints discovered in domain 7)\n");
}

TEST(RenderTable, TheFilterNoteIsALineOfTheFoot)   // #283
{
  const std::string note = "filter: --problems: 1 of 2 pairs";
  WatchDecorations w;
  w.summary = "none";
  for (auto opt : {RenderOptions{}, simple_options()}) {
    auto s = snapshot();
    EXPECT_EQ(render_table(s, opt).find("filter:"), std::string::npos);
    opt.filter_note = note;
    auto out = render_table(s, opt);
    EXPECT_NE(out.find("\n\n" + note + "\n"), std::string::npos) << out;
    opt.watch = &w;
    out = render_table(s, opt);
    EXPECT_NE(out.find("\n\nchanges: none\n" + note + "\n"), std::string::npos) << out;
    opt.watch = nullptr;
    // a table the filter emptied is not one of a domain without endpoints
    s.topics.clear();
    out = render_table(s, opt);
    EXPECT_NE(out.find(note + "\n"), std::string::npos) << out;
    EXPECT_EQ(out.find("no endpoints discovered"), std::string::npos) << out;
    EXPECT_EQ(out.find("check: ROS_DOMAIN_ID"), std::string::npos) << out;
  }
}

TEST(RenderSimple, AServiceIsOneRow)
{
  const auto lines = lines_of(render_table(service_snapshot(), simple_options()));
  ASSERT_GE(lines.size(), 2u);
  EXPECT_EQ(lines[1].find("SERVICE /"), 0u) << lines[1];
  EXPECT_NE(
    lines[1].find("  1     1     SHM -> UDPv4  warning: 1 of 2 pairs"), std::string::npos)
    << lines[1];
  EXPECT_EQ(lines[2].find("  ! reply /add_two_ints_server@local -> /caller@local: "), 0u)
    << lines[2];
}

TEST(RenderSimple, AServiceThatIsPairedOneWayIsNotOk)
{
  auto s = service_snapshot();
  s.endpoints.pop_back();   // no reader of the replies
  s.topics = summarize(s.endpoints);
  const auto out = render_table(s, simple_options());
  EXPECT_EQ(out.find("  ok"), std::string::npos) << out;
  EXPECT_NE(out.find("  no way back\n"), std::string::npos) << out;
  // the replies have a row of their own, and the client is in the one above
  EXPECT_NE(out.find("  not matched\n"), std::string::npos) << out;
  EXPECT_EQ(out.find("no client"), std::string::npos) << out;

  Snapshot back;             // the replies only
  back.local_host_id = {1, 2, 3, 4};
  back.endpoints = {
    service_ep(
      true, "W2", "/add_two_ints_server", "rr/add_two_intsReply", kRes, kServerPrefix,
      LocatorKind::SHM, 7411),
    service_ep(
      false, "R2", "/caller", "rr/add_two_intsReply", kRes, kClientPrefix,
      LocatorKind::SHM, 7412)};
  back.topics = summarize(back.endpoints);
  const auto no_request = render_table(back, simple_options());
  EXPECT_NE(no_request.find("  no way to the server\n"), std::string::npos) << no_request;

  auto client = service_snapshot();
  client.endpoints.resize(1);
  client.topics = summarize(client.endpoints);
  const auto alone = render_table(client, simple_options());
  EXPECT_NE(alone.find("  no server\n"), std::string::npos) << alone;

  s.endpoints.resize(2);    // the client's request writer, the server's request reader
  s.endpoints.erase(s.endpoints.begin());
  s.topics = summarize(s.endpoints);
  const auto server = render_table(s, simple_options());
  EXPECT_NE(server.find("  no client\n"), std::string::npos) << server;
}

TEST(RenderSimple, ListeningToTheFeedbackIsNoClientButProvesTheServer)
{
  constexpr char kGoal[] = "example_interfaces::action::dds_::Fibonacci_SendGoal_Request_";
  constexpr char kFeedback[] = "example_interfaces::action::dds_::Fibonacci_FeedbackMessage_";
  const auto goal = [&](bool writer, const char * node, const char * participant) {
      return service_ep(
        writer, writer ? "W1" : "R1", node, "rq/fibonacci/_action/send_goalRequest", kGoal,
        participant);
    };
  const auto feedback = [&](bool writer, const char * node, const char * participant) {
      return service_ep(
        writer, writer ? "W2" : "R2", node, "rt/fibonacci/_action/feedback", kFeedback,
        participant, LocatorKind::SHM, writer ? 7411 : 7412);
    };
  const auto render = [](const std::vector<Endpoint> & endpoints) {
      Snapshot s;
      s.local_host_id = {1, 2, 3, 4};
      s.endpoints = endpoints;
      s.topics = summarize(s.endpoints);
      return render_table(s, simple_options());
    };
  // the server's goals have no writer; `ros2 topic echo` reads its feedback
  const auto listened = render(
    {goal(false, "/server", kServerPrefix), feedback(true, "/server", kServerPrefix),
      feedback(false, "/echo", kClientPrefix)});
  EXPECT_NE(listened.find("  no client\n"), std::string::npos) << listened;
  EXPECT_EQ(listened.find("not matched"), std::string::npos) << listened;
  // a client's goals have no reader yet, and a server sends feedback to another node
  const auto partial = render(
    {goal(true, "/client", "01.0f.00.00.03.00.2a.03.00.00.00.03"),
      feedback(true, "/server", kServerPrefix), feedback(false, "/echo", kClientPrefix)});
  EXPECT_NE(partial.find("  not matched\n"), std::string::npos) << partial;
  EXPECT_EQ(partial.find("no server"), std::string::npos) << partial;
}

TEST(RenderSimple, WatchMarksGhostsAndSummary)
{
  auto snap = snapshot();
  WatchDecorations w;
  w.marks[pair_key(snap.topics[0], snap.topics[0].pairs[0])] = '+';
  w.ghosts.push_back(
    GhostPair{PairKey{"/gone", "W5", "R5"}, "std_msgs/msg/Int32", "/a@local", "/b@local", "SHM"});
  w.summary = "+1 pair  -1 pair";
  auto opt = simple_options();
  opt.watch = &w;
  const auto parts = render_table_parts(snap, opt);
  EXPECT_EQ(
    parts.text(),
    std::string(
      "   TOPIC     PUBS  SUBS  TRANSPORT  VERDICT\n"
      "+  /chatter  1     1     SHM x1     ok: shared memory\n"
      "-  /gone     -     -     SHM        (removed)\n\n"
      "changes: +1 pair  -1 pair\n\n") + kDetails);
  EXPECT_EQ(parts.marked, (std::vector<size_t>{0, 1}));
  ASSERT_EQ(parts.anchors.size(), 2u);
  EXPECT_FALSE(parts.anchors[0].gone);
  EXPECT_TRUE(parts.anchors[1].gone);
  // the detailed view of the same snapshot has its rows under the same keys
  opt.simple = false;
  const auto detailed = render_table_parts(snap, opt);
  ASSERT_EQ(detailed.anchors.size(), 2u);
  EXPECT_EQ(detailed.anchors[0].key, parts.anchors[0].key);
  EXPECT_EQ(detailed.anchors[1].key, parts.anchors[1].key);
}

TEST(RenderSimple, OnlyTheTopicIsShortened)
{
  auto s = snapshot();
  s.topics[0].display_topic = "/a/very/long/topic/name/that/does/not/fit/anywhere";
  auto opt = simple_options();
  opt.fit_width = 60;
  auto lines = lines_of(render_table(s, opt));
  EXPECT_EQ(visible_width(lines[1]), 60u) << lines[1];
  EXPECT_EQ(lines[1].find("/a/very/long/"), 0u);
  EXPECT_NE(lines[1].find("…  1     1     SHM x1     ok: shared memory"), std::string::npos);
  EXPECT_EQ(lines[1].find('\033'), std::string::npos);
  opt.fit_width = 20;   // not less than 12 columns
  lines = lines_of(render_table(s, opt));
  EXPECT_EQ(lines[1].find("/a/very/lon…  1 "), 0u) << lines[1];
}

TEST(RenderSimple, MaxWidthTruncatesEveryLine)
{
  auto s = split_snapshot();
  s.shm.available = true;
  s.shm.warnings = {"shm-stale-files"};
  auto opt = simple_options();
  opt.max_width = 30;
  expect_width(render_table(s, opt), 30);
}

// ---- names from the network or a document (#280) -----------------------------------

TEST(Printable, ShowsControlsAndKeepsTheRest)
{
  EXPECT_EQ(printable("/chatter_ü/日本/😀 a-b"), "/chatter_ü/日本/😀 a-b");
  EXPECT_EQ(printable(""), "");
  // C0 and DEL: the three common ones by name, the others by their byte
  EXPECT_EQ(printable("a\nb\tc\rd"), "a\\nb\\tc\\rd");
  EXPECT_EQ(printable("\x1b[31m"), "\\x1b[31m");
  EXPECT_EQ(printable(std::string("x\0y", 3)), "x\\x00y");
  EXPECT_EQ(printable("\x01\x1f\x7f"), "\\x01\\x1f\\x7f");
  EXPECT_EQ(printable("a\\b"), "a\\\\b");
  // C1, bidirectional controls, line and paragraph separators
  EXPECT_EQ(printable("\xc2\x80\xc2\x85\xc2\x9f"), "\\u0080\\u0085\\u009f");
  EXPECT_EQ(printable("\xc2\xa0"), "\xc2\xa0");   // a no-break space is no control
  EXPECT_EQ(printable("\xe2\x80\xaa\xe2\x80\xae"), "\\u202a\\u202e");
  EXPECT_EQ(printable("\xe2\x81\xa6\xe2\x81\xa9"), "\\u2066\\u2069");
  EXPECT_EQ(printable("\xe2\x80\x8e\xe2\x80\x8f\xd8\x9c"), "\\u200e\\u200f\\u061c");
  EXPECT_EQ(printable("\xe2\x80\xa8\xe2\x80\xa9"), "\\u2028\\u2029");
  // invalid UTF-8, byte by byte
  EXPECT_EQ(printable("\xff\xfe"), "\\xff\\xfe");
  EXPECT_EQ(printable("a\x80z"), "a\\x80z");                         // a stray continuation
  EXPECT_EQ(printable("\xc0\xaf"), "\\xc0\\xaf");                    // overlong
  EXPECT_EQ(printable("\xe0\x80\xaf"), "\\xe0\\x80\\xaf");           // overlong
  EXPECT_EQ(printable("\xed\xa0\x80"), "\\xed\\xa0\\x80");           // a surrogate
  EXPECT_EQ(printable("\xf4\x90\x80\x80"), "\\xf4\\x90\\x80\\x80");  // above U+10FFFF
  EXPECT_EQ(printable("a\xe2\x82"), "a\\xe2\\x82");                  // cut short
  EXPECT_EQ(printable("\xe2\x82z"), "\\xe2\\x82z");
}

namespace
{
const char kHostile[] =
  "/n\x1b[31m\nfix: forged\r\x7f\xc2\x85\xe2\x80\xae\xff\xc0\xaf\xed\xa0\x80\xe2\x82";

/// `out` without the tool's own colors has no control character but the line ends, no
/// bidirectional control and no invalid UTF-8.
void expect_printable(const std::string & out)
{
  std::string rest;
  for (size_t i = 0; i < out.size(); ++i) {
    if (out[i] == '\033' && i + 1 < out.size() && out[i + 1] == '[') {
      size_t end = i + 2;
      while (end < out.size() && (std::isdigit(static_cast<unsigned char>(out[end])) ||
        out[end] == ';')) {++end;}
      if (end < out.size() && out[end] == 'm') {
        i = end;
        continue;
      }
    }
    if (out[i] != '\n' && out[i] != '\\') {rest += out[i];}
  }
  EXPECT_EQ(printable(rest), rest) << out;
  EXPECT_EQ(out.find("\nfix: forged"), std::string::npos) << out;
  // kHostile has no backslash: a doubled one means a value was escaped twice
  EXPECT_EQ(out.find("\\\\x1b"), std::string::npos) << out;
}

/// The snapshot of snapshot() with `name` in every name, code and text it can carry.
Snapshot named_snapshot(const std::string & name)
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  for (const bool writer : {true, false}) {
    Endpoint e = ep(writer, writer ? "W1" : "R1", name + (writer ? "w" : "r"), LocatorKind::UDPv4);
    e.dds_topic = "rt" + name;
    e.ros_topic = name;
    e.ros_type = name + "/msg/T";
    e.host_name = name + "host";
    e.process = name + "proc";
    e.unicast[0].address = name + "addr";
    s.endpoints.push_back(e);
  }
  s.topics = summarize(s.endpoints);
  auto & topic = s.topics[0];
  topic.unmatched_reasons = {name + "unmatched"};
  auto & v = topic.pairs[0].verdict;
  v.reasons.push_back(name + "reason");
  v.warnings.push_back(name + "warning");
  v.locator = s.endpoints[1].unicast[0];
  s.stats.enabled = true;
  s.stats.warnings = {name + "stats"};
  s.shm.available = true;
  s.shm.path = name + "shm";
  s.shm.warnings = {"shm-nearly-full", name + "shm-warning"};
  s.host.present = true;
  HostCounters::Overflow overflow;
  overflow.nodes = {name + "node"};
  overflow.guid_prefix = name + "prefix";
  overflow.kind = LocatorKind::UDPv4;
  overflow.port = 7411;
  overflow.drops = 3;
  s.host.overflows = {overflow};
  s.host.warnings = {"udp-receive-buffer-overflow", name + "host-warning"};
  Participant server;
  server.discovery_protocol = "SERVER";
  server.name = name + "server";
  server.guid_prefix = name + "server-prefix";
  s.participants.push_back(server);
  s.discovery.observer_protocol = name + "protocol";
  return s;
}
}  // namespace

TEST(RenderTable, NamesArePrintableAndRowsStayOneLine)   // #280
{
  const Snapshot hostile = named_snapshot(kHostile);
  const Snapshot plain = named_snapshot("/n");
  WatchDecorations w;
  w.ghosts.push_back(
    GhostPair{PairKey{hostile.topics[0].display_topic, "W9", "R9"}, kHostile,
      endpoint_label(hostile, hostile.endpoints[0], {}),
      endpoint_label(hostile, hostile.endpoints[1], {}), "UDPv4"});
  w.ghosts.push_back(
    GhostPair{PairKey{std::string(kHostile) + "gone", "W8", "R8"}, kHostile, "/a@local",
      "/b@local", "SHM"});
  WatchDecorations plain_w = w;
  plain_w.ghosts[0].key.topic = plain.topics[0].display_topic;
  plain_w.ghosts[0].writer_label = endpoint_label(plain, plain.endpoints[0], {});
  plain_w.ghosts[0].reader_label = endpoint_label(plain, plain.endpoints[1], {});
  plain_w.ghosts[1].key.topic = "/ngone";
  for (const bool simple : {false, true}) {
    for (const bool color : {false, true}) {
      for (const bool watch : {false, true}) {
        RenderOptions opt;
        opt.simple = simple;
        opt.wrap_width = 0;   // as many lines however long the names are
        opt.verbose = opt.explain = opt.locators = opt.advise = !simple;
        opt.color = color;
        opt.watch = watch ? &w : nullptr;
        const std::string out = render_table(hostile, opt);
        SCOPED_TRACE(out);
        expect_printable(out);
        const char shown[] = "\\x1b[31m\\nfix: forged\\r\\x7f\\u0085\\u202e\\xff\\xc0\\xaf";
        EXPECT_NE(out.find(shown), std::string::npos);
        opt.watch = watch ? &plain_w : nullptr;
        EXPECT_EQ(lines_of(out).size(), lines_of(render_table(plain, opt)).size());
      }
    }
  }
  // the escaped form is what is counted and cut
  RenderOptions opt;
  opt.verbose = true;
  opt.max_width = 40;
  expect_width(render_table(hostile, opt), 40);
}

TEST(RenderDoctor, NamesArePrintable)   // #280
{
  const auto report = doctor_report(named_snapshot(kHostile), true);
  for (const bool color : {false, true}) {
    const std::string out = render_doctor(report, 100, color);
    expect_printable(out);
    EXPECT_NE(out.find("\\nfix: forged"), std::string::npos) << out;
  }
}

TEST(RenderCheck, NamesArePrintable)   // #280
{
  ExpectRule rule;
  rule.topic = "^/n\x1b\\[31m\nfix";   // a policy is a document too
  rule.forbid_codes = {std::string(kHostile) + "reason"};
  rule.transport = {Transport::SHM};
  ExpectPolicy policy;
  policy.rules.push_back(rule);
  const auto report = check_expect(policy, named_snapshot(kHostile));
  ASSERT_FALSE(report.ok());
  for (const bool color : {false, true}) {
    const std::string out = render_check(report, color);
    expect_printable(out);
    EXPECT_EQ(lines_of(out).size(), 2 + report.violations.size()) << out;
  }
}

TEST(RenderAdvice, NamesArePrintable)   // #280
{
  Advice advice;
  AdviceAction a;
  a.codes = {"same-host-guid", kHostile};
  a.topics = {kHostile};
  a.nodes = {kHostile};
  a.content = "export A=1\n";
  advice.actions.push_back(a);
  AdviceProse p;
  p.code = kHostile;
  p.topics = {kHostile};
  HostCounters::Overflow overflow;
  overflow.nodes = {kHostile};
  p.overflow = OverflowDetail{{overflow}, 1.0};
  advice.prose.push_back(p);
  for (const bool color : {false, true}) {
    const std::string out = render_advice(advice, color);
    expect_printable(out);
    EXPECT_NE(out.find("\\nfix: forged"), std::string::npos) << out;
  }
}

// ---- the services of a node folded into one row (#286) ------------------------------

namespace
{
struct NodeService
{
  const char * name;
  const char * package;
  const char * type;
};

// what rclcpp offers on every node: Humble has the first six
const std::vector<NodeService> kNodeServices = {
  {"describe_parameters", "rcl_interfaces", "DescribeParameters"},
  {"get_parameter_types", "rcl_interfaces", "GetParameterTypes"},
  {"get_parameters", "rcl_interfaces", "GetParameters"},
  {"list_parameters", "rcl_interfaces", "ListParameters"},
  {"set_parameters", "rcl_interfaces", "SetParameters"},
  {"set_parameters_atomically", "rcl_interfaces", "SetParametersAtomically"},
  {"get_type_description", "type_description_interfaces", "GetTypeDescription"}};

/// The request reader and reply writer of `services` on `node`, offered on `participant`.
void offer(
  std::vector<Endpoint> & out, const std::string & node, const std::string & participant,
  const std::vector<NodeService> & services)
{
  for (const auto & s : services) {
    const std::string topic = node.substr(1) + "/" + s.name;
    const std::string type = std::string(s.package) + "::srv::dds_::" + s.type;
    const std::string guid = participant + node + s.name;
    out.push_back(
      service_ep(
        false, guid + "R", node, "rq/" + topic + "Request", type + "_Request_", participant));
    out.push_back(
      service_ep(
        true, guid + "W", node, "rr/" + topic + "Reply", type + "_Response_", participant));
  }
}

constexpr char kOtherServer[] = "01.0f.00.00.03.00.2a.03.00.00.00.03";

/// /listener and /talker with all seven, on participants of their own, and /chatter.
Snapshot node_services_snapshot()
{
  Snapshot s = snapshot();
  offer(s.endpoints, "/listener", kServerPrefix, kNodeServices);
  offer(s.endpoints, "/talker", kOtherServer, kNodeServices);
  s.topics = summarize(s.endpoints);
  return s;
}

size_t count_of(const std::string & text, const std::string & what)
{
  size_t n = 0;
  for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
    ++n;
  }
  return n;
}
}  // namespace

TEST(RenderFold, TheServicesOfANodeAreOneRowInBothViews)
{
  const auto snap = node_services_snapshot();
  const auto detailed = lines_of(render_table(snap, RenderOptions{}));
  // the column header, topics: and /chatter, a blank line, services: and the two rows
  ASSERT_EQ(detailed.size(), 7u) << render_table(snap, RenderOptions{});
  EXPECT_EQ(detailed[2].find("/chatter "), 0u) << detailed[2];
  EXPECT_EQ(detailed[5].find("SERVICE /listener/*  - -> /listener  "), 0u) << detailed[5];
  EXPECT_NE(
    detailed[5].find("  [7 parameter / type description services]  0     0     - -> -  "),
    std::string::npos) << detailed[5];
  // what the seven had in REASON
  EXPECT_NE(detailed[5].find("no-matching-"), std::string::npos) << detailed[5];
  EXPECT_EQ(detailed[6].find("SERVICE /talker/*  - -> /talker  "), 0u) << detailed[6];

  const auto out = render_table(snap, simple_options());
  const auto simple = lines_of(out);
  ASSERT_GE(simple.size(), 7u) << out;
  EXPECT_EQ(
    simple[5].find(
      "SERVICE /listener/*  - -> /listener  [7 parameter / type description services]  0  "),
    0u) << simple[5];
  EXPECT_EQ(simple[5].substr(simple[5].size() - 11), "  no client") << simple[5];
  EXPECT_EQ(simple[6].find("SERVICE /talker/*  - -> /talker  [7 "), 0u) << simple[6];
  EXPECT_EQ(out.find("get_parameters"), std::string::npos) << out;
}

TEST(RenderFold, NoFoldAndVerboseShowEveryService)
{
  const auto snap = node_services_snapshot();
  RenderOptions opt;
  opt.fold = false;
  const auto unfolded = render_table(snap, opt);
  EXPECT_EQ(lines_of(unfolded).size(), 19u) << unfolded;   // three more: the headings
  EXPECT_EQ(unfolded.find("/*"), std::string::npos) << unfolded;
  EXPECT_EQ(count_of(unfolded, "SERVICE /listener/"), 7u) << unfolded;
  opt.simple = true;
  const auto simple = render_table(snap, opt);
  EXPECT_EQ(count_of(simple, "SERVICE /"), 14u) << simple;

  opt = RenderOptions{};
  opt.verbose = true;
  const auto verbose = render_table(snap, opt);
  EXPECT_EQ(verbose.find("/*"), std::string::npos) << verbose;
  EXPECT_EQ(count_of(verbose, "SERVICE /"), 14u) << verbose;
  // the simple view has no -v: a verbose left over from the detailed one does not unfold
  opt.simple = true;
  EXPECT_EQ(count_of(render_table(snap, opt), "SERVICE /"), 2u);
}

TEST(RenderFold, OnlyTheTypesOfRclcppFold)
{
  Snapshot s = snapshot();
  // a service of the user that has the name of one of them, and another type
  offer(s.endpoints, "/listener", kServerPrefix, {kNodeServices[0], kNodeServices[3]});
  s.endpoints.push_back(
    service_ep(false, "U1", "/listener", "rq/listener/get_parametersRequest", kReq, kServerPrefix));
  s.endpoints.push_back(
    service_ep(true, "U2", "/listener", "rr/listener/get_parametersReply", kRes, kServerPrefix));
  s.topics = summarize(s.endpoints);
  const auto out = render_table(s, RenderOptions{});
  EXPECT_NE(out.find("SERVICE /listener/*  "), std::string::npos) << out;
  EXPECT_NE(out.find("[2 parameter / type description services]"), std::string::npos) << out;
  EXPECT_NE(
    out.find("SERVICE /listener/get_parameters  - -> /listener  example_interfaces/srv/AddTwoInts"),
    std::string::npos) << out;
}

TEST(RenderFold, AServiceWithAClientIsNotFolded)
{
  auto s = node_services_snapshot();
  // /caller calls /listener/get_parameters
  s.endpoints.push_back(
    service_ep(
      true, "C1", "/caller", "rq/listener/get_parametersRequest",
      "rcl_interfaces::srv::dds_::GetParameters_Request_", kClientPrefix));
  s.endpoints.push_back(
    service_ep(
      false, "C2", "/caller", "rr/listener/get_parametersReply",
      "rcl_interfaces::srv::dds_::GetParameters_Response_", kClientPrefix));
  s.topics = summarize(s.endpoints);
  const auto out = render_table(s, RenderOptions{});
  EXPECT_NE(out.find("SERVICE /listener/get_parameters  /caller -> /listener"), std::string::npos)
    << out;
  EXPECT_NE(out.find("[6 parameter / type description services]"), std::string::npos) << out;
  EXPECT_NE(out.find("[7 parameter / type description services]"), std::string::npos) << out;

  // a client whose pairs did not match keeps the server's row in sight ("not matched")
  const auto rows = display_rows(node_services_snapshot().topics);
  auto with_client = rows;
  DisplayRow client;
  client.kind = TopicKind::Service;
  client.name = "/listener/set_parameters";
  client.type = "rcl_interfaces/srv/SetParameters";
  client.client = &s.endpoints.back();
  client.requester = kClientPrefix;
  with_client.push_back(client);
  size_t servers = 0, folded = 0;
  for (const auto & r : fold_infrastructure_services(with_client)) {
    if (r.name == "/listener/set_parameters" && r.server != nullptr) {++servers;}
    if (r.name == "/listener/*") {folded = r.folded;}
  }
  EXPECT_EQ(servers, 1u);
  EXPECT_EQ(folded, 6u);
}

TEST(RenderFold, ASingleServiceKeepsItsRow)
{
  Snapshot s = snapshot();
  offer(s.endpoints, "/listener", kServerPrefix, {kNodeServices[2]});
  // two nodes in one participant are two rows, one service each
  offer(s.endpoints, "/a", kOtherServer, {kNodeServices[0]});
  offer(s.endpoints, "/b", kOtherServer, {kNodeServices[1]});
  s.topics = summarize(s.endpoints);
  const auto out = render_table(s, RenderOptions{});
  EXPECT_EQ(out.find("/*"), std::string::npos) << out;
  EXPECT_NE(out.find("SERVICE /listener/get_parameters  - -> /listener"), std::string::npos)
    << out;
  EXPECT_EQ(count_of(out, "SERVICE /"), 3u) << out;
}

TEST(RenderFold, HumbleHasSix)
{
  Snapshot s = snapshot();
  offer(
    s.endpoints, "/listener", kServerPrefix,
    std::vector<NodeService>(kNodeServices.begin(), kNodeServices.end() - 1));
  s.topics = summarize(s.endpoints);
  const auto out = render_table(s, RenderOptions{});
  EXPECT_NE(out.find("[6 parameter / type description services]"), std::string::npos) << out;
  EXPECT_EQ(count_of(out, "SERVICE /"), 1u) << out;
}

TEST(RenderFold, TheFiltersComeFirst)
{
  auto s = node_services_snapshot();
  filter_by_node(s.topics, [](const Endpoint & e) {return e.node_name == "/talker";});
  const auto out = render_table(s, RenderOptions{});
  EXPECT_NE(out.find("SERVICE /talker/*  - -> /talker"), std::string::npos) << out;
  EXPECT_EQ(out.find("/listener/"), std::string::npos) << out;

  // what a --topic filter leaves of a node is folded when it is two or more
  s = node_services_snapshot();
  s.topics.erase(
    std::remove_if(
      s.topics.begin(), s.topics.end(), [](const TopicSummary & t) {
        return t.display_topic.find("/listener/get_param") != 0;
      }),
    s.topics.end());
  const auto kept = render_table(s, RenderOptions{});
  EXPECT_NE(kept.find("[2 parameter / type description services]"), std::string::npos) << kept;
  EXPECT_EQ(count_of(kept, "SERVICE /"), 1u) << kept;
}

TEST(RenderFold, TheWatchAnchorAndNoMark)
{
  const auto snap = node_services_snapshot();
  WatchDecorations w;
  RenderOptions opt;
  opt.watch = &w;
  const auto parts = render_table_parts(snap, opt);
  ASSERT_EQ(parts.anchors.size(), 3u);
  EXPECT_EQ(parts.anchors[1].key, std::string("/listener/* ") + kServerPrefix);
  EXPECT_EQ(parts.anchors[2].key, std::string("/talker/* ") + kOtherServer);
  EXPECT_TRUE(parts.marked.empty());
  opt.simple = true;
  const auto simple = render_table_parts(snap, opt);
  ASSERT_EQ(simple.anchors.size(), 3u);
  EXPECT_EQ(simple.anchors[1].key, std::string("/listener/* ") + kServerPrefix);
  EXPECT_TRUE(simple.marked.empty());
}

TEST(RenderFold, JsonAndCsvAreUnchanged)
{
  const auto snap = node_services_snapshot();
  RenderOptions unfolded;
  unfolded.fold = false;
  EXPECT_EQ(render_json(snap, RenderOptions{}), render_json(snap, unfolded));
  EXPECT_EQ(render_csv(snap, RenderOptions{}), render_csv(snap, unfolded));
  EXPECT_NE(render_json(snap, RenderOptions{}).find("/listener/get_parameters"), std::string::npos);
}

TEST(RenderFold, TheNodeNameIsPrintable)   // #280
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  offer(s.endpoints, "/a\x1b[31m", kServerPrefix, kNodeServices);
  s.topics = summarize(s.endpoints);
  for (const bool simple : {false, true}) {
    RenderOptions opt;
    opt.simple = simple;
    const auto out = render_table(s, opt);
    expect_printable(out);
    EXPECT_NE(out.find("SERVICE /a\\x1b[31m/*  "), std::string::npos) << out;
  }
}

TEST(RenderFold, TheSampleOfAllTopics)
{
  std::ifstream in(std::string(FTV_SOURCE_DIR) + "/web/sample/sample_all.json");
  ASSERT_TRUE(in);
  const auto snap = parse_json(
    std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
  RenderOptions unfolded;
  unfolded.fold = false;
  for (const bool simple : {false, true}) {
    RenderOptions opt;
    opt.simple = unfolded.simple = simple;
    const auto out = render_table(snap, opt);
    const auto all = render_table(snap, unfolded);
    // five nodes, seven services each: 35 rows become 5
    EXPECT_EQ(lines_of(all).size() - lines_of(out).size(), 30u) << out;
    EXPECT_EQ(count_of(out, "SERVICE "), 5u) << out;
    EXPECT_EQ(count_of(out, "[7 parameter / type description services]"), 5u) << out;
    EXPECT_EQ(count_of(all, "SERVICE "), 35u) << all;
  }
}

TEST(RenderFold, AServiceThatGainsAClientLeavesTheFold)
{
  // before: /listener/* folds seven; after: /caller calls /listener/get_parameters
  auto after = node_services_snapshot();
  after.endpoints.push_back(
    service_ep(
      true, "C1", "/caller", "rq/listener/get_parametersRequest",
      "rcl_interfaces::srv::dds_::GetParameters_Request_", kClientPrefix));
  after.endpoints.push_back(
    service_ep(
      false, "C2", "/caller", "rr/listener/get_parametersReply",
      "rcl_interfaces::srv::dds_::GetParameters_Response_", kClientPrefix));
  after.topics = summarize(after.endpoints);
  for (const bool simple : {false, true}) {
    RenderOptions opt;
    opt.simple = simple;
    WatchState ws;
    auto before = node_services_snapshot();
    ws.diff(before, opt);
    ws.keep(std::move(before));
    auto now = after;
    now.topics = summarize(now.endpoints);
    ws.diff(now, opt);
    opt.watch = &ws.deco;
    const auto out = render_table(now, opt);
    std::string moved, folded;
    for (const auto & line : lines_of(out)) {
      if (line.find("SERVICE /listener/get_parameters ") != std::string::npos) {moved = line;}
      if (line.find("SERVICE /listener/* ") != std::string::npos) {folded = line;}
    }
    EXPECT_EQ(moved.find("+  SERVICE /listener/get_parameters  /caller -> /listener"), 0u)
      << out;
    EXPECT_EQ(folded.find("   SERVICE /listener/*  - -> /listener"), 0u) << out;  // no mark
    EXPECT_NE(folded.find("[6 parameter / type description services]"), std::string::npos)
      << out;
    EXPECT_EQ(count_of(out, "[7 parameter / type description services]"), 1u) << out;   // /talker
  }
}

// ---- headings by kind (#286) -------------------------------------------------------------

namespace
{
/// /chatter and a topic of a participant that is not a ROS node.
Snapshot two_kinds_snapshot()
{
  Snapshot s = snapshot();
  for (const bool writer : {true, false}) {
    Endpoint e = ep(writer, writer ? "W7" : "R7", "", LocatorKind::SHM);
    e.dds_topic = "Raw";
    e.dds_type = "RawType";
    e.ros_topic.clear();
    e.ros_type.clear();
    s.endpoints.push_back(e);
  }
  s.topics = summarize(s.endpoints);
  return s;
}

size_t line_of(const std::vector<std::string> & lines, const std::string & start)
{
  for (size_t i = 0; i < lines.size(); ++i) {
    if (lines[i].find(start) == 0) {return i;}
  }
  return lines.size();
}
}  // namespace

TEST(RenderHeadings, TopicsThenActionsThenServicesInBothViews)
{
  std::ifstream in(std::string(FTV_SOURCE_DIR) + "/web/sample/services.json");
  ASSERT_TRUE(in);
  const auto snap = parse_json(
    std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
  for (const bool simple : {false, true}) {
    RenderOptions opt;
    opt.simple = simple;
    const auto out = render_table(snap, opt);
    const auto lines = lines_of(out);
    const size_t topics = line_of(lines, "topics:");
    const size_t actions = line_of(lines, "actions:");
    const size_t services = line_of(lines, "services:");
    ASSERT_LT(services, lines.size()) << out;
    EXPECT_EQ(topics, 1u) << out;   // under the column header, no blank line
    EXPECT_EQ(lines[topics], "topics:");
    EXPECT_LT(topics, actions) << out;
    EXPECT_LT(actions, services) << out;
    EXPECT_EQ(lines[actions - 1], "") << out;
    EXPECT_EQ(lines[services - 1], "") << out;
    EXPECT_EQ(lines[actions + 1].find("ACTION /fibonacci "), 0u) << out;
    EXPECT_EQ(lines[services + 1].find("SERVICE /"), 0u) << out;
    EXPECT_EQ(count_of(out, "topics:\n"), 1u) << out;
    EXPECT_EQ(count_of(out, "non-ROS topics:"), 0u) << out;   // a kind without rows has none
    EXPECT_EQ(count_of(out, "removed:"), 0u) << out;
    // every row is under the heading of its kind
    for (size_t i = 0; i < lines.size(); ++i) {
      if (lines[i].find("ACTION /") == 0) {
        EXPECT_GT(i, actions) << out;
        EXPECT_LT(i, services) << out;
      } else if (lines[i].find("SERVICE /") == 0) {
        EXPECT_GT(i, services) << out;
      } else if (lines[i].find("/") == 0) {
        EXPECT_LT(i, actions) << out;
      }
    }
  }
}

TEST(RenderHeadings, ByNameInsideAKind)
{
  // offered and published against the order of the names
  Snapshot s = snapshot();
  offer(s.endpoints, "/talker", kOtherServer, kNodeServices);
  offer(s.endpoints, "/listener", kServerPrefix, kNodeServices);
  offer(s.endpoints, "/listener", kServerPrefix, {{"add", "example_interfaces", "AddTwoInts"}});
  Endpoint alpha = ep(true, "W8", "/talker", LocatorKind::SHM);
  alpha.dds_topic = "rt/alpha";
  alpha.ros_topic = "/alpha";
  s.endpoints.push_back(alpha);
  s.topics = summarize(s.endpoints);
  const auto names = [](const std::string & out) {
      std::vector<std::string> rows;
      for (const auto & line : lines_of(out)) {
        if (line.find("/") == 0 || line.find("SERVICE /") == 0) {
          rows.push_back(line.substr(0, line.find("  ")));
        }
      }
      return rows;
    };
  for (const bool simple : {false, true}) {
    RenderOptions opt;
    opt.simple = simple;
    // the folded row first among the services of its node
    const std::vector<std::string> folded = {
      "/alpha", "/chatter", "SERVICE /listener/*", "SERVICE /listener/add", "SERVICE /talker/*"};
    EXPECT_EQ(names(render_table(s, opt)), folded) << render_table(s, opt);
    opt.fold = false;
    const auto rows = names(render_table(s, opt));
    ASSERT_EQ(rows.size(), 17u) << render_table(s, opt);
    EXPECT_EQ(rows[0], "/alpha");
    EXPECT_EQ(rows[1], "/chatter");
    EXPECT_EQ(rows[2], "SERVICE /listener/add");
    EXPECT_EQ(rows[9], "SERVICE /listener/set_parameters_atomically");
    EXPECT_EQ(rows[10], "SERVICE /talker/describe_parameters");
    EXPECT_TRUE(std::is_sorted(rows.begin() + 2, rows.end())) << render_table(s, opt);
  }
}

TEST(RenderHeadings, ATableOfOneKindHasNone)
{
  for (const bool simple : {false, true}) {
    RenderOptions opt;
    opt.simple = simple;
    auto out = render_table(snapshot(), opt);
    EXPECT_EQ(out.find("topics:"), std::string::npos) << out;
    out = render_table(service_snapshot(), opt);
    EXPECT_EQ(out.find("services:"), std::string::npos) << out;
    // what a filter leaves decides: /chatter alone again
    auto s = two_kinds_snapshot();
    s.topics.erase(
      std::remove_if(
        s.topics.begin(), s.topics.end(),
        [](const TopicSummary & t) {return t.kind == TopicKind::Other;}),
      s.topics.end());
    out = render_table(s, opt);
    EXPECT_EQ(out.find("topics:"), std::string::npos) << out;
    // nor is the topic that is gone given one
    WatchDecorations w;
    w.ghosts.push_back(
      GhostPair{PairKey{"/gone", "W5", "R5"}, "std_msgs/msg/Int32", "/a@local", "/b@local",
        "SHM"});
    opt.watch = &w;
    out = render_table(snapshot(), opt);
    EXPECT_EQ(out.find("removed:"), std::string::npos) << out;
  }
}

TEST(RenderHeadings, NonRosTopicsLastAndBoldWithColor)
{
  const auto snap = two_kinds_snapshot();
  for (const bool simple : {false, true}) {
    RenderOptions opt;
    opt.simple = simple;
    const auto out = render_table(snap, opt);
    const auto lines = lines_of(out);
    ASSERT_GE(lines.size(), 6u) << out;
    EXPECT_EQ(lines[1], "topics:");
    EXPECT_EQ(lines[2].find("/chatter "), 0u) << out;
    EXPECT_EQ(lines[3], "");
    EXPECT_EQ(lines[4], "non-ROS topics:");
    EXPECT_EQ(lines[5].find("Raw "), 0u) << out;
    opt.color = true;
    const auto painted = render_table(snap, opt);
    EXPECT_NE(painted.find("\033[1mnon-ROS topics:\033[0m\n"), std::string::npos) << painted;
    opt.color = false;
    opt.max_width = 10;
    EXPECT_NE(render_table(snap, opt).find("\nnon-ROS t…"), std::string::npos);
  }
}

TEST(RenderHeadings, TheWatchAnchorsStartAtTheHeadings)
{
  const auto snap = two_kinds_snapshot();
  WatchDecorations w;
  w.marks[pair_key(snap.topics[0], snap.topics[0].pairs[0])] = '~';
  w.ghosts.push_back(
    GhostPair{PairKey{"/gone", "W5", "R5"}, "std_msgs/msg/Int32", "/a@local", "/b@local", "SHM"});
  for (const bool simple : {false, true}) {
    RenderOptions opt;
    opt.simple = simple;
    opt.watch = &w;
    const auto parts = render_table_parts(snap, opt);
    // topics: /chatter, blank, non-ROS topics: Raw, blank, removed: /gone
    ASSERT_EQ(parts.body.size(), 8u) << parts.text();
    EXPECT_EQ(parts.body[0], "topics:");
    EXPECT_EQ(parts.body[3], "non-ROS topics:");
    EXPECT_EQ(parts.body[6], "removed:");
    ASSERT_EQ(parts.anchors.size(), 3u);
    EXPECT_EQ(parts.anchors[0].line, 0u);
    EXPECT_EQ(parts.anchors[1].line, 3u);
    EXPECT_EQ(parts.anchors[2].line, 6u);
    EXPECT_TRUE(parts.anchors[2].gone);
    EXPECT_EQ(parts.anchors[2].key, "/gone");
    // the marks are on the rows, never on a heading
    const size_t first = parts.marked.front();
    ASSERT_EQ(parts.marked.size(), 2u);
    EXPECT_NE(parts.body[first].find("/chatter"), std::string::npos) << parts.text();
    EXPECT_EQ(parts.marked.back(), 7u);
  }
}

// ---- the heading of the pair cells (#284) -------------------------------------------------

namespace
{
/// Where the cell under `heading` starts in a row of the table.
size_t under(const std::string & head, const std::string & heading)
{
  const size_t at = head.find("  " + heading);
  EXPECT_NE(at, std::string::npos) << heading << " in " << head;
  return at + 2;
}

/// /chatter and a topic with longer node names, so that its pair label is the wider one.
Snapshot two_topics_snapshot()
{
  Snapshot s = stats_snapshot();
  auto w = ep(true, "W2", "/a_writer_with_a_long_name", LocatorKind::SHM);
  auto r = ep(false, "R2", "/a_reader_with_a_long_name", LocatorKind::SHM);
  for (auto * e : {&w, &r}) {
    e->dds_topic = "rt/other";
    e->ros_topic = "/other";
  }
  s.endpoints.push_back(w);
  s.endpoints.push_back(r);
  s.topics = summarize(s.endpoints);
  return s;
}
}  // namespace

TEST(RenderPairHeading, TheCellsOfEveryPairStandUnderIt)
{
  auto s = two_topics_snapshot();
  ASSERT_EQ(s.topics.size(), 2u);
  auto & measured = s.topics[0].pairs[0].measured;   // one pair with every cell, one with none
  measured.latency_available = true;
  measured.latency.add(0.4);   // "400 ms": bytes are columns
  measured.rate_available = true;
  measured.delivered_per_s = 10.0;
  RenderOptions opt;
  opt.verbose = true;
  const auto parts = render_table_parts(s, opt);
  ASSERT_EQ(parts.head.size(), 2u);
  const std::string & head = parts.head[1];
  EXPECT_EQ(head.find("    WRITER -> READER  "), 0u) << head;
  EXPECT_NE(head.find("  TRANSPORT  LATENCY  "), std::string::npos) << head;
  EXPECT_NE(head.find("  HZ    LOSS  MEASURED"), std::string::npos) << head;
  EXPECT_EQ(head.substr(head.size() - 8), "  REASON");
  size_t pairs = 0;
  for (const auto & row : parts.body) {
    if (row.find(" -> ") == std::string::npos) {continue;}
    ++pairs;
    const bool with_values = row.find("400 ms") != std::string::npos;
    EXPECT_EQ(row.find("    /"), 0u) << row;
    EXPECT_EQ(row.substr(under(head, "TRANSPORT") - 2, 7), "  SHM  ") << row;
    EXPECT_EQ(
      row.substr(under(head, "LATENCY") - 2, 4), with_values ? "  40" : "  - ") << row;
    EXPECT_EQ(row.substr(under(head, "HZ") - 2, 8), with_values ? "  10.0  " : "        ") << row;
    EXPECT_NE(row[under(head, "LOSS")], ' ') << row;
    EXPECT_EQ(row.substr(under(head, "MEASURED") - 2, 11), "  measured=") << row;
    EXPECT_EQ(row.substr(under(head, "REASON") - 2, 16), "  same-host-guid") << row;
  }
  EXPECT_EQ(pairs, 2u);

  // without --stats the pairs have no measured= cell, and the heading no MEASURED
  s.stats.enabled = false;
  const auto plain = render_table_parts(s, opt);
  ASSERT_EQ(plain.head.size(), 2u);
  EXPECT_EQ(plain.head[1].find("MEASURED"), std::string::npos);
  EXPECT_EQ(plain.head[1].substr(plain.head[1].size() - 14), "  LOSS  REASON");
  for (const auto & row : plain.body) {
    if (row.find(" -> ") == std::string::npos) {continue;}
    EXPECT_EQ(row.substr(under(plain.head[1], "REASON") - 2, 16), "  same-host-guid") << row;
  }
}

TEST(RenderPairHeading, OnlyWhereThereIsAPairRow)
{
  RenderOptions opt;
  EXPECT_EQ(render_table_parts(snapshot(), opt).head.size(), 1u) << "not without -v";
  opt.verbose = true;
  EXPECT_EQ(render_table_parts(snapshot(), opt).head.size(), 2u);
  Snapshot lone;
  lone.local_host_id = {1, 2, 3, 4};
  lone.endpoints.push_back(ep(true, "W1", "/talker", LocatorKind::SHM));
  lone.topics = summarize(lone.endpoints);
  EXPECT_EQ(render_table_parts(lone, opt).head.size(), 1u) << "a topic without a pair";
  opt.simple = true;
  EXPECT_EQ(render_table(snapshot(), opt).find("WRITER -> READER"), std::string::npos);
}

TEST(RenderPairHeading, UnderWatchTheMarkColumnIsLeftFree)
{
  for (const bool stats : {false, true}) {
    auto snap = stats ? stats_snapshot() : snapshot();
    WatchDecorations w;
    w.marks[pair_key(snap.topics[0], snap.topics[0].pairs[0])] = '~';
    w.ghosts.push_back(
      GhostPair{PairKey{"/chatter", "W1", "R9"}, "std_msgs/msg/String",
        "/talker@local", "/old_listener@local", "UDPv4"});
    RenderOptions opt;
    opt.verbose = true;
    opt.watch = &w;
    const auto parts = render_table_parts(snap, opt);
    ASSERT_EQ(parts.head.size(), 2u);
    const std::string & head = parts.head[1];
    EXPECT_EQ(head.find("       WRITER -> READER  "), 0u) << head;
    ASSERT_EQ(parts.body.size(), 3u) << parts.text();
    EXPECT_EQ(parts.body[1].find("~      /talker"), 0u) << parts.body[1];
    EXPECT_EQ(parts.body[1].substr(under(head, "TRANSPORT") - 2, 7), "  SHM  ");
    // the pair that is gone: its transport, and "(removed)" where the codes were
    EXPECT_EQ(parts.body[2].find("-      /talker@local -> /old_listener@local  "), 0u);
    EXPECT_EQ(parts.body[2].substr(under(head, "TRANSPORT") - 2, 9), "  UDPv4  ");
    EXPECT_EQ(parts.body[2].substr(under(head, "REASON") - 2), "  (removed)") << parts.text();
  }
}

TEST(RenderPairHeading, MemberRowsAndTheLinesUnderAPair)
{
  // a topic with a pair that has a remedy, and a service with a client: "request", "reply"
  Snapshot s = snapshot();
  s.endpoints.push_back(ep(false, "R7", "/listener_udp", LocatorKind::UDPv4));
  offer(s.endpoints, "/listener", kServerPrefix, {kNodeServices[0]});
  const std::string service = std::string("listener/") + kNodeServices[0].name;
  const std::string type =
    std::string(kNodeServices[0].package) + "::srv::dds_::" + kNodeServices[0].type;
  s.endpoints.push_back(
    service_ep(
      true, "C1", "/caller", "rq/" + service + "Request", type + "_Request_",
      kClientPrefix));
  s.endpoints.push_back(
    service_ep(
      false, "C2", "/caller", "rr/" + service + "Reply", type + "_Response_",
      kClientPrefix));
  s.topics = summarize(s.endpoints);
  RenderOptions opt;
  opt.verbose = opt.locators = opt.advise = true;
  const auto parts = render_table_parts(s, opt);
  ASSERT_EQ(parts.head.size(), 2u);
  const std::string & head = parts.head[1];
  size_t pairs = 0, members = 0, locators = 0, fixes = 0;
  const size_t transport = under(head, "TRANSPORT"), reason = under(head, "REASON");
  for (const auto & row : parts.body) {
    // the lines under a pair are not cells: they keep their indent, whatever the widths
    if (row.find("        locators: ") == 0) {++locators; continue;}
    if (row.find("        fix ") == 0) {++fixes; continue;}
    if (row.find("    ") != 0 || row.find(" -> ") == std::string::npos) {continue;}
    ++pairs;
    members += row.find("    request /caller@local -> /listener@local  ") == 0;
    members += row.find("    reply /listener@local -> /caller@local  ") == 0;
    // a member name is part of the first cell, so the other cells stay under their headings
    ASSERT_GT(row.size(), reason) << row;
    EXPECT_EQ(row.substr(transport - 2, 2), "  ") << row;
    EXPECT_NE(row[transport], ' ') << row;
    EXPECT_EQ(row.substr(reason - 2, 2), "  ") << row;
    EXPECT_NE(row[reason], ' ') << row;
  }
  EXPECT_EQ(pairs, 4u) << parts.text();
  EXPECT_EQ(members, 2u) << parts.text();
  EXPECT_EQ(locators, 1u) << parts.text();
  EXPECT_GE(fixes, 4u) << parts.text();
}

namespace
{
/// /chatter with `readers` more SHM readers on this host and two UDP readers on another host.
Snapshot many_readers_snapshot(size_t readers)
{
  Snapshot s = stats_snapshot();
  s.endpoints[0].unicast.push_back(Locator{LocatorKind::UDPv4, "10.0.0.1", 7411});
  for (size_t i = 0; i < readers; ++i) {
    auto r = ep(false, "RG" + std::to_string(i), "/reader_" + std::to_string(i), LocatorKind::SHM);
    r.unicast[0].port = static_cast<uint32_t>(7420 + i);
    s.endpoints.push_back(r);
  }
  for (const char * name : {"/far_a", "/far_b"}) {
    auto r = ep(false, std::string("RF") + name, name, LocatorKind::UDPv4);
    r.host_id = {9, 9, 9, 9};
    s.endpoints.push_back(r);
  }
  s.topics = summarize(s.endpoints);
  return s;
}

/// The endpoint `at` of many_readers_snapshot() gets a participant of its own ("PR<at>") that
/// publishes HISTORY_LATENCY: a reader of it reports the latency of its pairs, which their rate
/// is counted from.
void reports_latency(Snapshot & s, size_t at)
{
  auto & e = s.endpoints[at];
  e.participant_guid_prefix = "PR" + std::to_string(at);
  s.stats.statistics_writers.insert({e.participant_guid_prefix, kStatsHistoryLatencyTopic});
}

std::vector<std::string> grouped_body(const Snapshot & s, RenderOptions opt)
{
  opt.verbose = opt.group = true;
  return render_table_parts(s, opt).body;
}

size_t starting(const std::vector<std::string> & lines, const std::string & start)
{
  return static_cast<size_t>(std::count_if(
           lines.begin(), lines.end(),
           [&start](const std::string & l) {return l.find(start) == 0;}));
}
}  // namespace

TEST(RenderPairGroup, EqualPairsUnderOneLineAndMoreAboveTheThreshold)
{
  const Snapshot s = many_readers_snapshot(7);
  RenderOptions opt;
  opt.verbose = true;
  // not asked for: every pair is a row with its codes
  const auto plain = render_table_parts(s, opt);
  EXPECT_EQ(plain.text().find(" pairs, "), std::string::npos);
  EXPECT_EQ(starting(plain.body, "    /talker@local -> "), 10u);

  opt.group = true;
  const auto parts = render_table_parts(s, opt);
  const auto & body = parts.body;
  ASSERT_EQ(body.size(), 11u) << parts.text();
  // the codes once, on the line of the group; the first 5 pairs, then how many are left
  EXPECT_EQ(body[1].find("    8 pairs, local -> local  "), 0u) << body[1];
  EXPECT_NE(
    body[1].find("same-host-guid,datasharing-disabled-writer,both-shm-locators"),
    std::string::npos);
  EXPECT_EQ(body[2].find("      /talker@local -> /listener@local  "), 0u) << body[2];
  EXPECT_EQ(starting(body, "      /talker@local -> "), 7u);
  EXPECT_EQ(body[7], "      +3 more");
  // two pairs are a group as well, and all of it is listed
  EXPECT_EQ(body[8].find("    2 pairs, local -> host:09090909  "), 0u) << body[8];
  EXPECT_EQ(count_of(parts.text(), " more"), 1u);
  // the cells of a group and of its pairs stand under the headings; a pair has no codes
  const std::string & head = parts.head[1];
  const size_t transport = under(head, "TRANSPORT"), reason = under(head, "REASON");
  const size_t measured = under(head, "MEASURED");
  for (size_t i = 1; i < body.size(); ++i) {
    if (i == 7) {continue;}
    EXPECT_NE(body[i][transport], ' ') << body[i];
    EXPECT_EQ(body[i][transport - 1], ' ') << body[i];
    if (body[i].find(" pairs, ") != std::string::npos) {
      EXPECT_NE(body[i][reason], ' ') << body[i];
      EXPECT_EQ(body[i].find("measured="), std::string::npos) << body[i];
    } else {
      EXPECT_EQ(body[i].find("measured="), measured) << body[i];
      EXPECT_EQ(body[i].find("same-host-guid"), std::string::npos) << body[i];
      EXPECT_EQ(body[i].find("different-host"), std::string::npos) << body[i];
    }
  }

  // --group-all
  opt.group_max = 0;
  const auto all = render_table_parts(s, opt);
  EXPECT_EQ(all.body.size(), 13u) << all.text();
  EXPECT_EQ(all.text().find(" more"), std::string::npos);
  EXPECT_EQ(starting(all.body, "      /talker@local -> "), 10u);
}

TEST(RenderPairGroup, APairWithAWarningStaysOnItsOwnAndComesFirst)
{
  Snapshot s = many_readers_snapshot(3);
  // the last SHM pair and the last pair of all
  s.topics[0].pairs[3].verdict.warnings.push_back("shm-port-collision");
  auto & none = s.topics[0].pairs[5].verdict;
  none.transport = Transport::None;
  none.reasons = {"no-common-transport"};
  const auto body = grouped_body(s, RenderOptions());
  ASSERT_EQ(body.size(), 8u);
  EXPECT_EQ(body[1].find("    /talker@local -> /reader_2@local  "), 0u) << body[1];
  EXPECT_NE(body[1].find("shm-port-collision"), std::string::npos) << body[1];
  EXPECT_EQ(body[2].find("    /talker@local -> /far_b@host:09090909  "), 0u) << body[2];
  EXPECT_NE(body[2].find("no-common-transport"), std::string::npos) << body[2];
  EXPECT_EQ(body[3].find("    3 pairs, local -> local  "), 0u) << body[3];
  // what is left of the other group is one pair: an ordinary row, with its codes
  EXPECT_EQ(body[7].find("    /talker@local -> /far_a@host:09090909  "), 0u) << body[7];
  EXPECT_NE(body[7].find("different-host"), std::string::npos) << body[7];
}

TEST(RenderPairGroup, TheLatencyOfAGroupIsTheRangeOfItsPairs)
{
  Snapshot s = many_readers_snapshot(2);
  const double means[] = {0.000231, 0.000199, 0.000210};
  for (size_t i = 0; i < 3; ++i) {
    s.topics[0].pairs[i].measured.latency_available = true;
    s.topics[0].pairs[i].measured.latency.add(means[i]);
  }
  auto body = grouped_body(s, RenderOptions());
  EXPECT_NE(body[1].find("  199-231 µs (max 231 µs)  "), std::string::npos) << body[1];
  EXPECT_NE(body[2].find("  231 µs"), std::string::npos) << body[2];
  // no pair of the other group is measured
  EXPECT_NE(body[5].find("UDPv4      -  "), std::string::npos) << body[5];
  s.topics[0].pairs[0].measured.latency.add(0.003);
  body = grouped_body(s, RenderOptions());
  EXPECT_NE(body[1].find("  199 µs-1.62 ms (max 3.00 ms)  "), std::string::npos) << body[1];
}

TEST(RenderPairGroup, TheLatencyOfAGroupSaysHowManyPairsItCovers)
{
  // 7 pairs on this host, 3 of them with a latency
  Snapshot s = many_readers_snapshot(6);
  const double means[] = {0.000231, 0.000199, 0.000210};
  for (size_t i = 0; i < 3; ++i) {
    s.topics[0].pairs[i].measured.latency_available = true;
    s.topics[0].pairs[i].measured.latency.add(means[i]);
  }
  auto body = grouped_body(s, RenderOptions());
  EXPECT_EQ(body[1].find("    7 pairs, local -> local  "), 0u) << body[1];
  EXPECT_NE(body[1].find("  199-231 µs (max 231 µs, 3 of 7)  "), std::string::npos) << body[1];
  // every pair of the group: nothing to add
  for (size_t i = 3; i < 7; ++i) {
    s.topics[0].pairs[i].measured.latency_available = true;
    s.topics[0].pairs[i].measured.latency.add(0.000205);
  }
  body = grouped_body(s, RenderOptions());
  EXPECT_NE(body[1].find("  199-231 µs (max 231 µs)  "), std::string::npos) << body[1];
}

TEST(RenderPairGroup, LocatorsOnceUnderStatsWhateverThePacketsOfAPair)
{
  // the two pairs of the other host are reached at one address, and each has its packets
  Snapshot s = many_readers_snapshot(2);
  auto & pairs = s.topics[0].pairs;
  ASSERT_EQ(pairs.size(), 5u);
  const uint64_t packets[] = {40, 41};
  for (size_t i = 0; i < 2; ++i) {
    auto & p = pairs[3 + i];
    ASSERT_EQ(p.verdict.locator.kind, LocatorKind::UDPv4);
    p.measured.available = true;
    p.measured.transports = {Transport::UDPv4};
    p.measured.packets = packets[i];
    p.measured.locators = {MeasuredLocator{p.verdict.locator, packets[i], 0.0}};
  }
  RenderOptions opt;
  opt.locators = true;
  auto body = grouped_body(s, opt);
  // one line for the group, without a count; the counts are in the cells of the pairs
  EXPECT_EQ(
    starting(body, "        locators: UDPv4 10.0.0.1:7411 (selected = measured)"), 1u);
  EXPECT_EQ(starting(body, "          locators: UDPv4 "), 0u);
  EXPECT_EQ(starting(body, "          locators: SHM port "), 3u);
  // another locator carried the packets of one pair: a line under each pair, with its count
  pairs[4].measured.locators[0].locator.port = 7500;
  body = grouped_body(s, opt);
  EXPECT_EQ(starting(body, "        locators: UDPv4 "), 0u);
  EXPECT_EQ(
    starting(body, "          locators: UDPv4 10.0.0.1:7411 (selected = measured, 40 pkt)"), 1u);
  EXPECT_EQ(starting(body, "          locators: selected UDPv4 10.0.0.1:7411 | measured "), 1u);
  // without --group a pair has its line with its count
  opt.verbose = true;
  pairs[4].measured.locators[0].locator.port = 7411;
  const auto plain = render_table_parts(s, opt).body;
  EXPECT_EQ(
    starting(plain, "        locators: UDPv4 10.0.0.1:7411 (selected = measured, 41 pkt)"), 1u);
}

TEST(RenderPairGroup, TheCodesOfAGroupOnALineOfTheirOwnWhereTheyDoNotFit)
{
  // a terminal without --wide: the codes of the line of a group do not fit beside its cells
  const Snapshot s = many_readers_snapshot(2);
  RenderOptions opt;
  opt.verbose = opt.group = opt.explain = true;
  const auto wide = render_table_parts(s, opt);
  ASSERT_EQ(wide.body.size(), 8u) << wide.text();
  opt.fit_width = 100;
  const auto parts = render_table_parts(s, opt);
  const auto & body = parts.body;
  ASSERT_EQ(body.size(), 10u) << parts.text();
  // the line of the group ends at its last cell, and its codes follow before its pairs
  EXPECT_EQ(body[1].find("    3 pairs, local -> local  "), 0u) << body[1];
  EXPECT_EQ(body[1].find("same-host-guid"), std::string::npos) << body[1];
  EXPECT_NE(body[1].back(), ' ') << '[' << body[1] << ']';
  EXPECT_EQ(
    body[2], "        codes: same-host-guid,datasharing-disabled-writer,both-shm-locators");
  EXPECT_EQ(body[3].find("      /talker@local -> /listener@local  "), 0u) << body[3];
  // a pair of a group has no codes, so no such line either
  EXPECT_EQ(body[6].find("    2 pairs, local -> host:09090909  "), 0u) << body[6];
  EXPECT_NE(body[6].back(), ' ') << '[' << body[6] << ']';
  EXPECT_EQ(body[7].find("        codes: "), 0u) << body[7];
  EXPECT_EQ(starting(body, "        codes: "), 2u) << parts.text();
  EXPECT_EQ(starting(body, "      /talker@local -> "), 5u) << parts.text();
  for (const auto & line : body) {
    EXPECT_LE(line.size(), 100u) << line;
  }
}

TEST(RenderPairGroup, LocatorsOnceWhenEqualAndTheFixLinesOnce)
{
  const Snapshot s = many_readers_snapshot(2);
  RenderOptions opt;
  opt.locators = opt.advise = true;
  const auto body = grouped_body(s, opt);
  // every SHM reader has its own port: a line under each pair of the group
  EXPECT_EQ(starting(body, "          locators: SHM port "), 3u);
  // the pairs of the other host are reached at one address: a line for the group
  EXPECT_EQ(starting(body, "        locators: UDPv4 10.0.0.1:7411"), 1u);
  // a remedy belongs to a code, and the codes are on the line of the group
  EXPECT_EQ(starting(body, "        fix datasharing-disabled-writer: "), 1u);
  EXPECT_EQ(starting(body, "        fix different-host: "), 1u);
  EXPECT_EQ(starting(body, "          fix "), 0u);
}

TEST(RenderPairGroup, UnderWatchAMarkedPairAndAGhostAreNotInAGroup)
{
  const Snapshot s = many_readers_snapshot(3);
  WatchDecorations w;
  w.marks[pair_key(s.topics[0], s.topics[0].pairs[2])] = '+';
  w.ghosts.push_back(
    GhostPair{PairKey{"/chatter", "W1", "R9"}, "std_msgs/msg/String",
      "/talker@local", "/old_listener@local", "SHM"});
  RenderOptions opt;
  opt.watch = &w;
  const auto body = grouped_body(s, opt);
  ASSERT_EQ(body.size(), 10u);
  EXPECT_EQ(body[1].find("+      /talker@local -> /reader_1@local  "), 0u) << body[1];
  EXPECT_NE(body[1].find("same-host-guid"), std::string::npos) << body[1];
  // the line of a group has no mark
  EXPECT_EQ(body[2].find("       3 pairs, local -> local  "), 0u) << body[2];
  EXPECT_EQ(body[3].find("         /talker@local -> /listener@local  "), 0u) << body[3];
  EXPECT_EQ(body[6].find("       2 pairs, local -> host:09090909  "), 0u) << body[6];
  EXPECT_EQ(body[9].find("-      /talker@local -> /old_listener@local  "), 0u) << body[9];
}

TEST(RenderPairGroup, TheMemberOfAServiceIsPartOfTheGroup)
{
  // two clients of one service: two "request" pairs and two "reply" pairs
  Snapshot s = snapshot();
  offer(s.endpoints, "/listener", kServerPrefix, {kNodeServices[0]});
  const std::string service = std::string("listener/") + kNodeServices[0].name;
  const std::string type =
    std::string(kNodeServices[0].package) + "::srv::dds_::" + kNodeServices[0].type;
  for (const char * node : {"/caller_a", "/caller_b"}) {
    s.endpoints.push_back(
      service_ep(
        true, std::string("CW") + node, node, "rq/" + service + "Request",
        type + "_Request_", kClientPrefix));
    s.endpoints.push_back(
      service_ep(
        false, std::string("CR") + node, node, "rr/" + service + "Reply",
        type + "_Response_", kClientPrefix));
  }
  s.topics = summarize(s.endpoints);
  // the endpoints above share a port: give every pair a verdict that is no problem
  for (auto & t : s.topics) {
    for (auto & p : t.pairs) {
      p.verdict.transport = Transport::SHM;
      p.verdict.reasons = {"same-host-guid"};
      p.verdict.warnings.clear();
    }
  }
  const auto body = grouped_body(s, RenderOptions());
  EXPECT_EQ(starting(body, "    request 2 pairs, local -> local  "), 1u);
  EXPECT_EQ(starting(body, "    reply 2 pairs, local -> local  "), 1u);
  EXPECT_EQ(starting(body, "      request /caller_"), 2u);
  EXPECT_EQ(starting(body, "      reply /listener@local -> /caller_"), 2u);
}

TEST(RenderPairGroup, AMeasurementToLookAtStaysOnItsOwn)
{
  Snapshot s = many_readers_snapshot(4);
  auto & pairs = s.topics[0].pairs;
  for (size_t i = 0; i < 5; ++i) {
    auto & m = pairs[i].measured;
    m.available = m.delivered = m.rate_available = true;
    m.transports = {Transport::SHM};
    m.packets = 10;
    m.delivered_per_s = 10.0;
    m.reliability.available = m.reliability.lost_available = true;
  }
  pairs[1].measured.reliability.lost_packets = 2;   // a loss
  pairs[2].measured.reliability.resent = 1;         // a resend
  pairs[3].measured.rate_available = false;         // statistics, and no rate
  reports_latency(s, 4);                            // ... of its reader too
  pairs[4].measured.transports.clear();             // measured=none
  pairs[4].measured.delivered = false;
  const auto body = grouped_body(s, RenderOptions());
  // four rows of their own, with their cells and their codes; nothing is left to group on
  // this host but one pair
  ASSERT_EQ(body.size(), 9u);
  EXPECT_EQ(body[1].find("    /talker@local -> /reader_0@local  "), 0u) << body[1];
  EXPECT_NE(body[1].find("2 lost"), std::string::npos) << body[1];
  EXPECT_EQ(body[2].find("    /talker@local -> /reader_1@local  "), 0u) << body[2];
  EXPECT_NE(body[2].find("1 resent"), std::string::npos) << body[2];
  EXPECT_EQ(body[3].find("    /talker@local -> /reader_2@local  "), 0u) << body[3];
  EXPECT_EQ(body[4].find("    /talker@local -> /reader_3@local  "), 0u) << body[4];
  EXPECT_NE(body[4].find("measured=none "), std::string::npos) << body[4];
  for (size_t i = 1; i <= 5; ++i) {
    EXPECT_NE(body[i].find("same-host-guid"), std::string::npos) << body[i];
  }
  EXPECT_EQ(body[5].find("    /talker@local -> /listener@local  "), 0u) << body[5];
  // a participant without statistics says nothing about its pairs: they are a group
  EXPECT_EQ(body[6].find("    2 pairs, local -> host:09090909  "), 0u) << body[6];
}

TEST(RenderPairGroup, UnderWatchAProblemComesBeforeAMark)
{
  Snapshot s = many_readers_snapshot(3);
  s.topics[0].pairs[2].verdict.warnings.push_back("shm-port-collision");
  WatchDecorations w;
  w.marks[pair_key(s.topics[0], s.topics[0].pairs[0])] = '~';
  RenderOptions opt;
  opt.watch = &w;
  const auto body = grouped_body(s, opt);
  ASSERT_EQ(body.size(), 9u);
  EXPECT_EQ(body[1].find("       /talker@local -> /reader_1@local  "), 0u) << body[1];
  EXPECT_NE(body[1].find("shm-port-collision"), std::string::npos) << body[1];
  EXPECT_EQ(body[2].find("~      /talker@local -> /listener@local  "), 0u) << body[2];
  EXPECT_EQ(body[3].find("       2 pairs, local -> local  "), 0u) << body[3];
}

TEST(RenderPairGroup, TheConfidenceIsPartOfTheGroup)
{
  Snapshot s = many_readers_snapshot(3);
  s.topics[0].pairs[0].verdict.confidence = Confidence::Likely;
  s.topics[0].pairs[2].verdict.confidence = Confidence::Likely;
  const auto body = grouped_body(s, RenderOptions());
  ASSERT_EQ(body.size(), 10u);
  EXPECT_EQ(body[1].find("    2 pairs, local -> local  "), 0u) << body[1];
  EXPECT_NE(body[1].find("  SHM?  "), std::string::npos) << body[1];
  EXPECT_NE(body[2].find("/listener@local "), std::string::npos) << body[2];
  EXPECT_NE(body[3].find("/reader_1@local "), std::string::npos) << body[3];
  EXPECT_EQ(body[4].find("    2 pairs, local -> local  "), 0u) << body[4];
  EXPECT_EQ(body[4].find("SHM?"), std::string::npos) << body[4];
}

TEST(RenderPairGroup, NoGroupWhereEveryPairIsAProblemOrThereIsNone)
{
  Snapshot s = many_readers_snapshot(3);
  for (auto & p : s.topics[0].pairs) {
    p.verdict.warnings.push_back("shm-port-collision");
  }
  RenderOptions plain, group;
  plain.verbose = group.verbose = group.group = true;
  // the rows of -v, in their order
  EXPECT_EQ(render_table(s, group), render_table(s, plain));
  EXPECT_EQ(render_table(s, group).find(" pairs, "), std::string::npos);
  // a table without a topic
  const Snapshot empty;
  EXPECT_EQ(render_table(empty, group), render_table(empty, plain));
  // a topic without a pair
  Snapshot lonely = snapshot();
  lonely.endpoints.pop_back();
  lonely.topics = summarize(lonely.endpoints);
  EXPECT_EQ(render_table(lonely, group), render_table(lonely, plain));
}

TEST(RenderPairGroup, AnIdleTopicGroupsUnderStats)
{
  // statistics of every writer, and no pair of the topic has a rate: nothing to tell apart
  Snapshot s = many_readers_snapshot(4);
  auto & pairs = s.topics[0].pairs;
  for (size_t i = 0; i < 5; ++i) {
    auto & m = pairs[i].measured;
    m.available = m.delivered = true;
    m.transports = {Transport::SHM};
  }
  auto body = grouped_body(s, RenderOptions());
  ASSERT_EQ(body.size(), 10u);
  EXPECT_EQ(body[1].find("    5 pairs, local -> local  "), 0u) << body[1];
  // one pair with a rate: the others of the topic that have statistics and no rate are to
  // look at, and the pairs without statistics are still a group
  pairs[2].measured.rate_available = true;
  pairs[2].measured.delivered_per_s = 10.0;
  for (size_t at = 1; at <= 5; ++at) {
    reports_latency(s, at);   // every reader on this host
  }
  body = grouped_body(s, RenderOptions());
  ASSERT_EQ(body.size(), 9u);
  for (size_t i = 1; i <= 5; ++i) {
    EXPECT_EQ(body[i].find("    /talker@local -> "), 0u) << body[i];
    EXPECT_NE(body[i].find("same-host-guid"), std::string::npos) << body[i];
  }
  EXPECT_EQ(body[6].find("    2 pairs, local -> host:09090909  "), 0u) << body[6];
}

TEST(RenderPairGroup, AReaderWithoutStatisticsIsNotAPairWithoutARate)
{
  // statistics of the writer; three readers report their latency and have a rate, two were
  // started without FASTDDS_STATISTICS: nothing says their pairs are to look at
  Snapshot s = many_readers_snapshot(4);
  auto & pairs = s.topics[0].pairs;
  for (size_t i = 0; i < 5; ++i) {
    auto & m = pairs[i].measured;
    m.available = m.delivered = true;
    m.transports = {Transport::SHM};
    if (i < 3) {
      m.rate_available = true;
      m.delivered_per_s = 10.0;
      reports_latency(s, 1 + i);
    }
  }
  auto body = grouped_body(s, RenderOptions());
  ASSERT_EQ(body.size(), 10u);
  EXPECT_EQ(body[1].find("    5 pairs, local -> local  "), 0u) << body[1];
  EXPECT_EQ(body[7].find("    2 pairs, local -> host:09090909  "), 0u) << body[7];
  // statistics without HISTORY_LATENCY (DATA_COUNT only) give no rate either
  s.endpoints[5].participant_guid_prefix = "PR5";
  s.stats.statistics_writers.insert({"PR5", kStatsDataCountTopic});
  body = grouped_body(s, RenderOptions());
  EXPECT_EQ(body[1].find("    5 pairs, local -> local  "), 0u) << body[1];
  // one of the two has statistics after all: its pair has no rate where others have one
  reports_latency(s, 5);
  body = grouped_body(s, RenderOptions());
  ASSERT_EQ(body.size(), 10u);
  EXPECT_EQ(body[1].find("    /talker@local -> /reader_3@local  "), 0u) << body[1];
  EXPECT_EQ(body[2].find("    4 pairs, local -> local  "), 0u) << body[2];
  // a document without the list of the statistics writers: a sample of the participant
  s.stats.statistics_writers.clear();
  body = grouped_body(s, RenderOptions());
  EXPECT_EQ(body[1].find("    5 pairs, local -> local  "), 0u) << body[1];
  s.stats.participants_with_stats.insert(s.endpoints[5].participant_guid_prefix);
  body = grouped_body(s, RenderOptions());
  EXPECT_EQ(body[1].find("    /talker@local -> /reader_3@local  "), 0u) << body[1];
}

TEST(RenderPairGroup, TheTwoDirectionsOfAnActionMemberAreNotOneGroup)
{
  // send_goal of one client and one server: a request pair and a reply pair, both named
  // "send_goal", on one host
  constexpr char kGoal[] = "example_interfaces::action::dds_::Fibonacci_SendGoal_Request_";
  constexpr char kResult[] = "example_interfaces::action::dds_::Fibonacci_SendGoal_Response_";
  constexpr char kRequest[] = "rq/fibonacci/_action/send_goalRequest";
  constexpr char kReply[] = "rr/fibonacci/_action/send_goalReply";
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  s.endpoints = {
    service_ep(true, "W1", "/client", kRequest, kGoal, kClientPrefix),
    service_ep(false, "R1", "/server", kRequest, kGoal, kServerPrefix),
    service_ep(true, "W2", "/server", kReply, kResult, kServerPrefix),
    service_ep(false, "R2", "/client", kReply, kResult, kClientPrefix)};
  const auto no_problem = [&s]() {
      s.topics = summarize(s.endpoints);
      for (auto & t : s.topics) {
        for (auto & p : t.pairs) {
          p.verdict.transport = Transport::SHM;
          p.verdict.reasons = {"same-host-guid"};
          p.verdict.warnings.clear();
        }
      }
    };
  no_problem();
  RenderOptions plain;
  plain.verbose = true;
  auto body = grouped_body(s, RenderOptions());
  EXPECT_EQ(starting(body, "    send_goal /client@local -> /server@local  "), 1u);
  EXPECT_EQ(starting(body, "    send_goal /server@local -> /client@local  "), 1u);
  EXPECT_EQ(body, render_table_parts(s, plain).body);
  // a second client: two pairs each way, a group each way
  s.endpoints.push_back(service_ep(true, "W3", "/client_b", kRequest, kGoal, kClientPrefix));
  s.endpoints.push_back(service_ep(false, "R3", "/client_b", kReply, kResult, kClientPrefix));
  no_problem();
  body = grouped_body(s, RenderOptions());
  EXPECT_EQ(starting(body, "    send_goal 2 pairs, local -> local  "), 2u);
  EXPECT_EQ(starting(body, "      send_goal /client"), 2u);
  EXPECT_EQ(starting(body, "      send_goal /server@local -> /client"), 2u);
}

// ---- the summary line (#285) ------------------------------------------------------

namespace
{
/// /talker and three readers: /a on this host, /b on another one, and one without a name.
Snapshot summary_snapshot()
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  s.endpoints.push_back(ep(true, "W1", "/talker", LocatorKind::SHM));
  s.endpoints.push_back(ep(false, "R1", "/a", LocatorKind::SHM));
  s.endpoints.push_back(ep(false, "R2", "/b", LocatorKind::UDPv4));
  s.endpoints.push_back(ep(false, "R3", "", LocatorKind::UDPv4));
  s.endpoints[0].participant_guid_prefix = "p.talker";
  s.endpoints[1].participant_guid_prefix = "p.a";
  s.endpoints[2].participant_guid_prefix = "p.b";
  s.endpoints[2].host_id = {9, 9, 9, 9};
  s.endpoints[3].participant_guid_prefix = "p.b";   // of the participant of /b: no node more
  s.endpoints[3].host_id = {9, 9, 9, 9};
  s.topics = summarize(s.endpoints);
  // the verdicts of the test, whatever the rules say of these endpoints
  const Transport transports[] = {Transport::None, Transport::UDPv4, Transport::UDPv4};
  for (size_t i = 0; i < 3; ++i) {
    auto & v = s.topics[0].pairs[i].verdict;
    v.transport = transports[i];
    v.confidence = i == 2 ? Confidence::Likely : Confidence::Certain;
    v.reasons = {"same-host-guid"};
    v.warnings.clear();
  }
  return s;
}
}  // namespace

TEST(RenderSummary, CountsThePairsOfATransportAndTheHostsAndNodes)
{
  auto s = summary_snapshot();
  ASSERT_EQ(s.topics.size(), 1u);
  ASSERT_EQ(s.topics[0].pairs.size(), 3u);
  const RenderOptions opt;
  auto v = view_summary(s, opt);
  EXPECT_EQ(v.topics, 1u);
  EXPECT_EQ(v.pairs, 3u);
  ASSERT_EQ(v.transports.size(), 2u);
  EXPECT_EQ(v.transports[0].transport, Transport::UDPv4);   // a likely one counts with it
  EXPECT_EQ(v.transports[0].pairs, 2u);
  EXPECT_EQ(v.transports[1].transport, Transport::None);
  EXPECT_EQ(v.transports[1].pairs, 1u);
  EXPECT_EQ(v.hosts, 2u);
  EXPECT_EQ(v.nodes, 3u);    // /talker, /a, /b: the reader without a name is of /b's participant
  EXPECT_EQ(v.errors + v.warnings, 0u);
  EXPECT_EQ(
    summary_lines(v, opt), std::vector<std::string>{
    "1 topic, 3 pairs: UDPv4 2, NONE 1 | no errors or warnings | 2 hosts, 3 nodes"});

  // a participant without any name is a node of its own
  s.endpoints[3].participant_guid_prefix = "p.nameless";
  EXPECT_EQ(view_summary(s, opt).nodes, 4u);
  // NONE stays last however many pairs it has; among the others the most pairs first
  s.topics[0].pairs[1].verdict.transport = Transport::None;
  v = view_summary(s, opt);
  ASSERT_EQ(v.transports.size(), 2u);
  EXPECT_EQ(v.transports[0].transport, Transport::UDPv4);
  EXPECT_EQ(v.transports[1].pairs, 2u);
  s.topics[0].pairs[0].verdict.transport = Transport::SHM;
  s.topics[0].pairs[1].verdict.transport = Transport::SHM;
  v = view_summary(s, opt);
  EXPECT_EQ(v.transports[0].transport, Transport::SHM);
  EXPECT_EQ(v.transports[1].transport, Transport::UDPv4);
}

TEST(RenderSummary, ErrorsAndWarningsAreTheCodesOfDoctor)
{
  auto s = summary_snapshot();
  auto & pairs = s.topics[0].pairs;
  pairs[0].verdict.reasons = {"qos-incompatible-reliability"};
  pairs[1].verdict.warnings = {"reader-no-shm-locator"};
  pairs[2].verdict.warnings = {"reader-no-shm-locator", "writer-no-shm-locator"};
  const auto report = doctor_report(s, false);
  size_t errors = 0, warnings = 0;
  for (const auto & p : report.problems) {
    errors += p.severity == Severity::Error ? 1 : 0;
    warnings += p.severity == Severity::Warning ? 1 : 0;
  }
  ASSERT_EQ(errors, 1u);
  ASSERT_EQ(warnings, 2u);   // two codes, on two pairs and on one
  RenderOptions opt;
  const auto v = view_summary(s, opt);
  EXPECT_EQ(v.errors, 1u);
  EXPECT_EQ(v.warnings, 2u);
  EXPECT_TRUE(v.transports.back().error);
  EXPECT_EQ(
    summary_lines(v, opt)[0],
    "1 topic, 3 pairs: UDPv4 2, NONE 1 | 1 error, 2 warnings | 2 hosts, 3 nodes");
  opt.color = true;
  EXPECT_EQ(
    summary_lines(v, opt)[0],
    "1 topic, 3 pairs: \033[34mUDPv4\033[0m 2, \033[31mNONE\033[0m 1 | "
    "\033[31m1 error\033[0m, \033[33m2 warnings\033[0m | 2 hosts, 3 nodes");
  // a document-level code counts, as in doctor
  s.shm.warnings = {"shm-stale-files"};
  const auto more = doctor_report(s, false);
  ASSERT_EQ(more.problems.size(), report.problems.size() + 1);
  const auto with = view_summary(s, opt);
  EXPECT_EQ(
    with.errors + with.warnings, static_cast<size_t>(
      std::count_if(
        more.problems.begin(), more.problems.end(), [](const DoctorProblem & p) {
          return p.severity != Severity::Info;
        })));
}

TEST(RenderSummary, TheBarComesWithTheColors)
{
  ViewSummary v;
  v.topics = 7;
  v.pairs = 400;
  v.transports = {
    {Transport::SHM, 300, false}, {Transport::UDPv4, 99, false}, {Transport::None, 1, false}};
  v.warnings = 1;
  v.hosts = 1;
  v.nodes = 1;
  RenderOptions opt;
  EXPECT_EQ(
    summary_lines(v, opt), std::vector<std::string>{
    "7 topics, 400 pairs: SHM 300, UDPv4 99, NONE 1 | 0 errors, 1 warning | 1 host, 1 node"});
  opt.color = true;
  auto lines = summary_lines(v, opt);
  ASSERT_EQ(lines.size(), 2u);
  const auto blocks = [](size_t n) {
      std::string out;
      for (size_t i = 0; i < n; ++i) {
        out += "█";
      }
      return out;
    };
  // a block per 1/40 of the pairs, and one for a transport with fewer; NONE has no color
  EXPECT_EQ(
    lines[1], "\033[32mSHM " + blocks(30) + "\033[0m  \033[34mUDPv4 " + blocks(10) +
    "\033[0m  NONE █");
  EXPECT_NE(lines[0].find("0 errors, \033[33m1 warning\033[0m"), std::string::npos) << lines[0];
  // cut like every line of --watch
  opt.max_width = 20;
  lines = summary_lines(v, opt);
  EXPECT_EQ(visible_width(lines[0]), 20u);
  EXPECT_EQ(visible_width(lines[1]), 20u);
  // no pairs: no transports and no bar
  ViewSummary none;
  none.topics = 2;
  none.hosts = none.nodes = 1;
  opt.max_width = 0;
  EXPECT_EQ(
    summary_lines(none, opt), std::vector<std::string>{
    "2 topics, 0 pairs | no errors or warnings | 1 host, 1 node"});
}

TEST(RenderSummary, IsTheTopOfTheHeadOfBothViewsWhenAsked)
{
  const auto s = summary_snapshot();
  for (const bool simple : {false, true}) {
    for (const bool verbose : {false, true}) {
      if (simple && verbose) {continue;}
      RenderOptions opt;
      opt.simple = simple;
      opt.verbose = verbose;
      const auto without = render_table_parts(s, opt);
      opt.summary = true;
      const auto with = render_table_parts(s, opt);
      ASSERT_EQ(with.head.size(), without.head.size() + 2);
      EXPECT_EQ(
        with.head[0],
        "1 topic, 3 pairs: UDPv4 2, NONE 1 | no errors or warnings | 2 hosts, 3 nodes");
      EXPECT_EQ(with.head[1], "");
      EXPECT_EQ(with.summary, 2u);
      EXPECT_EQ(without.summary, 0u);
      EXPECT_EQ(
        std::vector<std::string>(with.head.begin() + 2, with.head.end()), without.head);
      EXPECT_EQ(with.body, without.body);
      EXPECT_EQ(with.foot, without.foot);
      EXPECT_EQ(with.text(), with.head[0] + "\n\n" + without.text());
      // a view without a topic has none
      RenderOptions plain;
      plain.simple = simple;
      EXPECT_EQ(render_table(Snapshot{}, opt), render_table(Snapshot{}, plain));
    }
  }
}

TEST(RenderTable, ATableWithoutARowIsItsFootInEveryView)   // #366
{
  WatchDecorations w;
  w.summary = "none";
  for (const bool simple : {false, true}) {
    for (const bool watch : {false, true}) {
      for (const bool summary : {false, true}) {
        RenderOptions opt;
        opt.simple = simple;
        opt.hint = false;
        opt.summary = summary;
        opt.watch = watch ? &w : nullptr;
        opt.order.top = 0;
        const auto parts = render_table_parts(snapshot(), opt);
        const std::string where = std::string(simple ? "simple" : "detailed") +
          (watch ? " watch" : "") + (summary ? " summary" : "") + ":\n" + parts.text();
        // no header over no row, and one blank line under the summary
        EXPECT_EQ(parts.head.size(), summary ? 2u : 0u) << where;
        EXPECT_TRUE(parts.body.empty()) << where;
        const std::vector<std::string> foot = watch ?
          std::vector<std::string>{"changes: none", "+1 more row (raise --top)"} :
        std::vector<std::string>{"+1 more row (raise --top)"};
        EXPECT_EQ(parts.foot, foot) << where;
      }
    }
  }
}

TEST(RenderTable, ABlankLineSeparatesGhostRowsFromTheFoot)   // #366
{
  // --watch --changes-only or diff: rows of removed pairs and no line of changes over the foot
  WatchDecorations w;
  w.ghosts.push_back(
    GhostPair{PairKey{"/chatter", "W1", "R9"}, "std_msgs/msg/String",
      "/talker@local", "/old@local", "SHM"});
  const std::string note = "filter: --problems: 0 of 1 pairs";
  for (auto opt : {RenderOptions{}, simple_options()}) {
    opt.watch = &w;
    Snapshot s;
    s.domain = 7;
    auto out = render_table(s, opt);
    EXPECT_NE(out.find("(removed)\n\n(no endpoints discovered in domain 7)\n"), std::string::npos)
      << out;
    opt.filter_note = note;
    out = render_table(s, opt);
    EXPECT_NE(out.find("(removed)\n\n" + note + "\n"), std::string::npos) << out;
    // and none over a foot that nothing is above
    opt.watch = nullptr;
    out = render_table(s, opt);
    EXPECT_EQ(out.rfind(note + "\n", 0), 0u) << out;
  }
}

// ---- a terminal: the transport and its problems, in one set of columns (#445) ------------

namespace
{
/// The tables of the documentation: /bounded by data sharing, /chatter by SHM to one reader
/// and by UDP to another that has no SHM.
Snapshot example_snapshot()
{
  Snapshot s;
  s.local_host_id = {1, 2, 3, 4};
  s.stats.enabled = true;
  const auto add = [&s](
    bool writer, const std::string & guid, const std::string & node, const std::string & topic,
    const std::string & type, LocatorKind kind) {
      auto e = ep(writer, guid, node, kind);
      e.dds_topic = "rt" + topic;
      e.ros_topic = topic;
      e.ros_type = type;
      e.participant_guid_prefix = "P-" + node;
      s.endpoints.push_back(e);
    };
  add(true, "W1", "/bounded_pub", "/bounded", "std_msgs/msg/Int32", LocatorKind::SHM);
  add(false, "R1", "/bounded_sub", "/bounded", "std_msgs/msg/Int32", LocatorKind::SHM);
  add(true, "W2", "/talker", "/chatter", "std_msgs/msg/String", LocatorKind::SHM);
  add(false, "R2", "/listener", "/chatter", "std_msgs/msg/String", LocatorKind::SHM);
  add(false, "R3", "/listener_udp", "/chatter", "std_msgs/msg/String", LocatorKind::UDPv4);
  s.topics = summarize(s.endpoints);
  const auto measure = [](Pair & p, Transport t, double latency, double hz) {
      p.verdict.transport = t;
      p.verdict.confidence = Confidence::Certain;
      p.verdict.reasons.clear();
      p.verdict.warnings.clear();
      p.measured.available = true;
      p.measured.latency_available = true;
      p.measured.latency = LatencyStat{};
      p.measured.latency.add(latency);
      p.measured.rate_available = true;
      p.measured.delivered_per_s = hz;
      p.measured.reliability.available = true;
      p.measured.reliability.lost_available = true;
    };
  for (auto & t : s.topics) {
    t.latency_available = t.reliability_available = t.lost_available = true;
    for (auto & p : t.pairs) {
      const std::string & reader = p.reader->node_name;
      if (reader == "/bounded_sub") {
        measure(p, Transport::DataSharing, 88.4e-6, 10.0);
      } else if (reader == "/listener") {
        measure(p, Transport::SHM, 273e-6, 1.0);
      } else {
        measure(p, Transport::UDPv4, 132e-6, 1.0);
        p.verdict.reasons = {"reader-no-shm-locator"};
      }
      t.latency = std::max(t.latency, p.measured.latency.mean());
    }
  }
  return s;
}

/// The example snapshot with the discovery summary of the documentation.
Snapshot example_with_discovery()
{
  auto s = example_snapshot();
  DiscoveryLoad d;
  d.participants = 5;
  d.protocols = {{"SIMPLE", 5}};
  d.processes = 5;
  d.hosts = 1;
  d.participant_pairs = 20;
  d.endpoints = 150;
  d.traffic = DiscoveryLoad::Traffic{};
  d.traffic->window_s = 3.0;
  s.discovery_load = d;
  return s;
}

std::string table_text(const TableParts & parts)
{
  std::string out;
  for (const auto * part : {&parts.head, &parts.body}) {
    for (const auto & line : *part) {
      out += line + "\n";
    }
  }
  return out;
}

/// The column where `word` starts in `line`.
size_t at(const std::string & line, const std::string & word)
{
  const auto i = line.find(word);
  return i == std::string::npos ? std::string::npos : visible_width(line.substr(0, i));
}
}  // namespace

TEST(RenderTerminal, FitsTheExampleAt155Columns)
{
  RenderOptions opt;
  opt.verbose = true;
  opt.fit_width = 155;
  EXPECT_EQ(
    render_table(example_with_discovery(), opt),
    "TOPIC     TYPE                 PUBS  SUBS  TRANSPORT         LATENCY  HZ    LOSS  REASON\n"
    "/bounded  std_msgs/msg/Int32   1     1     DATA_SHARING x1   88.4 µs        0\n"
    "  /bounded_pub -> /bounded_sub             DATA_SHARING      88.4 µs  10.0  0\n"
    "/chatter  std_msgs/msg/String  1     2     SHM x1, UDPv4 x1  273 µs         0     "
    "reader-no-shm-locator\n"
    "  /talker -> /listener                     SHM               273 µs   1.0   0\n"
    "  /talker -> /listener_udp                 UDPv4             132 µs   1.0   0     "
    "reader-no-shm-locator\n"
    "\n"
    "discovery: 5 participants (SIMPLE) in 5 processes on 1 host, 20 pairs, 150 endpoints\n"
    "\n"
    "more: --wide (every reason code, host ids, pids, max latency, measured packets, counters) | "
    "--explain (the codes of each pair and what they mean)\n");
}

TEST(RenderTerminal, ShortensTheTypeAt100Columns)
{
  RenderOptions opt;
  opt.verbose = true;
  opt.fit_width = 100;
  EXPECT_EQ(
    render_table(example_with_discovery(), opt),
    "TOPIC     TYPE             PUBS  SUBS  TRANSPORT         LATENCY  HZ    LOSS  REASON\n"
    "/bounded  std_msgs/Int32   1     1     DATA_SHARING x1   88.4 µs        0\n"
    "  /bounded_pub -> /bounded_sub         DATA_SHARING      88.4 µs  10.0  0\n"
    "/chatter  std_msgs/String  1     2     SHM x1, UDPv4 x1  273 µs         0     "
    "reader-no-shm-locator\n"
    "  /talker -> /listener                 SHM               273 µs   1.0   0\n"
    "  /talker -> /listener_udp             UDPv4             132 µs   1.0   0     "
    "reader-no-shm-locator\n"
    "\n"
    "discovery: 5 participants (SIMPLE) in 5 processes on 1 host, 20 pairs, 150 endpoints\n"
    "\n"
    "more: --wide (every reason code, host ids, pids, max latency, measured packets, counters)\n"
    "    --explain (the codes of each pair and what they mean)\n");
}

TEST(RenderTerminal, TheFootHasTheProblemsOfTheMachineAndTheFirstPartOfDiscovery)
{
  auto s = example_with_discovery();
  s.discovery_load->traffic->sent.multicast.bytes = 1000;   // a part that a terminal leaves out
  s.shm.available = true;
  s.shm.warnings = {"shm-stale-files"};
  s.host.present = true;
  s.host.warnings = {"socket-buffer-too-small"};
  RenderOptions opt;
  opt.verbose = true;
  opt.fit_width = 155;
  const auto text = render_table(s, opt);
  const auto foot = text.substr(text.find("\n\n") + 2);
  EXPECT_EQ(foot.find("! shared memory: "), 0u) << foot;
  EXPECT_NE(foot.find("! host: "), std::string::npos) << foot;
  EXPECT_EQ(foot.find("metatraffic"), std::string::npos) << foot;
  EXPECT_EQ(foot.find("shared memory: /"), std::string::npos) << foot;   // the usage line
  EXPECT_NE(foot.find("\ndiscovery: 5 participants"), std::string::npos) << foot;
  EXPECT_NE(foot.find("\n\nmore: --wide"), std::string::npos) << foot;
  // the pointer is for a terminal only, as the `details:` line of simple is
  opt.hint = false;
  EXPECT_EQ(render_table(s, opt).find("more:"), std::string::npos);
  // --explain and --wide keep the whole foot
  opt.hint = true;
  opt.explain = true;
  EXPECT_NE(render_table(s, opt).find("metatraffic"), std::string::npos);
  EXPECT_EQ(render_table(s, opt).find("more:"), std::string::npos);
}

TEST(RenderTerminal, NoPlainCodeNoMaxNoMeasuredColumn)
{
  auto s = example_snapshot();
  s.topics[0].pairs[0].verdict.reasons = {"same-host-guid", "both-shm-locators"};
  s.topics[0].pairs[0].measured.latency.add(0.01);   // a max
  s.topics[0].pairs[0].measured.packets = 5;
  RenderOptions opt;
  opt.verbose = true;
  opt.fit_width = 155;
  const auto text = table_text(render_table_parts(s, opt));   // the foot says "codes" in more:
  for (const char * word :
    {"codes", "same-host-guid", "(max ", "measured=", "MEASURED", "WRITER"})
  {
    EXPECT_EQ(text.find(word), std::string::npos) << word << "\n" << text;
  }
  // --explain, and no width, are the whole table
  opt.explain = true;
  EXPECT_NE(render_table(s, opt).find("MEASURED"), std::string::npos);
  opt.explain = false;
  opt.fit_width = 0;
  EXPECT_NE(render_table(s, opt).find("(max "), std::string::npos);
}

TEST(RenderTerminal, TheColumnsOfEveryRowStartWhereTheHeadingSaysAtAnyWidth)
{
  for (const size_t width : {155u, 120u, 100u, 80u, 60u}) {
    RenderOptions opt;
    opt.verbose = true;
    opt.fit_width = width;
    const auto parts = render_table_parts(example_snapshot(), opt);
    ASSERT_EQ(parts.head.size(), 1u);
    for (const auto & line : parts.body) {
      EXPECT_LE(visible_width(line), width) << line;
    }
    for (const auto & line : parts.head) {
      EXPECT_LE(visible_width(line), width) << line;
    }
    // the cells of a row that is cut at the right are not under the heading any more; the
    // widths that fit without that must keep them there
    if (width >= 100) {
      const size_t transport = at(parts.head[0], "TRANSPORT");
      for (const auto & line : parts.body) {
        const auto cell = line.find("DATA_SHARING") != std::string::npos ? "DATA_SHARING" :
          line.find("SHM") != std::string::npos ? "SHM" : "UDPv4";
        EXPECT_EQ(at(line, cell), transport) << line;
      }
    }
    // a code is whole while the rows fit without a cut at the right
    if (width >= 98) {
      EXPECT_NE(table_text(parts).find("reader-no-shm-locator"), std::string::npos);
    }
  }
}

TEST(RenderTerminal, TheStepsCutTypeThenNamesThenTheRowsAtTheRight)
{
  RenderOptions opt;
  opt.verbose = true;
  const auto s = example_snapshot();
  const auto rendered = [&](size_t width) {
      opt.fit_width = width;
      const auto parts = render_table_parts(s, opt);
      for (const auto * part : {&parts.head, &parts.body}) {
        for (const auto & line : *part) {
          EXPECT_LE(visible_width(line), width) << line;
        }
      }
      return table_text(parts);
    };
  // S0 takes 103 columns, S1 the "/msg/" of a type off for 100
  EXPECT_NE(rendered(103).find("std_msgs/msg/Int32"), std::string::npos);
  auto text = rendered(102);
  EXPECT_NE(text.find("std_msgs/Int32"), std::string::npos) << text;
  EXPECT_EQ(text.find("\u2026"), std::string::npos) << text;
  // S2: the type is cut, from 12 columns on, and the codes stay whole
  text = rendered(98);
  EXPECT_NE(text.find("std_msgs/Stri\u2026"), std::string::npos) << text;
  EXPECT_NE(text.find("reader-no-shm-locator"), std::string::npos) << text;
  // S3: the rows that still do not fit end in an ellipsis
  text = rendered(70);
  EXPECT_NE(text.find("\u2026"), std::string::npos) << text;
}

TEST(RenderTerminal, WithoutStatisticsThereAreNoMeasuredColumns)
{
  auto s = example_snapshot();
  s.stats.enabled = false;
  RenderOptions opt;
  opt.verbose = true;
  opt.fit_width = 155;
  const auto parts = render_table_parts(s, opt);
  ASSERT_EQ(parts.head.size(), 1u);
  for (const char * word : {"LATENCY", "HZ", "LOSS"}) {
    EXPECT_EQ(parts.head[0].find(word), std::string::npos) << word;
  }
  const auto reason = at(parts.head[0], "REASON");
  EXPECT_EQ(at(parts.body[4], "reader-no-shm-locator"), reason) << table_text(parts);
  EXPECT_EQ(at(parts.body[2], "reader-no-shm-locator"), reason) << table_text(parts);
}

TEST(RenderTerminal, TheHostAndThePidOnlyWhereTheyTellTwoEndpointsApart)
{
  auto s = example_snapshot();
  RenderOptions opt;
  opt.verbose = true;
  opt.fit_width = 155;
  EXPECT_EQ(table_text(render_table_parts(s, opt)).find('@'), std::string::npos);
  // a second host: every label has its host
  s.endpoints = example_snapshot().endpoints;
  s.endpoints[4].host_id = {9, 9, 9, 9};
  s.topics = summarize(s.endpoints);
  auto text = table_text(render_table_parts(s, opt));
  EXPECT_NE(text.find("/talker@local -> /listener@local"), std::string::npos) << text;
  EXPECT_NE(text.find("/listener_udp@host:09090909"), std::string::npos) << text;
  EXPECT_EQ(text.find('('), std::string::npos) << text;
  // two participants of one name: the pid of each
  s = example_snapshot();
  s.endpoints[3].node_name = "/talker";
  s.endpoints[3].process = "222";
  s.endpoints[2].process = "111";
  s.topics = summarize(s.endpoints);
  text = table_text(render_table_parts(s, opt));
  EXPECT_NE(text.find("/talker(111) -> /talker(222)"), std::string::npos) << text;
}

TEST(RenderTerminal, AMeasuredTransportThatIsNotTheForecastIsNamedInTheTransportCell)
{
  auto s = example_snapshot();
  auto & pair = s.topics[1].pairs[0];
  pair.measured.transports = {Transport::UDPv4};
  RenderOptions opt;
  opt.verbose = true;
  opt.fit_width = 155;
  EXPECT_EQ(render_table(s, opt).find("(measured"), std::string::npos);
  pair.verdict.warnings = {"measured-transport-mismatch"};
  opt.color = true;
  const auto text = render_table(s, opt);
  EXPECT_NE(text.find("SHM\033[0m \033[33m(measured UDPv4)\033[0m"), std::string::npos) << text;
  // the code stays whole and painted
  EXPECT_NE(text.find("\033[33m!measured-transport-mismatch\033[0m"), std::string::npos) << text;
}

TEST(RenderTerminal, WatchAndGroupKeepTheColumns)
{
  auto s = example_snapshot();
  WatchDecorations w;
  w.marks[pair_key(s.topics[1], s.topics[1].pairs[0])] = '+';
  w.ghosts.push_back(
    GhostPair{PairKey{"/chatter", "W2", "R9"}, "std_msgs/msg/String", "/talker@local",
      "/old_listener@local", "UDPv4"});
  w.ghosts.push_back(
    GhostPair{PairKey{"/gone", "W5", "R5"}, "std_msgs/msg/Int32", "/a@local", "/b@local", "SHM"});
  RenderOptions opt;
  opt.verbose = true;
  opt.watch = &w;
  opt.fit_width = opt.max_width = 155;
  const auto parts = render_table_parts(s, opt);
  ASSERT_EQ(parts.head.size(), 1u);
  const size_t transport = at(parts.head[0], "TRANSPORT");
  size_t ghosts = 0;
  for (const auto & line : parts.body) {
    EXPECT_LE(visible_width(line), 155u) << line;
    if (line.find("(removed)") != std::string::npos) {++ghosts;}
    if (line.find("old_listener") != std::string::npos) {
      EXPECT_EQ(at(line, "UDPv4"), transport) << line;
    }
  }
  EXPECT_EQ(ghosts, 2u) << table_text(parts);

  // --group: the line of a group is a label, its transport and its latency, no hosts on one host
  auto many = many_readers_snapshot(2);
  RenderOptions grouped;
  grouped.verbose = grouped.group = true;
  grouped.fit_width = 155;
  const auto body = render_table_parts(many, grouped);
  ASSERT_EQ(body.head.size(), 1u);
  const auto text = table_text(body);
  // two hosts here, so the group names them
  EXPECT_NE(text.find("  3 pairs, local -> local  "), std::string::npos) << text;
  EXPECT_NE(text.find("2 pairs, local -> host:09090909"), std::string::npos) << text;
  EXPECT_EQ(text.find("(max "), std::string::npos) << text;
}

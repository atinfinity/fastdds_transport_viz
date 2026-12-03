// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/row_sort.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{

/// Topics built by hand; the endpoints live as long as the fixture.
class RowSortTest : public ::testing::Test
{
protected:
  const Endpoint * endpoint(const std::string & participant, bool writer)
  {
    endpoints_.emplace_back();
    endpoints_.back().participant_guid_prefix = participant;
    endpoints_.back().is_writer = writer;
    return &endpoints_.back();
  }

  /// A topic with one writer of participant "w" and no reader yet.
  TopicSummary & topic(const std::string & name, TopicKind kind = TopicKind::Topic)
  {
    topics.emplace_back();
    auto & t = topics.back();
    t.display_topic = name;
    t.kind = kind;
    if (kind == TopicKind::Service) {
      t.group = name;
      t.direction = GroupDirection::ToServer;
    }
    t.writers.push_back(endpoint("w", true));
    return t;
  }

  /// One more reader of the topic's writer.
  Pair & pair(
    TopicSummary & t, Transport transport, const std::vector<std::string> & reasons = {},
    const std::vector<std::string> & warnings = {})
  {
    Pair p;
    p.writer = t.writers.front();
    p.reader = endpoint("r", false);
    p.verdict.transport = transport;
    p.verdict.reasons = reasons;
    p.verdict.warnings = warnings;
    t.readers.push_back(p.reader);
    t.pairs.push_back(p);
    return t.pairs.back();
  }

  std::vector<std::string> topic_names(SortKey key)
  {
    auto sorted = topics;
    sort_topics(sorted, key);
    std::vector<std::string> out;
    for (const auto & t : sorted) {
      out.push_back(t.display_topic);
    }
    return out;
  }

  /// The rows of the table as render_table orders them before the kinds are put together.
  std::vector<std::string> row_names(SortKey key)
  {
    auto rows = display_rows(topics);
    sort_rows(rows, key);
    std::vector<std::string> out;
    for (const auto & r : rows) {
      out.push_back(r.name);
    }
    return out;
  }

  std::deque<Endpoint> endpoints_;
  std::vector<TopicSummary> topics;
};

using Names = std::vector<std::string>;

}  // namespace

TEST(RowSortParse, TheKeysOfTheIssue)
{
  for (const char * name :
    {"name", "transport", "latency", "hz", "loss", "bytes", "severity"})
  {
    EXPECT_EQ(to_string(parse_sort_key(name)), name);
  }
  for (const char * bad : {"", "Latency", "latency ", "rate", "name,hz"}) {
    EXPECT_THROW(parse_sort_key(bad), RowSortError) << bad;
  }
  try {
    parse_sort_key("rate");
    FAIL();
  } catch (const RowSortError & e) {
    EXPECT_STREQ(
      e.what(), "--sort: unknown key 'rate' (one of name, transport, latency, hz, loss, "
      "bytes, severity)");
  }
}

TEST(RowSortParse, TheOptionsAsGiven)
{
  RowOrder order;
  EXPECT_FALSE(order.active());
  EXPECT_EQ(order.text(), "");
  order.top = 5;
  EXPECT_TRUE(order.active());
  EXPECT_EQ(order.text(), "--top 5");
  order.sort = SortKey::Latency;
  EXPECT_EQ(order.text(), "--sort latency --top 5");
  order.top.reset();
  EXPECT_EQ(order.text(), "--sort latency");
  // --top 0 is given too
  order.top = 0;
  EXPECT_TRUE(order.active());
}

TEST(RowSortParse, TheSKeyOfWatchCyclesTheKeys)   // #283
{
  std::optional<SortKey> key;
  std::vector<std::string> cycle;
  for (int i = 0; i < 8; ++i) {
    key = next_sort_key(key);
    cycle.push_back(key ? to_string(*key) : "-");
  }
  EXPECT_EQ(
    cycle, (std::vector<std::string>{
    "transport", "latency", "hz", "loss", "bytes", "severity", "-", "transport"}));
  EXPECT_EQ(next_sort_key(SortKey::Name), SortKey::Transport);   // --sort name: the default
  for (const SortKey k : {SortKey::Latency, SortKey::Hz, SortKey::Loss, SortKey::Bytes}) {
    EXPECT_TRUE(measured_key(k)) << to_string(k);
  }
  for (const SortKey k : {SortKey::Name, SortKey::Transport, SortKey::Severity}) {
    EXPECT_FALSE(measured_key(k)) << to_string(k);
  }
}

TEST(RowSortParse, TheRowsLeftOutAreCounted)
{
  EXPECT_EQ(more_rows_note(0), "");
  EXPECT_EQ(more_rows_note(1), "+1 more row (raise --top)");
  EXPECT_EQ(more_rows_note(52), "+52 more rows (raise --top)");
}

TEST_F(RowSortTest, NameIsTheOrderOfTheTable)
{
  pair(topic("/b"), Transport::UDPv4);
  pair(topic("/c"), Transport::None);
  pair(topic("/a"), Transport::SHM);
  EXPECT_EQ(topic_names(SortKey::Name), (Names{"/a", "/b", "/c"}));
  // display_rows() is by name already, and --sort name leaves it so
  EXPECT_EQ(row_names(SortKey::Name), (Names{"/a", "/b", "/c"}));
  EXPECT_FALSE(sort_value(SortKey::Name, topics[0]).has_value());
}

TEST_F(RowSortTest, TransportPutsTheFarthestFirstAndATopicWithoutPairsLast)
{
  pair(topic("/shm"), Transport::SHM);
  topic("/alone").unmatched_reasons = {"no-matching-reader"};
  pair(topic("/ds"), Transport::DataSharing);
  pair(topic("/udp6"), Transport::UDPv6);
  pair(topic("/tcp6"), Transport::TCPv6);
  pair(topic("/none"), Transport::None);
  pair(topic("/tcp4"), Transport::TCPv4);
  // one pair over UDPv4 among those in shared memory is what there is to look at
  auto & mixed = topic("/mixed");
  pair(mixed, Transport::SHM);
  pair(mixed, Transport::UDPv4);
  pair(mixed, Transport::SHM);

  const Names expected{"/none", "/mixed", "/udp6", "/tcp4", "/tcp6", "/shm", "/ds", "/alone"};
  EXPECT_EQ(topic_names(SortKey::Transport), expected);
  EXPECT_EQ(row_names(SortKey::Transport), expected);
  EXPECT_FALSE(sort_value(SortKey::Transport, topics[1]).has_value());
}

TEST_F(RowSortTest, AMeasuredKeyPutsTheRowsWithoutTheMeasurementLast)
{
  const auto measured = [&](
    const std::string & name, double latency, double hz, double bytes, uint64_t lost,
    uint64_t resent) -> TopicSummary & {
      auto & t = topic(name);
      Pair & p = pair(t, Transport::UDPv4);
      p.measured.available = true;
      p.measured.bytes = bytes;
      p.measured.latency_available = true;
      p.measured.latency.add(latency);
      p.measured.rate_available = true;
      p.measured.delivered_per_s = hz;
      p.measured.reliability.available = true;
      p.measured.reliability.lost_available = true;
      p.measured.reliability.lost_packets = lost;
      p.measured.reliability.resent = resent;
      t.latency_available = t.reliability_available = t.lost_available = true;
      t.latency = latency;
      t.lost_packets = lost;
      t.resent = resent;
      return t;
    };
  pair(topic("/a_unmeasured"), Transport::UDPv4);
  measured("/b", 0.002, 10.0, 300.0, 0, 4);
  measured("/c", 0.005, 30.0, 100.0, 7, 0);
  measured("/d", 0.001, 20.0, 200.0, 0, 9);
  topic("/e_alone");
  // a second, slower and busier pair of /b: the slowest pair is the latency of a row, the
  // highest rate its hz, and the bytes are those of all its pairs
  Pair & more = pair(topics[1], Transport::UDPv4);
  more.measured.available = true;
  more.measured.bytes = 50.0;
  more.measured.latency_available = true;
  more.measured.latency.add(0.004);
  more.measured.rate_available = true;
  more.measured.delivered_per_s = 25.0;

  for (const bool rows : {false, true}) {
    const auto names = [&](SortKey key) {return rows ? row_names(key) : topic_names(key);};
    EXPECT_EQ(names(SortKey::Latency), (Names{"/c", "/b", "/d", "/a_unmeasured", "/e_alone"}));
    EXPECT_EQ(names(SortKey::Hz), (Names{"/c", "/b", "/d", "/a_unmeasured", "/e_alone"}));
    EXPECT_EQ(names(SortKey::Bytes), (Names{"/b", "/d", "/c", "/a_unmeasured", "/e_alone"}));
    // lost packets first, then the resent samples
    EXPECT_EQ(names(SortKey::Loss), (Names{"/c", "/d", "/b", "/a_unmeasured", "/e_alone"}));
  }
  EXPECT_DOUBLE_EQ(sort_value(SortKey::Latency, topics[1])->first, 0.004);
  EXPECT_DOUBLE_EQ(sort_value(SortKey::Hz, topics[1])->first, 25.0);
  EXPECT_DOUBLE_EQ(sort_value(SortKey::Bytes, topics[1])->first, 350.0);
  for (const SortKey key : {SortKey::Latency, SortKey::Hz, SortKey::Bytes, SortKey::Loss}) {
    EXPECT_FALSE(sort_value(key, topics[0]).has_value());
    EXPECT_FALSE(sort_value(key, topics[4]).has_value());
  }
}

TEST_F(RowSortTest, NothingMeasuredLeavesTheOrder)
{
  pair(topic("/b"), Transport::UDPv4);
  pair(topic("/a"), Transport::SHM);
  topic("/c");
  for (const SortKey key : {SortKey::Latency, SortKey::Hz, SortKey::Bytes, SortKey::Loss}) {
    EXPECT_EQ(topic_names(key), (Names{"/b", "/a", "/c"})) << to_string(key);
    EXPECT_EQ(row_names(key), (Names{"/a", "/b", "/c"})) << to_string(key);
  }
}

TEST_F(RowSortTest, SeverityPutsErrorsThenWarningsThenTheRest)
{
  pair(topic("/a_ok"), Transport::SHM, {"same-host-guid"});
  pair(topic("/b_warning"), Transport::UDPv4, {}, {"rtps-packets-lost"});
  ASSERT_EQ(severity("rtps-packets-lost"), Severity::Warning);
  pair(topic("/c_error"), Transport::None, {"qos-incompatible-reliability"}, {"qos-incompatible"});
  ASSERT_EQ(severity("qos-incompatible"), Severity::Error);
  topic("/d_alone").unmatched_reasons = {"no-matching-reader"};
  auto & two = topic("/e_two_warnings");
  pair(two, Transport::UDPv4, {}, {"rtps-packets-lost"});
  pair(two, Transport::UDPv4, {}, {"rtps-packets-lost"});
  pair(two, Transport::SHM);
  // an info is no problem, and neither is a verdict that is only likely
  Pair & likely = pair(topic("/f_likely"), Transport::UDPv4, {}, {"stats-not-enabled-on-writer"});
  likely.verdict.confidence = Confidence::Likely;

  const Names expected{
    "/c_error", "/e_two_warnings", "/b_warning", "/a_ok", "/d_alone", "/f_likely"};
  EXPECT_EQ(topic_names(SortKey::Severity), expected);
  EXPECT_EQ(row_names(SortKey::Severity), expected);
  // every row has a verdict
  EXPECT_TRUE(sort_value(SortKey::Severity, topics[3]).has_value());
}

TEST_F(RowSortTest, AServiceRowIsSortedByThePairsOfItsMembers)
{
  // two services of one client and one server: display_rows() makes a row of each
  const auto service = [&](const std::string & name, double latency, uint64_t lost) {
      auto & t = topic(name, TopicKind::Service);
      Pair & p = pair(t, Transport::UDPv4);
      p.measured.latency_available = true;
      p.measured.latency.add(latency);
      p.measured.reliability.available = true;
      p.measured.reliability.lost_available = true;
      p.measured.reliability.lost_packets = lost;
    };
  service("/a_srv", 0.001, 3);
  service("/b_srv", 0.002, 1);
  topic("/c_srv", TopicKind::Service);   // called and never offered

  auto rows = display_rows(topics);
  ASSERT_EQ(rows.size(), 3u);
  ASSERT_EQ(rows[0].topic, nullptr);
  EXPECT_EQ(group_stats(rows[0]).lost_packets, 3u);
  EXPECT_DOUBLE_EQ(sort_value(SortKey::Latency, rows[1])->first, 0.002);
  EXPECT_DOUBLE_EQ(sort_value(SortKey::Loss, rows[0])->first, 3.0);
  EXPECT_FALSE(sort_value(SortKey::Loss, rows[2]).has_value());
  EXPECT_EQ(row_names(SortKey::Latency), (Names{"/b_srv", "/a_srv", "/c_srv"}));
  EXPECT_EQ(row_names(SortKey::Loss), (Names{"/a_srv", "/b_srv", "/c_srv"}));
  EXPECT_EQ(row_names(SortKey::Transport), (Names{"/a_srv", "/b_srv", "/c_srv"}));
}

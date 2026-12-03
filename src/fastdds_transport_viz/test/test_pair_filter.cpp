// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <deque>
#include <string>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/pair_filter.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{

/// Topics built by hand; the endpoints live as long as the fixture.
class PairFilterTest : public ::testing::Test
{
protected:
  const Endpoint * endpoint(const std::string & participant)
  {
    endpoints_.emplace_back();
    endpoints_.back().participant_guid_prefix = participant;
    return &endpoints_.back();
  }

  /// A topic with one writer of participant "w" and no reader yet.
  TopicSummary & topic(const std::string & name)
  {
    topics.emplace_back();
    topics.back().display_topic = name;
    topics.back().writers.push_back(endpoint("w"));
    return topics.back();
  }

  /// One more reader (of `participant`) of the topic's writer.
  Pair & pair(
    TopicSummary & t, Transport transport, const std::vector<std::string> & reasons = {},
    const std::vector<std::string> & warnings = {}, const std::string & participant = "r")
  {
    Pair p;
    p.writer = t.writers.front();
    p.reader = endpoint(participant);
    p.verdict.transport = transport;
    p.verdict.reasons = reasons;
    p.verdict.warnings = warnings;
    t.readers.push_back(p.reader);
    t.pairs.push_back(p);
    return t.pairs.back();
  }

  std::vector<std::string> names() const
  {
    std::vector<std::string> out;
    for (const auto & t : topics) {
      out.push_back(t.display_topic + ":" + std::to_string(t.pairs.size()));
    }
    return out;
  }

  std::deque<Endpoint> endpoints_;
  std::vector<TopicSummary> topics;
};

using Names = std::vector<std::string>;

}  // namespace

TEST_F(PairFilterTest, AnInactiveFilterCountsAndChangesNothing)
{
  pair(topic("/a"), Transport::SHM);
  topic("/alone").unmatched_reasons = {"no-matching-reader"};
  PairFilter filter;
  EXPECT_FALSE(filter.active());
  EXPECT_EQ(filter.text(), "");
  const auto count = filter_pairs(topics, filter);
  EXPECT_EQ(names(), (Names{"/a:1", "/alone:0"}));
  EXPECT_EQ(count.text(), "1 of 1 pair, 1 of 1 topic without pairs");
}

TEST_F(PairFilterTest, TransportKeepsThePairsAndTheirEndpoints)
{
  auto & a = topic("/a");
  pair(a, Transport::SHM);
  pair(a, Transport::UDPv4);
  pair(a, Transport::None, {"qos-incompatible-reliability"}, {"qos-incompatible"});
  pair(topic("/b"), Transport::SHM);
  topic("/alone").unmatched_reasons = {"no-matching-reader"};
  const Endpoint * udp_reader = topics[0].pairs[1].reader;
  const Endpoint * none_reader = topics[0].pairs[2].reader;

  PairFilter filter;
  filter.transports = {Transport::UDPv4, Transport::None};
  EXPECT_TRUE(filter.active());
  EXPECT_EQ(filter.text(), "--transport UDPv4,NONE");
  const auto count = filter_pairs(topics, filter);
  // /b has no such pair, and a topic without pairs has no transport
  EXPECT_EQ(names(), (Names{"/a:2"}));
  EXPECT_EQ(topics[0].writers.size(), 1u);
  EXPECT_EQ(topics[0].readers, (std::vector<const Endpoint *>{udp_reader, none_reader}));
  EXPECT_EQ(count.pairs, 4u);
  EXPECT_EQ(count.pairs_shown, 2u);
  EXPECT_EQ(count.text(), "2 of 4 pairs, 0 of 1 topic without pairs");
}

TEST_F(PairFilterTest, ProblemsAreWhatDoctorCounts)
{
  auto & a = topic("/a");
  pair(a, Transport::SHM, {"same-host-guid"});
  pair(a, Transport::None, {"qos-incompatible-reliability"}, {"qos-incompatible"});
  // a warning of severity info is none
  pair(a, Transport::UDPv4, {}, {"stats-not-enabled-on-writer"});
  ASSERT_EQ(severity("stats-not-enabled-on-writer"), Severity::Info);
  // a warning that is not info, of a pair that is not NONE, is a problem too
  pair(topic("/b"), Transport::UDPv4, {}, {"rtps-packets-lost"});
  ASSERT_NE(severity("rtps-packets-lost"), Severity::Info);
  topic("/alone").unmatched_reasons = {"no-matching-reader"};

  PairFilter filter;
  filter.problems = true;
  EXPECT_EQ(filter.text(), "--problems");
  const auto count = filter_pairs(topics, filter);
  EXPECT_EQ(names(), (Names{"/a:1", "/b:1"}));
  EXPECT_EQ(topics[0].pairs[0].verdict.transport, Transport::None);
  EXPECT_EQ(count.text(), "2 of 4 pairs, 0 of 1 topic without pairs");
}

TEST_F(PairFilterTest, CodeMatchesReasonsWarningsAndTopicsWithoutPairs)
{
  auto & a = topic("/a");
  pair(a, Transport::SHM, {"same-host-guid"});
  pair(a, Transport::UDPv4, {}, {"rtps-packets-lost"});
  topic("/alone").unmatched_reasons = {"no-matching-reader"};
  topic("/silent").unmatched_reasons = {"no-matching-writer"};

  PairFilter filter;
  filter.codes = {"rtps-packets-lost", "no-matching-reader"};
  EXPECT_EQ(filter.text(), "--code rtps-packets-lost,no-matching-reader");
  const auto count = filter_pairs(topics, filter);
  EXPECT_EQ(names(), (Names{"/a:1", "/alone:0"}));
  EXPECT_EQ(count.text(), "1 of 2 pairs, 1 of 2 topics without pairs");
}

TEST_F(PairFilterTest, TheConditionsAreAnded)
{
  auto & a = topic("/a");
  pair(a, Transport::UDPv4, {}, {"rtps-packets-lost"});
  pair(a, Transport::SHM, {}, {"rtps-packets-lost"});
  pair(a, Transport::UDPv4);
  topic("/alone").unmatched_reasons = {"no-matching-reader"};

  PairFilter filter;
  filter.problems = true;
  filter.transports = {Transport::UDPv4};
  filter.codes = {"rtps-packets-lost", "no-matching-reader"};
  EXPECT_EQ(
    filter.text(),
    "--problems --transport UDPv4 --code rtps-packets-lost,no-matching-reader");
  filter_pairs(topics, filter);
  EXPECT_EQ(names(), (Names{"/a:1"}));
  EXPECT_EQ(topics[0].pairs[0].verdict.transport, Transport::UDPv4);

  // no-matching-reader is info: --problems alone hides the topic that --code would keep
  topics.clear();
  topic("/alone").unmatched_reasons = {"no-matching-reader"};
  PairFilter both;
  both.problems = true;
  both.codes = {"no-matching-reader"};
  EXPECT_EQ(filter_pairs(topics, both).text(), "0 of 0 pairs, 0 of 1 topic without pairs");
  EXPECT_TRUE(topics.empty());
}

// #366. RTPS_LOST is counted between two participants, so the pairs of one writer participant
// and one reader participant hold shares of one count that the pairs alone do not tell apart.
// Unfiltered, the topic adds up the entries it was given (here two readers of one participant
// with a locator each: 5 + 7). Filtered, it takes the highest of the two participants: lower,
// and never a packet counted twice. docs/cli.md says so; this pins it.
TEST_F(PairFilterTest, UnequalLossesOfOnePairOfParticipantsCountOnce)
{
  auto & a = topic("/a");
  const auto lossy = [&](Transport tr, const std::string & participant, uint64_t lost) {
      Pair & p = pair(a, tr, {}, {}, participant);
      p.measured.reliability.available = true;
      p.measured.reliability.lost_available = true;
      p.measured.reliability.lost_packets = lost;
    };
  lossy(Transport::UDPv4, "one", 5);
  lossy(Transport::UDPv4, "one", 7);
  lossy(Transport::UDPv4, "other", 3);
  lossy(Transport::SHM, "one", 100);
  a.reliability_available = a.lost_available = true;
  a.lost_packets = 115;   // as decide() adds the entries up

  PairFilter filter;
  filter.transports = {Transport::UDPv4};
  filter_pairs(topics, filter);
  ASSERT_EQ(names(), (Names{"/a:3"}));
  EXPECT_TRUE(topics[0].lost_available);
  EXPECT_EQ(topics[0].lost_packets, 10u);   // max(5, 7) + 3, not 5 + 7 + 3
}

TEST_F(PairFilterTest, ATopicSumsUpThePairsThatRemain)
{
  auto & a = topic("/a");
  const auto measured = [&](Transport tr, double latency, uint64_t resent, uint64_t lost) {
      Pair & p = pair(a, tr, {}, {}, "r" + std::to_string(lost));
      p.measured.latency_available = true;
      p.measured.latency.add(latency);
      p.measured.reliability.available = true;
      p.measured.reliability.lost_available = true;
      p.measured.reliability.resent = resent;
      p.measured.reliability.lost_packets = lost;
    };
  measured(Transport::UDPv4, 0.001, 1, 5);
  measured(Transport::UDPv4, 0.002, 2, 5);   // the same RTPS_LOST entry as the first
  measured(Transport::UDPv4, 0.003, 4, 7);
  measured(Transport::SHM, 0.5, 100, 1000);
  pair(a, Transport::UDPv4);                       // not measured
  a.latency_available = a.reliability_available = a.lost_available = true;
  a.latency = 0.5;
  a.resent = 107;
  a.lost_packets = 1012;

  PairFilter all;
  all.transports = {Transport::UDPv4, Transport::SHM};
  filter_pairs(topics, all);
  // nothing hidden: the topic keeps the numbers it came with
  EXPECT_EQ(topics[0].lost_packets, 1012u);

  PairFilter filter;
  filter.transports = {Transport::UDPv4};
  filter_pairs(topics, filter);
  ASSERT_EQ(names(), (Names{"/a:4"}));
  EXPECT_TRUE(topics[0].latency_available);
  EXPECT_DOUBLE_EQ(topics[0].latency, 0.003);
  EXPECT_EQ(topics[0].resent, 7u);
  EXPECT_TRUE(topics[0].lost_available);
  EXPECT_EQ(topics[0].lost_packets, 12u);

  PairFilter none;
  none.transports = {Transport::UDPv4};
  none.problems = false;
  topics[0].pairs.erase(topics[0].pairs.begin(), topics[0].pairs.begin() + 3);
  topics[0].pairs.back().verdict.transport = Transport::TCPv4;
  pair(topics[0], Transport::UDPv4);
  filter_pairs(topics, none);
  // only an unmeasured pair is left
  EXPECT_FALSE(topics[0].latency_available);
  EXPECT_FALSE(topics[0].reliability_available);
  EXPECT_FALSE(topics[0].lost_available);
  EXPECT_EQ(topics[0].resent, 0u);
  EXPECT_EQ(topics[0].lost_packets, 0u);
}

TEST(PairFilterParse, TransportNamesInAnyCase)
{
  EXPECT_EQ(
    parse_transport_list("udpv4,NONE,data_sharing,Shm,UDPv4"),
    (std::vector<Transport>{Transport::UDPv4, Transport::None, Transport::DataSharing,
      Transport::SHM}));
  for (const char * bad : {"", ",", "UDPv4,", ",SHM", "UDP", "UDPv4 ,SHM"}) {
    EXPECT_THROW(parse_transport_list(bad), PairFilterError) << bad;
  }
  try {
    parse_transport_list("UDP");
    FAIL();
  } catch (const PairFilterError & e) {
    EXPECT_STREQ(
      e.what(), "--transport: unknown transport 'UDP' (one of UDPv4, UDPv6, TCPv4, TCPv6, "
      "SHM, DATA_SHARING, NONE)");
  }
}

TEST(PairFilterParse, CodesAreKnownAndOfAPairOrATopic)
{
  EXPECT_EQ(
    parse_code_list("same-host-guid,no-matching-reader"),
    (std::vector<std::string>{"same-host-guid", "no-matching-reader"}));
  for (const auto & code : known_codes()) {
    if (is_snapshot_code(code)) {
      EXPECT_THROW(parse_code_list(code), PairFilterError) << code;
    } else {
      EXPECT_EQ(parse_code_list(code), std::vector<std::string>{code});
    }
  }
  for (const char * bad : {"", "same-host-guid,", "no-such-code", "Same-Host-Guid"}) {
    EXPECT_THROW(parse_code_list(bad), PairFilterError) << bad;
  }
  try {
    parse_code_list("shm-stale-files");
    FAIL();
  } catch (const PairFilterError & e) {
    EXPECT_STREQ(
      e.what(), "--code: shm-stale-files is about the whole observation, no pair or topic "
      "carries it");
  }
}

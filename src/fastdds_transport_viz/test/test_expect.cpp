// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "fastdds_transport_viz/expect.hpp"
#include "fastdds_transport_viz/model.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{
Endpoint ep(bool writer, const std::string & guid, const std::string & node)
{
  Endpoint e;
  e.is_writer = writer;
  e.guid = guid;
  e.node_name = node;
  return e;
}

TopicSummary topic(const std::string & name)
{
  TopicSummary t;
  t.dds_topic = "rt" + name;
  t.display_topic = name;
  t.is_ros_topic = true;
  return t;
}

Pair pair(const Endpoint * w, const Endpoint * r, Transport transport)
{
  Pair p;
  p.writer = w;
  p.reader = r;
  p.verdict.transport = transport;
  p.verdict.reasons = {"same-host-guid"};
  return p;
}

/// /camera/image: /cam -> /viewer over UDPv4 (measured: 1500 us, 2 lost)
/// /cmd_vel: /teleop -> /base over SHM (measured: 200 us, nothing lost), /teleop -> /logger
///           over SHM without measurement
/// /rosout: a writer of /teleop and no reader
Snapshot snapshot()
{
  Snapshot s;
  s.domain = 7;
  s.endpoints.reserve(8);
  s.endpoints.push_back(ep(true, "W_CAM", "/cam"));
  s.endpoints.push_back(ep(false, "R_VIEWER", "/viewer"));
  s.endpoints.push_back(ep(true, "W_TELEOP", "/teleop"));
  s.endpoints.push_back(ep(false, "R_BASE", "/base"));
  s.endpoints.push_back(ep(false, "R_LOGGER", "/logger"));
  s.endpoints.push_back(ep(true, "W_ROSOUT", "/teleop"));
  const auto * e = s.endpoints.data();

  auto camera = topic("/camera/image");
  camera.writers = {&e[0]};
  camera.readers = {&e[1]};
  Pair p = pair(&e[0], &e[1], Transport::UDPv4);
  p.verdict.warnings = {"reader-no-shm-locator"};
  p.measured.available = true;
  p.measured.latency_available = true;
  p.measured.latency.add(1000e-6);
  p.measured.latency.add(2000e-6);
  p.measured.reliability.available = true;
  p.measured.reliability.lost_available = true;
  p.measured.reliability.lost_packets = 2;
  camera.pairs.push_back(p);
  s.topics.push_back(camera);

  auto cmd_vel = topic("/cmd_vel");
  cmd_vel.writers = {&e[2]};
  cmd_vel.readers = {&e[3], &e[4]};
  p = pair(&e[2], &e[3], Transport::SHM);
  p.measured.available = true;
  p.measured.latency_available = true;
  p.measured.latency.add(200e-6);
  p.measured.reliability.available = true;
  p.measured.reliability.lost_available = true;
  cmd_vel.pairs.push_back(p);
  cmd_vel.pairs.push_back(pair(&e[2], &e[4], Transport::SHM));
  s.topics.push_back(cmd_vel);

  auto rosout = topic("/rosout");
  rosout.writers = {&e[5]};
  rosout.unmatched_reasons = {"no-matching-reader"};
  s.topics.push_back(rosout);
  return s;
}

CheckReport check(const std::string & rules)
{
  return check_expect(parse_expect(R"({"expect_version": 1, "rules": )" + rules + "}"), snapshot());
}
}  // namespace

TEST(Expect, EveryRuleHolds)
{
  const auto r = check(
    R"([{"topic": "^/cmd_vel$", "transport": ["SHM", "DATA_SHARING"], "min_pairs": 2},
        {"node": "^/base$", "max_latency_us": 500, "max_loss": 0},
        {"topic": ".*", "forbid_codes": ["qos-incompatible"]}])");
  EXPECT_TRUE(r.ok());
  EXPECT_EQ(r.exit_code(), 0);
  EXPECT_EQ(r.domain, 7);
  EXPECT_EQ(r.rules, 3u);
  EXPECT_EQ(r.pairs, 3u);
}

TEST(Expect, TransportOutsideTheAllowedList)
{
  const auto r = check(R"([{"topic": "^/camera/", "transport": ["SHM", "DATA_SHARING"]}])");
  ASSERT_EQ(r.violations.size(), 1u);
  const auto & v = r.violations[0];
  EXPECT_EQ(v.rule, 1u);
  EXPECT_EQ(v.selector, "topic ^/camera/");
  EXPECT_EQ(v.kind, "transport");
  EXPECT_EQ(v.topic, "/camera/image");
  EXPECT_TRUE(v.has_pair);
  EXPECT_EQ(v.writer_node, "/cam");
  EXPECT_EQ(v.reader_node, "/viewer");
  EXPECT_EQ(v.writer_guid, "W_CAM");
  EXPECT_EQ(v.reader_guid, "R_VIEWER");
  EXPECT_EQ(v.expected, "one of SHM, DATA_SHARING");
  EXPECT_EQ(v.actual, "UDPv4");
  EXPECT_EQ(r.exit_code(), 1);
}

TEST(Expect, ForbiddenCodesOfPairsAndOfTopicsWithoutPairs)
{
  const auto r = check(
    R"([{"topic": ".*", "forbid_codes": ["reader-no-shm-locator", "no-matching-reader"]}])");
  ASSERT_EQ(r.violations.size(), 2u);
  EXPECT_EQ(r.violations[0].kind, "forbidden-code");
  EXPECT_EQ(r.violations[0].topic, "/camera/image");
  EXPECT_EQ(r.violations[0].expected, "not reader-no-shm-locator");
  EXPECT_EQ(r.violations[0].actual, "reader-no-shm-locator");
  EXPECT_TRUE(r.violations[0].has_pair);
  EXPECT_EQ(r.violations[1].topic, "/rosout");
  EXPECT_EQ(r.violations[1].actual, "no-matching-reader");
  EXPECT_FALSE(r.violations[1].has_pair);
}

TEST(Expect, LatencyAndLossAboveTheLimit)
{
  const auto r = check(R"([{"topic": "^/camera/image$", "max_latency_us": 1000, "max_loss": 1}])");
  ASSERT_EQ(r.violations.size(), 2u);
  EXPECT_EQ(r.violations[0].kind, "max-latency");
  EXPECT_EQ(r.violations[0].expected, "<= 1000 us");
  EXPECT_EQ(r.violations[0].actual, "1500 us");
  EXPECT_EQ(r.violations[1].kind, "max-loss");
  EXPECT_EQ(r.violations[1].expected, "<= 1 lost packets");
  EXPECT_EQ(r.violations[1].actual, "2 lost packets");
  // the mean is what is compared: 1500 us passes a 1500 us limit
  EXPECT_TRUE(check(R"([{"topic": "^/camera/image$", "max_latency_us": 1500.0}])").ok());
}

TEST(Expect, LatencyOrLossWithoutAMeasurementIsNotMeasured)
{
  const auto r = check(R"([{"node": "^/logger$", "max_latency_us": 1000, "max_loss": 0}])");
  ASSERT_EQ(r.violations.size(), 2u);
  EXPECT_EQ(r.violations[0].kind, "not-measured");
  EXPECT_EQ(r.violations[0].expected, "<= 1000 us");
  EXPECT_EQ(r.violations[0].reader_node, "/logger");
  EXPECT_EQ(r.violations[1].kind, "not-measured");
  EXPECT_EQ(r.violations[1].expected, "<= 0 lost packets");
}

TEST(Expect, MinPairsCountsTheSelectedPairs)
{
  const auto r = check(R"([{"node": "^/teleop$", "min_pairs": 3}])");
  ASSERT_EQ(r.violations.size(), 1u);
  EXPECT_EQ(r.violations[0].kind, "min-pairs");
  EXPECT_EQ(r.violations[0].expected, ">= 3 pairs");
  EXPECT_EQ(r.violations[0].actual, "2 pairs");
  EXPECT_TRUE(r.violations[0].topic.empty());
  EXPECT_FALSE(r.violations[0].has_pair);
}

TEST(Expect, SelectorsAreAndedAndNoPairIsNoMatch)
{
  // /teleop's pairs are on /cmd_vel only; /rosout has no pair
  auto r = check(R"([{"topic": "^/camera/", "node": "^/teleop$", "min_pairs": 1}])");
  ASSERT_EQ(r.violations.size(), 1u);
  EXPECT_EQ(r.violations[0].kind, "no-match");
  EXPECT_EQ(r.violations[0].selector, "topic ^/camera/, node ^/teleop$");
  EXPECT_EQ(r.violations[0].expected, "at least one pair");
  EXPECT_EQ(r.violations[0].actual, "no pair");
  r = check(R"([{"topic": "^/rosout$", "transport": ["SHM"]}])");
  ASSERT_EQ(r.violations.size(), 1u);
  EXPECT_EQ(r.violations[0].kind, "no-match");
  // the node selector takes the writer or the reader
  EXPECT_TRUE(check(R"([{"node": "^/viewer$", "transport": ["UDPv4"], "min_pairs": 1}])").ok());
  // violations come in rule order
  r = check(R"([{"node": "^/nobody$", "min_pairs": 1}, {"topic": "^/camera/", "max_loss": 0}])");
  ASSERT_EQ(r.violations.size(), 2u);
  EXPECT_EQ(r.violations[0].rule, 1u);
  EXPECT_EQ(r.violations[1].rule, 2u);
}

TEST(Expect, InvalidPoliciesThrow)
{
  const auto fails = [](const std::string & text, const std::string & message) {
      try {
        parse_expect(text);
        ADD_FAILURE() << "accepted: " << text;
      } catch (const ExpectError & e) {
        EXPECT_NE(std::string(e.what()).find(message), std::string::npos) << e.what();
      }
    };
  const auto rule = [](const std::string & r) {
      return R"({"expect_version": 1, "rules": [)" + r + "]}";
    };
  fails("{", "not a JSON document");
  fails("[]", "must be a JSON object");
  fails(R"({"rules": [{"topic": ".*", "min_pairs": 1}]})", "expect_version must be 1");
  fails(R"({"expect_version": 2, "rules": [{"topic": ".*", "min_pairs": 1}]})", "must be 1");
  fails(R"({"expect_version": 1})", "rules must be a non-empty array");
  fails(R"({"expect_version": 1, "rules": []})", "rules must be a non-empty array");
  fails(R"({"expect_version": 1, "rules": [], "extra": 1})", "unknown key 'extra'");
  fails(rule("1"), "rules[0]: must be an object");
  fails(rule(R"({"topic": ".*", "min_pairs": 1, "qos": {}})"), "rules[0].qos: unknown key");
  fails(rule(R"({"min_pairs": 1})"), "rules[0]: needs a selector");
  fails(rule(R"({"topic": ".*"})"), "rules[0]: needs an assertion");
  fails(rule(R"({"topic": "(", "min_pairs": 1})"), "rules[0].topic: invalid regex");
  fails(rule(R"({"node": "", "min_pairs": 1})"), "rules[0].node: must not be empty");
  fails(rule(R"({"topic": 3, "min_pairs": 1})"), "rules[0].topic: must be a string");
  fails(rule(R"({"topic": ".*", "transport": ["shm"]})"), "unknown transport \"shm\"");
  fails(rule(R"({"topic": ".*", "transport": []})"), "must be a non-empty array");
  fails(rule(R"({"topic": ".*", "forbid_codes": ["no-such-code"]})"), "unknown code");
  fails(rule(R"({"topic": ".*", "max_latency_us": -1})"), "must be a number >= 0");
  fails(rule(R"({"topic": ".*", "max_latency_us": "1"})"), "must be a number >= 0");
  fails(rule(R"({"topic": ".*", "max_loss": -1})"), "must be an integer >= 0");
  fails(rule(R"({"topic": ".*", "max_loss": 0.5})"), "must be an integer >= 0");
  fails(rule(R"({"topic": ".*", "min_pairs": 0})"), "must be an integer >= 1");
  fails(
    rule(R"({"topic": ".*", "min_pairs": 1}, {"topic": ".*", "max_loss": true})"),
    "rules[1].max_loss");
  // a $schema key is allowed, for editors
  const char * with_schema =
    R"({"$schema": "x", "expect_version": 1, "rules": [{"node": "n", "max_loss": 0}]})";
  EXPECT_EQ(parse_expect(with_schema).rules.size(), 1u);
}

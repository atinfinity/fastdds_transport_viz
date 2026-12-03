// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <set>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/verdict.hpp"

using namespace fastdds_transport_viz;  // NOLINT
using json = nlohmann::json;

namespace
{
json fixture(const std::string & name)
{
  std::ifstream in(std::string(FTV_SOURCE_DIR) + "/../../web/test/fixtures/verdict/" + name);
  EXPECT_TRUE(in) << name;
  return json::parse(in);
}

Transport transport_of(const std::string & name)
{
  for (const auto t : {Transport::UDPv4, Transport::UDPv6, Transport::TCPv4, Transport::TCPv6,
      Transport::SHM, Transport::DataSharing})
  {
    if (to_string(t) == name) {return t;}
  }
  EXPECT_EQ(name, to_string(Transport::None));
  return Transport::None;
}

/// The info codes that Verdict::warnings or a document-level list can hold: '!' in the
/// detailed view.
const std::set<std::string> kMarkedInfo = {
  "datasharing-not-used", "delivered-without-measured-traffic",
  "discovery-multicast-over-wifi", "discovery-traffic-dominant",
  "host-counters-unreadable",
  "ip-reassembly-failed", "latency-clock-skew-suspected", "multicast-unavailable",
  "no-traffic-observed",
  "rtps-sent-absent", "shm-not-visible", "stats-not-enabled-on-writer", "stats-samples-lost",
  "stats-writer-instance-limit-suspected", "udp-fragmentation-heavy"};
}  // namespace

TEST(Verdict, EveryCodeThatNeedsOneHasAShortSentence)
{
  const auto known = known_codes();
  std::set<std::string> expected = {"no-matching-reader", "no-matching-writer"};
  for (const auto & code : known) {
    if (severity(code) != Severity::Info) {expected.insert(code);}
  }
  expected.insert(kMarkedInfo.begin(), kMarkedInfo.end());
  const auto codes = sentence_codes();
  EXPECT_EQ(std::set<std::string>(codes.begin(), codes.end()), expected);
  EXPECT_TRUE(std::is_sorted(codes.begin(), codes.end()));
  for (const auto & code : codes) {
    EXPECT_TRUE(std::count(known.begin(), known.end(), code)) << code;
    EXPECT_FALSE(code_sentence(code).empty()) << code;
    EXPECT_LE(code_sentence(code).size(), 60u) << code;
  }
  EXPECT_EQ(code_sentence("no-such-code"), "");
  EXPECT_EQ(code_sentence("same-host-guid"), "");
}

// the viewer reads the same file in web/test/
TEST(Verdict, SentencesMatchTheSharedFixture)
{
  json codes = json::object();
  for (const auto & code : sentence_codes()) {
    codes[code] = code_sentence(code);
  }
  EXPECT_EQ(fixture("sentences.json"), codes) << codes.dump(1);
}

TEST(Verdict, CasesMatchTheSharedFixture)
{
  const auto cases = fixture("cases.json");
  ASSERT_FALSE(cases.empty());
  std::set<std::string> levels;
  for (const auto & c : cases) {
    SCOPED_TRACE(c["name"].get<std::string>());
    Verdict v;
    v.transport = transport_of(c["transport"]);
    v.confidence = c["confidence"] == "likely" ? Confidence::Likely : Confidence::Certain;
    v.reasons = c["reasons"].get<std::vector<std::string>>();
    v.warnings = c["warnings"].get<std::vector<std::string>>();
    // what the document gives the viewer instead of the rule
    const auto problem_codes = doctor_codes(v);
    EXPECT_EQ(c["problem_codes"].get<std::set<std::string>>(), problem_codes)
      << json(problem_codes).dump();
    for (const auto & s : c["severities"].items()) {
      EXPECT_EQ(to_string(severity(s.key())), s.value()) << s.key();
    }
    const auto got = pair_verdict(v);
    EXPECT_EQ(to_string(got.level), c["level"]);
    EXPECT_EQ(got.phrase, c["phrase"]);
    std::vector<std::string> findings;
    for (const auto & f : got.findings) {
      findings.push_back(f.code);
      EXPECT_EQ(f.sentence, code_sentence(f.code));
      EXPECT_EQ(f.severity, severity(f.code));
    }
    EXPECT_EQ(findings, c["findings"].get<std::vector<std::string>>());
    EXPECT_EQ(got.notes, c["notes"].get<std::vector<std::string>>());
    levels.insert(to_string(got.level));
  }
  EXPECT_EQ(levels, (std::set<std::string>{"ok", "likely", "warning", "error"}));
}

// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// `transport_viz check --expect FILE` (#249): a policy of rules about transports, reason
// codes, latency and loss, checked against a Snapshot (observed or read back from --json).

#ifndef FASTDDS_TRANSPORT_VIZ__EXPECT_HPP_
#define FASTDDS_TRANSPORT_VIZ__EXPECT_HPP_

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "fastdds_transport_viz/model.hpp"

namespace fastdds_transport_viz
{

/// A policy file that cannot be used: bad JSON, a duplicate or unknown key, another
/// expect_version, a bad regex, an unknown transport or code, a code no pair or topic can
/// carry, a rule without a selector or an assertion.
class ExpectError : public std::runtime_error
{
public:
  using std::runtime_error::runtime_error;
};

/// One rule. The selectors are ANDed and pick pairs as --topic / --node do (regex search
/// on the display topic; on the node of the writer or the reader); every selected pair
/// must satisfy every assertion given.
struct ExpectRule
{
  std::string topic;                     // "" = any topic
  std::string node;                      // "" = any node
  std::vector<Transport> transport;      // allowed verdict transports; empty = not checked
  std::vector<std::string> forbid_codes;   // reason / warning / unmatched codes
  std::optional<double> max_latency_us;  // mean HISTORY_LATENCY of the pair
  std::optional<uint64_t> max_loss;      // RTPS_LOST packets of the pair
  std::optional<uint64_t> min_pairs;     // how many selected pairs must communicate (not NONE)
  /// "topic <regex>", "node <regex>" or both, comma separated.
  std::string selector() const;
};

/// A policy document: {"expect_version": 1, "rules": [...]}.
struct ExpectPolicy
{
  std::vector<ExpectRule> rules;
};

/// Parse and validate a policy document. Throws ExpectError.
ExpectPolicy parse_expect(const std::string & text);

/// One failed assertion. `kind` is transport, forbidden-code, max-latency, max-loss,
/// min-pairs, no-match (the selectors found no pair) or not-measured (a latency or loss
/// assertion on a pair without that measurement, e.g. a run without --stats, or with a
/// latency that the clocks of two hosts make meaningless: latency-clock-skew-suspected).
struct ExpectViolation
{
  size_t rule{0};            // 1-based position in `rules`
  std::string selector;      // ExpectRule::selector() of that rule
  std::string kind;
  std::string topic;         // display topic; "" for no-match and min-pairs
  bool has_pair{false};      // false: a rule-level or topic-level violation
  std::string writer_node, reader_node, writer_guid, reader_guid;
  std::string expected;
  std::string actual;
};

struct CheckReport
{
  int domain{0};
  size_t rules{0};           // rules in the policy
  size_t pairs{0};           // pairs in the view
  std::optional<bool> discovery_complete;    // of the snapshot (DiscoveryStatus::complete)
  std::vector<ExpectViolation> violations;   // by rule, then topic and pair order
  bool ok() const {return violations.empty();}
  /// 0 every rule holds, 1 a violation.
  int exit_code() const {return ok() ? 0 : 1;}
};

/// Check every rule of `policy` against the topics of `snap` (already filtered to the view).
/// Pure function.
CheckReport check_expect(const ExpectPolicy & policy, const Snapshot & snap);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__EXPECT_HPP_

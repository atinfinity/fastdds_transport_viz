// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/expect.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <regex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "fastdds_transport_viz/decision.hpp"

namespace fastdds_transport_viz
{

namespace
{

using json = nlohmann::json;

const Transport kTransports[] = {
  Transport::UDPv4, Transport::UDPv6, Transport::TCPv4, Transport::TCPv6, Transport::SHM,
  Transport::DataSharing, Transport::None};

std::string transport_list()
{
  std::string out;
  for (auto t : kTransports) {
    out += (out.empty() ? "" : ", ") + to_string(t);
  }
  return out;
}

[[noreturn]] void fail(const std::string & where, const std::string & what)
{
  throw ExpectError(where + ": " + what);
}

std::string regex_of(const json & value, const std::string & where)
{
  if (!value.is_string()) {fail(where, "must be a string (a regex)");}
  const std::string s = value.get<std::string>();
  if (s.empty()) {fail(where, "must not be empty");}
  try {
    std::regex{s};
  } catch (const std::regex_error & e) {
    fail(where, "invalid regex '" + s + "': " + e.what());
  }
  return s;
}

const json & non_empty_array(const json & value, const std::string & where)
{
  if (!value.is_array() || value.empty()) {fail(where, "must be a non-empty array");}
  return value;
}

uint64_t integer_of(const json & value, const std::string & where, uint64_t minimum)
{
  // nlohmann_json reads a non-negative integer as unsigned, a negative one as signed
  if (!value.is_number_unsigned() || value.get<uint64_t>() < minimum) {
    fail(where, "must be an integer >= " + std::to_string(minimum));
  }
  return value.get<uint64_t>();
}

ExpectRule rule_of(const json & r, const std::string & where)
{
  if (!r.is_object()) {fail(where, "must be an object");}
  ExpectRule rule;
  bool asserts = false;
  for (auto it = r.begin(); it != r.end(); ++it) {
    const std::string & key = it.key();
    const json & v = it.value();
    const std::string at = where + "." + key;
    if (key == "topic") {
      rule.topic = regex_of(v, at);
    } else if (key == "node") {
      rule.node = regex_of(v, at);
    } else if (key == "transport") {
      for (const auto & t : non_empty_array(v, at)) {
        const auto * found = t.is_string() ?
          std::find_if(
          std::begin(kTransports), std::end(kTransports),
          [&t](Transport k) {return to_string(k) == t.get<std::string>();}) :
          std::end(kTransports);
        if (found == std::end(kTransports)) {
          fail(at, "unknown transport " + t.dump() + " (one of " + transport_list() + ")");
        }
        rule.transport.push_back(*found);
      }
      asserts = true;
    } else if (key == "forbid_codes") {
      const auto known = known_codes();
      for (const auto & c : non_empty_array(v, at)) {
        if (!c.is_string() ||
          std::find(known.begin(), known.end(), c.get<std::string>()) == known.end())
        {
          fail(at, "unknown code " + c.dump() + " (see transport_viz --list-codes)");
        }
        rule.forbid_codes.push_back(c.get<std::string>());
      }
      asserts = true;
    } else if (key == "max_latency_us") {
      if (!v.is_number() || !std::isfinite(v.get<double>()) || v.get<double>() < 0.0) {
        fail(at, "must be a number >= 0");
      }
      rule.max_latency_us = v.get<double>();
      asserts = true;
    } else if (key == "max_loss") {
      rule.max_loss = integer_of(v, at, 0);
      asserts = true;
    } else if (key == "min_pairs") {
      rule.min_pairs = integer_of(v, at, 1);
      asserts = true;
    } else {
      fail(
        at, "unknown key (a rule takes topic, node, transport, forbid_codes, max_latency_us, "
        "max_loss, min_pairs)");
    }
  }
  if (rule.topic.empty() && rule.node.empty()) {
    fail(where, "needs a selector: topic or node (\".*\" selects every pair)");
  }
  if (!asserts) {
    fail(
      where, "needs an assertion: transport, forbid_codes, max_latency_us, max_loss or "
      "min_pairs");
  }
  return rule;
}

std::string number(double v)
{
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%.1f", v);
  std::string s = buf;
  if (s.size() > 2 && s.compare(s.size() - 2, 2, ".0") == 0) {s.resize(s.size() - 2);}
  return s;
}

std::string transports_expected(const std::vector<Transport> & ts)
{
  std::string out = ts.size() > 1 ? "one of " : "";
  for (size_t i = 0; i < ts.size(); ++i) {
    out += (i ? ", " : "") + to_string(ts[i]);
  }
  return out;
}

}  // namespace

std::string ExpectRule::selector() const
{
  std::string out;
  if (!topic.empty()) {out = "topic " + topic;}
  if (!node.empty()) {out += (out.empty() ? "" : ", ") + std::string("node ") + node;}
  return out;
}

ExpectPolicy parse_expect(const std::string & text)
{
  json doc;
  try {
    doc = json::parse(text);
  } catch (const json::parse_error & e) {
    throw ExpectError(std::string("not a JSON document: ") + e.what());
  }
  if (!doc.is_object()) {throw ExpectError("the policy must be a JSON object");}
  for (auto it = doc.begin(); it != doc.end(); ++it) {
    if (it.key() != "expect_version" && it.key() != "rules" && it.key() != "$schema") {
      throw ExpectError(
              "unknown key '" + it.key() + "' (a policy takes expect_version and rules)");
    }
  }
  if (!doc.contains("expect_version") || !doc["expect_version"].is_number_integer() ||
    doc["expect_version"].get<int64_t>() != 1)
  {
    throw ExpectError("expect_version must be 1");
  }
  if (!doc.contains("rules") || !doc["rules"].is_array() || doc["rules"].empty()) {
    throw ExpectError("rules must be a non-empty array");
  }
  ExpectPolicy policy;
  for (size_t i = 0; i < doc["rules"].size(); ++i) {
    policy.rules.push_back(rule_of(doc["rules"][i], "rules[" + std::to_string(i) + "]"));
  }
  return policy;
}

CheckReport check_expect(const ExpectPolicy & policy, const Snapshot & snap)
{
  CheckReport report;
  report.domain = snap.domain;
  report.rules = policy.rules.size();
  for (const auto & t : snap.topics) {
    report.pairs += t.pairs.size();
  }
  for (size_t i = 0; i < policy.rules.size(); ++i) {
    const ExpectRule & rule = policy.rules[i];
    // the same selection as --topic and --node on the view
    std::vector<TopicSummary> topics;
    const std::regex topic_re(rule.topic.empty() ? std::string(".*") : rule.topic);
    for (const auto & t : snap.topics) {
      if (rule.topic.empty() || std::regex_search(t.display_topic, topic_re)) {
        topics.push_back(t);
      }
    }
    if (!rule.node.empty()) {
      const std::regex node_re(rule.node);
      filter_by_node(
        topics, [&node_re](const Endpoint & e) {
          return !e.node_name.empty() && std::regex_search(e.node_name, node_re);
        });
    }

    auto violation = [&](const std::string & kind, std::string expected, std::string actual) {
        ExpectViolation v;
        v.rule = i + 1;
        v.selector = rule.selector();
        v.kind = kind;
        v.expected = std::move(expected);
        v.actual = std::move(actual);
        return v;
      };
    auto on_pair = [&](
      const TopicSummary & t, const Pair & p, const std::string & kind, std::string expected,
      std::string actual) {
        ExpectViolation v = violation(kind, std::move(expected), std::move(actual));
        v.topic = t.display_topic;
        v.has_pair = true;
        v.writer_node = p.writer->node_name;
        v.reader_node = p.reader->node_name;
        v.writer_guid = p.writer->guid;
        v.reader_guid = p.reader->guid;
        report.violations.push_back(std::move(v));
      };
    auto forbidden = [&rule](const std::string & code) {
        return std::find(rule.forbid_codes.begin(), rule.forbid_codes.end(), code) !=
               rule.forbid_codes.end();
      };

    size_t selected = 0;
    for (const auto & t : topics) {
      selected += t.pairs.size();
    }
    if (selected == 0) {
      report.violations.push_back(violation("no-match", "at least one pair", "no pair"));
    }
    for (const auto & t : topics) {
      for (const auto & code : t.unmatched_reasons) {
        if (forbidden(code)) {
          ExpectViolation v = violation("forbidden-code", "not " + code, code);
          v.topic = t.display_topic;
          report.violations.push_back(std::move(v));
        }
      }
      for (const auto & p : t.pairs) {
        if (!rule.transport.empty() &&
          std::find(rule.transport.begin(), rule.transport.end(), p.verdict.transport) ==
          rule.transport.end())
        {
          on_pair(
            t, p, "transport", transports_expected(rule.transport),
            to_string(p.verdict.transport));
        }
        std::set<std::string> seen;
        for (const auto * codes : {&p.verdict.reasons, &p.verdict.warnings}) {
          for (const auto & code : *codes) {
            if (forbidden(code) && seen.insert(code).second) {
              on_pair(t, p, "forbidden-code", "not " + code, code);
            }
          }
        }
        if (rule.max_latency_us) {
          const std::string expected = "<= " + number(*rule.max_latency_us) + " us";
          if (!p.measured.latency_available) {
            on_pair(t, p, "not-measured", expected, "no latency measured (--stats)");
          } else if (p.measured.latency.mean() * 1e6 > *rule.max_latency_us) {
            on_pair(
              t, p, "max-latency", expected, number(p.measured.latency.mean() * 1e6) + " us");
          }
        }
        if (rule.max_loss) {
          const std::string expected = "<= " + std::to_string(*rule.max_loss) + " lost packets";
          const auto & rel = p.measured.reliability;
          if (!rel.available || !rel.lost_available) {
            on_pair(t, p, "not-measured", expected, "no loss measured (--stats)");
          } else if (rel.lost_packets > *rule.max_loss) {
            on_pair(
              t, p, "max-loss", expected, std::to_string(rel.lost_packets) + " lost packets");
          }
        }
      }
    }
    if (rule.min_pairs && selected > 0 && selected < *rule.min_pairs) {
      report.violations.push_back(
        violation(
          "min-pairs", ">= " + std::to_string(*rule.min_pairs) + " pairs",
          std::to_string(selected) + (selected == 1 ? " pair" : " pairs")));
    }
  }
  return report;
}

}  // namespace fastdds_transport_viz

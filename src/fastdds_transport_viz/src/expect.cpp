// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/expect.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

const double kMaxInteger = 9007199254740991.0;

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
  // 1.0 is an integer, as in JSON Schema; above 2^53 - 1 a JSON number is not exact
  const double d = value.is_number() ? value.get<double>() : -1.0;
  if (d != std::floor(d) || d < static_cast<double>(minimum) || d > kMaxInteger) {
    fail(
      where, "must be an integer >= " + std::to_string(minimum) + " (and at most 2^53 - 1)");
  }
  return static_cast<uint64_t>(d);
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
        if (is_snapshot_code(c.get<std::string>())) {
          fail(
            at, "code " + c.dump() + " is snapshot-level (about the host or the run), no pair "
            "or topic carries it: a rule cannot forbid it");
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

std::string trim_zeros(std::string s)
{
  if (s.find('.') == std::string::npos || s.find('e') != std::string::npos) {return s;}
  s.erase(s.find_last_not_of('0') + 1);
  if (s.back() == '.') {s.pop_back();}
  return s;
}

/// A limit as the policy gives it.
std::string number(double v)
{
  return trim_zeros(json(v).dump());
}

/// A value above `limit`: one decimal, more when that would read as the limit or below it.
std::string number_above(double v, double limit)
{
  for (int digits = 1; v < 1e15 && digits <= 17; ++digits) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", digits, v);
    if (std::strtod(buf, nullptr) > limit) {return trim_zeros(buf);}
  }
  return number(v);
}

/// Parse without letting a duplicate key hide the one before it.
json parse_unique(const std::string & text)
{
  std::vector<std::set<std::string>> keys;
  return json::parse(
    text, [&keys](int, json::parse_event_t event, json & parsed) {
      if (event == json::parse_event_t::object_start) {
        keys.emplace_back();
      } else if (event == json::parse_event_t::object_end) {
        keys.pop_back();
      } else if (event == json::parse_event_t::key) {
        if (!keys.back().insert(parsed.get<std::string>()).second) {
          throw ExpectError("duplicate key " + parsed.dump());
        }
      }
      return true;
    });
}

/// Whether the clocks of two hosts make the measured latency of a pair meaningless.
bool clock_skew(const Pair & p)
{
  const auto & w = p.verdict.warnings;
  return p.measured.latency.mean() < 0.0 ||
         std::find(w.begin(), w.end(), "latency-clock-skew-suspected") != w.end();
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
    doc = parse_unique(text);
  } catch (const json::exception & e) {   // a syntax error, or a number out of range
    throw ExpectError(std::string("not a JSON document: ") + e.what());
  }
  if (!doc.is_object()) {throw ExpectError("the policy must be a JSON object");}
  for (auto it = doc.begin(); it != doc.end(); ++it) {
    if (it.key() != "expect_version" && it.key() != "rules" && it.key() != "$schema") {
      throw ExpectError(
              "unknown key '" + it.key() + "' (a policy takes expect_version and rules)");
    }
  }
  if (doc.contains("$schema") && !doc["$schema"].is_string()) {
    throw ExpectError("$schema must be a string");
  }
  if (!doc.contains("expect_version") || !doc["expect_version"].is_number() ||
    doc["expect_version"].get<double>() != 1.0)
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
  report.discovery_complete = snap.discovery.complete;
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
    size_t none = 0;   // pairs that cannot communicate, which min_pairs does not count
    for (const auto & t : topics) {
      selected += t.pairs.size();
      for (const auto & p : t.pairs) {
        if (p.verdict.transport == Transport::None) {++none;}
      }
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
          const double mean_us = p.measured.latency.mean() * 1e6;
          if (!p.measured.latency_available || p.measured.latency.samples == 0) {
            on_pair(t, p, "not-measured", expected, "no latency measured (--stats)");
          } else if (clock_skew(p)) {
            on_pair(
              t, p, "not-measured", expected,
              "no usable latency (latency-clock-skew-suspected)");
          } else if (mean_us > *rule.max_latency_us) {
            on_pair(
              t, p, "max-latency", expected, number_above(mean_us, *rule.max_latency_us) + " us");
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
    const size_t counted = selected - none;
    if (rule.min_pairs && selected > 0 && counted < *rule.min_pairs) {
      std::string actual = std::to_string(counted) + (counted == 1 ? " pair" : " pairs");
      if (none > 0) {actual += " (" + std::to_string(none) + " NONE not counted)";}
      report.violations.push_back(
        violation("min-pairs", ">= " + std::to_string(*rule.min_pairs) + " pairs", actual));
    }
  }
  return report;
}

}  // namespace fastdds_transport_viz

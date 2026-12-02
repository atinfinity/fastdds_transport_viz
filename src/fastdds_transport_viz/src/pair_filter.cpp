// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/pair_filter.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/verdict.hpp"

namespace fastdds_transport_viz
{

namespace
{

const Transport kTransports[] = {
  Transport::UDPv4, Transport::UDPv6, Transport::TCPv4, Transport::TCPv6, Transport::SHM,
  Transport::DataSharing, Transport::None};

std::string lower(std::string s)
{
  std::transform(
    s.begin(), s.end(), s.begin(), [](unsigned char c) {return std::tolower(c);});
  return s;
}

/// The entries of a comma separated list; an empty one throws.
std::vector<std::string> entries(const std::string & list, const char * option)
{
  std::vector<std::string> out;
  size_t start = 0;
  for (;; ) {
    const size_t comma = list.find(',', start);
    const size_t length = comma == std::string::npos ? comma : comma - start;
    const std::string entry = list.substr(start, length);
    if (entry.empty()) {
      const std::string what = " expects a comma separated list without empty entries";
      throw PairFilterError(option + what);
    }
    if (std::find(out.begin(), out.end(), entry) == out.end()) {out.push_back(entry);}
    if (comma == std::string::npos) {return out;}
    start = comma + 1;
  }
}

bool has(const std::vector<std::string> & codes, const std::vector<std::string> & wanted)
{
  return std::any_of(
    codes.begin(), codes.end(), [&wanted](const std::string & code) {
      return std::find(wanted.begin(), wanted.end(), code) != wanted.end();
    });
}

/// TopicSummary's sums of its pairs, from the pairs it has now.
void sum_up(TopicSummary & t)
{
  t.latency_available = t.reliability_available = t.lost_available = false;
  t.latency = 0.0;
  t.lost_packets = t.resent = 0;
  std::map<std::pair<std::string, std::string>, uint64_t> lost;   // per pair of participants
  for (const auto & p : t.pairs) {
    const auto & m = p.measured;
    if (m.latency_available) {
      if (!t.latency_available || m.latency.mean() > t.latency) {t.latency = m.latency.mean();}
      t.latency_available = true;
    }
    if (!m.reliability.available) {continue;}
    t.reliability_available = true;
    t.lost_available = t.lost_available || m.reliability.lost_available;
    t.resent += m.reliability.resent;
    auto & count =
      lost[{p.writer->participant_guid_prefix, p.reader->participant_guid_prefix}];
    count = std::max(count, m.reliability.lost_packets);
  }
  for (const auto & kv : lost) {
    t.lost_packets += kv.second;
  }
}

}  // namespace

bool PairFilter::keeps(const Pair & pair) const
{
  const Verdict & v = pair.verdict;
  if (problems && pair_verdict(v).level < Level::Warning) {return false;}
  if (!transports.empty() &&
    std::find(transports.begin(), transports.end(), v.transport) == transports.end())
  {
    return false;
  }
  return codes.empty() || has(v.reasons, codes) || has(v.warnings, codes);
}

bool PairFilter::keeps_unpaired(const TopicSummary & topic) const
{
  if (!transports.empty()) {return false;}
  if (problems &&
    std::none_of(
      topic.unmatched_reasons.begin(), topic.unmatched_reasons.end(),
      [](const std::string & code) {return severity(code) != Severity::Info;}))
  {
    return false;
  }
  return codes.empty() || has(topic.unmatched_reasons, codes);
}

std::string PairFilter::text() const
{
  std::string out = problems ? "--problems" : "";
  const auto add = [&out](const char * option, const std::string & value, bool first) {
      out += first ? (out.empty() ? "" : " ") + std::string(option) + " " : ",";
      out += value;
    };
  for (size_t i = 0; i < transports.size(); ++i) {
    add("--transport", to_string(transports[i]), i == 0);
  }
  for (size_t i = 0; i < codes.size(); ++i) {
    add("--code", codes[i], i == 0);
  }
  return out;
}

std::vector<Transport> parse_transport_list(const std::string & list)
{
  std::vector<Transport> out;
  for (const auto & entry : entries(list, "--transport")) {
    const auto * found = std::find_if(
      std::begin(kTransports), std::end(kTransports),
      [&entry](Transport t) {return lower(to_string(t)) == lower(entry);});
    if (found == std::end(kTransports)) {
      std::string names;
      for (auto t : kTransports) {
        names += (names.empty() ? "" : ", ") + to_string(t);
      }
      const std::string what = "--transport: unknown transport '" + entry + "' (one of ";
      throw PairFilterError(what + names + ")");
    }
    if (std::find(out.begin(), out.end(), *found) == out.end()) {out.push_back(*found);}
  }
  return out;
}

std::vector<std::string> parse_code_list(const std::string & list)
{
  const auto known = known_codes();
  auto out = entries(list, "--code");
  for (const auto & code : out) {
    if (std::find(known.begin(), known.end(), code) == known.end()) {
      const std::string what = "--code: unknown code '" + code + "'";
      throw PairFilterError(what + " (see transport_viz --list-codes)");
    }
    if (is_snapshot_code(code)) {
      const std::string what = " is about the whole observation, no pair or topic carries it";
      throw PairFilterError("--code: " + code + what);
    }
  }
  return out;
}

std::string PairFilterCount::text() const
{
  std::string out = std::to_string(pairs_shown) + " of " + std::to_string(pairs) +
    (pairs == 1 ? " pair" : " pairs");
  if (unpaired > 0) {
    out += ", " + std::to_string(unpaired_shown) + " of " + std::to_string(unpaired) +
      (unpaired == 1 ? " topic" : " topics") + " without pairs";
  }
  return out;
}

PairFilterCount filter_pairs(std::vector<TopicSummary> & topics, const PairFilter & filter)
{
  PairFilterCount count;
  std::vector<TopicSummary> out;
  out.reserve(topics.size());
  for (auto & t : topics) {
    count.pairs += t.pairs.size();
    if (t.pairs.empty()) {
      ++count.unpaired;
      if (!filter.active() || filter.keeps_unpaired(t)) {
        ++count.unpaired_shown;
        out.push_back(std::move(t));
      }
      continue;
    }
    const size_t before = t.pairs.size();
    if (filter.active()) {
      t.pairs.erase(
        std::remove_if(
          t.pairs.begin(), t.pairs.end(),
          [&filter](const Pair & p) {return !filter.keeps(p);}),
        t.pairs.end());
    }
    count.pairs_shown += t.pairs.size();
    if (t.pairs.empty()) {continue;}
    if (t.pairs.size() != before) {
      std::set<const Endpoint *> keep;
      for (const auto & p : t.pairs) {
        keep.insert(p.writer);
        keep.insert(p.reader);
      }
      for (auto * side : {&t.writers, &t.readers}) {
        side->erase(
          std::remove_if(
            side->begin(), side->end(),
            [&keep](const Endpoint * e) {return keep.count(e) == 0;}),
          side->end());
      }
      sum_up(t);
    }
    out.push_back(std::move(t));
  }
  topics = std::move(out);
  return count;
}

}  // namespace fastdds_transport_viz

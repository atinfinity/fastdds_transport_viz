// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/row_sort.hpp"

#include <algorithm>
#include <iterator>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/verdict.hpp"

namespace fastdds_transport_viz
{

namespace
{

const SortKey kKeys[] = {
  SortKey::Name, SortKey::Transport, SortKey::Latency, SortKey::Hz, SortKey::Loss,
  SortKey::Bytes, SortKey::Severity};

/// The farther the data travels, the larger: no transport at all first, shared memory last.
double transport_rank(Transport t)
{
  switch (t) {
    case Transport::None: return 6;
    case Transport::UDPv4: return 5;
    case Transport::UDPv6: return 4;
    case Transport::TCPv4: return 3;
    case Transport::TCPv6: return 2;
    case Transport::SHM: return 1;
    case Transport::DataSharing: break;
  }
  return 0;
}

std::vector<const Pair *> pairs_of(const TopicSummary & topic)
{
  std::vector<const Pair *> out;
  out.reserve(topic.pairs.size());
  for (const auto & p : topic.pairs) {
    out.push_back(&p);
  }
  return out;
}

std::vector<const Pair *> pairs_of(const DisplayRow & row)
{
  if (row.topic != nullptr) {return pairs_of(*row.topic);}
  std::vector<const Pair *> out;
  for (const auto * dir : {&row.to_server, &row.to_client}) {
    for (const auto & m : *dir) {
      out.push_back(m.second);
    }
  }
  return out;
}

/// The keys that only the pairs decide. Latency is the slowest pair's mean, which is what a
/// topic and a group row say in LATENCY.
SortValue value_of_pairs(SortKey key, const std::vector<const Pair *> & pairs)
{
  SortValue out;
  const auto raise = [&out](double first, double second = 0.0) {
      const std::pair<double, double> value{first, second};
      if (!out || value > *out) {out = value;}
    };
  switch (key) {
    case SortKey::Transport:
      for (const auto * p : pairs) {
        raise(transport_rank(p->verdict.transport));
      }
      break;
    case SortKey::Latency:
      for (const auto * p : pairs) {
        if (p->measured.latency_available) {raise(p->measured.latency.mean());}
      }
      break;
    case SortKey::Hz:
      for (const auto * p : pairs) {
        if (p->measured.rate_available) {raise(p->measured.delivered_per_s);}
      }
      break;
    case SortKey::Bytes:
      {
        double bytes = 0.0;
        bool available = false;
        for (const auto * p : pairs) {
          if (!p->measured.available) {continue;}
          available = true;
          bytes += p->measured.bytes;
        }
        if (available) {raise(bytes);}
      }
      break;
    case SortKey::Severity:
      {
        // a row always has a verdict: one without pairs is as good as "ok"
        Level worst = Level::Ok;
        size_t problems = 0;
        for (const auto * p : pairs) {
          const Level level = pair_verdict(p->verdict).level;
          worst = std::max(worst, level);
          if (level >= Level::Warning) {++problems;}
        }
        // "ok" and "ok?" are no difference to look at first
        raise(worst >= Level::Warning ? static_cast<double>(worst) : 0.0, problems);
      }
      break;
    case SortKey::Name:
    case SortKey::Loss:
      break;
  }
  return out;
}

SortValue loss_value(bool available, uint64_t lost, uint64_t resent)
{
  if (!available) {return std::nullopt;}
  return std::pair<double, double>{static_cast<double>(lost), static_cast<double>(resent)};
}

/// The larger value first, a row without one last; equal rows in the order they came in.
template<typename Item>
void sort_by_value(std::vector<Item> & items, SortKey key)
{
  std::vector<SortValue> values;
  values.reserve(items.size());
  for (const auto & item : items) {
    values.push_back(sort_value(key, item));
  }
  std::vector<size_t> order(items.size());
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(
    order.begin(), order.end(), [&values](size_t a, size_t b) {
      if (!values[a] || !values[b]) {return values[a].has_value() && !values[b].has_value();}
      return *values[a] > *values[b];
    });
  std::vector<Item> out;
  out.reserve(items.size());
  for (const size_t i : order) {
    out.push_back(std::move(items[i]));
  }
  items = std::move(out);
}

}  // namespace

std::string to_string(SortKey key)
{
  switch (key) {
    case SortKey::Name: return "name";
    case SortKey::Transport: return "transport";
    case SortKey::Latency: return "latency";
    case SortKey::Hz: return "hz";
    case SortKey::Loss: return "loss";
    case SortKey::Bytes: return "bytes";
    case SortKey::Severity: break;
  }
  return "severity";
}

SortKey parse_sort_key(const std::string & text)
{
  std::string names;
  for (const SortKey key : kKeys) {
    if (to_string(key) == text) {return key;}
    names += (names.empty() ? "" : ", ") + to_string(key);
  }
  throw RowSortError("--sort: unknown key '" + text + "' (one of " + names + ")");
}

bool measured_key(SortKey key)
{
  return key == SortKey::Latency || key == SortKey::Hz || key == SortKey::Loss ||
         key == SortKey::Bytes;
}

std::optional<SortKey> next_sort_key(const std::optional<SortKey> & key)
{
  const SortKey * end = std::end(kKeys);
  const SortKey * at = std::find(std::begin(kKeys), end, key.value_or(SortKey::Name));
  if (at == end || at + 1 == end) {return std::nullopt;}
  return *(at + 1);
}

std::string RowOrder::text() const
{
  std::string out = sort ? "--sort " + to_string(*sort) : "";
  if (top) {out += (out.empty() ? "" : " ") + ("--top " + std::to_string(*top));}
  return out;
}

SortValue sort_value(SortKey key, const TopicSummary & topic)
{
  if (key == SortKey::Loss) {
    return loss_value(topic.reliability_available, topic.lost_packets, topic.resent);
  }
  return value_of_pairs(key, pairs_of(topic));
}

SortValue sort_value(SortKey key, const DisplayRow & row)
{
  if (key == SortKey::Loss) {
    if (row.topic != nullptr) {return sort_value(key, *row.topic);}
    const GroupStats g = group_stats(row);
    return loss_value(g.reliability_available, g.lost_packets, g.resent);
  }
  return value_of_pairs(key, pairs_of(row));
}

GroupStats group_stats(const DisplayRow & row)
{
  GroupStats g;
  for (const auto * p : pairs_of(row)) {
    const auto & measured = p->measured;
    if (measured.latency_available) {
      if (!g.latency_available || measured.latency.mean() > g.latency) {
        g.latency = measured.latency.mean();
      }
      g.latency_available = true;
    }
    if (measured.reliability.available) {
      g.reliability_available = true;
      g.lost_available = g.lost_available || measured.reliability.lost_available;
      // RTPS_LOST belongs to the participant pair, and a row is one participant pair: every
      // member reports the same loss, so the row's loss is one member's and not their sum.
      g.lost_packets = std::max(g.lost_packets, measured.reliability.lost_packets);
      g.resent += measured.reliability.resent;
    }
  }
  return g;
}

void sort_rows(std::vector<DisplayRow> & rows, SortKey key)
{
  if (key != SortKey::Name) {sort_by_value(rows, key);}
}

void sort_topics(std::vector<TopicSummary> & topics, SortKey key)
{
  if (key != SortKey::Name) {
    sort_by_value(topics, key);
    return;
  }
  std::stable_sort(
    topics.begin(), topics.end(), [](const TopicSummary & a, const TopicSummary & b) {
      return a.display_topic < b.display_topic;
    });
}

std::string more_rows_note(size_t hidden)
{
  if (hidden == 0) {return "";}
  return "+" + std::to_string(hidden) + (hidden == 1 ? " more row" : " more rows") +
         " (raise --top)";
}

}  // namespace fastdds_transport_viz

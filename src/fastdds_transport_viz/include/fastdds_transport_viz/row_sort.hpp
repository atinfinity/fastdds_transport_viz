// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// --sort and --top (#283): the order of the rows of the table, and how many of them are shown.

#ifndef FASTDDS_TRANSPORT_VIZ__ROW_SORT_HPP_
#define FASTDDS_TRANSPORT_VIZ__ROW_SORT_HPP_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/model.hpp"

namespace fastdds_transport_viz
{

/// A value of --sort that cannot be used; what() says why.
class RowSortError : public std::runtime_error
{
public:
  using std::runtime_error::runtime_error;
};

/// What --sort orders the rows by. Name is the order without the option; every other key
/// puts the row to look at first: the farthest transport, the slowest, the busiest, the one
/// that loses most, the worst verdict.
enum class SortKey
{
  Name,
  Transport,   // NONE, UDPv4, UDPv6, TCPv4, TCPv6, SHM, DATA_SHARING: by the first a row has
  Latency,     // the slowest pair's mean latency, as the LATENCY cell of the row
  Hz,          // the highest delivered rate of a pair
  Loss,        // lost packets, then resent samples, as the LOSS cell of the row
  Bytes,       // the bytes sent to the readers during the observation, over the pairs
  Severity,    // error, warning, the rest; then the number of pairs with an error or a warning
};

std::string to_string(SortKey key);   // "name", "transport", ...

/// "latency" -> SortKey::Latency. Throws RowSortError for any other text than a key.
SortKey parse_sort_key(const std::string & text);

/// Whether the key orders by a measurement (latency, hz, loss, bytes), which changes from
/// frame to frame under --watch.
bool measured_key(SortKey key);

/// The key after `key` in the order of --sort, for the `s` key of --watch: name (or none),
/// transport, latency, hz, loss, bytes, severity, then none again (the order without --sort).
std::optional<SortKey> next_sort_key(const std::optional<SortKey> & key);

/// --sort and --top as given.
struct RowOrder
{
  std::optional<SortKey> sort;
  std::optional<size_t> top;   // at most this many rows

  bool active() const {return sort.has_value() || top.has_value();}
  /// The options as given, "--sort latency --top 5"; "" when inactive.
  std::string text() const;
};

/// What a row is sorted by, the larger first; nothing for a row without the value, which comes
/// after the rows that have one: no pair (transport), nothing measured (latency, hz, loss,
/// bytes). Name has no value: the rows stay as they are.
using SortValue = std::optional<std::pair<double, double>>;

SortValue sort_value(SortKey key, const TopicSummary & topic);
SortValue sort_value(SortKey key, const DisplayRow & row);

/// What the pairs of a service or action row measured, as a topic sums up its own.
struct GroupStats
{
  bool latency_available{false};
  double latency{0.0};
  bool reliability_available{false};
  bool lost_available{false};
  uint64_t lost_packets{0};
  uint64_t resent{0};
};

GroupStats group_stats(const DisplayRow & row);

/// Order the rows of the table by `key`. Rows with an equal value, and those without one,
/// keep the order they came in (by name).
void sort_rows(std::vector<DisplayRow> & rows, SortKey key);

/// The same for the topics of a document (--json, --csv), where Name is the display name.
void sort_topics(std::vector<TopicSummary> & topics, SortKey key);

/// "+52 more rows (raise --top)" for the rows --top left out, "" when there is none.
std::string more_rows_note(size_t hidden);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__ROW_SORT_HPP_

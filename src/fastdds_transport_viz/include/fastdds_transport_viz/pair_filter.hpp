// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// --problems, --transport and --code (#283): the pairs of a snapshot that are shown.

#ifndef FASTDDS_TRANSPORT_VIZ__PAIR_FILTER_HPP_
#define FASTDDS_TRANSPORT_VIZ__PAIR_FILTER_HPP_

#include <stdexcept>
#include <string>
#include <vector>

#include "fastdds_transport_viz/model.hpp"

namespace fastdds_transport_viz
{

/// A value of --transport or --code that cannot be used; what() says why.
class PairFilterError : public std::runtime_error
{
public:
  using std::runtime_error::runtime_error;
};

/// Which pairs are shown. The three conditions are ANDed; inside a list any entry is enough.
struct PairFilter
{
  bool problems{false};                // an error or a warning, as pair_verdict() judges it
  std::vector<Transport> transports;   // the transport of the verdict is one of these
  std::vector<std::string> codes;      // a reason or a warning of the pair is one of these

  bool active() const {return problems || !transports.empty() || !codes.empty();}
  bool keeps(const Pair & pair) const;
  /// A topic without pairs: it has no transport, and its unmatched reasons are its codes.
  bool keeps_unpaired(const TopicSummary & topic) const;
  /// The options as given, "--problems --transport UDPv4,NONE --code a,b"; "" when inactive.
  std::string text() const;
};

/// "UDPv4,none" -> {UDPv4, NONE}: the names of to_string(Transport), in any case. Throws
/// PairFilterError for an empty entry or an unknown name.
std::vector<Transport> parse_transport_list(const std::string & list);

/// "a,b" -> {"a", "b"}. Throws PairFilterError for an empty entry, a code that is not one of
/// known_codes(), and one about the whole snapshot, which no pair or topic carries.
std::vector<std::string> parse_code_list(const std::string & list);

/// What a filter left of the topics it was given.
struct PairFilterCount
{
  size_t pairs{0};            // before the filter
  size_t pairs_shown{0};
  size_t unpaired{0};         // topics without pairs, before the filter
  size_t unpaired_shown{0};
  /// "3 of 57 pairs", and ", 1 of 4 topics without pairs" when there is such a topic.
  std::string text() const;
};

/// Keep the pairs that `filter` keeps, with the semantics of filter_by_node(): a topic keeps
/// the endpoints of its remaining pairs, and one left without pairs is dropped. A topic that
/// had no pairs stays when keeps_unpaired() says so. The measurements a topic sums up are
/// taken again from the pairs that remain (the lost packets as the highest count per pair of
/// participants, since one RTPS_LOST entry is shared by all their pairs). Nothing changes
/// when the filter is not active.
PairFilterCount filter_pairs(std::vector<TopicSummary> & topics, const PairFilter & filter);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__PAIR_FILTER_HPP_

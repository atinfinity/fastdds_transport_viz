// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// How every JSON document of the tool writes an overflowed socket (#252).
#ifndef OVERFLOW_JSON_HPP_
#define OVERFLOW_JSON_HPP_

#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "fastdds_transport_viz/model.hpp"

namespace fastdds_transport_viz
{

inline nlohmann::json overflows_json(const std::vector<HostCounters::Overflow> & overflows)
{
  auto out = nlohmann::json::array();
  for (const auto & o : overflows) {
    nlohmann::json entry;
    entry["guid_prefix"] = o.guid_prefix;
    entry["nodes"] = o.nodes;
    entry["kind"] = to_string(o.kind);
    entry["port"] = o.port;
    entry["drops"] = o.drops;
    out.push_back(std::move(entry));
  }
  return out;
}

}  // namespace fastdds_transport_viz

#endif  // OVERFLOW_JSON_HPP_

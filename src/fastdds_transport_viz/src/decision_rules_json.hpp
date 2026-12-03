// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The `decision_rules` object of the JSON document (#257) with its `measured` table (#309), as
// it is written and compared.
#ifndef DECISION_RULES_JSON_HPP_
#define DECISION_RULES_JSON_HPP_

#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "fastdds_transport_viz/decision.hpp"

namespace fastdds_transport_viz
{

inline nlohmann::json decision_steps_json(const std::vector<DecisionStep> & of)
{
  auto steps = nlohmann::json::array();
  for (const auto & s : of) {
    auto outcomes = nlohmann::json::array();
    for (const auto & o : s.outcomes) {
      nlohmann::json outcome;
      outcome["id"] = o.id;
      outcome["label"] = o.label;
      outcome["codes"] = o.codes;
      if (o.end) {
        outcome["end"] = to_string(*o.end);
      } else if (!o.verdict.empty()) {
        outcome["end"] = o.verdict;   // the measured table (#309)
      } else {
        outcome["next"] = o.next;
      }
      outcomes.push_back(std::move(outcome));
    }
    nlohmann::json step;
    step["id"] = s.id;
    step["question"] = s.question;
    step["facts"] = s.facts;
    step["outcomes"] = std::move(outcomes);
    step["notes"] = s.notes;
    steps.push_back(std::move(step));
  }
  return steps;
}

inline nlohmann::json decision_rules_json(const DecisionRules & rules)
{
  nlohmann::json out;
  out["version"] = rules.version;
  out["start"] = rules.start;
  out["steps"] = decision_steps_json(rules.steps);
  out["end_notes"] = rules.end_notes;
  nlohmann::json measured;
  measured["start"] = rules.measured.start;
  measured["steps"] = decision_steps_json(rules.measured.steps);
  measured["end_notes"] = rules.measured.end_notes;
  out["measured"] = std::move(measured);
  return out;
}

}  // namespace fastdds_transport_viz

#endif  // DECISION_RULES_JSON_HPP_

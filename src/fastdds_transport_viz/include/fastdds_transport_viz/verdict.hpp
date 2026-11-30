// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#ifndef FASTDDS_TRANSPORT_VIZ__VERDICT_HPP_
#define FASTDDS_TRANSPORT_VIZ__VERDICT_HPP_

#include <string>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/model.hpp"

namespace fastdds_transport_viz
{

/// What the simple view (#299) says of a pair, the best first.
enum class Level {Ok, Likely, Warning, Error};

std::string to_string(Level level);   // "ok", "likely", "warning", "error"

/// A short sentence for a code (at most 60 characters), "" when it has none: every code of
/// severity warning or error, every code that Verdict::warnings or a document-level list can
/// hold, and the two codes of a topic without a counterpart. explain() says it in full.
/// The web viewer has the same table: web/test/fixtures/verdict/sentences.json.
std::string code_sentence(const std::string & code);

/// The codes with a sentence, sorted.
std::vector<std::string> sentence_codes();

/// "shared memory", "UDP between hosts", ...; "" for NONE.
std::string transport_phrase(const Verdict & v);

/// An error or a warning of a pair.
struct Finding
{
  Severity severity;
  std::string code;
  std::string sentence;   // code_sentence(), the code itself without one
};

struct PairVerdict
{
  Level level{Level::Ok};
  std::string phrase;               // transport_phrase()
  std::vector<Finding> findings;    // the errors and warnings of doctor_codes(), errors first
  std::vector<std::string> notes;   // the codes of Verdict::warnings that are only an info
};

/// As `doctor` judges the pair: an error that a delivery proof overrides is none.
PairVerdict pair_verdict(const Verdict & v);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__VERDICT_HPP_

// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#ifndef FASTDDS_TRANSPORT_VIZ__MATRIX_HPP_
#define FASTDDS_TRANSPORT_VIZ__MATRIX_HPP_

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "fastdds_transport_viz/advice.hpp"
#include "fastdds_transport_viz/model.hpp"
#include "fastdds_transport_viz/render.hpp"
#include "fastdds_transport_viz/verdict.hpp"

namespace fastdds_transport_viz
{

/// "host", "node" or "process"; nullopt for anything else.
std::optional<MatrixAxis> matrix_axis_from_string(const std::string & s);
std::string to_string(MatrixAxis axis);

/// Participant -> a node name of its endpoints, for an endpoint that has none of its own.
std::map<std::string, std::string> participant_nodes(const Snapshot & snap);

/// The node of an endpoint as the summary line counts it (#285): its name, else a node name
/// of its participant, else "participant <prefix>" (as the web viewer), "participant ?" for
/// the empty prefix of a malformed document.
std::string node_identity(
  const Endpoint & e, const std::map<std::string, std::string> & participant_nodes);

/// process_key() (advice.hpp) -> label: "host(pid)" where the endpoints of the process report
/// one pid (--stats), else "host(<bytes 4 to 7 of the prefix>)", the whole prefix for another
/// vendor. Two processes with one label both take the one of their prefix. "host(?)" for the
/// empty prefix of a malformed document.
std::map<std::string, std::string> process_labels(
  const Snapshot & snap, const RenderOptions & opt);

/// The pairs of one cell of the matrix.
struct MatrixCell
{
  struct Entry
  {
    Transport transport{Transport::None};
    size_t pairs{0};
    Level level{Level::Ok};   // the worst of its pairs, as pair_verdict() and --problems
  };
  std::vector<Entry> transports;   // the most pairs first, NONE last (as the summary line)
  size_t pairs{0};
  uint64_t lost{0};   // RTPS_LOST: the most of a writer and a reader participant, added up
};

/// Writers' hosts, nodes or processes down, readers' across (#285).
struct Matrix
{
  std::vector<std::string> rows;      // labels, the most pairs first; "+N more" last
  std::vector<std::string> columns;   // when entities were folded into it
  std::vector<size_t> row_pairs;
  std::vector<size_t> column_pairs;
  size_t folded_rows{0};              // the entities under "+N more"
  size_t folded_columns{0};
  std::vector<std::vector<MatrixCell>> cells;   // [row][column]
  size_t pairs{0};
};

/// The matrix of the pairs of `snap` along `axis`: at most `max_rows` rows and `max_columns`
/// columns of entities (nullopt = all of them), the others in one "+N more" row or column.
/// One entity over a limit is shown: "+1 more" would take its place and save nothing (#359).
/// `fold_one_column` folds one column alone all the same, for the fit to the width of a
/// terminal, where "+1 more" is narrower than most names. Equal counts are in the order of
/// the labels.
Matrix build_matrix(
  const Snapshot & snap, const RenderOptions & opt, MatrixAxis axis,
  std::optional<size_t> max_rows, std::optional<size_t> max_columns,
  bool fold_one_column = false);

/// "SHM 120, NONE 2!": the transports with their pairs, '!' where one of them has an error
/// (red) or a warning (yellow); with `stats` ", 3 lost" when packets were lost. "-" when
/// the cell has no pair.
std::string matrix_cell_text(const MatrixCell & cell, bool stats, bool color);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__MATRIX_HPP_

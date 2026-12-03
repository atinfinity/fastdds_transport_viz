// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/matrix.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace fastdds_transport_viz
{

std::optional<MatrixAxis> matrix_axis_from_string(const std::string & s)
{
  if (s == "host") {return MatrixAxis::Host;}
  if (s == "node") {return MatrixAxis::Node;}
  if (s == "process") {return MatrixAxis::Process;}
  return std::nullopt;
}

std::string to_string(MatrixAxis axis)
{
  switch (axis) {
    case MatrixAxis::Host: return "host";
    case MatrixAxis::Node: return "node";
    case MatrixAxis::Process: break;
  }
  return "process";
}

std::map<std::string, std::string> participant_nodes(const Snapshot & snap)
{
  std::map<std::string, std::string> node_of;
  for (const auto & t : snap.topics) {
    for (const auto * side : {&t.writers, &t.readers}) {
      for (const auto * e : *side) {
        if (!e->node_name.empty()) {node_of[e->participant_guid_prefix] = e->node_name;}
      }
    }
  }
  return node_of;
}

std::string node_identity(
  const Endpoint & e, const std::map<std::string, std::string> & participant_nodes)
{
  if (!e.node_name.empty()) {return e.node_name;}
  const auto named = participant_nodes.find(e.participant_guid_prefix);
  if (named != participant_nodes.end()) {return named->second;}
  // a malformed document may have no prefix (#359)
  return "participant " + (e.participant_guid_prefix.empty() ? "?" : e.participant_guid_prefix);
}

namespace
{

/// The process part of the prefix ("01.0f.40.ec.c7.00.27.5b.00.00.00.00"): bytes 4 to 7 of
/// a Fast DDS one, the whole prefix for another vendor (as process_key()).
std::string process_part(const Endpoint & e)
{
  const auto & prefix = e.participant_guid_prefix;
  const bool fastdds = e.guid_bytes[0] == 0x01 && e.guid_bytes[1] == 0x0f;
  return fastdds && prefix.size() >= 23 ? prefix.substr(4 * 3, 4 * 3 - 1) : prefix;
}

}  // namespace

std::map<std::string, std::string> process_labels(
  const Snapshot & snap, const RenderOptions & opt)
{
  struct Process
  {
    std::string host;
    std::string part;
    std::set<std::string> pids;
  };
  std::map<std::string, Process> processes;
  for (const auto & t : snap.topics) {
    for (const auto * side : {&t.writers, &t.readers}) {
      for (const auto * e : *side) {
        auto [it, added] = processes.try_emplace(process_key(*e));
        if (added) {
          it->second.host = host_label(snap, *e, opt);
          it->second.part = process_part(*e);
        }
        if (!e->process.empty()) {it->second.pids.insert(e->process);}
      }
    }
  }
  // "host(?)" for the empty prefix of a malformed document (#359)
  const auto label = [](const Process & p, const std::string & id) {
      return p.host + "(" + (id.empty() ? "?" : id) + ")";
    };
  std::map<std::string, std::string> labels;
  std::map<std::string, size_t> uses;
  for (const auto & [key, p] : processes) {
    labels[key] = label(p, p.pids.size() == 1 ? *p.pids.begin() : p.part);
    ++uses[labels[key]];
  }
  for (const auto & [key, p] : processes) {
    // a pid seen twice on one host: two containers, or a restart within the observation
    if (uses[labels[key]] > 1) {labels[key] = label(p, p.part);}
  }
  uses.clear();
  for (const auto & [key, label] : labels) {
    ++uses[label];
  }
  for (const auto & [key, p] : processes) {
    // the part too is the same (another host id in bytes 2 and 3), whether it came from a
    // collision or from a process without one pid: the whole process key
    if (uses[labels[key]] > 1) {labels[key] = label(p, key);}
  }
  return labels;
}

namespace
{

/// The entities of one side, the most pairs first, and where each of them goes.
struct Axis
{
  std::vector<std::string> labels;
  std::vector<size_t> pairs;
  size_t folded{0};
  std::map<std::string, size_t> index;

  Axis(const std::map<std::string, size_t> & counts, std::optional<size_t> max, bool fold_one)
  {
    std::vector<std::pair<std::string, size_t>> order(counts.begin(), counts.end());
    std::stable_sort(
      order.begin(), order.end(),
      [](const auto & a, const auto & b) {return a.second > b.second;});
    size_t kept = max ? std::min(*max, order.size()) : order.size();
    // "+1 more" takes the row or the slot of the entity it would hide (#359): under a limit
    // of entities only two or more fold
    if (!fold_one && order.size() - kept == 1) {kept = order.size();}
    folded = order.size() - kept;
    for (size_t i = 0; i < order.size(); ++i) {
      index[order[i].first] = std::min(i, kept);
      if (i < kept) {
        labels.push_back(order[i].first);
        pairs.push_back(order[i].second);
      } else if (i == kept) {
        labels.push_back("+" + std::to_string(folded) + " more");
        pairs.push_back(order[i].second);
      } else {
        pairs.back() += order[i].second;
      }
    }
  }
};

/// A cell while it is counted.
struct Tally
{
  std::map<Transport, MatrixCell::Entry> transports;
  std::map<std::pair<std::string, std::string>, uint64_t> lost;   // per pair of participants
  size_t pairs{0};
};

}  // namespace

Matrix build_matrix(
  const Snapshot & snap, const RenderOptions & opt, MatrixAxis axis,
  std::optional<size_t> max_rows, std::optional<size_t> max_columns, bool fold_one_column)
{
  std::map<std::string, std::string> nodes, processes;
  if (axis == MatrixAxis::Node) {nodes = participant_nodes(snap);}
  if (axis == MatrixAxis::Process) {processes = process_labels(snap, opt);}
  const auto label = [&](const Endpoint & e) {
      switch (axis) {
        case MatrixAxis::Host: return host_label(snap, e, opt);
        case MatrixAxis::Node: return node_identity(e, nodes);
        case MatrixAxis::Process: break;
      }
      const auto it = processes.find(process_key(e));
      return it != processes.end() ? it->second : process_key(e);
    };
  // the labels of every pair once: a node or a process is found by a lookup
  std::vector<std::pair<std::string, std::string>> ends;
  std::map<std::string, size_t> writes, reads;
  for (const auto & t : snap.topics) {
    for (const auto & p : t.pairs) {
      ends.emplace_back(label(*p.writer), label(*p.reader));
      ++writes[ends.back().first];
      ++reads[ends.back().second];
    }
  }
  const Axis rows(writes, max_rows, false), columns(reads, max_columns, fold_one_column);
  std::vector<std::vector<Tally>> tally(
    rows.labels.size(), std::vector<Tally>(columns.labels.size()));
  size_t n = 0;
  for (const auto & t : snap.topics) {
    for (const auto & p : t.pairs) {
      const auto & [writer, reader] = ends[n++];
      auto & cell = tally[rows.index.at(writer)][columns.index.at(reader)];
      ++cell.pairs;
      auto & entry = cell.transports[p.verdict.transport];
      entry.transport = p.verdict.transport;
      ++entry.pairs;
      entry.level = std::max(entry.level, pair_verdict(p.verdict).level);
      const auto & m = p.measured.reliability;
      if (!m.available) {continue;}
      // RTPS_LOST is of the two participants: every pair between them carries it
      auto & lost =
        cell.lost[{p.writer->participant_guid_prefix, p.reader->participant_guid_prefix}];
      lost = std::max(lost, m.lost_packets);
    }
  }
  Matrix out;
  out.rows = rows.labels;
  out.columns = columns.labels;
  out.row_pairs = rows.pairs;
  out.column_pairs = columns.pairs;
  out.folded_rows = rows.folded;
  out.folded_columns = columns.folded;
  out.pairs = ends.size();
  for (const auto & row : tally) {
    out.cells.emplace_back();
    for (const auto & t : row) {
      MatrixCell cell;
      cell.pairs = t.pairs;
      for (const auto & kv : t.lost) {
        cell.lost += kv.second;
      }
      for (const auto & kv : t.transports) {
        cell.transports.push_back(kv.second);
      }
      std::stable_sort(
        cell.transports.begin(), cell.transports.end(),
        [](const MatrixCell::Entry & a, const MatrixCell::Entry & b) {
          const bool a_none = a.transport == Transport::None;
          const bool b_none = b.transport == Transport::None;
          return a_none != b_none ? b_none : a.pairs > b.pairs;
        });
      out.cells.back().push_back(std::move(cell));
    }
  }
  return out;
}

}  // namespace fastdds_transport_viz

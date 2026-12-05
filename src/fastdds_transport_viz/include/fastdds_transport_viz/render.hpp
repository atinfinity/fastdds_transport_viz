// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#ifndef FASTDDS_TRANSPORT_VIZ__RENDER_HPP_
#define FASTDDS_TRANSPORT_VIZ__RENDER_HPP_

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "fastdds_transport_viz/advice.hpp"
#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/expect.hpp"
#include "fastdds_transport_viz/model.hpp"
#include "fastdds_transport_viz/row_sort.hpp"

namespace fastdds_transport_viz
{

/// A pair that disappeared but is still shown (dimmed, '-') for a few frames.
struct GhostPair
{
  PairKey key;
  std::string type;
  std::string writer_label;
  std::string reader_label;
  std::string transport_label;
};

/// Frame-to-frame decorations for --watch (owned by the watch loop).
struct WatchDecorations
{
  std::map<PairKey, char> marks;    // '+' added, '~' changed (persist a few frames)
  std::vector<GhostPair> ghosts;    // removed pairs still displayed with '-'
  std::string summary;              // e.g. "+2 pairs  -1 pair  ~1 changed"
};

/// What the rows and the columns of --matrix are (#285).
enum class MatrixAxis
{
  Host,      // the host of the endpoints, by the label of the pair rows
  Node,      // the node, as the summary line counts them
  Process,   // the process of the participant: host(pid), else its part of the GUID prefix
};

struct RenderOptions
{
  bool simple{false};      // the simple view (#299): a verdict per topic, problems in words.
                           // verbose, explain, locators and advise do not apply to it
  size_t wrap_width{80};   // simple: wrap the problem lines at this many columns (0 = never)
  bool hint{true};         // simple: end with where the details are
  bool live{true};         // simple: an observation, not documents (diff, whatif)
  bool verbose{false};     // expand writer->reader pairs under each topic
  bool fold{true};         // fold the parameter and type description services a node offers
                           // and nobody calls into one row (#286); verbose unfolds them too
  bool explain{false};     // append a legend for every reason code used
  bool locators{false};    // add a "locators:" line under each pair row (implies verbose)
  bool advise{false};      // "fix <code>: ..." lines under each pair row and remedies in the
                           // legend (implies verbose and explain)
  bool group{false};       // with verbose: the pairs of a row with an equal verdict and hosts
                           // under one line (#284); a pair with an error, a warning, a "!"
                           // code or a mark stays on its own, and comes first
  size_t group_max{5};     // group: the pairs listed under a group, "+N more" for the others
                           // (0 = all of them)
  bool summary{false};     // the summary line on top of the table (#285), and the bar of the
                           // shares under it when color is on; none for a view without topics
  bool compact{false};     // JSON: one line per document (JSON Lines), no indentation
  bool csv_no_header{false};   // CSV: rows only (the frames after the first of --watch --csv)
  bool color{false};       // ANSI colors for transports, warnings and marks
  size_t max_width{0};     // truncate table lines to this many visible columns (0 = never)
  size_t fit_width{0};     // a terminal (#445): the detailed table shows the transport and its
                           // problems, narrowed to this many columns (0, as with a pipe or
                           // --wide, keeps it whole; so does explain)
  const WatchDecorations * watch{nullptr};   // marks / ghosts / summary (nullptr = plain table)
  /// A line of the foot that says what --problems, --transport and --code left (#283),
  /// "filter: --problems: 3 of 57 pairs"; with it an empty table is not "no endpoints".
  std::string filter_note;
  /// --sort and --top (#283): the order of the rows inside their kind, and how many rows of
  /// the table are shown; "+52 more rows (raise --top)" in the foot counts the others. The
  /// rows of what is gone (--watch, diff) are not among them. The table only: the caller
  /// orders the topics of a JSON or CSV document.
  RowOrder order;
  /// --watch with a measured --sort key (#283): the rows of an earlier frame in their order,
  /// by the key a row keeps from frame to frame (TableParts::row_keys). The rows keep that order;
  /// a row that is not in it comes after them, in the order of the key. Empty: by the key.
  std::vector<std::string> held_rows;
  /// --matrix (#285): instead of the table, the pairs counted between the hosts, nodes or
  /// processes of their writers (rows) and readers (columns). Unset: the table. Both views
  /// give way to it; the caller does not combine it with the options of a view
  std::optional<MatrixAxis> matrix;
  /// matrix: the rows and the columns of nodes or processes shown, the busiest first, before
  /// "+N more" (0 = all of them); on a terminal (fit_width) columns give way further. Hosts
  /// are always shown whole
  size_t matrix_max{12};
  /// GUID-prefix host id -> label (hostname / "local"); missing => "host:<hex>"
  std::map<std::string, std::string> host_labels;
};

/// Label used for an endpoint in pair rows ("/node@host(pid)").
std::string endpoint_label(const Snapshot & snap, const Endpoint & e, const RenderOptions & opt);

/// The ghost row of a pair that disappeared, taken from the frame that still had it.
GhostPair ghost_pair(
  const Snapshot & previous, const TopicSummary & topic, const Pair & pair,
  const RenderOptions & opt);

/// "+2 pairs  -1 pair  ~1 changed" for the `changes:` line, or "none".
std::string changes_summary(const Changes & changes);

/// Marks, ghosts and summary for one comparison (`transport_viz diff`): every added and
/// changed pair marked, every removed pair a ghost taken from `before`.
WatchDecorations decorations_for(
  const Changes & changes, const Snapshot & before, const RenderOptions & opt);

/// Frame-to-frame highlight state for --watch. A frame is diff(), render, keep(): the
/// previous frame is kept by move, not rebuilt, since summarizing and applying the statistics
/// a second time cost as much as the rest of the frame on a large graph (#135).
struct WatchState
{
  static constexpr int kHoldFrames = 3;
  std::map<PairKey, PairState> last_rendered;
  Snapshot last_snapshot;
  bool have_previous{false};
  std::map<PairKey, int> mark_ttl;
  std::map<PairKey, int> ghost_ttl;
  WatchDecorations deco;

  /// Set `snap.changes` and the decorations from the previously kept frame.
  void diff(Snapshot & snap, const RenderOptions & ropt);

  /// Keep the rendered frame for the ghost rows of the next one. `snap` is moved from:
  /// TopicSummary points into Snapshot::endpoints, and a moved vector keeps its elements.
  void keep(Snapshot && snap);

private:
  std::map<PairKey, PairState> current_;
};

/// Drop the topics that carry no mark and no ghost (`--changes-only`).
void keep_changed_topics(Snapshot & snap, const WatchDecorations & deco);

/// Visible width of a string, ignoring ANSI escape sequences.
size_t visible_width(const std::string & s);

/// Cut a string to `width` visible columns (appending "…"); escapes are preserved and reset.
std::string truncate_visible(const std::string & s, size_t width);

/// A name or text from the network or a document as the text output shows it (#280): control
/// characters (C0, DEL, C1), Unicode bidirectional controls and line / paragraph separators in
/// a visible form ("\n", "\t", "\r", "\x1b", "\u0085", "\u202e"), each byte of invalid UTF-8
/// as "\xNN", and a backslash doubled. Any other UTF-8 is kept. Applied to values before they
/// are painted, never to finished lines: the tool's own colors stay.
std::string printable(const std::string & s);

/// The overflow with its node names and participant printable(), for overflow_text().
HostCounters::Overflow printable(const HostCounters::Overflow & overflow);

std::string host_label(const Snapshot & snap, const Endpoint & e, const RenderOptions & opt);
std::string host_label(
  const Snapshot & snap, const HostId & host_id, const std::string & host_name,
  const RenderOptions & opt);

/// Where the block of a topic, service or action starts in TableParts::body: at its row, or
/// at the heading of its kind when it is the first row under one (#286). It ends where the
/// next one starts, or at the blank line before the next heading.
struct RowAnchor
{
  size_t line;          // index into TableParts::body
  std::string key;      // the same from frame to frame
  bool gone;            // a ghost row of a topic that is gone
};

/// The table in the parts --watch lays out on a terminal, one element per terminal line. A
/// part brings the blank line before it along.
struct TableParts
{
  std::vector<std::string> head;     // the column header
  std::vector<std::string> body;     // the rows
  std::vector<std::string> foot;     // changes, statistics, shared memory, host, discovery
  std::vector<std::string> legend;   // --explain
  std::vector<RowAnchor> anchors;    // in the order of the body
  std::vector<size_t> marked;        // the lines of the body with a mark of --watch, ascending
  size_t summary{0};                 // the first lines of the head that are the summary (#285)
                                     // and the blank line under it
  std::vector<size_t> foot_kept;     // the lines of the foot that give way last, ascending:
                                     // the rows --top left out, what a filter hid (#283)
  /// The rows in their order, before --top, each by the key it keeps from frame to frame:
  /// what RenderOptions::held_rows takes. None for --matrix.
  std::vector<std::string> row_keys;

  /// All of it, as render_table() prints it.
  std::string text() const;
};

/// What the summary line says of a view (#285): the topics after the view filters.
struct ViewSummary
{
  struct TransportCount
  {
    Transport transport{Transport::None};
    size_t pairs{0};
    bool error{false};   // one of the pairs has an error: NONE is red then, as in the cells
  };
  size_t topics{0};      // as DoctorReport: the DDS topics, so a service is two
  size_t pairs{0};
  std::vector<TransportCount> transports;   // the most pairs first, NONE last; likely counts
  size_t errors{0};      // codes in use with that severity, as the first line of doctor
  size_t warnings{0};
  size_t hosts{0};       // of the endpoints of the topics, by the label of the pair rows
  size_t nodes{0};       // by name; an endpoint without one by the node of its participant,
                         // else by the participant (as the web viewer)
};

ViewSummary view_summary(const Snapshot & snap, const RenderOptions & opt);

/// "42 topics, 310 pairs: SHM 190, UDPv4 96, NONE 12 | 2 errors, 1 warning | 3 hosts, 18
/// nodes", and with opt.color a second line, the bar of the shares: "SHM ██████  UDPv4 ███",
/// a block per 1/40 of the pairs and at least one per transport. Cut to opt.max_width; wider
/// than opt.fit_width without it, broken into lines at the " | ".
std::vector<std::string> summary_lines(const ViewSummary & summary, const RenderOptions & opt);

TableParts render_table_parts(const Snapshot & snap, const RenderOptions & opt);
std::string render_table(const Snapshot & snap, const RenderOptions & opt);
std::string render_json(const Snapshot & snap, const RenderOptions & opt);
/// One row per pair (#83): RFC 4180 quoting, LF line ends, an empty cell for a null value.
std::string render_csv(const Snapshot & snap, const RenderOptions & opt);

/// `transport_viz doctor` (#247): a summary line, then one entry per error or warning code
/// (at most `top` of them, the rest counted), one line for the info codes, and a hint when
/// the run was not measured (--stats).
std::string render_doctor(const DoctorReport & report, size_t top, bool color);
/// The same report as a standalone document (doctor_version 1): every problem, info
/// included, whatever --top says.
std::string render_doctor_json(const DoctorReport & report);

/// `transport_viz check` (#249): a summary line, then one line per violation (rule,
/// selector, topic, writer -> reader, what was expected and what was found).
std::string render_check(const CheckReport & report, bool color);
/// The same report as a standalone document (check_version 1).
std::string render_check_json(const CheckReport & report);

/// `transport_viz advise` (#248): a summary line, the actions numbered (kind and codes,
/// topics, nodes, the artifact, how to apply it, the caveat), then the codes that stay prose.
std::string render_advice(const Advice & advice, bool color);
/// The same as a standalone document (advise_version 1).
std::string render_advice_json(const Advice & advice);
/// --kind: the artifacts of one kind and nothing else, to redirect into a file. One of
/// several alternatives is usable, the others are commented out. Throws std::runtime_error
/// for --kind xml when there are two different profiles files: Fast DDS reads one.
std::string render_advice_kind(const Advice & advice, AdviceKind kind);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__RENDER_HPP_

// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <cstdio>
#include <deque>
#include <string>
#include <vector>

#include "fastdds_transport_viz/advice.hpp"
#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/matrix.hpp"
#include "fastdds_transport_viz/render.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{

const char kWarning[] = "writer-no-shm-locator";
const char kError[] = "no-common-transport";

/// "01.0f.00.00.<process>.<participant>": an eProsima prefix of one host.
std::string prefix(const std::string & process, const std::string & participant = "00.00.00.00")
{
  return "01.0f.00.00." + process + "." + participant;
}

/// A snapshot built by hand; the endpoints live as long as the fixture.
class MatrixTest : public ::testing::Test
{
protected:
  const Endpoint * endpoint(
    const std::string & node, const std::string & host, const std::string & participant,
    bool writer, const std::string & pid = "")
  {
    endpoints_.emplace_back();
    auto & e = endpoints_.back();
    e.node_name = node;
    e.host_name = host;
    e.participant_guid_prefix = participant;
    for (size_t i = 0; i < 2 && participant.size() >= 5; ++i) {
      e.guid_bytes[i] = static_cast<uint8_t>(std::stoi(participant.substr(i * 3, 2), nullptr, 16));
    }
    e.process = pid;
    e.is_writer = writer;
    return &e;
  }

  TopicSummary & topic()
  {
    snap.topics.emplace_back();
    return snap.topics.back();
  }

  Pair & pair(
    TopicSummary & t, const Endpoint * writer, const Endpoint * reader,
    Transport transport = Transport::SHM, const std::vector<std::string> & reasons = {})
  {
    t.writers.push_back(writer);
    t.readers.push_back(reader);
    Pair p;
    p.writer = writer;
    p.reader = reader;
    p.verdict.transport = transport;
    p.verdict.reasons = reasons;
    t.pairs.push_back(p);
    return t.pairs.back();
  }

  Snapshot snap;
  RenderOptions opt;

private:
  std::deque<Endpoint> endpoints_;
};

TEST_F(MatrixTest, AxisNames)
{
  EXPECT_EQ(matrix_axis_from_string("host"), MatrixAxis::Host);
  EXPECT_EQ(matrix_axis_from_string("node"), MatrixAxis::Node);
  EXPECT_EQ(matrix_axis_from_string("process"), MatrixAxis::Process);
  EXPECT_FALSE(matrix_axis_from_string("topic"));
  EXPECT_FALSE(matrix_axis_from_string("Host"));
  EXPECT_EQ(to_string(MatrixAxis::Process), "process");
}

TEST_F(MatrixTest, CellCountsTheTransportsTheMostFirstAndNoneLast)
{
  ASSERT_EQ(severity(kWarning), Severity::Warning);
  ASSERT_EQ(severity(kError), Severity::Error);
  const auto * w = endpoint("/a", "h", prefix("01.00.00.00"), true);
  const auto * r = endpoint("/b", "h", prefix("02.00.00.00"), false);
  auto & t = topic();
  pair(t, w, r, Transport::UDPv4);
  pair(t, w, r, Transport::None, {kError});
  pair(t, w, r, Transport::SHM);
  pair(t, w, r, Transport::SHM, {kWarning});
  pair(t, w, r, Transport::SHM);
  const auto m = build_matrix(snap, opt, MatrixAxis::Node, std::nullopt, std::nullopt);
  ASSERT_EQ(m.rows, std::vector<std::string>({"/a"}));
  ASSERT_EQ(m.columns, std::vector<std::string>({"/b"}));
  EXPECT_EQ(m.pairs, 5u);
  const auto & cell = m.cells[0][0];
  EXPECT_EQ(cell.pairs, 5u);
  EXPECT_EQ(matrix_cell_text(cell, false, false), "SHM 3!, UDPv4 1, NONE 1!");
  // the '!' red for an error, yellow for a warning
  const std::string colored = matrix_cell_text(cell, false, true);
  EXPECT_NE(colored.find("3\033[33m!\033[0m"), std::string::npos) << colored;
  EXPECT_NE(colored.find("1\033[31m!\033[0m"), std::string::npos) << colored;
  EXPECT_EQ(matrix_cell_text(MatrixCell{}, false, false), "-");
}

TEST_F(MatrixTest, CellAddsTheLossOfEachPairOfParticipantsOnce)
{
  const auto * w1 = endpoint("/a", "h", prefix("01.00.00.00"), true);
  const auto * w2 = endpoint("/a", "h", prefix("01.00.00.00", "01.00.00.00"), true);
  const auto * r = endpoint("/b", "h", prefix("02.00.00.00"), false);
  auto & t = topic();
  pair(t, w1, r);
  pair(t, w1, r);
  pair(t, w2, r);
  for (auto & p : t.pairs) {
    p.measured.reliability.available = true;
    p.measured.reliability.lost_available = true;
  }
  t.pairs[0].measured.reliability.lost_packets = 3;   // RTPS_LOST of w1's participant,
  t.pairs[1].measured.reliability.lost_packets = 3;   // which both of its pairs carry
  t.pairs[2].measured.reliability.lost_packets = 2;
  const auto m = build_matrix(snap, opt, MatrixAxis::Node, std::nullopt, std::nullopt);
  EXPECT_EQ(m.cells[0][0].lost, 5u);
  EXPECT_EQ(matrix_cell_text(m.cells[0][0], true, false), "SHM 3, 5 lost");
  EXPECT_EQ(matrix_cell_text(m.cells[0][0], false, false), "SHM 3");   // without --stats
}

TEST_F(MatrixTest, RowsAreWritersAndColumnsReadersTheBusiestFirst)
{
  const auto * a = endpoint("/a", "h", prefix("01.00.00.00"), true);
  const auto * b = endpoint("/b", "h", prefix("02.00.00.00"), true);
  const auto * c = endpoint("/c", "h", prefix("03.00.00.00"), false);
  const auto * d = endpoint("/d", "h", prefix("04.00.00.00"), false);
  auto & t = topic();
  pair(t, a, c);
  pair(t, b, c);
  pair(t, b, d, Transport::UDPv4);
  const auto m = build_matrix(snap, opt, MatrixAxis::Node, std::nullopt, std::nullopt);
  EXPECT_EQ(m.rows, std::vector<std::string>({"/b", "/a"}));
  EXPECT_EQ(m.row_pairs, std::vector<size_t>({2, 1}));
  EXPECT_EQ(m.columns, std::vector<std::string>({"/c", "/d"}));
  EXPECT_EQ(matrix_cell_text(m.cells[0][1], false, false), "UDPv4 1");
  EXPECT_EQ(matrix_cell_text(m.cells[1][1], false, false), "-");
  // the host matrix: one host, every pair in its one cell
  const auto hosts = build_matrix(snap, opt, MatrixAxis::Host, std::nullopt, std::nullopt);
  EXPECT_EQ(hosts.rows, std::vector<std::string>({"h"}));
  EXPECT_EQ(matrix_cell_text(hosts.cells[0][0], false, false), "SHM 2, UDPv4 1");
}

TEST_F(MatrixTest, TheOthersFoldIntoOneRowAndColumn)
{
  // 14 writers, writer i with i + 1 pairs to reader i
  auto & t = topic();
  for (int i = 0; i < 14; ++i) {
    char id[16];
    std::snprintf(id, sizeof(id), "%02x.00.00.00", i + 1);
    const auto * w = endpoint("/w" + std::to_string(i), "h", prefix(id), true);
    const auto * r = endpoint("/r" + std::to_string(i), "h", prefix(id, "01.00.00.00"), false);
    for (int k = 0; k <= i; ++k) {
      pair(t, w, r, i == 0 ? Transport::UDPv4 : Transport::SHM);
    }
  }
  const auto m = build_matrix(snap, opt, MatrixAxis::Node, 12, 3);
  ASSERT_EQ(m.rows.size(), 13u);
  EXPECT_EQ(m.rows.front(), "/w13");
  EXPECT_EQ(m.rows[11], "/w2");
  EXPECT_EQ(m.rows.back(), "+2 more");
  EXPECT_EQ(m.folded_rows, 2u);
  EXPECT_EQ(m.row_pairs.back(), 3u);   // /w1 with 2, /w0 with 1
  ASSERT_EQ(m.columns, std::vector<std::string>({"/r13", "/r12", "/r11", "+11 more"}));
  EXPECT_EQ(m.folded_columns, 11u);
  // the folded row meets the folded column with what /w1 and /w0 sent /r1 and /r0
  EXPECT_EQ(matrix_cell_text(m.cells.back().back(), false, false), "SHM 2, UDPv4 1");
  EXPECT_EQ(matrix_cell_text(m.cells.back()[0], false, false), "-");
  EXPECT_EQ(m.pairs, 105u);
  // nothing folds when everything fits the limit
  const auto all = build_matrix(snap, opt, MatrixAxis::Node, std::nullopt, std::nullopt);
  EXPECT_EQ(all.rows.size(), 14u);
  EXPECT_EQ(all.folded_rows, 0u);
}

TEST_F(MatrixTest, OneEntityOverTheLimitIsShownNotFolded)
{
  // "+1 more" is as wide as the entity it stands for (#359)
  auto & t = topic();
  for (int i = 0; i < 13; ++i) {
    char id[16];
    std::snprintf(id, sizeof(id), "%02x.00.00.00", i + 1);
    const auto * w = endpoint("/w" + std::to_string(i), "h", prefix(id), true);
    const auto * r = endpoint("/r" + std::to_string(i), "h", prefix(id, "01.00.00.00"), false);
    for (int k = 0; k <= i; ++k) {
      pair(t, w, r);
    }
  }
  const auto m = build_matrix(snap, opt, MatrixAxis::Node, 12, 12);
  ASSERT_EQ(m.rows.size(), 13u);
  EXPECT_EQ(m.rows.back(), "/w0");
  EXPECT_EQ(m.row_pairs.back(), 1u);
  EXPECT_EQ(m.folded_rows, 0u);
  ASSERT_EQ(m.columns.size(), 13u);
  EXPECT_EQ(m.columns.back(), "/r0");
  EXPECT_EQ(m.folded_columns, 0u);
  // two over the limit fold
  const auto two = build_matrix(snap, opt, MatrixAxis::Node, 11, 11);
  ASSERT_EQ(two.rows.size(), 12u);
  EXPECT_EQ(two.rows.back(), "+2 more");
  EXPECT_EQ(two.folded_rows, 2u);
  EXPECT_EQ(two.columns.back(), "+2 more");
  // the table says nothing of "+N more" then
  opt.matrix = MatrixAxis::Node;
  const auto table = render_table(snap, opt);
  EXPECT_NE(table.find("/r0"), std::string::npos);
  EXPECT_EQ(table.find("more"), std::string::npos);
}

TEST_F(MatrixTest, AnEmptyGuidPrefixIsAQuestionMark)
{
  // a malformed document (#359): not "participant " nor "local()"
  const auto * w = endpoint("", "", "", true);
  const auto * r = endpoint("/reader", "h", prefix("02.00.00.00"), false);
  auto & t = topic();
  pair(t, w, r);
  EXPECT_EQ(node_identity(*w, participant_nodes(snap)), "participant ?");
  EXPECT_EQ(process_labels(snap, opt).at(process_key(*w)), "local(?)");
  const auto nodes = build_matrix(snap, opt, MatrixAxis::Node, std::nullopt, std::nullopt);
  EXPECT_EQ(nodes.rows, std::vector<std::string>({"participant ?"}));
  const auto processes =
    build_matrix(snap, opt, MatrixAxis::Process, std::nullopt, std::nullopt);
  EXPECT_EQ(processes.rows, std::vector<std::string>({"local(?)"}));
  EXPECT_EQ(processes.columns, std::vector<std::string>({"h(02.00.00.00)"}));
  // with a pid the process has a label of its own
  const auto * p = endpoint("", "h", "", true, "199");
  snap.topics.clear();
  pair(topic(), p, r);
  EXPECT_EQ(process_labels(snap, opt).at(process_key(*p)), "h(199)");
}

TEST_F(MatrixTest, ProcessIsTheProcessPartOfTheGuidPrefixOrItsPid)
{
  // two participants of one process (bytes 0 to 7 equal), one of a process with a pid
  const auto * a1 = endpoint("/a1", "h", prefix("c7.00.27.5b"), true);
  const auto * a2 = endpoint("/a2", "h", prefix("c7.00.27.5b", "01.00.00.00"), false);
  const auto * b = endpoint("/b", "h", prefix("c8.00.00.01"), false, "199");
  // another vendor: the whole prefix
  const auto * c = endpoint("/c", "", "0a.0b.0c.0d.0b.00.00.00.00.00.00.00", false);
  EXPECT_EQ(process_key(*a1), process_key(*a2));
  EXPECT_NE(process_key(*a1), process_key(*b));
  EXPECT_EQ(process_key(*c), "0a.0b.0c.0d.0b.00.00.00.00.00.00.00");
  auto & t = topic();
  pair(t, a1, a2);
  pair(t, a1, b);
  pair(t, a1, c, Transport::UDPv4);
  const auto m = build_matrix(snap, opt, MatrixAxis::Process, std::nullopt, std::nullopt);
  EXPECT_EQ(m.rows, std::vector<std::string>({"h(c7.00.27.5b)"}));
  EXPECT_EQ(
    m.columns, std::vector<std::string>(
      {"h(199)", "h(c7.00.27.5b)", "local(0a.0b.0c.0d.0b.00.00.00.00.00.00.00)"}));
}

TEST_F(MatrixTest, OnePidOfTwoProcessesOfAHostFallsBackToThePrefix)
{
  // two containers of one host, each with its pid 26
  const auto * a = endpoint("/a", "h", prefix("01.00.00.1a"), true, "26");
  const auto * b = endpoint("/b", "h", prefix("02.00.00.1a"), false, "26");
  const auto * c = endpoint("/c", "g", prefix("03.00.00.1a"), false, "26");
  auto & t = topic();
  pair(t, a, b);
  pair(t, a, c);
  const auto labels = process_labels(snap, opt);
  EXPECT_EQ(labels.at(process_key(*a)), "h(01.00.00.1a)");
  EXPECT_EQ(labels.at(process_key(*b)), "h(02.00.00.1a)");
  EXPECT_EQ(labels.at(process_key(*c)), "g(26)");   // alone on its host
}

TEST_F(MatrixTest, OnePrefixPartOfTwoProcessesOfAHostFallsBackToTheProcessKey)
{
  // the same pid and process part, another host id (bytes 2 and 3): still two processes
  const auto * a = endpoint("/a", "h", "01.0f.00.01.c7.00.27.5b.00.00.00.00", true, "26");
  const auto * b = endpoint("/b", "h", "01.0f.00.02.c7.00.27.5b.00.00.00.00", false, "26");
  auto & t = topic();
  pair(t, a, b);
  const auto labels = process_labels(snap, opt);
  EXPECT_EQ(labels.at(process_key(*a)), "h(" + process_key(*a) + ")");
  EXPECT_EQ(labels.at(process_key(*b)), "h(" + process_key(*b) + ")");
  EXPECT_NE(labels.at(process_key(*a)), labels.at(process_key(*b)));
  const auto m = build_matrix(snap, opt, MatrixAxis::Process, std::nullopt, std::nullopt);
  EXPECT_EQ(m.rows.size() + m.columns.size(), 2u);
  EXPECT_NE(m.rows, m.columns);
}

TEST_F(MatrixTest, APartFromACollisionDoesNotTakeThePartOfAProcessWithoutAPid)
{
  // a has no pid, so it is h(part) already; b's pid collides with c's, so b falls back to the
  // same h(part)
  const auto * a = endpoint("/a", "h", "01.0f.00.01.c7.00.27.5b.00.00.00.00", true, "");
  const auto * b = endpoint("/b", "h", "01.0f.00.02.c7.00.27.5b.00.00.00.00", false, "26");
  const auto * c = endpoint("/c", "h", prefix("11.22.33.44"), false, "26");
  auto & t = topic();
  pair(t, a, b);
  pair(t, a, c);
  const auto labels = process_labels(snap, opt);
  EXPECT_EQ(labels.at(process_key(*a)), "h(" + process_key(*a) + ")");
  EXPECT_EQ(labels.at(process_key(*b)), "h(" + process_key(*b) + ")");
  EXPECT_EQ(labels.at(process_key(*c)), "h(11.22.33.44)");
}

TEST_F(MatrixTest, NodeIsTheNodeOfTheParticipantWithoutOne)
{
  const auto * named = endpoint("/talker", "h", prefix("01.00.00.00"), true);
  const auto * unnamed = endpoint("", "h", prefix("01.00.00.00"), true);
  const auto * alone = endpoint("", "h", prefix("02.00.00.00"), false);
  auto & t = topic();
  pair(t, named, alone);
  pair(t, unnamed, alone);
  const auto nodes = participant_nodes(snap);
  EXPECT_EQ(node_identity(*unnamed, nodes), "/talker");
  EXPECT_EQ(node_identity(*alone, nodes), "participant " + prefix("02.00.00.00"));
  const auto m = build_matrix(snap, opt, MatrixAxis::Node, std::nullopt, std::nullopt);
  EXPECT_EQ(m.rows, std::vector<std::string>({"/talker"}));
  EXPECT_EQ(m.row_pairs, std::vector<size_t>({2}));
}

TEST_F(MatrixTest, TableIsTheMatrixWithTheColumnsThatFitATerminal)
{
  auto & t = topic();
  const auto * w = endpoint("/writer", "h", prefix("01.00.00.00"), true);
  for (int i = 0; i < 4; ++i) {
    const std::string participant = "0" + std::to_string(i) + ".00.00.00";
    const auto * r =
      endpoint("/reader_" + std::to_string(i), "h", prefix("02.00.00.00", participant), false);
    for (int k = 0; k <= i; ++k) {
      pair(t, w, r);
    }
  }
  opt.matrix = MatrixAxis::Node;
  const auto whole = render_table(snap, opt);
  EXPECT_EQ(
    whole,
    "from \\ to  /reader_3  /reader_2  /reader_1  /reader_0\n"
    "/writer    SHM 4      SHM 3      SHM 2      SHM 1\n");
  opt.fit_width = 40;
  const auto fitted = render_table(snap, opt);
  EXPECT_EQ(
    fitted,
    "from \\ to  /reader_3  /reader_2  +2 more\n"
    "/writer    SHM 4      SHM 3      SHM 3\n"
    "\n"
    "+N more: the nodes with the fewest pairs (--matrix-all shows them all)\n");
  // on a terminal one column alone gives way, "+1 more" being narrower than its name (#359)
  opt.fit_width = 52;
  EXPECT_EQ(
    render_table(snap, opt),
    "from \\ to  /reader_3  /reader_2  /reader_1  +1 more\n"
    "/writer    SHM 4      SHM 3      SHM 2      SHM 1\n"
    "\n"
    "+N more: the nodes with the fewest pairs (--matrix-all shows them all)\n");
  opt.fit_width = 54;
  EXPECT_EQ(render_table(snap, opt), whole);
  // the one over --matrix's limit is shown (#359)
  opt.fit_width = 0;
  opt.matrix_max = 3;
  EXPECT_EQ(render_table(snap, opt), whole);
  opt.matrix_max = 2;
  EXPECT_EQ(render_table(snap, opt), fitted);
  opt.fit_width = 40;
  // hosts are never folded, nor with --matrix-all
  opt.matrix_max = 0;
  EXPECT_EQ(render_table(snap, opt), whole);
  opt.matrix = MatrixAxis::Host;
  opt.matrix_max = 12;
  EXPECT_EQ(render_table(snap, opt), "from \\ to  h\nh          SHM 10\n");
}

TEST_F(MatrixTest, FootSaysWhyTheMatrixIsEmpty)
{
  opt.matrix = MatrixAxis::Host;
  opt.live = false;
  EXPECT_EQ(render_table(snap, opt), "(no endpoints discovered in domain 0)\n");
  auto & t = topic();
  t.writers.push_back(endpoint("/a", "h", prefix("01.00.00.00"), true));
  EXPECT_EQ(render_table(snap, opt), "(no writer -> reader pairs)\n");
  opt.filter_note = "filter: --problems: 0 of 3 pairs";
  EXPECT_EQ(render_table(snap, opt), "filter: --problems: 0 of 3 pairs\n");
}

}  // namespace

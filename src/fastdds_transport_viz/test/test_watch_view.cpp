// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/render.hpp"
#include "fastdds_transport_viz/row_sort.hpp"
#include "fastdds_transport_viz/watch_view.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{
/// One parsed key: what it is, and how many bytes it took.
std::pair<Key, size_t> parsed(const std::string & buf)
{
  size_t consumed = 99;
  const auto e = parse_key(buf, consumed);
  return {e.key, consumed};
}

std::pair<Key, size_t> is(Key key, size_t consumed) {return {key, consumed};}

KeyEvent ch(char c) {return {Key::Char, c};}

/// `topics` topics of `lines` body lines each, a foot of three lines (a blank one first).
TableParts table(size_t topics, size_t lines = 1, const std::string & prefix = "/t")
{
  TableParts p;
  p.head = {"HEAD"};
  for (size_t i = 0; i < topics; ++i) {
    const std::string key = prefix + std::to_string(i);
    p.anchors.push_back({p.body.size(), key, false});
    p.body.push_back(key);
    for (size_t j = 1; j < lines; ++j) {
      p.body.push_back("  " + key + " pair " + std::to_string(j));
    }
  }
  p.foot = {"", "changes: none", "shared memory: ok"};
  return p;
}

std::vector<std::string> frame(
  const TableParts & p, const Viewport & v, size_t rows, size_t cols = 0)
{
  return compose("TITLE", p, "KEYS", v, rows, cols);
}

/// The position line of a frame.
std::string position(const std::vector<std::string> & lines)
{
  for (const auto & l : lines) {
    if (l.rfind("rows ", 0) == 0) {return l;}
  }
  return "";
}

size_t index_of(const std::vector<std::string> & lines, const std::string & line)
{
  return static_cast<size_t>(std::find(lines.begin(), lines.end(), line) - lines.begin());
}
}  // namespace

TEST(ParseKey, PlainCharacters)
{
  size_t consumed = 0;
  const auto e = parse_key("jk", consumed);
  EXPECT_EQ(e.key, Key::Char);
  EXPECT_EQ(e.ch, 'j');
  EXPECT_EQ(consumed, 1u);
  EXPECT_EQ(parsed("\x03"), is(Key::Char, 1));
  EXPECT_EQ(parsed(""), is(Key::None, 0));
}

TEST(ParseKey, ArrowsAndPagesOfCsiAndSs3)
{
  EXPECT_EQ(parsed("\033[A"), is(Key::Up, 3));
  EXPECT_EQ(parsed("\033[B"), is(Key::Down, 3));
  EXPECT_EQ(parsed("\033OA"), is(Key::Up, 3));
  EXPECT_EQ(parsed("\033OB"), is(Key::Down, 3));
  EXPECT_EQ(parsed("\033[H"), is(Key::Home, 3));
  EXPECT_EQ(parsed("\033[F"), is(Key::End, 3));
  EXPECT_EQ(parsed("\033OH"), is(Key::Home, 3));
  EXPECT_EQ(parsed("\033OF"), is(Key::End, 3));
  EXPECT_EQ(parsed("\033[5~"), is(Key::PageUp, 4));
  EXPECT_EQ(parsed("\033[6~"), is(Key::PageDown, 4));
  EXPECT_EQ(parsed("\033[1~"), is(Key::Home, 4));
  EXPECT_EQ(parsed("\033[7~"), is(Key::Home, 4));
  EXPECT_EQ(parsed("\033[4~"), is(Key::End, 4));
  EXPECT_EQ(parsed("\033[8~"), is(Key::End, 4));
  EXPECT_EQ(parsed("\033[Aq"), is(Key::Up, 3));   // the next key is left
}

TEST(ParseKey, UnknownSequencesAreSwallowed)   // their letters are keys of --watch
{
  EXPECT_EQ(parsed("\033[C"), is(Key::Other, 3));
  EXPECT_EQ(parsed("\033[3~"), is(Key::Other, 4));
  EXPECT_EQ(parsed("\033[1;5A"), is(Key::Other, 6));
  EXPECT_EQ(parsed("\033OP"), is(Key::Other, 3));       // F1
  EXPECT_EQ(parsed("\033[[A"), is(Key::Other, 4));      // F1 of the Linux console
  EXPECT_EQ(parsed("\033[200~a"), is(Key::Other, 6));
}

TEST(ParseKey, EscAndAKeyAtOnceAreTwoKeys)   // #366: not Alt and that key, swallowed
{
  EXPECT_EQ(parsed("\033q"), is(Key::Escape, 1));
  EXPECT_EQ(parsed("\033/"), is(Key::Escape, 1));
  EXPECT_EQ(parsed("\033\r"), is(Key::Escape, 1));
  EXPECT_EQ(parsed("q"), is(Key::Char, 1));
}

TEST(ParseKey, IncompleteSequencesWait)
{
  EXPECT_EQ(parsed("\033"), is(Key::None, 0));
  EXPECT_EQ(parsed("\033["), is(Key::None, 0));
  EXPECT_EQ(parsed("\033[["), is(Key::None, 0));
  EXPECT_EQ(parsed("\033[1;"), is(Key::None, 0));
  EXPECT_EQ(parsed("\033O"), is(Key::None, 0));
  // ... but not for ever: the key after it counts
  EXPECT_EQ(parsed("\033\x03"), is(Key::Escape, 1));      // Esc, then Ctrl-C
  EXPECT_EQ(parsed("\033\033[A"), is(Key::Escape, 1));
  EXPECT_EQ(parsed("\033[1\x03"), is(Key::Other, 3));
}

TEST(Compose, WhatFitsIsTheWholeFrame)
{
  auto p = table(3);
  p.legend = {"", "Legend: x"};
  const std::vector<std::string> whole = {
    "TITLE", "", "HEAD", "/t0", "/t1", "/t2", "", "changes: none", "shared memory: ok", "",
    "Legend: x", "", "KEYS"};
  EXPECT_EQ(frame(p, Viewport{}, 13), whole);   // exactly full
  EXPECT_EQ(frame(p, Viewport{}, 50), whole);
  EXPECT_EQ(frame(p, Viewport{}, 0), whole);    // no size known: no limit
  EXPECT_NE(frame(p, Viewport{}, 12), whole);
}

TEST(Compose, TitleHeaderAndFootStay)
{
  const auto p = table(108);
  Viewport v;
  v.top = 11;
  const std::vector<std::string> lines = frame(p, v, 12);
  const std::vector<std::string> expected = {
    "TITLE", "HEAD", "/t11", "/t12", "/t13", "/t14", "/t15", "", "changes: none",
    "shared memory: ok", "rows 12-16 of 108", "KEYS"};
  EXPECT_EQ(lines, expected);
  for (size_t rows = 1; rows < 120; ++rows) {
    EXPECT_LE(frame(p, v, rows).size(), rows);
  }
}

TEST(Compose, TheBlankLineUnderTheSummaryGivesWayFirst)   // #285
{
  auto p = table(3);
  p.head = {"SUMMARY", "BAR", "", "HEAD"};
  p.summary = 3;
  const std::vector<std::string> whole = {
    "TITLE", "", "SUMMARY", "BAR", "", "HEAD", "/t0", "/t1", "/t2", "", "changes: none",
    "shared memory: ok", "", "KEYS"};
  EXPECT_EQ(frame(p, Viewport{}, 14), whole);
  // one line short: the blank lines of the title and of the summary, and a position line
  const std::vector<std::string> tight = {
    "TITLE", "SUMMARY", "BAR", "HEAD", "/t0", "/t1", "/t2", "", "changes: none",
    "shared memory: ok", "rows 1-3 of 3", "KEYS"};
  EXPECT_EQ(frame(p, Viewport{}, 13), tight);
  // the foot gives way before the summary
  const std::vector<std::string> no_foot = {
    "TITLE", "SUMMARY", "BAR", "HEAD", "/t0", "/t1", "/t2", "rows 1-3 of 3", "KEYS"};
  EXPECT_EQ(frame(p, Viewport{}, 9), no_foot);
  // then the summary, before the key line and the column header
  const std::vector<std::string> no_summary = {
    "TITLE", "HEAD", "/t0", "/t1", "/t2", "rows 1-3 of 3", "KEYS"};
  EXPECT_EQ(frame(p, Viewport{}, 8), no_summary);
  EXPECT_EQ(frame(p, Viewport{}, 7), no_summary);
  const std::vector<std::string> no_keys = {"TITLE", "HEAD", "/t0", "/t1", "/t2", "rows 1-3 of 3"};
  EXPECT_EQ(frame(p, Viewport{}, 6), no_keys);
  for (size_t rows = 1; rows < 20; ++rows) {
    EXPECT_LE(frame(p, Viewport{}, rows).size(), rows);
  }
}

TEST(Compose, ChangesOutsideTheView)
{
  auto p = table(20, 2);
  p.marked = {0, 2, 6, 7, 13, 38};    // 7: a pair line of the block of line 6
  Viewport v;
  v.top = 7;
  EXPECT_EQ(position(frame(p, v, 12)), "rows 8-12 of 40   changed outside: 3 above, 2 below");
  v.top = 8;
  EXPECT_EQ(position(frame(p, v, 12)), "rows 9-13 of 40   changed outside: 4 above, 2 below");
}

TEST(Compose, TheLegendScrollsWithTheRows)
{
  auto p = table(10);
  p.legend = {"", "Reason codes:", "Legend: x"};
  Viewport v;
  ASSERT_TRUE(scroll(v, ch('G'), p, 12));
  const auto lines = frame(p, v, 12);
  EXPECT_EQ(position(lines), "rows 9-13 of 13");
  const std::vector<std::string> region(lines.begin() + 2, lines.begin() + 7);
  EXPECT_EQ(
    region, (std::vector<std::string>{"/t8", "/t9", "", "Reason codes:", "Legend: x"}));
}

TEST(Compose, TheFootGivesWayToThreeRows)
{
  auto p = table(50);
  p.foot = {"", "a", "", "b", "c", "d"};
  // 11 lines: 4 fixed, 3 rows, 4 for the foot, which fits without its blank lines
  EXPECT_EQ(
    frame(p, Viewport{}, 11), (std::vector<std::string>{
    "TITLE", "HEAD", "/t0", "/t1", "/t2", "a", "b", "c", "d", "rows 1-3 of 50", "KEYS"}));
  EXPECT_EQ(
    frame(p, Viewport{}, 10), (std::vector<std::string>{
    "TITLE", "HEAD", "/t0", "/t1", "/t2", "a", "b", "… +2 lines", "rows 1-3 of 50",
    "KEYS"}));
  EXPECT_EQ(
    frame(p, Viewport{}, 7), (std::vector<std::string>{
    "TITLE", "HEAD", "/t0", "/t1", "/t2", "rows 1-3 of 50", "KEYS"}));
}

TEST(Compose, TinyTerminals)
{
  const auto p = table(50);
  EXPECT_EQ(
    frame(p, Viewport{}, 6), (std::vector<std::string>{
    "TITLE", "HEAD", "/t0", "/t1", "/t2", "rows 1-3 of 50"}));
  EXPECT_EQ(
    frame(p, Viewport{}, 5), (std::vector<std::string>{
    "TITLE", "/t0", "/t1", "/t2", "rows 1-3 of 50"}));
  EXPECT_EQ(
    frame(p, Viewport{}, 3), (std::vector<std::string>{"TITLE", "/t0", "rows 1-1 of 50"}));
  EXPECT_EQ(frame(p, Viewport{}, 2), (std::vector<std::string>{"/t0", "rows 1-1 of 50"}));
  EXPECT_EQ(frame(p, Viewport{}, 1), (std::vector<std::string>{"/t0"}));
}

TEST(Compose, NoRowsAtAll)
{
  TableParts p;
  p.head = {"HEAD"};
  p.foot = {"", "a", "b", "c", "d", "(no endpoints discovered in domain 0)"};
  Viewport v;
  EXPECT_TRUE(scroll(v, ch('G'), p, 8));
  reanchor(v, p, 8);
  EXPECT_EQ(v.top, 0u);
  EXPECT_EQ(position(frame(p, v, 8)), "rows 0-0 of 0");
  EXPECT_LE(frame(p, v, 8).size(), 8u);
}

TEST(Compose, EveryLineIsCutToTheWidth)
{
  auto p = table(50);
  p.body[0] = truncate_visible("\033[32m/µ-topic-with-a-long-name\033[0m", 10);
  for (size_t rows : {0u, 5u, 12u}) {
    for (const auto & l : compose(
        "a title that is too long", p, " the keys, too many", Viewport{}, rows, 10))
    {
      EXPECT_LE(visible_width(l), 10u) << l;
    }
  }
  Viewport v;
  v.help = true;
  for (const auto & l : frame(p, v, 30, 10)) {
    EXPECT_LE(visible_width(l), 10u) << l;
  }
}

TEST(Compose, Help)
{
  const auto p = table(50);
  Viewport v;
  v.help = true;
  const auto lines = frame(p, v, 24, 80);
  EXPECT_LE(lines.size(), 24u);
  EXPECT_EQ(lines.front(), "TITLE");
  EXPECT_EQ(lines.back(), " any key closes this help");
  std::string all;
  for (const auto & l : lines) {
    all += l + "\n";
    EXPECT_EQ(l.find("…"), std::string::npos) << l;   // 80 columns are enough
  }
  for (const char * word : {"q ", "p ", "v ", "e ", "a ", "l ", "f ", "j", "k", "Space", "PgDn",
      "PgUp", "Home", "End", "?", "+ ", "~ ", "- "})
  {
    EXPECT_NE(all.find(word), std::string::npos) << word;
  }
  EXPECT_EQ(all.find("/t0"), std::string::npos);
  for (size_t rows = 1; rows < 30; ++rows) {
    EXPECT_LE(frame(p, v, rows).size(), rows);
  }
  EXPECT_EQ(frame(p, v, 6).back().rfind("… +", 0), 0u);
  const std::vector<std::string> keys_of_283 = {
    "  /                   topics by a regex (--topic): Enter applies, Esc cancels",
    "  w                   only the pairs with a problem (--problems), or all",
    "  s                   sort: name, transport, latency, hz, loss, bytes, severity"};
  for (const auto & line : keys_of_283) {
    EXPECT_NE(index_of(lines, line), lines.size()) << line;
  }
}

TEST(Compose, TheHelpOfTheMatrixHasItsKeysOnly)   // #359
{
  const auto p = table(50);
  Viewport v;
  v.help = true;
  v.matrix = true;
  const auto lines = frame(p, v, 24, 80);
  EXPECT_EQ(lines.back(), " any key closes this help");
  std::string keys;
  for (const auto & l : lines) {
    if (l.size() > 3 && l.rfind("  ", 0) == 0 && l[3] == ' ') {keys += l[2];}
    EXPECT_EQ(l.find("Marks"), std::string::npos) << l;
  }
  EXPECT_EQ(keys, "qpa/w?");
  EXPECT_NE(index_of(lines, "  Down j, Up k        one line down, up"), lines.size());
}

TEST(Compose, TheRowsLeftOutAndTheFilterGiveWayLast)   // #283
{
  auto p = table(50);
  p.foot = {"", "changes: none", "+2 more rows (raise --top)", "filter: --problems: 1 of 3 pairs",
    "", "shared memory: ok"};
  p.foot_kept = {2, 3};
  // 4 fixed lines and 3 rows: what is left is the foot's
  EXPECT_EQ(
    frame(p, Viewport{}, 11), (std::vector<std::string>{
    "TITLE", "HEAD", "/t0", "/t1", "/t2", "changes: none", "+2 more rows (raise --top)",
    "filter: --problems: 1 of 3 pairs", "shared memory: ok", "rows 1-3 of 50", "KEYS"}));
  EXPECT_EQ(
    frame(p, Viewport{}, 10), (std::vector<std::string>{
    "TITLE", "HEAD", "/t0", "/t1", "/t2", "+2 more rows (raise --top)",
    "filter: --problems: 1 of 3 pairs", "… +2 lines", "rows 1-3 of 50", "KEYS"}));
  EXPECT_EQ(
    frame(p, Viewport{}, 9), (std::vector<std::string>{
    "TITLE", "HEAD", "/t0", "/t1", "/t2", "+2 more rows (raise --top)", "… +3 lines",
    "rows 1-3 of 50", "KEYS"}));
  // one line: the first of them, which says more than "… +4 lines"
  EXPECT_EQ(
    frame(p, Viewport{}, 8), (std::vector<std::string>{
    "TITLE", "HEAD", "/t0", "/t1", "/t2", "+2 more rows (raise --top)", "rows 1-3 of 50",
    "KEYS"}));
  EXPECT_EQ(
    frame(p, Viewport{}, 7), (std::vector<std::string>{
    "TITLE", "HEAD", "/t0", "/t1", "/t2", "rows 1-3 of 50", "KEYS"}));
  // without them the foot is cut from the end, as before
  p.foot_kept.clear();
  EXPECT_EQ(
    frame(p, Viewport{}, 9), (std::vector<std::string>{
    "TITLE", "HEAD", "/t0", "/t1", "/t2", "changes: none", "… +3 lines", "rows 1-3 of 50",
    "KEYS"}));
}

TEST(EditLine, TypeTakeBackApplyCancel)   // the line of `/` (#283)
{
  std::string text;
  for (const char c : std::string("/ch")) {
    EXPECT_EQ(edit_line(text, ch(c)), Edit::Typing);
  }
  EXPECT_EQ(text, "/ch");
  EXPECT_EQ(edit_line(text, ch(0x7F)), Edit::Typing);   // Backspace
  EXPECT_EQ(text, "/c");
  EXPECT_EQ(edit_line(text, ch('\b')), Edit::Typing);   // Ctrl-H
  EXPECT_EQ(text, "/");
  text += "µ";                                          // a character of two bytes
  EXPECT_EQ(edit_line(text, ch(0x7F)), Edit::Typing);
  EXPECT_EQ(text, "/");
  EXPECT_EQ(edit_line(text, ch('\t')), Edit::Typing);   // control keys type nothing
  EXPECT_EQ(edit_line(text, KeyEvent{Key::Up}), Edit::Typing);
  EXPECT_EQ(edit_line(text, KeyEvent{Key::Other}), Edit::Typing);
  EXPECT_EQ(text, "/");
  EXPECT_EQ(edit_line(text, ch('\r')), Edit::Apply);
  EXPECT_EQ(edit_line(text, ch('\n')), Edit::Apply);
  EXPECT_EQ(edit_line(text, KeyEvent{Key::Escape}), Edit::Cancel);
  EXPECT_EQ(text, "/");
  text.clear();
  EXPECT_EQ(edit_line(text, ch(0x7F)), Edit::Typing);   // nothing to take back
  EXPECT_EQ(text, "");
}

TEST(EditLine, ThePromptLine)
{
  EXPECT_EQ(
    prompt_line("chat", ""),
    " topic regex: chat_   Enter applies, Esc cancels, empty shows all");
  EXPECT_EQ(
    prompt_line("(", "not a regex, Esc cancels"), " topic regex: (_   not a regex, Esc cancels");
  EXPECT_EQ(prompt_line("chat", "", 65), prompt_line("chat", ""));
}

TEST(EditLine, ANarrowPromptLineKeepsTheCursorAndTheError)   // #366
{
  // the hint goes first
  EXPECT_EQ(prompt_line("chat", "", 64), " topic regex: chat_");
  EXPECT_EQ(prompt_line("chat", "", 19), " topic regex: chat_");
  // then the start of what is typed: its end is where the cursor is
  EXPECT_EQ(prompt_line("/parameter_events", "", 24), " topic regex: \u2026r_events_");
  EXPECT_EQ(visible_width(prompt_line("/parameter_events", "", 24)), 24u);
  EXPECT_EQ(prompt_line("\u3042\u3044\u3046", "", 17), " topic regex: \u2026\u3046_");
  EXPECT_EQ(prompt_line("abc", "", 15), " topic regex: _");
  // an error is said before the text, in place of the label
  const std::string error = "not a regex, Esc cancels";
  EXPECT_EQ(prompt_line("(", error, 43), " topic regex: (_   not a regex, Esc cancels");
  EXPECT_EQ(prompt_line("(", error, 42), " not a regex, Esc cancels: (_");
  EXPECT_EQ(prompt_line("[a-z(", error, 32), " not a regex, Esc cancels: \u2026-z(_");
  EXPECT_EQ(prompt_line("(", error, 29), " not a regex, Esc cancels: (_");
  EXPECT_EQ(prompt_line("(", error, 28), " topic regex: (_");
  for (size_t cols = 1; cols < 70; ++cols) {
    for (const auto & e : {std::string(), error}) {
      const auto line = prompt_line("/parameter_events", e, cols);
      if (visible_width(prompt_line("/parameter_events", e)) > cols) {
        EXPECT_EQ(line.back(), '_') << line;
      }
      if (cols >= 15u) {EXPECT_LE(visible_width(line), cols) << line;}
    }
  }
}

TEST(SortHold, AMeasuredKeySortsEveryThirdFrame)   // #283
{
  SortHold hold;
  for (const auto key : {std::optional<SortKey>{}, std::optional<SortKey>{SortKey::Name},
      std::optional<SortKey>{SortKey::Transport}, std::optional<SortKey>{SortKey::Severity}})
  {
    for (int frame = 0; frame < 4; ++frame) {
      EXPECT_TRUE(hold.resort(key));
    }
  }
  for (const SortKey key : {SortKey::Latency, SortKey::Hz, SortKey::Loss, SortKey::Bytes}) {
    hold.restart();
    std::vector<bool> sorts;
    for (int frame = 0; frame < 7; ++frame) {
      sorts.push_back(hold.resort(key));
    }
    EXPECT_EQ(sorts, (std::vector<bool>{true, false, false, true, false, false, true}));
  }
  // a key chosen again (`s`) sorts on the next frame
  hold.restart();
  EXPECT_TRUE(hold.resort(SortKey::Hz));
  EXPECT_FALSE(hold.resort(SortKey::Hz));
  hold.restart();
  EXPECT_TRUE(hold.resort(SortKey::Latency));
  // a key that sorts every frame starts the count anew
  EXPECT_TRUE(hold.resort(SortKey::Name));
  EXPECT_TRUE(hold.resort(SortKey::Latency));
  EXPECT_FALSE(hold.resort(SortKey::Latency));
}

TEST(SortHold, AForcedFrameDoesNotCount)   // #366
{
  SortHold hold;
  hold.restart();
  EXPECT_TRUE(hold.resort(SortKey::Hz, true));    // `s`: the frame it forces sorts
  for (int key = 0; key < 4; ++key) {
    EXPECT_FALSE(hold.resort(SortKey::Hz, true));   // `w`, `p`, ...: the order is held
  }
  // the third frame of the interval still sorts
  EXPECT_FALSE(hold.resort(SortKey::Hz));
  EXPECT_FALSE(hold.resort(SortKey::Hz, true));
  EXPECT_FALSE(hold.resort(SortKey::Hz));
  EXPECT_TRUE(hold.resort(SortKey::Hz));
  // a key forces the frame on which a sort is due: it sorts, and the count goes on from it
  hold.restart();
  EXPECT_TRUE(hold.resort(SortKey::Hz));
  EXPECT_FALSE(hold.resort(SortKey::Hz));
  EXPECT_FALSE(hold.resort(SortKey::Hz));
  EXPECT_TRUE(hold.resort(SortKey::Hz, true));
  EXPECT_FALSE(hold.resort(SortKey::Hz));
  // a key that sorts every frame does so on a forced one too
  EXPECT_TRUE(hold.resort(SortKey::Name, true));
  EXPECT_TRUE(hold.resort(SortKey::Name, true));
}

TEST(KeyLine, NamesTheFilterAndSortKeysWhereTheyFit)   // #366
{
  const std::string simple =
    " q quit   p pause   d details   a all   / topic   w problems   s sort   ? help";
  EXPECT_EQ(key_line(false, false, true, 0), simple);
  EXPECT_EQ(key_line(false, false, true, simple.size()), simple);
  EXPECT_EQ(
    key_line(false, false, true, simple.size() - 1),
    " q quit   p pause   d details   a all   ? help");
  // the matrix has no order of rows
  EXPECT_EQ(
    key_line(true, true, false, 120), " q quit   p resume   a all   / topic   w problems   ? help");
  EXPECT_EQ(key_line(true, true, true, 40), " q quit   p resume   a all   ? help");
  const std::string detailed =
    " q quit   p pause   v pairs   e legend   a all   l locators   f fixes";
  EXPECT_EQ(key_line(false, false, false, 80), detailed + "   ? help");
  const std::string all = detailed + "   / topic   w problems   s sort   ? help";
  EXPECT_EQ(key_line(false, false, false, 120), all);
  EXPECT_EQ(key_line(false, false, false, all.size()), all);
  EXPECT_EQ(key_line(false, false, false, all.size() - 1), detailed + "   ? help");
  // paused: "resume" is one longer than "pause"
  EXPECT_EQ(key_line(true, false, false, all.size()).find("/ topic"), std::string::npos);
  EXPECT_NE(key_line(true, false, false, all.size() + 1).find("/ topic"), std::string::npos);
  const std::string matrix = " q quit   p pause   a all   / topic   w problems   ? help";
  EXPECT_EQ(key_line(false, true, false, matrix.size()), matrix);
  EXPECT_EQ(key_line(false, true, false, matrix.size() - 1), " q quit   p pause   a all   ? help");
}

namespace
{
/// Topics /a, /b, /c, ... of one pair each, with the latencies given.
Snapshot latency_snapshot(const std::vector<double> & latencies)
{
  Snapshot s;
  for (size_t i = 0; i < latencies.size(); ++i) {
    const std::string name = std::string("/") + static_cast<char>('a' + i);
    for (const bool writer : {true, false}) {
      Endpoint e;
      e.is_writer = writer;
      e.guid = name + (writer ? "W" : "R");
      e.participant_guid_prefix = writer ? "PW" : "PR";
      e.dds_topic = "rt" + name;
      e.dds_type = "std_msgs::msg::dds_::String_";
      e.ros_topic = name;
      e.ros_type = "std_msgs/msg/String";
      e.unicast.push_back(Locator{LocatorKind::UDPv4, "10.0.0.1", 7411});
      s.endpoints.push_back(e);
    }
  }
  s.topics = summarize(s.endpoints);
  s.stats.enabled = true;
  for (size_t i = 0; i < s.topics.size(); ++i) {
    auto & m = s.topics[i].pairs.at(0).measured;
    m.available = true;
    m.latency_available = true;
    m.latency.add(latencies[i]);
  }
  return s;
}

std::vector<std::string> row_order(const TableParts & parts)
{
  std::vector<std::string> keys;
  for (const auto & a : parts.anchors) {
    keys.push_back(a.key);
  }
  return keys;
}
}  // namespace

TEST(HeldRows, TheRowsKeepTheOrderOfAnEarlierFrame)   // #283
{
  RenderOptions opt;
  opt.order.sort = SortKey::Latency;
  for (const bool simple : {false, true}) {
    opt.simple = simple;
    opt.held_rows.clear();
    const auto before = latency_snapshot({0.001, 0.003, 0.002});
    // the table says which rows it has, in their order (#366: they are not built twice)
    const auto first = render_table_parts(before, opt);
    EXPECT_EQ(first.row_keys, (std::vector<std::string>{"/b", "/c", "/a"}));
    EXPECT_EQ(first.row_keys, row_order(first));
    opt.held_rows = first.row_keys;
    // /a is the slowest now and /d is new: the rows stay, the new one comes after them
    const auto after = latency_snapshot({0.009, 0.001, 0.002, 0.004});
    EXPECT_EQ(
      row_order(render_table_parts(after, opt)),
      (std::vector<std::string>{"/b", "/c", "/a", "/d"}));
    // the keys are of every row, --top cuts afterwards
    opt.order.top = 1;
    const auto cut = render_table_parts(after, opt);
    EXPECT_EQ(cut.row_keys, (std::vector<std::string>{"/b", "/c", "/a", "/d"}));
    EXPECT_EQ(row_order(cut), (std::vector<std::string>{"/b"}));
    opt.order.top.reset();
    opt.held_rows.clear();
    EXPECT_EQ(
      row_order(render_table_parts(after, opt)),
      (std::vector<std::string>{"/a", "/d", "/c", "/b"}));
  }
}

TEST(HeldRows, TheRowsLeftOutAreKeptInTheFoot)   // #283
{
  RenderOptions opt;
  opt.order.top = 1;
  opt.filter_note = "filter: --problems: 3 of 3 pairs";
  for (const bool simple : {false, true}) {
    opt.simple = simple;
    const auto parts = render_table_parts(latency_snapshot({0.001, 0.002, 0.003}), opt);
    std::vector<std::string> kept;
    for (const size_t i : parts.foot_kept) {
      kept.push_back(parts.foot.at(i));
    }
    EXPECT_EQ(
      kept, (std::vector<std::string>{
      "+2 more rows (raise --top)", "filter: --problems: 3 of 3 pairs"})) << simple;
  }
}

TEST(Scroll, KeysMoveAndStopAtTheEnds)
{
  const auto p = table(50);   // 12 lines: 5 rows in sight
  Viewport v;
  EXPECT_TRUE(scroll(v, ch('k'), p, 12));
  EXPECT_EQ(v.top, 0u);
  EXPECT_TRUE(scroll(v, ch('j'), p, 12));
  EXPECT_TRUE(scroll(v, {Key::Down, 0}, p, 12));
  EXPECT_EQ(v.top, 2u);
  EXPECT_TRUE(scroll(v, {Key::Up, 0}, p, 12));
  EXPECT_EQ(v.top, 1u);
  EXPECT_TRUE(scroll(v, ch(' '), p, 12));
  EXPECT_TRUE(scroll(v, {Key::PageDown, 0}, p, 12));
  EXPECT_EQ(v.top, 11u);
  EXPECT_TRUE(scroll(v, ch('b'), p, 12));
  EXPECT_TRUE(scroll(v, {Key::PageUp, 0}, p, 12));
  EXPECT_EQ(v.top, 1u);
  EXPECT_TRUE(scroll(v, {Key::PageUp, 0}, p, 12));
  EXPECT_EQ(v.top, 0u);
  EXPECT_TRUE(scroll(v, ch('G'), p, 12));
  EXPECT_EQ(v.top, 45u);
  EXPECT_TRUE(scroll(v, ch('j'), p, 12));
  EXPECT_TRUE(scroll(v, ch(' '), p, 12));
  EXPECT_EQ(v.top, 45u);
  EXPECT_TRUE(scroll(v, ch('g'), p, 12));
  EXPECT_EQ(v.top, 0u);
  EXPECT_TRUE(scroll(v, {Key::End, 0}, p, 12));
  EXPECT_EQ(v.top, 45u);
  EXPECT_TRUE(scroll(v, {Key::Home, 0}, p, 12));
  EXPECT_EQ(v.top, 0u);
  EXPECT_FALSE(scroll(v, ch('q'), p, 12));
  EXPECT_FALSE(scroll(v, {Key::None, 0}, p, 12));
}

TEST(Scroll, EveryRowIsReachable)
{
  const auto p = table(17);
  Viewport v;
  std::vector<std::string> seen;
  for (int i = 0; i < 10; ++i) {
    for (const auto & l : frame(p, v, 12)) {
      if (index_of(seen, l) == seen.size()) {seen.push_back(l);}
    }
    scroll(v, ch(' '), p, 12);
  }
  for (const auto & row : p.body) {
    EXPECT_LT(index_of(seen, row), seen.size()) << row;
  }
}

TEST(Scroll, NothingMovesWhenEverythingFits)
{
  const auto p = table(3);
  Viewport v;
  EXPECT_TRUE(scroll(v, ch('G'), p, 50));
  EXPECT_EQ(v.top, 0u);
}

TEST(Reanchor, FollowsTheTopicNotTheLineNumber)
{
  const auto p = table(50, 2);
  Viewport v;
  for (int i = 0; i < 21; ++i) {
    scroll(v, ch('j'), p, 12);
  }
  EXPECT_EQ(v.anchor_key, "/t10");
  EXPECT_EQ(v.offset, 1u);

  auto more = table(5, 2, "/new");   // ten lines above
  for (auto a : p.anchors) {
    a.line += more.body.size();
    more.anchors.push_back(a);
  }
  more.body.insert(more.body.end(), p.body.begin(), p.body.end());
  reanchor(v, more, 12);
  EXPECT_EQ(v.top, 31u);
  EXPECT_EQ(frame(more, v, 12)[2], "  /t10 pair 1");

  reanchor(v, table(50, 1), 12);     // without pair rows: the topic's one line
  EXPECT_EQ(v.top, 10u);
  EXPECT_EQ(v.offset, 0u);
}

TEST(Reanchor, TheTopStaysTheTop)
{
  auto p = table(50);
  Viewport v;
  reanchor(v, p, 12);
  EXPECT_EQ(v.anchor_key, "/t0");
  auto more = table(51);             // a topic above /t0
  std::rotate(more.body.begin(), more.body.end() - 1, more.body.end());
  std::rotate(more.anchors.begin(), more.anchors.end() - 1, more.anchors.end());
  for (size_t i = 0; i < more.anchors.size(); ++i) {
    more.anchors[i].line = i;
  }
  reanchor(v, more, 12);
  EXPECT_EQ(v.top, 0u);
  EXPECT_EQ(v.anchor_key, "/t50");
}

TEST(Reanchor, ATopicThatIsGoneLeavesTheLineNumber)
{
  auto p = table(50);
  Viewport v;
  for (int i = 0; i < 10; ++i) {
    scroll(v, ch('j'), p, 12);
  }
  p.anchors.erase(p.anchors.begin() + 10);
  p.body.erase(p.body.begin() + 10);
  for (size_t i = 10; i < p.anchors.size(); ++i) {
    p.anchors[i].line = i;
  }
  // its ghost row is at the end of the table: the view does not go there
  p.anchors.push_back({p.body.size(), "/t10", true});
  p.body.push_back("- /t10");
  reanchor(v, p, 12);
  EXPECT_EQ(v.top, 10u);
  EXPECT_EQ(v.anchor_key, "/t11");
}

TEST(Reanchor, ClampsToASmallerTableAndALargerTerminal)
{
  const auto p = table(50);
  Viewport v;
  scroll(v, ch('G'), p, 12);
  EXPECT_EQ(v.top, 45u);
  reanchor(v, p, 27);                // 20 rows in sight
  EXPECT_EQ(v.top, 30u);
  reanchor(v, table(22), 27);
  EXPECT_EQ(v.top, 2u);
  reanchor(v, table(3), 27);
  EXPECT_EQ(v.top, 0u);
}

TEST(Reanchor, StaysInTheLegend)
{
  auto p = table(10);
  for (int i = 0; i < 30; ++i) {
    p.legend.push_back("code " + std::to_string(i));
  }
  Viewport v;
  for (int i = 0; i < 14; ++i) {
    scroll(v, ch('j'), p, 12);
  }
  EXPECT_EQ(frame(p, v, 12)[2], "code 4");
  auto more = table(13);
  more.legend = p.legend;
  reanchor(v, more, 12);
  EXPECT_EQ(frame(more, v, 12)[2], "code 4");
  more.legend.clear();               // `e`
  reanchor(v, more, 12);
  EXPECT_EQ(v.top, 8u);
}

TEST(PaintSequence, NoNewlineAfterTheLastLineAndErasingBeforeTheText)
{
  EXPECT_EQ(paint_sequence({"ab", "", "cd"}), "\033[H\033[Kab\n\033[K\n\033[Jcd");
  EXPECT_EQ(paint_sequence({"ab"}), "\033[H\033[Jab");
  EXPECT_EQ(paint_sequence({}), "\033[H\033[J");
}

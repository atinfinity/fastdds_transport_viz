// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/watch_view.hpp"

namespace fastdds_transport_viz
{

namespace
{

constexpr char kEsc = '\033';
constexpr size_t kMinRegion = 3;

bool is_control(char c)
{
  return static_cast<unsigned char>(c) < 0x20 || c == 0x7F;
}

Key letter_key(char c)
{
  switch (c) {
    case 'A': return Key::Up;
    case 'B': return Key::Down;
    case 'H': return Key::Home;
    case 'F': return Key::End;
    default: return Key::Other;
  }
}

Key tilde_key(const std::string & number)
{
  if (number == "5") {return Key::PageUp;}
  if (number == "6") {return Key::PageDown;}
  if (number == "1" || number == "7") {return Key::Home;}
  if (number == "4" || number == "8") {return Key::End;}
  return Key::Other;
}

/// How the lines of a terminal are shared out. The parts that do not fit give way in this
/// order: the blank line under the summary (#285), the blank lines of the foot, its end, the
/// summary, the key line, the column header.
struct Layout
{
  bool fits{true};                 // everything, nothing scrolls
  std::vector<std::string> head;
  std::vector<std::string> foot;
  size_t title{1};
  size_t region{0};                // lines that scroll
  size_t position{1};
  size_t keys{1};
};

/// The foot in `budget` lines: the lines it keeps (TableParts::foot_kept) first, then the
/// others from the top, in their order, and a line that counts the rest. One line is a kept
/// one where there is one: it says more than the count.
std::vector<std::string> cut_foot(
  const std::vector<std::string> & foot, const std::vector<bool> & kept, size_t budget)
{
  if (budget == 0) {return {};}
  const size_t wanted = static_cast<size_t>(std::count(kept.begin(), kept.end(), true));
  size_t keep_room = std::min(budget - 1, wanted);
  size_t other_room = budget - 1 - keep_room;
  if (budget == 1 && wanted > 0) {keep_room = 1;}
  std::vector<std::string> out;
  for (size_t i = 0; i < foot.size(); ++i) {
    size_t & room = kept[i] ? keep_room : other_room;
    if (room > 0) {
      out.push_back(foot[i]);
      --room;
    }
  }
  if (out.size() < budget) {
    out.push_back("… +" + std::to_string(foot.size() - out.size()) + " lines");
  }
  return out;
}

size_t scroll_lines(const TableParts & parts)
{
  return parts.body.size() + parts.legend.size();
}

Layout layout(const TableParts & parts, size_t rows)
{
  Layout l;
  l.head = parts.head;
  l.foot = parts.foot;
  const size_t lines = scroll_lines(parts);
  l.region = lines;
  // title, blank line, table, blank line, keys
  if (rows == 0 || 4 + l.head.size() + l.foot.size() + lines <= rows) {
    return l;
  }
  l.fits = false;
  size_t summary = parts.summary;
  if (summary > 0 && summary <= l.head.size() && l.head[summary - 1].empty()) {
    l.head.erase(l.head.begin() + static_cast<std::ptrdiff_t>(--summary));
  }
  const size_t wanted = std::min(kMinRegion, lines);
  const auto without_foot = [&l]() {return l.title + l.head.size() + l.position + l.keys;};
  const size_t fixed = without_foot() + wanted;
  const size_t budget = rows > fixed ? rows - fixed : 0;
  std::vector<bool> kept(l.foot.size(), false);
  for (const size_t i : parts.foot_kept) {
    if (i < kept.size()) {kept[i] = true;}
  }
  if (l.foot.size() > budget) {
    std::vector<std::string> foot;
    std::vector<bool> foot_kept;
    for (size_t i = 0; i < l.foot.size(); ++i) {
      if (l.foot[i].empty()) {continue;}
      foot.push_back(l.foot[i]);
      foot_kept.push_back(kept[i]);
    }
    l.foot = std::move(foot);
    kept = std::move(foot_kept);
  }
  if (l.foot.size() > budget) {l.foot = cut_foot(l.foot, kept, budget);}
  if (without_foot() + wanted > rows && summary <= l.head.size()) {
    l.head.erase(l.head.begin(), l.head.begin() + static_cast<std::ptrdiff_t>(summary));
  }
  if (without_foot() + wanted > rows) {l.keys = 0;}
  if (without_foot() + wanted > rows) {l.head.clear();}
  if (rows < 2) {l.position = 0;}
  if (rows < 3) {l.title = 0;}
  const size_t used = without_foot() + l.foot.size();
  l.region = std::min(lines, rows > used ? rows - used : 0);
  return l;
}

size_t block_end(const TableParts & parts, size_t i)
{
  return i + 1 < parts.anchors.size() ? parts.anchors[i + 1].line : parts.body.size();
}

size_t last_top(const TableParts & parts, size_t region)
{
  const size_t lines = scroll_lines(parts);
  return lines > region ? lines - region : 0;
}

/// Remember the place of the view: the topic its first line belongs to.
void set_anchor(Viewport & view, const TableParts & parts)
{
  view.anchor_key.clear();
  view.offset = 0;
  if (view.top >= parts.body.size()) {
    view.offset = view.top - parts.body.size();
    return;
  }
  for (const auto & a : parts.anchors) {
    if (a.line > view.top) {break;}
    view.anchor_key = a.key;
    view.offset = view.top - a.line;
  }
}

std::string position_line(const TableParts & parts, size_t top, size_t region)
{
  const size_t lines = scroll_lines(parts);
  std::string s = "rows " + std::to_string(region ? top + 1 : top) + "-" +
    std::to_string(top + region) + " of " + std::to_string(lines);
  size_t above = 0, below = 0;
  for (const size_t line : parts.marked) {
    if (line < top) {++above;}
    if (line >= top + region) {++below;}
  }
  if (above + below > 0) {
    s += "   changed outside: " + std::to_string(above) + " above, " + std::to_string(below) +
      " below";
  }
  return s;
}

/// The keys of --watch; --matrix takes q, p, a, the filters and the scroll keys only (#359).
const std::vector<std::string> & help_lines(bool matrix)
{
  static const std::vector<std::string> table = {
    "Keys",
    "  q                   quit (Ctrl-C too)",
    "  p                   pause, resume",
    "  d                   simple view, detailed view",
    "  v                   writer -> reader pairs",
    "  e                   legend: the reason codes explained",
    "  a                   all topics (--all), then --no-fold too, then neither",
    "  l                   locators, with the pairs",
    "  f                   fixes, with the pairs and the legend",
    "  /                   topics by a regex (--topic): Enter applies, Esc cancels",
    "  w                   only the pairs with a problem (--problems), or all",
    "  s                   sort: name, transport, latency, hz, loss, bytes, severity",
    "  Down j, Up k        one line down, up",
    "  PgDn Space, PgUp b  one page down, up",
    "  Home g, End G       the first, the last line",
    "  ?                   this help",
    "Marks, kept for three frames",
    "  +                   a pair appeared",
    "  ~                   a pair changed: transport, confidence, locators, warnings",
    "  -                   a pair disappeared"};
  static const std::vector<std::string> of_matrix = {
    "Keys",
    "  q                   quit (Ctrl-C too)",
    "  p                   pause, resume",
    "  a                   all topics (--all), then --no-fold too, then neither",
    "  /                   topics by a regex (--topic): Enter applies, Esc cancels",
    "  w                   only the pairs with a problem (--problems), or all",
    "  Down j, Up k        one line down, up",
    "  PgDn Space, PgUp b  one page down, up",
    "  Home g, End G       the first, the last line",
    "  ?                   this help"};
  return matrix ? of_matrix : table;
}

std::vector<std::string> compose_help(const std::string & title, bool matrix, size_t rows)
{
  std::vector<std::string> out = {title, ""};
  const auto & help = help_lines(matrix);
  out.insert(out.end(), help.begin(), help.end());
  if (rows > 0 && out.size() + 2 > rows) {   // a small terminal: title, then what fits
    out.erase(out.begin() + 1);
    if (out.size() > rows) {
      const size_t cut = out.size() - rows + 1;
      out.resize(rows);
      out.back() = "… +" + std::to_string(cut) + " lines";
    }
    return out;
  }
  out.push_back("");
  out.push_back(" any key closes this help");
  return out;
}

}  // namespace

KeyEvent parse_key(const std::string & buf, size_t & consumed)
{
  consumed = 0;
  if (buf.empty()) {return {};}
  if (buf[0] != kEsc) {
    consumed = 1;
    return {Key::Char, buf[0]};
  }
  if (buf.size() == 1) {return {};}
  const char kind = buf[1];
  // Esc, then a key of its own in the same read: Ctrl-C, or a letter (#366). A terminal sends
  // Alt and a key as these two bytes too: that is Esc and the key here, as in vi. Only `[`
  // and `O` start a sequence.
  if (kind != '[' && kind != 'O') {
    consumed = 1;
    return {Key::Escape};
  }
  // CSI: parameter and intermediate bytes, then one final byte. SS3: one byte.
  size_t end = 2;
  if (kind == '[') {
    while (end < buf.size() && buf[end] >= 0x20 && buf[end] <= 0x3F) {++end;}
  }
  if (end >= buf.size()) {return {};}
  if (is_control(buf[end])) {   // broken off
    consumed = end;
    return {Key::Other};
  }
  const std::string parameters = buf.substr(2, end - 2);
  if (kind == '[' && parameters.empty() && buf[end] == '[') {   // F1-F5 of the Linux console
    if (end + 1 >= buf.size()) {return {};}
    consumed = end + 2;
    return {Key::Other};
  }
  consumed = end + 1;
  if (buf[end] == '~') {return {tilde_key(parameters), 0};}
  return {parameters.empty() ? letter_key(buf[end]) : Key::Other, 0};
}

bool scroll(Viewport & view, const KeyEvent & event, const TableParts & parts, size_t rows)
{
  Key key = event.key;
  if (key == Key::Char) {
    switch (event.ch) {
      case 'j': key = Key::Down; break;
      case 'k': key = Key::Up; break;
      case ' ': key = Key::PageDown; break;
      case 'b': key = Key::PageUp; break;
      case 'g': key = Key::Home; break;
      case 'G': key = Key::End; break;
      default: return false;
    }
  }
  const size_t region = layout(parts, rows).region;
  const size_t page = std::max<size_t>(region, 1);
  const size_t last = last_top(parts, region);
  switch (key) {
    case Key::Down: view.top += 1; break;
    case Key::Up: view.top -= std::min<size_t>(view.top, 1); break;
    case Key::PageDown: view.top += page; break;
    case Key::PageUp: view.top -= std::min(view.top, page); break;
    case Key::Home: view.top = 0; break;
    case Key::End: view.top = last; break;
    default: return false;
  }
  view.top = std::min(view.top, last);
  set_anchor(view, parts);
  return true;
}

void reanchor(Viewport & view, const TableParts & parts, size_t rows)
{
  if (view.top > 0) {
    if (view.anchor_key.empty()) {   // in the legend
      view.top = parts.body.size() + view.offset;
    } else {
      for (size_t i = 0; i < parts.anchors.size(); ++i) {
        const auto & a = parts.anchors[i];
        // The ghost row of a topic that is gone stands at the end, far from where it was.
        if (a.gone || a.key != view.anchor_key) {continue;}
        const size_t block = block_end(parts, i) - a.line;
        view.top = a.line + std::min(view.offset, block > 0 ? block - 1 : 0);
        break;
      }
    }
  }
  view.top = std::min(view.top, last_top(parts, layout(parts, rows).region));
  set_anchor(view, parts);
}

std::vector<std::string> compose(
  const std::string & title, const TableParts & parts, const std::string & key_line,
  const Viewport & view, size_t rows, size_t cols)
{
  std::vector<std::string> out;
  if (view.help) {
    out = compose_help(title, view.matrix, rows);
  } else {
    const Layout l = layout(parts, rows);
    const size_t top = l.fits ? 0 : std::min(view.top, last_top(parts, l.region));
    if (l.title) {out.push_back(title);}
    if (l.fits) {out.push_back("");}
    out.insert(out.end(), l.head.begin(), l.head.end());
    // the table in its order: body, foot, legend
    const size_t body = parts.body.size();
    const auto line = [&parts, body](size_t i) {
        return i < body ? parts.body[i] : parts.legend[i - body];
      };
    const size_t end = l.fits ? body : top + l.region;
    for (size_t i = top; i < end; ++i) {
      out.push_back(line(i));
    }
    out.insert(out.end(), l.foot.begin(), l.foot.end());
    if (l.fits) {
      out.insert(out.end(), parts.legend.begin(), parts.legend.end());
      out.push_back("");
    } else if (l.position) {
      out.push_back(position_line(parts, top, l.region));
    }
    if (l.keys) {out.push_back(key_line);}
  }
  for (auto & line : out) {
    line = truncate_visible(line, cols);
  }
  return out;
}

Edit edit_line(std::string & text, const KeyEvent & event)
{
  if (event.key == Key::Escape) {return Edit::Cancel;}
  if (event.key != Key::Char) {return Edit::Typing;}
  const char c = event.ch;
  if (c == '\r' || c == '\n') {return Edit::Apply;}
  if (c == 0x7F || c == '\b') {   // Backspace: the bytes of the last UTF-8 character
    while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) {
      text.pop_back();
    }
    if (!text.empty()) {text.pop_back();}
  } else if (!is_control(c)) {
    text += c;
  }
  return Edit::Typing;
}

std::string prompt_line(const std::string & text, const std::string & error, size_t cols)
{
  const std::string label = " topic regex: ";
  const std::string whole = label + text + "_   " +
    (error.empty() ? "Enter applies, Esc cancels, empty shows all" : error);
  if (cols == 0 || visible_width(whole) <= cols) {return whole;}
  // Too narrow (#366): the hint gives way, an error stands where the label was, and what is
  // typed is cut at its start, so that its end and the cursor stay in sight.
  // Where an error with the cursor after it does not fit, it gives way to the label: the
  // cursor stays in sight down to the width of the label
  const std::string said = " " + error + ": ";
  const std::string head = error.empty() || visible_width(said) + 2 > cols ? label : said;
  const size_t used = visible_width(head) + 1;
  const size_t room = cols > used ? cols - used : 0;
  if (visible_width(text) <= room) {return head + text + "_";}
  // the last room - 1 characters: back over that many UTF-8 lead bytes
  size_t start = text.size();
  for (size_t left = room > 0 ? room - 1 : 0; left > 0; --left) {
    do {
      --start;
    } while ((static_cast<unsigned char>(text[start]) & 0xC0) == 0x80);
  }
  return head + (room > 0 ? "\u2026" : "") + text.substr(start) + "_";
}

std::string key_line(bool paused, bool matrix, bool simple, size_t cols)
{
  const std::string keys = std::string(" q quit   p ") + (paused ? "resume" : "pause") +
    (matrix ? "   a all" :
    simple ? "   d details   a all" :
    "   v pairs   e legend   a all   l locators   f fixes");
  const std::string filters = matrix ? "   / topic   w problems" :
    "   / topic   w problems   s sort";
  const std::string help = "   ? help";
  if (cols != 0 && keys.size() + filters.size() + help.size() > cols) {return keys + help;}
  return keys + filters + help;
}

bool SortHold::resort(const std::optional<SortKey> & key, bool forced)
{
  if (!key || !measured_key(*key)) {
    age_ = 0;
    return true;
  }
  const bool due = age_ == 0;
  if (forced && !due) {return false;}
  age_ = (age_ + 1) % WatchState::kHoldFrames;
  return due;
}

std::string paint_sequence(const std::vector<std::string> & lines)
{
  // Erase before the text: after a line as wide as the terminal the cursor still stands on
  // its last cell, and erasing from there takes that cell away. A newline after the last line
  // of a full frame would scroll the first one out.
  std::string out = "\033[H";
  for (size_t i = 0; i < lines.size(); ++i) {
    const bool last = i + 1 == lines.size();
    out += last ? "\033[J" : "\033[K";
    out += lines[i];
    if (!last) {out += '\n';}
  }
  if (lines.empty()) {out += "\033[J";}
  return out;
}

}  // namespace fastdds_transport_viz

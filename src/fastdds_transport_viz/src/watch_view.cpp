// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <algorithm>
#include <string>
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
  if (l.foot.size() > budget) {
    l.foot.erase(std::remove(l.foot.begin(), l.foot.end(), std::string()), l.foot.end());
  }
  if (l.foot.size() > budget) {
    const size_t kept = budget > 0 ? budget - 1 : 0;
    const size_t cut = l.foot.size() - kept;
    l.foot.resize(kept);
    if (budget > 0) {l.foot.push_back("… +" + std::to_string(cut) + " lines");}
  }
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

const std::vector<std::string> & help_lines()
{
  static const std::vector<std::string> lines = {
    "Keys",
    "  q                   quit (Ctrl-C too)",
    "  p                   pause, resume",
    "  d                   simple view, detailed view",
    "  v                   writer -> reader pairs",
    "  e                   legend: the reason codes explained",
    "  a                   all topics (--all), then --no-fold too, then neither",
    "  l                   locators, with the pairs",
    "  f                   fixes, with the pairs and the legend",
    "  Down j, Up k        one line down, up",
    "  PgDn Space, PgUp b  one page down, up",
    "  Home g, End G       the first, the last line",
    "  ?                   this help",
    "Marks, kept for three frames",
    "  +                   a pair appeared",
    "  ~                   a pair changed: transport, confidence, locators, warnings",
    "  -                   a pair disappeared"};
  return lines;
}

std::vector<std::string> compose_help(const std::string & title, size_t rows)
{
  std::vector<std::string> out = {title, ""};
  out.insert(out.end(), help_lines().begin(), help_lines().end());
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
  if (is_control(kind)) {   // ESC, then a key such as Ctrl-C
    consumed = 1;
    return {Key::Other};
  }
  if (kind != '[' && kind != 'O') {   // Alt and a key
    consumed = 2;
    return {Key::Other};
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
    out = compose_help(title, rows);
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

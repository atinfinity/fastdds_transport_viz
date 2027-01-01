// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/matrix.hpp"
#include "fastdds_transport_viz/render.hpp"
#include "fastdds_transport_viz/verdict.hpp"

namespace fastdds_transport_viz
{

std::string host_label(
  const Snapshot & snap, const HostId & host_id, const std::string & host_name,
  const RenderOptions & opt)
{
  if (!host_name.empty()) {
    // PHYSICAL_DATA reports "<hostname>:<numeric host id>"; show the hostname.
    auto colon = host_name.find(':');
    return colon == std::string::npos ? host_name : host_name.substr(0, colon);
  }
  auto it = opt.host_labels.find(host_id_hex(host_id));
  if (it != opt.host_labels.end()) {
    return it->second;
  }
  if (host_id == snap.local_host_id) {
    return "local";
  }
  return "host:" + host_id_hex(host_id);
}

std::string host_label(const Snapshot & snap, const Endpoint & e, const RenderOptions & opt)
{
  return host_label(snap, e.host_id, e.host_name, opt);
}

size_t visible_width(const std::string & s)
{
  size_t n = 0;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '\033') {                 // skip CSI sequence "\033[...m"
      while (i < s.size() && s[i] != 'm') {++i;}
      continue;
    }
    if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {++n;}   // count UTF-8 lead bytes
  }
  return n;
}

std::string truncate_visible(const std::string & s, size_t width)
{
  if (width == 0 || visible_width(s) <= width) {return s;}
  std::string out;
  size_t n = 0;
  bool in_escape = false;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '\033') {in_escape = true;}
    if (in_escape) {
      out += s[i];
      if (s[i] == 'm') {in_escape = false;}
      continue;
    }
    bool lead = (static_cast<unsigned char>(s[i]) & 0xC0) != 0x80;
    if (lead && n + 1 >= width) {break;}
    if (lead) {++n;}
    out += s[i];
  }
  return out + "\u2026\033[0m";
}

namespace
{
/// The length of the valid UTF-8 sequence of more than one byte at `i`, 0 when there is none
/// (a stray continuation byte, an overlong form, a surrogate, above U+10FFFF, cut short).
size_t utf8_sequence(const std::string & s, size_t i, uint32_t & code_point)
{
  const auto byte = [&s](size_t k) {return static_cast<unsigned char>(s[k]);};
  const unsigned char lead = byte(i);
  size_t n = 0;
  unsigned char low = 0x80, high = 0xBF;   // the range of the second byte
  if (lead >= 0xC2 && lead <= 0xDF) {
    n = 2;
    code_point = lead & 0x1F;
  } else if (lead >= 0xE0 && lead <= 0xEF) {
    n = 3;
    code_point = lead & 0x0F;
    if (lead == 0xE0) {low = 0xA0;}
    if (lead == 0xED) {high = 0x9F;}
  } else if (lead >= 0xF0 && lead <= 0xF4) {
    n = 4;
    code_point = lead & 0x07;
    if (lead == 0xF0) {low = 0x90;}
    if (lead == 0xF4) {high = 0x8F;}
  } else {
    return 0;
  }
  if (i + n > s.size() || byte(i + 1) < low || byte(i + 1) > high) {return 0;}
  for (size_t k = 1; k < n; ++k) {
    if ((byte(i + k) & 0xC0) != 0x80) {return 0;}
    code_point = (code_point << 6) | (byte(i + k) & 0x3F);
  }
  return n;
}

/// C1 controls, the bidirectional controls and the line and paragraph separators.
bool hidden_code_point(uint32_t c)
{
  return (c >= 0x80 && c <= 0x9F) || (c >= 0x202A && c <= 0x202E) ||
         (c >= 0x2066 && c <= 0x2069) || c == 0x200E || c == 0x200F || c == 0x061C ||
         c == 0x2028 || c == 0x2029;
}
}  // namespace

std::string printable(const std::string & s)
{
  std::string out;
  out.reserve(s.size());
  char buf[8];
  for (size_t i = 0; i < s.size(); ) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c >= 0x20 && c < 0x7F) {
      out += c == '\\' ? "\\\\" : std::string(1, s[i]);
      ++i;
      continue;
    }
    if (c < 0x80) {
      if (c == '\n') {
        out += "\\n";
      } else if (c == '\t') {
        out += "\\t";
      } else if (c == '\r') {
        out += "\\r";
      } else {
        std::snprintf(buf, sizeof(buf), "\\x%02x", c);
        out += buf;
      }
      ++i;
      continue;
    }
    uint32_t code_point = 0;
    const size_t n = utf8_sequence(s, i, code_point);
    if (n == 0) {
      std::snprintf(buf, sizeof(buf), "\\x%02x", c);
      out += buf;
      ++i;
    } else if (hidden_code_point(code_point)) {
      std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(code_point));
      out += buf;
      i += n;
    } else {
      out.append(s, i, n);
      i += n;
    }
  }
  return out;
}

HostCounters::Overflow printable(const HostCounters::Overflow & overflow)
{
  HostCounters::Overflow out = overflow;
  out.guid_prefix = printable(overflow.guid_prefix);
  for (auto & node : out.nodes) {
    node = printable(node);
  }
  return out;
}

namespace
{

const char * const RED = "\033[31m";
const char * const GREEN = "\033[32m";
const char * const YELLOW = "\033[33m";
const char * const DIM = "\033[2m";
const char * const BOLD = "\033[1m";

/// The color of a transport, nullptr for none. `error`: a pair with it has an Error code.
const char * ansi_for(Transport t, bool error)
{
  switch (t) {
    case Transport::UDPv4: return "\033[34m";
    case Transport::UDPv6: return "\033[36m";
    case Transport::TCPv4:
    case Transport::TCPv6: return "\033[35m";
    case Transport::SHM: return "\033[32m";
    case Transport::DataSharing: return "\033[33m";
    case Transport::None: break;
  }
  return error ? RED : nullptr;
}

std::string paint(const std::string & text, const char * code, bool enabled)
{
  return enabled && code != nullptr ? std::string(code) + text + "\033[0m" : text;
}

std::string plural(size_t n, const char * one, const char * many)
{
  return std::to_string(n) + " " + (n == 1 ? one : many);
}

std::string join(const std::vector<std::string> & v, const std::string & sep)
{
  std::string out;
  for (size_t i = 0; i < v.size(); ++i) {
    if (i) {out += sep;}
    out += v[i];
  }
  return out;
}

/// A code of a REASON cell; `marked` with '!' when it is one of Verdict::warnings.
struct CodeItem
{
  std::string code;
  bool marked;
  Severity severity;
  std::string text() const {return (marked ? "!" : "") + printable(code);}
};

const int kPlainRank = 3;

/// Errors, warnings, marked info codes, and (kPlainRank) the rest.
int code_rank(const CodeItem & item)
{
  switch (item.severity) {
    case Severity::Error: return 0;
    case Severity::Warning: return 1;
    case Severity::Info: break;
  }
  return item.marked ? 2 : kPlainRank;
}

/// Adds `codes` to `items`; a code that is there already keeps the worse severity.
/// `v`: the pair they are of, whose delivery proof makes the code it contradicts an info.
void add_codes(
  std::vector<CodeItem> & items, const std::vector<std::string> & codes, bool marked,
  const Verdict * v = nullptr)
{
  for (const auto & c : codes) {
    const Severity s = v && contradicted_by_delivery(*v, c) ? Severity::Info : severity(c);
    const auto it = std::find_if(
      items.begin(), items.end(),
      [&](const CodeItem & i) {return i.marked == marked && i.code == c;});
    if (it == items.end()) {
      items.push_back({c, marked, s});
    } else {
      it->severity = std::max(it->severity, s);
    }
  }
}

/// As `doctor` says it: not with an error that a delivery proof overrides.
bool has_error(const Verdict & v)
{
  const auto codes = doctor_codes(v);
  return std::any_of(
    codes.begin(), codes.end(),
    [](const std::string & c) {return severity(c) == Severity::Error;});
}

void add_codes(std::vector<CodeItem> & items, const Verdict & v)
{
  add_codes(items, v.reasons, false, &v);
  add_codes(items, v.warnings, true, &v);
}

std::vector<CodeItem> ordered_codes(std::vector<CodeItem> items)
{
  std::stable_sort(
    items.begin(), items.end(),
    [](const CodeItem & a, const CodeItem & b) {return code_rank(a) < code_rank(b);});
  return items;
}

std::string paint_code(const CodeItem & item, bool color)
{
  const char * code = nullptr;
  switch (item.severity) {
    case Severity::Error: code = RED; break;
    case Severity::Warning: code = YELLOW; break;
    case Severity::Info: break;
  }
  return paint(item.text(), code, color);
}

/// The first `count` codes, joined by commas.
std::string codes_cell(const std::vector<CodeItem> & items, size_t count, bool color)
{
  std::string out;
  for (size_t i = 0; i < count; ++i) {
    out += (i ? "," : "") + paint_code(items[i], color);
  }
  return out;
}

std::string codes_cell(const std::vector<CodeItem> & items, bool color)
{
  return codes_cell(items, items.size(), color);
}

/// How many of the ordered codes are never hidden or moved: those before the plain ones.
size_t kept_codes(const std::vector<CodeItem> & items)
{
  return static_cast<size_t>(
    std::count_if(
      items.begin(), items.end(),
      [](const CodeItem & i) {return code_rank(i) < kPlainRank;}));
}

/// The ordered codes in `room` columns: the kept ones, the plain ones there is room for, and
/// "+2 codes" for the others.
std::string fitted_cell(const std::vector<CodeItem> & items, size_t room, bool color)
{
  if (visible_width(codes_cell(items, false)) <= room) {return codes_cell(items, color);}
  const auto with_rest = [&items](size_t shown, bool painted) {
      const size_t rest = items.size() - shown;
      std::string out = codes_cell(items, shown, painted);
      if (rest > 0) {
        out += (shown > 0 ? ",+" : "+") + std::to_string(rest) + (rest == 1 ? " code" : " codes");
      }
      return out;
    };
  size_t shown = kept_codes(items);
  while (shown < items.size() && visible_width(with_rest(shown + 1, false)) <= room) {++shown;}
  return with_rest(shown, color);
}

/// The plain codes of a pair row that does not fit, on lines of their own.
std::vector<std::string> codes_lines(
  const std::vector<CodeItem> & items, const std::string & indent, size_t width)
{
  const std::string label = "codes: ";
  std::vector<std::string> out;
  std::string line = indent + label;
  bool empty = true;
  for (size_t i = kept_codes(items); i < items.size(); ++i) {
    const std::string text = items[i].text() + (i + 1 < items.size() ? "," : "");
    if (!empty && visible_width(line) + visible_width(text) > width) {
      out.push_back(line);
      line = indent + std::string(label.size(), ' ');
    }
    line += text;
    empty = false;
  }
  if (!empty) {out.push_back(line);}
  return out;
}

std::string transport_label(const Verdict & v, bool color = false, bool error = false)
{
  std::string s = to_string(v.transport);
  if (v.confidence == Confidence::Likely) {
    s += "?";
  }
  return paint(s, ansi_for(v.transport, error), color);
}

std::string aggregate_transports(const TopicSummary & t, bool color)
{
  if (t.pairs.empty()) {
    return "-";
  }
  struct Group
  {
    const Verdict * verdict;
    int count;
    bool error;
  };
  std::vector<std::string> order;
  std::map<std::string, Group> groups;
  for (const auto & p : t.pairs) {
    auto label = transport_label(p.verdict);
    auto [it, added] = groups.try_emplace(label, Group{&p.verdict, 0, false});
    if (added) {order.push_back(label);}
    ++it->second.count;
    it->second.error = it->second.error || has_error(p.verdict);
  }
  std::vector<std::string> parts;
  for (const auto & label : order) {
    const Group & g = groups.at(label);
    parts.push_back(
      transport_label(*g.verdict, color, g.error) + " x" + std::to_string(g.count));
  }
  return join(parts, ", ");
}

std::vector<CodeItem> aggregate_reasons(const TopicSummary & t)
{
  std::vector<CodeItem> out;
  add_codes(out, t.unmatched_reasons, false);
  for (const auto & p : t.pairs) {
    add_codes(out, p.verdict);
  }
  return ordered_codes(out);
}

}  // namespace

std::string endpoint_label(const Snapshot & snap, const Endpoint & e, const RenderOptions & opt)
{
  std::string who = e.node_name.empty() ? ("guid:" + e.guid.substr(0, 11) + "..") : e.node_name;
  std::string label = printable(who) + "@" + printable(host_label(snap, e, opt));
  if (!e.process.empty()) {
    label += "(" + printable(e.process) + ")";
  }
  return label;
}

GhostPair ghost_pair(
  const Snapshot & previous, const TopicSummary & topic, const Pair & pair,
  const RenderOptions & opt)
{
  std::string label = to_string(pair.verdict.transport) +
    (pair.verdict.confidence == Confidence::Likely ? "?" : "");
  return GhostPair{pair_key(topic, pair), topic.display_type,
    endpoint_label(previous, *pair.writer, opt), endpoint_label(previous, *pair.reader, opt),
    label};
}

std::string changes_summary(const Changes & c)
{
  if (c.empty()) {return "none";}
  std::ostringstream os;
  if (!c.added.empty()) {
    os << "+" << c.added.size() << (c.added.size() == 1 ? " pair  " : " pairs  ");
  }
  if (!c.removed.empty()) {
    os << "-" << c.removed.size() << (c.removed.size() == 1 ? " pair  " : " pairs  ");
  }
  if (!c.changed.empty()) {os << "~" << c.changed.size() << " changed";}
  std::string s = os.str();
  while (!s.empty() && s.back() == ' ') {s.pop_back();}
  return s;
}

void WatchState::diff(Snapshot & snap, const RenderOptions & ropt)
{
  current_ = pair_states(snap);
  snap.has_changes = true;
  if (have_previous) {
    snap.changes = fastdds_transport_viz::diff(last_rendered, current_);
  }
  const auto drop_ghost = [this](const PairKey & k) {
      auto & g = deco.ghosts;
      g.erase(
        std::remove_if(g.begin(), g.end(), [&](const GhostPair & x) {return x.key == k;}),
        g.end());
    };
  // age existing marks / ghosts
  for (auto it = mark_ttl.begin(); it != mark_ttl.end(); ) {
    if (--it->second <= 0) {deco.marks.erase(it->first); it = mark_ttl.erase(it);} else {++it;}
  }
  for (auto it = ghost_ttl.begin(); it != ghost_ttl.end(); ) {
    if (--it->second <= 0) {drop_ghost(it->first); it = ghost_ttl.erase(it);} else {++it;}
  }
  for (const auto & k : snap.changes.added) {
    deco.marks[k] = '+';
    mark_ttl[k] = kHoldFrames;
  }
  for (const auto & c : snap.changes.changed) {
    deco.marks[c.key] = '~';
    mark_ttl[c.key] = kHoldFrames;
  }
  if (!snap.changes.removed.empty()) {
    const std::set<PairKey> removed(snap.changes.removed.begin(), snap.changes.removed.end());
    // a pair that came back is no ghost any more
    for (const auto & k : removed) {
      drop_ghost(k);
    }
    for (const auto & t : last_snapshot.topics) {
      for (const auto & p : t.pairs) {
        const PairKey k = pair_key(t, p);
        if (removed.count(k) > 0) {
          deco.ghosts.push_back(ghost_pair(last_snapshot, t, p, ropt));
          ghost_ttl[k] = kHoldFrames;
        }
      }
    }
  }
  for (const auto & k : snap.changes.added) {
    drop_ghost(k);
    ghost_ttl.erase(k);
  }
  deco.summary = have_previous ? changes_summary(snap.changes) : "first frame";
}

void WatchState::keep(Snapshot && snap)
{
  last_rendered = std::move(current_);
  last_snapshot = std::move(snap);
  have_previous = true;
}

WatchDecorations decorations_for(
  const Changes & changes, const Snapshot & before, const RenderOptions & opt)
{
  WatchDecorations deco;
  for (const auto & k : changes.added) {
    deco.marks[k] = '+';
  }
  for (const auto & c : changes.changed) {
    deco.marks[c.key] = '~';
  }
  for (const auto & k : changes.removed) {
    for (const auto & t : before.topics) {
      for (const auto & p : t.pairs) {
        if (pair_key(t, p) == k) {deco.ghosts.push_back(ghost_pair(before, t, p, opt));}
      }
    }
  }
  deco.summary = changes_summary(changes);
  return deco;
}

void keep_changed_topics(Snapshot & snap, const WatchDecorations & deco)
{
  auto changed = [&](const TopicSummary & t) {
      for (const auto & p : t.pairs) {
        if (deco.marks.count(pair_key(t, p))) {return true;}
      }
      return std::any_of(
        deco.ghosts.begin(), deco.ghosts.end(),
        [&](const GhostPair & g) {return g.key.topic == t.display_topic;});
    };
  snap.topics.erase(
    std::remove_if(
      snap.topics.begin(), snap.topics.end(),
      [&](const TopicSummary & t) {return !changed(t);}),
    snap.topics.end());
}

namespace
{

/// 1234 -> "1.23 kB" (SI, 3 significant digits); suffix e.g. "B" or "B/s".
std::string human_bytes(double v, const char * unit)
{
  const char * prefixes[] = {"", "k", "M", "G", "T"};
  int i = 0;
  while (v >= 1000.0 && i < 4) {v /= 1000.0; ++i;}
  char buf[32];
  if (i == 0) {
    std::snprintf(buf, sizeof(buf), "%.0f %s%s", v, prefixes[i], unit);
  } else {
    std::snprintf(
      buf, sizeof(buf), v < 10.0 ? "%.2f %s%s" : v < 100.0 ? "%.1f %s%s" : "%.0f %s%s",
      v, prefixes[i], unit);
  }
  return buf;
}

/// Seconds with 3 significant digits in ns / µs / ms / s (sign kept).
std::string human_seconds(double seconds)
{
  const char * units[] = {"ns", "µs", "ms", "s"};
  double v = std::fabs(seconds) * 1e9;
  int i = 0;
  while (v >= 1000.0 && i < 3) {v /= 1000.0; ++i;}
  char buf[32];
  std::snprintf(
    buf, sizeof(buf), v < 10.0 ? "%s%.2f %s" : v < 100.0 ? "%s%.1f %s" : "%s%.0f %s",
    seconds < 0.0 ? "-" : "", v, units[i]);
  return buf;
}

/// "3 lost, 2 resent" / "0" for the LOSS column, "-" without counters, "- lost" when only
/// RTPS_LOST is missing (the reader's participant does not publish it).
std::string loss_label(bool available, bool lost_available, uint64_t lost, uint64_t resent)
{
  if (!available) {return "-";}
  if (lost_available && lost == 0 && resent == 0) {return "0";}
  std::string s;
  if (!lost_available) {
    s += "- lost";
  } else if (lost) {
    s += std::to_string(lost) + " lost";
  }
  if (resent) {s += (s.empty() ? "" : ", ") + std::to_string(resent) + " resent";}
  return s;
}

/// "0.42 ms (max 1.30 ms)" for a pair, "0.42 ms" for a topic (the slowest pair's mean).
std::string latency_label(bool available, double mean, double max, bool with_max)
{
  if (!available) {return "-";}
  std::string s = human_seconds(mean);
  if (with_max) {s += " (max " + human_seconds(max) + ")";}
  return s;
}

/// "120", "9.9", ">=120" (#143): delivered samples per second of a pair; blank without one.
std::string rate_label(bool available, double per_s, bool lower_bound)
{
  if (!available) {return "";}
  char buf[32];
  if (per_s >= 100.0) {
    std::snprintf(buf, sizeof(buf), "%.0f", per_s);
  } else {
    std::snprintf(buf, sizeof(buf), "%.1f", per_s);
  }
  return std::string(lower_bound ? "\u2265" : "") + buf;
}

std::string measured_label(const Pair & p)
{
  if (!p.measured.available) {
    return "n/a";
  }
  // Nothing was sent because nothing had to be: the pair is delivered inside one process
  // (#201), so "delivered but unmeasured" would read like a measurement the tool missed.
  const auto & reasons = p.verdict.reasons;
  const bool intra =
    std::find(reasons.begin(), reasons.end(), "intra-process") != reasons.end();
  if (p.measured.transports.empty()) {
    if (!p.measured.delivered) {return "none";}
    return intra ? "none(intra-process)" : "none(delivered)";
  }
  std::vector<std::string> parts;
  for (auto t : p.measured.transports) {
    parts.push_back(to_string(t));
  }
  std::string s = join(parts, "+");
  if (p.measured.packets == 0) {
    // Packets before the observation, none during it. With a delivery proof the link is
    // not idle: the RTPS_SENT samples did not arrive (#149).
    if (!p.measured.delivered) {return s + " (idle)";}
    return s + (intra ? " (intra-process)" : " (unmeasured, delivered)");
  }
  s += " " + std::to_string(p.measured.packets) + "pkt " + human_bytes(p.measured.bytes, "B");
  return s;
}

bool has_code(const std::vector<std::string> & codes, const std::string & code)
{
  return std::find(codes.begin(), codes.end(), code) != codes.end();
}

/// "UDPv4 127.0.0.1:7413" / "SHM port 8169" (an SHM locator names a /dev/shm port, not
/// an address), with " (multicast)" for a group address.
std::string locator_text(const Locator & l, bool multicast = false)
{
  std::string s = to_string(l.kind);
  s += l.kind == LocatorKind::SHM ?
    " port " + std::to_string(l.port) :
    " " + printable(l.address) + ":" + std::to_string(l.port);
  if (multicast) {s += " (multicast)";}
  return s;
}

/// The --advise lines under a pair row: one "fix <code>: <remedy>" per reason / warning code
/// of the pair that has a remedy, reasons first, in the order the verdict lists them.
std::vector<std::string> fix_lines_for(const Pair & p)
{
  std::vector<std::string> out;
  for (const auto * codes : {&p.verdict.reasons, &p.verdict.warnings}) {
    for (const auto & c : *codes) {
      if (auto r = remedy(c)) {
        out.push_back("fix " + printable(c) + ": " + *r);
      }
    }
  }
  return out;
}

/// The --locators line under a pair row, empty when there is nothing to say. The word
/// "selected" only appears where a measured side is printed next to it.
std::string locators_line(const Pair & p, bool counts = true)
{
  const Verdict & v = p.verdict;
  if (v.transport == Transport::None) {return "";}

  // Fast DDS < 2.10 hid the locators of one side, on one host or across two (#430)
  const bool hidden = has_code(v.reasons, "same-host-locators-hidden") ||
    has_code(v.reasons, "local-locators-hidden");
  std::string selected;
  if (v.locator.kind != LocatorKind::Invalid) {
    selected = locator_text(v.locator, v.locator_multicast);
  } else if (hidden) {
    selected = to_string(v.transport) + " (hidden by Fast DDS < 2.10)";
  } else if (v.transport == Transport::DataSharing) {
    selected = "DATA_SHARING (no locator)";
  }

  const auto & mls = p.measured.locators;
  if (mls.empty()) {
    return selected.empty() ? "" : "locators: " + selected;
  }
  // One measured locator, and it is the one that was selected: say it once.
  if (mls.size() == 1 && v.locator.kind != LocatorKind::Invalid && mls[0].locator == v.locator) {
    return "locators: " + selected + " (selected = measured" +
           (counts ? ", " + std::to_string(mls[0].packets) + " pkt)" : ")");
  }
  std::vector<std::string> parts;
  for (const auto & ml : mls) {
    parts.push_back(
      locator_text(ml.locator) +
      (counts ? " (" + std::to_string(ml.packets) + " pkt)" : ""));
  }
  std::string measured = "measured " + join(parts, ", ");
  return selected.empty() ?
         "locators: " + measured :
         "locators: selected " + selected + " | " + measured;
}

std::vector<size_t> column_widths(const std::vector<std::vector<std::string>> & rows)
{
  std::vector<size_t> widths(rows.empty() ? 0 : rows[0].size(), 0);
  for (const auto & r : rows) {
    for (size_t i = 0; i < r.size() && i < widths.size(); ++i) {
      widths[i] = std::max(widths[i], visible_width(r[i]));
    }
  }
  return widths;
}

void emit_row(
  std::vector<std::string> & lines, const std::vector<std::string> & r,
  const std::vector<size_t> & widths, size_t max_width)
{
  std::string line;
  for (size_t i = 0; i < r.size(); ++i) {
    line += r[i];
    if (i + 1 < r.size()) {
      size_t w = i < widths.size() ? widths[i] : visible_width(r[i]);
      line += std::string(w - std::min(w, visible_width(r[i])) + 2, ' ');
    }
  }
  lines.push_back(truncate_visible(line, max_width));
}

/// What is left of `width` columns for the last cell of a row.
size_t room_for_last(const std::vector<size_t> & widths, size_t width)
{
  size_t start = 0;
  for (size_t i = 0; i + 1 < widths.size(); ++i) {
    start += widths[i] + 2;
  }
  return width - std::min(width, start);
}

/// The lines of `text`, each cut to the width.
std::vector<std::string> cut_lines(const std::string & text, size_t max_width)
{
  std::vector<std::string> out;
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    out.push_back(truncate_visible(line, max_width));
  }
  return out;
}

/// The lines of the foot that say what the table leaves out, the rows --top cut and the pairs
/// a filter hid (#283): on a short terminal they give way last (TableParts::foot_kept).
void keep_in_foot(TableParts & parts, size_t hidden_rows, const RenderOptions & opt)
{
  // The blank line over the foot is there for the rows (#366): a table without a row has no
  // header either, so its foot starts the output, or follows the blank line of the summary.
  auto & foot = parts.foot;
  if (parts.body.empty()) {
    foot.erase(
      foot.begin(),
      std::find_if(foot.begin(), foot.end(), [](const std::string & l) {return !l.empty();}));
  } else if (!foot.empty() && !foot.front().empty()) {
    foot.insert(foot.begin(), "");
  }
  std::vector<std::string> notes;
  if (hidden_rows > 0) {
    notes.push_back(truncate_visible(more_rows_note(hidden_rows), opt.max_width));
  }
  if (!opt.filter_note.empty()) {
    notes.push_back(truncate_visible(opt.filter_note, opt.max_width));
  }
  for (size_t i = 0; i < parts.foot.size(); ++i) {
    if (std::find(notes.begin(), notes.end(), parts.foot[i]) != notes.end()) {
      parts.foot_kept.push_back(i);
    }
  }
}

/// Mark column for --watch: "+" / "~" / "-" painted, or a space.
std::string mark_cell(char mark, bool color)
{
  switch (mark) {
    case '+': return paint("+", GREEN, color);
    case '~': return paint("~", YELLOW, color);
    case '-': return paint("-", DIM, color);
    default: return " ";
  }
}

/// Priority of a watch mark on a topic row: an appearance beats a change beats a removal.
int mark_rank(char mark)
{
  switch (mark) {
    case '+': return 3;
    case '~': return 2;
    case '-': return 1;
    default: return 0;
  }
}

char topic_mark(const TopicSummary & t, const WatchDecorations & w)
{
  char best = ' ';
  for (const auto & p : t.pairs) {
    auto it = w.marks.find(pair_key(t, p));
    if (it == w.marks.end()) {continue;}
    if (mark_rank(it->second) > mark_rank(best)) {best = it->second;}
  }
  return best;
}

// ---- service and action group rows (#84) -------------------------------------

using GroupMembers = std::vector<std::pair<const TopicSummary *, const Pair *>>;

/// Who is on one side of a group row. Service endpoints are absent from ros_discovery_info,
/// so an unnamed side is the normal case, not a failure: name it by the participant the row
/// is keyed on rather than by nothing.
std::string side_label(const Endpoint * e)
{
  if (e == nullptr) {
    return "-";
  }
  if (!e->node_name.empty()) {
    return printable(e->node_name);
  }
  return "prefix:" + printable(e->participant_guid_prefix.substr(0, 11)) + "..";
}

std::string group_topic_cell(const DisplayRow & r)
{
  const std::string kind = r.kind == TopicKind::Action ? "ACTION " : "SERVICE ";
  return kind + printable(r.name) + "  " + side_label(r.client) + " -> " +
         side_label(r.server);
}

/// What a folded row stands for (#286): the TYPE of the detailed view, after the name in the
/// simple one.
std::string folded_label(const DisplayRow & r)
{
  return "[" + std::to_string(r.folded) + " parameter / type description services]";
}

/// The kinds in the order of the table (#286): topics, actions, services, non-ROS topics.
int kind_rank(TopicKind kind)
{
  switch (kind) {
    case TopicKind::Topic: return 0;
    case TopicKind::Action: return 1;
    case TopicKind::Service: return 2;
    case TopicKind::Other: break;
  }
  return 3;
}

/// The topic, or the two sides of a service or action: its rows share the name, one for each
/// client-server pair.
std::string anchor_key(const DisplayRow & r)
{
  if (r.folded > 0) {
    return r.name + " " + r.replier;   // "<node>/* <server participant>"
  }
  return r.topic != nullptr ? r.name : r.name + " " + r.requester + " " + r.replier;
}

/// The rows of the table: display_rows(), folded unless -v or --no-fold says otherwise, the
/// kinds one after the other and by name inside a kind (#286), or by the key of --sort (#283),
/// or as an earlier frame had them (held_rows). All of them: --top cuts afterwards
/// (shown_rows), what a row says of the other rows of its service is said of these.
std::vector<DisplayRow> table_rows(const Snapshot & snap, const RenderOptions & opt)
{
  auto rows = display_rows(snap.topics);
  if (opt.fold && !(opt.verbose && !opt.simple)) {   // the simple view has no -v
    rows = fold_infrastructure_services(std::move(rows));
  }
  if (opt.order.sort) {sort_rows(rows, *opt.order.sort);}
  if (!opt.held_rows.empty()) {
    std::map<std::string, size_t> rank;
    for (size_t i = 0; i < opt.held_rows.size(); ++i) {
      rank.emplace(opt.held_rows[i], i);   // the first row of a key, as its anchor
    }
    const auto rank_of = [&rank](const DisplayRow & r) {
        const auto it = rank.find(anchor_key(r));
        return it != rank.end() ? it->second : rank.size();
      };
    std::stable_sort(
      rows.begin(), rows.end(), [&rank_of](const DisplayRow & a, const DisplayRow & b) {
        return rank_of(a) < rank_of(b);
      });
  }
  std::stable_sort(
    rows.begin(), rows.end(), [](const DisplayRow & a, const DisplayRow & b) {
      return kind_rank(a.kind) < kind_rank(b.kind);
    });
  return rows;
}

/// TableParts::row_keys of table_rows().
std::vector<std::string> row_keys(const std::vector<DisplayRow> & rows)
{
  std::vector<std::string> keys;
  keys.reserve(rows.size());
  for (const auto & r : rows) {
    keys.push_back(anchor_key(r));
  }
  return keys;
}

/// How many of table_rows() --top shows: the first ones (#283).
size_t shown_rows(const std::vector<DisplayRow> & rows, const RenderOptions & opt)
{
  return opt.order.top ? std::min(rows.size(), *opt.order.top) : rows.size();
}

/// A pair row of -v and what is printed under it.
struct PairLine
{
  std::vector<std::string> cells;
  std::vector<CodeItem> codes;
  bool reason{true};                 // the last cell is REASON, filled from `codes`; false for
                                     // a ghost and for a pair listed under its group
  std::string locator_line;          // --locators, "" when not shown
  std::string locators;              // --group: that line without the packet counts
  std::vector<std::string> fix_lines;   // --advise
  size_t more{0};                    // --group: "+N more" after this row
  bool member_of_group{false};       // --group: listed under the line of its group
  // --group
  std::string group_key;             // equal for the pairs one line can stand for
  bool own{false};                   // never in a group: an error, a warning, a "!" code, a
                                     // measurement to look at, a mark
  bool problem{false};               // own for another reason than its mark: these come first
  double latency_max{0.0};
  const TopicSummary * topic{nullptr};
  bool has_rate{false};
  bool rate_missing{false};          // statistics of its writer and of its reader, and no rate
  std::string member, hosts;         // of the group line: "request", "hostA -> hostB"
  bool latency_available{false};
  double latency{0.0};
};

/// The pair rows of one row of the table (-v).
using PairBlock = std::vector<PairLine>;

/// "199-231 µs", "950 µs-1.20 ms", or one value when the ends read the same.
std::string latency_range(double low, double high)
{
  const std::string a = human_seconds(low), b = human_seconds(high);
  if (a == b) {return a;}
  const auto unit = [](const std::string & v) {
      const auto at = v.rfind(' ');
      return at == std::string::npos ? std::string() : v.substr(at);
    };
  return (unit(a) == unit(b) ? a.substr(0, a.size() - unit(a).size()) : a) + "-" + b;
}

/// Whether the participant of `reader` reports the latency of its pairs, which their rate is
/// counted from (#352): it has a HISTORY_LATENCY writer. A document without the list of the
/// statistics writers says it by a sample of the participant. A reader started without
/// FASTDDS_STATISTICS has no rate, and that is not a measurement to look at.
bool reports_rate(const StatsData & stats, const Endpoint & reader)
{
  const std::string & prefix = reader.participant_guid_prefix;
  return stats.statistics_writers.empty() ?
         stats.participants_with_stats.count(prefix) > 0 :
         stats.statistics_writers.count({prefix, kStatsHistoryLatencyTopic}) > 0;
}

/// --group (#284): the pairs of a row with the same member and direction, transport, confidence,
/// codes and hosts (and the same --advise lines) under one line that says them once.
/// First the pairs that stand on their own, then the groups in the order of their first pair;
/// a group of one is its pair. `max` pairs of a group are listed (0: all of them). The ghosts
/// of --watch stay last.
PairBlock grouped(const PairBlock & block, size_t max, size_t label_cell, bool plain = false)
{
  PairBlock out;
  for (const bool problem : {true, false}) {   // then the pairs that only have a mark
    for (const auto & line : block) {
      if (line.reason && line.own && line.problem == problem) {out.push_back(line);}
    }
  }
  std::vector<std::vector<const PairLine *>> groups;
  for (const auto & line : block) {
    if (!line.reason || line.own) {continue;}
    const auto it = std::find_if(
      groups.begin(), groups.end(), [&line](const std::vector<const PairLine *> & g) {
        return g.front()->group_key == line.group_key;
      });
    if (it == groups.end()) {groups.push_back({&line});} else {it->push_back(&line);}
  }
  for (const auto & g : groups) {
    if (g.size() == 1) {
      out.push_back(*g.front());
      continue;
    }
    PairLine head = *g.front();
    size_t measured = 0;
    double low = 0.0, high = 0.0, worst = 0.0;
    for (const auto * line : g) {
      if (!line->latency_available) {continue;}
      low = measured ? std::min(low, line->latency) : line->latency;
      high = measured ? std::max(high, line->latency) : line->latency;
      worst = measured ? std::max(worst, line->latency_max) : line->latency_max;
      ++measured;
    }
    const std::string & label = head.cells[label_cell];
    head.cells[label_cell] = label.substr(0, label.find_first_not_of(' ')) +
      (head.member.empty() ? "" : head.member + " ") + std::to_string(g.size()) + " pairs" +
      (head.hosts.empty() ? "" : ", " + head.hosts);
    // TRANSPORT stays; LATENCY is the range of the means of the pairs and the highest of their
    // maxima, with how many of the pairs that is where not all of them are measured; their
    // other cells are their own
    head.cells[label_cell + 2] = measured == 0 ? "-" : plain ? latency_range(low, high) :
      latency_range(low, high) + " (max " + human_seconds(worst) +
      (measured < g.size() ?
      ", " + std::to_string(measured) + " of " + std::to_string(g.size()) : "") + ")";
    for (size_t i = label_cell + 3; i < head.cells.size(); ++i) {
      head.cells[i].clear();
    }
    // --locators: one line for the group when its pairs have the same locators, else each
    // pair keeps its own. The packets are counted per pair (--stats), so the line of the
    // group has none: they are in the MEASURED cell of each pair.
    const bool one_locator = std::all_of(
      g.begin(), g.end(), [&head](const PairLine * line) {
        return line->locators == head.locators;
      });
    head.locator_line = one_locator ? head.locators : std::string();
    out.push_back(head);
    const size_t shown = max == 0 ? g.size() : std::min(max, g.size());
    for (size_t i = 0; i < shown; ++i) {
      PairLine line = *g[i];
      line.cells[label_cell].insert(0, "  ");
      line.cells.pop_back();   // the codes are on the line of the group
      line.reason = false;
      line.member_of_group = true;
      if (one_locator) {line.locator_line.clear();}
      line.fix_lines.clear();
      out.push_back(line);
    }
    out.back().more = g.size() - shown;
  }
  for (const auto & line : block) {
    if (!line.reason) {out.push_back(line);}
  }
  return out;
}

/// The headings of a table with rows of more than one kind (#286): "topics:", "actions:",
/// "services:", "non-ROS topics:", and "removed:" over the rows of what is gone (a topic,
/// or a member topic of a service or an action). A table of one kind has none. A heading
/// is a line of the body, after a blank line unless it is the first; the block of the row
/// under it starts at the heading (RowAnchor), so the blank line ends the block above.
class KindHeadings
{
public:
  KindHeadings(const std::vector<DisplayRow> & rows, const RenderOptions & opt)
  : opt_(opt)
  {
    for (const auto & r : rows) {
      shown_ = shown_ || r.kind != rows.front().kind;
    }
  }

  /// Before the row `r`: the heading of its kind, when `r` is the first row of it. Returns
  /// the line of the body where the block of `r` starts.
  size_t before(const DisplayRow & r, std::vector<std::string> & body)
  {
    static const char * const kNames[] = {"topics:", "actions:", "services:", "non-ROS topics:"};
    const int rank = kind_rank(r.kind);
    return heading(rank, kNames[rank], body);
  }

  /// The same before a row of what is gone.
  size_t before_removed(std::vector<std::string> & body)
  {
    return heading(4, "removed:", body);
  }

private:
  size_t heading(int rank, const char * text, std::vector<std::string> & body)
  {
    if (shown_ && rank != last_) {
      if (last_ >= 0) {body.push_back("");}
      body.push_back(truncate_visible(paint(text, BOLD, opt_.color), opt_.max_width));
      last_ = rank;
      return body.size() - 1;
    }
    last_ = rank;
    return body.size();
  }

  const RenderOptions & opt_;
  bool shown_{false};
  int last_{-1};   // the rank of the row before, -1 at the start
};

std::string direction_transports(const GroupMembers & members, bool likely, bool color)
{
  if (members.empty()) {
    return "-";
  }
  std::vector<Transport> order;
  std::set<Transport> errors;
  for (const auto & m : members) {
    const Transport t = m.second->verdict.transport;
    if (std::find(order.begin(), order.end(), t) == order.end()) {
      order.push_back(t);
    }
    if (has_error(m.second->verdict)) {errors.insert(t);}
  }
  std::string out;
  for (size_t i = 0; i < order.size(); ++i) {
    if (i) {out += "|";}
    out += paint(
      to_string(order[i]) + (likely ? "?" : ""),
      ansi_for(order[i], errors.count(order[i]) > 0), color);
  }
  return out;
}

/// "UDPv4 -> SHM": what the client sends, and what comes back. Members that disagree print
/// their distinct values joined; one member that is only likely makes the whole row likely,
/// because a row that reads certain while a member is not would claim more than was proven.
std::string group_transports(const DisplayRow & r, bool color)
{
  bool likely = false;
  for (const auto * dir : {&r.to_server, &r.to_client}) {
    for (const auto & m : *dir) {
      likely = likely || m.second->verdict.confidence == Confidence::Likely;
    }
  }
  return direction_transports(r.to_server, likely, color) + " -> " +
         direction_transports(r.to_client, likely, color);
}

std::vector<CodeItem> group_reasons(const DisplayRow & r)
{
  std::vector<CodeItem> out;
  for (const auto * t : r.unpaired_members) {
    add_codes(out, t->unmatched_reasons, false);
  }
  for (const auto * dir : {&r.to_server, &r.to_client}) {
    for (const auto & m : *dir) {
      add_codes(out, m.second->verdict);
    }
  }
  return ordered_codes(out);
}

char row_mark(const DisplayRow & r, const WatchDecorations & w)
{
  if (r.topic != nullptr) {
    return topic_mark(*r.topic, w);
  }
  char best = ' ';
  for (const auto * dir : {&r.to_server, &r.to_client}) {
    for (const auto & m : *dir) {
      auto it = w.marks.find(pair_key(*m.first, *m.second));
      if (it == w.marks.end()) {continue;}
      if (mark_rank(it->second) > mark_rank(best)) {best = it->second;}
    }
  }
  return best;
}

/// The removed pairs whose topic is gone too: each gets a topic row of its own.
std::vector<const GhostPair *> orphan_ghosts(const Snapshot & snap, const WatchDecorations * watch)
{
  std::vector<const GhostPair *> out;
  if (!watch) {return out;}
  for (const auto & g : watch->ghosts) {
    const bool found = std::any_of(
      snap.topics.begin(), snap.topics.end(),
      [&](const TopicSummary & t) {return t.display_topic == g.key.topic;});
    if (!found) {out.push_back(&g);}
  }
  return out;
}

}  // namespace

namespace
{
/// The line of the kernel counters (#252). An unknown counter is "n/a", never 0.
void render_host(std::ostream & os, const HostCounters & h, bool color)
{
  const auto number = [](const std::optional<uint64_t> & n) {
      return n ? std::to_string(*n) : std::string("n/a");
    };
  // Without IPv6 its counters are absent and not mentioned. Once some counter is said to be
  // unknown it may be one of them (one that went backwards, say): then they are not left out.
  const bool some_unknown = std::find(
    h.warnings.begin(), h.warnings.end(), "host-counters-unreadable") != h.warnings.end();
  const auto counts = [&number, some_unknown](
    const std::optional<uint64_t> & v4, const std::optional<uint64_t> & v6) {
      return number(v4) + (v6 || some_unknown ? " (IPv6 " + number(v6) + ")" : "");
    };
  char window[32];
  std::snprintf(window, sizeof(window), "%.1f", h.window_s);
  os << paint("host: ", BOLD, color) << "this network namespace over " << window
     << " s: UDP receive-buffer drops " << counts(h.udp.rcvbuf_errors, h.udp6.rcvbuf_errors)
     << ", send-buffer errors " << counts(h.udp.sndbuf_errors, h.udp6.sndbuf_errors)
     << ", failed IP reassemblies " << counts(h.ip.reasm_fails, h.ip6.reasm_fails)
     << " | net.core.rmem_max "
     << (h.rmem_max ? std::to_string(*h.rmem_max) : std::string("unreadable here"));
  if (const auto excess = profile_excess_text(h); !excess.empty()) {
    os << " | profile requests " << excess;
  }
  if (const auto unknown = whitelist_unknown_text(h); !unknown.empty()) {
    os << " | unknown in the profile's interface whitelist: " << printable(unknown);
  }
  if (const auto fragments = fragmentation_text(h); !fragments.empty()) {
    os << " | UDP datagrams in many IP fragments: " << printable(fragments);
  }
  if (const auto multicast = multicast_text(h); !multicast.empty()) {
    os << " | interfaces that carry multicast: " << multicast;
  }
  os << " | sockets of " << h.participants_checked << " of "
     << h.participants_checked + h.participants_unchecked << " participant(s) checked";
  if (h.other_host_participants) {
    os << "; " << h.other_host_participants << " on another host id: run the tool there";
  }
  os << "\n";
  for (const auto & w : h.warnings) {
    os << "  " << paint_code({w, true, severity(w)}, color);
    if (w == "udp-receive-buffer-overflow") {
      for (size_t i = 0; i < h.overflows.size(); ++i) {
        os << (i ? "; " : ": ") << overflow_text(printable(h.overflows[i]));
      }
    } else if (w == "ip-reassembly-failed") {
      os << ": may not be DDS traffic";
    } else if (w == "host-counters-unreadable") {
      os << ": n/a is unknown, not 0";
    } else if (w == "socket-buffer-too-small") {
      os << ": the kernel caps the request, the sockets get less";
    } else if (w == "interface-whitelist-unknown") {
      os << ": no interface here has the entry, Fast DDS leaves it out";
    } else if (w == "udp-fragmentation-heavy") {
      os << ": one lost fragment loses the whole datagram";
    } else if (w == "multicast-unavailable") {
      os << ": SIMPLE discovery finds other hosts by multicast";
    }
    os << "\n";
  }
}

/// The line of the discovery summary (#253).
void render_discovery_load(
  std::ostream & os, const DiscoveryLoad & d, bool statistics, bool color)
{
  const auto counted = [](uint64_t n, const char * one, const char * many) {
      return std::to_string(n) + " " + (n == 1 ? one : many);
    };
  os << paint("discovery: ", BOLD, color) << counted(d.participants, "participant", "participants");
  if (!d.protocols.empty()) {
    os << " (";
    bool first = true;
    for (const auto & kv : d.protocols) {
      if (!first) {os << ", ";}
      first = false;
      if (d.protocols.size() > 1) {os << kv.second << " ";}
      os << (kv.first.empty() ? "type not announced" : printable(kv.first));
    }
    os << ")";
  }
  if (d.processes && d.hosts) {
    os << " in " << counted(*d.processes, "process", "processes") << " on "
       << counted(*d.hosts, "host", "hosts");
  }
  os << ", " << counted(d.participant_pairs, "pair", "pairs") << ", "
     << counted(d.endpoints, "endpoint", "endpoints");
  if (!d.traffic && statistics && d.participants > 0) {
    os << " | metatraffic not measured: no participant reports RTPS_SENT";
  } else if (d.traffic && d.traffic->window_s > 0.0) {
    const auto & t = *d.traffic;
    const auto rate = [&t](double bytes) {return human_bytes(bytes / t.window_s, "B/s");};
    char window[32];
    std::snprintf(window, sizeof(window), "%.1f", t.window_s);
    os << " | metatraffic " << (t.lower_bound ? "at least " : "")
       << rate(t.sent.multicast.bytes + t.sent.unicast.bytes) << " (multicast "
       << rate(t.sent.multicast.bytes) << "), to this tool " << rate(t.sent.to_tool.bytes)
       << ", other " << rate(t.sent.other.bytes) << " over " << window << " s";
    if (t.participants_reporting < d.participants) {
      os << ", " << t.participants_reporting << " of " << d.participants << " reporting";
    }
  }
  os << "\n";
  for (const auto & w : d.warnings) {
    os << "  " << paint_code({printable(w), true, severity(w)}, color);
    if (w == "discovery-participants-high") {
      os << ": " << kDiscoveryParticipantsHigh
         << " or more SIMPLE participants, each discovers every other one";
    } else if (w == "discovery-multicast-over-wifi") {
      os << ": SIMPLE participants of this host use multicast discovery on a Wi-Fi"
         << " interface";
    } else if (w == "discovery-traffic-dominant") {
      os << ": more metatraffic than everything else the nodes sent, 10 kB/s or more";
    }
    os << "\n";
  }
}
}  // namespace

std::string TableParts::text() const
{
  std::string out;
  for (const auto * part : {&head, &body, &foot, &legend}) {
    for (const auto & line : *part) {
      out += line;
      out += '\n';
    }
  }
  return out;
}

std::string render_table(const Snapshot & snap, const RenderOptions & opt)
{
  return render_table_parts(snap, opt).text();
}

namespace
{

/// The line under "(no endpoints discovered ...)" of a live view.
std::string empty_hint(const Snapshot & snap)
{
  const size_t secured = snap.discovery.participants_need_security;
  if (secured > 0) {   // #649
    return "check: " + std::to_string(secured) +
           (secured == 1 ? " participant uses" : " participants use") +
           " DDS Security, the tool needs ROS_SECURITY_* too";
  }
  return "check: ROS_DOMAIN_ID, and RMW_IMPLEMENTATION=rmw_fastrtps_cpp on the nodes";
}

// ---- the simple view (#299) ----------------------------------------------------

/// `text` broken at spaces into lines of at most `width` columns (0 = one line); the lines
/// after the first are indented by `hang`. A word is never broken.
std::vector<std::string> wrapped(
  const std::string & indent, const std::string & text, const std::string & hang, size_t width)
{
  std::vector<std::string> out;
  std::string line = indent;
  bool empty = true;
  std::istringstream in(text);
  std::string word;
  while (in >> word) {
    if (!empty && width > 0 && visible_width(line) + 1 + visible_width(word) > width) {
      out.push_back(line);
      line = hang;
      empty = true;
    }
    line += (empty ? "" : " ") + word;
    empty = false;
  }
  out.push_back(line);
  return out;
}

/// The transports and the pairs of one row of the simple view.
struct RowPairs
{
  std::vector<std::pair<const TopicSummary *, const Pair *>> pairs;
  std::vector<PairVerdict> verdicts;   // parallel to pairs
};

RowPairs row_pairs(const DisplayRow & r)
{
  RowPairs out;
  if (r.topic != nullptr) {
    for (const auto & p : r.topic->pairs) {
      out.pairs.push_back({r.topic, &p});
    }
  } else {
    for (const auto * dir : {&r.to_server, &r.to_client}) {
      out.pairs.insert(out.pairs.end(), dir->begin(), dir->end());
    }
  }
  for (const auto & m : out.pairs) {
    out.verdicts.push_back(pair_verdict(m.second->verdict));
  }
  return out;
}

/// Whether another row of the same service or action has the side that `r` lacks. A row of an
/// action that only goes to the client is not a client: `ros2 topic echo` reads the feedback too.
bool other_side_elsewhere(const DisplayRow & r, const std::vector<DisplayRow> & rows)
{
  for (const auto & other : rows) {
    if (other.topic != nullptr || other.kind != r.kind || other.name != r.name) {continue;}
    const bool only_listens = r.client == nullptr && other.kind == TopicKind::Action &&
      other.to_server.empty() && !other.to_client.empty();
    const auto * side = r.server == nullptr ? other.server : other.client;
    if (side != nullptr && !only_listens) {return true;}
  }
  return false;
}

/// The VERDICT cell: the worst pair decides.
std::string verdict_cell(
  const DisplayRow & r, const RowPairs & rp, const std::vector<DisplayRow> & rows, bool color)
{
  if (rp.pairs.empty()) {
    std::string text;
    if (r.topic == nullptr) {
      text = other_side_elsewhere(r, rows) ? "not matched" :
        r.server == nullptr ? "no server" : "no client";
    } else {
      for (const char * code : {"no-matching-writer", "no-matching-reader"}) {
        if (text.empty() && has_code(r.topic->unmatched_reasons, code)) {
          text = code_sentence(code);
        }
      }
    }
    return text.empty() ? "-" : text;
  }
  Level worst = Level::Ok;
  for (const auto & v : rp.verdicts) {
    worst = std::max(worst, v.level);
  }
  size_t count = 0;
  bool one_phrase = true;
  for (const auto & v : rp.verdicts) {
    if (v.level == worst) {++count;}
    one_phrase = one_phrase && v.phrase == rp.verdicts.front().phrase;
  }
  if (worst == Level::Ok || worst == Level::Likely) {
    if (r.topic == nullptr && r.to_client.empty()) {
      return paint("no way back", YELLOW, color);
    }
    // an action has feedback and status, the only members that are shown without --all
    if (r.topic == nullptr && r.kind == TopicKind::Service && r.to_server.empty()) {
      return paint("no way to the server", YELLOW, color);
    }
    std::string text = worst == Level::Ok ? "ok" : "ok?";
    if (one_phrase) {text += ": " + rp.verdicts.front().phrase;}
    return paint(text, worst == Level::Ok ? GREEN : nullptr, color);
  }
  std::string text = worst == Level::Error ? "no communication" : "warning";
  if (count < rp.verdicts.size()) {
    text += ": " + std::to_string(count) + " of " + std::to_string(rp.verdicts.size()) + " pairs";
  }
  return paint(text, worst == Level::Error ? RED : YELLOW, color);
}

class SimpleLines
{
public:
  explicit SimpleLines(const RenderOptions & opt)
  : opt_(opt) {}

  /// "! text (code)" and, the first time the code comes up, its remedy.
  void problem(
    std::vector<std::string> & lines, const std::string & indent, const std::string & text,
    const std::string & code)
  {
    const std::string hang = indent + "  ";
    auto out = wrapped(indent, "! " + text, hang, opt_.wrap_width);
    out.front().replace(
      indent.size(), 1, paint("!", severity(code) == Severity::Error ? RED : YELLOW, opt_.color));
    const auto fix = remedy(code);
    if (fix && fixed_.insert(code).second) {
      const auto more = wrapped(hang, "fix: " + *fix, hang + "  ", opt_.wrap_width);
      out.insert(out.end(), more.begin(), more.end());
    }
    for (const auto & line : out) {
      lines.push_back(truncate_visible(line, opt_.max_width));
    }
  }

  void note(std::vector<std::string> & lines, const std::string & text)
  {
    for (const auto & line : wrapped("", "note: " + text, "  ", opt_.wrap_width)) {
      lines.push_back(truncate_visible(line, opt_.max_width));
    }
  }

private:
  const RenderOptions & opt_;
  std::set<std::string> fixed_;   // the codes whose remedy was printed
};

std::string sentence_with_code(const std::string & code)
{
  const std::string sentence = code_sentence(code);
  return sentence.empty() ? printable(code) : sentence + " (" + printable(code) + ")";
}

/// The warnings of the machine, the statistics, shared memory, host and discovery blocks: the
/// `!` lines go to `end`, the info ones to `notes` (shared by the simple view and a terminal's
/// detailed table).
void machine_lines(
  const Snapshot & snap, SimpleLines & simple, std::vector<std::string> & end,
  std::vector<std::string> & machine_notes)
{
  const auto machine = [&](const char * block, const std::string & code) {
      if (severity(code) == Severity::Info) {
        std::string note = block + (": " + sentence_with_code(code));
        if (code == "udp-fragmentation-heavy") {
          const auto fragments = fragmentation_text(snap.host);
          if (!fragments.empty()) {note += ": " + printable(fragments);}
        }
        machine_notes.push_back(std::move(note));
        return;
      }
      std::string text = block + (": " + sentence_with_code(code));
      if (code == "udp-receive-buffer-overflow") {
        for (size_t i = 0; i < snap.host.overflows.size(); ++i) {
          text += (i ? "; " : ": ") + overflow_text(printable(snap.host.overflows[i]));
        }
      } else if (code == "socket-buffer-too-small" && !profile_excess_text(snap.host).empty()) {
        text += ": profile requests " + profile_excess_text(snap.host);
      } else if (code == "interface-whitelist-unknown") {
        const auto unknown = whitelist_unknown_text(snap.host);
        if (!unknown.empty()) {text += ": " + printable(unknown);}
      }
      simple.problem(end, "", text, code);
    };
  if (snap.stats.enabled) {
    for (const auto & w : snap.stats.warnings) {
      machine("statistics", w);
    }
  }
  if (snap.shm.available) {
    for (const auto & w : snap.shm.warnings) {
      machine("shared memory", w);
    }
  }
  if (snap.host.present) {
    for (const auto & w : snap.host.warnings) {
      machine("host", w);
    }
  }
  if (snap.discovery_load) {
    for (const auto & w : snap.discovery_load->warnings) {
      machine("discovery", w);
    }
  }
}

/// Cuts the cells of column `column` so that the rows fit `width`, down to 12 columns.
void fit_column(std::vector<std::vector<std::string>> & rows, size_t column, size_t width)
{
  const size_t kMin = 12;
  const auto widths = column_widths(rows);
  size_t total = 0;
  for (size_t i = 0; i < widths.size(); ++i) {
    total += widths[i] + (i + 1 < widths.size() ? 2 : 0);
  }
  if (width == 0 || total <= width || widths[column] <= kMin) {return;}
  const size_t excess = total - width;
  const size_t room = widths[column] > excess + kMin ? widths[column] - excess : kMin;
  for (auto & row : rows) {
    if (visible_width(row[column]) <= room) {continue;}
    const bool painted = row[column].find('\033') != std::string::npos;
    row[column] = truncate_visible(row[column], room);
    if (!painted) {row[column].resize(row[column].rfind('\033'));}   // a reset was appended
  }
}

TableParts render_simple_parts(const Snapshot & snap, const RenderOptions & opt)
{
  TableParts parts;
  const bool color = opt.color;
  const WatchDecorations * watch = opt.watch;

  // all_rows: what --top hides is still there for a row to refer to, as the other row of a
  // service that makes this one "not matched" and not "no client"
  auto all_rows = table_rows(snap, opt);
  parts.row_keys = row_keys(all_rows);
  const size_t hidden_rows = all_rows.size() - shown_rows(all_rows, opt);
  const std::vector<DisplayRow> drows(all_rows.begin(), all_rows.end() - hidden_rows);
  // The notes of the foot are of the whole table, as the summary line is (#366): the pairs
  // of the rows --top hides are counted too, and their `?` has its line.
  std::vector<RowPairs> row_verdicts;   // of all_rows
  std::map<std::string, size_t> notes;   // code -> pairs
  bool any_likely = false, unmeasured = true;
  for (const auto & r : all_rows) {
    row_verdicts.push_back(row_pairs(r));
    const auto & rp = row_verdicts.back();
    for (size_t k = 0; k < rp.pairs.size(); ++k) {
      for (const auto & code : rp.verdicts[k].notes) {
        ++notes[code];
      }
      const auto & v = rp.pairs[k].second->verdict;
      if (v.confidence != Confidence::Likely) {continue;}
      any_likely = true;
      unmeasured = unmeasured && has_code(v.reasons, "datasharing-unverified-by-traffic");
    }
  }
  std::vector<std::vector<std::string>> rows = {
    {"TOPIC", "PUBS", "SUBS", "TRANSPORT", "LATENCY", "LOSS", "VERDICT"}};
  bool any_latency = false, any_loss = false;
  for (const auto & r : drows) {
    const auto & rp = row_verdicts[&r - drows.data()];
    std::string latency, loss;
    std::vector<std::string> row;
    if (r.topic != nullptr) {
      const auto & t = *r.topic;
      latency = latency_label(
        snap.stats.enabled && t.latency_available, t.latency, t.latency, false);
      loss = loss_label(
        snap.stats.enabled && t.reliability_available, t.lost_available, t.lost_packets,
        t.resent);
      row = {
        printable(t.display_topic), std::to_string(t.writers.size()),
        std::to_string(t.readers.size()), aggregate_transports(t, color)};
    } else {
      const GroupStats g = group_stats(r);
      latency = latency_label(
        snap.stats.enabled && g.latency_available, g.latency, g.latency, false);
      loss = loss_label(
        snap.stats.enabled && g.reliability_available, g.lost_available, g.lost_packets,
        g.resent);
      row = {
        group_topic_cell(r) + (r.folded > 0 ? "  " + folded_label(r) : ""),
        std::to_string(r.to_server.size()),
        std::to_string(r.to_client.size()), group_transports(r, color)};
    }
    any_latency = any_latency || latency != "-";
    any_loss = any_loss || loss != "-";
    row.insert(row.end(), {latency, loss, verdict_cell(r, rp, all_rows, color)});
    rows.push_back(row);
  }
  const auto orphans = orphan_ghosts(snap, watch);
  for (const auto * g : orphans) {
    const std::vector<std::string> row = {
      paint(printable(g->key.topic), DIM, color), "-", "-", paint(g->transport_label, DIM, color),
      "-", "-",
      paint("(removed)", DIM, color)};
    rows.push_back(row);
  }
  for (size_t i = 0; i < rows.size(); ++i) {
    auto & row = rows[i];
    if (!any_loss) {row.erase(row.begin() + 5);}
    if (!any_latency) {row.erase(row.begin() + 4);}
    if (!watch) {continue;}
    char mark = ' ';
    if (i > drows.size()) {
      mark = '-';
    } else if (i > 0) {
      mark = row_mark(drows[i - 1], *watch);
    }
    row.insert(row.begin(), mark_cell(mark, color));
  }
  fit_column(rows, watch ? 1 : 0, opt.fit_width);
  const auto widths = column_widths(rows);

  const auto emit_body_row = [&](const std::vector<std::string> & row) {
      if (watch && row[0] != mark_cell(' ', color)) {parts.marked.push_back(parts.body.size());}
      emit_row(parts.body, row, widths, opt.max_width);
    };
  if (rows.size() > 1) {emit_row(parts.head, rows[0], widths, opt.max_width);}
  SimpleLines simple(opt);
  const std::string indent(watch ? 5 : 2, ' ');
  KindHeadings headings(drows, opt);
  for (size_t i = 0; i < drows.size(); ++i) {
    const size_t start = headings.before(drows[i], parts.body);
    parts.anchors.push_back({start, anchor_key(drows[i]), false});
    emit_body_row(rows[i + 1]);
    const auto & rp = row_verdicts[i];
    // one line for each code: its first pair, the others counted
    struct Problem
    {
      const Finding * finding;
      size_t first;
      size_t pairs;
    };
    std::vector<Problem> problems;
    for (size_t k = 0; k < rp.pairs.size(); ++k) {
      for (const auto & f : rp.verdicts[k].findings) {
        const auto it = std::find_if(
          problems.begin(), problems.end(),
          [&f](const Problem & p) {return p.finding->code == f.code;});
        if (it == problems.end()) {problems.push_back({&f, k, 1});} else {++it->pairs;}
      }
    }
    std::stable_sort(
      problems.begin(), problems.end(), [](const Problem & a, const Problem & b) {
        return a.finding->severity > b.finding->severity;
      });
    for (const auto & p : problems) {
      const auto & [topic, pair] = rp.pairs[p.first];
      const std::string member = printable(member_label(*topic));
      std::string text = (member.empty() ? "" : member + " ") +
        endpoint_label(snap, *pair->writer, opt) + " -> " +
        endpoint_label(snap, *pair->reader, opt);
      if (p.pairs > 1) {
        text += " (+" + std::to_string(p.pairs - 1) + (p.pairs == 2 ? " more pair)" :
          " more pairs)");
      }
      text += ": " + printable(p.finding->sentence);
      if (p.finding->sentence != p.finding->code) {text += " (" + printable(p.finding->code) + ")";}
      simple.problem(parts.body, indent, text, p.finding->code);
    }
  }
  for (size_t i = 0; i < orphans.size(); ++i) {
    const size_t start = headings.before_removed(parts.body);
    parts.anchors.push_back({start, orphans[i]->key.topic, true});
    emit_body_row(rows[drows.size() + 1 + i]);
  }

  auto & foot = parts.foot;
  if (watch && !watch->summary.empty()) {
    foot.push_back("");
    foot.push_back(
      truncate_visible(paint("changes: ", BOLD, color) + watch->summary, opt.max_width));
  }
  if (hidden_rows > 0) {
    if (foot.empty() && !drows.empty()) {foot.push_back("");}
    foot.push_back(truncate_visible(more_rows_note(hidden_rows), opt.max_width));
  }
  if (!opt.filter_note.empty()) {
    if (foot.empty() && !snap.topics.empty()) {foot.push_back("");}
    foot.push_back(truncate_visible(opt.filter_note, opt.max_width));
  } else if (snap.topics.empty()) {
    foot.push_back(
      truncate_visible(
        "(no endpoints discovered in domain " + std::to_string(snap.domain) + ")",
        opt.max_width));
    if (opt.live && snap.endpoints.empty()) {
      foot.push_back(
        truncate_visible(
          empty_hint(snap),
          opt.max_width));
    }
  }

  std::vector<std::string> end;
  std::vector<std::string> machine_notes;
  machine_lines(snap, simple, end, machine_notes);
  for (const auto & [code, pairs] : notes) {
    simple.note(
      end, std::to_string(pairs) + (pairs == 1 ? " pair: " : " pairs: ") +
      sentence_with_code(code));
  }
  for (const auto & text : machine_notes) {
    simple.note(end, text);
  }
  if (any_likely) {
    end.push_back(
      truncate_visible(
        opt.live && unmeasured && !snap.stats.enabled ?
        "?: likely, not certain; a measurement (--stats) can confirm it" :
        "?: likely, not certain; --explain says why", opt.max_width));
  }
  if (opt.hint && !snap.topics.empty()) {
    end.push_back(
      truncate_visible(
        "details: -v  (pairs, types, reason codes; --explain says what they mean)",
        opt.max_width));
  }
  if (!end.empty()) {
    foot.push_back("");
    foot.insert(foot.end(), end.begin(), end.end());
  }
  keep_in_foot(parts, hidden_rows, opt);
  return parts;
}

/// The summary on top of the head (#285), and a blank line between it and the header.
void prepend_summary(TableParts & parts, const Snapshot & snap, const RenderOptions & opt)
{
  if (!opt.summary || snap.topics.empty()) {return;}
  auto lines = summary_lines(view_summary(snap, opt), opt);
  lines.push_back("");
  parts.head.insert(parts.head.begin(), lines.begin(), lines.end());
  parts.summary = lines.size();
}

/// The width of the rows as emit_row() writes them.
size_t rows_width(const std::vector<std::vector<std::string>> & rows)
{
  const auto widths = column_widths(rows);
  size_t width = 0;
  for (const size_t w : widths) {
    width += w + 2;
  }
  return width - std::min<size_t>(width, 2);
}

/// --matrix (#285): the header of the readers' entities, a row per writers' entity, then the
/// changes and what the filters left. A row is a block to scroll by, as a topic is.
TableParts render_matrix_parts(const Snapshot & snap, const RenderOptions & opt)
{
  const MatrixAxis axis = *opt.matrix;
  const bool whole = axis == MatrixAxis::Host || opt.matrix_max == 0;
  const std::optional<size_t> limit =
    whole ? std::nullopt : std::optional<size_t>(opt.matrix_max);
  const auto grid = [&](const Matrix & m) {
      std::vector<std::vector<std::string>> rows;
      rows.push_back({"from \\ to"});
      for (const auto & c : m.columns) {
        rows.front().push_back(printable(c));
      }
      for (size_t r = 0; r < m.rows.size(); ++r) {
        rows.push_back({printable(m.rows[r])});
        for (const auto & cell : m.cells[r]) {
          rows.back().push_back(matrix_cell_text(cell, snap.stats.enabled, opt.color));
        }
      }
      return rows;
    };
  Matrix m = build_matrix(snap, opt, axis, limit, limit);
  auto rows = grid(m);
  if (!whole && opt.fit_width > 0) {
    // on a terminal the columns with the fewest pairs give way to "+N more" until it fits;
    // one column alone may, as "+1 more" is narrower than most names (#359)
    size_t kept = m.columns.size() - (m.folded_columns > 0 ? 1 : 0);
    while (kept > 0 && rows_width(rows) > opt.fit_width) {
      m = build_matrix(snap, opt, axis, limit, --kept, true);
      rows = grid(m);
    }
  }
  TableParts parts;
  if (m.pairs > 0) {
    const auto widths = column_widths(rows);
    emit_row(parts.head, rows.front(), widths, opt.max_width);
    for (size_t r = 1; r < rows.size(); ++r) {
      parts.anchors.push_back({parts.body.size(), m.rows[r - 1], false});
      emit_row(parts.body, rows[r], widths, opt.max_width);
    }
  }
  auto & foot = parts.foot;
  const auto add = [&](const std::string & line) {
      foot.push_back(truncate_visible(line, opt.max_width));
    };
  if (opt.watch && !opt.watch->summary.empty()) {
    foot.push_back("");
    add(paint("changes: ", BOLD, opt.color) + opt.watch->summary);
  }
  if (m.folded_rows + m.folded_columns > 0) {
    if (foot.empty()) {foot.push_back("");}
    add(
      "+N more: the " + std::string(axis == MatrixAxis::Node ? "nodes" : "processes") +
      " with the fewest pairs (--matrix-all shows them all)");
  }
  if (!opt.filter_note.empty()) {
    if (foot.empty() && m.pairs > 0) {foot.push_back("");}
    add(opt.filter_note);
  } else if (snap.topics.empty()) {
    add("(no endpoints discovered in domain " + std::to_string(snap.domain) + ")");
    if (opt.live && snap.endpoints.empty()) {
      add(empty_hint(snap));
    }
  } else if (m.pairs == 0) {
    add("(no writer -> reader pairs)");
  }
  keep_in_foot(parts, 0, opt);
  prepend_summary(parts, snap, opt);
  return parts;
}

}  // namespace

ViewSummary view_summary(const Snapshot & snap, const RenderOptions & opt)
{
  ViewSummary s;
  // the numbers of `doctor`, by the function that counts them for it
  const DoctorReport report = doctor_report(snap, snap.stats.enabled);
  s.topics = report.topics;
  s.pairs = report.pairs;
  for (const auto & p : report.problems) {
    if (p.severity == Severity::Error) {++s.errors;}
    if (p.severity == Severity::Warning) {++s.warnings;}
  }
  std::map<Transport, ViewSummary::TransportCount> by_transport;
  for (const auto & t : snap.topics) {
    for (const auto & p : t.pairs) {
      auto & count = by_transport[p.verdict.transport];
      count.transport = p.verdict.transport;
      ++count.pairs;
      count.error = count.error || has_error(p.verdict);
    }
  }
  const auto node_of = participant_nodes(snap);   // participant -> a node name of its endpoints
  for (const auto & kv : by_transport) {
    s.transports.push_back(kv.second);
  }
  std::stable_sort(
    s.transports.begin(), s.transports.end(),
    [](const ViewSummary::TransportCount & a, const ViewSummary::TransportCount & b) {
      const bool a_none = a.transport == Transport::None, b_none = b.transport == Transport::None;
      return a_none != b_none ? b_none : a.pairs > b.pairs;
    });
  std::set<std::string> hosts, nodes;
  for (const auto & t : snap.topics) {
    for (const auto * side : {&t.writers, &t.readers}) {
      for (const auto * e : *side) {
        hosts.insert(host_label(snap, *e, opt));
        nodes.insert(node_identity(*e, node_of));
      }
    }
  }
  s.hosts = hosts.size();
  s.nodes = nodes.size();
  return s;
}

std::string matrix_cell_text(const MatrixCell & cell, bool stats, bool color)
{
  if (cell.pairs == 0) {return "-";}
  std::string text;
  for (const auto & e : cell.transports) {
    const bool error = e.level == Level::Error;
    text += (text.empty() ? "" : ", ") +
      paint(to_string(e.transport), ansi_for(e.transport, error), color) + " " +
      std::to_string(e.pairs);
    if (e.level >= Level::Warning) {text += paint("!", error ? RED : YELLOW, color);}
  }
  if (stats && cell.lost > 0) {text += ", " + std::to_string(cell.lost) + " lost";}
  return text;
}

namespace
{
/// `line` for the foot: where it is wider than a terminal (one-shot) it is broken at its
/// ` | ` into lines of their own, the later ones indented by `hang`, so nothing is lost
/// (--watch cuts to max_width instead).
std::vector<std::string> folded(
  const std::string & line, const std::string & hang, const RenderOptions & opt)
{
  std::vector<std::string> lines;
  if (opt.max_width == 0 && opt.fit_width > 0 && visible_width(line) > opt.fit_width) {
    size_t start = 0;
    for (;; ) {
      const size_t bar_at = line.find(" | ", start);
      const size_t length = bar_at == std::string::npos ? bar_at : bar_at - start;
      const std::string part = line.substr(start, length);
      if (!lines.empty() && visible_width(lines.back() + " | " + part) <= opt.fit_width) {
        lines.back() += " | " + part;
      } else {
        lines.push_back((lines.empty() ? "" : hang) + part);
      }
      if (bar_at == std::string::npos) {break;}
      start = bar_at + 3;
    }
  } else {
    lines.push_back(truncate_visible(line, opt.max_width));
  }
  return lines;
}
}  // namespace

std::vector<std::string> summary_lines(const ViewSummary & summary, const RenderOptions & opt)
{
  const bool color = opt.color;
  std::string line = plural(summary.topics, "topic", "topics") + ", " +
    plural(summary.pairs, "pair", "pairs");
  std::string bar;
  for (size_t i = 0; i < summary.transports.size(); ++i) {
    const auto & t = summary.transports[i];
    const char * code = ansi_for(t.transport, t.error);
    line += (i == 0 ? ": " : ", ") + paint(to_string(t.transport), code, color) + " " +
      std::to_string(t.pairs);
    std::string blocks;
    const size_t cells = std::max<size_t>(1, (t.pairs * 40 + summary.pairs / 2) / summary.pairs);
    for (size_t c = 0; c < cells; ++c) {
      blocks += "█";
    }
    bar += (i == 0 ? "" : "  ") + paint(to_string(t.transport) + " " + blocks, code, color);
  }
  line += " | ";
  if (summary.errors + summary.warnings == 0) {
    line += "no errors or warnings";
  } else {
    line += paint(plural(summary.errors, "error", "errors"), RED, color && summary.errors > 0) +
      ", " + paint(
      plural(summary.warnings, "warning", "warnings"), YELLOW, color && summary.warnings > 0);
  }
  line += " | " + plural(summary.hosts, "host", "hosts") + ", " +
    plural(summary.nodes, "node", "nodes");
  std::vector<std::string> lines = folded(line, "", opt);
  if (color && !bar.empty()) {lines.push_back(truncate_visible(bar, opt.max_width));}
  return lines;
}

namespace
{

void render_stats_foot(std::ostream & os, const Snapshot & snap, bool color, bool reduced)
{
  if (snap.stats.enabled && !reduced) {
    os << "\nstatistics: " << snap.stats.samples << " samples from "
       << snap.stats.participants_with_stats.size() << " participant(s)";
    // What never reached the tool (#134). Cumulative, so under --watch it only grows: a frame
    // that loses nothing does not bring back the measurements the earlier ones missed.
    const auto lost = statistics_counter_samples_lost(snap.stats) + snap.stats.samples_rejected;
    if (lost > 0) {os << ", " << lost << " sample(s) lost";}
    // Named apart: best-effort by design, and it coarsens LATENCY rather than losing a pair.
    if (snap.stats.samples_lost_latency > 0) {
      os << ", " << snap.stats.samples_lost_latency << " latency sample(s) lost";
    }
    if (snap.stats.participants_with_stats.empty()) {
      os << " - start the observed nodes with FASTDDS_STATISTICS=\""
         << "RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;"
         << "DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;"
         << "HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC\"";
    }
    os << "\n";
    for (const auto & w : snap.stats.warnings) {
      os << "  " << paint_code({w, true, severity(w)}, color);
      if (w == "stats-samples-lost") {
        // A document written before #147 warns without naming the pairs.
        if (snap.stats.pairs_delivered_unmeasured > 0) {
          os << ": "
             << snap.stats.pairs_delivered_unmeasured - snap.stats.pairs_delivered_absent
             << " of "
             << snap.stats.pairs_delivered
             << " pairs with proven deliveries show no measured packet";
        } else {
          os << ": a pair can show no measurement although it carries traffic";
        }
      }
      if (w == "rtps-sent-absent") {
        os << ": " << snap.stats.pairs_delivered_absent << " of " << snap.stats.pairs_delivered
           << " pairs with proven deliveries show no measured packet and no lost sample "
           << "explains it";
      }
      os << "\n";
    }
  }
}

void render_servers_foot(
  std::ostream & os, const Snapshot & snap, const RenderOptions & opt, bool color, bool reduced)
{
  // Discovery Servers (#86), verbose only: how the tool took part and every SERVER seen with
  // the participants attributed to it. A document from before the fields has no server and
  // observes as SIMPLE, so the line is silent for it.
  if (opt.verbose && !reduced) {
    std::vector<const Participant *> servers;
    std::map<std::string, size_t> served;
    for (const auto & p : snap.participants) {
      if (p.discovery_protocol == "SERVER" || p.discovery_protocol == "BACKUP") {
        servers.push_back(&p);
      }
      if (p.discovery_server) {++served[*p.discovery_server];}
    }
    if (!servers.empty() || snap.discovery.observer_protocol != "SIMPLE") {
      os << "\n" << paint("discovery: ", BOLD, color)
         << printable(snap.discovery.observer_protocol);
      if (!snap.discovery.easy_mode.empty()) {
        os << " (Easy Mode, ROS2_EASY_MODE=" << printable(snap.discovery.easy_mode) << ")";
      } else if (!snap.discovery.discovery_servers.empty()) {
        os << " of ";
        for (size_t i = 0; i < snap.discovery.discovery_servers.size(); ++i) {
          os << (i ? ", " : "") << locator_text(snap.discovery.discovery_servers[i]);
        }
      }
      if (servers.empty()) {
        os << "; no server discovered";
      } else {
        os << "; servers: ";
        for (size_t i = 0; i < servers.size(); ++i) {
          const auto & p = *servers[i];
          os << (i ? ", " : "") << (p.name.empty() ? "Discovery Server" : printable(p.name))
             << " (" << printable(p.guid_prefix);
          for (const auto & l : p.metatraffic_locators) {
            os << ", " << locator_text(l);
          }
          os << ") serving " << served[p.guid_prefix] << " participant(s)";
        }
      }
      os << "\n";
    }
  }
}

void render_shm_foot(std::ostream & os, const Snapshot & snap, bool color, bool reduced)
{
  if (snap.shm.available && !reduced) {
    const auto & shm = snap.shm;
    os << "\n" << paint("shared memory: ", BOLD, color) << printable(shm.path) << " "
       << human_bytes(static_cast<double>(shm.used_bytes), "B") << " used of "
       << human_bytes(static_cast<double>(shm.total_bytes), "B") << " ("
       << human_bytes(static_cast<double>(shm.free_bytes), "B") << " free)"
       << " | Fast DDS " << human_bytes(static_cast<double>(shm.fastdds_bytes), "B") << " in "
       << shm.segments << " segment(s)";
    if (shm.stale_segments) {os << " (" << shm.stale_segments << " stale)";}
    os << ", " << shm.ports << " port(s)";
    if (shm.stale_ports) {os << " (" << shm.stale_ports << " stale)";}
    os << ", " << shm.datasharing_histories << " data-sharing histor" <<
      (shm.datasharing_histories == 1 ? "y" : "ies");
    if (shm.datasharing_unmatched) {os << " (" << shm.datasharing_unmatched << " unmatched)";}
    if (shm.datasharing_notifications) {
      os << ", " << shm.datasharing_notifications << " data-sharing notification(s)";
    }
    os << "\n";
    for (const auto & w : shm.warnings) {
      os << "  " << paint_code({w, true, severity(w)}, color);
      if (w == "shm-stale-files") {
        os << ": " << (shm.stale_segments + shm.stale_ports)
           << " file(s) without a living owner, run 'fastdds shm clean'";
      } else if (w == "shm-not-visible") {
        os << ":";
        if (!shm.missing_ports.empty()) {
          os << " " << shm.missing_ports.size() << " of " << shm.checked_ports.size()
             << " SHM port(s) of the nodes not open here (other IPC namespace)";
        }
        if (shm.other_host_participants) {
          os << (shm.missing_ports.empty() ? " " : ", ") << shm.other_host_participants
             << " participant(s) on another host id";
        }
      } else if (w == "shm-nearly-full") {
        os << ": Fast DDS cannot create segments when " << printable(shm.path) << " is full";
        const auto & profile = snap.host.profile;
        if (profile && profile->shm_segment_bytes.value_or(0) > shm.free_bytes) {
          os << "; less is free than one SHM segment of the profile ("
             << human_bytes(static_cast<double>(*profile->shm_segment_bytes), "B") << ")";
        }
      }
      os << "\n";
    }
  }
}

// Only the problems of the machine and the first part of the discovery line (#445); --wide
// and --explain have the rest, the pointer says so.
void render_reduced_tail(
  TableParts & parts, const Snapshot & snap, const RenderOptions & opt, bool color)
{
  SimpleLines simple(opt);
  std::vector<std::string> problems, notes;
  machine_lines(snap, simple, problems, notes);
  std::vector<std::string> tail;
  tail.insert(tail.end(), problems.begin(), problems.end());
  if (snap.discovery_load) {
    std::ostringstream line;
    render_discovery_load(line, *snap.discovery_load, snap.stats.enabled, color);
    std::string first = line.str().substr(0, line.str().find('\n'));
    first = first.substr(0, first.find(" | "));
    if (!tail.empty()) {tail.push_back("");}
    const auto lines = folded(first, "    ", opt);
    tail.insert(tail.end(), lines.begin(), lines.end());
  }
  if (opt.hint && !snap.topics.empty()) {
    const std::string more =
      "more: --wide (every reason code, host ids, pids, max latency, measured packets, "
      "counters) | --explain (the codes of each pair and what they mean)";
    if (!tail.empty()) {tail.push_back("");}
    for (const auto & l : folded(more, "    ", opt)) {
      tail.push_back(paint(l, DIM, color));
    }
  }
  if (!tail.empty()) {
    parts.foot.push_back("");
    parts.foot.insert(parts.foot.end(), tail.begin(), tail.end());
  }
}
}  // namespace

namespace
{

// Lambdas inside: cut_cell cuts a cell to `cap` (0: not cut) for the widths TOPIC, TYPE and the
// labels; left_widths gives the four cells of the left block of a row; reduce puts rows and pair
// lines in their reduced columns (the left cell is padded to the same width in every row) and
// returns the longest line, which is compared with fit_width.
size_t narrow_to_fit(
  std::vector<std::vector<std::string>> & rows, std::vector<PairBlock> & blocks,
  std::vector<size_t> & widths, const Snapshot & snap, const RenderOptions & opt, bool color)
{
  const WatchDecorations * watch = opt.watch;
  size_t row_cut = opt.max_width;
  const size_t off = watch ? 1 : 0;
  const bool stats = snap.stats.enabled;
  const auto rows0 = rows;
  const auto blocks0 = blocks;
  const auto pad_to = [](const std::string & text, size_t width) {
      return text + std::string(width - std::min(width, visible_width(text)), ' ');
    };
  const auto cut_cell = [](std::string & cell, size_t cap) {
      if (cap == 0 || visible_width(cell) <= cap) {return;}
      const bool painted = cell.find('\033') != std::string::npos;
      cell = truncate_visible(cell, cap);
      if (!painted) {cell.resize(cell.rfind('\033'));}
    };
  const auto compose = [&](int stage, size_t cap_topic, size_t cap_type, size_t cap_label) {
      rows = rows0;
      blocks = blocks0;
      for (size_t i = 1; i < rows.size(); ++i) {
        auto & type = rows[i][off + 1];
        if (stage >= 1) {
          for (const char * kind : {"/msg/", "/srv/", "/action/"}) {
            for (size_t at = type.find(kind); at != std::string::npos; at = type.find(kind, at)) {
              type.replace(at, std::string(kind).size(), "/");
            }
          }
        }
        cut_cell(rows[i][off], cap_topic);
        cut_cell(type, cap_type);
      }
      for (auto & block : blocks) {
        for (auto & line : block) {
          cut_cell(line.cells[off], cap_label);
        }
      }
    };
  const auto left_widths = [&]() {
      std::vector<size_t> w(4, 0);
      for (const auto & r : rows) {
        for (size_t k = 0; k < 4; ++k) {
          w[k] = std::max(w[k], visible_width(r[off + k]));
        }
      }
      return w;
    };
  const auto label_width = [&]() {
      size_t w = 0;
      for (const auto & block : blocks) {
        for (const auto & line : block) {
          w = std::max(w, visible_width(line.cells[off]));
        }
      }
      return w;
    };
  const auto reduce = [&]() {
      const auto lw = left_widths();
      const size_t left_block = lw[0] + lw[1] + lw[2] + lw[3] + 6;
      const size_t left = std::max(left_block, label_width());
      for (auto & r : rows) {
        std::vector<std::string> out;
        if (watch) {out.push_back(r[0]);}
        const std::string head = pad_to(r[off], lw[0]) + "  " + pad_to(r[off + 1], lw[1]);
        const std::string tail = pad_to(r[off + 2], lw[2]) + "  " + r[off + 3];
        out.push_back(head + "  " + tail);
        out.push_back(r[off + 4]);
        if (stats) {out.insert(out.end(), {r[off + 5], r[off + 6], r[off + 7]});}
        out.push_back(r[off + 8]);
        r = out;
      }
      for (auto & block : blocks) {
        for (auto & line : block) {
          if (line.reason) {
            line.cells.back() = codes_cell(line.codes, kept_codes(line.codes), color);
          }
          if (!stats) {
            auto & c = line.cells;
            const auto first = c.begin() + std::min(c.size(), off + 2);
            const auto last = c.begin() + std::min(c.size(), off + 5);
            c.erase(first, last);
          }
        }
      }
      std::vector<std::vector<std::string>> all = rows;
      for (const auto & block : blocks) {
        for (const auto & line : block) {
          all.push_back(line.cells);
        }
      }
      widths = column_widths(all);
      widths[off] = std::max(widths[off], left);
      size_t longest = 0;
      for (const auto & r : all) {
        std::vector<std::string> one;
        emit_row(one, r, widths, 0);
        std::string text = one.front();
        while (!text.empty() && text.back() == ' ') {text.pop_back();}
        longest = std::max(longest, visible_width(text));
      }
      return longest;
    };
  size_t longest = 0;
  int stage = 0;
  size_t cap_topic = 0, cap_type = 0, cap_label = 0;
  for (; stage <= 3; ++stage) {
    if (stage == 2) {
      compose(1, 0, 0, 0);
      const auto lw = left_widths();
      size_t wt = lw[0], wy = lw[1], wl = label_width();
      const size_t rest = lw[2] + lw[3] + 6;
      const size_t excess = longest - opt.fit_width;
      const size_t now = std::max(wt + wy + rest, wl);
      const size_t target = now > excess ? now - excess : 0;
      const size_t kMin = 12;
      while (std::max(wt + wy + rest, wl) > target) {
        if (wt + wy + rest >= wl) {
          if (wt > kMin && (wt >= wy || wy <= kMin)) {
            --wt;
          } else if (wy > kMin) {
            --wy;
          } else {
            break;
          }
        } else if (wl > kMin) {
          --wl;
        } else {
          break;
        }
      }
      cap_topic = wt < lw[0] ? wt : 0;
      cap_type = wy < lw[1] ? wy : 0;
      cap_label = wl < label_width() ? wl : 0;
    }
    compose(stage == 0 ? 0 : 1, cap_topic, cap_type, cap_label);
    longest = reduce();
    if (longest <= opt.fit_width) {break;}
  }
  if (stage > 3) {
    row_cut = opt.max_width == 0 ? opt.fit_width : std::min(opt.max_width, opt.fit_width);
  }
  return row_cut;
}

}  // namespace

TableParts render_table_parts(const Snapshot & snap, const RenderOptions & opt)
{
  if (opt.matrix) {
    return render_matrix_parts(snap, opt);
  }
  if (opt.simple) {
    TableParts simple = render_simple_parts(snap, opt);
    prepend_summary(simple, snap, opt);
    return simple;
  }
  TableParts parts;
  const bool color = opt.color;
  const WatchDecorations * watch = opt.watch;
  // On a terminal the table shows the state of the transport and its problems (#445); --wide
  // (no fit_width) and --explain keep the whole table.
  const bool reduced = opt.fit_width > 0 && !opt.explain;
  const std::string indent = reduced ? (watch ? "   " : "  ") : (watch ? "     " : "    ");
  // A pair label starts after the mark column (1 wide + 2 separator) in --watch mode, or
  // at the plain indent otherwise; the locator line sits four columns further in.
  const std::string locator_indent =
    std::string(watch ? 3 : 0, ' ') + indent.substr(watch ? 1 : 0) + "    ";

  std::vector<std::vector<std::string>> rows;
  std::vector<std::vector<CodeItem>> row_codes;   // of the topic rows, REASON is filled in last
  std::vector<std::string> header = {
    "TOPIC", "TYPE", "PUBS", "SUBS", "TRANSPORT", "LATENCY", "HZ", "LOSS", "REASON"};
  if (watch) {header.insert(header.begin(), " ");}
  rows.push_back(header);
  // Services and actions are one row per client-server pair, plain topics one row each (#84).
  // all_rows: what --top hides is still there for a row to refer to, as the other row of a
  // service that makes this one "not matched" and not "no client"
  auto all_rows = table_rows(snap, opt);
  parts.row_keys = row_keys(all_rows);
  const size_t hidden_rows = all_rows.size() - shown_rows(all_rows, opt);
  const std::vector<DisplayRow> drows(all_rows.begin(), all_rows.end() - hidden_rows);
  for (const auto & r : drows) {
    std::vector<std::string> row;
    if (r.topic != nullptr) {
      const auto & t = *r.topic;
      row = {
        printable(t.display_topic), printable(t.display_type),
        std::to_string(t.writers.size()), std::to_string(t.readers.size()),
        aggregate_transports(t, color),
        latency_label(snap.stats.enabled && t.latency_available, t.latency, t.latency, false),
        "",   // the rate is per pair (#143)
        loss_label(
          snap.stats.enabled && t.reliability_available, t.lost_available, t.lost_packets,
          t.resent),
        ""};
      row_codes.push_back(aggregate_reasons(t));
    } else {
      const GroupStats g = group_stats(r);
      row = {
        group_topic_cell(r), r.folded > 0 ? folded_label(r) : printable(r.type),
        // member pairs each way, so a complete service reads 1/1 and a complete action 3/5
        std::to_string(r.to_server.size()), std::to_string(r.to_client.size()),
        group_transports(r, color),
        latency_label(snap.stats.enabled && g.latency_available, g.latency, g.latency, false),
        "",
        loss_label(
          snap.stats.enabled && g.reliability_available, g.lost_available, g.lost_packets,
          g.resent),
        ""};
      row_codes.push_back(group_reasons(r));
    }
    if (watch) {row.insert(row.begin(), mark_cell(row_mark(r, *watch), color));}
    rows.push_back(row);
  }
  // ghosts whose topic disappeared entirely get a topic row of their own
  const auto orphans = orphan_ghosts(snap, watch);
  for (const auto * g : orphans) {
    if (reduced) {
      rows.push_back(
        {
          mark_cell('-', color), paint(printable(g->key.topic), DIM, color),
          paint(printable(g->type), DIM, color), "-", "-", paint(g->transport_label, DIM, color),
          "", "", "", paint("(removed)", DIM, color)});
      continue;
    }
    rows.push_back(
      {
        mark_cell('-', color), paint(printable(g->key.topic), DIM, color),
        paint(printable(g->type), DIM, color),
        "-", "-", paint(g->transport_label, DIM, color), paint("(removed)", DIM, color)});
  }

  auto ghost_rows_for = [&](const std::string & topic) {
      std::vector<std::vector<std::string>> out;
      if (!watch) {return out;}
      for (const auto & g : watch->ghosts) {
        if (g.key.topic != topic) {continue;}
        std::vector<std::string> row = {
          mark_cell('-', color),
          paint(indent.substr(1) + g.writer_label + " -> " + g.reader_label, DIM, color),
          paint(g.transport_label, DIM, color), "-", "", "-"};   // latency, rate, loss
        if (snap.stats.enabled && !reduced) {row.push_back("");}
        row.push_back(paint("(removed)", DIM, color));
        out.push_back(row);
      }
      return out;
    };

  // Widths are computed over the topic rows only so the header stays aligned.
  auto widths = column_widths(rows);
  for (size_t i = 0; i < row_codes.size(); ++i) {
    rows[i + 1].back() = reduced ? codes_cell(row_codes[i], kept_codes(row_codes[i]), color) :
      opt.fit_width == 0 ? codes_cell(row_codes[i], color) :
      fitted_cell(row_codes[i], room_for_last(widths, opt.fit_width), color);
  }

  // Reduced: the host and the pid of a label only where they tell two endpoints apart,
  // for the whole table.
  bool show_host = false, show_pid = false;
  if (reduced && opt.verbose) {
    std::set<std::string> hosts;
    std::vector<std::pair<std::string, std::string>> owners;   // "name host", participant
    const auto see = [&](const Endpoint & e) {
        const std::string h = host_label(snap, e, opt);
        hosts.insert(h);
        owners.push_back(
          {(e.node_name.empty() ? e.guid : e.node_name) + "\n" + h, e.participant_guid_prefix});
      };
    for (const auto & r : drows) {
      if (r.topic != nullptr) {
        for (const auto & p : r.topic->pairs) {
          see(*p.writer); see(*p.reader);
        }
      } else {
        for (const auto * dir : {&r.to_server, &r.to_client}) {
          for (const auto & m : *dir) {
            see(*m.second->writer); see(*m.second->reader);
          }
        }
      }
    }
    show_host = hosts.size() > 1;
    std::map<std::string, std::set<std::string>> by_label;
    for (const auto & o : owners) {
      const auto key = show_host ? o.first : o.first.substr(0, o.first.find('\n'));
      by_label[key].insert(o.second);
    }
    for (const auto & b : by_label) {
      show_pid = show_pid || b.second.size() > 1;
    }
  }
  const auto label_of = [&](const Endpoint & e) {
      if (!reduced) {return endpoint_label(snap, e, opt);}
      std::string label = printable(
        e.node_name.empty() ? ("guid:" + e.guid.substr(0, 11) + "..") : e.node_name);
      if (show_host) {label += "@" + printable(host_label(snap, e, opt));}
      if (show_pid && !e.process.empty()) {label += "(" + printable(e.process) + ")";}
      return label;
    };

  // The pair rows of -v, per row of the table. They are built before the first one is
  // printed: their cells stand under one heading (#284), so all of them share its widths.
  std::vector<PairBlock> blocks(opt.verbose ? drows.size() : 0);
  for (size_t b = 0; b < blocks.size(); ++b) {
    const auto & r = drows[b];
    auto & block = blocks[b];
    // A group's members are named here -- "send_goal", "reply" -- so that the per-direction
    // reason codes the grouped row unions stay attributable to the member that raised them.
    const auto add_pair = [&](const TopicSummary & t, const Pair & p) {
        PairLine line;
        auto & row = line.cells;
        char mark = ' ';
        if (watch) {
          auto it = watch->marks.find(pair_key(t, p));
          if (it != watch->marks.end()) {mark = it->second;}
          row.push_back(mark_cell(mark, color));
        }
        line.member = printable(member_label(t));
        row.push_back(
          indent.substr(watch ? 1 : 0) + (line.member.empty() ? "" : line.member + " ") +
          label_of(*p.writer) + " -> " + label_of(*p.reader));
        row.push_back(transport_label(p.verdict, color, has_error(p.verdict)));
        if (reduced && snap.stats.enabled && !p.measured.transports.empty() &&
          std::find(
            p.verdict.warnings.begin(), p.verdict.warnings.end(),
            "measured-transport-mismatch") != p.verdict.warnings.end())
        {
          std::vector<std::string> seen;
          for (auto t : p.measured.transports) {
            seen.push_back(to_string(t));
          }
          row.back() += " " + paint("(measured " + join(seen, "+") + ")", YELLOW, color);
        }
        row.push_back(
          latency_label(
            snap.stats.enabled && p.measured.latency_available,
            p.measured.latency.mean(), p.measured.latency.max, !reduced));
        row.push_back(
          rate_label(
            snap.stats.enabled && p.measured.rate_available, p.measured.delivered_per_s,
            p.measured.rate_lower_bound));
        row.push_back(
          loss_label(
            snap.stats.enabled && p.measured.reliability.available,
            p.measured.reliability.lost_available, p.measured.reliability.lost_packets,
            p.measured.reliability.resent));
        if (snap.stats.enabled && !reduced) {
          row.push_back("measured=" + measured_label(p));
        }
        row.push_back("");   // REASON, below
        add_codes(line.codes, p.verdict);
        line.codes = ordered_codes(line.codes);
        if (opt.locators) {
          line.locator_line = locators_line(p);
          line.locators = opt.group ? locators_line(p, false) : std::string();
        }
        if (opt.advise) {line.fix_lines = fix_lines_for(p);}
        if (opt.group) {
          // A measurement to look at is not behind "+N more" either: the cells of a group
          // line are blank where a pair has its loss, its rate and what carried it.
          const auto & m = p.measured;
          const bool measured_problem = snap.stats.enabled && m.available && (
            m.reliability.lost_packets > 0 || m.reliability.resent > 0 ||
            measured_label(p) == "none");
          line.topic = &t;
          line.has_rate = snap.stats.enabled && m.rate_available;
          line.rate_missing = snap.stats.enabled && m.available && !m.rate_available &&
            reports_rate(snap.stats, *p.reader);
          line.problem = has_error(p.verdict) || kept_codes(line.codes) > 0 ||
            measured_problem;
          line.own = line.problem || mark != ' ';
          line.latency_max = m.latency.max;
          line.hosts = reduced && !show_host ? std::string() :
            printable(host_label(snap, *p.writer, opt)) + " -> " +
            printable(host_label(snap, *p.reader, opt));
          line.latency_available = snap.stats.enabled && p.measured.latency_available;
          line.latency = p.measured.latency.mean();
          // the direction too (#352): the request and the reply of an action member have
          // one name, and on one host the same hosts
          line.group_key = line.member + '\n' + to_string(t.direction) + '\n' +
            transport_label(p.verdict) + '\n' + codes_cell(line.codes, false) + '\n' +
            line.hosts;
          for (const auto & f : line.fix_lines) {
            line.group_key += '\n' + f;
          }
        }
        block.push_back(line);
      };
    if (r.topic != nullptr) {
      for (const auto & p : r.topic->pairs) {
        add_pair(*r.topic, p);
      }
    } else {
      for (const auto * dir : {&r.to_server, &r.to_client}) {
        for (const auto & m : *dir) {
          add_pair(*m.first, *m.second);
        }
      }
    }
    // Ghost pairs are gone, so their locators are stale by definition and there is nothing
    // left to fix: no line for them.
    for (const auto & g : ghost_rows_for(r.name)) {
      PairLine line;
      line.cells = g;
      line.reason = false;
      block.push_back(line);
    }
    if (opt.group) {
      // A pair without a rate is one to look at where another pair of its topic has one; on
      // an idle topic no pair has a rate, and that says nothing about any of them.
      // Once per topic, not once per pair: a topic may have thousands of pairs.
      std::set<const TopicSummary *> with_rate;
      for (const auto & line : block) {
        if (line.has_rate) {with_rate.insert(line.topic);}
      }
      for (auto & line : block) {
        if (line.rate_missing && with_rate.count(line.topic)) {
          line.problem = true;
          line.own = true;
        }
      }
      block = grouped(block, opt.group_max, watch ? 1 : 0, reduced);
    }
  }
  // Reduced: the pair rows stand in the columns of the topic rows. Their label takes the place
  // of TOPIC to SUBS, and one heading serves both. The table is narrowed in steps, the same
  // for every row so that the columns stay aligned: S0 as it is, S1 "/msg/" -> "/" in TYPE,
  // S2 TOPIC, TYPE and the labels cut to 12 columns at the least, S3 the rows that still
  // do not fit are cut at the right.
  size_t row_cut = opt.max_width;
  std::vector<size_t> pair_widths;
  if (reduced) {
    row_cut = narrow_to_fit(rows, blocks, widths, snap, opt, color);
    pair_widths = widths;
  }
  // no header over no row, as in the simple view
  if (rows.size() > 1) {
    emit_row(parts.head, rows[0], widths, reduced ? 0 : row_cut);
    if (reduced) {
      while (!parts.head.back().empty() && parts.head.back().back() == ' ') {
        parts.head.back().pop_back();
      }
      parts.head.back() = truncate_visible(parts.head.back(), row_cut);
    }
  }

  // "    WRITER -> READER  TRANSPORT  LATENCY  HZ  LOSS  MEASURED  REASON", indented as the
  // rows under it. A table without a pair row has no such line.
  std::vector<std::string> pair_header;
  if (watch) {pair_header.push_back(" ");}
  pair_header.push_back(indent.substr(watch ? 1 : 0) + "WRITER -> READER");
  pair_header.insert(pair_header.end(), {"TRANSPORT", "LATENCY", "HZ", "LOSS"});
  if (snap.stats.enabled) {pair_header.push_back("MEASURED");}
  pair_header.push_back("REASON");
  if (!reduced) {pair_widths.assign(pair_header.size(), 0);}
  bool any_pair = false;
  const auto widen = [&pair_widths](const std::vector<std::string> & row) {
      for (size_t i = 0; i < row.size() && i < pair_widths.size(); ++i) {
        pair_widths[i] = std::max(pair_widths[i], visible_width(row[i]));
      }
    };
  if (!reduced) {widen(pair_header);}
  for (const auto & block : blocks) {
    for (const auto & line : block) {
      if (!reduced) {widen(line.cells);}
      any_pair = true;
    }
  }
  if (any_pair && !reduced) {emit_row(parts.head, pair_header, pair_widths, opt.max_width);}

  const auto emit_body_row = [&](
    const std::vector<std::string> & row, const std::vector<size_t> & row_widths) {
      if (watch && row[0] != mark_cell(' ', color)) {parts.marked.push_back(parts.body.size());}
      if (!reduced) {
        emit_row(parts.body, row, row_widths, opt.max_width);
        return;
      }
      // no blanks at the end of a row; one that is still too wide is cut (the last step)
      std::vector<std::string> one;
      emit_row(one, row, row_widths, 0);
      while (!one.front().empty() && one.front().back() == ' ') {one.front().pop_back();}
      parts.body.push_back(truncate_visible(one.front(), row_cut));
    };
  size_t idx = 1;
  KindHeadings headings(drows, opt);
  for (const auto & r : drows) {
    const size_t start = headings.before(r, parts.body);
    parts.anchors.push_back({start, anchor_key(r), false});
    emit_body_row(rows[idx++], widths);
    if (opt.verbose) {
      // The codes, locator and fix lines are emitted raw rather than as rows, so that their length
      // does not widen the pair rows' first column.
      for (auto & line : blocks[&r - drows.data()]) {
        std::vector<std::string> code_lines;
        if (line.reason) {
          const auto & codes = line.codes;
          const bool fits = reduced || opt.fit_width == 0 ||
            visible_width(codes_cell(codes, false)) <= room_for_last(pair_widths, opt.fit_width);
          const size_t shown = fits && !reduced ? codes.size() : kept_codes(codes);
          line.cells.back() = codes_cell(codes, shown, color);
          if (!fits) {
            code_lines = codes_lines(codes, locator_indent, opt.fit_width);
            // no padding up to an empty cell: REASON, and before it the cells that the line
            // of a group leaves blank
            while (shown == 0 && !line.cells.empty() && line.cells.back().empty()) {
              line.cells.pop_back();
            }
          }
        }
        emit_body_row(line.cells, pair_widths);
        for (const auto & code_line : code_lines) {
          parts.body.push_back(truncate_visible(code_line, opt.max_width));
        }
        if (!line.locator_line.empty()) {
          parts.body.push_back(
            truncate_visible(
              locator_indent + (line.member_of_group ? "  " : "") + line.locator_line,
              opt.max_width));
        }
        for (const auto & f : line.fix_lines) {
          parts.body.push_back(truncate_visible(locator_indent + f, opt.max_width));
        }
        if (line.more > 0) {   // as far in as the pairs of the group
          parts.body.push_back(
            truncate_visible(
              locator_indent.substr(2) + "+" + std::to_string(line.more) + " more",
              opt.max_width));
        }
      }
    }
  }
  for (const auto * g : orphans) {
    const size_t start = headings.before_removed(parts.body);
    parts.anchors.push_back({start, g->key.topic, true});
    emit_body_row(rows[idx++], widths);
  }

  std::ostringstream os;
  if (watch && !watch->summary.empty()) {
    os << "\n" << paint("changes: ", BOLD, color) << watch->summary << "\n";
  }

  if (hidden_rows > 0) {
    os << (os.tellp() > 0 ? "" : "\n") << more_rows_note(hidden_rows) << "\n";
  }
  if (!opt.filter_note.empty()) {
    os << (os.tellp() > 0 ? "" : "\n") << opt.filter_note << "\n";
  } else if (snap.topics.empty()) {
    os << "(no endpoints discovered in domain " << snap.domain << ")\n";
    if (opt.live && snap.discovery.participants_need_security > 0) {
      os << empty_hint(snap) << "\n";
    }
  }
  render_stats_foot(os, snap, color, reduced);
  render_servers_foot(os, snap, opt, color, reduced);
  render_shm_foot(os, snap, color, reduced);

  if (snap.host.present && !reduced) {
    if (!snap.shm.available) {os << "\n";}
    render_host(os, snap.host, color);
  }
  if (snap.discovery_load && !reduced) {
    if (!snap.shm.available && !snap.host.present) {os << "\n";}
    render_discovery_load(os, *snap.discovery_load, snap.stats.enabled, color);
  }

  parts.foot = cut_lines(os.str(), opt.max_width);
  if (reduced) {
    render_reduced_tail(parts, snap, opt, color);
  }
  keep_in_foot(parts, hidden_rows, opt);

  if (opt.explain) {
    os.str("");
    std::set<std::string> used;
    for (const auto & w : snap.shm.warnings) {
      used.insert(w);
    }
    for (const auto & w : snap.host.warnings) {
      used.insert(w);
    }
    for (const auto & w : snap.stats.warnings) {
      used.insert(w);
    }
    if (snap.discovery_load) {
      used.insert(snap.discovery_load->warnings.begin(), snap.discovery_load->warnings.end());
    }
    for (const auto & t : snap.topics) {
      for (const auto & r : t.unmatched_reasons) {
        used.insert(r);
      }
      for (const auto & p : t.pairs) {
        for (const auto & r : p.verdict.reasons) {
          used.insert(r);
        }
        for (const auto & w : p.verdict.warnings) {
          used.insert(w);
        }
      }
    }
    if (!used.empty()) {
      os << "\nReason codes:\n";
      for (const auto & code : used) {
        os << "  " << printable(code) << "\n      " << explain(code) << "\n";
        if (opt.advise) {
          if (auto r = remedy(code)) {
            os << "      fix: " << *r << "\n";
          }
        }
      }
    }
    os << "\nLegend: '?' after a transport = confidence 'likely' (see reason codes);"
       << " '!' prefix = warning.\n";
    parts.legend = cut_lines(os.str(), opt.max_width);
  }
  prepend_summary(parts, snap, opt);
  return parts;
}

std::string render_doctor(const DoctorReport & report, size_t top, bool color)
{
  size_t errors = 0, warnings = 0, infos = 0;
  std::vector<const DoctorProblem *> shown;
  for (const auto & p : report.problems) {
    if (p.severity == Severity::Info) {
      ++infos;
      continue;
    }
    ++(p.severity == Severity::Error ? errors : warnings);
    if (shown.size() < top) {shown.push_back(&p);}
  }
  std::ostringstream os;
  os << "transport_viz doctor: ";
  if (errors + warnings == 0) {
    os << "no errors or warnings";
  } else {
    os << plural(errors, "error", "errors") << ", " << plural(warnings, "warning", "warnings");
  }
  os << " (" << plural(report.pairs, "pair", "pairs") << ", "
     << plural(report.topics, "topic", "topics") << ")\n";

  const std::string indent(9, ' ');
  size_t code_width = 0, number_width = 0;
  for (const auto * p : shown) {
    code_width = std::max(code_width, visible_width(printable(p->code)));
    const size_t n = p->pairs > 0 ? p->pairs : p->topics.size();
    if (n > 0) {number_width = std::max(number_width, std::to_string(n).size());}
  }
  if (errors + warnings + infos > 0) {os << "\n";}
  for (const auto * p : shown) {
    const std::string label = to_string(p->severity);
    const std::string code = printable(p->code);
    os << paint(label, p->severity == Severity::Error ? RED : YELLOW, color)
       << std::string(indent.size() - label.size(), ' ') << code
       << std::string(code_width - visible_width(code) + 2, ' ');
    std::string count;
    size_t n = 0;
    if (p->pairs > 0) {
      n = p->pairs;
      count = (p->pairs == 1 ? " pair on " : " pairs on ") +
        plural(p->topics.size(), "topic", "topics");
    } else if (!p->topics.empty()) {
      n = p->topics.size();
      count = p->topics.size() == 1 ? " topic" : " topics";
    }
    if (n > 0) {
      const std::string number = std::to_string(n);
      os << std::string(number_width - number.size(), ' ') << number << count << "\n";
    } else {
      os << "environment\n";   // a document-level warning: shared memory of this host
    }
    if (!p->topics.empty()) {
      os << indent;
      const size_t listed = std::min<size_t>(p->topics.size(), 3);
      for (size_t i = 0; i < listed; ++i) {
        os << (i == 0 ? "" : ", ") << printable(p->topics[i]);
      }
      if (p->topics.size() > listed) {os << ", +" << (p->topics.size() - listed) << " more";}
      os << "\n";
    }
    if (p->overflow) {
      for (const auto & o : p->overflow->overflows) {
        os << indent << overflow_text(printable(o), p->overflow->window_s) << "\n";
      }
    }
    if (auto r = remedy(p->code)) {
      os << indent << "fix: " << *r << "\n";
    }
  }
  if (errors + warnings > shown.size()) {
    os << indent << "+" << (errors + warnings - shown.size()) << " more (raise --top)\n";
  }
  if (infos > 0) {
    os << paint("info", DIM, color) << std::string(indent.size() - 4, ' ')
       << plural(infos, "code", "codes");
    if (report.info_pairs > 0) {os << " on " << plural(report.info_pairs, "pair", "pairs");}
    os << " (see list -v --explain)\n";
  }
  if (errors + warnings > 0) {
    os << "for configuration to apply: transport_viz advise\n";
  }
  if (!report.stats) {
    os << "measurement not enabled (run with --stats)\n";
  }
  return os.str();
}

std::string render_check(const CheckReport & report, bool color)
{
  std::ostringstream os;
  std::string verdict = "no violations";
  if (!report.ok()) {verdict = plural(report.violations.size(), "violation", "violations");}
  os << "transport_viz check: " << verdict << " (" << plural(report.rules, "rule", "rules") << ", "
     << plural(report.pairs, "pair", "pairs") << ")\n";
  if (!report.ok()) {os << "\n";}
  const auto node = [](const std::string & name) {return name.empty() ? "-" : printable(name);};
  for (const auto & v : report.violations) {
    os << "rule " << v.rule << " (" << printable(v.selector) << ")";
    if (!v.topic.empty()) {os << " " << printable(v.topic);}
    if (v.has_pair) {os << " " << node(v.writer_node) << " -> " << node(v.reader_node);}
    os << ": " << paint(v.kind, RED, color) << " expected " << printable(v.expected) << ", got "
       << printable(v.actual) << "\n";
  }
  return os.str();
}

}  // namespace fastdds_transport_viz

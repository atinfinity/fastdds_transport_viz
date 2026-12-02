// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <algorithm>
#include <set>
#include <sstream>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include "fastdds_transport_viz/advice.hpp"
#include "fastdds_transport_viz/render.hpp"

#include "overflow_json.hpp"

namespace fastdds_transport_viz
{

namespace
{
using json = nlohmann::json;

const char kBold[] = "\033[1m";
const char kReset[] = "\033[0m";

std::string joined(const std::set<std::string> & items)
{
  std::string out;
  for (const auto & i : items) {
    out += (out.empty() ? "" : ", ") + i;
  }
  return out;
}

/// joined() for the text output: names off the network or out of a document printable().
std::string shown(const std::set<std::string> & items)
{
  std::string out;
  for (const auto & i : items) {
    out += (out.empty() ? "" : ", ") + printable(i);
  }
  return out;
}

/// `text` with `prefix` before every line; nothing after an empty one but the prefix itself.
std::string prefixed(const std::string & text, const std::string & prefix)
{
  std::istringstream in(text);
  std::string out;
  for (std::string line; std::getline(in, line); ) {
    out += prefix + line + "\n";
  }
  return out;
}

int options_of(const Advice & advice, const std::string & group)
{
  int n = 0;
  for (const auto & a : advice.actions) {
    if (a.alternative_group == group) {n = std::max(n, a.option);}
  }
  return n;
}

std::string counted(size_t n, const char * one, const char * many)
{
  return std::to_string(n) + " " + (n == 1 ? one : many);
}

std::string comment_mark(const AdviceAction & a)
{
  return a.content.compare(0, 2, "//") == 0 ? "// " : "# ";
}
}  // namespace

std::string render_advice(const Advice & advice, bool color)
{
  std::set<std::string> prose_codes;
  for (const auto & p : advice.prose) {
    prose_codes.insert(p.code);
  }
  std::ostringstream os;
  os << "transport_viz advise: " << counted(advice.actions.size(), "action", "actions") << ", "
     << counted(prose_codes.size(), "code", "codes") << " without one (target "
     << to_string(advice.target) << ")\n";
  const std::string indent(4, ' ');
  size_t n = 0;
  for (const auto & a : advice.actions) {
    os << "\n[" << ++n << "] " << (color ? kBold : "") << to_string(a.kind)
       << (color ? kReset : "") << "  " << shown(a.codes);
    if (!a.alternative_group.empty()) {
      const int options = options_of(advice, a.alternative_group);
      if (options > 1) {
        os << "  (alternative " << a.option << " of " << options << ")";
      }
    }
    os << "\n";
    if (!a.topics.empty()) {os << indent << "topics: " << shown(a.topics) << "\n";}
    if (!a.nodes.empty()) {
      os << indent << "nodes:  " << shown(a.nodes);
      if (!a.side.empty()) {os << " (" << a.side << ")";}
      os << "\n";
    }
    if (a.overflow) {
      for (const auto & o : a.overflow->overflows) {
        os << indent << "lost:   " << overflow_text(printable(o), a.overflow->window_s) << "\n";
      }
    }
    os << "\n" << prefixed(a.content, indent + indent) << "\n";
    os << indent << "apply: " << a.apply << "\n";
    os << indent << "note:  " << a.caveat << "\n";
  }
  if (!advice.prose.empty()) {os << "\nno action:\n";}
  for (const auto & p : advice.prose) {
    os << indent << printable(p.code);
    if (!p.topics.empty()) {os << "  " << shown(p.topics);}
    os << "\n";
    if (p.overflow) {
      for (const auto & o : p.overflow->overflows) {
        os << indent << indent << overflow_text(printable(o), p.overflow->window_s) << "\n";
      }
    }
    if (!p.remedy.empty()) {os << indent << indent << "fix: " << p.remedy << "\n";}
    if (!p.withheld.empty()) {os << indent << indent << "no action here: " << p.withheld << "\n";}
  }
  return os.str();
}

std::string render_advice_json(const Advice & advice)
{
  json root;
  root["advise_version"] = 1;
  root["target"] = to_string(advice.target);
  json actions = json::array();
  for (const auto & a : advice.actions) {
    json scope = json::object();
    scope["topics"] = a.topics;
    scope["nodes"] = a.nodes;
    scope["side"] = a.side.empty() ? json(nullptr) : json(a.side);
    json entry = json::object();
    entry["codes"] = a.codes;
    entry["kind"] = to_string(a.kind);
    entry["scope"] = std::move(scope);
    entry["content"] = a.content;
    entry["apply"] = a.apply;
    const bool grouped = !a.alternative_group.empty();
    entry["alternative_group"] = grouped ? json(a.alternative_group) : json(nullptr);
    entry["option"] = grouped ? json(a.option) : json(nullptr);
    entry["placeholders"] = a.placeholders;
    entry["caveat"] = a.caveat;
    if (a.overflow) {
      entry["overflows"] = overflows_json(a.overflow->overflows);
      entry["window_s"] = a.overflow->window_s;
    }
    actions.push_back(std::move(entry));
  }
  root["actions"] = std::move(actions);
  json prose = json::array();
  for (const auto & p : advice.prose) {
    json entry = json::object();
    entry["code"] = p.code;
    entry["remedy"] = p.remedy.empty() ? json(nullptr) : json(p.remedy);
    entry["topics"] = p.topics;
    entry["withheld"] = p.withheld.empty() ? json(nullptr) : json(p.withheld);
    if (p.overflow) {
      entry["overflows"] = overflows_json(p.overflow->overflows);
      entry["window_s"] = p.overflow->window_s;
    }
    prose.push_back(std::move(entry));
  }
  root["prose"] = std::move(prose);
  // a name off the wire need not be UTF-8
  return root.dump(2, ' ', false, json::error_handler_t::replace) + "\n";
}

std::string render_advice_kind(const Advice & advice, AdviceKind kind)
{
  std::string out;
  for (const auto & a : advice.actions) {
    if (a.kind != kind) {continue;}
    if (kind == AdviceKind::Xml) {
      out = a.content;   // there is never a second one: a process reads one file
      continue;
    }
    const std::string mark = comment_mark(a);
    if (!out.empty()) {out += "\n";}
    if (kind == AdviceKind::Code) {
      out += mark + "---- " + (mark == "// " ? "C++ (rclcpp)" : "Python (rclpy)") + "\n";
    }
    out += mark + joined(a.codes) + "\n";
    if (!a.nodes.empty()) {out += mark + "nodes: " + comment_safe(joined(a.nodes)) + "\n";}
    out += mark + a.apply + "\n";
    out += mark + a.caveat + "\n";
    if (a.option > 1) {
      out += mark + "an alternative, instead of the preferred one:\n" + prefixed(a.content, mark);
    } else {
      out += a.content;
    }
  }
  return out;
}

}  // namespace fastdds_transport_viz

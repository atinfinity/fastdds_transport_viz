// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
#include "fastdds_transport_viz/type_bounds.hpp"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>

// Lyrical deprecates the directory function and Rolling has the path one only; Humble has the
// directory one only.
#if __has_include(<ament_index_cpp/get_package_share_path.hpp>)
#include <ament_index_cpp/get_package_share_path.hpp>
#define FTV_HAS_PACKAGE_SHARE_PATH 1
#else
#include <ament_index_cpp/get_package_share_directory.hpp>
#define FTV_HAS_PACKAGE_SHARE_PATH 0
#endif

#include <nlohmann/json.hpp>

namespace fastdds_transport_viz
{

namespace
{

using nlohmann::json;

// type_description_interfaces/msg/FieldType: the base types, and what is added to their ids
// for an array, a bounded and an unbounded sequence of them.
constexpr uint64_t kNested = 1;
constexpr uint64_t kString = 17;
constexpr uint64_t kWString = 18;
constexpr uint64_t kBoundedString = 21;
constexpr uint64_t kBoundedWString = 22;
constexpr uint64_t kCollectionStep = 48;
constexpr uint64_t kArray = 1;
constexpr uint64_t kBoundedSequence = 2;
constexpr uint64_t kUnboundedSequence = 3;
constexpr int kMaxDepth = 64;

/// The name of a base type in a .msg file, "" for one whose bounds were not verified
/// (long double, wchar and the fixed strings, which .msg cannot spell, and unknown ids).
std::string base_name(uint64_t base)
{
  switch (base) {
    case 2: return "int8";
    case 3: return "uint8";
    case 4: return "int16";
    case 5: return "uint16";
    case 6: return "int32";
    case 7: return "uint32";
    case 8: return "int64";
    case 9: return "uint64";
    case 10: return "float32";
    case 11: return "float64";
    case 13: return "char";
    case 15: return "bool";
    case 16: return "byte";
    case kString:
    case kBoundedString: return "string";
    case kWString:
    case kBoundedWString: return "wstring";
    default: return "";
  }
}

bool is_identifier(const std::string & s)
{
  for (const char c : s) {
    const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    const bool digit = c >= '0' && c <= '9';
    if (!letter && !digit && c != '_') {return false;}
  }
  return !s.empty() && s.size() <= 255;
}

/// "package/msg/Name" cut at the slashes; empty when it is not of that form.
std::vector<std::string> split_type(const std::string & ros_type)
{
  std::vector<std::string> parts;
  std::istringstream in(ros_type);
  for (std::string part; std::getline(in, part, '/'); ) {
    parts.push_back(part);
  }
  const bool ok = parts.size() == 3 && ros_type.back() != '/' &&
    std::all_of(parts.begin(), parts.end(), is_identifier) &&
    (parts[1] == "msg" || parts[1] == "srv" || parts[1] == "action");
  return ok ? parts : std::vector<std::string>{};
}

/// Walks the members of a type. Everything it cannot vouch for makes the answer unknown.
class Walker
{
public:
  bool add(const json & description)
  {
    return descriptions_.emplace(
      description.at("type_name").get<std::string>(), &description.at("fields")).second;
  }

  /// true: bounded, false: unbounded (members() says why), unset: not known
  std::optional<bool> walk(const std::string & type, const std::string & prefix, int depth = 0)
  {
    const auto known = settled_.find(type);
    if (known != settled_.end()) {return known->second;}
    const auto it = descriptions_.find(type);
    if (it == descriptions_.end() || depth >= kMaxDepth || !it->second->is_array() ||
      !in_progress_.insert(type).second)
    {
      return std::nullopt;
    }
    bool unbounded = false;
    bool unknown = it->second->empty();   // the rmw gives an empty message one member
    for (const auto & f : *it->second) {
      const auto r = field(f, prefix, depth);
      unbounded |= r.has_value() && !*r;
      unknown |= !r.has_value();
      if (members_.size() >= kMaxUnboundedMembers) {break;}
    }
    in_progress_.erase(type);
    // an unbounded type is walked again for each path to it, up to kMaxUnboundedMembers
    if (unbounded) {return false;}
    const auto result = unknown ? std::nullopt : std::make_optional(true);
    settled_[type] = result;
    return result;
  }

  std::vector<std::string> members() const {return members_;}

private:
  std::optional<bool> field(const json & f, const std::string & prefix, int depth)
  {
    const auto name = f.at("name").get<std::string>();
    if (!is_identifier(name)) {return std::nullopt;}
    const auto & type = f.at("type");
    const auto id = type.at("type_id").get<uint64_t>();
    const uint64_t base = id % kCollectionStep;
    const uint64_t collection = id / kCollectionStep;
    if (collection > kUnboundedSequence) {return std::nullopt;}
    const auto capacity = std::to_string(type.at("capacity").get<uint64_t>());
    const std::string suffix =
      collection == kArray ? "[" + capacity + "]" :
      collection == kBoundedSequence ? "[<=" + capacity + "]" :
      collection == kUnboundedSequence ? "[]" : "";
    std::string shown = base_name(base);
    if (base == kNested) {
      shown = type.at("nested_type_name").get<std::string>();
      if (split_type(shown).empty()) {return std::nullopt;}
    }
    if (shown.empty()) {return std::nullopt;}
    if (base == kBoundedString || base == kBoundedWString) {
      shown += "<=" + std::to_string(type.at("string_capacity").get<uint64_t>());
    }
    const bool string = base == kString || base == kWString || base == kBoundedString ||
      base == kBoundedWString;
    if (string || collection == kUnboundedSequence) {
      members_.push_back(prefix + name + ": " + shown + suffix);
      return false;
    }
    if (base != kNested) {return true;}
    return walk(shown, prefix + name + (suffix.empty() ? "." : "[]."), depth + 1);
  }

  std::map<std::string, const json *> descriptions_;
  std::map<std::string, std::optional<bool>> settled_;
  std::set<std::string> in_progress_;
  std::vector<std::string> members_;
};

std::string ament_share_directory(const std::string & package)
{
  try {
#if FTV_HAS_PACKAGE_SHARE_PATH
    return ament_index_cpp::get_package_share_path(package).string();
#else
    return ament_index_cpp::get_package_share_directory(package);
#endif
  } catch (const std::exception &) {
    return "";   // not installed here, or no index (AMENT_PREFIX_PATH is not set)
  }
}

}  // namespace

std::optional<std::pair<std::string, std::string>> type_description_file(
  const std::string & ros_type)
{
  const auto parts = split_type(ros_type);
  if (parts.empty()) {return std::nullopt;}
  std::string name = parts[2];
  if (parts[1] != "msg") {
    // X_Request, X_SendGoal_Request, X_FeedbackMessage, ...: interface names have no "_"
    name = name.substr(0, name.find('_'));
    if (name.empty()) {return std::nullopt;}
  }
  return std::make_pair(parts[0], parts[1] + "/" + name + ".json");
}

TypeBounds analyze_type_description(
  const std::string & text, const std::string & ros_type, const std::string & type_hash)
{
  if (type_hash.empty()) {return {};}
  try {
    const json root = json::parse(text);
    bool same = false;
    for (const auto & h : root.at("type_hashes")) {
      if (h.at("type_name").get<std::string>() != ros_type) {continue;}
      if (h.at("hash_string").get<std::string>() != type_hash) {return {};}
      same = true;
    }
    if (!same) {return {};}
    Walker walker;
    const auto & message = root.at("type_description_msg");
    if (!walker.add(message.at("type_description"))) {return {};}
    for (const auto & d : message.at("referenced_type_descriptions")) {
      if (!walker.add(d)) {return {};}
    }
    TypeBounds bounds;
    bounds.bounded = walker.walk(ros_type, "");
    bounds.unbounded_members = walker.members();
    return bounds;
  } catch (const json::exception &) {
    return {};
  }
}

TypeBoundsCache::TypeBoundsCache()
: TypeBoundsCache(ament_share_directory) {}

TypeBoundsCache::TypeBoundsCache(ShareDirectory share_directory)
: share_directory_(std::move(share_directory)) {}

TypeBounds TypeBoundsCache::lookup(
  const std::string & ros_type, const std::string & type_hash, Clock::time_point now)
{
  if (type_hash.empty()) {return {};}
  const auto key = std::make_pair(ros_type, type_hash);
  const auto it = entries_.find(key);
  if (it != entries_.end() && (it->second.bounds.bounded || now - it->second.read < kRetry)) {
    return it->second.bounds;
  }
  if (it == entries_.end() && entries_.size() >= kMaxEntries) {entries_.clear();}
  auto & entry = entries_[key];
  entry = Entry{read(ros_type, type_hash), now};
  return entry.bounds;
}

TypeBounds TypeBoundsCache::read(
  const std::string & ros_type, const std::string & type_hash) const
{
  const auto file = type_description_file(ros_type);
  if (!file) {return {};}
  const std::string share = share_directory_(file->first);
  if (share.empty()) {return {};}
  const std::filesystem::path path = std::filesystem::path(share) / file->second;
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) {return {};}
  const auto size = std::filesystem::file_size(path, ec);
  if (ec || size > kMaxFileSize) {return {};}
  std::ifstream in(path, std::ios::binary);
  std::string text(static_cast<size_t>(size), '\0');
  in.read(&text[0], static_cast<std::streamsize>(text.size()));
  text.resize(static_cast<size_t>(in.gcount()));
  return analyze_type_description(text, ros_type, type_hash);
}

}  // namespace fastdds_transport_viz

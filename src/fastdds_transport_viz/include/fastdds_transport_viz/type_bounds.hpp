// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
#ifndef FASTDDS_TRANSPORT_VIZ__TYPE_BOUNDS_HPP_
#define FASTDDS_TRANSPORT_VIZ__TYPE_BOUNDS_HPP_

#include <chrono>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fastdds_transport_viz
{

/// Whether Fast DDS considers a ROS type bounded under rmw_fastrtps (#251): the rmw takes it
/// from the generated max_serialized_size, where every string or wstring (one with an upper
/// bound too) and every unbounded sequence makes the type unbounded. A bounded type may still
/// not use data-sharing (keys, size); these are not looked at.
struct TypeBounds
{
  std::optional<bool> bounded;   // unset: not known
  // what makes it unbounded, e.g. "header.frame_id: string"; the first kMaxUnboundedMembers
  std::vector<std::string> unbounded_members;
};

constexpr size_t kMaxUnboundedMembers = 8;

/// The share-relative path of the type description that defines `ros_type`
/// ("std_msgs/msg/String" -> {"std_msgs", "msg/String.json"}; a service's or an action's
/// implicit types are in the file of the interface itself). Unset when `ros_type` is not the
/// name of a ROS interface type.
std::optional<std::pair<std::string, std::string>> type_description_file(
  const std::string & ros_type);

/// Reads `text`, an installed type description (share/<package>/msg/<Name>.json of ROS 2
/// Jazzy and later). `bounded` is only set when the file gives exactly `type_hash` for
/// `ros_type`: the definition is then the one the endpoint was built from.
TypeBounds analyze_type_description(
  const std::string & text, const std::string & ros_type, const std::string & type_hash);

/// The share directory of `package` in the ament index (AMENT_PREFIX_PATH); "" when it is not
/// installed or there is no index.
std::string ament_share_directory(const std::string & package);

/// The bounds of the types of the observed endpoints, out of the installed packages. Nothing
/// is loaded or executed, only JSON files are read.
class TypeBoundsCache
{
public:
  /// `share_directory` gives the share directory of a package, "" when it is not installed.
  using ShareDirectory = std::function<std::string(const std::string &)>;
  using Clock = std::chrono::steady_clock;

  /// Looks the packages up in the ament index.
  TypeBoundsCache();
  explicit TypeBoundsCache(ShareDirectory share_directory);

  /// A known result is kept: the hash names the definition, so it cannot change. An unknown
  /// one is looked up again after kRetry, as the package may have been built meanwhile.
  TypeBounds lookup(
    const std::string & ros_type, const std::string & type_hash,
    Clock::time_point now = Clock::now());

  static constexpr std::chrono::seconds kRetry{30};
  static constexpr size_t kMaxEntries = 4096;
  static constexpr size_t kMaxFileSize = 4 * 1024 * 1024;

private:
  struct Entry
  {
    TypeBounds bounds;
    Clock::time_point read;
  };
  TypeBounds read(const std::string & ros_type, const std::string & type_hash) const;

  ShareDirectory share_directory_;
  std::map<std::pair<std::string, std::string>, Entry> entries_;
};

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__TYPE_BOUNDS_HPP_

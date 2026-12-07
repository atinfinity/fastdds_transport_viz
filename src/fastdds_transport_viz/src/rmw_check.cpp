// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/rmw_check.hpp"

#include <optional>
#include <regex>
#include <stdexcept>
#include <string>

namespace fastdds_transport_viz
{

RmwVerdict rmw_verdict(
  const std::optional<std::string> & identifier, const std::string & requested,
  const std::string & load_error)
{
  if (!identifier) {
    return {RmwVerdictKind::Reject,
      "cannot load the RMW named by RMW_IMPLEMENTATION=" +
      (requested.empty() ? std::string("(unset)") : requested) +
      (load_error.empty() ? std::string() : ": " + load_error)};
  }
  if (*identifier == kSupportedRmw || *identifier == kSupportedRmwDynamic) {
    return {RmwVerdictKind::Accept, ""};
  }
  return {RmwVerdictKind::Reject,
    "RMW is " + *identifier + "; this tool observes Fast DDS and needs " + kSupportedRmw +
    " (set RMW_IMPLEMENTATION=" + kSupportedRmw + ", see Limitations in the README)"};
}

std::optional<PackageVersion> parse_package_version(const std::string & package_xml)
{
  // format 3 allows attributes on <version> (compatibility="..."); the <?xml version="1.0"?>
  // declaration does not match
  static const std::regex re(R"(<version(\s[^>]*)?>\s*(\d+)\.(\d+)\.(\d+)\s*</version>)");
  std::smatch m;
  if (!std::regex_search(package_xml, m, re)) {
    return std::nullopt;
  }
  try {
    return PackageVersion{std::stoi(m[2].str()), std::stoi(m[3].str()), std::stoi(m[4].str())};
  } catch (const std::exception &) {   // out of range
    return std::nullopt;
  }
}

bool rmw_has_legacy_profiles_fallback(const std::optional<PackageVersion> & version)
{
  return !version || *version < kRmwWithoutLegacyProfilesFallback;
}

std::string to_string(const PackageVersion & version)
{
  return std::to_string(version[0]) + "." + std::to_string(version[1]) + "." +
         std::to_string(version[2]);
}

}  // namespace fastdds_transport_viz

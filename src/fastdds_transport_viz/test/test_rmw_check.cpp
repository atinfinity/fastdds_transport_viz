// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <gtest/gtest.h>

#include <optional>
#include <string>

#include "fastdds_transport_viz/rmw_check.hpp"

using fastdds_transport_viz::rmw_verdict;
using fastdds_transport_viz::RmwVerdictKind;

TEST(RmwCheck, FastrtpsCppIsAcceptedSilently)
{
  const auto v = rmw_verdict(std::string("rmw_fastrtps_cpp"), "rmw_fastrtps_cpp", "");
  EXPECT_EQ(v.kind, RmwVerdictKind::Accept);
  EXPECT_TRUE(v.message.empty());
  // the default RMW (RMW_IMPLEMENTATION unset) is judged by the identifier, not the variable
  EXPECT_EQ(rmw_verdict(std::string("rmw_fastrtps_cpp"), "", "").kind, RmwVerdictKind::Accept);
}

TEST(RmwCheck, FastrtpsDynamicCppIsAcceptedSilently)
{
  const auto v = rmw_verdict(
    std::string("rmw_fastrtps_dynamic_cpp"), "rmw_fastrtps_dynamic_cpp", "");
  EXPECT_EQ(v.kind, RmwVerdictKind::Accept);
  EXPECT_TRUE(v.message.empty()) << v.message;
}

TEST(RmwCheck, OtherMiddlewareIsRejectedNamingItAndTheFix)
{
  for (const char * other : {"rmw_cyclonedds_cpp", "rmw_zenoh_cpp", "rmw_connextdds"}) {
    const auto v = rmw_verdict(std::string(other), other, "");
    EXPECT_EQ(v.kind, RmwVerdictKind::Reject) << other;
    EXPECT_EQ(v.message.rfind(std::string("RMW is ") + other + ";", 0), 0u) << v.message;
    EXPECT_NE(v.message.find("RMW_IMPLEMENTATION=rmw_fastrtps_cpp"), std::string::npos);
    EXPECT_EQ(v.message.find("transport_viz:"), std::string::npos) <<
      "no program prefix: transport_viz and ros2 transport add their own";
  }
}

TEST(RmwCheck, UnloadableRmwIsRejectedWithTheRmwError)
{
  const auto v = rmw_verdict(std::nullopt, "rmw_bogus_cpp", "failed to load shared library");
  EXPECT_EQ(v.kind, RmwVerdictKind::Reject);
  EXPECT_EQ(
    v.message,
    "cannot load the RMW named by RMW_IMPLEMENTATION=rmw_bogus_cpp: failed to load shared "
    "library");
  // unset variable and no error text: still a complete sentence
  EXPECT_EQ(
    rmw_verdict(std::nullopt, "", "").message,
    "cannot load the RMW named by RMW_IMPLEMENTATION=(unset)");
}

namespace
{

std::string package_xml(const std::string & version_element)
{
  return "<?xml version=\"1.0\"?>\n"
         "<?xml-model href=\"http://download.ros.org/schema/package_format3.xsd\"?>\n"
         "<package format=\"3\">\n  <name>rmw_fastrtps_cpp</name>\n  " + version_element +
         "\n  <description>x</description>\n</package>\n";
}

// The fallback of rmw_fastrtps_cpp that loads FASTRTPS_DEFAULT_PROFILES_FILE on Fast DDS 3.x
// (ros2/rmw_fastrtps#986, #329), for the <version> element of its package.xml.
bool fallback(const std::string & version_element)
{
  return fastdds_transport_viz::rmw_has_legacy_profiles_fallback(
    fastdds_transport_viz::parse_package_version(package_xml(version_element)));
}

}  // namespace

TEST(RmwCheck, PackageVersionIsParsed)
{
  using fastdds_transport_viz::PackageVersion;
  using fastdds_transport_viz::parse_package_version;
  EXPECT_EQ(
    parse_package_version(package_xml("<version>9.6.3</version>")), (PackageVersion{9, 6, 3}));
  EXPECT_EQ(
    parse_package_version(package_xml("<version> 10.0.12 </version>")),
    (PackageVersion{10, 0, 12}));
  // format 3 allows a compatibility attribute
  EXPECT_EQ(
    parse_package_version(package_xml("<version compatibility=\"9.6.0\">9.6.3</version>")),
    (PackageVersion{9, 6, 3}));
  EXPECT_EQ(fastdds_transport_viz::to_string(PackageVersion{9, 10, 0}), "9.10.0");
}

TEST(RmwCheck, NoOrUnparsablePackageVersionIsUnknown)
{
  using fastdds_transport_viz::parse_package_version;
  EXPECT_EQ(parse_package_version(""), std::nullopt);
  EXPECT_EQ(parse_package_version("garbage"), std::nullopt);
  // the XML declaration's version="1.0" is not the package version
  EXPECT_EQ(parse_package_version(package_xml("")), std::nullopt);
  EXPECT_EQ(parse_package_version(package_xml("<version></version>")), std::nullopt);
  EXPECT_EQ(parse_package_version(package_xml("<version>9.6</version>")), std::nullopt);
  EXPECT_EQ(parse_package_version(package_xml("<version>9.6.x</version>")), std::nullopt);
  EXPECT_EQ(parse_package_version(package_xml("<version>9.6.3.1</version>")), std::nullopt);
  EXPECT_EQ(
    parse_package_version(package_xml("<version>99999999999.0.0</version>")), std::nullopt);
}

TEST(RmwCheck, LegacyProfilesFallbackBefore963)
{
  EXPECT_TRUE(fallback("<version>9.6.2</version>"));
  EXPECT_TRUE(fallback("<version>8.4.4</version>"));    // Jazzy
  EXPECT_TRUE(fallback("<version>9.4.10</version>"));   // Lyrical
  EXPECT_TRUE(fallback("<version>6.2.11</version>"));   // Humble
  EXPECT_FALSE(fallback("<version>9.6.3</version>"));
  EXPECT_FALSE(fallback("<version>9.6.10</version>"));
  EXPECT_FALSE(fallback("<version>9.10.0</version>"));
  EXPECT_FALSE(fallback("<version>10.0.0</version>"));
}

TEST(RmwCheck, UnknownVersionKeepsLegacyProfilesFallback)
{
  // not installed, or no version to read: today's behaviour, the file is loaded
  EXPECT_TRUE(fastdds_transport_viz::rmw_has_legacy_profiles_fallback(std::nullopt));
  EXPECT_TRUE(fallback(""));
  EXPECT_TRUE(fallback("<version>garbage</version>"));
  const auto garbage = fastdds_transport_viz::parse_package_version("garbage");
  EXPECT_TRUE(fastdds_transport_viz::rmw_has_legacy_profiles_fallback(garbage));
}

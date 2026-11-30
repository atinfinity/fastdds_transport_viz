// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
#include <gtest/gtest.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "fastdds_transport_viz/type_bounds.hpp"

using fastdds_transport_viz::TypeBounds;
using fastdds_transport_viz::TypeBoundsCache;
using fastdds_transport_viz::analyze_type_description;
using fastdds_transport_viz::type_description_file;
using nlohmann::json;

namespace
{

using Members = std::vector<std::string>;
const std::string HASH = "RIHS01_" + std::string(64, 'a');   // NOLINT(runtime/string)

json field(
  const std::string & name, int id, const std::string & nested = "", int capacity = 0,
  int string_capacity = 0)
{
  return {{"name", name}, {"default_value", ""},
    {"type", {{"type_id", id}, {"capacity", capacity}, {"string_capacity", string_capacity},
        {"nested_type_name", nested}}}};
}

json message(const std::string & name, const std::vector<json> & fields)
{
  return {{"type_name", name}, {"fields", fields}};
}

json document(const json & main, const std::vector<json> & referenced = {})
{
  json hashes = json::array({{{"type_name", main["type_name"]}, {"hash_string", HASH}}});
  for (const auto & r : referenced) {
    hashes.push_back({{"type_name", r["type_name"]}, {"hash_string", HASH}});
  }
  json doc;
  doc["type_description_msg"]["type_description"] = main;
  doc["type_description_msg"]["referenced_type_descriptions"] = referenced;
  doc["type_hashes"] = hashes;
  return doc;
}

TypeBounds of_fields(const std::vector<json> & fields, const std::vector<json> & referenced = {})
{
  return analyze_type_description(
    document(message("p/msg/T", fields), referenced).dump(), "p/msg/T", HASH);
}

void expect_unbounded(const std::vector<json> & fields, const Members & members)
{
  const auto b = of_fields(fields);
  EXPECT_EQ(b.bounded, std::optional<bool>(false)) << members.front();
  EXPECT_EQ(b.unbounded_members, members);
}

const json TIME = message("b/msg/Time", {field("sec", 6), field("nanosec", 7)});   // NOLINT
const json HEADER =   // NOLINT(runtime/string)
  message("s/msg/Header", {field("stamp", 1, "b/msg/Time"), field("frame_id", 17)});

}  // namespace

TEST(TypeBounds, StringsAreUnboundedWithAnUpperBoundToo)
{
  expect_unbounded({field("data", 17)}, {"data: string"});
  expect_unbounded({field("data", 18)}, {"data: wstring"});
  expect_unbounded({field("data", 21, "", 0, 16)}, {"data: string<=16"});
  expect_unbounded({field("data", 22, "", 0, 16)}, {"data: wstring<=16"});
  expect_unbounded({field("data", 65, "", 2)}, {"data: string[2]"});
  expect_unbounded({field("data", 117, "", 2, 4)}, {"data: string<=4[<=2]"});
  expect_unbounded({field("data", 166, "", 0, 4)}, {"data: wstring<=4[]"});
}

TEST(TypeBounds, SequencesAreUnboundedWithoutAnUpperBound)
{
  expect_unbounded({field("data", 147)}, {"data: uint8[]"});
  expect_unbounded({field("a", 11), field("data", 155)}, {"data: float64[]"});
  EXPECT_EQ(of_fields({field("data", 99, "", 8)}).bounded, std::optional<bool>(true));
  EXPECT_EQ(of_fields({field("data", 51, "", 16)}).bounded, std::optional<bool>(true));
}

TEST(TypeBounds, EveryPrimitiveIsBounded)
{
  std::vector<json> fields;
  for (int id : {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 16}) {
    fields.push_back(field("f" + std::to_string(id), id));
    fields.push_back(field("a" + std::to_string(id), id + 48, "", 3));
    fields.push_back(field("s" + std::to_string(id), id + 96, "", 3));
  }
  const auto b = of_fields(fields);
  EXPECT_EQ(b.bounded, std::optional<bool>(true));
  EXPECT_TRUE(b.unbounded_members.empty());
}

TEST(TypeBounds, NestedMembersAreNamedByTheirPath)
{
  auto b = of_fields({field("header", 1, "s/msg/Header"), field("x", 11)}, {HEADER, TIME});
  EXPECT_EQ(b.bounded, std::optional<bool>(false));
  EXPECT_EQ(b.unbounded_members, Members{"header.frame_id: string"});
  b = of_fields(
    {field("a", 49, "s/msg/Header", 2), field("b", 97, "s/msg/Header", 2),
      field("c", 145, "b/msg/Time")}, {HEADER, TIME});
  EXPECT_EQ(
    b.unbounded_members,
    (Members{"a[].frame_id: string", "b[].frame_id: string", "c: b/msg/Time[]"}));
  EXPECT_EQ(
    of_fields({field("t", 1, "b/msg/Time"), field("u", 97, "b/msg/Time", 2)}, {TIME}).bounded,
    std::optional<bool>(true));
}

TEST(TypeBounds, TheMembersAreCapped)
{
  std::vector<json> fields;
  for (int i = 0; i < 20; ++i) {
    fields.push_back(field("h" + std::to_string(i), 1, "s/msg/Header"));
  }
  const auto b = of_fields(fields, {HEADER, TIME});
  EXPECT_EQ(b.bounded, std::optional<bool>(false));
  EXPECT_EQ(b.unbounded_members.size(), fastdds_transport_viz::kMaxUnboundedMembers);
}

TEST(TypeBounds, OnlyTheDefinitionOfTheAnnouncedHashCounts)
{
  const auto doc = document(message("p/msg/T", {field("data", 17)}));
  const auto other = "RIHS01_" + std::string(64, 'b');
  EXPECT_TRUE(analyze_type_description(doc.dump(), "p/msg/T", HASH).bounded.has_value());
  EXPECT_FALSE(analyze_type_description(doc.dump(), "p/msg/T", other).bounded.has_value());
  EXPECT_FALSE(analyze_type_description(doc.dump(), "p/msg/T", "").bounded.has_value());
  EXPECT_FALSE(analyze_type_description(doc.dump(), "p/msg/U", HASH).bounded.has_value());
  auto two = doc;
  two["type_hashes"].push_back({{"type_name", "p/msg/T"}, {"hash_string", other}});
  EXPECT_FALSE(analyze_type_description(two.dump(), "p/msg/T", HASH).bounded.has_value());
}

TEST(TypeBounds, WhatIsNotUnderstoodIsUnknown)
{
  for (const int id : {0, 12, 14, 19, 20, 23, 47, 48, 60, 110, 192, 193, 209, 255}) {
    EXPECT_FALSE(of_fields({field("x", id)}).bounded.has_value()) << id;
    // ... and a member known to be unbounded decides all the same
    EXPECT_EQ(
      of_fields({field("x", id), field("d", 17)}).bounded, std::optional<bool>(false)) << id;
  }
  EXPECT_FALSE(of_fields({field("x", 1, "p/msg/Missing")}).bounded.has_value());
  EXPECT_FALSE(of_fields({field("x", 1, "../../x")}).bounded.has_value());
  EXPECT_FALSE(of_fields({field("<b>", 17)}).bounded.has_value());
  EXPECT_FALSE(of_fields({}).bounded.has_value());
  EXPECT_FALSE(of_fields({field("x", 1, "b/msg/Time")}, {TIME, TIME}).bounded.has_value());
  const auto good = document(message("p/msg/T", {field("data", 17)}));
  for (const std::string & text : {std::string(), std::string("{"), std::string("[]"),
      std::string("{\"type_hashes\": 3}"), good.dump().substr(0, 100)})
  {
    EXPECT_FALSE(analyze_type_description(text, "p/msg/T", HASH).bounded.has_value()) << text;
  }
  auto bad = good;
  bad["type_description_msg"]["type_description"]["fields"][0]["type"]["type_id"] = "string";
  EXPECT_FALSE(analyze_type_description(bad.dump(), "p/msg/T", HASH).bounded.has_value());
}

TEST(TypeBounds, RecursionEnds)
{
  const auto self = field("next", 1, "p/msg/T");
  EXPECT_FALSE(of_fields({self}).bounded.has_value());
  const auto b = of_fields({self, field("data", 17)});
  EXPECT_EQ(b.bounded, std::optional<bool>(false));
  EXPECT_EQ(b.unbounded_members, Members{"data: string"});
  // each type twice in the next one: 2^40 paths, and deeper than the limit
  for (const int depth : {40, 100}) {
    std::vector<json> types;
    for (int i = 0; i < depth; ++i) {
      const auto next = "p/msg/N" + std::to_string(i + 1);
      types.push_back(
        message(
          "p/msg/N" + std::to_string(i), {field("a", 1, next), field("b", 1, next)}));
    }
    types.push_back(message("p/msg/N" + std::to_string(depth), {field("x", 6)}));
    EXPECT_EQ(
      of_fields({field("n", 1, "p/msg/N0")}, types).bounded,
      depth == 40 ? std::make_optional(true) : std::nullopt);
  }
}

TEST(TypeBounds, TheFileOfAnImplicitTypeIsTheOneOfItsInterface)
{
  using File = std::optional<std::pair<std::string, std::string>>;
  auto file = [](const std::string & a, const std::string & b) {
      return File(std::make_pair(a, b));
    };
  EXPECT_EQ(type_description_file("std_msgs/msg/String"), file("std_msgs", "msg/String.json"));
  EXPECT_EQ(type_description_file("p/srv/Add_Request"), file("p", "srv/Add.json"));
  EXPECT_EQ(type_description_file("p/srv/Add_Response"), file("p", "srv/Add.json"));
  EXPECT_EQ(type_description_file("p/action/Go_FeedbackMessage"), file("p", "action/Go.json"));
  EXPECT_EQ(type_description_file("p/action/Go_SendGoal_Request"), file("p", "action/Go.json"));
  for (const auto * hostile : {"", "/", "String", "std_msgs/String", "a/b/c", "../msg/T",
      "p/msg/../T", "p/msg/..", "p/msg/T/", "p/msg/T/x", "/p/msg/T", "p//T", "p/msg/T.x",
      "p/msg/T\n", "p q/msg/T", "p/srv/_Request"})
  {
    EXPECT_FALSE(type_description_file(hostile).has_value()) << hostile;
  }
  EXPECT_FALSE(type_description_file("p/msg/" + std::string(256, 'x')).has_value());
  EXPECT_FALSE(type_description_file(std::string("p/msg/T\0x", 9)).has_value());
}

TEST(TypeBounds, TheCacheReadsInstalledFiles)
{
  namespace fs = std::filesystem;
  const fs::path root =
    fs::path(testing::TempDir()) / ("ftv_type_bounds_" + std::to_string(getpid()));
  fs::create_directories(root / "msg");
  const auto write = [&](const std::string & name, const std::string & text) {
      std::ofstream(root / "msg" / name) << text;
    };
  int lookups = 0;
  TypeBoundsCache cache([&](const std::string & package) {
      ++lookups;
      return package == "p" ? root.string() : "";
    });
  const auto t0 = TypeBoundsCache::Clock::now();
  EXPECT_FALSE(cache.lookup("p/msg/T", "", t0).bounded.has_value());
  EXPECT_EQ(lookups, 0) << "Humble announces no hash: nothing to look for";
  EXPECT_FALSE(cache.lookup("../msg/T", HASH, t0).bounded.has_value());
  EXPECT_EQ(lookups, 0);
  EXPECT_FALSE(cache.lookup("q/msg/T", HASH, t0).bounded.has_value());
  EXPECT_FALSE(cache.lookup("p/msg/T", HASH, t0).bounded.has_value());
  EXPECT_EQ(lookups, 2);
  // an unknown type is looked up again, but not on every refresh of --watch
  write("T.json", document(message("p/msg/T", {field("data", 17)})).dump());
  EXPECT_FALSE(cache.lookup("p/msg/T", HASH, t0).bounded.has_value());
  EXPECT_EQ(lookups, 2);
  const auto t1 = t0 + TypeBoundsCache::kRetry;
  EXPECT_EQ(cache.lookup("p/msg/T", HASH, t1).unbounded_members, Members{"data: string"});
  EXPECT_EQ(lookups, 3);
  // a known one stays: the hash is that of this very definition
  fs::remove(root / "msg" / "T.json");
  EXPECT_TRUE(cache.lookup("p/msg/T", HASH, t1 + std::chrono::hours(1)).bounded.has_value());
  EXPECT_EQ(lookups, 3);
  // too large, and not a file
  write(
    "Big.json", document(message("p/msg/Big", {field("data", 17)})).dump() +
    std::string(TypeBoundsCache::kMaxFileSize, ' '));
  EXPECT_FALSE(cache.lookup("p/msg/Big", HASH, t0).bounded.has_value());
  fs::create_directories(root / "msg" / "Dir.json");
  EXPECT_FALSE(cache.lookup("p/msg/Dir", HASH, t0).bounded.has_value());
  // the cache does not grow without end
  for (size_t i = 0; i < TypeBoundsCache::kMaxEntries + 10; ++i) {
    cache.lookup("q/msg/T" + std::to_string(i), HASH, t0);
  }
  EXPECT_FALSE(cache.lookup("p/msg/T", HASH, t0).bounded.has_value()) << "cleared meanwhile";
  fs::remove_all(root);
}

TEST(TypeBounds, TheAmentIndexFindsInstalledPackages)
{
  // the installed file and its hash, found without the code under test
  std::string hash;
  const char * prefixes = std::getenv("AMENT_PREFIX_PATH");
  std::istringstream in(prefixes ? prefixes : "");
  for (std::string prefix; hash.empty() && std::getline(in, prefix, ':'); ) {
    std::ifstream file(prefix + "/share/std_msgs/msg/String.json");
    if (!file) {continue;}
    const json installed = json::parse(file);
    for (const auto & h : installed.at("type_hashes")) {
      if (h.at("type_name") == "std_msgs/msg/String") {hash = h.at("hash_string");}
    }
  }
  const char * distro = std::getenv("ROS_DISTRO");
  if (distro && std::string(distro) == "humble") {
    EXPECT_EQ(hash, "") << "Humble installs no type descriptions";
    GTEST_SKIP();
  }
  ASSERT_NE(hash, "") << "no std_msgs/msg/String.json below AMENT_PREFIX_PATH";
  TypeBoundsCache cache;
  const auto found = cache.lookup("std_msgs/msg/String", hash);
  EXPECT_EQ(found.bounded, std::optional<bool>(false));
  EXPECT_EQ(found.unbounded_members, Members{"data: string"});
  // the same file, of another definition than the announced one
  EXPECT_FALSE(cache.lookup("std_msgs/msg/String", HASH).bounded.has_value());
  // not installed
  EXPECT_FALSE(cache.lookup("ftv_not_installed/msg/String", hash).bounded.has_value());
}

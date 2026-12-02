// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// `transport_viz advise` (#248). Every artifact it can print is checked here by what would
// read it: the XML by Fast DDS, the shell lines by sh, the C++ lines by the compiler (the
// Python ones are run by test_cli_args.py).

#include <sys/wait.h>
#include <unistd.h>

#include <gtest/gtest.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/fastdds_compat.hpp"

#include <fastdds/dds/domain/DomainParticipantFactory.hpp>
#include <fastdds/dds/publisher/qos/DataWriterQos.hpp>
#include <fastdds/dds/subscriber/qos/DataReaderQos.hpp>

#include "rclcpp/qos.hpp"

#include "fastdds_transport_viz/advice.hpp"
#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/fastdds_util.hpp"
#include "fastdds_transport_viz/render.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{
const std::vector<AdviceTarget> kTargets{AdviceTarget::Humble, AdviceTarget::Jazzy,
  AdviceTarget::Kilted, AdviceTarget::Lyrical, AdviceTarget::Rolling};

/// A snapshot of one pair: /w of process 1 -> /r of process 2 on /t, over `transport`.
struct Scene
{
  Snapshot snap;
  Scene(const std::vector<std::string> & codes, Transport transport)
  {
    snap.endpoints.reserve(8);
    add(codes, transport, "/t", "/w", "/r");
  }
  Endpoint & endpoint(size_t i) {return snap.endpoints[i];}
  Pair & pair(size_t i = 0) {return snap.topics[i].pairs[0];}
  void add(
    const std::vector<std::string> & codes, Transport transport, const std::string & name,
    const std::string & writer, const std::string & reader)
  {
    TopicSummary t;
    t.dds_topic = "rt" + name;
    t.display_topic = name;
    t.is_ros_topic = true;
    t.kind = TopicKind::Topic;
    snap.topics.push_back(t);
    Pair p;
    p.writer = add_endpoint(true, writer);
    p.reader = add_endpoint(false, reader);
    p.verdict.transport = transport;
    p.verdict.reasons = codes;
    snap.topics.back().pairs.push_back(p);
  }
  const Endpoint * add_endpoint(bool writer, const std::string & node)
  {
    Endpoint e;
    e.is_writer = writer;
    e.guid_bytes = {0x01, 0x0f};
    e.host_id = {1, 15, 0, 1};
    e.node_name = node;
    e.participant_guid_prefix = "01.0f.00.01.00.00.00." + std::string(writer ? "0a" : "0b") +
      ".00.00.00.0" + std::to_string(snap.endpoints.size());
    e.guid = e.participant_guid_prefix + (writer ? "|00.00.10.03" : "|00.00.10.04");
    e.qos.reliability = "RELIABLE";
    e.qos.durability = "VOLATILE";
    e.qos.data_sharing = DataSharingKind::Off;
    snap.endpoints.push_back(e);
    return &snap.endpoints.back();
  }
  Advice advise(AdviceTarget target = AdviceTarget::Jazzy) const
  {
    return remedy_actions(snap, target, advice_facts(snap));
  }
};

/// Makes the pair `i` of `s` one whose datagrams leave in `fragments` IP fragments at `mtu`,
/// from a writer that announces `kinds`.
void fragment(
  Scene & s, size_t i = 0, uint64_t mtu = 1500, uint64_t fragments = 41,
  const std::vector<LocatorKind> & kinds = {LocatorKind::SHM, LocatorKind::UDPv4})
{
  Endpoint & w = s.endpoint(2 * i);
  for (const auto kind : kinds) {
    w.unicast.push_back({kind, kind == LocatorKind::SHM ? "" : "192.168.1.5", 7410});
  }
  if (!s.snap.host.fragmentation) {s.snap.host.fragmentation.emplace();}
  s.snap.host.fragmentation->push_back(
    {w.guid, s.endpoint(2 * i + 1).guid, mtu, 60000, fragments});
  s.snap.host.warnings = {"udp-fragmentation-heavy"};
}

/// An overflowed socket of /slow on a host whose sockets can have `rmem_max` at most.
void overflow(Scene & s, std::optional<uint64_t> rmem_max, const std::string & node = "/slow")
{
  s.snap.host.warnings.push_back("udp-receive-buffer-overflow");
  s.snap.host.window_s = 6.5;
  s.snap.host.rmem_max = rmem_max;
  s.snap.host.rmem_default = 212992;
  s.snap.host.overflows.push_back({"P1", {node}, LocatorKind::UDPv4, 7411, 12});
}

/// A profile that asks for `receive` and `send` on a host that allows 4 MiB of each.
void too_small(Scene & s, uint64_t receive, uint64_t send)
{
  s.snap.host.warnings.push_back("socket-buffer-too-small");
  s.snap.host.rmem_max = 4194304;
  s.snap.host.wmem_max = 4194304;
  s.snap.host.profile.emplace();
  s.snap.host.profile->receive_buffer_bytes = receive;
  s.snap.host.profile->send_buffer_bytes = send;
}

std::vector<AdviceAction> of_kind(const Advice & advice, AdviceKind kind)
{
  std::vector<AdviceAction> out;
  for (const auto & a : advice.actions) {
    if (a.kind == kind) {out.push_back(a);}
  }
  return out;
}

std::vector<std::string> contents(const Advice & advice)
{
  std::vector<std::string> out;
  for (const auto & a : advice.actions) {
    out.push_back(a.content);
  }
  return out;
}

/// What an `sh` running `script` prints, and its exit status.
std::pair<int, std::string> shell(const std::string & script)
{
  char path[] = "/tmp/ftv_advice_XXXXXX";
  const int fd = ::mkstemp(path);
  (void)!::write(fd, script.data(), script.size());
  ::close(fd);
  FILE * pipe = ::popen((std::string("sh ") + path + " 2>/dev/null").c_str(), "r");
  std::string out;
  std::array<char, 256> buf;
  while (size_t n = ::fread(buf.data(), 1, buf.size(), pipe)) {
    out.append(buf.data(), n);
  }
  const int status = ::pclose(pipe);
  ::unlink(path);
  return {WIFEXITED(status) ? WEXITSTATUS(status) : -1, out};
}

std::string replaced(std::string text, const std::string & from, const std::string & to)
{
  for (size_t i = text.find(from); i != std::string::npos; i = text.find(from, i + to.size())) {
    text.replace(i, from.size(), to);
  }
  return text;
}

bool load_xml(const std::string & content)
{
  char path[] = "/tmp/ftv_advice_XXXXXX.xml";
  const int fd = ::mkstemps(path, 4);
  (void)!::write(fd, content.data(), content.size());
  ::close(fd);
  auto * factory = eprosima::fastdds::dds::DomainParticipantFactory::get_instance();
  const bool ok = retcode_ok(factory->load_XML_profiles_file(path));
  ::unlink(path);
  return ok;
}

const char kEvil[] = "/a-->--\n<x/>$(touch /tmp/ftv_evil)`id`\\";

/// Every distinct scene an action comes from, with names that try to escape the artifact.
std::vector<Advice> every_advice(AdviceTarget target, const std::string & name)
{
  std::vector<Advice> out;
  const auto with = [&](const std::vector<std::string> & codes, Transport transport) {
      Scene s({"same-host-guid"}, Transport::SHM);
      s.snap.topics.clear();
      s.snap.endpoints.clear();
      s.add(codes, transport, name, name, name);
      return s;
    };
  out.push_back(with({"reader-no-shm-locator"}, Transport::UDPv4).advise(target));
  out.push_back(with({"shm-ipc-namespace-split"}, Transport::None).advise(target));
  out.push_back(with({"host-id-match-but-ip-differs"}, Transport::SHM).advise(target));
  out.push_back(with({"stats-not-enabled-on-writer"}, Transport::SHM).advise(target));
  out.push_back(with({"stats-writer-instance-limit-suspected"}, Transport::SHM).advise(target));
  Scene r = with({"qos-incompatible-reliability"}, Transport::None);
  r.endpoint(0).qos.reliability = "BEST_EFFORT";
  out.push_back(r.advise(target));
  Scene d = with({"qos-incompatible-durability"}, Transport::None);
  d.endpoint(1).qos.durability = "TRANSIENT_LOCAL";
  out.push_back(d.advise(target));
  Scene full = with({}, Transport::SHM);
  full.snap.shm.warnings = {"shm-nearly-full", "shm-stale-files"};
  out.push_back(full.advise(target));
  Scene heavy = with({"different-host"}, Transport::UDPv4);
  fragment(heavy);
  out.push_back(heavy.advise(target));
  Scene buffers = with({}, Transport::SHM);
  overflow(buffers, 4194304, name);
  too_small(buffers, 8388608, 8388608);
  out.push_back(buffers.advise(target));
  return out;
}
}  // namespace

// ---- the code lists

TEST(AdviceCodes, EveryCodeWithARemedyIsGeneratedOrProse)
{
  for (const auto & code : known_codes()) {
    const bool generated = advice_generated_codes().count(code) > 0;
    const bool prose = advice_prose_codes().count(code) > 0;
    EXPECT_EQ(generated || prose, remedy(code).has_value()) << code;
    EXPECT_FALSE(generated && prose) << code;
  }
  const auto known = known_codes();
  const std::set<std::string> all(known.begin(), known.end());
  for (const auto * codes : {&advice_generated_codes(), &advice_prose_codes()}) {
    for (const auto & c : *codes) {
      EXPECT_TRUE(all.count(c)) << c;
    }
  }
}

TEST(AdviceCodes, EveryGeneratedCodeHasAnActionForSomeTarget)
{
  std::set<std::string> seen;
  for (const auto & advice : every_advice(AdviceTarget::Jazzy, "/t")) {
    for (const auto & a : advice.actions) {
      seen.insert(a.codes.begin(), a.codes.end());
      EXPECT_FALSE(a.caveat.empty());
      EXPECT_FALSE(a.apply.empty());
      EXPECT_FALSE(a.content.empty());
      EXPECT_EQ(a.content.back(), '\n');
      EXPECT_EQ(a.alternative_group.empty(), a.option == 0);
    }
  }
  Scene s({"writer-no-shm-locator"}, Transport::UDPv4);
  const Advice no_shm = s.advise();
  for (const auto & a : no_shm.actions) {
    seen.insert(a.codes.begin(), a.codes.end());
  }
  EXPECT_EQ(seen, advice_generated_codes());
}

TEST(AdviceCodes, NothingForAHealthyPair)
{
  Scene s({"same-host-guid", "both-shm-locators", "shm-not-visible"}, Transport::SHM);
  const Advice a = s.advise();
  EXPECT_TRUE(a.actions.empty());
  EXPECT_TRUE(a.prose.empty());
  for (const std::string code : {"datasharing-disabled-writer", "datasharing-disabled-reader"}) {
    const std::vector<std::string> codes = {"same-host-guid", code, "both-shm-locators"};
    const Advice plain = Scene(codes, Transport::SHM).advise();
    EXPECT_TRUE(plain.actions.empty()) << code;
    EXPECT_TRUE(plain.prose.empty()) << code;
    const std::vector<std::string> cause = {"same-host-guid", code, "type-unbounded"};
    const Advice unbounded = Scene(cause, Transport::SHM).advise();
    EXPECT_TRUE(unbounded.actions.empty()) << code;
    EXPECT_TRUE(unbounded.prose.empty()) << code;
  }
}

TEST(AdviceCodes, TheRemediesNameTheReleasesThatReadTheVariable)
{
  // 2.10.0-2 and 2.11.0-2 are newer than 2.6.7 and do not
  for (const std::string code : {"writer-no-shm-locator", "reader-no-shm-locator",
      "shm-ipc-namespace-split", "no-common-transport"})
  {
    EXPECT_NE(
      remedy(code)->find("Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+"),
      std::string::npos) << code;
  }
  for (const auto & code : known_codes()) {
    EXPECT_EQ(remedy(code).value_or("").find(">= 2.6.7"), std::string::npos) << code;
  }
}

TEST(AdviceCodes, ACodeWithoutAnArtifactStaysProse)
{
  Scene s({"no-common-transport"}, Transport::None);
  const Advice a = s.advise();
  EXPECT_TRUE(a.actions.empty());
  ASSERT_EQ(a.prose.size(), 1u);
  EXPECT_EQ(a.prose[0].code, "no-common-transport");
  EXPECT_EQ(a.prose[0].remedy, *remedy("no-common-transport"));
  EXPECT_EQ(a.prose[0].topics, std::set<std::string>{"/t"});
  EXPECT_EQ(a.prose[0].withheld, "");
}

TEST(AdviceCodes, TargetsAndKindsRoundTrip)
{
  for (const auto t : kTargets) {
    EXPECT_EQ(*advice_target_from_string(to_string(t)), t);
  }
  EXPECT_FALSE(advice_target_from_string("foxy"));
  for (const auto k : {AdviceKind::Xml, AdviceKind::Env, AdviceKind::Container,
      AdviceKind::Command, AdviceKind::Code})
  {
    EXPECT_EQ(*advice_kind_from_string(to_string(k)), k);
  }
  EXPECT_FALSE(advice_kind_from_string("XML"));
  EXPECT_EQ(default_advice_target("kilted", 2, 6), AdviceTarget::Kilted);
  EXPECT_EQ(default_advice_target("", 2, 6), AdviceTarget::Humble);
  EXPECT_EQ(default_advice_target("", 2, 14), AdviceTarget::Jazzy);
  EXPECT_EQ(default_advice_target("", 3, 2), AdviceTarget::Kilted);
  EXPECT_EQ(default_advice_target("foxy", 3, 6), AdviceTarget::Lyrical);
}

// ---- the artifacts, read by what reads them

TEST(AdviceXml, EveryDocumentLoadsInFastDds)
{
  for (const std::string & name : {std::string("/t"), std::string(kEvil)}) {
    for (const auto target : kTargets) {
      std::set<std::string> documents;
      for (const auto & advice : every_advice(target, name)) {
        for (const auto & a : of_kind(advice, AdviceKind::Xml)) {
          documents.insert(a.content);
        }
      }
      EXPECT_EQ(documents.size(), 2u);   // SHM brought back; a message size
      int n = 0;
      for (const auto & d : documents) {
        // one process keeps every profile it loaded, and a name may be loaded once
        const std::string prefix = "t" + std::to_string(static_cast<int>(target)) + "_" +
          std::to_string(n++) + "_" + std::to_string(name.size()) + "_";
        const std::string content = replaced(d, "\"advise_", "\"" + prefix);
        const std::string fresh = replaced(content, ">advise_", ">" + prefix);
        EXPECT_TRUE(load_xml(fresh)) << fresh;
        // the load is a check: the same file with a transport, or an element of the
        // participant, that Fast DDS does not know fails
        const std::string renamed = replaced(fresh, prefix, "bad_" + prefix);
        const std::string bad = replaced(
          replaced(renamed, ">SHM<", ">ShM<"), "propertiesPolicy>", "propertiesPolic>");
        EXPECT_FALSE(load_xml(bad)) << bad;
      }
    }
  }
}

TEST(AdviceXml, TheShmProfileIsShmAndUdpTogether)
{
  Scene s({"reader-no-shm-locator"}, Transport::UDPv4);
  const auto xml = of_kind(s.advise(), AdviceKind::Xml);
  ASSERT_EQ(xml.size(), 1u);
  ASSERT_TRUE(load_xml(xml[0].content));
  eprosima::fastdds::dds::DomainParticipantQos qos;
  auto * factory = eprosima::fastdds::dds::DomainParticipantFactory::get_instance();
  ASSERT_TRUE(retcode_ok(factory->get_participant_qos_from_profile("advise_participant", qos)));
  EXPECT_FALSE(qos.transport().use_builtin_transports);
  EXPECT_EQ(qos.transport().user_transports.size(), 2u);
  EXPECT_NE(xml[0].content.find("<type>SHM</type>"), std::string::npos);
  EXPECT_NE(xml[0].content.find("<type>UDPv4</type>"), std::string::npos);
  EXPECT_NE(xml[0].content.find("is_default_profile=\"true\""), std::string::npos);
}

TEST(AdviceXml, TheCaveatSaysWhatTheProfileReplaces)
{
  // rmw_fastrtps adds the transports of ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST and of
  // ROS_LOCALHOST_ONLY=1 to those of the profile; only on Humble that undoes a restriction
  Scene s({"reader-no-shm-locator"}, Transport::UDPv4);
  for (const auto target : kTargets) {
    const auto xml = of_kind(s.advise(target), AdviceKind::Xml);
    ASSERT_EQ(xml.size(), 1u);
    const bool humble = target == AdviceTarget::Humble;
    EXPECT_EQ(
      xml[0].caveat.find("ROS_AUTOMATIC_DISCOVERY_RANGE keeps its effect") == std::string::npos,
      humble);
    EXPECT_EQ(xml[0].caveat.find("ROS_LOCALHOST_ONLY=1 adds") == std::string::npos, !humble);
  }
}

TEST(AdviceXml, ThereIsOneProfilesFileForAllNodes)
{
  Scene s({"reader-no-shm-locator", "stats-writer-instance-limit-suspected"}, Transport::UDPv4);
  s.add({"writer-no-shm-locator", "reader-no-shm-locator"}, Transport::UDPv4, "/t2", "/w2", "/r2");
  s.add({"shm-ipc-namespace-split"}, Transport::None, "/t3", "/w3", "/r3");
  for (size_t i : {4, 5}) {
    s.endpoint(i).host_id = {1, 15, 0, 2};
  }
  const Advice a = s.advise();
  const auto xml = of_kind(a, AdviceKind::Xml);
  ASSERT_EQ(xml.size(), 1u);
  EXPECT_EQ(xml[0].nodes, (std::set<std::string>{"/r", "/r2", "/w2"}));
  EXPECT_EQ(render_advice_kind(a, AdviceKind::Xml), xml[0].content);
}

TEST(AdviceXml, NamesCannotLeaveTheComment)
{
  EXPECT_EQ(comment_safe("a-->b"), "a- ->b");
  EXPECT_EQ(comment_safe("--"), "- - ");
  EXPECT_EQ(comment_safe("x\n\x1b\\\xc3\xa9"), "x?????");
  for (const auto & advice : every_advice(AdviceTarget::Jazzy, kEvil)) {
    for (const auto & a : of_kind(advice, AdviceKind::Xml)) {
      const size_t open = a.content.find("<!--");
      const size_t close = a.content.find("-->");
      ASSERT_NE(close, std::string::npos);
      EXPECT_EQ(a.content.find("--", open + 4), close);
      EXPECT_EQ(a.content.find("\n<dds", close), close + 3);
    }
  }
}

TEST(AdviceShell, EveryLineRunsAndNoNameIsExecuted)
{
  ::unlink("/tmp/ftv_evil");
  for (const auto target : kTargets) {
    for (const auto & advice : every_advice(target, kEvil)) {
      for (const auto kind : {AdviceKind::Env, AdviceKind::Container, AdviceKind::Command}) {
        const std::string raw = render_advice_kind(advice, kind);
        if (kind == AdviceKind::Env) {
          const auto r = shell(raw + "\necho end");
          EXPECT_EQ(r.second, "end\n") << raw;
        }
        // every line but the artifact itself is a comment
        std::istringstream in(raw);
        std::set<std::string> lines;
        for (const auto & c : contents(advice)) {
          std::istringstream content(c);
          for (std::string line; std::getline(content, line); ) {
            lines.insert(line);
          }
        }
        for (std::string line; std::getline(in, line); ) {
          EXPECT_TRUE(line.empty() || line[0] == '#' || lines.count(line)) << line;
        }
      }
    }
  }
  EXPECT_NE(::access("/tmp/ftv_evil", F_OK), 0);
}

TEST(AdviceShell, TheProfilesVariableIsSetOnlyToAFileThatIsThere)
{
  char path[] = "/tmp/ftv advice_XXXXXX.xml";   // a space on purpose
  const int fd = ::mkstemps(path, 4);
  ::close(fd);
  const std::string name = std::string(path).substr(5);
  for (const auto target : kTargets) {
    const bool old = target == AdviceTarget::Humble || target == AdviceTarget::Jazzy;
    const std::string var =
      old ? "FASTRTPS_DEFAULT_PROFILES_FILE" : "FASTDDS_DEFAULT_PROFILES_FILE";
    Scene s({"reader-no-shm-locator"}, Transport::UDPv4);
    auto env = of_kind(s.advise(target), AdviceKind::Env);
    ASSERT_EQ(env.size(), 2u);
    env.erase(env.begin());   // the first one is about FASTDDS_BUILTIN_TRANSPORTS
    EXPECT_EQ(env[0].placeholders, std::vector<std::string>{"<FILE>"});
    const std::string show =
      "unset FASTRTPS_DEFAULT_PROFILES_FILE "
      "FASTDDS_DEFAULT_PROFILES_FILE; cd /tmp\n%s\n"
      "printenv FASTRTPS_DEFAULT_PROFILES_FILE; printenv FASTDDS_DEFAULT_PROFILES_FILE; "
      "true";
    // by a relative name: it has to become absolute
    EXPECT_EQ(
      shell(replaced(show, "%s", replaced(env[0].content, "<FILE>", name))).second,
      std::string(path) + "\n") << var;
    EXPECT_NE(env[0].content.find(var), std::string::npos);
    EXPECT_EQ(shell(replaced(show, "%s", env[0].content)).second, "");
    const auto missing = replaced(env[0].content, "<FILE>", "/nonexistent.xml");
    EXPECT_EQ(shell(replaced(show, "%s", missing)).second, "");
  }
  ::unlink(path);
}

TEST(AdviceShell, TheStatisticsVariableIsWhatTheToolReads)
{
  Scene s({"stats-not-enabled-on-writer"}, Transport::SHM);
  const auto env = of_kind(s.advise(), AdviceKind::Env);
  ASSERT_EQ(env.size(), 1u);
  const auto r = shell(env[0].content + "printenv FASTDDS_STATISTICS");
  EXPECT_EQ(
    r.second,
    "RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;"
    "DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;"
    "NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC\n");
}

TEST(AdviceShell, TheInstanceLimitFileIsTheInstalledOne)
{
  Scene s({"stats-writer-instance-limit-suspected"}, Transport::SHM);
  const auto env = of_kind(s.advise(), AdviceKind::Env);
  ASSERT_EQ(env.size(), 1u);
  // test_cli_args.py runs the line as it is, with the package sourced
  EXPECT_NE(
    env[0].content.find(
      "$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/"
      "statistics.xml"), std::string::npos);
  EXPECT_EQ(env[0].content.find("RMW_FASTRTPS_USE_QOS_FROM_XML"), std::string::npos);
  EXPECT_TRUE(env[0].placeholders.empty());
}

// The statement a snippet prints is the statement that runs here.
#define RUN_AND_CHECK(content, statement) \
  do { \
    statement \
    EXPECT_NE((content).find("\n" #statement "\n"), std::string::npos) << (content); \
  } while (false)

TEST(AdviceCode, CppSnippetsCompileAndDoWhatTheySay)
{
  Scene s({"qos-incompatible-reliability"}, Transport::None);
  s.endpoint(0).qos.reliability = "BEST_EFFORT";
  auto code = of_kind(s.advise(), AdviceKind::Code);
  ASSERT_EQ(code.size(), 4u);   // rclcpp and rclpy for either side
  EXPECT_EQ(code[0].side, "writer");
  EXPECT_EQ(code[0].nodes, std::set<std::string>{"/w"});
  EXPECT_EQ(code[0].option, 1);
  EXPECT_EQ(code[1].option, 1);
  EXPECT_EQ(code[2].side, "reader");
  EXPECT_EQ(code[2].nodes, std::set<std::string>{"/r"});
  EXPECT_EQ(code[2].option, 2);
  EXPECT_EQ(code[0].alternative_group, code[3].alternative_group);
  {
    auto qos = rclcpp::QoS(5);
    qos.best_effort();
    RUN_AND_CHECK(code[0].content, qos.reliable(););
    EXPECT_EQ(qos.reliability(), rclcpp::ReliabilityPolicy::Reliable);
    RUN_AND_CHECK(code[2].content, qos.best_effort(););
    EXPECT_EQ(qos.reliability(), rclcpp::ReliabilityPolicy::BestEffort);
  }
  Scene d({"qos-incompatible-durability"}, Transport::None);
  d.endpoint(1).qos.durability = "TRANSIENT_LOCAL";
  code = of_kind(d.advise(), AdviceKind::Code);
  ASSERT_EQ(code.size(), 4u);
  auto qos = rclcpp::QoS(5);
  RUN_AND_CHECK(code[0].content, qos.transient_local(););
  EXPECT_EQ(qos.durability(), rclcpp::DurabilityPolicy::TransientLocal);
  RUN_AND_CHECK(code[2].content, qos.durability_volatile(););
  EXPECT_EQ(qos.durability(), rclcpp::DurabilityPolicy::Volatile);
}

TEST(AdviceCode, DurabilityThatRos2CannotOffer)
{
  Scene s({"qos-incompatible-durability"}, Transport::None);
  s.endpoint(0).qos.durability = "TRANSIENT_LOCAL";
  s.endpoint(1).qos.durability = "TRANSIENT";
  auto code = of_kind(s.advise(), AdviceKind::Code);
  ASSERT_EQ(code.size(), 2u);   // only the reader can change
  EXPECT_EQ(code[0].side, "reader");
  EXPECT_EQ(code[0].option, 1);
  EXPECT_NE(code[0].content.find("qos.transient_local();"), std::string::npos);

  s.endpoint(0).qos.durability = "TRANSIENT";
  s.endpoint(1).qos.durability = "PERSISTENT";
  const Advice none = s.advise();
  EXPECT_TRUE(none.actions.empty());
  ASSERT_EQ(none.prose.size(), 1u);
  EXPECT_NE(none.prose[0].withheld, "");
  EXPECT_EQ(none.prose[0].remedy, *remedy("qos-incompatible-durability"));
  s.endpoint(0).qos.durability = "?";
  const Advice unknown = s.advise();
  EXPECT_TRUE(unknown.actions.empty());
  ASSERT_EQ(unknown.prose.size(), 1u);
  EXPECT_NE(unknown.prose[0].withheld.find("not known"), std::string::npos);
  EXPECT_EQ(unknown.prose[0].remedy, *remedy("qos-incompatible-durability"));
}

TEST(AdviceCode, OneTopicWithSeveralWritersGetsTheWeakestOffer)
{
  Scene s({"qos-incompatible-durability"}, Transport::None);
  s.endpoint(0).qos.durability = "TRANSIENT_LOCAL";
  s.endpoint(1).qos.durability = "TRANSIENT";
  Pair p = s.pair();
  p.writer = s.add_endpoint(true, "/w2");   // VOLATILE
  s.snap.topics[0].pairs.push_back(p);
  const auto code = of_kind(s.advise(), AdviceKind::Code);
  ASSERT_EQ(code.size(), 2u);
  EXPECT_NE(code[0].content.find("qos.durability_volatile();"), std::string::npos);
}

TEST(AdviceCode, NotForAServiceAndNamesTheOtherPolicy)
{
  Scene s({"qos-incompatible-reliability", "qos-incompatible-deadline"}, Transport::None);
  for (const auto & a : s.advise().actions) {
    EXPECT_NE(a.caveat.find("Another policy"), std::string::npos);
  }
  s.snap.topics[0].kind = TopicKind::Service;
  const Advice a = s.advise();
  EXPECT_TRUE(a.actions.empty());
  ASSERT_EQ(a.prose.size(), 2u);   // deadline is prose, reliability is withheld
  EXPECT_NE(a.prose[1].withheld, "");
  EXPECT_EQ(a.prose[1].remedy, *remedy("qos-incompatible-reliability"));
}

TEST(AdviceCode, ADeliveryProofLeavesNothingToFix)
{
  Scene s({"qos-incompatible-reliability", "qos-incompatible-but-delivered"}, Transport::SHM);
  EXPECT_TRUE(s.advise().actions.empty());
}

// ---- containers

TEST(AdviceContainer, TheSplitGetsTheAlternativesOfOneGroup)
{
  Scene s({"shm-ipc-namespace-split"}, Transport::None);
  const auto actions = s.advise().actions;
  ASSERT_EQ(actions.size(), 3u);
  EXPECT_EQ(actions[0].content, "--ipc host\n");
  EXPECT_EQ(actions[1].content, "ipc: host\n");
  EXPECT_EQ(actions[2].content, "export FASTDDS_BUILTIN_TRANSPORTS=UDPv4\n");
  EXPECT_EQ(actions[2].side, "either");
  for (int i = 0; i < 3; ++i) {
    EXPECT_EQ(actions[i].alternative_group, "ipc-namespace");
    EXPECT_EQ(actions[i].option, i + 1);
    EXPECT_EQ(actions[i].nodes, (std::set<std::string>{"/r", "/w"}));
  }
  EXPECT_EQ(actions[2].caveat.find("2.6.7"), std::string::npos);
  EXPECT_NE(
    s.advise(AdviceTarget::Humble).actions[2].caveat.find("2.6.7"), std::string::npos);
}

TEST(AdviceContainer, UdpIsNoWayOutOfADataSharingSplit)
{
  Scene s({"shm-ipc-namespace-split", "datasharing-qos-enabled-both"}, Transport::None);
  EXPECT_EQ(s.advise().actions.size(), 2u);
  Scene v6({"shm-ipc-namespace-split"}, Transport::None);
  v6.endpoint(1).unicast.push_back(Locator{LocatorKind::UDPv6, "fe80::1", 7411});
  EXPECT_EQ(v6.advise().actions.size(), 2u);
}

TEST(AdviceContainer, NotForAnotherVendorNorADeliveredPair)
{
  Scene vendor({"shm-ipc-namespace-split"}, Transport::None);
  vendor.endpoint(1).guid_bytes = {0x01, 0x10};
  EXPECT_TRUE(vendor.advise().actions.empty());
  EXPECT_EQ(vendor.advise().prose.size(), 1u);
  Scene ip({"host-id-match-but-ip-differs"}, Transport::SHM);
  EXPECT_EQ(ip.advise().actions.size(), 2u);
  ip.pair().measured.delivered = true;
  EXPECT_TRUE(ip.advise().actions.empty());
  EXPECT_NE(ip.advise().prose.at(0).withheld.find("seen to arrive"), std::string::npos);
  Scene udp({"host-id-match-but-ip-differs"}, Transport::UDPv4);
  EXPECT_TRUE(udp.advise().actions.empty());
}

TEST(AdviceContainer, NotForParticipantsThatShareDevShm)
{
  const std::vector<std::string> ip{"host-id-match-but-ip-differs"};
  // live the endpoints carry the visibility, in a saved document the participants do
  Scene live(ip, Transport::SHM);
  Scene saved(ip, Transport::SHM);
  for (auto * s : {&live, &saved}) {
    s->add({"reader-no-shm-locator"}, Transport::UDPv4, "/t2", "/w2", "/r2");
    EXPECT_EQ(of_kind(s->advise(), AdviceKind::Container).size(), 2u);
    EXPECT_TRUE(of_kind(s->advise(), AdviceKind::Xml).empty());
  }
  for (size_t i : {0, 1}) {
    live.endpoint(i).participant_shm_visibility = ShmVisibility::Visible;
    Participant p;
    p.guid_prefix = saved.endpoint(i).participant_guid_prefix;
    p.host_id = saved.endpoint(i).host_id;
    p.shm_visibility = ShmVisibility::Visible;
    saved.snap.participants.push_back(p);
  }
  for (const auto * s : {&live, &saved}) {
    const Advice a = s->advise();
    EXPECT_TRUE(of_kind(a, AdviceKind::Container).empty());
    EXPECT_EQ(of_kind(a, AdviceKind::Xml).size(), 1u);   // and no reason to withhold SHM
    ASSERT_EQ(a.prose.size(), 1u);
    EXPECT_NE(a.prose[0].withheld.find("share it already"), std::string::npos);
  }
  // one of them alone says nothing
  live.endpoint(1).participant_shm_visibility = ShmVisibility::Unprobed;
  EXPECT_EQ(of_kind(live.advise(), AdviceKind::Container).size(), 2u);
  EXPECT_TRUE(of_kind(live.advise(), AdviceKind::Xml).empty());
}

TEST(AdviceContainer, TheUdpOptionWarnsThatAdviseWillListItsReverse)
{
  Scene s({"shm-ipc-namespace-split"}, Transport::None);
  const auto actions = s.advise().actions;
  ASSERT_EQ(actions.size(), 3u);
  EXPECT_NE(actions[2].caveat.find("do not apply that"), std::string::npos);
}

// ---- no SHM

TEST(AdviceNoShm, TheSideWithoutShmGetsTheVariableOrTheProfile)
{
  Scene s({"reader-no-shm-locator"}, Transport::UDPv4);
  const auto actions = s.advise().actions;
  ASSERT_EQ(actions.size(), 3u);
  EXPECT_NE(
    actions[0].content.find("\n# unset FASTDDS_BUILTIN_TRANSPORTS\n"), std::string::npos);
  EXPECT_EQ(actions[0].option, 1);
  EXPECT_EQ(actions[1].kind, AdviceKind::Xml);
  EXPECT_EQ(actions[2].kind, AdviceKind::Env);
  EXPECT_EQ(actions[1].option, 2);
  EXPECT_EQ(actions[2].option, 2);
  for (const auto & a : actions) {
    EXPECT_EQ(a.nodes, std::set<std::string>{"/r"});
    EXPECT_EQ(a.side, "reader");
  }
}

TEST(AdviceNoShm, IsConditionalInTheArtifactItself)
{
  // A node without SHM has no port to probe, so after FASTDDS_BUILTIN_TRANSPORTS=UDPv4 on one
  // side of a split this is all that is seen: what is printed must not undo it by itself.
  for (const auto target : kTargets) {
    Scene s({"reader-no-shm-locator"}, Transport::UDPv4);
    const Advice a = s.advise(target);
    ASSERT_EQ(a.actions.size(), 3u);
    for (const auto & action : a.actions) {
      EXPECT_NE(action.content.find("stat -c %d:%i /dev/shm"), std::string::npos);
      EXPECT_NE(action.caveat.find("Conditional: only when"), std::string::npos);
      EXPECT_NE(action.caveat.find("has to stay on it"), std::string::npos);
      EXPECT_EQ(action.apply.find("When the condition holds, "), 0u) << action.apply;
    }
    const std::string show =
      "\nprintenv FASTDDS_BUILTIN_TRANSPORTS FASTRTPS_DEFAULT_PROFILES_FILE "
      "FASTDDS_DEFAULT_PROFILES_FILE; true";
    const std::string set =
      "unset FASTRTPS_DEFAULT_PROFILES_FILE FASTDDS_DEFAULT_PROFILES_FILE\n"
      "export FASTDDS_BUILTIN_TRANSPORTS=UDPv4\n";
    const std::string raw = render_advice_kind(a, AdviceKind::Env);
    EXPECT_EQ(shell(set + raw + show).second, "UDPv4\n") << raw;
    EXPECT_EQ(shell(set + a.actions[0].content + show).second, "UDPv4\n");
    // what the condition allows is the last line, without its comment sign
    EXPECT_EQ(shell(set + "unset FASTDDS_BUILTIN_TRANSPORTS\n" + show).second, "");
    const std::string xml = render_advice_kind(a, AdviceKind::Xml);
    const size_t only = xml.find("Use it only when\n     these nodes");
    EXPECT_LT(only, xml.find("stat -c %d:%i /dev/shm"));
    EXPECT_LT(xml.find("stat -c %d:%i /dev/shm"), xml.find("-->"));
    for (const size_t i : {0, 2}) {
      EXPECT_EQ(a.actions[i].content.find("# Only when these nodes"), 0u);
    }
  }
}

TEST(AdviceNoShm, WithheldOnAHostWithASplit)
{
  // a split proven by a port collision leaves the participants of the host unprobed, and
  // none of its processes is in the other pair
  for (const std::string code : {"shm-ipc-namespace-split", "host-id-match-but-ip-differs"}) {
    Scene s({"reader-no-shm-locator"}, Transport::UDPv4);
    s.add({code}, Transport::None, "/t2", "/w2", "/r2");
    for (size_t i : {2, 3}) {   // processes of their own
      s.endpoint(i).participant_guid_prefix = "01.0f.00.01.00.00.00.0" + std::to_string(i) +
        ".00.00.00.01";
    }
    const Advice a = s.advise();
    EXPECT_TRUE(of_kind(a, AdviceKind::Xml).empty()) << code;
    for (const auto & e : of_kind(a, AdviceKind::Env)) {
      EXPECT_EQ(e.content.find("unset"), std::string::npos) << code;
    }
    for (size_t i : {2, 3}) {   // on another host it says nothing about this one
      s.endpoint(i).host_id = {1, 15, 0, 2};
    }
    EXPECT_EQ(of_kind(s.advise(), AdviceKind::Xml).size(), 1u) << code;
  }
}

TEST(AdviceNoShm, WithheldWhereShmCouldLoseSamples)
{
  // another pair of the same process is split, and --topic may hide it
  Scene split({"reader-no-shm-locator"}, Transport::UDPv4);
  split.add({"shm-ipc-namespace-split"}, Transport::None, "/t2", "/w", "/x");
  split.endpoint(2).participant_guid_prefix = split.endpoint(0).participant_guid_prefix;
  const AdviceFacts facts = advice_facts(split.snap);
  split.snap.topics.pop_back();
  Advice a = remedy_actions(split.snap, AdviceTarget::Jazzy, facts);
  EXPECT_TRUE(a.actions.empty());
  ASSERT_EQ(a.prose.size(), 1u);
  EXPECT_NE(a.prose[0].withheld.find("IPC namespaces"), std::string::npos);

  Scene hidden({"reader-no-shm-locator"}, Transport::UDPv4);
  Participant p;
  p.host_id = hidden.endpoint(1).host_id;
  p.shm_visibility = ShmVisibility::NotVisible;
  hidden.snap.participants.push_back(p);
  EXPECT_TRUE(hidden.advise().actions.empty());
  hidden.snap.participants[0].own = true;   // the tool's own ports say nothing
  EXPECT_FALSE(hidden.advise().actions.empty());

  Scene full({"reader-no-shm-locator"}, Transport::UDPv4);
  full.snap.shm.warnings = {"shm-nearly-full"};
  EXPECT_TRUE(of_kind(full.advise(), AdviceKind::Xml).empty());

  Scene tcp({"reader-no-shm-locator"}, Transport::UDPv4);
  tcp.endpoint(1).unicast.push_back(Locator{LocatorKind::TCPv4, "10.0.0.1", 7411});
  EXPECT_TRUE(tcp.advise().actions.empty());

  Scene vendor({"reader-no-shm-locator"}, Transport::UDPv4);
  vendor.endpoint(1).guid_bytes = {0x01, 0x10};
  EXPECT_TRUE(vendor.advise().actions.empty());

  Scene intra({"reader-no-shm-locator", "intra-process"}, Transport::UDPv4);
  EXPECT_TRUE(intra.advise().actions.empty());
  EXPECT_TRUE(intra.advise().prose.empty());
}

TEST(AdviceShm, AProcessGetsOneProfilesFile)
{
  Scene s({"writer-no-shm-locator", "stats-writer-instance-limit-suspected"}, Transport::UDPv4);
  const Advice a = s.advise();
  EXPECT_EQ(of_kind(a, AdviceKind::Xml).size(), 1u);
  ASSERT_EQ(a.prose.size(), 1u);
  EXPECT_NE(a.prose[0].withheld.find("profiles file"), std::string::npos);
  EXPECT_EQ(a.prose[0].remedy, *remedy("stats-writer-instance-limit-suspected"));
}

// ---- /dev/shm, kernel counters, statistics

TEST(AdviceHost, AnOverflowWithoutTheSysctlIsProse)
{
  Scene s({}, Transport::SHM);
  s.snap.host.warnings = {
    "udp-receive-buffer-overflow", "ip-reassembly-failed", "host-counters-unreadable"};
  s.snap.shm.warnings = {"shm-stale-files"};
  s.snap.host.window_s = 6.5;
  s.snap.host.overflows.push_back({"P1", {"/slow"}, LocatorKind::UDPv4, 7411, 12});
  auto advice = s.advise();
  EXPECT_NE(
    render_advice(advice, false).find(
      "    udp-receive-buffer-overflow\n"
      "        /slow lost at least 12 datagram(s) on UDPv4 port 7411 (over 6.5 s)\n"
      "        fix: "), std::string::npos) << render_advice(advice, false);
  const auto text = render_advice_json(advice);
  for (const char * part : {"\"window_s\": 6.5", "\"/slow\"", "\"port\": 7411",
      "\"drops\": 12", "\"kind\": \"UDPv4\"", "\"guid_prefix\": \"P1\""})
  {
    EXPECT_NE(text.find(part), std::string::npos) << part << text;
  }
  s.snap.shm.warnings.clear();
  advice = s.advise();
  EXPECT_TRUE(advice.actions.empty());
  ASSERT_EQ(advice.prose.size(), 1u);
  EXPECT_EQ(advice.prose[0].code, "udp-receive-buffer-overflow");
  EXPECT_NE(advice.prose[0].remedy.find("net.core.rmem_max"), std::string::npos);
}

TEST(AdviceHost, TheSysctlIsWhatTheProfileRequests)
{
  Scene s({}, Transport::SHM);
  too_small(s, 8388608, 4194304);   // the send request is the maximum: not capped
  Advice a = s.advise();
  ASSERT_EQ(a.actions.size(), 1u);
  EXPECT_TRUE(a.prose.empty());
  EXPECT_EQ(a.actions[0].kind, AdviceKind::Command);
  EXPECT_EQ(a.actions[0].codes, std::set<std::string>{"socket-buffer-too-small"});
  EXPECT_EQ(a.actions[0].content, "sysctl -w net.core.rmem_max=8388608\n");
  EXPECT_TRUE(a.actions[0].nodes.empty());
  EXPECT_EQ(a.actions[0].side, "");
  EXPECT_FALSE(a.actions[0].overflow);
  for (const char * part : {"as root", "/etc/sysctl.d (net.core.rmem_max = 8388608)"}) {
    EXPECT_NE(a.actions[0].apply.find(part), std::string::npos) << a.actions[0].apply;
  }
  for (const char * part : {"whole host", "needs root", "tool's own participant"}) {
    EXPECT_NE(a.actions[0].caveat.find(part), std::string::npos) << a.actions[0].caveat;
  }
  EXPECT_EQ(a.actions[0].caveat.find("twice"), std::string::npos);

  s.snap.host.profile->send_buffer_bytes = 4194305;
  s.snap.host.profile->receive_buffer_bytes = 0;   // the kernel's default: never capped
  a = s.advise();
  ASSERT_EQ(a.actions.size(), 1u);
  EXPECT_EQ(a.actions[0].content, "sysctl -w net.core.wmem_max=4194305\n");
  s.snap.host.profile->receive_buffer_bytes = 4194305;
  EXPECT_EQ(
    s.advise().actions[0].content,
    "sysctl -w net.core.rmem_max=4194305\nsysctl -w net.core.wmem_max=4194305\n");
  // every line is the command the kernel's documentation names, with a number
  const auto r = shell(
    replaced(s.advise().actions[0].content, "sysctl -w ", "echo ") + "echo end");
  EXPECT_EQ(r.second, "net.core.rmem_max=4194305\nnet.core.wmem_max=4194305\nend\n");
}

TEST(AdviceHost, AnOverflowGetsTwiceTheLargestBufferUpToAWholeMiB)
{
  const std::vector<std::pair<uint64_t, std::string>> cases{
    {212992, "1048576"},       // the kernel's default: 425984, up to 1 MiB
    {4194304, "8388608"},      // already whole
    {4194305, "9437184"},      // 8388610, up to 9 MiB
    {100000, "1048576"},       // below rmem_default (212992), which a socket can have
    {1073741823, "2147483647"},   // placeholder, replaced below
  };
  for (const auto & c : cases) {
    Scene s({}, Transport::SHM);
    overflow(s, c.first);
    const Advice a = s.advise();
    if (c.first == 1073741823) {
      // 2 GiB less 2 bytes is whole at 2048 MiB, more than the sysctl holds
      EXPECT_TRUE(a.actions.empty());
      ASSERT_EQ(a.prose.size(), 1u);
      EXPECT_NE(a.prose[0].withheld.find("already have 1073741823"), std::string::npos);
      continue;
    }
    ASSERT_EQ(a.actions.size(), 1u) << c.first;
    EXPECT_TRUE(a.prose.empty());
    EXPECT_EQ(a.actions[0].content, "sysctl -w net.core.rmem_max=" + c.second + "\n");
    EXPECT_EQ(a.actions[0].nodes, std::set<std::string>{"/slow"});
    EXPECT_NE(
      a.actions[0].apply.find("<listenSocketBufferSize>" + c.second), std::string::npos);
    EXPECT_NE(a.actions[0].caveat.find("twice the largest buffer"), std::string::npos);
    EXPECT_NE(
      a.actions[0].caveat.find("(" + std::to_string(std::max<uint64_t>(c.first, 212992)) + ","),
      std::string::npos) << a.actions[0].caveat;
    ASSERT_TRUE(a.actions[0].overflow);
    EXPECT_EQ(a.actions[0].overflow->overflows.size(), 1u);
  }
  // who lost what stays beside the command, in the text and in the JSON
  Scene s({}, Transport::SHM);
  overflow(s, 4194304);
  s.snap.host.overflows.push_back({"P2", {}, LocatorKind::UDPv6, 7413, 3});
  const Advice a = s.advise();
  EXPECT_EQ(a.actions[0].nodes, (std::set<std::string>{"/slow", "participant P2"}));
  const std::string text = render_advice(a, false);
  EXPECT_NE(
    text.find(
      "[1] command  udp-receive-buffer-overflow\n"
      "    nodes:  /slow, participant P2\n"
      "    lost:   /slow lost at least 12 datagram(s) on UDPv4 port 7411 (over 6.5 s)\n"
      "    lost:   participant P2 lost at least 3 datagram(s) on UDPv6 port 7413 (over 6.5 s)\n"
      "\n"
      "        sysctl -w net.core.rmem_max=8388608\n"), std::string::npos) << text;
  const std::string json = render_advice_json(a);
  for (const char * part : {"\"window_s\": 6.5", "\"port\": 7411", "\"drops\": 12",
      "\"guid_prefix\": \"P2\"", "\"side\": null"})
  {
    EXPECT_NE(json.find(part), std::string::npos) << part << json;
  }
  const std::string raw = render_advice_kind(a, AdviceKind::Command);
  EXPECT_NE(raw.find("\nsysctl -w net.core.rmem_max=8388608\n"), std::string::npos) << raw;
}

TEST(AdviceHost, BothCodesShareOneLineForRmemMax)
{
  Scene s({}, Transport::SHM);
  overflow(s, 4194304);
  too_small(s, 16777216, 8388608);
  Advice a = s.advise();
  ASSERT_EQ(a.actions.size(), 1u);
  EXPECT_EQ(
    a.actions[0].codes,
    (std::set<std::string>{"socket-buffer-too-small", "udp-receive-buffer-overflow"}));
  // the request (16 MiB) is above twice the maximum (8 MiB)
  EXPECT_EQ(
    a.actions[0].content,
    "sysctl -w net.core.rmem_max=16777216\nsysctl -w net.core.wmem_max=8388608\n");
  EXPECT_NE(a.actions[0].caveat.find("the larger of the two"), std::string::npos);
  s.snap.host.profile->receive_buffer_bytes = 4194305;
  a = s.advise();
  EXPECT_EQ(
    a.actions[0].content,
    "sysctl -w net.core.rmem_max=8388608\nsysctl -w net.core.wmem_max=8388608\n");
}

TEST(AdviceHost, NoCommandWithoutTheFigures)
{
  // a document whose host could not read the sysctl, or from before the profile was in it
  Scene s({}, Transport::SHM);
  overflow(s, std::nullopt);
  s.snap.host.warnings.push_back("socket-buffer-too-small");
  Advice a = s.advise();
  EXPECT_TRUE(a.actions.empty());
  ASSERT_EQ(a.prose.size(), 2u);
  EXPECT_EQ(a.prose[0].code, "socket-buffer-too-small");
  EXPECT_EQ(a.prose[0].remedy, *remedy("socket-buffer-too-small"));
  EXPECT_NE(a.prose[0].withheld.find("not in the document"), std::string::npos);
  EXPECT_FALSE(a.prose[0].overflow);
  EXPECT_EQ(a.prose[1].code, "udp-receive-buffer-overflow");
  EXPECT_NE(
    a.prose[1].withheld.find("net.core.rmem_max of this host is not known"),
    std::string::npos);
  ASSERT_TRUE(a.prose[1].overflow);
  // a request no sysctl can hold
  Scene huge({}, Transport::SHM);
  too_small(huge, 4294967295, 0);
  a = huge.advise();
  EXPECT_TRUE(a.actions.empty());
  ASSERT_EQ(a.prose.size(), 1u);
  EXPECT_NE(a.prose[0].withheld.find("(2147483647)"), std::string::npos);
}

// ---- IP fragmentation

/// The largest message a participant with the profile `xml` sends, as the tool reads it; its
/// transports are those Fast DDS builds in.
uint64_t loaded_message_size(const std::string & xml, const std::string & prefix)
{
  const std::string fresh = replaced(
    replaced(xml, "\"advise_", "\"" + prefix), ">advise_", ">" + prefix);
  EXPECT_TRUE(load_xml(fresh)) << fresh;
  eprosima::fastdds::dds::DomainParticipantQos qos;
  auto * factory = eprosima::fastdds::dds::DomainParticipantFactory::get_instance();
  EXPECT_TRUE(
    retcode_ok(factory->get_participant_qos_from_profile(prefix + "participant", qos)));
  EXPECT_TRUE(qos.transport().use_builtin_transports);
  EXPECT_TRUE(qos.transport().user_transports.empty());
  return profile_limits(qos).max_message_bytes.value_or(0);
}

TEST(AdviceFragmentation, TheMessageSizeIsOnePacketOfTheMtu)
{
  Scene s({"different-host"}, Transport::UDPv4);
  fragment(s);
  for (const auto target : kTargets) {
    const Advice a = s.advise(target);
    ASSERT_EQ(a.actions.size(), 2u);
    EXPECT_TRUE(a.prose.empty());
    const AdviceAction & x = a.actions[0];
    EXPECT_EQ(x.kind, AdviceKind::Xml);
    EXPECT_EQ(x.codes, std::set<std::string>{"udp-fragmentation-heavy"});
    EXPECT_EQ(x.nodes, std::set<std::string>{"/w"});
    EXPECT_EQ(x.topics, std::set<std::string>{"/t"});
    EXPECT_EQ(x.side, "writer");
    EXPECT_NE(
      x.content.find(
        "              <name>fastdds.max_message_size</name>\n"
        "              <value>1472</value>\n"), std::string::npos) << x.content;
    // no transport is named: a maxMessageSize of one would bound what the node receives too
    for (const char * part : {"transport_descriptor", "maxMessageSize", "useBuiltinTransports"}) {
      EXPECT_EQ(x.content.find(part), std::string::npos) << x.content;
    }
    for (const char * part : {"BEST_EFFORT", "what it receives and its transports stay"}) {
      EXPECT_NE(x.caveat.find(part), std::string::npos) << x.caveat;
    }
    EXPECT_EQ(x.caveat.find("ROS_LOCALHOST_ONLY"), std::string::npos);
    EXPECT_NE(x.apply.find("nodes of the writers"), std::string::npos);
    EXPECT_EQ(
      loaded_message_size(x.content, "f" + std::to_string(static_cast<int>(target)) + "_"),
      1472u);
    // the environment that loads it has no condition
    EXPECT_EQ(a.actions[1].kind, AdviceKind::Env);
    EXPECT_EQ(a.actions[1].content.compare(0, 13, "ftv_profiles="), 0) << a.actions[1].content;
    EXPECT_EQ(a.actions[1].apply.compare(0, 6, "Run it"), 0);
    EXPECT_EQ(a.actions[1].placeholders, std::vector<std::string>{"<FILE>"});
  }
}

TEST(AdviceFragmentation, Ipv6LeavesRoomForItsLargerHeader)
{
  Scene s({"different-host"}, Transport::UDPv6);
  fragment(s, 0, 1280, 50, {LocatorKind::UDPv4, LocatorKind::UDPv6});
  const auto xml = of_kind(s.advise(), AdviceKind::Xml);
  ASSERT_EQ(xml.size(), 1u);
  // one size for every transport of the participant: the larger header counts
  EXPECT_NE(xml[0].content.find("<value>1232</value>"), std::string::npos) << xml[0].content;
  EXPECT_NE(xml[0].content.find("less 48 bytes"), std::string::npos) << xml[0].content;
  EXPECT_EQ(loaded_message_size(xml[0].content, "f6_"), 1232u);
}

TEST(AdviceFragmentation, TheSmallestMtuAmongThePairsAndOnlyTheHeavyOnes)
{
  Scene s({"different-host"}, Transport::UDPv4);
  s.add({"different-host"}, Transport::UDPv4, "/t2", "/w2", "/r2");
  s.add({"different-host"}, Transport::UDPv4, "/t3", "/w3", "/r3");
  fragment(s, 0, 9000, 8);
  fragment(s, 1, 1400, 44);
  fragment(s, 2, 576, 7);    // not heavy: it does not count
  const auto xml = of_kind(s.advise(), AdviceKind::Xml);
  ASSERT_EQ(xml.size(), 1u);
  EXPECT_EQ(xml[0].nodes, (std::set<std::string>{"/w", "/w2"}));
  EXPECT_NE(xml[0].content.find("<value>1372</value>"), std::string::npos);
  EXPECT_NE(xml[0].content.find("the MTU 1400 of the"), std::string::npos);
  EXPECT_NE(xml[0].content.find("less 28 bytes"), std::string::npos);
  // a document from before the rows, or a view without their pairs: nothing to compute from
  Scene bare({"different-host"}, Transport::UDPv4);
  bare.snap.host.warnings = {"udp-fragmentation-heavy"};
  for (int i = 0; i < 2; ++i) {
    const Advice a = bare.advise();
    EXPECT_TRUE(a.actions.empty());
    ASSERT_EQ(a.prose.size(), 1u);
    EXPECT_EQ(a.prose[0].remedy, *remedy("udp-fragmentation-heavy"));
    EXPECT_NE(a.prose[0].withheld.find("nothing to compute the size from"), std::string::npos);
    bare.snap.host.fragmentation.emplace();
    bare.snap.host.fragmentation->push_back({"other|w", "other|r", 1500, 60000, 41});
  }
  // without the code in the document, the rows are no finding
  s.snap.host.warnings.clear();
  EXPECT_TRUE(s.advise().actions.empty());
}

TEST(AdviceFragmentation, WithheldWhereOneProfileWouldBeWrong)
{
  const auto withheld = [](const Scene & s) {
      const Advice a = s.advise();
      EXPECT_TRUE(of_kind(a, AdviceKind::Xml).empty());
      for (const auto & p : a.prose) {
        if (p.code == "udp-fragmentation-heavy") {
          EXPECT_EQ(p.remedy, *remedy("udp-fragmentation-heavy"));   // its other ways hold
          return p.withheld;
        }
      }
      return std::string("no prose");
    };
  Scene vendor({"different-host"}, Transport::UDPv4);
  fragment(vendor);
  vendor.endpoint(0).guid_bytes = {0x01, 0x10};
  EXPECT_EQ(withheld(vendor), "not a Fast DDS participant");

  Scene tiny({"different-host"}, Transport::UDPv4);
  fragment(tiny, 0, 575, 110);
  EXPECT_NE(withheld(tiny).find("below 576"), std::string::npos);
  Scene small({"different-host"}, Transport::UDPv4);
  fragment(small, 0, 576, 110);
  EXPECT_NE(
    of_kind(small.advise(), AdviceKind::Xml).at(0).content.find(
      "<value>548</value>"), std::string::npos);

  // the transports of the writers do not matter: TCP, none over UDP, or not the same ones
  Scene mixed({"different-host"}, Transport::UDPv4);
  mixed.add({"different-host"}, Transport::UDPv4, "/t2", "/w2", "/r2");
  mixed.add({"different-host"}, Transport::UDPv4, "/t3", "/w3", "/r3");
  fragment(mixed, 0, 1500, 41, {LocatorKind::UDPv4, LocatorKind::TCPv4});
  fragment(mixed, 1, 1500, 41, {LocatorKind::SHM});
  fragment(mixed, 2);
  const Advice a = mixed.advise();
  EXPECT_TRUE(a.prose.empty());
  const auto xml = of_kind(a, AdviceKind::Xml);
  ASSERT_EQ(xml.size(), 1u);
  EXPECT_EQ(xml[0].nodes, (std::set<std::string>{"/w", "/w2", "/w3"}));
  EXPECT_NE(xml[0].content.find("<value>1472</value>"), std::string::npos);
}

TEST(AdviceFragmentation, AdviseWritesOneProfilesFile)
{
  // the profile that brings SHM back comes first; --kind xml prints one file
  Scene s({"different-host"}, Transport::UDPv4);
  s.add({"reader-no-shm-locator"}, Transport::UDPv4, "/t2", "/w2", "/r2");
  fragment(s);
  Advice a = s.advise();
  ASSERT_EQ(of_kind(a, AdviceKind::Xml).size(), 1u);
  EXPECT_EQ(of_kind(a, AdviceKind::Xml)[0].codes, std::set<std::string>{"reader-no-shm-locator"});
  ASSERT_EQ(a.prose.size(), 1u);
  EXPECT_EQ(a.prose[0].code, "udp-fragmentation-heavy");
  EXPECT_NE(a.prose[0].withheld.find("already writes the profiles file"), std::string::npos);
  // and its own comes before the file of the statistics writers of the same process
  Scene limit({"different-host", "stats-writer-instance-limit-suspected"}, Transport::UDPv4);
  fragment(limit);
  a = limit.advise();
  ASSERT_EQ(of_kind(a, AdviceKind::Xml).size(), 1u);
  ASSERT_EQ(a.prose.size(), 1u);
  EXPECT_EQ(a.prose[0].code, "stats-writer-instance-limit-suspected");
  EXPECT_NE(a.prose[0].withheld.find("profiles file"), std::string::npos);
}

TEST(AdviceShm, CleanNeverForces)
{
  Scene s({}, Transport::SHM);
  s.snap.shm.warnings = {"shm-stale-files"};
  ASSERT_EQ(s.advise().actions.size(), 1u);
  EXPECT_EQ(s.advise().actions[0].content, "fastdds shm clean\n");
  s.snap.shm.warnings = {"shm-nearly-full"};
  const auto actions = s.advise().actions;
  ASSERT_EQ(actions.size(), 3u);
  EXPECT_EQ(actions[0].content, "fastdds shm clean\n");
  EXPECT_EQ(actions[1].content, "--shm-size=<SIZE>\n");
  EXPECT_EQ(actions[2].content, "shm_size: <SIZE>\n");
  EXPECT_EQ(actions[1].placeholders, std::vector<std::string>{"<SIZE>"});
}

TEST(AdviceStats, HumbleHasNoStatisticsModule)
{
  for (const std::string code :
    {"stats-not-enabled-on-writer", "stats-writer-instance-limit-suspected"})
  {
    Scene s({code}, Transport::SHM);
    const Advice a = s.advise(AdviceTarget::Humble);
    EXPECT_TRUE(a.actions.empty());
    EXPECT_EQ(a.prose.size(), 1u);
  }
}

// ---- rendering

TEST(RenderAdvice, Text)
{
  Scene s({"reader-no-shm-locator", "no-common-transport"}, Transport::UDPv4);
  const std::string text = render_advice(s.advise(), false);
  EXPECT_EQ(
    text.substr(0, text.find('\n')),
    "transport_viz advise: 3 actions, 1 code without one (target jazzy)");
  EXPECT_NE(
    text.find(
      "\n[1] env  reader-no-shm-locator  (alternative 1 of 2)\n"
      "    topics: /t\n"
      "    nodes:  /r (reader)\n"
      "\n"
      "        # Only when these nodes and those they talk to on the machine share /dev/shm "
      "(\"stat -c %d:%i /dev/shm\" prints the same where each of them runs):\n"
      "        # unset FASTDDS_BUILTIN_TRANSPORTS\n"
      "\n"
      "    apply: "), std::string::npos) << text;
  EXPECT_NE(
    text.find("\nno action:\n    no-common-transport  /t\n        fix: "), std::string::npos);
  EXPECT_EQ(text.find('\033'), std::string::npos);
  EXPECT_NE(render_advice(s.advise(), true).find('\033'), std::string::npos);
  EXPECT_EQ(
    render_advice(Advice{}, false),
    "transport_viz advise: 0 actions, 0 codes without one (target jazzy)\n");
}

TEST(RenderAdvice, ARemedyThatHoldsStaysBesideTheReason)
{
  Scene s({"qos-incompatible-reliability"}, Transport::None);
  s.snap.topics[0].kind = TopicKind::Service;
  const std::string text = render_advice(s.advise(), false);
  const std::string fix = *remedy("qos-incompatible-reliability");
  EXPECT_NE(
    text.find("  /t\n        fix: " + fix + "\n        no action here: not a plain"),
    std::string::npos) << text;
  const std::string json = render_advice_json(s.advise());
  EXPECT_NE(json.find(fix), std::string::npos) << json;
  EXPECT_EQ(json.find("\"remedy\": null"), std::string::npos) << json;
  EXPECT_NE(json.find("\"withheld\": \"not a plain"), std::string::npos) << json;
}

TEST(RenderAdvice, AWithheldRemedyIsNotShown)
{
  Scene s({"reader-no-shm-locator", "no-common-transport"}, Transport::UDPv4);
  s.snap.shm.warnings = {"shm-nearly-full"};
  const std::string text = render_advice(s.advise(), false);
  const std::string withheld = "    reader-no-shm-locator  /t\n        no action here: ";
  EXPECT_NE(text.find(withheld), std::string::npos) << text;
  EXPECT_NE(text.find("    no-common-transport  /t\n        fix: "), std::string::npos) << text;
  EXPECT_EQ(text.find("fix: Enable SHM"), std::string::npos) << text;
  const std::string json = render_advice_json(s.advise());
  EXPECT_NE(json.find("\"remedy\": null"), std::string::npos) << json;
  EXPECT_NE(json.find(*remedy("no-common-transport")), std::string::npos) << json;
  EXPECT_EQ(json.find("Enable SHM"), std::string::npos) << json;
}

TEST(RenderAdvice, KindIsTheArtifactAlone)
{
  Scene s({"reader-no-shm-locator"}, Transport::UDPv4);
  const Advice a = s.advise();
  EXPECT_EQ(render_advice_kind(a, AdviceKind::Xml), of_kind(a, AdviceKind::Xml)[0].content);
  EXPECT_EQ(render_advice_kind(a, AdviceKind::Container), "");
  const std::string env = render_advice_kind(a, AdviceKind::Env);
  EXPECT_NE(env.find("\n# unset FASTDDS_BUILTIN_TRANSPORTS\n"), std::string::npos);
  EXPECT_NE(env.find("\n# ftv_profiles="), std::string::npos);    // the alternative
  EXPECT_EQ(env.find("\nftv_profiles="), std::string::npos);

  // the preferred option is a container's: nothing takes SHM away from a sourced shell
  Scene split({"shm-ipc-namespace-split"}, Transport::None);
  const std::string udp = render_advice_kind(split.advise(), AdviceKind::Env);
  EXPECT_NE(udp.find("\n# export FASTDDS_BUILTIN_TRANSPORTS=UDPv4\n"), std::string::npos);
  EXPECT_EQ(shell(udp + "\nprintenv FASTDDS_BUILTIN_TRANSPORTS; true").second, "");
}

TEST(RenderAdvice, CodeIsCommentedInItsOwnLanguage)
{
  Scene s({"qos-incompatible-reliability"}, Transport::None);
  const std::string code = render_advice_kind(s.advise(), AdviceKind::Code);
  EXPECT_NE(code.find("\nqos.reliable();\n"), std::string::npos);
  EXPECT_NE(code.find("\n// qos.best_effort();\n"), std::string::npos);
  EXPECT_NE(code.find("\nqos.reliability = ReliabilityPolicy.RELIABLE\n"), std::string::npos);
  EXPECT_NE(
    code.find("\n# qos.reliability = ReliabilityPolicy.BEST_EFFORT\n"), std::string::npos);
  // the two languages of one stream are labeled, each in its own comments
  const std::string cpp = "// ---- C++ (rclcpp)\n// qos-incompatible-reliability\n";
  const std::string python = "# ---- Python (rclpy)\n# qos-incompatible-reliability\n";
  EXPECT_EQ(code.compare(0, cpp.size(), cpp), 0) << code;
  const size_t py = code.find("\n" + python);
  EXPECT_LT(code.find("\nqos.reliable();\n"), py);
  EXPECT_LT(py, code.find("\nqos.reliability = ReliabilityPolicy.RELIABLE\n"));
  EXPECT_NE(code.find("\n" + cpp, py), std::string::npos);
}

// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
#include "fastdds_transport_viz/advice.hpp"

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"

namespace fastdds_transport_viz
{

std::string to_string(AdviceTarget target)
{
  switch (target) {
    case AdviceTarget::Humble: return "humble";
    case AdviceTarget::Jazzy: return "jazzy";
    case AdviceTarget::Kilted: return "kilted";
    case AdviceTarget::Lyrical: return "lyrical";
    default: return "rolling";
  }
}

std::optional<AdviceTarget> advice_target_from_string(const std::string & name)
{
  for (const auto t : {AdviceTarget::Humble, AdviceTarget::Jazzy, AdviceTarget::Kilted,
      AdviceTarget::Lyrical, AdviceTarget::Rolling})
  {
    if (to_string(t) == name) {return t;}
  }
  return std::nullopt;
}

AdviceTarget default_advice_target(const std::string & ros_distro, int major, int minor)
{
  if (const auto t = advice_target_from_string(ros_distro)) {return *t;}
  if (major < 2 || (major == 2 && minor < 10)) {return AdviceTarget::Humble;}
  if (major == 2) {return AdviceTarget::Jazzy;}
  return major == 3 && minor < 3 ? AdviceTarget::Kilted : AdviceTarget::Lyrical;
}

std::string to_string(AdviceKind kind)
{
  switch (kind) {
    case AdviceKind::Xml: return "xml";
    case AdviceKind::Env: return "env";
    case AdviceKind::Container: return "container";
    case AdviceKind::Code: return "code";
    default: return "command";
  }
}

std::optional<AdviceKind> advice_kind_from_string(const std::string & name)
{
  for (const auto k : {AdviceKind::Xml, AdviceKind::Env, AdviceKind::Container,
      AdviceKind::Command, AdviceKind::Code})
  {
    if (to_string(k) == name) {return k;}
  }
  return std::nullopt;
}

const std::set<std::string> & advice_generated_codes()
{
  static const std::set<std::string> codes{
    "datasharing-disabled-reader", "datasharing-disabled-writer", "host-id-match-but-ip-differs",
    "qos-incompatible-durability", "qos-incompatible-reliability", "reader-no-shm-locator",
    "shm-ipc-namespace-split", "shm-nearly-full", "shm-stale-files", "stats-not-enabled-on-writer",
    "stats-writer-instance-limit-suspected", "writer-no-shm-locator"};
  return codes;
}

const std::set<std::string> & advice_prose_codes()
{
  static const std::set<std::string> codes{
    "buffer-companion-unmatched", "datasharing-ambiguous-mixed-readers",
    "datasharing-ambiguous-participant-traffic", "datasharing-data-submessages-sent",
    "datasharing-domain-ids-mismatch", "datasharing-no-delivery-observed",
    "datasharing-unverified-by-traffic", "delivered-without-measured-traffic", "different-host",
    "latency-clock-skew-suspected", "measured-locator-mismatch", "no-common-transport",
    "no-matching-reader", "no-matching-writer", "no-traffic-observed",
    "qos-incompatible-deadline", "qos-incompatible-liveliness", "qos-incompatible-ownership",
    "qos-incompatible-partition", "rtps-packets-lost", "rtps-sent-absent",
    "same-host-locators-hidden", "shm-not-visible", "stats-samples-lost",
    "type-hash-mismatch", "type-information-mismatch", "type-name-mismatch"};
  return codes;
}

namespace
{

bool is_fastdds(const Endpoint & e)
{
  return e.guid_bytes[0] == 0x01 && e.guid_bytes[1] == 0x0f;
}

bool announces(const Endpoint & e, std::initializer_list<LocatorKind> kinds)
{
  return std::any_of(
    e.unicast.begin(), e.unicast.end(), [&kinds](const Locator & l) {
      return std::find(kinds.begin(), kinds.end(), l.kind) != kinds.end();
    });
}

bool announces_data_sharing(const Endpoint & e)
{
  return e.qos.data_sharing == DataSharingKind::On || e.qos.data_sharing == DataSharingKind::Auto;
}

}  // namespace

std::string process_key(const Endpoint & e)
{
  // 8 bytes as "xx.xx.xx.xx.xx.xx.xx.xx"
  return is_fastdds(e) ? e.participant_guid_prefix.substr(0, 23) : e.participant_guid_prefix;
}

std::string comment_safe(const std::string & s)
{
  std::string out;
  for (const char c : s) {
    const bool printable = c >= 0x20 && c < 0x7f && c != '\\';
    if (c == '-' && !out.empty() && out.back() == '-') {out += ' ';}
    out += printable ? c : '?';
  }
  if (!out.empty() && out.back() == '-') {out += ' ';}
  return out;
}

AdviceFacts advice_facts(const Snapshot & snap)
{
  AdviceFacts f;
  for (const auto & e : snap.endpoints) {
    const auto key = process_key(e);
    if (announces(e, {LocatorKind::UDPv6, LocatorKind::TCPv4, LocatorKind::TCPv6})) {
      f.other_transports.insert(key);
    }
    if (announces_data_sharing(e)) {f.data_sharing.insert(key);}
    if (e.participant_shm_visibility == ShmVisibility::NotVisible) {
      f.other_namespace_hosts.insert(e.host_id);
    }
  }
  for (const auto & p : snap.participants) {
    if (!p.own && p.shm_visibility == ShmVisibility::NotVisible) {
      f.other_namespace_hosts.insert(p.host_id);
    }
  }
  for (const auto & t : snap.topics) {
    for (const auto & p : t.pairs) {
      const auto codes = doctor_codes(p.verdict);
      const auto both = [&p](std::set<std::string> & keys) {
          keys.insert(process_key(*p.writer));
          keys.insert(process_key(*p.reader));
        };
      if (codes.count("shm-ipc-namespace-split") || codes.count("host-id-match-but-ip-differs")) {
        both(f.ipc_unsure);
      }
      if (p.writer->host_id == p.reader->host_id && p.verdict.transport != Transport::SHM &&
        announces_data_sharing(*p.writer) != announces_data_sharing(*p.reader))
      {
        both(f.data_sharing_unsure);
      }
    }
  }
  return f;
}

namespace
{

std::string node_label(const Endpoint & e)
{
  return e.node_name.empty() ? "participant " + e.participant_guid_prefix : e.node_name;
}

std::string join(const std::set<std::string> & items)
{
  std::string out;
  for (const auto & i : items) {
    out += (out.empty() ? "" : ", ") + i;
  }
  return out;
}

std::string profiles_variable(AdviceTarget t)
{
  // Humble and Jazzy (Fast DDS 2.x) read only the first; 3.x reads the second and warns
  // about the first
  return t == AdviceTarget::Humble || t == AdviceTarget::Jazzy ?
         "FASTRTPS_DEFAULT_PROFILES_FILE" : "FASTDDS_DEFAULT_PROFILES_FILE";
}

/// Nothing is exported unless the file is there, and then by its absolute path: rmw_fastrtps
/// on Humble aborts every node when RMW_FASTRTPS_USE_QOS_FROM_XML is set and the profiles
/// file cannot be loaded, and a relative path depends on where the node starts.
std::string profiles_env(AdviceTarget t, const std::string & file, bool qos_from_xml)
{
  return "ftv_profiles=\"$(realpath -e -- \"" + file + "\")\" && export " +
         profiles_variable(t) + "=\"$ftv_profiles\"" +
         (qos_from_xml ? " RMW_FASTRTPS_USE_QOS_FROM_XML=1" : "") + "\n";
}

std::string xml_document(
  AdviceTarget target, const AdviceAction & a, const std::string & what, bool qos_from_xml,
  const std::string & body)
{
  return
    "<?xml version=\"1.0\" encoding=\"UTF-8\" ?>\n"
    "<!-- Generated by transport_viz advise (" + to_string(target) + ") for " + join(a.codes) +
    ".\n"
    "     " + what + "\n"
    "     Nodes:  " + comment_safe(join(a.nodes)) + "\n"
    "     Topics: " + comment_safe(join(a.topics)) + "\n"
    "     Use: " + profiles_variable(target) + "=(absolute path of this file)" +
    (qos_from_xml ? " and RMW_FASTRTPS_USE_QOS_FROM_XML=1" : "") + "\n"
    "     Fast DDS reads one such file per process. When the nodes have one already, do not\n"
    "     replace it: copy the elements below into it by hand, and where it already has a\n"
    "     profile with is_default_profile=\"true\" of the same kind, add to that profile. -->\n"
    "<dds xmlns=\"http://www.eprosima.com/XMLSchemas/fastRTPS_Profiles\">\n"
    "  <profiles>\n" + body + "  </profiles>\n</dds>\n";
}

const char kShmProfile[] =
  "    <transport_descriptors>\n"
  "      <transport_descriptor>\n"
  "        <transport_id>advise_shm</transport_id>\n"
  "        <type>SHM</type>\n"
  "      </transport_descriptor>\n"
  "      <transport_descriptor>\n"
  "        <transport_id>advise_udpv4</transport_id>\n"
  "        <type>UDPv4</type>\n"
  "      </transport_descriptor>\n"
  "    </transport_descriptors>\n"
  "    <participant profile_name=\"advise_participant\" is_default_profile=\"true\">\n"
  "      <rtps>\n"
  "        <userTransports>\n"
  "          <transport_id>advise_shm</transport_id>\n"
  "          <transport_id>advise_udpv4</transport_id>\n"
  "        </userTransports>\n"
  "        <useBuiltinTransports>false</useBuiltinTransports>\n"
  "      </rtps>\n"
  "    </participant>\n";

const char kDataSharingProfile[] =
  "    <data_writer profile_name=\"advise_writer\" is_default_profile=\"true\">\n"
  "      <qos><data_sharing><kind>AUTOMATIC</kind></data_sharing></qos>\n"
  "      <historyMemoryPolicy>PREALLOCATED_WITH_REALLOC</historyMemoryPolicy>\n"
  "    </data_writer>\n"
  "    <data_reader profile_name=\"advise_reader\" is_default_profile=\"true\">\n"
  "      <qos><data_sharing><kind>AUTOMATIC</kind></data_sharing></qos>\n"
  "      <historyMemoryPolicy>PREALLOCATED_WITH_REALLOC</historyMemoryPolicy>\n"
  "    </data_reader>\n";

const char kOneFile[] =
  " Fast DDS reads one profiles file per process: merge by hand when the node has one already.";

const char kNotFastDds[] = "not a Fast DDS participant";
const char kOtherProfile[] =
  "another action already gives this node a profiles file, and Fast DDS reads one: apply that "
  "one and run advise again";

int durability_rank(const std::string & d)
{
  return d == "VOLATILE" ? 0 : d == "TRANSIENT_LOCAL" ? 1 : d == "TRANSIENT" ? 2 :
         d == "PERSISTENT" ? 3 : -1;
}

struct Scope
{
  std::set<std::string> codes, topics, nodes, processes;
  bool writer{false};
  bool reader{false};
  bool empty() const {return codes.empty();}
  void add(const std::string & code, const TopicSummary & t, const Endpoint & e)
  {
    codes.insert(code);
    topics.insert(t.display_topic);
    nodes.insert(node_label(e));
    processes.insert(process_key(e));
    (e.is_writer ? writer : reader) = true;
  }
  std::string side() const
  {
    return writer && reader ? "both" : writer ? "writer" : reader ? "reader" : "";
  }
};

AdviceAction make_action(AdviceKind kind, const Scope & s)
{
  AdviceAction a;
  a.kind = kind;
  a.codes = s.codes;
  a.topics = s.topics;
  a.nodes = s.nodes;
  a.side = s.side();
  return a;
}

/// Builds the actions of one snapshot, code by code.
class Adviser
{
public:
  Adviser(const Snapshot & snap, AdviceTarget target, const AdviceFacts & facts)
  : snap_(snap), target_(target), facts_(facts)
  {
    nearly_full_ = document_warning("shm-nearly-full");
    out_.target = target;
  }

  Advice run()
  {
    qos();
    containers();
    no_shm();
    data_sharing();
    shared_memory();
    statistics();
    prose();
    return out_;
  }

private:
  using Codes = std::set<std::string>;

  bool document_warning(const std::string & code) const
  {
    const auto all = document_warnings();
    return std::find(all.begin(), all.end(), code) != all.end();
  }

  std::vector<std::string> document_warnings() const
  {
    std::vector<std::string> all = snap_.shm.warnings;
    all.insert(all.end(), snap_.stats.warnings.begin(), snap_.stats.warnings.end());
    return all;
  }

  void each_pair(
    const std::function<void(const TopicSummary &, const Pair &, const Codes &)> & f) const
  {
    for (const auto & t : snap_.topics) {
      for (const auto & p : t.pairs) {
        f(t, p, doctor_codes(p.verdict));
      }
    }
  }

  void withhold(const std::string & code, const TopicSummary & t, const std::string & why)
  {
    withheld_[code][why].insert(t.display_topic);
  }

  void handled(const Scope & s)
  {
    for (const auto & c : s.codes) {
      handled_[c].insert(s.topics.begin(), s.topics.end());
    }
  }

  // ---- QoS
  struct Mismatch
  {
    const TopicSummary * topic{nullptr};
    Scope writers;
    Scope readers;
    int weakest_offer{99};
    int strongest_request{0};
    bool others{false};
  };

  void qos()
  {
    std::map<std::pair<std::string, std::string>, Mismatch> found;
    each_pair(
      [&](const TopicSummary & t, const Pair & p, const Codes & codes) {
        for (const std::string code : {"qos-incompatible-reliability",
          "qos-incompatible-durability"})
        {
          if (codes.count(code)) {add_mismatch(found[{code, t.dds_topic}], code, t, p, codes);}
        }
      });
    for (const auto & kv : found) {
      const Mismatch & m = kv.second;
      if (m.topic == nullptr) {continue;}
      const std::string & code = kv.first.first;
      const std::string group = code + " " + m.topic->display_topic;
      const std::string more = m.others ?
        " Another policy of the pair does not match either: it has to be changed as well." : "";
      if (code == "qos-incompatible-reliability") {
        qos_code(
          m.writers, group, 1, "reliable();", "ReliabilityPolicy", "RELIABLE",
          "A RELIABLE writer repeats lost samples and can block in publish() when its history "
          "is full." + more);
        qos_code(
          m.readers, group, 2, "best_effort();", "ReliabilityPolicy", "BEST_EFFORT",
          "The subscription then loses the samples the transport drops." + more);
        handled(m.writers);
        continue;
      }
      int option = 1;
      if (m.strongest_request == 1) {
        qos_code(
          m.writers, group, option++, "transient_local();", "DurabilityPolicy",
          "TRANSIENT_LOCAL",
          "The writer keeps its last samples (its depth) for late subscriptions." + more);
        handled(m.writers);
      }
      if (m.weakest_offer == 0) {
        qos_code(
          m.readers, group, option, "durability_volatile();", "DurabilityPolicy", "VOLATILE",
          "The subscription no longer gets samples published before it was there." + more);
        handled(m.readers);
      } else if (m.weakest_offer == 1) {
        qos_code(
          m.readers, group, option, "transient_local();", "DurabilityPolicy", "TRANSIENT_LOCAL",
          "The subscription no longer gets the samples of a writer that is gone." + more);
        handled(m.readers);
      }
    }
  }

  void add_mismatch(
    Mismatch & m, const std::string & code, const TopicSummary & t, const Pair & p,
    const Codes & codes)
  {
    if (t.kind != TopicKind::Topic) {
      withhold(code, t, "not a plain ROS 2 topic: no publisher or subscription sets its QoS");
      return;
    }
    const int offer = durability_rank(p.writer->qos.durability);
    const int request = durability_rank(p.reader->qos.durability);
    if (code == "qos-incompatible-durability" && (offer < 0 || request < 0)) {
      withhold(code, t, "the durability of one side is not known");
      return;
    }
    m.topic = &t;
    m.writers.add(code, t, *p.writer);
    m.readers.add(code, t, *p.reader);
    m.weakest_offer = std::min(m.weakest_offer, offer);
    m.strongest_request = std::max(m.strongest_request, request);
    const auto policies = std::count_if(
      codes.begin(), codes.end(), [](const std::string & c) {
        return c.compare(0, 17, "qos-incompatible-") == 0;
      });
    m.others = m.others || policies > 1;
  }

  void qos_code(
    const Scope & s, const std::string & group, int option, const std::string & cpp_call,
    const std::string & py_enum, const std::string & value, const std::string & caveat)
  {
    const std::string where = s.writer ? "publisher" : "subscription";
    const std::string what = comment_safe(join(s.nodes)) + ": the " + where + " of " +
      comment_safe(join(s.topics)) + "\n";
    AdviceAction a = make_action(AdviceKind::Code, s);
    a.alternative_group = group;
    a.option = option;
    a.caveat = caveat;
    const std::string apply = std::string("Make the ") + where + (s.writer ? " offer " :
      " request ") + value;
    a.content =
      "// rclcpp, " + what +
      "// qos is the rclcpp::QoS passed to create_" + where + "();\n"
      "// a plain depth N there becomes rclcpp::QoS(N)\n"
      "qos." + cpp_call + "\n";
    a.apply = apply + " (a C++ node), then rebuild and restart it.";
    out_.actions.push_back(a);
    const std::string policy = py_enum == "ReliabilityPolicy" ? "reliability" : "durability";
    a.content =
      "# rclpy, " + what +
      "# qos is the QoSProfile passed to create_" + where + "();\n"
      "# a plain depth N there becomes QoSProfile(depth=N)\n"
      "from rclpy.qos import " + py_enum + "\n"
      "qos." + policy + " = " + py_enum + "." + value + "\n";
    a.apply = apply + " (a Python node), then restart it.";
    out_.actions.push_back(a);
  }

  // ---- IPC namespaces
  void containers()
  {
    Scope s;
    Scope split;
    bool udp_possible = true;
    each_pair(
      [&](const TopicSummary & t, const Pair & p, const Codes & codes) {
        const bool is_split = codes.count("shm-ipc-namespace-split") > 0;
        for (const std::string code : {"shm-ipc-namespace-split",
          "host-id-match-but-ip-differs"})
        {
          if (!codes.count(code)) {continue;}
          const std::string why = no_container_reason(p, is_split);
          if (!why.empty()) {
            withhold(code, t, why);
            continue;
          }
          for (const auto * e : {p.writer, p.reader}) {
            s.add(code, t, *e);
            if (code == "shm-ipc-namespace-split") {
              split.add(code, t, *e);
              udp_possible = udp_possible && !facts_.other_transports.count(process_key(*e));
            }
          }
          // Fast DDS keeps a data-sharing pair on data-sharing whatever the transports are
          udp_possible = udp_possible && !codes.count("datasharing-qos-enabled-both");
        }
      });
    if (s.empty()) {return;}
    AdviceAction a = make_action(AdviceKind::Container, s);
    a.alternative_group = "ipc-namespace";
    a.option = 1;
    a.content = "--ipc host\n";
    a.apply = "Add the option to the docker run of each node's container and recreate them.";
    a.caveat =
      "Only where these nodes run in containers of one machine, and for the container of every "
      "node listed: one alone stays split from the others. The containers also have to reach "
      "each other over the network, and on separate networks Fast DDS can still take them for "
      "different hosts (--network host on all of them settles that). A container then sees "
      "the host's shared memory and semaphores, and its --shm-size no longer applies.";
    out_.actions.push_back(a);
    a.option = 2;
    a.content = "ipc: host\n";
    a.apply =
      "Add the key to each node's service in the compose file and recreate the containers.";
    out_.actions.push_back(a);
    handled(s);
    if (split.empty() || !udp_possible) {return;}
    AdviceAction u = make_action(AdviceKind::Env, split);
    u.side = "either";
    u.alternative_group = "ipc-namespace";
    u.option = 3;
    u.content = "export FASTDDS_BUILTIN_TRANSPORTS=UDPv4\n";
    u.apply =
      "Run it where the node of one side of each pair starts (the writer's or the reader's, one "
      "is enough) and restart that node.";
    u.caveat =
      "Turns SHM off for every topic of that node, so its local traffic goes over UDP, and the "
      "two sides have to reach each other over UDP. It does nothing for a node whose XML "
      "profile or ROS_AUTOMATIC_DISCOVERY_RANGE / ROS_LOCALHOST_ONLY sets the transports.";
    if (target_ == AdviceTarget::Humble) {
      u.caveat += " FASTDDS_BUILTIN_TRANSPORTS needs Fast DDS 2.6.7 or newer.";
    }
    out_.actions.push_back(u);
  }

  static std::string no_container_reason(const Pair & p, bool is_split)
  {
    if (!is_fastdds(*p.writer) || !is_fastdds(*p.reader)) {return kNotFastDds;}
    if (is_split) {return "";}
    if (p.measured.delivered) {return "samples were seen to arrive: nothing has to change";}
    if (p.verdict.transport != Transport::SHM && p.verdict.transport != Transport::DataSharing) {
      return "the pair does not use shared memory: sharing /dev/shm changes nothing for it";
    }
    return "";
  }

  // ---- SHM transport
  void no_shm()
  {
    Scope s;
    each_pair(
      [&](const TopicSummary & t, const Pair & p, const Codes & codes) {
        if (codes.count("intra-process")) {return;}   // no transport carries it
        for (const auto * e : {p.writer, p.reader}) {
          const std::string code = e->is_writer ? "writer-no-shm-locator" : "reader-no-shm-locator";
          if (!codes.count(code)) {continue;}
          const std::string why = no_shm_reason(p, *e);
          if (why.empty()) {s.add(code, t, *e);} else {withhold(code, t, why);}
        }
      });
    if (s.empty()) {return;}
    const std::string namespaces =
      " Only when the nodes share /dev/shm (the same container, the host itself, or --ipc host): "
      "in separate IPC namespaces Fast DDS would pick SHM and lose every sample, so a node "
      "without SHM for that reason has to stay as it is.";
    AdviceAction u = make_action(AdviceKind::Env, s);
    u.alternative_group = "no-shm";
    u.option = 1;
    u.content = "unset FASTDDS_BUILTIN_TRANSPORTS\n";
    u.apply =
      "Run it where the nodes start (and drop the variable from the launch file, service or "
      "container that sets it), then restart them.";
    u.caveat =
      "Helps only when the variable turned SHM off; use the profile when an XML file or the "
      "program did." + namespaces;
    out_.actions.push_back(u);
    AdviceAction x = make_action(AdviceKind::Xml, s);
    x.alternative_group = "no-shm";
    x.option = 2;
    x.content = xml_document(
      target_, x, "Transports of the participant: SHM and UDPv4, the builtin pair.", false,
      kShmProfile);
    x.apply = "Save as <FILE> and start the nodes with the environment that goes with it.";
    x.placeholders = {"<FILE>"};
    x.caveat =
      "Replaces every transport setting of the node, those of FASTDDS_BUILTIN_TRANSPORTS and "
      "ROS_AUTOMATIC_DISCOVERY_RANGE / ROS_LOCALHOST_ONLY included.";
    x.caveat += kOneFile + namespaces;
    add_profile(x, false);
    handled(s);
    profiled_.insert(s.processes.begin(), s.processes.end());
  }

  std::string no_shm_reason(const Pair & p, const Endpoint & e) const
  {
    if (!is_fastdds(*p.writer) || !is_fastdds(*p.reader)) {return kNotFastDds;}
    if (nearly_full_) {return "/dev/shm is nearly full (shm-nearly-full): make room first";}
    if (facts_.ipc_unsure.count(process_key(*p.writer)) ||
      facts_.ipc_unsure.count(process_key(*p.reader)) ||
      facts_.other_namespace_hosts.count(e.host_id))
    {
      return "nodes of this host are, or may be, in different IPC namespaces: with SHM they "
             "would lose every sample, without it they communicate";
    }
    if (facts_.other_transports.count(process_key(e))) {
      return "the node uses UDPv6 or TCP, so its transports were chosen: add SHM to that "
             "configuration by hand";
    }
    return "";
  }

  /// A profiles file and the environment that makes the nodes read it.
  void add_profile(const AdviceAction & xml, bool qos_from_xml)
  {
    out_.actions.push_back(xml);
    AdviceAction e = xml;
    e.kind = AdviceKind::Env;
    e.content = profiles_env(target_, "<FILE>", qos_from_xml);
    e.apply = "Run it where the nodes start, with the XML saved as <FILE>, and restart them.";
    out_.actions.push_back(e);
  }

  // ---- data-sharing
  void data_sharing()
  {
    Scope s;
    each_pair(
      [&](const TopicSummary & t, const Pair & p, const Codes & codes) {
        if (codes.count("intra-process")) {return;}
        for (const std::string code : {"datasharing-disabled-writer",
          "datasharing-disabled-reader"})
        {
          if (!codes.count(code)) {continue;}
          const std::string why = no_data_sharing_reason(t, p);
          if (!why.empty()) {
            withhold(code, t, why);
            continue;
          }
          for (const auto * e : {p.writer, p.reader}) {
            if (e->qos.data_sharing == DataSharingKind::Off) {s.add(code, t, *e);}
          }
        }
      });
    if (s.empty()) {return;}
    AdviceAction x = make_action(AdviceKind::Xml, s);
    x.content = xml_document(
      target_, x,
      "Data-sharing for the endpoints whose type is bounded; AUTOMATIC leaves the others off.",
      true, kDataSharingProfile);
    x.apply = "Save as <FILE> and start the nodes with the environment that goes with it.";
    x.placeholders = {"<FILE>"};
    x.caveat =
      "Helps topics of a bounded type only (no string, no unbounded array); the others stay as "
      "they are. Applies to every endpoint of the nodes, needs all of them to share /dev/shm, "
      "and each history takes depth x sample size there.";
    if (target_ == AdviceTarget::Humble) {
      x.caveat +=
        " On Humble a node aborts at start when RMW_FASTRTPS_USE_QOS_FROM_XML is set and the "
        "file cannot be loaded.";
    }
    x.caveat += kOneFile;
    add_profile(x, true);
    handled(s);
    profiled_.insert(s.processes.begin(), s.processes.end());
  }

  std::string no_data_sharing_reason(const TopicSummary & t, const Pair & p) const
  {
    if (!is_fastdds(*p.writer) || !is_fastdds(*p.reader)) {return kNotFastDds;}
    if (t.kind != TopicKind::Topic) {return "not a plain ROS 2 topic";}
    if (p.verdict.transport != Transport::SHM) {
      return "the pair does not use SHM now: data-sharing needs the same shared memory";
    }
    if (nearly_full_) {
      return "/dev/shm is nearly full (shm-nearly-full), and data-sharing histories live there";
    }
    for (const auto * e : {p.writer, p.reader}) {
      const auto key = process_key(*e);
      if (facts_.ipc_unsure.count(key) || facts_.data_sharing_unsure.count(key) ||
        facts_.other_namespace_hosts.count(e->host_id))
      {
        return "a node of the pair has a peer that is, or may be, in another IPC namespace: with "
               "data-sharing that peer would lose every sample";
      }
      if (e->qos.data_sharing != DataSharingKind::Off) {continue;}
      if (facts_.data_sharing.count(key)) {
        return "the node already uses data-sharing on another endpoint: this one is off for its "
               "type (unbounded) or on purpose";
      }
      if (profiled_.count(key)) {return kOtherProfile;}
    }
    return "";
  }

  // ---- /dev/shm of this environment
  void shared_memory()
  {
    Scope s;
    for (const std::string code : {"shm-nearly-full", "shm-stale-files"}) {
      if (document_warning(code)) {s.codes.insert(code);}
    }
    if (s.empty()) {return;}
    AdviceAction c = make_action(AdviceKind::Command, s);
    c.content = "fastdds shm clean\n";
    c.apply =
      "Run it in the environment of this observation (the same host or container), as the user "
      "whose nodes left the files.";
    c.caveat =
      "Removes only files no living process uses, so it frees nothing when all are in use.";
    out_.actions.push_back(c);
    if (!nearly_full_) {return;}
    s.codes = {"shm-nearly-full"};
    AdviceAction d = make_action(AdviceKind::Container, s);
    d.alternative_group = "shm-size";
    d.option = 1;
    d.content = "--shm-size=<SIZE>\n";
    d.apply =
      "In a container: add the option to its docker run, with a size such as 512m, and recreate "
      "it.";
    d.placeholders = {"<SIZE>"};
    d.caveat =
      "Not for a container with --ipc host: the host's /dev/shm counts there and the option is "
      "ignored.";
    out_.actions.push_back(d);
    d.option = 2;
    d.content = "shm_size: <SIZE>\n";
    d.apply =
      "In a container: add the key to its service in the compose file, with a size such as "
      "512m, and recreate it.";
    out_.actions.push_back(d);
  }

  // ---- statistics
  void statistics()
  {
    Scope env;
    Scope limit;
    each_pair(
      [&](const TopicSummary & t, const Pair & p, const Codes & codes) {
        for (const std::string code : {"stats-not-enabled-on-writer",
          "stats-writer-instance-limit-suspected"})
        {
          if (!codes.count(code)) {continue;}
          const bool is_limit = code == "stats-writer-instance-limit-suspected";
          if (!is_fastdds(*p.writer)) {
            withhold(code, t, kNotFastDds);
          } else if (target_ == AdviceTarget::Humble) {
            withhold(code, t, "the Fast DDS of Humble's binaries has no statistics module");
          } else if (is_limit && profiled_.count(process_key(*p.writer))) {
            withhold(code, t, kOtherProfile);
          } else {
            (is_limit ? limit : env).add(code, t, *p.writer);
          }
        }
      });
    if (!env.empty()) {
      AdviceAction a = make_action(AdviceKind::Env, env);
      a.content = "export " + statistics_environment() + "\n";
      a.apply = "Run it where the nodes start and restart them.";
      a.caveat =
        "Every participant started with it publishes statistics, which costs traffic: meant for "
        "measuring. The readers' nodes need it too for the latency and the losses.";
      out_.actions.push_back(a);
      handled(env);
    }
    if (!limit.empty()) {
      AdviceAction a = make_action(AdviceKind::Env, limit);
      a.content = profiles_env(
        target_, "$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/"
        "statistics.xml", false);
      a.apply =
        "Run it where the nodes start, with this package sourced there, and restart them.";
      a.caveat =
        std::string("Profiles for the statistics writers only, needed below Fast DDS 3.5.") +
        kOneFile;
      out_.actions.push_back(a);
      handled(limit);
    }
  }

  // ---- what stays prose
  void prose()
  {
    std::map<std::string, std::set<std::string>> present;
    each_pair(
      [&](const TopicSummary & t, const Pair &, const Codes & codes) {
        for (const auto & c : codes) {
          present[c].insert(t.display_topic);
        }
      });
    for (const auto & c : document_warnings()) {
      present[c];
    }
    for (const auto & kv : present) {
      const std::string & code = kv.first;
      const auto text = remedy(code);
      if (!text) {continue;}
      if (advice_generated_codes().count(code)) {
        withheld_prose(code, *text, kv.second);
      } else if (severity(code) != Severity::Info) {
        // an info code is a normal state, or asks to observe differently
        out_.prose.push_back(AdviceProse{code, *text, kv.second, ""});
      }
    }
  }

  void withheld_prose(
    const std::string & code, const std::string & text, const std::set<std::string> & topics)
  {
    std::set<std::string> rest = topics;
    for (const auto & t : handled_[code]) {
      rest.erase(t);
    }
    for (const auto & kv : withheld_[code]) {
      out_.prose.push_back(AdviceProse{code, text, kv.second, kv.first});
      for (const auto & t : kv.second) {
        rest.erase(t);
      }
    }
    // Left over: both sides ask for something no snippet here writes (TRANSIENT, PERSISTENT).
    // An intra-process pair is left over too and needs nothing.
    if (code.compare(0, 17, "qos-incompatible-") == 0 && !rest.empty()) {
      out_.prose.push_back(
        AdviceProse{code, text, rest, "ROS 2 has no policy for what the two sides announce"});
    }
  }

  const Snapshot & snap_;
  const AdviceTarget target_;
  const AdviceFacts & facts_;
  bool nearly_full_{false};
  Advice out_;
  std::map<std::string, std::map<std::string, std::set<std::string>>> withheld_;
  std::map<std::string, std::set<std::string>> handled_;
  std::set<std::string> profiled_;   // processes another action gives a profiles file
};

}  // namespace

Advice remedy_actions(const Snapshot & snap, AdviceTarget target, const AdviceFacts & facts)
{
  return Adviser(snap, target, facts).run();
}

}  // namespace fastdds_transport_viz

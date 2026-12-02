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
    "host-id-match-but-ip-differs", "qos-incompatible-durability",
    "qos-incompatible-reliability", "reader-no-shm-locator", "shm-ipc-namespace-split",
    "shm-nearly-full", "shm-stale-files", "socket-buffer-too-small",
    "stats-not-enabled-on-writer", "stats-writer-instance-limit-suspected",
    "udp-fragmentation-heavy", "udp-receive-buffer-overflow", "writer-no-shm-locator"};
  return codes;
}

const std::set<std::string> & advice_prose_codes()
{
  static const std::set<std::string> codes{
    "buffer-companion-unmatched", "datasharing-ambiguous-mixed-readers",
    "datasharing-ambiguous-participant-traffic", "datasharing-data-submessages-sent",
    "datasharing-disabled-reader", "datasharing-disabled-writer",
    "datasharing-domain-ids-mismatch", "datasharing-no-delivery-observed",
    "datasharing-unverified-by-traffic", "delivered-without-measured-traffic", "different-host",
    "host-counters-unreadable", "interface-whitelist-unknown", "ip-reassembly-failed",
    "latency-clock-skew-suspected", "measured-locator-mismatch", "multicast-unavailable",
    "no-common-transport",
    "no-matching-reader", "no-matching-writer", "no-traffic-observed",
    "qos-incompatible-deadline", "qos-incompatible-liveliness", "qos-incompatible-ownership",
    "qos-incompatible-partition", "rtps-packets-lost", "rtps-sent-absent",
    "same-host-locators-hidden", "shm-not-visible",
    "stats-samples-lost", "type-hash-mismatch", "type-information-mismatch", "type-name-mismatch",
    "type-unbounded"};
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

/// What the tool knows about the participant of `e`: live the endpoint carries it, in a saved
/// document only the participant does.
ShmVisibility visibility(const Snapshot & snap, const Endpoint & e)
{
  if (e.participant_shm_visibility != ShmVisibility::Unprobed) {
    return e.participant_shm_visibility;
  }
  for (const auto & p : snap.participants) {
    if (p.guid_prefix == e.participant_guid_prefix) {return p.shm_visibility;}
  }
  return ShmVisibility::Unprobed;
}

/// Both participants listen in the tool's /dev/shm: they share it.
bool both_visible(const Snapshot & snap, const Pair & p)
{
  return visibility(snap, *p.writer) == ShmVisibility::Visible &&
         visibility(snap, *p.reader) == ShmVisibility::Visible;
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
    if (e.participant_shm_visibility == ShmVisibility::NotVisible) {
      f.ipc_unsure_hosts.insert(e.host_id);
    }
  }
  for (const auto & p : snap.participants) {
    if (!p.own && p.shm_visibility == ShmVisibility::NotVisible) {
      f.ipc_unsure_hosts.insert(p.host_id);
    }
  }
  for (const auto & t : snap.topics) {
    for (const auto & p : t.pairs) {
      const auto codes = doctor_codes(p.verdict);
      if (codes.count("shm-ipc-namespace-split") ||
        (codes.count("host-id-match-but-ip-differs") && !both_visible(snap, p)))
      {
        f.ipc_unsure_hosts.insert(p.writer->host_id);
        f.ipc_unsure_hosts.insert(p.reader->host_id);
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
std::string profiles_env(AdviceTarget t, const std::string & file)
{
  return "ftv_profiles=\"$(realpath -e -- \"" + file + "\")\" && export " +
         profiles_variable(t) + "=\"$ftv_profiles\"\n";
}

std::string xml_document(
  AdviceTarget target, const AdviceAction & a, const std::string & what,
  const std::string & body)
{
  return
    "<?xml version=\"1.0\" encoding=\"UTF-8\" ?>\n"
    "<!-- Generated by transport_viz advise (" + to_string(target) + ") for " + join(a.codes) +
    ".\n"
    "     " + what + "\n"
    "     Nodes:  " + comment_safe(join(a.nodes)) + "\n"
    "     Topics: " + comment_safe(join(a.topics)) + "\n"
    "     Use: " + profiles_variable(target) + "=(absolute path of this file)\n"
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

/// The UDP and IP headers a maxMessageSize leaves room for in one packet of the MTU.
constexpr uint64_t kUdpIpv4Headers = 28;
constexpr uint64_t kUdpIpv6Headers = 48;
/// The smallest MTU a message size is advised for: what every IPv4 host reassembles.
constexpr uint64_t kSmallestMtu = 576;
/// net.core.rmem_max and wmem_max are ints of the kernel.
constexpr uint64_t kSysctlLimit = 2147483647;
constexpr uint64_t kMiB = 1048576;

/// A participant profile with one transport of each of `kinds` (SHM, UDPv4, UDPv6), the UDP
/// ones with a maxMessageSize that fits one IP packet of `mtu`: the MTU less the UDP header
/// and the IP header, 20 bytes over IPv4 and 40 over IPv6.
std::string message_size_profile(const std::set<LocatorKind> & kinds, uint64_t mtu)
{
  std::string descriptors;
  std::string ids;
  const auto add = [&](LocatorKind kind, const char * id, uint64_t headers) {
      if (!kinds.count(kind)) {return;}
      descriptors +=
        "      <transport_descriptor>\n"
        "        <transport_id>" + std::string(id) + "</transport_id>\n"
        "        <type>" + to_string(kind) + "</type>\n";
      if (headers > 0) {
        descriptors +=
          "        <maxMessageSize>" + std::to_string(mtu - headers) + "</maxMessageSize>\n";
      }
      descriptors += "      </transport_descriptor>\n";
      ids += "          <transport_id>" + std::string(id) + "</transport_id>\n";
    };
  add(LocatorKind::SHM, "advise_shm", 0);
  add(LocatorKind::UDPv4, "advise_udpv4", kUdpIpv4Headers);
  add(LocatorKind::UDPv6, "advise_udpv6", kUdpIpv6Headers);
  return
    "    <transport_descriptors>\n" + descriptors +
    "    </transport_descriptors>\n"
    "    <participant profile_name=\"advise_participant\" is_default_profile=\"true\">\n"
    "      <rtps>\n"
    "        <userTransports>\n" + ids +
    "        </userTransports>\n"
    "        <useBuiltinTransports>false</useBuiltinTransports>\n"
    "      </rtps>\n"
    "    </participant>\n";
}

const char kOneFile[] =
  " Fast DDS reads one profiles file per process: merge by hand when the node has one already.";

/// How to see whether two nodes can use SHM. advise cannot tell for a node without it: such a
/// node has no SHM port to probe.
const char kSharesShm[] =
  "these nodes and those they talk to on the machine share /dev/shm (\"stat -c %d:%i /dev/shm\" "
  "prints the same where each of them runs)";

const char kNotFastDds[] = "not a Fast DDS participant";
const char kProfileTaken[] =
  "another action already writes the profiles file, and Fast DDS reads one: apply that one and "
  "run advise again";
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
    fragmentation();
    shared_memory();
    socket_buffers();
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
    all.insert(all.end(), snap_.host.warnings.begin(), snap_.host.warnings.end());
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

  /// What the general remedy of a code is worth where its action is not printed.
  enum class Remedy
  {
    IsWithheld,   // it says to do what must not be done, or does nothing here
    Holds,        // it can be followed, only not with one of the artifacts
  };

  struct Withheld
  {
    Remedy remedy{Remedy::IsWithheld};
    std::set<std::string> topics;
  };

  void withhold(
    const std::string & code, const TopicSummary & t, const std::string & why, Remedy remedy)
  {
    Withheld & w = withheld_[code][why];
    w.remedy = remedy;
    w.topics.insert(t.display_topic);
  }

  /// withhold() for a code of the document, which has no topic.
  void withhold(const std::string & code, const std::string & why)
  {
    withheld_[code][why].remedy = Remedy::Holds;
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
      withhold(
        code, t, "not a plain ROS 2 topic: no publisher or subscription sets its QoS",
        Remedy::Holds);
      return;
    }
    const int offer = durability_rank(p.writer->qos.durability);
    const int request = durability_rank(p.reader->qos.durability);
    if (code == "qos-incompatible-durability" && (offer < 0 || request < 0)) {
      withhold(code, t, "the durability of one side is not known", Remedy::Holds);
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
            withhold(code, t, why, Remedy::IsWithheld);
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
      "profile or ROS_AUTOMATIC_DISCOVERY_RANGE / ROS_LOCALHOST_ONLY sets the transports. "
      "Afterwards advise sees a node without SHM and not why, and lists "
      "bringing SHM back to it: do not apply that while the namespaces are separate.";
    if (target_ == AdviceTarget::Humble) {
      u.caveat += " FASTDDS_BUILTIN_TRANSPORTS needs Fast DDS 2.6.7 or a newer 2.6.";
    }
    out_.actions.push_back(u);
  }

  std::string no_container_reason(const Pair & p, bool is_split) const
  {
    if (!is_fastdds(*p.writer) || !is_fastdds(*p.reader)) {return kNotFastDds;}
    if (is_split) {return "";}
    if (both_visible(snap_, p)) {
      return "both participants listen in the same /dev/shm: they share it already";
    }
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
          if (why.empty()) {
            s.add(code, t, *e);
          } else {
            withhold(code, t, why, Remedy::IsWithheld);
          }
        }
      });
    if (s.empty()) {return;}
    const std::string condition =
      std::string(" Conditional: only when ") + kSharesShm + ". advise cannot tell, as a node "
      "without SHM has no port to probe. In separate IPC namespaces Fast DDS would pick SHM and "
      "lose every sample, so a node put on UDPv4 because of a split has to stay on it.";
    AdviceAction u = make_action(AdviceKind::Env, s);
    u.alternative_group = "no-shm";
    u.option = 1;
    u.content =
      std::string("# Only when ") + kSharesShm + ":\n"
      "# unset FASTDDS_BUILTIN_TRANSPORTS\n";
    u.apply =
      "When the condition holds, run the last line without its # where the nodes start (and "
      "drop the variable from the launch file, service or container that sets it), then restart "
      "them.";
    u.caveat =
      "Helps only when the variable turned SHM off; use the profile when an XML file or the "
      "program did." + condition;
    out_.actions.push_back(u);
    AdviceAction x = make_action(AdviceKind::Xml, s);
    x.alternative_group = "no-shm";
    x.option = 2;
    x.content = xml_document(
      target_, x,
      "Transports of the participant: SHM and UDPv4, the builtin pair. Use it only when\n"
      "     these nodes and those they talk to on the machine share /dev/shm, which\n"
      "     \"stat -c %d:%i /dev/shm\" shows by printing the same where each of them runs:\n"
      "     in separate IPC namespaces every sample is lost.",
      kShmProfile);
    x.apply =
      "When the condition holds, save as <FILE> and start the nodes with the environment that "
      "goes with it.";
    x.placeholders = {"<FILE>"};
    x.caveat = replaces_transports() + kOneFile + condition;
    add_profile(x, std::string("# Only when ") + kSharesShm + ":\n");
    handled(s);
    profiled_.insert(s.processes.begin(), s.processes.end());
  }

  std::string no_shm_reason(const Pair & p, const Endpoint & e) const
  {
    if (!is_fastdds(*p.writer) || !is_fastdds(*p.reader)) {return kNotFastDds;}
    if (nearly_full_) {return "/dev/shm is nearly full (shm-nearly-full): make room first";}
    if (facts_.ipc_unsure_hosts.count(p.writer->host_id) ||
      facts_.ipc_unsure_hosts.count(p.reader->host_id))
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

  /// What a profile that names the transports does to the other ways of choosing them.
  std::string replaces_transports() const
  {
    std::string text =
      "Replaces the transports FASTDDS_BUILTIN_TRANSPORTS or another profile chose. ";
    text += target_ == AdviceTarget::Humble ?
      "ROS_LOCALHOST_ONLY=1 adds its own transports to these, so with it the node listens on "
      "every interface where it listened on 127.0.0.1 only." :
      "ROS_AUTOMATIC_DISCOVERY_RANGE keeps its effect.";
    return text;
  }

  /// A profiles file and the environment that makes the nodes read it; `condition` is the
  /// comment line of one that has to hold first, or "".
  void add_profile(const AdviceAction & xml, const std::string & condition)
  {
    out_.actions.push_back(xml);
    AdviceAction e = xml;
    e.kind = AdviceKind::Env;
    e.content = condition + profiles_env(target_, "<FILE>");
    e.apply = std::string(condition.empty() ? "Run" : "When the condition holds, run") +
      " it where the nodes start, with the XML saved as <FILE>, and restart them.";
    out_.actions.push_back(e);
  }

  // ---- IP fragmentation (#252)
  struct Fragmenting
  {
    const TopicSummary * topic{nullptr};
    const Pair * pair{nullptr};
    uint64_t mtu{0};
  };

  /// The pair of a row of host.fragmentation, as a saved document has it too.
  Fragmenting fragmenting(const HostCounters::Fragmentation & row) const
  {
    for (const auto & t : snap_.topics) {
      for (const auto & p : t.pairs) {
        if (p.writer && p.reader && p.writer->guid == row.writer_guid &&
          p.reader->guid == row.reader_guid)
        {
          Fragmenting f;
          f.topic = &t;
          f.pair = &p;
          f.mtu = row.mtu;
          return f;
        }
      }
    }
    return {};
  }

  /// One profile for the writers of the pairs whose datagrams leave in kHeavyIpFragments or
  /// more: the transports each of them announces, the UDP ones with a maxMessageSize of one IP
  /// packet at the smallest MTU among the pairs. The view decides which pairs: a row whose pair
  /// is hidden gets nothing.
  void fragmentation()
  {
    const std::string code = "udp-fragmentation-heavy";
    if (!document_warning(code)) {return;}
    bool told = false;
    const auto no = [&](const Fragmenting & f, const std::string & why) {
        withhold(code, *f.topic, why, Remedy::Holds);
        told = true;
      };
    static const std::vector<HostCounters::Fragmentation> none;
    std::vector<Fragmenting> rows;
    std::set<std::set<LocatorKind>> transports;
    for (const auto & row : snap_.host.fragmentation ? *snap_.host.fragmentation : none) {
      if (row.ip_fragments < kHeavyIpFragments) {continue;}
      const Fragmenting f = fragmenting(row);
      if (!f.pair) {continue;}
      const Endpoint & w = *f.pair->writer;
      std::set<LocatorKind> kinds;
      for (const auto & l : w.unicast) {
        kinds.insert(l.kind);
      }
      kinds.erase(LocatorKind::Invalid);
      if (!is_fastdds(w)) {
        no(f, kNotFastDds);
      } else if (!profiled_.empty()) {
        no(f, kProfileTaken);
      } else if (kinds.count(LocatorKind::TCPv4) || kinds.count(LocatorKind::TCPv6)) {
        no(
          f, "the node uses TCP, so its transports were chosen: set maxMessageSize in that "
          "configuration by hand");
      } else if (!kinds.count(LocatorKind::UDPv4) && !kinds.count(LocatorKind::UDPv6)) {
        no(f, "the writer announces no UDP locator: which transport to size is not known");
      } else if (row.mtu < kSmallestMtu) {
        no(
          f, "the MTU of the route is below " + std::to_string(kSmallestMtu) +
          ": no message size is advised for it");
      } else {
        rows.push_back(f);
        transports.insert(kinds);
      }
    }
    if (rows.empty()) {
      if (!told) {
        withhold(
          code, "no pair in view has a row of host.fragmentation with its MTU: there is "
          "nothing to compute the size from");
      }
      return;
    }
    if (transports.size() > 1) {
      for (const auto & f : rows) {
        no(
          f, "the writers' nodes announce different transports: one profiles file does not fit "
          "them all, use --node to take them one at a time");
      }
      return;
    }
    Scope s;
    uint64_t mtu = rows[0].mtu;
    for (const auto & f : rows) {
      s.add(code, *f.topic, *f.pair->writer);
      mtu = std::min(mtu, f.mtu);
    }
    AdviceAction x = make_action(AdviceKind::Xml, s);
    x.alternative_group = "udp-fragmentation";
    x.option = 1;
    x.content = xml_document(
      target_, x,
      "Transports of the participant as its node announces them, with a maxMessageSize on\n"
      "     UDP: the MTU " + std::to_string(mtu) + " of the route less " +
      std::to_string(kUdpIpv4Headers) + " bytes (IPv4; " + std::to_string(kUdpIpv6Headers) +
      " over IPv6), so that Fast DDS\n"
      "     splits a sample into datagrams of one IP packet each and IP fragments none.",
      message_size_profile(*transports.begin(), mtu));
    x.apply = "Save as <FILE> and start the nodes with the environment that goes with it.";
    x.placeholders = {"<FILE>"};
    x.caveat = replaces_transports() + kOneFile +
      " The size is also the largest datagram these nodes then receive: they hear nothing of a "
      "sample another participant sends them over UDP in larger datagrams, so give every node "
      "that sends them large samples the same size."
      " A sample still travels in as many datagrams: a BEST_EFFORT reader loses it when one of "
      "them is lost, a RELIABLE one asks for that part again. The MTU is that of the route as "
      "this host sees it, the smallest among the pairs: a smaller one further along the path "
      "fragments all the same. The size the code went by is a mean.";
    add_profile(x, "");
    handled(s);
    profiled_.insert(s.processes.begin(), s.processes.end());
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

  // ---- socket buffers of this host (#252)
  /// The sysctl lines for socket-buffer-too-small and udp-receive-buffer-overflow, as one
  /// action: both can ask for net.core.rmem_max, which then gets the larger value.
  /// - too small: the profile's request itself. The kernel caps the request at the maximum
  ///   before it doubles it for its bookkeeping, so the maximum has to be the request, no more.
  /// - overflow: no figure says how large the bursts are. Twice the largest buffer a socket can
  ///   have now (the larger of rmem_max and rmem_default), rounded up to a whole MiB.
  void socket_buffers()
  {
    const std::string small = "socket-buffer-too-small";
    const std::string overflow = "udp-receive-buffer-overflow";
    const HostCounters & h = snap_.host;
    using Bytes = std::optional<uint64_t>;
    const auto capped = [](const Bytes & request, const Bytes & max) {
        return request && max && *request > *max ? *request : uint64_t{0};
      };
    Scope s;
    uint64_t rmem = 0;
    uint64_t wmem = 0;
    if (document_warning(small)) {
      const uint64_t receive = h.profile ? capped(h.profile->receive_buffer_bytes, h.rmem_max) : 0;
      const uint64_t send = h.profile ? capped(h.profile->send_buffer_bytes, h.wmem_max) : 0;
      if (receive == 0 && send == 0) {
        withhold(small, "the request and the maximum it is above are not in the document");
      } else if (std::max(receive, send) > kSysctlLimit) {
        withhold(
          small, "the profile asks for more than the sysctl can hold (" +
          std::to_string(kSysctlLimit) + "): lower its value");
      } else {
        rmem = receive;
        wmem = send;
        s.codes.insert(small);
      }
    }
    uint64_t largest = 0;
    if (document_warning(overflow)) {
      largest = std::max(h.rmem_max.value_or(0), h.rmem_default.value_or(0));
      const uint64_t twice = (2 * largest + kMiB - 1) / kMiB * kMiB;
      if (!h.rmem_max) {
        withhold(overflow, "net.core.rmem_max of this host is not known");
      } else if (largest > kSysctlLimit / 2 || twice > kSysctlLimit) {
        withhold(
          overflow, "a socket can already have " + std::to_string(largest) +
          " bytes: a larger buffer is no remedy");
      } else {
        rmem = std::max(rmem, twice);
        s.codes.insert(overflow);
        for (const auto & o : h.overflows) {
          if (o.nodes.empty()) {s.nodes.insert("participant " + o.guid_prefix);}
          s.nodes.insert(o.nodes.begin(), o.nodes.end());
        }
      }
    }
    if (s.empty()) {return;}
    const bool is_small = s.codes.count(small) > 0;
    const bool is_overflow = s.codes.count(overflow) > 0;
    AdviceAction a = make_action(AdviceKind::Command, s);
    std::string kept;
    if (rmem > 0) {
      a.content += "sysctl -w net.core.rmem_max=" + std::to_string(rmem) + "\n";
      kept = "net.core.rmem_max = " + std::to_string(rmem);
    }
    if (wmem > 0) {
      a.content += "sysctl -w net.core.wmem_max=" + std::to_string(wmem) + "\n";
      kept += (kept.empty() ? "" : ", ") + ("net.core.wmem_max = " + std::to_string(wmem));
    }
    a.apply =
      "Run it as root (sudo) on the host of this observation. It holds until the reboot: to keep "
      "it, write it as a line of a file of /etc/sysctl.d (" + kept + ").";
    if (is_overflow) {
      a.overflow = overflow_detail(overflow, h);
      a.apply +=
        " Then have the participant of the nodes listed ask for the buffer, "
        "<listenSocketBufferSize>" + std::to_string(rmem) + "</listenSocketBufferSize> under "
        "<rtps> of its participant profile (the built-in transports) or <receiveBufferSize> of "
        "its UDP transport descriptor, and restart them.";
    } else {
      a.apply += " Then restart the nodes that use the profile.";
    }
    a.caveat =
      "One setting for the whole host, not for these nodes: any program there may then ask for a "
      "socket buffer this large. It needs root, and where a container cannot set it, it is set "
      "on the host.";
    if (is_small) {
      a.caveat +=
        " For " + small + " the value is what the profile requests, so that the kernel no longer "
        "caps it; lowering the profile's value to the present maximum does as well. It is "
        "proven for the tool's own participant only.";
    }
    if (is_overflow) {
      a.caveat +=
        " For " + overflow + " the value is twice the largest buffer a socket can have now (" +
        std::to_string(largest) + ", the larger of net.core.rmem_max and rmem_default), up to a "
        "whole MiB: nothing measured says how large the bursts are, so observe again. The "
        "command only raises the limit, a socket gets more when its participant asks for it, "
        "and one that asks for less than the present maximum can be given more without the "
        "command. A buffer only absorbs bursts: a process that is too slow overflows any.";
    }
    if (is_small && is_overflow) {a.caveat += " net.core.rmem_max gets the larger of the two.";}
    out_.actions.push_back(a);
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
            withhold(code, t, kNotFastDds, Remedy::IsWithheld);
          } else if (target_ == AdviceTarget::Humble) {
            withhold(
              code, t, "the Fast DDS of Humble's binaries has no statistics module",
              Remedy::IsWithheld);
          } else if (is_limit && profiled_.count(process_key(*p.writer))) {
            withhold(code, t, kOtherProfile, Remedy::Holds);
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
        "statistics.xml");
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
        out_.prose.push_back(
          AdviceProse{code, *text, kv.second, "", overflow_detail(code, snap_.host)});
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
      const Withheld & w = kv.second;
      const std::string shown = w.remedy == Remedy::Holds ? text : "";
      out_.prose.push_back(
        AdviceProse{code, shown, w.topics, kv.first, overflow_detail(code, snap_.host)});
      for (const auto & t : w.topics) {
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
  std::map<std::string, std::map<std::string, Withheld>> withheld_;   // by code and reason
  std::map<std::string, std::set<std::string>> handled_;
  std::set<std::string> profiled_;   // processes another action gives a profiles file
};

}  // namespace

Advice remedy_actions(const Snapshot & snap, AdviceTarget target, const AdviceFacts & facts)
{
  return Adviser(snap, target, facts).run();
}

}  // namespace fastdds_transport_viz

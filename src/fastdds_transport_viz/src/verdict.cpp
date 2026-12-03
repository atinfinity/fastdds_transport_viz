// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/verdict.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace fastdds_transport_viz
{

namespace
{

const std::map<std::string, std::string> & sentences()
{
  static const std::map<std::string, std::string> m = {
    // errors
    {"no-common-transport", "the two sides have no transport in common"},
    {"qos-incompatible", "the QoS of the two sides is incompatible"},
    {"qos-incompatible-deadline", "the writer's deadline is longer than the reader requests"},
    {"qos-incompatible-durability", "the writer's durability is weaker than the reader requests"},
    {"qos-incompatible-liveliness", "the writer's liveliness does not satisfy the reader"},
    {"qos-incompatible-ownership", "the two sides have different ownership kinds"},
    {"qos-incompatible-partition", "the two sides have no partition in common"},
    {"qos-incompatible-reliability", "the writer is BEST_EFFORT, the reader requests RELIABLE"},
    {"shm-ipc-namespace-split", "the two sides use different /dev/shm (IPC namespaces)"},
    {"type-hash-mismatch", "the message definitions differ (type hash)"},
    {"type-information-mismatch", "the message definitions differ (TypeInformation)"},
    {"type-name-mismatch", "the two sides use different message types"},
    // warnings
    {"datasharing-data-submessages-sent", "zero-copy was announced but not used"},
    {"datasharing-domain-ids-mismatch", "no zero-copy: the data-sharing domain ids differ"},
    {"discovery-participants-high", "many participants discover each other (40 or more)"},
    {"host-id-match-but-ip-differs", "same host id, but no IP address in common"},
    {"interface-whitelist-unknown", "the profile's interface whitelist has an unknown entry"},
    {"measured-locator-mismatch", "the traffic went to another locator of the reader"},
    {"measured-transport-mismatch", "the traffic used another transport than predicted"},
    {"qos-incompatible-but-delivered", "the QoS looks incompatible, yet samples arrived"},
    {"reader-no-shm-locator", "same host, but the reader has no shared memory transport"},
    {"rtps-packets-lost", "packets between the two participants were lost"},
    {"shm-ipc-namespace-split-but-delivered", "/dev/shm looks different, yet samples arrived"},
    {"shm-ipc-namespace-split-but-non-shm-traffic",
      "/dev/shm looks different, yet there was other traffic"},
    {"shm-nearly-full", "the shared-memory directory is nearly full"},
    {"shm-stale-files", "files of Fast DDS that nobody uses any more"},
    {"socket-buffer-too-small", "the profile asks for a socket buffer the kernel caps"},
    {"type-information-mismatch-but-delivered",
      "the message definitions look different, yet samples arrived"},
    {"type-name-mismatch-but-delivered", "the message types differ, yet samples arrived"},
    {"udp-receive-buffer-overflow", "a UDP receive buffer was full and dropped datagrams"},
    {"writer-no-shm-locator", "same host, but the writer has no shared memory transport"},
    // marked with '!' in the detailed view, but only an info
    {"datasharing-not-used", "zero-copy was announced, the measured transport is shown"},
    {"delivered-without-measured-traffic", "samples arrived, their transport was not measured"},
    {"discovery-multicast-over-wifi", "nodes here use multicast discovery on a Wi-Fi interface"},
    {"discovery-traffic-dominant", "discovery is most of what the nodes send"},
    {"host-counters-unreadable", "some network counters of the kernel are unknown"},
    {"ip-reassembly-failed", "IP fragments were not reassembled (maybe not DDS traffic)"},
    {"latency-clock-skew-suspected", "negative latency: the clocks of the hosts may differ"},
    {"multicast-unavailable", "no network interface here has the multicast flag"},
    {"no-traffic-observed", "no packets seen while observing"},
    {"rtps-sent-absent", "some traffic counters did not arrive in time"},
    {"shm-not-visible", "the /dev/shm here is not the one of some nodes"},
    {"stats-not-enabled-on-writer", "no statistics received from the writer's node"},
    {"stats-samples-lost", "some traffic counters were lost"},
    {"stats-writer-instance-limit-suspected", "the writer's statistics may be incomplete"},
    {"udp-fragmentation-heavy", "UDP datagrams leave in many IP fragments"},
    // topics without pairs
    {"no-matching-reader", "no subscriber"},
    {"no-matching-writer", "no publisher"},
  };
  return m;
}

}  // namespace

std::string to_string(Level level)
{
  switch (level) {
    case Level::Error: return "error";
    case Level::Warning: return "warning";
    case Level::Likely: return "likely";
    default: return "ok";
  }
}

std::string code_sentence(const std::string & code)
{
  const auto it = sentences().find(code);
  return it == sentences().end() ? std::string() : it->second;
}

std::vector<std::string> sentence_codes()
{
  std::vector<std::string> out;
  for (const auto & kv : sentences()) {
    out.push_back(kv.first);
  }
  return out;
}

std::string transport_phrase(const Verdict & v)
{
  const auto has = [&v](const char * code) {
      return std::find(v.reasons.begin(), v.reasons.end(), code) != v.reasons.end();
    };
  if (v.transport == Transport::None) {return "";}
  if (has("intra-process")) {return "inside one process";}   // the transport is never used
  switch (v.transport) {
    case Transport::SHM: return "shared memory";
    case Transport::DataSharing: return "zero-copy (data sharing)";
    case Transport::UDPv4:
    case Transport::UDPv6: return has("different-host") ? "UDP between hosts" : "UDP";
    case Transport::TCPv4:
    case Transport::TCPv6: return has("different-host") ? "TCP between hosts" : "TCP";
    case Transport::None: break;
  }
  return "";
}

PairVerdict pair_verdict(const Verdict & v)
{
  PairVerdict out;
  out.phrase = transport_phrase(v);
  for (const auto & code : doctor_codes(v)) {
    const Severity s = severity(code);
    if (s == Severity::Info) {continue;}
    const std::string sentence = code_sentence(code);
    out.findings.push_back({s, code, sentence.empty() ? code : sentence});
  }
  std::stable_sort(
    out.findings.begin(), out.findings.end(),
    [](const Finding & a, const Finding & b) {return a.severity > b.severity;});
  for (const auto & code : v.warnings) {
    if (severity(code) == Severity::Info &&
      std::find(out.notes.begin(), out.notes.end(), code) == out.notes.end())
    {
      out.notes.push_back(code);
    }
  }
  if (!out.findings.empty()) {
    // NONE with a delivery proof only has the warning that says so
    out.level = out.findings.front().severity == Severity::Error ? Level::Error : Level::Warning;
  } else if (v.transport == Transport::None) {
    out.level = Level::Error;
  } else {
    out.level = v.confidence == Confidence::Likely ? Level::Likely : Level::Ok;
  }
  return out;
}

}  // namespace fastdds_transport_viz

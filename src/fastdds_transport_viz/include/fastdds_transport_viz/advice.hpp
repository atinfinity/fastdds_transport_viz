// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// `transport_viz advise` (#248): the remedies of the reason / warning codes of a snapshot as
// configuration that can be applied (an XML profile, environment variables, container
// options, a command, code), each filled in with what was observed.

#ifndef FASTDDS_TRANSPORT_VIZ__ADVICE_HPP_
#define FASTDDS_TRANSPORT_VIZ__ADVICE_HPP_

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "fastdds_transport_viz/model.hpp"

namespace fastdds_transport_viz
{

/// The ROS 2 distribution of the nodes the advice is for: the environment variables and
/// what Fast DDS supports differ.
enum class AdviceTarget
{
  Humble,    // Fast DDS 2.6
  Jazzy,     // 2.14
  Kilted,    // 3.2
  Lyrical,   // 3.6
  Rolling,
};

std::string to_string(AdviceTarget target);
std::optional<AdviceTarget> advice_target_from_string(const std::string & name);

/// The target without --target: $ROS_DISTRO when it names a supported distribution, else
/// the one that ships the Fast DDS version of the build. Pure function.
AdviceTarget default_advice_target(const std::string & ros_distro, int major, int minor);

enum class AdviceKind
{
  Xml,         // a complete Fast DDS XML profiles file
  Env,         // POSIX shell lines for the environment the nodes start from
  Container,   // a `docker run` option or a compose key
  Command,     // a shell command to run once
  Code,        // C++ / Python lines for the QoS profile of an endpoint
};

std::string to_string(AdviceKind kind);
std::optional<AdviceKind> advice_kind_from_string(const std::string & name);

struct AdviceAction
{
  std::set<std::string> codes;           // the reason / warning codes it is the remedy of
  AdviceKind kind{AdviceKind::Command};
  std::set<std::string> topics;          // display names of the topics it is about
  std::set<std::string> nodes;           // nodes to change; "participant <prefix>" without a name
  std::string side;                      // "writer", "reader", "both", "either" or ""
  std::string content;                   // the artifact, ending in a newline
  std::string apply;                     // how to apply it
  /// Actions of one group with different `option`s are alternatives, the preferred one first;
  /// those with the same option belong together. "" and 0: not one of several alternatives.
  std::string alternative_group;
  int option{0};
  std::vector<std::string> placeholders;   // what the user fills in, e.g. "<FILE>"
  std::string caveat;                      // what it changes beyond the code, or needs to hold
  std::optional<OverflowDetail> overflow{};   // set for udp-receive-buffer-overflow only
};

/// A code in the view whose remedy stays prose, or whose action is withheld.
struct AdviceProse
{
  std::string code;
  std::string remedy;      // of the code in general; "" when that is what is withheld
  std::set<std::string> topics;
  /// Why this code, which normally gets an action, gets none here. "" when it never does.
  std::string withheld;
  std::optional<OverflowDetail> overflow{};   // set for udp-receive-buffer-overflow only
};

struct Advice
{
  AdviceTarget target{AdviceTarget::Jazzy};
  std::vector<AdviceAction> actions;
  std::vector<AdviceProse> prose;
};

/// What an action must not overlook, computed on the whole snapshot before --topic, --node
/// and the default view hide part of it: a profile applies to a whole process, so one
/// hidden pair can make it harmful.
struct AdviceFacts
{
  /// Hosts whose nodes are, or may be, in several IPC namespaces: a pair that is split or may
  /// be, or a participant in another namespace than the tool's. No SHM is advised there.
  std::set<HostId> ipc_unsure_hosts;
  /// process_key()s that announce a UDPv6 or TCP locator: a SHM + UDPv4 profile would take it
  /// away.
  std::set<std::string> other_transports;
};

/// The process of an endpoint as the environment sees it: the first 8 bytes of a Fast DDS
/// GUID prefix (see intra_process_pair), the whole prefix for another vendor.
std::string process_key(const Endpoint & e);

/// Text that goes into a comment: one line, printable ASCII, and nothing that ends or
/// continues the comment in XML ("--"), shell, C++ (a trailing backslash) or Python.
std::string comment_safe(const std::string & s);

/// Pure function; `snap` unfiltered (see AdviceFacts).
AdviceFacts advice_facts(const Snapshot & snap);

/// The actions and the remaining prose for the codes in `snap`. Pure function.
Advice remedy_actions(const Snapshot & snap, AdviceTarget target, const AdviceFacts & facts);

/// The codes remedy_actions() can generate an action for, and those with a remedy that
/// always stay prose: together, every code with a remedy (a test holds them to it).
const std::set<std::string> & advice_generated_codes();
const std::set<std::string> & advice_prose_codes();

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__ADVICE_HPP_

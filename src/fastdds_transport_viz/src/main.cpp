// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// transport_viz: show which Fast DDS transport each ROS 2 topic uses and why.

#include <arpa/inet.h>
#include <netdb.h>
#include <ifaddrs.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <signal.h>
#include <unistd.h>

#include <csignal>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <sstream>
#include <ctime>
#include <iostream>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <fastdds/dds/domain/DomainParticipant.hpp>
#include <fastdds/dds/domain/DomainParticipantFactory.hpp>
#include <fastdds/dds/log/Log.hpp>
#include <fastdds/dds/log/StdoutErrConsumer.hpp>

#include "rcl/context.h"
#include "rcl/error_handling.h"
#include "rcl/init_options.h"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/string.hpp"
#include "rmw/error_handling.h"
#include "rmw/rmw.h"

#include "fastdds_transport_viz/advice.hpp"
#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/fastdds_compat.hpp"
#include "fastdds_transport_viz/fastdds_util.hpp"
#include "fastdds_transport_viz/discovery_observer.hpp"
#include "fastdds_transport_viz/expect.hpp"
#include "fastdds_transport_viz/host_identity.hpp"
#include "fastdds_transport_viz/host_info.hpp"
#include "fastdds_transport_viz/matrix.hpp"
#include "fastdds_transport_viz/model.hpp"
#include "fastdds_transport_viz/pair_filter.hpp"
#include "fastdds_transport_viz/parse_json.hpp"
#include "fastdds_transport_viz/render.hpp"
#include "fastdds_transport_viz/rmw_check.hpp"
#include "fastdds_transport_viz/row_sort.hpp"
#include "fastdds_transport_viz/ros_discovery_info_observer.hpp"
#include "fastdds_transport_viz/ros_graph_resolver.hpp"
#include "fastdds_transport_viz/shm_info.hpp"
#include "fastdds_transport_viz/stats_observer.hpp"
#include "fastdds_transport_viz/type_bounds.hpp"
#include "fastdds_transport_viz/watch_view.hpp"
#include "fastdds_transport_viz/whatif.hpp"

namespace
{

#if FTV_TYPELOOKUP_TEARDOWN_RACE || FTV_SECURED_TEARDOWN_SEGV
// Exit status of a run whose output is complete, for the SIGSEGV handler of the teardown (#559).
volatile std::sig_atomic_t g_teardown_rc = 0;

// Fast DDS 3.x before 3.6.3 can SIGSEGV in a TypeLookup thread while a participant is deleted
// (fixed upstream by 3b4966787c), and Fast DDS 2.6 as FTV_SECURED_TEARDOWN_SEGV says. The output
// is written by then, so end with its status.
extern "C" void on_teardown_segv(int signal_number)
{
  (void)signal_number;
  static const char msg[] =
#if FTV_TYPELOOKUP_TEARDOWN_RACE
    "warning: SIGSEGV at exit after complete output ignored; likely the Fast DDS TypeLookup "
    "teardown race (fixed in Fast DDS 3.6.3, #559)\n";
#else
    "\nwarning: SIGSEGV at exit after complete output ignored; rmw_fastrtps_dynamic_cpp of ROS 2 "
    "Humble crashes at exit with DDS Security on (#649)\n";
#endif
  ssize_t ignored = write(STDERR_FILENO, msg, sizeof(msg) - 1);
  (void)ignored;
  _exit(g_teardown_rc);
}
#endif

// From here on a SIGSEGV ends the process with `rc` and a warning, where a teardown of Fast DDS
// is known to crash and not under ASan, whose report of the fault must not be lost (#559).
void end_on_teardown_segv([[maybe_unused]] int rc, [[maybe_unused]] bool secured)
{
#if FTV_TYPELOOKUP_TEARDOWN_RACE || FTV_SECURED_TEARDOWN_SEGV
#if !FTV_TYPELOOKUP_TEARDOWN_RACE
  const char * rmw = rmw_get_implementation_identifier();
  if (!secured || rmw == nullptr || std::string(rmw) != "rmw_fastrtps_dynamic_cpp") {return;}
#endif
  std::cout.flush();
  std::cerr.flush();
  std::fflush(nullptr);
#ifndef __SANITIZE_ADDRESS__
  g_teardown_rc = rc;
  struct sigaction sa;
  std::memset(&sa, 0, sizeof(sa));
  sa.sa_handler = on_teardown_segv;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = SA_RESETHAND;  // a fault inside the handler gets the default action
  sigaction(SIGSEGV, &sa, nullptr);
#endif
#endif
}

// ROS_SECURITY_ENABLE as rcl reads it.
bool security_requested()
{
  const char * on = std::getenv("ROS_SECURITY_ENABLE");
  return on != nullptr && std::string(on) == "true";
}

// Sends fd 1 to fd 2 for the lifetime of the object (or until restore()).
class StdoutToStderr
{
public:
  explicit StdoutToStderr(bool enable)
  {
    if (enable) {
      std::fflush(stdout);
      saved_ = dup(STDOUT_FILENO);
      dup2(STDERR_FILENO, STDOUT_FILENO);
    }
  }
  ~StdoutToStderr() {restore();}
  void restore()
  {
    if (saved_ >= 0) {
      std::fflush(stdout);
      dup2(saved_, STDOUT_FILENO);
      close(saved_);
      saved_ = -1;
    }
  }

private:
  int saved_ = -1;
};

}  // namespace

using namespace std::chrono_literals;
using fastdds_transport_viz::Endpoint;
using fastdds_transport_viz::GhostPair;
using fastdds_transport_viz::KeyMode;
using fastdds_transport_viz::PairKey;
using fastdds_transport_viz::PairState;
using fastdds_transport_viz::RenderOptions;
using fastdds_transport_viz::Snapshot;
using fastdds_transport_viz::WatchDecorations;

namespace
{

#if FTV_HAS_DISCOVERY_OPTIONS
/// The discovery options rmw_fastrtps created the participant of `node` with (#397): those of
/// the init options that rcl_init() copied into the context and filled from
/// ROS_AUTOMATIC_DISCOVERY_RANGE and ROS_STATIC_PEERS (and, on Iron and Jazzy, from
/// ROS_LOCALHOST_ONLY=1), which rmw_init() then took. The copy rclcpp::Context keeps
/// (get_init_options()) is the caller's and has no range. The const_cast is for a getter that
/// takes a mutable pointer; nothing is written.
rmw_discovery_options_t context_discovery_options(rclcpp::Node & node)
{
  const auto context = node.get_node_base_interface()->get_context()->get_rcl_context();
  auto * init_options = const_cast<rcl_init_options_t *>(
    rcl_context_get_init_options(context.get()));
  const rmw_init_options_t * rmw_options =
    init_options != nullptr ? rcl_init_options_get_rmw_init_options(init_options) : nullptr;
  if (rmw_options == nullptr) {
    rcl_reset_error();
    return rmw_get_zero_initialized_discovery_options();   // NOT_SET: the profile alone
  }
  return rmw_options->discovery_options;   // the peers stay owned by the context
}
#endif

/// The observer participant, with the discovery options of `node`'s context where rmw has
/// them (Humble has none: the profile alone). Constructed in the caller's variable: the
/// class is neither copied nor moved.
fastdds_transport_viz::DiscoveryObserver make_observer(int domain, rclcpp::Node & node)
{
#if FTV_HAS_DISCOVERY_OPTIONS
  return fastdds_transport_viz::DiscoveryObserver(domain, context_discovery_options(node));
#else
  (void)node;
  return fastdds_transport_viz::DiscoveryObserver(domain);
#endif
}

struct Options
{
  int domain{-1};             // -1 => ROS_DOMAIN_ID / 0
  double timeout{-1.0};       // seconds to wait for discovery (-1: observation_floor())
  bool stats{false};
  double quiet{1.0};          // stop early after this many silent seconds
  bool json{false};
  bool csv{false};
  bool verbose{false};
  bool explain{false};
  bool locators{false};
  bool group{false};       // --group, --group-all
  bool group_all{false};   // --group-all: every pair of a group is listed
  bool advise{false};
  // --summary, --no-summary: the summary line on top of the table (#285)
  enum class Summary { Auto, Always, Never } summary{Summary::Auto};
  // --matrix, --matrix-all: the pairs between hosts, nodes or processes instead of the table
  std::optional<fastdds_transport_viz::MatrixAxis> matrix;
  bool matrix_all{false};   // --matrix-all: every row and column
  bool all{false};
  bool no_fold{false};        // --no-fold: every service on a row of its own (#286)
  bool watch{false};
  double interval{2.0};
  bool publish{false};        // --watch --publish: every document on a topic too (#318)
  // the name that topic resolved to: collect() leaves it out, with the readers it has
  std::string publish_topic;
  std::string topic_regex;
  std::string node_regex;
  fastdds_transport_viz::PairFilter filter;   // --problems, --transport, --code (#283)
  fastdds_transport_viz::RowOrder order;      // --sort, --top (#283)
  bool list_codes{false};
  enum class Color { Auto, Always, Never } color{Color::Auto};
  // `transport_viz diff <before> <after>`: compare two saved --json documents
  // "" (observe), "diff", "whatif", "doctor", "check" or "advise"
  std::string command;
  // diff: the two documents, whatif: one, doctor, check and advise: one or none ('-' = stdin)
  std::vector<std::string> files;
  KeyMode key{KeyMode::Node};
  bool changes_only{false};
  std::string view;                 // "simple", "detailed" or "" (not given)
  bool wide{false};                 // never shorten the rows of the table
  size_t top{10};                   // doctor: error and warning entries shown; the rows
                                    // of the table are order.top
  std::string expect_file;          // check: the policy
  std::string enclave;              // --ros-args --enclave, which rcl reads itself
  fastdds_transport_viz::ExpectPolicy policy;   // ... read from it before anything is observed
  std::optional<fastdds_transport_viz::AdviceKind> kind;       // advise: only this kind, raw
  std::optional<fastdds_transport_viz::AdviceTarget> target;   // advise: the distro of the nodes
  std::vector<fastdds_transport_viz::Setting> settings;        // whatif
};

// The enclave of the tool, for a message.
std::string tool_enclave(const Options & o)
{
  const char * enclave = std::getenv("ROS_SECURITY_ENCLAVE_OVERRIDE");
  if (enclave != nullptr && *enclave != '\0') {return fastdds_transport_viz::printable(enclave);}
  return !o.enclave.empty() ? fastdds_transport_viz::printable(o.enclave) :
         "/, as ROS_SECURITY_ENCLAVE_OVERRIDE is not set";
}

/// diff and whatif: saved documents only, shown as a table with the changes marked.
bool changes_command(const Options & o)
{
  return o.command == "diff" || o.command == "whatif";
}

/// doctor and check: the exit status is a verdict, so a failure is 3 rather than 1 or 2;
/// advise: the same failures, the same status. All three take a document, and nothing partial
/// or unwritten counts as a result.
bool verdict_command(const Options & o)
{
  return o.command == "doctor" || o.command == "check" || o.command == "advise";
}

/// An option only the detailed view can follow.
bool detail_flag(const Options & o)
{
  return o.verbose || o.explain || o.locators || o.advise || o.group;
}

void usage()
{
  std::cout <<
    "Usage: transport_viz [options]\n"
    "       transport_viz diff <before.json> <after.json> [options]\n"
    "       transport_viz whatif <document.json> --set <setting> [options]\n"
    "       transport_viz doctor [<document.json>] [options]\n"
    "       transport_viz check --expect <policy.json> [<document.json>] [options]\n"
    "       transport_viz advise [<document.json>] [options]\n"
    "\n"
    "Show which Fast DDS transport each ROS 2 topic is communicated over and why.\n"
    "Run it in the same environment (env vars, XML profile, network/IPC namespace)\n"
    "as the nodes you want to observe.\n"
    "\n"
    "Options:\n"
    "  --domain <id>      DDS domain id (default: $ROS_DOMAIN_ID or 0)\n"
    "  --timeout <sec>    max time to wait for discovery (default: 6, 30 with\n"
    "                     --stats)\n"
    "  --quiet <sec>      stop early after this many seconds without discovery events\n"
    "                     (default: 1; a one-shot run never before 3.5 s, --watch has\n"
    "                     no such floor; with --stats also once every participant with\n"
    "                     statistics has been heard from and the traffic entries measured\n"
    "                     towards a discovered reader stop growing for max(--quiet, 3) s,\n"
    "                     never before 5 s;\n"
    "                     --watch --stats draws its first frame once discovery is quiet\n"
    "                     and 5 s have passed; a one-shot run waits up to 2 s more while\n"
    "                     a discovered participant has no endpoint)\n"
    "  --topic <regex>    only show topics whose (ROS) name matches the regex\n"
    "  --node <regex>     only show pairs where the writer or the reader belongs to a\n"
    "                     node whose full name matches the regex (that node's unpaired\n"
    "                     endpoints are kept too)\n"
    "  --problems         only show the pairs with an error or a warning, as doctor counts\n"
    "                     them\n"
    "  --transport <list> only show the pairs whose transport is one of the comma separated\n"
    "                     list: UDPv4, UDPv6, TCPv4, TCPv6, SHM, DATA_SHARING, NONE\n"
    "  --code <list>      only show the pairs that carry one of the comma separated reason\n"
    "                     codes (see --list-codes), and the topics without pairs that do.\n"
    "                     The three combine (a pair has to pass each one given) and apply\n"
    "                     to --json and --csv too. A topic counts the pairs shown and is\n"
    "                     dropped without one; a line at the foot of the table counts the\n"
    "                     pairs before and after\n"
    "  --sort <key>       order the rows by name (the default), transport (NONE first, then\n"
    "                     UDP, TCP, SHM, DATA_SHARING), latency (the slowest first), hz (the\n"
    "                     highest rate first), loss (the most lost packets first), bytes (the\n"
    "                     most bytes sent first) or severity (errors, then warnings). Rows\n"
    "                     without the value (nothing measured: no --stats) come last, equal\n"
    "                     rows stay by name; with --all, inside each kind of row. --watch\n"
    "                     orders every frame anew, by latency, hz, loss or bytes every\n"
    "                     third frame, the rows holding their places in between\n"
    "  --top <n>          show at most this many rows of the table, the rest counted. With\n"
    "                     --json and --csv the two order `topics` and keep its first <n>\n"
    "  --all              include services/actions and non-ROS DDS topics; a service or an\n"
    "                     action is one SERVICE / ACTION row per client-server pair, not\n"
    "                     its raw rq/ and rr/ topics; the parameter and type description\n"
    "                     services of a node that no client calls are folded into one row\n"
    "                     'SERVICE <node>/*'; rows of more than one kind are listed by\n"
    "                     kind under headings: topics, actions, services, non-ROS topics\n"
    "  --no-fold          do not fold the services of a node (see --all)\n"
    "  -v, --verbose      expand writer -> reader pairs under each topic (and do not fold\n"
    "                     the services of a node)\n"
    "  --explain          print a legend for every reason code used\n"
    "  --locators         add a line under each pair with the locator the tool selected\n"
    "                     and the locators that actually carried packets (implies -v;\n"
    "                     ignored with --json, which always carries them)\n"
    "  --advise           add a 'fix <code>: ...' line under each pair for its reason codes\n"
    "                     that have a remedy, and the remedy under each code of the legend\n"
    "                     (implies -v and --explain; ignored with --json, which always\n"
    "                     carries them as reason_code_remedies)\n"
    "  --group            with the pairs (implies -v): the pairs of a topic with the same\n"
    "                     member, transport, confidence, reason codes and hosts under one\n"
    "                     line that says them once, with the first 5 of them and\n"
    "                     '+N more'; a pair with a problem (an error, a warning, a '!'\n"
    "                     code; with --stats a loss, a resend, measured=none or no rate\n"
    "                     where another pair of the topic has one) stays on its own and\n"
    "                     comes first, then a pair with a mark\n"
    "                     (ignored with --json and --csv)\n"
    "  --group-all        --group, with every pair of a group listed\n"
    "  --summary          print the summary line on top of the table without a terminal too:\n"
    "                     the topics and pairs shown, the pairs of each transport, the error\n"
    "                     and warning codes in use (the numbers of doctor), the hosts and\n"
    "                     nodes, and where the colors are on a bar of the shares under it\n"
    "                     (default: only when stdout is a terminal, and a view without a\n"
    "                     topic has none; ignored with --json and --csv)\n"
    "  --no-summary       no summary line, on a terminal either (of the two options the\n"
    "                     last one given counts)\n"
    "  --matrix <axis>    host|node|process: instead of the table, a matrix of the pairs\n"
    "                     with a row per host, node or process that writes and a column per\n"
    "                     one that reads; a cell counts the pairs between the two by\n"
    "                     transport, 'SHM 120, NONE 2!', with a '!' where one of them has an\n"
    "                     error or a warning and with --stats the packets lost. A process is\n"
    "                     host(pid) with --stats, else its part of the GUID prefix. Nodes\n"
    "                     and processes: the 12 rows and columns with the most pairs, the\n"
    "                     others (two or more) counted under '+N more', where on a terminal\n"
    "                     the columns that do not fit go too (not with --wide). Not with\n"
    "                     --sort, --top, --view, -v, --explain, --locators, --advise,\n"
    "                     --group; ignored with --json and --csv\n"
    "  --matrix-all <axis>\n"
    "                     --matrix, with every row and column\n"
    "  --json             emit JSON (schema_version 1) instead of a table\n"
    "  --csv              emit CSV instead of a table: a header row, then one row per\n"
    "                     writer -> reader pair (RFC 4180 quoting, an empty cell where\n"
    "                     --json has null); with --watch the header comes once and every\n"
    "                     frame appends its rows, told apart by observed_at\n"
    "  --stats            also subscribe to the Fast DDS statistics topics and show the\n"
    "                     transport that actually carried packets; observed nodes must run\n"
    "                     with FASTDDS_STATISTICS=\"RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;"
    "HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;DATA_COUNT_TOPIC;"
    "RESENT_DATAS_TOPIC;HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;NACKFRAG_COUNT_TOPIC;"
    "GAP_COUNT_TOPIC\"\n"
    "  --color <mode>     auto|always|never: ANSI colors for transports and warnings\n"
    "                     (default: auto = only when stdout is a terminal; honours NO_COLOR)\n"
    "  --view <mode>      simple|detailed: simple says in words whether the pairs of a topic\n"
    "                     communicate and what is wrong; detailed has the types, rates and\n"
    "                     reason codes of every topic (default: $TRANSPORT_VIZ_VIEW, else\n"
    "                     simple; -v, --explain, --locators, --advise and --group mean\n"
    "                     detailed; ignored with --json and --csv)\n"
    "  --wide             on a terminal, the detailed table shows the transport and the\n"
    "                     problems only, shortened to its width; --wide prints the rows in\n"
    "                     full, as without a terminal (the host ids, the measured transport,\n"
    "                     the maximum latency and the 'codes:' line); --explain adds the\n"
    "                     reason codes; the simple view shortens TOPIC and wraps its problem\n"
    "                     lines (--watch still cuts lines at the edge)\n"
    "  --watch            keep observing and re-render every --interval seconds, marking\n"
    "                     added (+), changed (~) and removed (-) pairs; on a terminal, keys:\n"
    "                     q quit, p pause, d simple or detailed view, v pairs, e legend,\n"
    "                     a all (folded, unfolded, off), l locators, f fixes, / a topic\n"
    "                     regex (Enter applies, Esc cancels), w --problems on or off,\n"
    "                     s the next --sort key, arrows or j/k, PgUp/PgDn or b/Space,\n"
    "                     Home/End or g/G scroll, ? help; --matrix takes q, p, a, /, w,\n"
    "                     the scroll keys and ?. With --json, emits one compact document\n"
    "                     per line (JSON Lines) with a `changes` object\n"
    "  --interval <sec>   refresh period for --watch (default: 2)\n"
    "  --publish          with --watch: also publish every frame as the one-line document\n"
    "                     of --watch --json, a std_msgs/msg/String on\n"
    "                     /transport_viz/document (reliable, keep last 1), so that\n"
    "                     `ros2 bag record` has it next to the data; the table, --json or\n"
    "                     --csv on stdout stay as they are. The topic is the tool's own:\n"
    "                     it is in no document, with its readers\n"
    "  --list-codes       list all reason codes with descriptions and remedies and exit\n"
    "  -h, --help         this help\n"
    "\n"
    "diff compares two --json documents without observing anything (a JSON Lines file of\n"
    "--watch --json counts by its last document; '-' reads one of them from stdin). It\n"
    "prints the after document with the pairs that were added (+), changed (~) or removed\n"
    "(-) marked as in --watch, or with --json the after document plus a `changes` object.\n"
    "Exit status: 0 no changes, 1 changes, 2 error. Takes --json, --color, --wide, --view,\n"
    "--topic, --node, --all, --no-fold, -v, --explain, --locators, --advise, --group,\n"
    "--group-all, --summary, --no-summary, --sort, --top, --matrix, --matrix-all, and\n"
    "--problems, --transport and --code, which choose what is shown of the after document\n"
    "and of the removed pairs, not what is compared, and:\n"
    "  --key <mode>       node|guid: match the pairs of the two documents by (topic, writer\n"
    "                     node, reader node), which survives restarting the nodes (default;\n"
    "                     locator port numbers, renumbered by a restart, are ignored), or\n"
    "                     by their GUIDs as --watch does\n"
    "  --changes-only     only the topics with an added, changed or removed pair (with\n"
    "                     --json, `topics` is pruned the same way)\n"
    "\n"
    "whatif predicts what a setting would change in a saved --json document, without observing\n"
    "or changing anything: the decision rules run on the endpoints of the document as they\n"
    "are and with the setting, and the pairs that move are marked (~) as in diff. Measurements\n"
    "are left out. Exit status: 0 no pair moves, 1 a pair moves, 2 error. Takes --json,\n"
    "--color, --wide, --view, --topic, --node, --all, --no-fold, -v, --explain, --locators,\n"
    "--advise, --group, --group-all, --summary, --no-summary, --changes-only, --sort, --top,\n"
    "--matrix, --matrix-all, --problems, --transport and --code (the three choose what is\n"
    "shown of the prediction) and:\n"
    "  --set <setting>    KEY=VALUE[@topic=REGEX][@node=REGEX][@role=writer|reader], may be\n"
    "                     repeated (the last one wins); the selectors say which endpoints get\n"
    "                     it, all of the document by default. Settings:\n"
    "                     reliability=RELIABLE|BEST_EFFORT\n"
    "                     durability=VOLATILE|TRANSIENT_LOCAL|TRANSIENT|PERSISTENT\n"
    "                     datasharing=off\n"
    "                     builtin_transports=UDPv4 (per participant, so only @node=)\n"
    "\n"
    "doctor observes like the default command, or reads a saved --json document when one is\n"
    "given ('-' reads stdin; nothing is observed then), and prints a short report instead of\n"
    "the table: every reason / warning code in use, grouped by code with its pair and topic\n"
    "counts and its remedy, errors (the pair cannot communicate) first, then warnings (it\n"
    "communicates worse than it could, or the environment needs attention), then a count\n"
    "of the info codes. Exit status: 0 nothing or info only, 1 the worst is a warning, 2 an\n"
    "error, 3 a usage or runtime failure (an interrupted run too). Takes --domain,\n"
    "--timeout, --quiet, --stats (the four only when observing), --topic, --node, --all,\n"
    "--color, --json (a document of its own, doctor_version 1, with every problem whatever\n"
    "--top says) and:\n"
    "  --top <n>          show at most this many error and warning codes, the rest counted\n"
    "                     (default: 10)\n"
    "\n"
    "check evaluates a policy file against what it observes (as doctor does), or against a\n"
    "saved --json document when one is given ('-' reads stdin; nothing is observed then).\n"
    "A policy is {\"expect_version\": 1, \"rules\": [...]}; each rule selects pairs with\n"
    "`topic` and / or `node` (regexes, as --topic and --node) and asserts on every selected\n"
    "pair: `transport` (the allowed transports), `forbid_codes`, `max_latency_us`, `max_loss`\n"
    "(both need --stats), or `min_pairs` (the pairs that communicate, NONE not counted); a\n"
    "rule that selects no pair fails. Exit status: 0 every rule holds, 1 a violation, 3 a\n"
    "usage, policy or runtime failure (an interrupted run too). Takes --domain, --timeout,\n"
    "--quiet, --stats (the four only when observing), --topic, --node, --all, --color,\n"
    "--json (a document of its own, check_version 1) and:\n"
    "  --expect <file>    the policy file (required)\n"
    "\n"
    "advise turns the remedies of the codes it observes (as doctor does), or of a saved\n"
    "--json document when one is given ('-' reads stdin), into configuration to apply: XML\n"
    "profiles, environment variables, container options, commands and QoS code, each with the\n"
    "topics and nodes it is for and what else it changes. It changes nothing itself; read the\n"
    "note of an action before applying it. Exit status: 0 when it ran, whatever it found, 3 a\n"
    "usage or runtime failure (an interrupted run too). Takes --domain, --timeout, --quiet,\n"
    "--stats (the four only when observing), --topic, --node, --all, --color, --json (a\n"
    "document of its own, advise_version 1) and:\n"
    "  --kind <kind>      xml|env|container|command|code: print only the artifacts of this\n"
    "                     kind, as they go into a file or a shell; of several alternatives\n"
    "                     all but the first are commented out, and so is a line that needs a\n"
    "                     condition to hold. code mixes C++ and Python: for reading only\n"
    "  --target <distro>  humble|jazzy|kilted|lyrical|rolling: the ROS 2 distribution of the\n"
    "                     nodes (default: $ROS_DISTRO, else the one of this build)\n";
}

/// A DDS domain id, 0 to 232 (the highest one the RTPS port mapping has ports for).
bool valid_domain(const std::string & s)
{
  return !s.empty() && s.size() <= 3 && s.find_first_not_of("0123456789") == std::string::npos &&
         std::stoi(s) <= 232;
}

/// doctor, check and advise: the result counts only when it was written; false (after a
/// message) otherwise.
bool written(const Options & o)
{
  if (std::cout) {return true;}
  std::cerr << "transport_viz " << o.command << ": cannot write the output\n";
  return false;
}

bool parse(int argc, char ** argv, Options & o)
{
  auto need = [&](int & i, const char * flag) -> const char * {
      if (i + 1 >= argc) {
        std::cerr << flag << " requires a value\n";
        std::exit(verdict_command(o) ? 3 : 2);
      }
      return argv[++i];
    };
  int first = 1;
  if (argc > 1 && argv[1][0] != '-') {
    o.command = argv[1];
    if (!changes_command(o) && !verdict_command(o)) {
      std::cerr << "unknown command: " << o.command << "\n";
      usage();
      return false;
    }
    first = 2;
  }
  std::set<std::string> seen;   // flags given, for the ones a command does not take
  for (int i = first; i < argc; ++i) {
    std::string a = argv[i];
    if (a.size() > 1 && a[0] == '-') {seen.insert(a);}
    if ((changes_command(o) || verdict_command(o)) && (a == "-" || a[0] != '-')) {
      o.files.push_back(a);
      continue;
    }
    if (a == "--domain") {
      const std::string n = need(i, "--domain");
      if (verdict_command(o) && !valid_domain(n)) {
        std::cerr << "--domain expects an integer from 0 to 232\n";
        return false;
      }
      o.domain = std::atoi(n.c_str());
    } else if (a == "--timeout") {
      o.timeout = std::atof(need(i, "--timeout"));
    } else if (a == "--quiet") {o.quiet = std::atof(need(i, "--quiet"));} else if (a == "--topic") {
      o.topic_regex = need(i, "--topic");
    } else if (a == "--node") {
      o.node_regex = need(i, "--node");
    } else if (a == "--problems") {
      o.filter.problems = true;
    } else if (a == "--transport" || a == "--code") {
      const std::string list = need(i, a.c_str());
      if (verdict_command(o)) {continue;}   // refused below, whatever it says
      try {
        if (a == "--transport") {
          o.filter.transports = fastdds_transport_viz::parse_transport_list(list);
        } else {
          o.filter.codes = fastdds_transport_viz::parse_code_list(list);
        }
      } catch (const fastdds_transport_viz::PairFilterError & e) {
        std::cerr << e.what() << "\n";
        return false;
      }
    } else if (a == "--sort") {
      const std::string key = need(i, "--sort");
      if (verdict_command(o)) {continue;}   // refused below, whatever it says
      try {
        o.order.sort = fastdds_transport_viz::parse_sort_key(key);
      } catch (const fastdds_transport_viz::RowSortError & e) {
        std::cerr << e.what() << "\n";
        return false;
      }
    } else if (a == "--interval") {
      o.interval = std::atof(need(i, "--interval"));
    } else if (a == "--publish") {
      o.publish = true;
    } else if (a == "--view") {
      o.view = need(i, "--view");
      if (o.view != "simple" && o.view != "detailed") {
        std::cerr << "--view expects simple or detailed\n";
        return false;
      }
    } else if (a == "--color") {
      std::string m = need(i, "--color");
      if (m == "auto") {o.color = Options::Color::Auto;} else if (m == "always") {
        o.color = Options::Color::Always;
      } else if (m == "never") {o.color = Options::Color::Never;} else {
        std::cerr << "--color expects auto, always or never\n";
        return false;
      }
    } else if (a == "--wide") {
      o.wide = true;
    } else if (a == "--all") {
      o.all = true;
    } else if (a == "--no-fold") {
      o.no_fold = true;
    } else if (a == "-v" || a == "--verbose") {o.verbose = true;} else if (a == "--explain") {
      o.explain = true;
    } else if (a == "--locators") {
      o.locators = true;
      o.verbose = true;   // the line hangs under a pair row, which only -v prints
    } else if (a == "--group" || a == "--group-all") {
      o.group = true;
      o.group_all = o.group_all || a == "--group-all";
      o.verbose = true;   // a group is of pair rows
    } else if (a == "--summary") {
      o.summary = Options::Summary::Always;
    } else if (a == "--no-summary") {
      o.summary = Options::Summary::Never;
    } else if (a == "--matrix" || a == "--matrix-all") {
      const std::string axis = need(i, a.c_str());
      if (verdict_command(o)) {continue;}   // refused below, whatever it says
      o.matrix = fastdds_transport_viz::matrix_axis_from_string(axis);
      if (!o.matrix) {
        std::cerr << a << " expects host, node or process\n";
        return false;
      }
      o.matrix_all = o.matrix_all || a == "--matrix-all";
    } else if (a == "--advise") {
      o.advise = true;
      o.verbose = true;   // same: the fix lines hang under pair rows
      o.explain = true;   // and the legend carries the remedy of every code in use
    } else if (a == "--json") {
      o.json = true;
    } else if (a == "--csv") {
      o.csv = true;
    } else if (a == "--stats") {
      o.stats = true;
    } else if (a == "--watch") {
      o.watch = true;
    } else if (a == "--list-codes") {
      o.list_codes = true;
    } else if (a == "--key") {
      std::string m = need(i, "--key");
      if (m == "node") {o.key = KeyMode::Node;} else if (m == "guid") {
        o.key = KeyMode::Guid;
      } else {
        std::cerr << "--key expects node or guid\n";
        return false;
      }
    } else if (a == "--changes-only") {
      o.changes_only = true;
    } else if (a == "--set") {
      const std::string text = need(i, "--set");
      if (o.command != "whatif") {continue;}   // refused below, whatever it says
      try {
        o.settings.push_back(fastdds_transport_viz::parse_setting(text));
      } catch (const fastdds_transport_viz::WhatIfError & e) {
        std::cerr << "transport_viz whatif: " << e.what() << "\n";
        return false;
      }
    } else if (a == "--top") {
      const std::string n = need(i, "--top");
      if (n.empty() || n.find_first_not_of("0123456789") != std::string::npos ||
        n.size() > 9)
      {
        std::cerr << "--top expects a non-negative integer\n";
        return false;
      }
      o.top = static_cast<size_t>(std::stoul(n));
    } else if (a == "--kind") {
      const std::string k = need(i, "--kind");
      o.kind = fastdds_transport_viz::advice_kind_from_string(k);
      if (!o.kind) {
        std::cerr << "--kind expects xml, env, container, command or code\n";
        return false;
      }
    } else if (a == "--target") {
      const std::string t = need(i, "--target");
      o.target = fastdds_transport_viz::advice_target_from_string(t);
      if (!o.target) {
        std::cerr << "--target expects humble, jazzy, kilted, lyrical or rolling\n";
        return false;
      }
    } else if (a == "--expect") {
      if (!o.expect_file.empty()) {
        std::cerr << "--expect given more than once: check takes one policy\n";
        return false;
      }
      o.expect_file = need(i, "--expect");
    } else if (a == "-h" || a == "--help") {
      usage(); std::exit(0);
    } else if (a == "--ros-args") {
      bool ros = true;   // "--" ends the ROS arguments until the next --ros-args
      for (int j = i + 1; j < argc; ++j) {   // for a message, as rcl reads it (#651)
        const std::string flag = argv[j];
        if (flag == "--" || flag == "--ros-args") {
          ros = flag != "--";
        } else if (ros && j + 1 < argc && (flag == "--enclave" || flag == "-e")) {
          o.enclave = argv[++j];
        }
      }
      break;   // leave ROS args to rclcpp
    } else {
      std::cerr << "unknown option: " << a << "\n";
      usage();
      return false;
    }
  }
  for (const auto & [name, pattern] : {
      std::pair<const char *, const std::string *>{"--topic", &o.topic_regex},
      std::pair<const char *, const std::string *>{"--node", &o.node_regex}})
  {
    if (pattern->empty()) {continue;}
    try {
      std::regex{*pattern};
    } catch (const std::regex_error & e) {
      std::cerr << name << ": invalid regex '" << *pattern << "': " << e.what() << "\n";
      return false;
    }
  }
  if (o.json && o.csv) {
    std::cerr << "--json and --csv are exclusive: pick one output format\n";
    return false;
  }
  if (o.publish && !o.watch) {
    std::cerr << "--publish applies to --watch only: one document is gone before a recorder "
      "has found its topic\n";
    return false;
  }
  if (o.command == "diff") {
    if (o.files.size() != 2) {
      std::cerr << "diff needs two documents: transport_viz diff <before.json> <after.json>\n";
      return false;
    }
    if (o.files[0] == "-" && o.files[1] == "-") {
      std::cerr << "diff: only one of the two documents can come from stdin\n";
      return false;
    }
  } else if (seen.count("--key")) {
    std::cerr << "--key applies to 'transport_viz diff' only\n";
    return false;
  }
  if (o.command == "whatif") {
    if (o.files.size() != 1) {
      std::cerr << "whatif needs one document: transport_viz whatif <document.json> --set "
        "KEY=VALUE\n";
      return false;
    }
    if (o.settings.empty()) {
      std::cerr << "whatif needs at least one --set KEY=VALUE\n";
      return false;
    }
  } else if (seen.count("--set")) {
    std::cerr << "--set applies to 'transport_viz whatif' only\n";
    return false;
  }
  if (changes_command(o)) {
    for (const char * flag :
      {"--domain", "--timeout", "--quiet", "--interval", "--watch", "--list-codes"})
    {
      if (seen.count(flag)) {
        std::cerr << flag << " does not apply to " << o.command << ": "
                  << (o.command == "diff" ? "the documents were" : "the document was")
                  << " already observed\n";
        return false;
      }
    }
    if (o.csv) {
      std::cerr << "--csv does not apply to " << o.command
                << ": a CSV row has no place for the changes\n";
      return false;
    }
    if (o.command == "whatif" && seen.count("--stats")) {
      std::cerr << "--stats does not apply to whatif: a prediction has no measurements\n";
      return false;
    }
  } else if (seen.count("--changes-only")) {
    std::cerr << "--changes-only applies to 'transport_viz diff' and 'transport_viz whatif' "
      "only\n";
    return false;
  }
  if (o.command == "doctor") {
    for (const char * flag : {"--watch", "--interval", "--csv", "-v", "--verbose", "--explain",
        "--locators", "--advise", "--group", "--group-all", "--summary", "--no-summary",
        "--matrix", "--matrix-all", "--list-codes", "--wide", "--view", "--no-fold",
        "--problems", "--transport", "--code",
        "--sort"})
    {
      if (seen.count(flag)) {
        std::cerr << flag << " does not apply to doctor: it prints a report, not the table\n";
        return false;
      }
    }
    if (o.files.size() > 1) {
      std::cerr << "doctor takes at most one document: transport_viz doctor [<document.json>]\n";
      return false;
    }
  } else if (seen.count("--top") && !verdict_command(o)) {
    o.order.top = o.top;   // of the rows of the table (#283)
  }
  if (o.command == "check") {
    for (const char * flag : {"--watch", "--interval", "--csv", "-v", "--verbose", "--explain",
        "--locators", "--advise", "--group", "--group-all", "--summary", "--no-summary",
        "--matrix", "--matrix-all", "--list-codes", "--wide", "--view", "--no-fold",
        "--problems", "--transport", "--code",
        "--sort", "--top"})
    {
      if (seen.count(flag)) {
        std::cerr << flag << " does not apply to check: it prints the violations, not the table\n";
        return false;
      }
    }
    if (o.expect_file.empty()) {
      std::cerr << "check needs a policy: transport_viz check --expect <policy.json>\n";
      return false;
    }
    if (o.files.size() > 1) {
      std::cerr << "check takes at most one document: transport_viz check --expect "
        "<policy.json> [<document.json>]\n";
      return false;
    }
  } else if (seen.count("--expect")) {
    std::cerr << "--expect applies to 'transport_viz check' only\n";
    return false;
  }
  if (o.command == "advise") {
    for (const char * flag : {"--watch", "--interval", "--csv", "-v", "--verbose", "--explain",
        "--locators", "--advise", "--group", "--group-all", "--summary", "--no-summary",
        "--matrix", "--matrix-all", "--list-codes", "--wide", "--view", "--no-fold",
        "--problems", "--transport", "--code",
        "--sort", "--top"})
    {
      if (seen.count(flag)) {
        std::cerr << flag << " does not apply to advise: it prints the fixes, not the table\n";
        return false;
      }
    }
    if (o.json && o.kind) {
      std::cerr << "--json and --kind are exclusive: pick one output format\n";
      return false;
    }
    if (o.files.size() > 1) {
      std::cerr << "advise takes at most one document: transport_viz advise [<document.json>]\n";
      return false;
    }
  } else {
    for (const char * flag : {"--kind", "--target"}) {
      if (seen.count(flag)) {
        std::cerr << flag << " applies to 'transport_viz advise' only\n";
        return false;
      }
    }
  }
  if (verdict_command(o) && !o.files.empty()) {
    for (const char * flag : {"--domain", "--timeout", "--quiet", "--stats"}) {
      if (seen.count(flag)) {
        std::cerr << flag << " does not apply to " << o.command
                  << " on a document: it was already observed\n";
        return false;
      }
    }
  }
  if (o.matrix && !o.json && !o.csv) {
    for (const char * flag : {"--sort", "--top", "--view", "-v", "--verbose", "--explain",
        "--locators", "--advise", "--group", "--group-all"})
    {
      if (seen.count(flag)) {
        std::cerr << flag << " does not apply to --matrix: it is a view of its own, of the "
          "pairs counted and ordered by host, node or process\n";
        return false;
      }
    }
  }
  if (!o.json && !o.csv && o.view == "simple" && detail_flag(o)) {
    std::cerr << "--view simple cannot show -v, --explain, --locators, --advise or --group\n";
    return false;
  }
  return true;
}

/// FTV_PROFILE=1 (development only, docs/verification.md "Scale verification"): one JSON line
/// per phase on stderr, e.g. {"ftv_profile":"summarize","ms":12.3,"topics":512,"pairs":4870}.
class Profiler
{
public:
  using Clock = std::chrono::steady_clock;
  Profiler()
  {
    const char * env = std::getenv("FTV_PROFILE");
    enabled_ = env != nullptr && *env != '\0' && std::string(env) != "0";
  }
  bool enabled() const {return enabled_;}
  Clock::time_point now() const {return enabled_ ? Clock::now() : Clock::time_point{};}
  /// Emit `phase` timed from `since` (a now() of this profiler), with integer fields.
  void emit(
    const char * phase, Clock::time_point since,
    std::initializer_list<std::pair<const char *, uint64_t>> fields = {}) const
  {
    if (!enabled_) {return;}
    const double ms = std::chrono::duration<double, std::milli>(Clock::now() - since).count();
    std::ostringstream os;
    os << "{\"ftv_profile\":\"" << phase << "\",\"ms\":" << ms;
    for (const auto & [key, value] : fields) {
      os << ",\"" << key << "\":" << value;
    }
    os << "}\n";
    std::cerr << os.str() << std::flush;
  }

private:
  bool enabled_{false};
};

const Profiler & profiler()
{
  static const Profiler p;
  return p;
}

uint64_t line_count(const std::string & text)
{
  return static_cast<uint64_t>(std::count(text.begin(), text.end(), '\n'));
}

uint64_t count_pairs(const std::vector<fastdds_transport_viz::TopicSummary> & topics)
{
  uint64_t n = 0;
  for (const auto & t : topics) {
    n += t.pairs.size();
  }
  return n;
}

bool use_color(const Options & o)
{
  return o.color == Options::Color::Always ||
         (o.color == Options::Color::Auto && isatty(STDOUT_FILENO) &&
         std::getenv("NO_COLOR") == nullptr);
}

/// The summary line (#285): on a terminal, or where --summary asks for it.
bool show_summary(const Options & o)
{
  return o.summary == Options::Summary::Always ||
         (o.summary == Options::Summary::Auto && isatty(STDOUT_FILENO));
}

/// Columns of the terminal on stdout, 0 without one.
size_t terminal_columns()
{
  winsize ws{};
  return isatty(STDOUT_FILENO) && ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 ? ws.ws_col : 0;
}

/// Rows fitted to a terminal of `columns` (0 = no terminal), the lines of the simple view
/// wrapped at it, or at 80 without one; with --wide neither.
void set_width(RenderOptions & ropt, const Options & o, size_t columns)
{
  ropt.fit_width = o.wide ? 0 : columns;
  ropt.wrap_width = o.wide ? 0 : columns > 0 ? columns : 80;
}

/// --matrix (#285): the matrix instead of the table, all of it with --matrix-all.
void set_matrix(RenderOptions & ropt, const Options & o)
{
  ropt.matrix = o.matrix;
  ropt.matrix_max = o.matrix_all ? 0 : ropt.matrix_max;
}

/// Whether the table is the simple one (#299): an option that asks for details, --view,
/// $TRANSPORT_VIZ_VIEW, or simple. The variable is not read for an output without views.
bool simple_view(const Options & o)
{
  if (o.json || o.csv || verdict_command(o) || detail_flag(o) || o.matrix) {return false;}
  if (!o.view.empty()) {return o.view == "simple";}
  const char * env = std::getenv("TRANSPORT_VIZ_VIEW");
  const std::string value = env ? env : "";
  if (value == "detailed") {return false;}
  if (!value.empty() && value != "simple") {
    std::cerr << "transport_viz: TRANSPORT_VIZ_VIEW='" << value
              << "' is not simple or detailed; using simple\n";
  }
  return true;
}

/// The whole second of `ns` (since the Unix epoch, not negative), as observed_at writes it.
std::string iso8601(int64_t ns)
{
  const std::time_t t = static_cast<std::time_t>(ns / 1000000000);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&t));
  return buf;
}

/// Without --all, the topics the default view hides after summarize(): native-buffer companion
/// topics folded into their parents (collect() drops services and raw DDS topics earlier).
void apply_default_view(
  std::vector<fastdds_transport_viz::TopicSummary> & topics, const Options & o)
{
  if (o.all) {return;}
  topics.erase(
    std::remove_if(
      topics.begin(), topics.end(),
      [](const fastdds_transport_viz::TopicSummary & t) {
        return !fastdds_transport_viz::in_default_view(t);
      }),
    topics.end());
}

void apply_node_filter(std::vector<fastdds_transport_viz::TopicSummary> & topics, const Options & o)
{
  if (o.node_regex.empty()) {return;}
  const std::regex re(o.node_regex);
  fastdds_transport_viz::filter_by_node(
    topics, [&re](const fastdds_transport_viz::Endpoint & e) {
      return !e.node_name.empty() && std::regex_search(e.node_name, re);
    });
}

/// Textual IPv4 / IPv6 addresses of every interface of this host.
std::set<std::string> local_ip_addresses()
{
  std::set<std::string> out;
  struct ifaddrs * ifs = nullptr;
  if (::getifaddrs(&ifs) != 0) {return out;}
  for (auto * ifa = ifs; ifa != nullptr; ifa = ifa->ifa_next) {
    if (ifa->ifa_addr == nullptr) {continue;}
    char buf[INET6_ADDRSTRLEN] = {};
    if (ifa->ifa_addr->sa_family == AF_INET) {
      auto * sin = reinterpret_cast<struct sockaddr_in *>(ifa->ifa_addr);
      if (::inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf))) {out.insert(buf);}
    } else if (ifa->ifa_addr->sa_family == AF_INET6) {
      auto * sin6 = reinterpret_cast<struct sockaddr_in6 *>(ifa->ifa_addr);
      if (::inet_ntop(AF_INET6, &sin6->sin6_addr, buf, sizeof(buf))) {out.insert(buf);}
    }
  }
  ::freeifaddrs(ifs);
  return out;
}

// Fast DDS reads ROS_SUPER_CLIENT as "TRUE" / "true" / "1" (any case)
bool env_is_true(const char * value)
{
  std::string v(value);
  std::transform(v.begin(), v.end(), v.begin(), ::tolower);
  return v == "true" || v == "1";
}

// The servers of ROS_DISCOVERY_SERVER with their host names resolved the way Fast DDS does
// (getaddrinfo, first address of the locator's family); a name that does not resolve is
// kept as text (#86)
std::vector<fastdds_transport_viz::Locator> resolve_discovery_servers(
  std::vector<fastdds_transport_viz::Locator> servers)
{
  using fastdds_transport_viz::LocatorKind;
  for (auto & l : servers) {
    const bool v6 = l.kind == LocatorKind::UDPv6 || l.kind == LocatorKind::TCPv6;
    char probe[sizeof(struct in6_addr)];
    if (::inet_pton(v6 ? AF_INET6 : AF_INET, l.address.c_str(), probe) == 1) {continue;}
    struct addrinfo hints = {};
    hints.ai_family = v6 ? AF_INET6 : AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    struct addrinfo * res = nullptr;
    if (::getaddrinfo(l.address.c_str(), nullptr, &hints, &res) != 0 || res == nullptr) {
      continue;
    }
    char buf[INET6_ADDRSTRLEN] = {};
    if (res->ai_family == AF_INET) {
      auto * sin = reinterpret_cast<struct sockaddr_in *>(res->ai_addr);
      if (::inet_ntop(AF_INET, &sin->sin_addr, buf, sizeof(buf))) {l.address = buf;}
    } else if (res->ai_family == AF_INET6) {
      auto * sin6 = reinterpret_cast<struct sockaddr_in6 *>(res->ai_addr);
      if (::inet_ntop(AF_INET6, &sin6->sin6_addr, buf, sizeof(buf))) {l.address = buf;}
    }
    ::freeaddrinfo(res);
  }
  return servers;
}

// Participants of the tool itself: the rmw participant of our rclcpp node and the
// discovery/statistics participant. Matching endpoints by our node name misses the rmw
// participant where rclcpp creates no endpoint on it (Lyrical/Rolling with rosout and
// parameter services off), so ask the factory for every participant of this process.
std::set<std::string> own_participant_prefixes(int domain)
{
  std::set<std::string> prefixes;
  for (const auto * p : eprosima::fastdds::dds::DomainParticipantFactory::get_instance()->
    lookup_participants(static_cast<eprosima::fastdds::dds::DomainId_t>(domain)))
  {
    prefixes.insert(fastdds_transport_viz::prefix_to_string(p->guid().guidPrefix));
  }
  return prefixes;
}

// The same participants as own_participant_prefixes(), keyed as live_participants() keys them.
std::set<fastdds_transport_viz::ParticipantPrefix> own_participants(int domain)
{
  std::set<fastdds_transport_viz::ParticipantPrefix> own;
  for (const auto * p : eprosima::fastdds::dds::DomainParticipantFactory::get_instance()->
    lookup_participants(static_cast<eprosima::fastdds::dds::DomainId_t>(domain)))
  {
    fastdds_transport_viz::ParticipantPrefix prefix{};
    std::copy_n(std::begin(p->guid().guidPrefix.value), prefix.size(), prefix.begin());
    own.insert(prefix);
  }
  return own;
}

// Whether a one-shot quiet stop waits (#331, #405): an endpoint announced in a node's
// ros_discovery_info sample is not discovered yet (names is null when that topic could not be
// read), or a live participant other than the exempt ones has no endpoint discovered yet.
bool discovery_unsettled(
  const fastdds_transport_viz::DiscoveryObserver & observer,
  const fastdds_transport_viz::RosDiscoveryInfoObserver * names, int domain,
  std::set<std::string> & own_prefixes,
  const std::set<fastdds_transport_viz::ParticipantPrefix> & tool_participants)
{
  const auto live = observer.live_participants();
  const auto discovered = observer.snapshot();
  if (names) {
    if (own_prefixes.empty()) {own_prefixes = own_participant_prefixes(domain);}
    if (fastdds_transport_viz::announcements_pending(
        names->table().announced_by_participant(), live, discovered, own_prefixes))
    {
      return true;
    }
  }
  return fastdds_transport_viz::participants_without_endpoints(
    live, discovered, fastdds_transport_viz::endpoint_hold_exempt(
      observer.participant_data(), tool_participants)) > 0;
}

// Hand the observer the destinations every discovered reader receives on, and answer how many
// pairs could show a packet at all - both from the one snapshot passed in, so the two numbers
// never come from two different pictures. An RTPS_SENT instance only counts as a measured pair
// packet against these destinations (#179, #196), so with none set nothing counts and
// measured_instances reads 0. That is why every path that reads settle_status() or
// StatsObserver::snapshot() calls this first: before #200 the settle rule of a --quiet one-shot
// was the only caller, which left --quiet 0, --watch and --timeout below the settle floor
// counting nothing at all.
size_t refresh_reader_destinations(
  fastdds_transport_viz::StatsObserver & stats, const std::vector<Endpoint> & endpoints,
  const std::set<std::string> & own_prefixes)
{
  stats.set_reader_destinations(
    fastdds_transport_viz::reader_destinations(endpoints, own_prefixes));
  return fastdds_transport_viz::count_measurable_pairs(endpoints, own_prefixes);
}

Snapshot collect(
  fastdds_transport_viz::DiscoveryObserver & observer,
  fastdds_transport_viz::RosGraphResolver & resolver,
  fastdds_transport_viz::RosDiscoveryInfoObserver * names,
  fastdds_transport_viz::StatsObserver * stats,
  const Options & o, int domain, double observation_seconds, const std::string & stopped_on,
  fastdds_transport_viz::HostWindow & host_window,
  const std::optional<fastdds_transport_viz::ProfileLimits> & profile,
  double settled_at_s = -1.0)
{
  const auto & prof = profiler();
  const auto collect_start = prof.now();
  if (names != nullptr) {names->poll();}
  // The raw discovery snapshot is taken before the counters are drained (#200): the drain
  // judges its RTPS_SENT instances against the readers of this snapshot, so a frame - or a
  // one-shot whose wait never refreshed them - measures against the picture it prints.
  // #405: the live participants are read before the endpoints, so a participant discovered
  // in between is not counted as one without endpoints
  const auto live = observer.live_participants();
  std::vector<Endpoint> endpoints = observer.snapshot();
  std::set<std::string> own_prefixes = own_participant_prefixes(domain);
  fastdds_transport_viz::StatsData stats_data;
  if (stats != nullptr) {
    // #201: how many pairs could show a packet at all. 0 means every delivery in the system
    // is intra-process.
    const size_t measurable = refresh_reader_destinations(*stats, endpoints, own_prefixes);
    const auto t = prof.now();
    stats_data = stats->snapshot();
    prof.emit(
      "drain", t, {{"samples", stats_data.samples}, {"sample_lost", stats->samples_lost()},
        {"sample_lost_latency", stats->samples_lost_latency()},
        {"sample_lost_at_start", stats->samples_lost_at_start()},
        {"sample_rejected", stats->samples_rejected()},
        {"writers_incompatible_qos", stats->writers_incompatible_qos()},
        {"drain_errors", stats->drain_errors()}});
    stats_data.local_addresses = local_ip_addresses();
    stats_data.settled = settled_at_s >= 0.0;
    stats_data.settled_at_s = settled_at_s;
    stats_data.measurable_pairs = measurable;
  }
  auto t_resolve = prof.now();
  // The rmw graph only changes with the endpoints and the ros_discovery_info samples, so a
  // quiet graph is not queried again (#135).
  const bool refreshed = resolver.refresh_if_changed(
    observer.event_count() + (names != nullptr ? names->samples_taken() : 0),
    std::chrono::duration<double>(
      std::chrono::steady_clock::now() - observer.last_event()).count());
  prof.emit("resolve", t_resolve, {{"refreshed", static_cast<uint64_t>(refreshed)}});

  // Was discovery still running when the wait ended (#74 saw one-shot runs print a fraction
  // of a large system)? Judged on the raw snapshot, before any filter drops an endpoint the
  // nodes did announce.
  fastdds_transport_viz::DiscoveryStatus discovery =
    fastdds_transport_viz::discovery_completeness(
    names != nullptr ? names->table().announced_by_participant() :
    std::map<fastdds_transport_viz::ParticipantPrefix,
    std::vector<fastdds_transport_viz::EndpointGid>>{},
    live, endpoints);
  discovery.stopped_on = stopped_on;
  discovery.events = observer.event_count();
  // #405: a participant whose endpoints never arrived leaves its pairs out of the view, so
  // the observation is incomplete whatever the announcements say
  auto exempt = fastdds_transport_viz::endpoint_hold_exempt(
    observer.participant_data(), own_participants(domain));
  discovery.participants_without_endpoints =
    fastdds_transport_viz::participants_without_endpoints(live, endpoints, exempt);
  if (discovery.participants_without_endpoints > 0 && !observer.secured()) {
    exempt.merge(fastdds_transport_viz::unsecured_participants(observer.participant_data()));
    discovery.participants_need_security =
      fastdds_transport_viz::participants_without_endpoints(live, endpoints, exempt);
  }
  if (discovery.participants_without_endpoints > 0) {discovery.complete = false;}
  // how our own participants take part in discovery, from the environment Fast DDS reads
  // (rmw_fastrtps sets neither option itself) (#86)
  if (const char * ds = std::getenv("ROS_DISCOVERY_SERVER"); ds != nullptr && *ds != '\0') {
    discovery.discovery_server_env = ds;
    discovery.discovery_servers = resolve_discovery_servers(
      fastdds_transport_viz::parse_discovery_server_env(ds));
    const char * sc = std::getenv("ROS_SUPER_CLIENT");
    discovery.observer_protocol =
      sc != nullptr && env_is_true(sc) ? "SUPER_CLIENT" : "CLIENT";
  }
  if (const char * em = std::getenv("ROS2_EASY_MODE"); em != nullptr && *em != '\0') {
    discovery.easy_mode = em;
    discovery.observer_protocol = "SUPER_CLIENT";
  }
  // before any filter, so that a parent keeps its companions whatever --topic / --all drop
  fastdds_transport_viz::link_buffer_companions(endpoints);
  std::vector<Endpoint> kept;
  std::regex re;
  if (!o.topic_regex.empty()) {
    re = std::regex(o.topic_regex);
  }
  fastdds_transport_viz::ShmScanInput shm_in;   // SHM ports of every endpoint, filtered or not
  auto participant_data = observer.participant_data();
  const auto local_host = fastdds_transport_viz::resolve_hosts(
    endpoints, participant_data, own_prefixes, local_ip_addresses(), observer.local_host_id());
  std::set<std::string> other_host_prefixes;
  // the participants whose sockets the kernel counted drops on, filtered or not (#252)
  std::map<std::string, fastdds_transport_viz::HostParticipant> host_participants;
  // SHM ports per participant with our host id, from every endpoint (ros_discovery_info
  // is the only one announcing the 7000+ port on Jazzy and newer), and those announced by
  // an endpoint other than the ros_discovery_info reader: that reader's unique-flow port is
  // the first free 7000+ number of its IPC namespace in any domain, so a held lock of it
  // does not prove whose it is (#118)
  std::map<std::string, std::set<uint32_t>> shm_ports_by_participant;
  std::map<std::string, std::set<uint32_t>> shm_proof_ports_by_participant;
  // every discovered participant, before any view filter: the `participants` of the JSON
  std::map<std::string, fastdds_transport_viz::Participant> participants;
  std::map<std::string, std::set<uint32_t>> participant_ports;   // ... the tool's own included
  fastdds_transport_viz::DiscoveryLoadInputs discovery_inputs;   // #253
  // The lock files of the ports our participants listen on, including those no endpoint
  // announces (the discovery participant has none), so a node port that collides with
  // one of them in another IPC namespace is not taken for visible.
  if (const auto held = fastdds_transport_viz::held_port_locks()) {
    shm_in.own_ports = *held;
  }
  // Every live participant first, so the ones without endpoints (Discovery Servers) are in
  // the report too (#86); the endpoints below add what only they carry.
  for (const auto & kv : participant_data) {
    auto & participant = participants[kv.first];
    participant.guid_prefix = kv.first;
    participant.host_id = kv.second.host_id;
    participant.own = own_prefixes.count(kv.first) > 0;
    participant.discovery_protocol = kv.second.discovery_protocol;
    participant.name = kv.second.name;
    participant.vendor = kv.second.vendor;
    participant.metatraffic_locators = kv.second.metatraffic_locators;
    participant.metatraffic_multicast_locators = kv.second.metatraffic_multicast_locators;
    if (!participant.own) {
      auto & hp = host_participants[kv.first];
      hp.same_host = kv.second.host_id == local_host;
      hp.unicast = kv.second.metatraffic_locators;
    }
    // not counted among the other-host participants of the SHM verdict: that count is
    // about endpoints whose traffic SHM cannot carry, and a server has none
  }
  for (auto & e : endpoints) {
    e.node_name = fastdds_transport_viz::merge_node_name(
      resolver.node_for_guid(e.guid_bytes),
      names != nullptr ? names->node_for_guid(e.guid_bytes) : std::string());
    auto phys = stats_data.physical.find(e.participant_guid_prefix);
    if (phys != stats_data.physical.end()) {
      e.host_name = phys->second.host;
      e.process = phys->second.process;
    }
    if (e.is_writer && e.dds_topic.rfind("_fastdds_statistics_", 0) == 0) {
      // which statistics topics the participant publishes (DATA_COUNT is only sent on
      // change, so its mere presence matters)
      stats_data.statistics_writers.insert({e.participant_guid_prefix, e.dds_topic});
    }
    const bool ours = own_prefixes.count(e.participant_guid_prefix) > 0;
    auto & participant = participants[e.participant_guid_prefix];
    participant.guid_prefix = e.participant_guid_prefix;
    participant.host_id = e.host_id;
    participant.host_name = e.host_name;
    participant.own = ours;
    if (!participant.endpoints) {participant.endpoints.emplace();}
    ++(e.is_writer ? participant.endpoints->writers : participant.endpoints->readers);
    auto & user_locators = discovery_inputs.user_locators[e.participant_guid_prefix];
    for (const auto * list : {&e.unicast, &e.multicast}) {
      for (const auto & l : *list) {
        if (std::find(user_locators.begin(), user_locators.end(), l) == user_locators.end()) {
          user_locators.push_back(l);
        }
      }
    }
    for (const auto & l : e.unicast) {
      if (l.kind != fastdds_transport_viz::LocatorKind::SHM) {continue;}
      if (e.host_id == local_host) {
        participant_ports[e.participant_guid_prefix].insert(l.port);
      }
      if (ours) {
        shm_in.own_ports.insert(l.port);
      } else if (e.host_id == local_host) {
        shm_in.node_ports.insert(l.port);
        shm_ports_by_participant[e.participant_guid_prefix].insert(l.port);
        if (e.is_writer || e.dds_topic != "ros_discovery_info") {
          shm_proof_ports_by_participant[e.participant_guid_prefix].insert(l.port);
        }
      }
    }
    if (ours) {
      continue;
    }
    auto & hp = host_participants[e.participant_guid_prefix];
    hp.same_host = e.host_id == local_host;
    hp.unicast.insert(hp.unicast.end(), e.unicast.begin(), e.unicast.end());
    hp.ports_hidden = hp.ports_hidden || fastdds_transport_viz::udp_ports_hidden(e);
    if (!e.node_name.empty()) {hp.nodes.insert(e.node_name);}
    if (e.host_id != local_host) {other_host_prefixes.insert(e.participant_guid_prefix);}
    // --publish (#318): the topic of the documents is there because of the tool. Its writer
    // is on our own participant and went above; a recorder's reader stays out with it.
    if (!o.publish_topic.empty() && e.dds_topic == "rt" + o.publish_topic) {
      continue;
    }
    if (!o.all) {
      // Default view: ROS topics only. Services (rq/rr) and raw DDS topics need --all.
      if (e.ros_topic.empty() || e.dds_topic.rfind("rt/", 0) != 0) {
        continue;
      }
    }
    if (e.dds_topic == "ros_discovery_info" || e.dds_topic.rfind("_fastdds_", 0) == 0) {
      continue;
    }
    if (!o.topic_regex.empty()) {
      const std::string & name = e.ros_topic.empty() ? e.dds_topic : e.ros_topic;
      if (!std::regex_search(name, re)) {
        continue;
      }
    }
    kept.push_back(std::move(e));
  }

  Snapshot snap;
  snap.domain = domain;
  // one clock reading for both keys: observed_at is the whole second of observed_at_ns (#319)
  const int64_t now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
    std::chrono::system_clock::now().time_since_epoch()).count();
  snap.observed_at = iso8601(now_ns);
  snap.observed_at_ns = now_ns;
  snap.observation_seconds = observation_seconds;
  snap.local_host_id = local_host;
  snap.discovery = std::move(discovery);
  snap.endpoints = std::move(kept);
  for (auto & e : snap.endpoints) {
    e.on_tool_host = e.host_id == snap.local_host_id;
  }
  // What an unbounded type means for data-sharing is a rule of Fast DDS and rmw_fastrtps: the
  // endpoints of another DDS are left out (#251).
  static fastdds_transport_viz::TypeBoundsCache type_bounds;
  for (auto & e : snap.endpoints) {
    if (e.guid_bytes[0] != 0x01 || e.guid_bytes[1] != 0x0f) {continue;}
    auto bounds = type_bounds.lookup(e.ros_type, e.type_hash);
    e.type_bounded = bounds.bounded;
    e.type_unbounded_members = std::move(bounds.unbounded_members);
  }
  {
    // Shared memory of this environment; data-sharing files are attributed to the
    // discovered writers (histories) and readers (notification segments) by name.
    for (const auto & e : snap.endpoints) {
      auto & by_name = e.is_writer ? shm_in.datasharing_writers : shm_in.datasharing_readers;
      by_name[fastdds_transport_viz::datasharing_segment_name(e.guid_bytes)] = e.guid;
    }
    shm_in.other_host_participants = other_host_prefixes.size();
    if (profile && profile->shm_segment_bytes) {
      shm_in.profile_segment_bytes = *profile->shm_segment_bytes;
    }
    shm_in.proc_dir = "/proc";   // port locks whose name Fast DDS removed (#461)
    shm_in.self_pid = static_cast<int>(::getpid());
    std::map<uint32_t, size_t> participants_per_port;
    for (const auto & kv : shm_ports_by_participant) {
      for (uint32_t port : kv.second) {
        ++participants_per_port[port];
      }
    }
    for (const auto & kv : participants_per_port) {
      if (kv.second > 1) {shm_in.shared_ports.insert(kv.first);}   // #616
    }
    snap.shm = fastdds_transport_viz::scan_shm(fastdds_transport_viz::kDefaultShmDir, shm_in);
    for (auto & e : snap.endpoints) {
      auto it = snap.shm.datasharing_by_writer.find(e.guid);
      if (it != snap.shm.datasharing_by_writer.end()) {
        e.datasharing_history_available = true;
        e.datasharing_history_bytes = it->second;
      }
      if (snap.shm.listed && e.host_id == local_host &&
        e.qos.data_sharing != fastdds_transport_viz::DataSharingKind::Off)
      {
        // Fast DDS creates the segment with the endpoint whenever data-sharing is enabled
        // (ON or AUTO); decide() only looks at endpoints that announce it, and the JSON
        // reports `unprobed` for the rest so that `not-visible` means a missing segment (#163).
        const bool here = e.is_writer ? e.datasharing_history_available :
          snap.shm.datasharing_notification_readers.count(e.guid) > 0;
        e.datasharing_segment_visibility = here ?
          fastdds_transport_viz::ShmVisibility::Visible :
          fastdds_transport_viz::ShmVisibility::NotVisible;
      }
      auto ports = shm_ports_by_participant.find(e.participant_guid_prefix);
      if (ports != shm_ports_by_participant.end()) {
        e.participant_shm_ports = ports->second;
        for (uint32_t port : ports->second) {
          if (fastdds_transport_viz::shm_port_held_twice(
              snap.shm, e.participant_guid_prefix, port, ports->second))
          {
            e.participant_shm_ports_held_twice.insert(port);
          }
        }
        e.participant_shm_visibility = fastdds_transport_viz::participant_shm_visibility(
          ports->second, shm_proof_ports_by_participant[e.participant_guid_prefix], snap.shm,
          participants_per_port, e.participant_shm_ports_held_twice);
      }
    }
    // The same inputs per participant, for the report (#125). `announced_by` counts every
    // discovered participant, the tool's own included; the verdict above counts nodes only,
    // which never differs where it matters (a node port that is the tool's own is missing).
    std::map<uint32_t, size_t> announcing;
    for (const auto & kv : participant_ports) {
      for (uint32_t port : kv.second) {
        ++announcing[port];
      }
    }
    for (auto & kv : participants) {
      auto & p = kv.second;
      auto ports = participant_ports.find(p.guid_prefix);
      if (ports == participant_ports.end()) {continue;}
      const auto & proof = shm_proof_ports_by_participant[p.guid_prefix];
      for (uint32_t port : ports->second) {
        fastdds_transport_viz::Participant::ShmPort sp;
        sp.port = port;
        auto lock = snap.shm.port_locks.find(port);
        sp.lock = lock != snap.shm.port_locks.end() ? lock->second :
          p.own && snap.shm.listed ? fastdds_transport_viz::PortLock::Own :
          fastdds_transport_viz::PortLock::Unprobed;
        sp.announced_by = announcing[port];
        sp.proof = !p.own && proof.count(port) > 0;
        sp.held_twice = fastdds_transport_viz::shm_port_held_twice(
          snap.shm, p.guid_prefix, port, ports->second);
        p.shm_ports.push_back(sp);
      }
      if (!p.own) {
        std::set<uint32_t> held_twice;
        for (const auto & sp : p.shm_ports) {
          if (sp.held_twice) {held_twice.insert(sp.port);}
        }
        p.shm_visibility = fastdds_transport_viz::participant_shm_visibility(
          ports->second, proof, snap.shm, participants_per_port, held_twice);
      }
    }
    // A participant without endpoints (a Discovery Server) has no PHYSICAL_DATA of its
    // own; it takes the host name the other participants of its host id report, so it
    // lands in their column.
    std::map<fastdds_transport_viz::HostId, std::string> host_names;
    for (const auto & kv : participants) {
      if (!kv.second.host_name.empty()) {
        host_names.emplace(kv.second.host_id, kv.second.host_name);
      }
    }
    for (auto & kv : participants) {
      auto & p = kv.second;
      if (!p.endpoints) {p.endpoints.emplace();}
      if (p.host_name.empty()) {
        auto it = host_names.find(p.host_id);
        if (it != host_names.end()) {p.host_name = it->second;}
      }
      snap.participants.push_back(std::move(p));
    }
    fastdds_transport_viz::attribute_discovery_servers(
      snap.participants, !snap.discovery.easy_mode.empty());
  }
  {
    // Kernel counters of this network namespace since the window's baseline (#252).
    const auto end = fastdds_transport_viz::sample_host();
    const auto base = host_window.baseline(end);
    snap.host = fastdds_transport_viz::host_delta(base, end);
    std::vector<fastdds_transport_viz::HostParticipant> list;
    for (auto & kv : host_participants) {
      kv.second.guid_prefix = kv.first;
      list.push_back(std::move(kv.second));
    }
    fastdds_transport_viz::attribute_overflows(snap.host, base, end, list, local_ip_addresses());
    snap.host.profile = profile;
    // Whether an interface here carries the multicast SIMPLE discovery finds other hosts
    // by (#252); the environment and the profile are the tool's own, read as rmw_fastrtps of
    // this distribution reads them for a node started here.
    fastdds_transport_viz::MulticastHost multicast;
    multicast.interfaces = fastdds_transport_viz::local_interfaces;
    multicast.relies_on_multicast = fastdds_transport_viz::relies_on_multicast(
      snap.discovery.observer_protocol, [](const char * name) {
        const char * value = std::getenv(name);
        return std::string(value != nullptr ? value : "");
      }, FASTDDS_VERSION_MAJOR, FTV_FASTDDS_MINOR,
      fastdds_transport_viz::default_profile_finds_by_unicast());
    fastdds_transport_viz::set_multicast(snap.host, multicast);
    fastdds_transport_viz::set_host_warnings(snap.host);
    discovery_inputs.own_udp_ports = fastdds_transport_viz::own_udp_ports(end);
    discovery_inputs.spdp_port = observer.spdp_multicast_port();
    // The sockets here that are bound to a wireless interface (#253): unset when the kernel
    // does not say, and discovery-multicast-over-wifi is then not said either.
    fastdds_transport_viz::WirelessHost wireless;
    wireless.interfaces = fastdds_transport_viz::local_interfaces;
    wireless.wireless = [](const std::string & name) {
        return fastdds_transport_viz::is_wireless_interface(name);
      };
    discovery_inputs.wireless = fastdds_transport_viz::wireless_sockets(end, wireless);
  }
  snap.discovery_inputs = std::move(discovery_inputs);
  auto t = prof.now();
  snap.topics = fastdds_transport_viz::summarize(snap.endpoints);
  prof.emit(
    "summarize", t, {{"endpoints", snap.endpoints.size()}, {"topics", snap.topics.size()},
      {"pairs", count_pairs(snap.topics)}});
  apply_default_view(snap.topics, o);
  apply_node_filter(snap.topics, o);
  snap.stats = std::move(stats_data);
  t = prof.now();
  fastdds_transport_viz::apply_stats(snap.topics, snap.stats);
  fastdds_transport_viz::note_unmeasured_pairs(snap.topics, snap.stats);
  fastdds_transport_viz::apply_discovery_load(snap);
  if (snap.stats.enabled && snap.host.present) {
    // The IP fragments of the datagrams the writers here send (#252): only measured pairs
    // have a size, and only the kernel of this host fragments them.
    fastdds_transport_viz::FragmentationHost here;
    here.host_id = snap.local_host_id;
    here.local_addresses = snap.stats.local_addresses;
    here.route_mtu = fastdds_transport_viz::route_mtu;
    snap.host.fragmentation = fastdds_transport_viz::pair_fragmentation(snap.topics, here);
    fastdds_transport_viz::set_host_warnings(snap.host);
  }
  prof.emit(
    "apply_stats", t, {{"pairs_delivered", snap.stats.pairs_delivered},
      {"pairs_delivered_unmeasured", snap.stats.pairs_delivered_unmeasured},
      {"pairs_delivered_absent", snap.stats.pairs_delivered_absent}});
  prof.emit(
    "collect", collect_start, {{"endpoints", snap.endpoints.size()},
      {"topics", snap.topics.size()}, {"pairs", count_pairs(snap.topics)}});
  return snap;
}

/// With DDS Security, a participant that fails the authentication is not reported at all (#649).
void note_if_nobody_authenticated(
  fastdds_transport_viz::DiscoveryObserver & observer,
  const std::set<fastdds_transport_viz::ParticipantPrefix> & tool_participants)
{
  if (observer.secured() &&
    !fastdds_transport_viz::others_discovered(observer.live_participants(), tool_participants))
  {
    std::cerr << "note: DDS Security is on and no other participant was seen; the tool sees "
      "only those that authenticate with the same CA, not those without DDS Security\n";
  }
}

/// Unless ROS_SECURITY_STRATEGY is Enforce, rcl goes on without security when the enclave is not
/// in the keystore: the settings the warning asks for are there then (#649).
void note_if_enclave_missing(const Snapshot & snap, const Options & o)
{
  if (snap.discovery.participants_need_security > 0 && security_requested()) {
    std::cerr << "note: ROS_SECURITY_ENABLE=true, but the tool runs without security: its enclave ("
              << tool_enclave(o) << ") was not found in the keystore, and ROS_SECURITY_STRATEGY is "
      "not Enforce\n";
  }
}

/// #133: the wait ends on a window without discovery events, which a busy system produces
/// while its nodes are still announcing their endpoints. The table then looks normal but is
/// short of pairs, so say so in one line on stderr. Nothing is printed when the observation's
/// completeness could not be judged (no `ros_discovery_info` sample).
void warn_if_incomplete(const Snapshot & snap, const Options & o)
{
  const std::string line = fastdds_transport_viz::incomplete_discovery_warning(
    snap.discovery, o.quiet, o.timeout, o.stats);
  if (!line.empty()) {std::cerr << line << "\n";}
  note_if_enclave_missing(snap, o);
}

/// The same for a frame of --watch without a terminal. The first frame gets the line: later ones
/// fill the view in by themselves. That of secured participants comes once, on the first frame
/// that has them (#649).
void warn_of_frame(const Snapshot & snap, const Options & o, bool & first, bool & security_said)
{
  const std::string security = fastdds_transport_viz::need_security_warning(snap.discovery);
  if (first) {
    warn_if_incomplete(snap, o);
  } else if (!security_said && !security.empty()) {
    std::cerr << security << "\n";
    note_if_enclave_missing(snap, o);
  }
  first = false;
  security_said = security_said || !security.empty();
}

/// #134: statistics samples the tool never received are measurements that never come back, so
/// a one-shot run says on stderr how many it lost. `--watch` does not get this line: the count
/// only grows from frame to frame and the table's statistics footer already carries it.
void warn_if_statistics_lost(const Snapshot & snap)
{
  const std::string line = fastdds_transport_viz::statistics_loss_warning(snap.stats);
  if (!line.empty()) {std::cerr << line << "\n";}
  const std::string absent = fastdds_transport_viz::rtps_sent_absent_warning(snap.stats);
  if (!absent.empty()) {std::cerr << absent << "\n";}
}

/// Raw-mode keyboard input and alternate screen for --watch on a terminal.
class Terminal
{
public:
  explicit Terminal(bool enable)
  : enabled_(enable && isatty(STDIN_FILENO) && isatty(STDOUT_FILENO))
  {
    if (!enabled_) {return;}
    tcgetattr(STDIN_FILENO, &saved_);
    termios raw = saved_;
    // No line buffering, no echo, and no signal generation: Ctrl-C arrives as key 3 and
    // ends the loop like 'q' (an orderly shutdown instead of a signal racing with it).
    raw.c_lflag &= ~(ICANON | ECHO | ISIG);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSANOW, &raw);
    std::cout << "\033[?1049h\033[?25l" << std::flush;   // alternate screen, hide cursor
  }
  ~Terminal()
  {
    if (!enabled_) {return;}
    std::cout << "\033[?25h\033[?1049l" << std::flush;
    tcsetattr(STDIN_FILENO, TCSANOW, &saved_);
  }
  bool enabled() const {return enabled_;}

  /// Wait up to timeout_ms for a key; Key::None when there is none. The rest of an escape
  /// sequence is waited for once more, then what there is of it is Key::Other, and a lone ESC
  /// Key::Escape.
  fastdds_transport_viz::KeyEvent read_key(int timeout_ms)
  {
    if (!enabled_) {
      std::this_thread::sleep_for(std::chrono::milliseconds(timeout_ms));
      return {};
    }
    for (int waits = 0; waits < 2; ++waits) {
      size_t consumed = 0;
      const auto event = fastdds_transport_viz::parse_key(input_, consumed);
      if (consumed > 0) {
        input_.erase(0, consumed);
        return event;
      }
      pollfd fd{STDIN_FILENO, POLLIN, 0};
      char buf[256];
      ssize_t n = 0;
      if (poll(&fd, 1, timeout_ms) > 0) {n = read(STDIN_FILENO, buf, sizeof(buf));}
      if (n <= 0) {   // nothing more came: a lone ESC is Esc, the rest of a sequence none
        using fastdds_transport_viz::Key;
        const Key key = input_.empty() ? Key::None : input_ == "\033" ? Key::Escape : Key::Other;
        input_.clear();
        return {key};
      }
      input_.append(buf, static_cast<size_t>(n));
    }
    size_t consumed = 0;
    const auto event = fastdds_transport_viz::parse_key(input_, consumed);
    input_.erase(0, consumed);
    return event;
  }

  void size(size_t & rows, size_t & cols) const
  {
    winsize ws{};
    if (enabled_ && ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
      rows = ws.ws_row;
      cols = ws.ws_col;
    } else {
      rows = cols = 0;
    }
  }

  /// Paint a frame in place.
  void paint(const std::vector<std::string> & lines)
  {
    std::cout << fastdds_transport_viz::paint_sequence(lines) << std::flush;
  }

private:
  bool enabled_;
  termios saved_{};
  std::string input_;   // read, not yet taken as a key
};

/// The view options of a one-shot run applied to a loaded document: the default view keeps
/// ROS topics only (services, raw DDS topics and folded native-buffer companion topics need
/// --all, as when observing), then the --topic and --node filters.
void apply_view_filters(Snapshot & snap, const Options & o)
{
  std::regex topic_re;
  if (!o.topic_regex.empty()) {topic_re = std::regex(o.topic_regex);}
  snap.topics.erase(
    std::remove_if(
      snap.topics.begin(), snap.topics.end(),
      [&](const fastdds_transport_viz::TopicSummary & t) {
        if (!o.all && !fastdds_transport_viz::in_default_view(t)) {return true;}
        return !o.topic_regex.empty() && !std::regex_search(t.display_topic, topic_re);
      }),
    snap.topics.end());
  apply_node_filter(snap.topics, o);
}

/// --problems, --transport and --code (#283) on a snapshot about to be shown, after anything
/// was compared with it: the marks and the `changes` are of whole documents. The line of the
/// foot says how many pairs there were, unless there was nothing to hide.
void apply_pair_filter(Snapshot & snap, const Options & o, RenderOptions & ropt)
{
  ropt.filter_note.clear();
  if (!o.filter.active()) {return;}
  const auto count = fastdds_transport_viz::filter_pairs(snap.topics, o.filter);
  if (count.pairs + count.unpaired > 0) {
    ropt.filter_note = "filter: " + o.filter.text() + ": " + count.text();
  }
}

/// --sort and --top as a JSON or CSV document has them: the topics in order, then cut.
void order_topics(Snapshot & snap, const Options & o)
{
  if (o.order.sort) {fastdds_transport_viz::sort_topics(snap.topics, *o.order.sort);}
  if (o.order.top && snap.topics.size() > *o.order.top) {snap.topics.resize(*o.order.top);}
}

/// --sort and --top (#283) on a snapshot about to be shown, after the filters: the table
/// orders and counts its rows itself, the topics of a JSON or CSV document are ordered here.
/// Under --watch --json / --csv the snapshot cut here is the one ws.keep() stores. That is
/// fine: the changes of the next frame are computed by ws.diff() from the pair states of the
/// whole snapshot, taken before the cut, and the stored snapshot is only read for the rows of
/// removed pairs, which the table draws and a JSON or CSV document does not. For the table
/// the snapshot is left whole and the renderer cuts.
void apply_row_order(Snapshot & snap, const Options & o, RenderOptions & ropt)
{
  ropt.order = o.order;
  if (o.json || o.csv) {order_topics(snap, o);}
}

/// The line of --watch --json for a frame, whatever stdout shows (--publish, #318).
std::string watch_document(const Snapshot & snap, const Options & o, RenderOptions opt)
{
  opt.compact = true;
  if (o.json || o.csv || !o.order.active()) {   // apply_row_order() has ordered it
    return fastdds_transport_viz::render_json(snap, opt);
  }
  // the table sorts and cuts its rows itself and needs the snapshot whole
  Snapshot ordered = snap;
  order_topics(ordered, o);
  return fastdds_transport_viz::render_json(ordered, opt);
}

/// Read a saved --json document ('-' = stdin) for `transport_viz <verb>`; false (after a
/// message) when it cannot be read or parsed. A JSON Lines file counts by its last document.
bool load_document(const std::string & path, const char * verb, const char * use, Snapshot & out)
{
  size_t documents = 0;
  try {
    std::string text;
    if (path == "-") {
      text.assign(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
    } else {
      std::ifstream in(path, std::ios::binary);
      if (!in) {
        std::cerr << "transport_viz " << verb << ": cannot read " << path << ": "
                  << std::strerror(errno) << "\n";
        return false;
      }
      text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    out = fastdds_transport_viz::parse_json(text, &documents);
  } catch (const std::exception & e) {   // the read too: a directory opens and then throws
    // a parse error can quote the document
    std::cerr << "transport_viz " << verb << ": " << path << ": "
              << fastdds_transport_viz::printable(e.what()) << "\n";
    return false;
  }
  if (documents > 1) {
    std::cerr << "transport_viz " << verb << ": " << path << ": " << documents
              << " documents (JSON Lines), " << use << " the last one\n";
  }
  return true;
}

/// The warning a saved document with incomplete discovery gets: it is not in the document.
void warn_if_document_incomplete(
  const Snapshot & snap, const std::string & path, const char * verb)
{
  if (!snap.discovery.complete.has_value() || *snap.discovery.complete) {
    return;
  }
  const auto missing = snap.discovery.announced_not_discovered;
  const auto bare = snap.discovery.participants_without_endpoints;
  std::cerr << "warning: discovery was still in progress when "
            << (path == "-" ? std::string("the document on stdin") : path) << " was observed";
  if (missing > 0) {
    std::cerr << " (" << missing << " announced endpoint" << (missing == 1 ? " was" : "s were")
              << " not seen)";
  } else if (bare > 0) {
    std::cerr << " (" << bare << " participant" << (bare == 1 ? " had" : "s had")
              << " no endpoint discovered)";
  }
  std::cerr << "; pairs may be missing from the " << verb << "\n";
}

/// `transport_viz diff <before> <after>`: no participant, no RMW; exit 0 when the two
/// documents show the same pairs and transports, 1 when something changed, 2 on an error.
int run_diff(const Options & o)
{
  RenderOptions ropt;
  ropt.verbose = o.verbose;
  ropt.fold = !o.no_fold;
  ropt.explain = o.explain;
  ropt.locators = o.locators;
  ropt.group = o.group;
  ropt.group_max = o.group_all ? 0 : ropt.group_max;
  ropt.advise = o.advise;
  ropt.simple = simple_view(o);
  ropt.live = false;
  ropt.color = use_color(o);
  ropt.summary = show_summary(o);
  set_matrix(ropt, o);
  set_width(ropt, o, terminal_columns());

  Snapshot before, after;
  if (!load_document(o.files[0], "diff", "comparing", before) ||
    !load_document(o.files[1], "diff", "comparing", after))
  {
    return 2;
  }
  if (before.domain != after.domain) {
    std::cerr << "transport_viz diff: warning: the documents are from different domains ("
              << before.domain << " and " << after.domain << ")\n";
  }
  apply_view_filters(before, o);
  apply_view_filters(after, o);

  fastdds_transport_viz::Changes changes =
    fastdds_transport_viz::diff_snapshots(before, after, o.key);
  changes.before = fastdds_transport_viz::SnapshotRef{before.observed_at, before.domain};
  const bool differ = !changes.empty();
  after.has_changes = true;
  after.changes = changes;
  // a removed pair leaves its row when it passed the filter in the document it is from
  apply_pair_filter(before, o, ropt);
  apply_pair_filter(after, o, ropt);
  WatchDecorations deco = fastdds_transport_viz::decorations_for(changes, before, ropt);
  if (o.changes_only) {
    fastdds_transport_viz::keep_changed_topics(after, deco);
  }
  apply_row_order(after, o, ropt);
  if (o.json) {
    std::cout << fastdds_transport_viz::render_json(after, ropt) << std::flush;
  } else {
    ropt.watch = &deco;
    std::cout << fastdds_transport_viz::render_table(after, ropt) << std::flush;
  }
  return differ ? 1 : 0;
}

/// `transport_viz whatif <document> --set ...` (#250): no participant, no RMW; exit 0 when no
/// pair moves, 1 when one does, 2 on an error.
int run_whatif(const Options & o)
{
  namespace viz = fastdds_transport_viz;
  RenderOptions ropt;
  ropt.verbose = o.verbose;
  ropt.fold = !o.no_fold;
  ropt.explain = o.explain;
  ropt.locators = o.locators;
  ropt.group = o.group;
  ropt.group_max = o.group_all ? 0 : ropt.group_max;
  ropt.advise = o.advise;
  ropt.simple = simple_view(o);
  ropt.live = false;
  ropt.color = use_color(o);
  ropt.summary = show_summary(o);
  set_matrix(ropt, o);
  set_width(ropt, o, terminal_columns());

  const std::string & path = o.files[0];
  const std::string name = path == "-" ? "stdin" : path;
  Snapshot snap;
  if (!load_document(path, "whatif", "predicting from", snap)) {return 2;}
  viz::restore_decision_inputs(snap);
  const auto before = snap.endpoints;
  apply_view_filters(snap, o);
  std::string first;
  const size_t mismatches = viz::replay_mismatches(snap, first);
  std::vector<viz::SettingEffect> effects;
  try {
    effects = viz::what_if(snap, o.settings);
  } catch (const viz::WhatIfError & e) {   // it names endpoints of the document
    std::cerr << "transport_viz whatif: " << viz::printable(e.what()) << "\n";
    return 2;
  }
  warn_if_document_incomplete(snap, path, "prediction");
  if (mismatches > 0) {
    std::cerr << "warning: this version predicts " << mismatches << " pair"
              << (mismatches == 1 ? "" : "s") << " of " << name
              << " differently even without the setting (first: " << viz::printable(first)
              << "); the comparison is with its own prediction\n";
  }
  if (const size_t doubts = viz::hidden_locator_doubts(snap, before)) {
    std::cerr << "warning: " << doubts << " pair" << (doubts == 1 ? "" : "s")
              << " of one host predicted without a common transport may have UDPv4: in a "
      "document of Fast DDS < 2.10 (ROS 2 Humble) the UDPv4 locators of one side are hidden\n";
  }

  const auto count = [](size_t n, const char * what) {
      return std::to_string(n) + " " + what + (n == 1 ? "" : "s");
    };
  std::ostream & header = o.json ? std::cerr : std::cout;
  header << "what-if on " << name << " (observed " << viz::printable(snap.observed_at)
         << ", domain " << snap.domain << "): predicted, not observed\n";
  for (const auto & e : effects) {
    // e.text is the --set argument as the user gave it (as for the --watch title)
    header << "  " << e.text << ": " << count(e.endpoints, "endpoint") << " of "
           << count(e.participants, "participant") << "\n";
  }
  header << "measurements of the document are left out\n";

  const bool moves = !snap.changes.empty();
  apply_pair_filter(snap, o, ropt);
  WatchDecorations deco = viz::decorations_for(snap.changes, snap, ropt);
  if (o.changes_only) {
    viz::keep_changed_topics(snap, deco);
  }
  apply_row_order(snap, o, ropt);
  if (o.json) {
    std::cout << viz::render_json(snap, ropt) << std::flush;
  } else {
    ropt.watch = &deco;
    std::cout << "\n" << viz::render_table(snap, ropt) << std::flush;
  }
  return moves ? 1 : 0;
}

/// The advice on `snap`, observed or loaded without any view filter: what a filter hides can
/// still make an action harmful, so the filters apply after the facts are taken.
std::string advise(Snapshot & snap, const Options & o)
{
  namespace viz = fastdds_transport_viz;
  const viz::AdviceFacts facts = viz::advice_facts(snap);
  apply_view_filters(snap, o);
  const char * distro = std::getenv("ROS_DISTRO");
  const viz::AdviceTarget target = o.target ? *o.target : viz::default_advice_target(
    distro ? distro : "", FASTDDS_VERSION_MAJOR, FTV_FASTDDS_MINOR);
  const viz::Advice advice = viz::remedy_actions(snap, target, facts);
  if (!o.kind) {
    return o.json ? viz::render_advice_json(advice) : viz::render_advice(advice, use_color(o));
  }
  const std::string out = viz::render_advice_kind(advice, *o.kind);
  if (out.empty()) {
    std::cerr << "transport_viz advise: no " << viz::to_string(*o.kind)
              << " action for what was observed\n";
  }
  return out;
}

// Fast DDS logs its errors on stdout by default, in front of the table or the JSON (or the
// shell lines of advise --kind env). Every kind goes to stderr instead.
void log_to_stderr()
{
  using eprosima::fastdds::dds::Log;
  auto consumer = std::make_unique<eprosima::fastdds::dds::StdoutErrConsumer>();
  consumer->stderr_threshold(Log::Kind::Info);
  Log::ClearConsumers();
  Log::RegisterConsumer(std::move(consumer));
}

/// #405, #433: the least this run observes before it may stop on --quiet,
/// min_observation_seconds(), and the --timeout when none was given: kDefaultTimeoutSeconds,
/// 30 with --stats.
double observation_floor(Options & o)
{
  const double least = fastdds_transport_viz::min_observation_seconds(o.watch);
  if (o.timeout < 0) {
    o.timeout = o.stats ? 30.0 : fastdds_transport_viz::kDefaultTimeoutSeconds;
  }
  return least;
}

// set once rclcpp::init has returned, so a later !rclcpp::ok() means a signal shut it down
bool g_rclcpp_initialized = false;

// A name typed wrong shows an empty table, which looks like a quiet system (#600).
template<typename Snapshot>
void note_no_topic_match(const Snapshot & snap, const Options & o)
{
  if (!o.topic_regex.empty() && o.node_regex.empty() && snap.topics.empty()) {
    std::cerr << "note: no topic matches '" << o.topic_regex << "'"
              << (o.all ? "" : " (services, actions and raw DDS topics need --all)") << "\n";
  }
}

int observe(int argc, char ** argv, Options & o)
{
  if (o.list_codes) {
    for (const auto & c : fastdds_transport_viz::known_codes()) {
      std::cout << c << "\n    " << fastdds_transport_viz::explain(c) << "\n";
      if (auto r = fastdds_transport_viz::remedy(c)) {
        std::cout << "    fix: " << *r << "\n";
      }
    }
    return 0;
  }

  log_to_stderr();

  // The tool only makes sense on rmw_fastrtps_cpp: on another middleware the rclcpp node
  // (name resolution) would run elsewhere while the raw Fast DDS participant still sees
  // whatever Fast DDS nodes exist. Ask the RMW layer itself, before anything is created;
  // RMW_IMPLEMENTATION unset resolves to the distro's default. (An RMW that cannot be
  // loaded at all is normally stopped earlier, by rcl's load-time check; the nullptr
  // branch is kept for an rcl without it.)
  {
    const char * id = rmw_get_implementation_identifier();
    std::string load_error;
    if (id == nullptr) {
      load_error = rmw_get_error_string().str;
      rmw_reset_error();
    }
    const char * requested = std::getenv("RMW_IMPLEMENTATION");
    const auto rv = fastdds_transport_viz::rmw_verdict(
      id ? std::optional<std::string>(id) : std::nullopt, requested ? requested : "",
      load_error);
    if (rv.kind == fastdds_transport_viz::RmwVerdictKind::Reject) {
      std::cerr << "transport_viz: " << rv.message << "\n";
      return verdict_command(o) ? 3 : 1;
    }
  }

  // The tool is meant to run in the observed nodes' environment, which may carry
  // FASTDDS_STATISTICS. Fast DDS would then add statistics DataWriters to our own two
  // participants as well; on the discovery participant, which also hosts the statistics
  // readers, that deadlocks inside Fast DDS 2.14 (on_rtps_sent() -> statistics
  // DataWriter::write() while a reader sends its acknack). We never need statistics about
  // ourselves, so drop the variable before any participant is created.
  ::unsetenv("FASTDDS_STATISTICS");
  if (o.stats && !FTV_HAS_STATISTICS) {
    std::cerr << "warning: this Fast DDS was built without the statistics module (ROS 2 Humble's "
      "2.6 binary): the observed nodes cannot publish statistics and --stats measures nothing\n";
  }
  int domain = o.domain;
  if (domain < 0) {
    const char * env = std::getenv("ROS_DOMAIN_ID");
    domain = env ? std::atoi(env) : 0;
    if (verdict_command(o) && env && *env != '\0' && !valid_domain(env)) {
      std::cerr << "transport_viz " << o.command << ": ROS_DOMAIN_ID=" << env
                << " is not an integer from 0 to 232\n";
      return 3;
    }
  }

  rclcpp::InitOptions init_opts;
  init_opts.set_domain_id(static_cast<size_t>(domain));
  // Discovery Server: a plain CLIENT only learns about the endpoints it matches, so an
  // observer must be a SUPER_CLIENT (Fast DDS reads ROS_SUPER_CLIENT for both our
  // participants). An explicit ROS_SUPER_CLIENT is respected.
  if (const char * ds = std::getenv("ROS_DISCOVERY_SERVER"); ds != nullptr && *ds != '\0') {
    if (std::getenv("ROS_SUPER_CLIENT") == nullptr) {
      setenv("ROS_SUPER_CLIENT", "TRUE", 1);
      std::cerr << "ROS_DISCOVERY_SERVER is set: observing as SUPER_CLIENT "
        "(set ROS_SUPER_CLIENT to override)\n";
    }
  }
  // Easy Mode (Fast DDS 3.2+): the nodes are SUPER_CLIENTs of a Discovery Server that Fast
  // DDS spawns per host; our participants get the same treatment from the environment.
  const char * easy_mode = std::getenv("ROS2_EASY_MODE");
  const bool easy_mode_on = easy_mode != nullptr && *easy_mode != '\0';
  if (easy_mode_on) {
    std::cerr << "ROS2_EASY_MODE=" << easy_mode
              << ": observing through this host's Discovery Server (Easy Mode)\n";
  }
  if (const char * range = std::getenv("ROS_AUTOMATIC_DISCOVERY_RANGE");
    range != nullptr && std::string(range) == "OFF")
  {
    std::cerr << "warning: ROS_AUTOMATIC_DISCOVERY_RANGE=OFF disables discovery entirely "
      "(rmw_fastrtps allows a single participant); nothing can be observed in this mode\n";
  }
  fastdds_transport_viz::disable_intraprocess_delivery();
  rclcpp::init(argc, argv, init_opts);
  g_rclcpp_initialized = true;
  int rc = 0;
  {
    rclcpp::NodeOptions node_opts;
    node_opts.start_parameter_services(false)
    .start_parameter_event_publisher(false)
    .enable_rosout(false)
    .parameter_overrides({rclcpp::Parameter("start_type_description_service", false)});
    // In Easy Mode Fast DDS runs `fastdds discovery auto` for every participant it creates,
    // and that CLI reports on stdout ("The Fast DDS daemon is already running." ...), which
    // would corrupt --json: route stdout to stderr while the participants come up.
    StdoutToStderr cli_noise(easy_mode_on);
    auto node = std::make_shared<rclcpp::Node>(
      "_transport_viz_" + std::to_string(getpid()), node_opts);
    fastdds_transport_viz::RosGraphResolver resolver(node);
    fastdds_transport_viz::DiscoveryObserver observer = make_observer(domain, *node);
    const double min_observation = observation_floor(o);   // and --timeout (#405)
    // node names the rclcpp participant misses (a same-host node in another IPC namespace
    // sends its ros_discovery_info over SHM into its own /dev/shm)
    std::unique_ptr<fastdds_transport_viz::RosDiscoveryInfoObserver> names;
    try {
      names = std::make_unique<fastdds_transport_viz::RosDiscoveryInfoObserver>(
        observer.participant());
    } catch (const std::exception & e) {
      std::cerr << "warning: " << e.what() << "; node names come from the ROS graph only\n";
    }
    std::unique_ptr<fastdds_transport_viz::StatsObserver> stats;
    if (o.stats) {
      stats = std::make_unique<fastdds_transport_viz::StatsObserver>(observer.participant());
      stats->set_rate_window(o.watch);   // --watch: last kStatsRateWindowSeconds only
    }
    // --publish (#318): on the node, so on a participant own_participant_prefixes() names and
    // collect() leaves out. Reliable for a document of many fragments, keep last 1 and
    // volatile: a slow or late recorder gets the newest document, never a queue of old ones.
    rclcpp::Publisher<std_msgs::msg::String>::SharedPtr document_pub;
    if (o.publish) {
      document_pub = node->create_publisher<std_msgs::msg::String>(
        "/transport_viz/document", rclcpp::QoS(1));
      o.publish_topic = document_pub->get_topic_name();   // after a remap of --ros-args
    }
    cli_noise.restore();

    RenderOptions ropt;
    ropt.verbose = o.verbose;
    ropt.fold = !o.no_fold;
    ropt.explain = o.explain;
    ropt.locators = o.locators;
    ropt.group = o.group;
    ropt.group_max = o.group_all ? 0 : ropt.group_max;
    ropt.advise = o.advise;
    ropt.simple = simple_view(o);
    ropt.compact = o.json && o.watch;   // JSON Lines: one document per line
    ropt.color = use_color(o);
    ropt.summary = show_summary(o);
    set_matrix(ropt, o);

    const auto start = std::chrono::steady_clock::now();
    fastdds_transport_viz::HostWindow host_window;
    host_window.start(fastdds_transport_viz::sample_host());
    // the profile of the tool's own participant (#252): the nodes' may differ
    auto start_profile = fastdds_transport_viz::default_profile_limits();
    // ... and its whitelist entries no interface here has, read once with it: Fast DDS filters
    // a transport's whitelist once, when the transport is created
    if (start_profile && start_profile->whitelist_entries) {
      if (const auto interfaces = fastdds_transport_viz::local_interfaces()) {
        start_profile->whitelist_unknown = fastdds_transport_viz::unknown_whitelist_entries(
          fastdds_transport_viz::default_profile_whitelist(), *interfaces,
          FTV_WHITELIST_NAMES != 0);
      }
    }
    const auto profile = std::move(start_profile);
    double first_event_s = -1.0;
    std::string stopped_on = "timeout";
    double settled_at_s = -1.0;
    size_t measured_instances = 0;
    double measured_changed_s = 0.0;
    // #179: the settle rule counts instances towards discovered readers only; the set is
    // rebuilt when discovery delivered something since the last check, not every 50 ms
    uint64_t reader_destinations_event_count = 0;
    // #201: pairs whose two ends are in different processes, from the same snapshot. An
    // intra-process-only system (or one without readers) publishes no RTPS_SENT at all, and
    // waiting for one would burn --timeout on every run.
    size_t measurable_pairs = 0;
    std::set<std::string> own_prefixes;
    // #331, #405: whether an announcement is still to be read or a participant has no
    // endpoint yet, rechecked when discovery or a ros_discovery_info sample changed something
    // (the key of #135)
    uint64_t announcements_key = UINT64_MAX;
    bool announcements_unread = false;
    // #296: every participant of this process exists by now (the rclcpp node's, the observer's)
    const auto tool_participants = own_participants(domain);
    // Wait until --timeout, or until discovery has been quiet for --quiet
    // seconds (but never less than --quiet seconds in total).
    for (;; ) {
      // The statistics readers are drained by the observer's own thread (#141).
      if (names) {names->poll();}
      std::this_thread::sleep_for(50ms);
      auto now = std::chrono::steady_clock::now();
      double elapsed = std::chrono::duration<double>(now - start).count();
      if (first_event_s < 0 && observer.event_count() > 0) {first_event_s = elapsed;}
      double since_last = std::chrono::duration<double>(now - observer.last_event()).count();
      if (elapsed >= o.timeout) {break;}
      // Quiet only counts once something was discovered: on a busy host the first participant
      // announcement can take longer than --quiet, which printed an empty table (#74). For a
      // one-shot run the tool's own participants do not count: their events alone ended runs
      // with `topics: []` while the nodes were up (#296). --watch keeps the plain rule: its
      // next frame shows what the first one missed, and an empty domain still gets a frame.
      // #405, #433: a one-shot run not before min_observation, by when a participant whose
      // first exchange with the tool was missed has announced itself again.
      const bool quiet_now = o.quiet > 0 && elapsed >= std::max(o.quiet, min_observation) &&
        since_last >= o.quiet &&
        observer.event_count() > 0 &&
        (o.watch ||
        fastdds_transport_viz::others_discovered(observer.live_participants(), tool_participants));
      // #331: discovery can go quiet before the nodes' ros_discovery_info samples are read
      // (under load), and completeness could not be judged; #405: over a slow link a
      // participant can be discovered more than --quiet before its first endpoint. A one-shot
      // run waits for either up to kDiscoveryGraceSeconds past --quiet, counted from the last
      // discovery event, so the two holds do not add up. --watch keeps the plain rule (#177):
      // its next frame shows them.
      bool discovery_hold = false;
      if (quiet_now && !o.watch &&
        since_last < o.quiet + fastdds_transport_viz::kDiscoveryGraceSeconds)
      {
        const uint64_t key = observer.event_count() + (names ? names->samples_taken() : 0);
        if (key != announcements_key) {
          announcements_key = key;
          announcements_unread =
            discovery_unsettled(observer, names.get(), domain, own_prefixes, tool_participants);
        }
        discovery_hold = announcements_unread;
      }
      const bool one_shot_quiet = quiet_now && !discovery_hold;
      if (!o.stats && one_shot_quiet) {
        stopped_on = "quiet";
        break;
      }
      // --watch --stats: the first frame needs a counter window, not the settle rule below,
      // which is for one-shot output - every second it waits is a frame not drawn (#177).
      if (o.watch && quiet_now && fastdds_transport_viz::watch_ready(true, elapsed, o.stats)) {
        stopped_on = "quiet";
        break;
      }
      // With --stats quiet is not enough: the counters need a window, and the statistics
      // writers hand their transient-local history to a late-joining reader one at a time,
      // which at 20 processes takes about 20 s (#168). The run ends once every matched
      // RTPS_SENT writer has been heard from and the measured instances they hand over have
      // stopped growing for --quiet (at least kStatsMeasuredQuietSeconds), and --timeout is
      // the cap.
      if (o.stats && !o.watch && o.quiet > 0 &&
        elapsed >= fastdds_transport_viz::kStatsSettleMinSeconds)
      {
        if (observer.event_count() != reader_destinations_event_count) {
          reader_destinations_event_count = observer.event_count();
          if (own_prefixes.empty()) {own_prefixes = own_participant_prefixes(domain);}
          measurable_pairs =
            refresh_reader_destinations(*stats, observer.snapshot(), own_prefixes);
        }
        const auto settle = stats->settle_status();
        if (settle.measured_instances != measured_instances) {
          measured_instances = settle.measured_instances;
          measured_changed_s = elapsed;
        }
        if (one_shot_quiet && fastdds_transport_viz::stats_settled(
            true, elapsed, settle.announced, settle.heard, measurable_pairs,
            settle.measured_instances, elapsed - measured_changed_s,
            std::max(o.quiet, fastdds_transport_viz::kStatsMeasuredQuietSeconds)))
        {
          stopped_on = "settled";
          settled_at_s = elapsed;
          break;
        }
      }
      if (!rclcpp::ok()) {break;}
    }
    // #168: the cap was hit with RTPS_SENT writers still to hear from, which is the state the
    // settle rule was meant to end - say which, so a longer --timeout is an informed choice.
    if (o.stats && stopped_on == "timeout" && !o.watch) {
      // #179: ... or with every writer heard from and still no instance towards a reader.
      // Recomputed here rather than taken from the loop, which never runs below --timeout 5
      // (#201) nor at --quiet 0 (#200): with nothing measurable there is no RTPS_SENT entry
      // to miss, and with the destinations unset nothing would ever be measured.
      if (own_prefixes.empty()) {own_prefixes = own_participant_prefixes(domain);}
      const bool measurable =
        refresh_reader_destinations(*stats, observer.snapshot(), own_prefixes) > 0;
      const auto settle = stats->settle_status();
      const bool unmeasured =
        measurable && settle.announced > 0 && settle.measured_instances == 0;
      if (!settle.unheard.empty() || unmeasured) {
        std::cerr << "warning: --timeout " << o.timeout << " ended the run with ";
        if (!settle.unheard.empty()) {
          std::cerr << settle.unheard.size() << " of " << settle.announced
                    << " statistics RTPS_SENT writers not heard from";
          const size_t shown = std::min<size_t>(settle.unheard.size(), 5);
          for (size_t i = 0; i < shown; ++i) {
            std::cerr << (i == 0 ? ": " : ", ")
                      << fastdds_transport_viz::printable(settle.unheard[i]);
          }
          if (settle.unheard.size() > shown) {std::cerr << ", ...";}
        }
        if (!settle.unheard.empty() && unmeasured) {std::cerr << " and ";}
        if (unmeasured) {std::cerr << "no measured RTPS_SENT entry to a discovered reader";}
        std::cerr << "; their pairs may read (idle) - pass a longer --timeout\n";
      }
    }

    const auto & prof = profiler();
    if (prof.enabled()) {
      const auto own = observer.snapshot().size();
      // first_event_ms is polled every 50 ms (0: nothing discovered); last_event_ms is exact.
      const auto last_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        observer.last_event() - start).count();
      prof.emit(
        "discovery", start,
        {{"endpoints", own}, {"events", observer.event_count()},
          {"first_event_ms", static_cast<uint64_t>(std::max(first_event_s, 0.0) * 1000.0)},
          {"last_event_ms", static_cast<uint64_t>(std::max<int64_t>(last_ms, 0))}});
    }
    if (!o.watch) {
      double elapsed =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
      Options view = o;
      if (o.command == "advise") {   // needs the whole picture first, see advise()
        view.all = true;
        view.topic_regex.clear();
        view.node_regex.clear();
      }
      Snapshot snap = collect(
        observer, resolver, names.get(), stats.get(), view, domain, elapsed, stopped_on,
        host_window, profile, settled_at_s);
      snap.discovery.min_observation_seconds = min_observation;   // #405
      const auto t = prof.now();
      std::string out;
      if (verdict_command(o) && !rclcpp::ok()) {
        // a partial view is no verdict, whatever the rules or the report say about it
        std::cerr << "transport_viz " << o.command
                  << ": interrupted before the observation ended\n";
        rc = 3;
      } else if (o.command == "doctor") {
        const auto report = fastdds_transport_viz::doctor_report(snap, o.stats);
        out = o.json ? fastdds_transport_viz::render_doctor_json(report) :
          fastdds_transport_viz::render_doctor(report, o.top, ropt.color);
        rc = report.exit_code();
      } else if (o.command == "advise") {
        out = advise(snap, o);
      } else if (o.command == "check") {
        const auto report = fastdds_transport_viz::check_expect(o.policy, snap);
        out = o.json ? fastdds_transport_viz::render_check_json(report) :
          fastdds_transport_viz::render_check(report, ropt.color);
        rc = report.exit_code();
      } else {
        note_no_topic_match(snap, o);
        apply_pair_filter(snap, o, ropt);
        apply_row_order(snap, o, ropt);
        set_width(ropt, o, terminal_columns());   // of now, not of the start
        out = o.json ? fastdds_transport_viz::render_json(snap, ropt) :
          o.csv ? fastdds_transport_viz::render_csv(snap, ropt) :
          fastdds_transport_viz::render_table(snap, ropt);
      }
      prof.emit("render", t, {{"bytes", out.size()}, {"lines", line_count(out)}});
      std::cout << out << std::flush;
      if (verdict_command(o) && !written(o)) {rc = 3;}
      warn_if_incomplete(snap, o);   // after the table: the last line stays in sight
      warn_if_statistics_lost(snap);
      note_if_nobody_authenticated(observer, tool_participants);
    } else {
      Terminal term(!o.json && !o.csv);
      fastdds_transport_viz::WatchState ws;
      bool first_frame = true;
      bool security_said = false;
      bool paused = false;
      bool quit = false;
      bool force = true;
      bool unfolded_by_key = false;   // the a key's third state; a --no-fold given stays (#286)
      // the last frame, for a repaint that observes nothing: a scroll key, `?`, a resize
      std::string title;
      fastdds_transport_viz::TableParts parts;
      fastdds_transport_viz::Viewport view;
      view.matrix = ropt.matrix.has_value();
      size_t rows = 0, cols = 0;
      // `/` (#283): the regex being typed on the key line, and why Enter did not take it
      std::optional<std::string> typing;
      std::string typing_error;
      // `s` (#283): a measured key holds the order of the rows for some frames
      fastdds_transport_viz::SortHold hold;
      std::vector<std::string> held_rows;
      const auto repaint = [&]() {
          const std::string keys = typing ?
            fastdds_transport_viz::prompt_line(*typing, typing_error, cols) :
            fastdds_transport_viz::key_line(paused, ropt.matrix.has_value(), ropt.simple, cols);
          term.paint(
            fastdds_transport_viz::compose(title, parts, keys, view, rows, cols));
        };
      auto next_frame = std::chrono::steady_clock::now();
      while (rclcpp::ok() && !quit) {
        if (force || (!paused && std::chrono::steady_clock::now() >= next_frame)) {
          const bool forced = force;   // by a key, not by the interval
          force = false;
          const auto frame_start = prof.now();
          next_frame = std::chrono::steady_clock::now() +
            std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::duration<double>(o.interval));
          double elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
          Snapshot snap = collect(
            observer, resolver, names.get(), stats.get(), o, domain, elapsed, stopped_on,
            host_window, profile);
          ropt.verbose = o.verbose;
          ropt.fold = !o.no_fold && !unfolded_by_key;
          ropt.explain = o.explain;
          ropt.locators = o.locators;
          ropt.group = o.group;
          ropt.group_max = o.group_all ? 0 : ropt.group_max;
          ropt.advise = o.advise;
          // Ctrl-C during a slow collect: leave without painting a frame nobody waits for
          if (!rclcpp::ok()) {break;}
          auto t = prof.now();
          ws.diff(snap, ropt);
          // after the comparison: the frame that is kept is the one shown, so a pair that
          // goes away leaves its '-' row only when it was in sight
          apply_pair_filter(snap, o, ropt);
          apply_row_order(snap, o, ropt);
          prof.emit("update", t);
          t = prof.now();
          // the line of --watch --json, whatever stdout shows
          std::string document;
          if (o.json || document_pub) {document = watch_document(snap, o, ropt);}
          if (document_pub) {
            std_msgs::msg::String msg;
            if (o.json) {msg.data = document;} else {msg.data = std::move(document);}
            msg.data.pop_back();   // the newline of the line
            document_pub->publish(msg);
          }
          if (o.json || o.csv) {
            const std::string out = o.json ? document :
              fastdds_transport_viz::render_csv(snap, ropt);
            ropt.csv_no_header = true;   // the header row once, then rows only
            prof.emit("render", t, {{"bytes", out.size()}, {"lines", line_count(out)}});
            std::cout << out << std::flush;
          } else {
            term.size(rows, cols);
            ropt.max_width = cols;
            set_width(ropt, o, cols);
            ropt.watch = &ws.deco;
            ropt.hint = !term.enabled();   // the key line says it
            // the order of an earlier frame, or none on a frame that sorts: that one's rows
            // are taken from the table once it is built
            const bool resort = hold.resort(o.order.sort, forced);
            ropt.held_rows = resort ? std::vector<std::string>{} : held_rows;
            // -v unfolds the services of a node as --no-fold does, the simple view has no -v
            const bool unfolded = !ropt.fold || (o.verbose && !ropt.simple);
            const char * all_title = !o.all ? "" : unfolded ? "  [all, unfolded]" : "  [all]";
            // the view, where a terminal has keys to change it; --matrix has its own
            std::string view_title = !term.enabled() || ropt.simple ? "" : "  [detailed]";
            if (term.enabled() && ropt.matrix) {
              view_title = "  [matrix " + fastdds_transport_viz::to_string(*ropt.matrix) + "]";
            }
            std::ostringstream header;
            header << "transport_viz  domain " << domain << "  " << snap.observed_at
                   << "  refresh " << o.interval << "s" << (paused ? "  [PAUSED]" : "")
                   << all_title << view_title;
            if (!o.topic_regex.empty()) {
              header << "  [topic: " << o.topic_regex << "]";   // the user's own argument
            }
            if (!o.node_regex.empty()) {
              header << "  [node: " << o.node_regex << "]";
            }
            if (o.filter.active()) {
              header << "  [" << o.filter.text() << "]";
            }
            if (o.order.active()) {
              header << "  [" << o.order.text() << "]";
            }
            title = header.str();
            parts = fastdds_transport_viz::render_table_parts(snap, ropt);
            if (resort) {
              held_rows = o.order.sort && fastdds_transport_viz::measured_key(*o.order.sort) ?
                parts.row_keys : std::vector<std::string>{};
            }
            const auto text = [&]() {
                return fastdds_transport_viz::truncate_visible(title, cols) + "\n\n" +
                       parts.text();
              };
            if (prof.enabled()) {
              const std::string frame = text();
              prof.emit("render", t, {{"bytes", frame.size()}, {"lines", line_count(frame)}});
            }
            if (term.enabled()) {
              fastdds_transport_viz::reanchor(view, parts, rows);
              repaint();
            } else {
              std::cout << text() << "\n" << std::flush;
            }
          }
          prof.emit("frame", frame_start, {{"pairs", count_pairs(snap.topics)}});
          // Not on a terminal: the line would scroll the view away, and on an alternate screen
          // the next repaint would overwrite it, so it is left to the JSON `discovery` there.
          if (!term.enabled()) {warn_of_frame(snap, o, first_frame, security_said);}
          ws.keep(std::move(snap));
        }
        if (term.enabled()) {
          // A resize: the last frame again in the new size. The 50 ms of read_key are soon
          // enough, so no SIGWINCH handler.
          size_t now_rows = 0, now_cols = 0;
          term.size(now_rows, now_cols);
          if (now_rows != rows || now_cols != cols) {
            rows = now_rows;
            cols = now_cols;
            ropt.max_width = cols;
            set_width(ropt, o, cols);
            parts = fastdds_transport_viz::render_table_parts(ws.last_snapshot, ropt);
            fastdds_transport_viz::reanchor(view, parts, rows);
            repaint();
          }
        }
        const auto event = term.read_key(50);
        if (event.key == fastdds_transport_viz::Key::None) {continue;}
        const bool is_char = event.key == fastdds_transport_viz::Key::Char;
        if (view.help && !(is_char && event.ch == 3)) {   // any key closes it, Ctrl-C quits
          view.help = false;
          repaint();
          continue;
        }
        if (typing && !(is_char && event.ch == 3)) {   // the line of `/`, Ctrl-C quits
          const auto edit = fastdds_transport_viz::edit_line(*typing, event);
          typing_error.clear();
          if (edit == fastdds_transport_viz::Edit::Apply) {
            try {
              std::regex{*typing};
              o.topic_regex = *typing;   // empty: every topic
              typing.reset();
              // --topic chooses in collect(), before the comparison: the frame after it
              // compares with nothing, so the topics it hid or shows again are no '-' or '+'
              ws = fastdds_transport_viz::WatchState{};
              hold.restart();   // other rows: sort them on this frame (#366)
              force = true;
            } catch (const std::regex_error &) {
              typing_error = "not a regex, Esc cancels";
            }
          } else if (edit == fastdds_transport_viz::Edit::Cancel) {
            typing.reset();
          }
          repaint();
          continue;
        }
        if (fastdds_transport_viz::scroll(view, event, parts, rows)) {
          repaint();
          continue;
        }
        if (!is_char) {continue;}
        const auto detail = [&]() {
            ropt.simple = false;
            force = true;
          };
        // the matrix has no view to change, no pairs to open and no order of rows
        if (ropt.matrix && std::string("dDvVeElLfFsS").find(event.ch) != std::string::npos) {
          continue;
        }
        switch (event.ch) {
          case '?': view.help = true; repaint(); break;
          case '/': typing = o.topic_regex; typing_error.clear(); repaint(); break;
          case 'w': case 'W':
            o.filter.problems = !o.filter.problems;
            hold.restart();   // other rows: sort them on this frame (#366)
            force = true;
            break;
          case 's': case 'S':
            o.order.sort = fastdds_transport_viz::next_sort_key(o.order.sort);
            hold.restart();
            force = true;
            break;
          case 'q': case 'Q': case 3: quit = true; break;     // 3 = Ctrl-C in raw mode
          case 'p': case 'P': paused = !paused; force = true; break;
          case 'd': case 'D': ropt.simple = !ropt.simple; force = true; break;
          // in the simple view a detail key leaves it, with that detail on
          case 'v': case 'V': o.verbose = ropt.simple || !o.verbose; detail(); break;
          case 'e': case 'E': o.explain = ropt.simple || !o.explain; detail(); break;
          case 'a': case 'A':
            // off, all, all unfolded (#286); the last is skipped where the rows are unfolded
            // anyway: after --no-fold, or with -v in the detailed view
            if (!o.all || unfolded_by_key || o.no_fold || (o.verbose && !ropt.simple)) {
              // --all chooses in collect() as --topic does: the frame after it compares with
              // nothing, so the services it hides or shows are no '-' or '+' (#366)
              o.all = !o.all;
              unfolded_by_key = false;
              ws = fastdds_transport_viz::WatchState{};
            } else {
              unfolded_by_key = true;
            }
            hold.restart();   // other rows: sort them on this frame (#366)
            force = true;
            break;
          case 'l': case 'L':
            o.locators = ropt.simple || !o.locators;
            if (o.locators) {o.verbose = true;}
            detail();
            break;
          case 'f': case 'F':
            o.advise = ropt.simple || !o.advise;
            if (o.advise) {o.verbose = true; o.explain = true;}
            detail();
            break;
          default: break;
        }
      }
    }
    // The output is complete and the terminal is restored: a SIGSEGV of the participants'
    // teardown below ends the process with this status instead (#559).
    end_on_teardown_segv(rc, observer.secured());
  }
  rclcpp::shutdown();
  return rc;
}

/// `transport_viz check --expect <policy> [<document>]`: the policy is read first, so a bad
/// one fails before anything is observed; with a document nothing is (no participant, no
/// RMW), the view filters apply to it as in diff.
int run_check(int argc, char ** argv, Options & o)
{
  std::ifstream in(o.expect_file, std::ios::binary);
  if (!in) {
    std::cerr << "transport_viz check: cannot read " << o.expect_file << ": "
              << std::strerror(errno) << "\n";
    return 3;
  }
  try {
    o.policy = fastdds_transport_viz::parse_expect(
      std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
  } catch (const std::exception & e) {   // ExpectError, or the read (a directory)
    std::cerr << "transport_viz check: " << o.expect_file << ": "
              << fastdds_transport_viz::printable(e.what()) << "\n";
    return 3;
  }
  if (o.files.empty()) {
    return observe(argc, argv, o);
  }
  Snapshot snap;
  if (!load_document(o.files[0], "check", "checking", snap)) {
    return 3;
  }
  warn_if_document_incomplete(snap, o.files[0], "check");
  apply_view_filters(snap, o);
  const auto report = fastdds_transport_viz::check_expect(o.policy, snap);
  if (o.json) {
    std::cout << fastdds_transport_viz::render_check_json(report) << std::flush;
  } else {
    std::cout << fastdds_transport_viz::render_check(report, use_color(o)) << std::flush;
  }
  return written(o) ? report.exit_code() : 3;
}

/// `transport_viz doctor [<document>]`: with a document nothing is observed, as in check.
int run_doctor(int argc, char ** argv, Options & o)
{
  if (o.files.empty()) {
    return observe(argc, argv, o);
  }
  Snapshot snap;
  if (!load_document(o.files[0], "doctor", "reporting on", snap)) {
    return 3;
  }
  warn_if_document_incomplete(snap, o.files[0], "report");
  apply_view_filters(snap, o);
  const auto report = fastdds_transport_viz::doctor_report(snap, snap.stats.enabled);
  if (o.json) {
    std::cout << fastdds_transport_viz::render_doctor_json(report) << std::flush;
  } else {
    std::cout << fastdds_transport_viz::render_doctor(report, o.top, use_color(o)) << std::flush;
  }
  return written(o) ? report.exit_code() : 3;
}

/// `transport_viz advise [<document>]`: with a document nothing is observed, as in check.
int run_advise(int argc, char ** argv, Options & o)
{
  if (o.files.empty()) {
    return observe(argc, argv, o);
  }
  Snapshot snap;
  if (!load_document(o.files[0], "advise", "advising on", snap)) {
    return 3;
  }
  warn_if_document_incomplete(snap, o.files[0], "advise");
  std::cout << advise(snap, o) << std::flush;
  return written(o) ? 0 : 3;
}

}  // namespace

int main(int argc, char ** argv)
{
  Options o;
  if (!parse(argc, argv, o)) {
    return verdict_command(o) ? 3 : 2;
  }
  if (o.command == "diff") {
    return run_diff(o);
  }
  if (o.command == "whatif") {
    return run_whatif(o);
  }
  // the exit status of doctor and check is their verdict, so a failure has to say itself apart;
  // advise follows them
  const bool verdict = verdict_command(o);
  const std::string name = verdict ? "transport_viz " + o.command : "transport_viz";
  const int failure = verdict ? 3 : 1;
  try {
    return !verdict ? observe(argc, argv, o) : o.command == "check" ? run_check(argc, argv, o) :
           o.command == "advise" ? run_advise(argc, argv, o) : run_doctor(argc, argv, o);
  } catch (const std::exception & e) {
    if (g_rclcpp_initialized && !rclcpp::ok()) {
      // SIGINT/SIGTERM shut the context down while the node was being created: that is the
      // interrupted run, not a failure of rclcpp::init or of the node
      std::cerr << name << ": interrupted before the observation ended ("
                << fastdds_transport_viz::printable(e.what()) << ")\n";
      return failure;
    }
    std::cerr << name << ": " << fastdds_transport_viz::printable(e.what()) << "\n";
    if (security_requested()) {
      // #649: what rcl says of a topic the permissions deny does not mention security
      std::cerr << "note: ROS_SECURITY_ENABLE=true: the enclave of the tool (" << tool_enclave(o)
                << ") must be in the keystore, and its permissions must allow the domain, to "
        "publish ros_discovery_info and to subscribe to ros_discovery_info and "
        "rt/parameter_events\n";
      if (o.publish) {
        std::cerr << "note: --publish also needs permission to publish "
          "rt/transport_viz/document\n";
      }
      if (o.stats) {
        std::cerr << "note: --stats also needs permission to subscribe to _fastdds_statistics_*, "
          "which `ros2 security create_enclave` does not give\n";
      }
    }
    return failure;
  }
}

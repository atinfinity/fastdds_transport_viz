// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Load node for scripts/transport_benchmark.py: publishes or subscribes one topic at --hz with a
// fixed-size message (int64 stamp_ns + uint8[N] data, N = 1 KiB / 64 KiB / 1 MiB / 4 MiB), so
// that every transport serializes the same bytes and only the transport differs. The type is
// fixed-size, hence data-sharing eligible. QoS: reliable, KEEP_LAST 10.
//
// pub stamps stamp_ns with CLOCK_MONOTONIC just before publishing; sub computes
// latency = now - stamp_ns (same host only). With --loan the publisher borrows the message from
// the middleware (borrow_loaned_message) when can_loan_messages() is true and writes only the
// stamp, not the payload; otherwise it says so on stderr once and publishes a normal message.
// The subscription side of loaning is switched by ROS_DISABLE_LOANED_MESSAGES, not by a flag.
//
// SIGUSR1 starts the counts and the latency samples anew. On SIGINT/SIGTERM the process prints
// one line to stderr:
//   bench_load RESULT mode=<pub|sub> topic=<T> size=<S> sent=<N> received=<N> elapsed_s=<X> loan=<0|1>
// and a sub with --dump FILE writes its latency samples there as text: nanoseconds, one per
// line, in arrival order.
//
//   bench_load pub|sub --topic NAME --size 1k|64k|1m|4m [--hz HZ] [--loan] [--dump FILE]  (--hz: pub only)
#include <atomic>
#include <cctype>
#include <chrono>
#include <cinttypes>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "rclcpp/rclcpp.hpp"
#include "ftv_bench/msg/payload1k.hpp"
#include "ftv_bench/msg/payload1m.hpp"
#include "ftv_bench/msg/payload4m.hpp"
#include "ftv_bench/msg/payload64k.hpp"
namespace
{
constexpr char USAGE[] =
  "usage: bench_load pub|sub --topic NAME --size 1k|64k|1m|4m [--hz HZ] [--loan] [--dump FILE]\n";
std::atomic<bool> g_reset{false};
std::atomic<int64_t> g_reset_ns{0};   // when SIGUSR1 arrived: older messages are not counted
int64_t monotonic_ns()
{
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count();
}
struct Options
{
  std::string mode;
  std::string topic;
  std::string size;
  double hz{0.0};
  bool loan{false};
  std::string dump;
};
Options parse(int argc, char ** argv)
{
  Options o;
  if (argc < 2) {
    std::fputs(USAGE, stderr);
    std::exit(2);
  }
  o.mode = argv[1];
  for (int i = 2; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--topic") && i + 1 < argc) {
      o.topic = argv[++i];
    } else if (!std::strcmp(argv[i], "--size") && i + 1 < argc) {
      o.size = argv[++i];
    } else if (!std::strcmp(argv[i], "--hz") && i + 1 < argc) {
      o.hz = std::atof(argv[++i]);
    } else if (!std::strcmp(argv[i], "--loan")) {
      o.loan = true;
    } else if (!std::strcmp(argv[i], "--dump") && i + 1 < argc) {
      o.dump = argv[++i];
    } else {
      std::fprintf(stderr, "bench_load: unknown argument %s\n", argv[i]);
      std::exit(2);
    }
  }
  const bool size_ok = o.size == "1k" || o.size == "64k" || o.size == "1m" || o.size == "4m";
  if ((o.mode != "pub" && o.mode != "sub") || o.topic.empty() || !size_ok ||
    (o.mode == "pub" && o.hz <= 0.0))
  {
    std::fputs(USAGE, stderr);
    std::exit(2);
  }
  return o;
}
template<typename Msg>
int run(const Options & o, rclcpp::Node::SharedPtr node)
{
  // the node is spun by one thread, so nothing here is shared
  uint64_t sent = 0, received = 0;
  std::vector<int64_t> latencies;
  latencies.reserve(1 << 16);
  auto start = std::chrono::steady_clock::now();
  const auto reset_if_asked = [&]() {
      if (g_reset.exchange(false)) {
        sent = received = 0;
        latencies.clear();
        start = std::chrono::steady_clock::now();
      }
    };
  const rclcpp::QoS qos = rclcpp::QoS(rclcpp::KeepLast(10)).reliable();
  typename rclcpp::Subscription<Msg>::SharedPtr sub;
  typename rclcpp::Publisher<Msg>::SharedPtr pub;
  rclcpp::TimerBase::SharedPtr timer;
  // the payload lives on the heap: 4 MiB must not go on the stack
  auto heap_msg = std::make_unique<Msg>();
  bool loaning = false;
  if (o.mode == "sub") {
    sub = node->create_subscription<Msg>(
      o.topic, qos, [&](const Msg & m) {
        const int64_t now = monotonic_ns();
        reset_if_asked();
        if (m.stamp_ns < g_reset_ns.load()) {
          return;   // sent before the reset: the publisher did not count it
        }
        ++received;
        latencies.push_back(now - m.stamp_ns);
      });
  } else {
    pub = node->create_publisher<Msg>(o.topic, qos);
    if (o.loan) {
      loaning = pub->can_loan_messages();
      if (!loaning) {
        std::fprintf(
          stderr, "bench_load: --loan given but can_loan_messages() is false for %s; "
          "publishing normal messages\n", o.topic.c_str());
      }
    }
    timer = node->create_wall_timer(
      std::chrono::nanoseconds(static_cast<int64_t>(1e9 / o.hz)), [&]() {
        // The publisher applies a reset at its next timer tick, and the subscriber's reset
        // time is taken after the publisher's: a skew of at most one period (33 ms at 30 Hz),
        // which only shifts which samples fall in the window.
        reset_if_asked();
        if (loaning) {
          auto loaned = pub->borrow_loaned_message();
          loaned.get().stamp_ns = monotonic_ns();
          pub->publish(std::move(loaned));
        } else {
          heap_msg->stamp_ns = monotonic_ns();
          pub->publish(*heap_msg);
        }
        ++sent;
      });
  }
  rclcpp::spin(node);
  const double elapsed =
    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  std::fprintf(
    stderr, "bench_load RESULT mode=%s topic=%s size=%s sent=%" PRIu64 " received=%" PRIu64
    " elapsed_s=%.3f loan=%d\n", o.mode.c_str(), o.topic.c_str(), o.size.c_str(), sent,
    received, elapsed, loaning ? 1 : 0);
  if (o.mode == "sub" && !o.dump.empty()) {
    std::FILE * f = std::fopen(o.dump.c_str(), "w");
    if (!f) {
      std::fprintf(stderr, "bench_load: cannot write %s\n", o.dump.c_str());
      return 1;
    }
    for (const int64_t ns : latencies) {
      std::fprintf(f, "%" PRId64 "\n", ns);
    }
    std::fclose(f);
  }
  return 0;
}
}  // namespace
int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);  // also makes SIGINT/SIGTERM end rclcpp::spin
  const Options o = parse(argc, argv);
  std::signal(
    SIGUSR1, [](int) {
      timespec ts;
      clock_gettime(CLOCK_MONOTONIC, &ts);
      g_reset_ns = static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
      g_reset = true;
    });
  // one node name per topic and mode: pub and sub of one cell share a container
  std::string name = "bench_load_" + o.mode + "_" + o.topic;
  for (auto & c : name) {
    if (!std::isalnum(static_cast<unsigned char>(c))) {c = '_';}
  }
  auto node = std::make_shared<rclcpp::Node>(name);
  int rc = 0;
  if (o.size == "1k") {
    rc = run<ftv_bench::msg::Payload1k>(o, node);
  } else if (o.size == "64k") {
    rc = run<ftv_bench::msg::Payload64k>(o, node);
  } else if (o.size == "1m") {
    rc = run<ftv_bench::msg::Payload1m>(o, node);
  } else {
    rc = run<ftv_bench::msg::Payload4m>(o, node);
  }
  rclcpp::shutdown();
  return rc;
}

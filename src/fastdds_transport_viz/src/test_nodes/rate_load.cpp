// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Fixed-rate load for the delivered-rate verification (#143, scripts/integration_test.sh
// rate_stats): publishes and/or subscribes one topic at --hz. std_msgs/String (unbounded: SHM
// or UDP, never data-sharing) unless --bounded, then std_msgs/Int32 (data-sharing eligible).
// `both` puts the publisher and the subscription in one node, so Fast DDS delivers inside the
// process (rclcpp intra-process communication stays off: that path has no DDS sample to
// count). On exit the process prints what it published and received to stderr.
//
// For scripts/overhead_measure.py (#261): --size N makes the String N bytes long (at least
// STAMP_LENGTH) and puts the send time (CLOCK_MONOTONIC) at its head; a subscription with
// --size prints the latency from it on exit, of processes on one host only. SIGUSR1 starts the
// counts and the latencies anew.
//
//   rate_load pub|sub|both --topic NAME [--hz HZ] [--bounded | --size N]
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cinttypes>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/int32.hpp"
#include "std_msgs/msg/string.hpp"

namespace
{
constexpr char USAGE[] =
  "usage: rate_load pub|sub|both --topic NAME [--hz HZ] [--bounded | --size N]\n";
constexpr size_t STAMP_LENGTH = 20;  // decimal digits of the send time in ns

std::atomic<bool> g_reset{false};

int64_t monotonic_ns()
{
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
    std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Options
{
  std::string mode;
  std::string topic;
  double hz{10.0};
  bool bounded{false};
  size_t size{0};  // 0: an empty String, no stamp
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
    } else if (!std::strcmp(argv[i], "--hz") && i + 1 < argc) {
      o.hz = std::atof(argv[++i]);
    } else if (!std::strcmp(argv[i], "--bounded")) {
      o.bounded = true;
    } else if (!std::strcmp(argv[i], "--size") && i + 1 < argc) {
      o.size = std::max<size_t>(std::strtoull(argv[++i], nullptr, 10), STAMP_LENGTH);
    } else {
      std::fprintf(stderr, "rate_load: unknown argument %s\n", argv[i]);
      std::exit(2);
    }
  }
  if ((o.mode != "pub" && o.mode != "sub" && o.mode != "both") || o.topic.empty() ||
    o.hz <= 0.0 || (o.bounded && o.size > 0))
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
  auto start = std::chrono::steady_clock::now();
  const auto reset_if_asked = [&]() {
      if (g_reset.exchange(false)) {
        sent = received = 0;
        latencies.clear();
        start = std::chrono::steady_clock::now();
      }
    };
  typename rclcpp::Subscription<Msg>::SharedPtr sub;
  typename rclcpp::Publisher<Msg>::SharedPtr pub;
  if (o.mode != "pub") {
    sub = node->create_subscription<Msg>(
      o.topic, 10, [&](const Msg & m) {
        reset_if_asked();
        ++received;
        if constexpr (std::is_same_v<Msg, std_msgs::msg::String>) {
          if (o.size > 0 && m.data.size() >= STAMP_LENGTH) {
            latencies.push_back(
              monotonic_ns() - std::strtoll(m.data.substr(0, STAMP_LENGTH).c_str(), nullptr, 10));
          }
        } else {
          static_cast<void>(m);
        }
      });
  }
  if (o.mode != "sub") {
    pub = node->create_publisher<Msg>(o.topic, 10);
  }
  rclcpp::TimerBase::SharedPtr timer;
  Msg m;
  if constexpr (std::is_same_v<Msg, std_msgs::msg::String>) {
    m.data.assign(o.size, 'x');
  }
  if (pub) {
    timer = node->create_wall_timer(
      std::chrono::nanoseconds(static_cast<int64_t>(1e9 / o.hz)), [&]() {
        reset_if_asked();
        if constexpr (std::is_same_v<Msg, std_msgs::msg::String>) {
          if (o.size > 0) {
            char stamp[32];
            std::snprintf(stamp, sizeof(stamp), "%020" PRId64, monotonic_ns());
            std::copy_n(stamp, STAMP_LENGTH, m.data.begin());
          }
        }
        pub->publish(m);
        ++sent;
      });
  }
  rclcpp::spin(node);
  const double elapsed =
    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  std::fprintf(
    stderr, "rate_load %s %s: published %" PRIu64 " (%.1f/s), received %" PRIu64
    " (%.1f/s) in %.1f s\n", o.mode.c_str(), o.topic.c_str(), sent,
    elapsed > 0 ? sent / elapsed : 0.0, received,
    elapsed > 0 ? received / elapsed : 0.0, elapsed);
  if (!latencies.empty()) {
    std::sort(latencies.begin(), latencies.end());
    const auto us = [&](double q) {
        return latencies[static_cast<size_t>(q * static_cast<double>(latencies.size() - 1))] / 1e3;
      };
    std::fprintf(
      stderr, "rate_load %s %s: latency of %zu: p50 %.1f us, p99 %.1f us, max %.1f us\n",
      o.mode.c_str(), o.topic.c_str(), latencies.size(), us(0.5), us(0.99), us(1.0));
  }
  return 0;
}
}  // namespace

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  const Options o = parse(argc, argv);
  std::signal(SIGUSR1, [](int) {g_reset = true;});
  // one node name per topic and mode: several rate_load processes share a container
  std::string name = "rate_load_" + o.mode + "_" + o.topic;
  for (auto & c : name) {
    if (!std::isalnum(static_cast<unsigned char>(c))) {c = '_';}
  }
  auto node = std::make_shared<rclcpp::Node>(name);
  const int rc = o.bounded ? run<std_msgs::msg::Int32>(o, node) :
    run<std_msgs::msg::String>(o, node);
  rclcpp::shutdown();
  return rc;
}

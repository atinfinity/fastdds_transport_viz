// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// A Fast DDS DomainParticipant with no endpoint at all, on $ROS_DOMAIN_ID (0 when unset), that
// waits until it is killed (#405). It stands in for a participant whose endpoints have not
// arrived yet: a one-shot run holds its quiet stop for it, then reports discovery incomplete.
// The DDS layer headers have the same names on Fast DDS 2.x and 3.x.
//
//   bare_participant
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include <fastdds/dds/domain/DomainParticipant.hpp>
#include <fastdds/dds/domain/DomainParticipantFactory.hpp>

namespace
{
volatile std::sig_atomic_t g_stop = 0;

void on_signal(int) {g_stop = 1;}
}  // namespace

int main()
{
  using eprosima::fastdds::dds::DomainParticipantFactory;
  const char * env = std::getenv("ROS_DOMAIN_ID");
  const int domain = env != nullptr && *env != '\0' ? std::atoi(env) : 0;
  auto * factory = DomainParticipantFactory::get_instance();
  auto * participant =
    factory->create_participant(domain, eprosima::fastdds::dds::PARTICIPANT_QOS_DEFAULT);
  if (participant == nullptr) {
    std::fprintf(
      stderr, "bare_participant: could not create a participant on domain %d\n", domain);
    return 1;
  }
  std::signal(SIGINT, on_signal);
  std::signal(SIGTERM, on_signal);
  while (!g_stop) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  factory->delete_participant(participant);
  return 0;
}

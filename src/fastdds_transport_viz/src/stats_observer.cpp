// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/stats_observer.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include <fastdds/dds/core/policy/QosPolicies.hpp>
#include <fastdds/dds/subscriber/SampleInfo.hpp>
#include <fastdds/dds/subscriber/qos/DataReaderQos.hpp>
#include <fastdds/dds/subscriber/qos/SubscriberQos.hpp>
#include <fastdds/dds/topic/TypeSupport.hpp>
#include <fastdds/dds/topic/qos/TopicQos.hpp>
#include <fastdds/statistics/topic_names.hpp>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/fastdds_compat.hpp"
#include "fastdds_transport_viz/fastdds_util.hpp"
#if FTV_FASTDDS_3
#include "typesPubSubTypes.hpp"
#else
#include "typesPubSubTypes.h"
#endif

namespace fastdds_transport_viz
{

namespace dds = eprosima::fastdds::dds;
namespace rtps = ftv_rtps;
namespace st = eprosima::fastdds::statistics;

namespace
{

rtps::GUID_t to_rtps(const st::detail::GUID_s & g)
{
  rtps::GUID_t out;
  for (int i = 0; i < 12; ++i) {
    out.guidPrefix.value[i] = g.guidPrefix().value()[i];
  }
  for (int i = 0; i < 4; ++i) {
    out.entityId.value[i] = g.entityId().value()[i];
  }
  return out;
}

rtps::Locator_t to_rtps(const st::detail::Locator_s & l)
{
  rtps::Locator_t out;
  out.kind = l.kind();
  out.port = l.port();
  std::memcpy(out.address, l.address().data(), 16);
  return out;
}

}  // namespace

void StatsObserver::Listener::on_sample_lost(
  dds::DataReader * reader, const dds::SampleLostStatus & status)
{
  const std::chrono::steady_clock::duration since(
    std::chrono::steady_clock::now().time_since_epoch().count() - last_match_ticks);
  const double seconds = std::chrono::duration<double>(since).count();
  const auto n = static_cast<uint64_t>(status.total_count_change);
  if (statistics_late_join_window_open(any_match, seconds)) {
    lost_at_start += n;
  } else {
    lost += n;
    if (reader == event_reader.load()) {lost_latency += n;}
  }
}

void StatsObserver::Listener::on_sample_rejected(
  dds::DataReader *, const dds::SampleRejectedStatus & status)
{
  rejected += static_cast<uint64_t>(status.total_count_change);
}

void StatsObserver::Listener::on_subscription_matched(
  dds::DataReader * reader, const dds::SubscriptionMatchedStatus & status)
{
  const std::string writer = guid_to_string(rtps::iHandle2GUID(status.last_publication_handle));
  {
    std::lock_guard<std::mutex> lock(matched_mutex);
    if (status.current_count_change > 0) {
      matched[reader].insert(writer);
    } else if (status.current_count_change < 0) {
      matched[reader].erase(writer);
    }
  }
  // Every new writer brings its own burst of history it had already dropped, so each match
  // opens the window again for the grace period; a writer that goes away does not.
  if (status.current_count_change <= 0) {return;}
  last_match_ticks = std::chrono::steady_clock::now().time_since_epoch().count();
  any_match = true;
}

void StatsObserver::Listener::on_requested_incompatible_qos(
  dds::DataReader *, const dds::RequestedIncompatibleQosStatus & status)
{
  // Counted per writer, not per sample: a writer that never matched publishes nothing the
  // readers could count, and samples_rejected must keep the meaning #134 gave it.
  incompatible_qos += static_cast<uint64_t>(status.total_count_change);
}

std::string StatsObserver::required_env_value()
{
  return "RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;"
         "DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;"
         "HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC";
}

StatsObserver::StatsObserver(dds::DomainParticipant * participant)
: participant_(participant)
{
  subscriber_ = participant_->create_subscriber(dds::SUBSCRIBER_QOS_DEFAULT);
  if (subscriber_ == nullptr) {
    throw std::runtime_error("failed to create statistics subscriber");
  }
  rtps_sent_ = create_reader(
    st::RTPS_SENT_TOPIC, dds::TypeSupport(new st::Entity2LocatorTrafficPubSubType()),
    ReaderKind::kCounter);
  history_latency_ = create_reader(
    st::HISTORY_LATENCY_TOPIC, dds::TypeSupport(new st::WriterReaderDataPubSubType()),
    ReaderKind::kEvent);
  listener_.event_reader = history_latency_.reader;
  physical_data_ = create_reader(
    st::PHYSICAL_DATA_TOPIC, dds::TypeSupport(new st::PhysicalDataPubSubType()),
    ReaderKind::kIdentity);
  data_count_ = create_reader(
    st::DATA_COUNT_TOPIC, dds::TypeSupport(new st::EntityCountPubSubType()),
    ReaderKind::kCounter);
  rtps_lost_ = create_reader(
    st::RTPS_LOST_TOPIC, dds::TypeSupport(new st::Entity2LocatorTrafficPubSubType()),
    ReaderKind::kCounter);
  resent_datas_ = create_reader(
    st::RESENT_DATAS_TOPIC, dds::TypeSupport(new st::EntityCountPubSubType()),
    ReaderKind::kCounter);
  heartbeat_count_ = create_reader(
    st::HEARTBEAT_COUNT_TOPIC, dds::TypeSupport(new st::EntityCountPubSubType()),
    ReaderKind::kCounter);
  gap_count_ = create_reader(
    st::GAP_COUNT_TOPIC, dds::TypeSupport(new st::EntityCountPubSubType()),
    ReaderKind::kCounter);
  acknack_count_ = create_reader(
    st::ACKNACK_COUNT_TOPIC, dds::TypeSupport(new st::EntityCountPubSubType()),
    ReaderKind::kCounter);
  nackfrag_count_ = create_reader(
    st::NACKFRAG_COUNT_TOPIC, dds::TypeSupport(new st::EntityCountPubSubType()),
    ReaderKind::kCounter);
  data_.enabled = true;
  // Last: the thread must not take a reader that does not exist yet.
  drain_thread_ = std::thread(&StatsObserver::drain_loop, this);
}

StatsObserver::~StatsObserver()
{
  // First: the thread takes every reader deleted below.
  {
    std::lock_guard<std::mutex> lock(drain_wait_mutex_);
    drain_stop_ = true;
  }
  drain_cv_.notify_all();
  if (drain_thread_.joinable()) {drain_thread_.join();}
  for (auto * r : {&rtps_sent_, &history_latency_, &physical_data_, &data_count_,
      &rtps_lost_, &resent_datas_, &heartbeat_count_, &gap_count_, &acknack_count_,
      &nackfrag_count_})
  {
    if (r->reader) {
      warn_if_failed("delete_datareader", subscriber_->delete_datareader(r->reader));
    }
    if (r->topic && r->owns_topic) {
      warn_if_failed("delete_topic", participant_->delete_topic(r->topic));
    }
  }
  if (subscriber_) {
    warn_if_failed("delete_subscriber", participant_->delete_subscriber(subscriber_));
  }
}

StatsObserver::Reader StatsObserver::create_reader(
  const std::string & topic_name, dds::TypeSupport type, ReaderKind kind)
{
  Reader r;
  type.register_type(participant_);
  // When FASTDDS_STATISTICS is set in our own environment (the docs recommend running the
  // tool in the nodes' environment), Fast DDS has already created the statistics topics
  // on this participant; creating them again fails, so reuse them.
  if (auto * existing = participant_->lookup_topicdescription(topic_name); existing != nullptr) {
    r.topic = dynamic_cast<dds::Topic *>(existing);
    r.owns_topic = false;
  } else {
    r.topic = participant_->create_topic(topic_name, type.get_type_name(), dds::TOPIC_QOS_DEFAULT);
    r.owns_topic = true;
  }
  if (r.topic == nullptr) {
    throw std::runtime_error("failed to create statistics topic " + topic_name);
  }
  // Based on STATISTICS_DATAREADER_QOS (Fast DDS 2.14): reliable, transient-local,
  // preallocated-with-realloc. The statistics topics are keyed (one instance per
  // (source, destination locator) / per participant), and the Fast DDS default
  // resource limits allow only 10 instances per reader - enough to silently drop
  // every sample of a participant once ten (src, locator) pairs are seen, so the
  // instances stay unlimited. What differs per topic is how much history is worth
  // keeping and whether the sample from before the observation started matters
  // (#141; see ReaderKind and docs/statistics.md).
  dds::DataReaderQos qos = dds::DATAREADER_QOS_DEFAULT;
  qos.reliability().kind = dds::RELIABLE_RELIABILITY_QOS;
  qos.durability().kind = dds::TRANSIENT_LOCAL_DURABILITY_QOS;
  qos.history().kind = dds::KEEP_LAST_HISTORY_QOS;
  // One slot is enough for both of the other kinds: only the newest sample of a cumulative
  // counter says anything the tool needs, and PHYSICAL_DATA is published once per participant
  // and never changed. The drain thread takes that sample within kStatsDrainIntervalMs of its
  // arrival, and keeping ten here was measured to buy no additional measured pair.
  qos.history().depth = 1;
  if (kind == ReaderKind::kEvent) {
    // Not a counter but a stream of independent observations reduced to a percentile, so an
    // older sample still carries something the newest does not replace - and since #143
    // counted: depth over the drain interval is the highest rate a pair can show, so the
    // depth is what the counted rate needs, not what the writer's ten-deep history holds.
    qos.history().depth = kStatsLatencyHistoryDepth;
    // Nothing here is cumulative and nothing is read from before the run, so the samples
    // this reader misses are worth less than the delivery effort of getting them.
    qos.reliability().kind = dds::BEST_EFFORT_RELIABILITY_QOS;
    qos.durability().kind = dds::VOLATILE_DURABILITY_QOS;
  }
  qos.resource_limits().max_samples = 0;             // 0 = unlimited in Fast DDS
  qos.resource_limits().max_instances = 0;
  // Bounded per instance, never in total: a total cap would refuse samples once enough
  // instances exist, and a rejection is exactly the loss this is meant to prevent.
  qos.resource_limits().max_samples_per_instance = qos.history().depth;
  qos.resource_limits().allocated_samples = 100;
  qos.endpoint().history_memory_policy = rtps::PREALLOCATED_WITH_REALLOC_MEMORY_MODE;
  // A writer with our host id picks SHM when the reader announces it. From another IPC
  // namespace it then writes into its own /dev/shm and its statistics never arrive. So
  // the readers announce only the non-SHM unicast locators the participant listens on
  // (UDP, or TCP with LARGE_DATA), read once from a probe reader.
  if (!reader_locators_probed_) {
    reader_locators_probed_ = true;
    reader_locators_ = probe_non_shm_unicast_locators(subscriber_, r.topic, qos);
  }
  if (!reader_locators_.empty()) {
    qos.endpoint().unicast_locator_list = reader_locators_;
  }
  r.reader = subscriber_->create_datareader(
    r.topic, qos, &listener_,
    dds::StatusMask::sample_lost() << dds::StatusMask::sample_rejected() <<
      dds::StatusMask::subscription_matched() <<
      dds::StatusMask::requested_incompatible_qos());
  if (r.reader == nullptr) {
    throw std::runtime_error("failed to create statistics reader for " + topic_name);
  }
  return r;
}

void StatsObserver::drain()
{
  dds::SampleInfo info;
  std::unique_lock<std::mutex> lock(mutex_);
  // A drain of a large system runs for over a second. Holding the aggregate for all of it
  // would make every snapshot() wait for a whole one, so the lock is handed back regularly
  // (#141): a snapshot then sees a drain in progress, which is what it would have seen a
  // moment earlier anyway.
  size_t since_yield = 0;
  auto yield_lock = [&]() {
      if (++since_yield < kStatsDrainLockBatchSamples) {return;}
      since_yield = 0;
      lock.unlock();
      std::this_thread::yield();
      lock.lock();
    };
  // A statistics source is the participant that published a sample. The payload can name
  // another one (RTPS_LOST src_guid, HISTORY_LATENCY writer_guid), which says nothing about
  // whether that participant has statistics enabled.
  auto count_sample = [&]() {
      ++data_.samples;
      data_.participants_with_stats.insert(sample_publisher_prefix(info));
    };
  // #168: a writer whose first sample was taken has begun its transient-local handoff;
  // until every matched RTPS_SENT writer has, the one-shot has not settled.
  auto count_counter_sample = [&](const Reader & r) {
      count_sample();
      heard_[r.reader].insert(guid_to_string(info.sample_identity.writer_guid()));
    };

  st::Entity2LocatorTraffic traffic;
  while (retcode_ok(rtps_sent_.reader->take_next_sample(&traffic, &info))) {
    if (!info.valid_data) {continue;}
    count_counter_sample(rtps_sent_);
    rtps::GUID_t src = to_rtps(traffic.src_guid());
    Locator dst = convert_locator(to_rtps(traffic.dst_locator()));
    TrafficSample s;
    s.src_participant_prefix = prefix_to_string(src.guidPrefix);
    s.dst = dst;
    s.packets = traffic.packet_count();
    // byte_count is the cumulative byte total; byte_magnitude_order is only
    // floor(log10(byte_count)) (see StatisticsParticipantImpl::on_rtps_sent).
    s.bytes = static_cast<double>(traffic.byte_count());
    auto & slot = traffic_[
      TrafficKey{s.src_participant_prefix, static_cast<int>(dst.kind), dst.address, dst.port}];
    if (slot.samples == 0) {   // TRANSIENT_LOCAL: the first sample is the value before we started
      s.packets_first = s.packets;
      s.bytes_first = s.bytes;
    } else {
      s.packets_first = slot.packets_first;
      s.bytes_first = slot.bytes_first;
    }
    s.samples = slot.samples + 1;
    slot = s;
    yield_lock();
  }

  st::WriterReaderData latency;
  while (retcode_ok(history_latency_.reader->take_next_sample(&latency, &info))) {
    if (!info.valid_data) {continue;}
    count_sample();
    rtps::GUID_t w = to_rtps(latency.writer_guid());   // remote writer
    rtps::GUID_t r = to_rtps(latency.reader_guid());   // the publisher's reader
    data_.delivered[{guid_to_string(w), guid_to_string(r)}]++;
    // write-to-notification latency, nanoseconds as float
    data_.latency[{guid_to_string(w), guid_to_string(r)}].add(
      static_cast<double>(latency.data()) * 1e-9);
    // #143: the delivered rate, per second of the sample's source timestamp (the reader-side
    // participant's clock, which the drain's batching cannot smear), and per statistics
    // writer the sequence numbers, whose gaps are the samples the tool did not get.
    // take_next_sample returns instances one after the other, so the seconds arrive out of
    // order across pairs; within a pair they are monotonic.
    const double ts = static_cast<double>(info.source_timestamp.seconds()) +
      static_cast<double>(info.source_timestamp.nanosec()) * 1e-9;
    const int64_t sec = static_cast<int64_t>(info.source_timestamp.seconds());
    if (sec > newest_second_) {newest_second_ = sec;}
    auto add = [ts](DeliveryWindow & b) {
        ++b.samples;
        b.first_s = std::min(b.first_s, ts);
        b.last_s = std::max(b.last_s, ts);
      };
    auto & ps = pair_seconds_[{guid_to_string(w), guid_to_string(r)}];
    if (ps.empty() || ps.back().sec < sec) {
      ps.push_back(PairSecond{sec, DeliveryWindow{1, ts, ts}});
    } else {
      add(ps.back().w);
    }
    const uint64_t seq = static_cast<uint64_t>(info.sample_identity.sequence_number().to64long());
    auto & ws = writer_seconds_[sample_publisher_prefix(info)];
    if (ws.empty() || ws.back().sec < sec) {
      ws.push_back(WriterSecond{sec, seq, seq, 1});
    } else {
      auto & b = ws.back();
      ++b.samples;
      b.min_seq = std::min(b.min_seq, seq);
      b.max_seq = std::max(b.max_seq, seq);
    }
    yield_lock();
  }
  prune_rate_window();

  // Cumulative per-entity counters: DATA_COUNT and the reliability counters. The first
  // sample (TRANSIENT_LOCAL) is the value before we started.
  auto drain_counter = [&](Reader & reader, std::map<std::string, DataCountSample> & into) {
      st::EntityCount count;
      while (retcode_ok(reader.reader->take_next_sample(&count, &info))) {
        if (!info.valid_data) {continue;}
        count_counter_sample(reader);
        rtps::GUID_t g = to_rtps(count.guid());
        auto & d = into[guid_to_string(g)];
        if (d.samples == 0) {d.first = count.count();}
        d.last = count.count();
        ++d.samples;
        yield_lock();
      }
    };
  drain_counter(data_count_, data_.data_count);
  drain_counter(resent_datas_, data_.resent_datas);
  drain_counter(heartbeat_count_, data_.heartbeats);
  drain_counter(gap_count_, data_.gaps);
  drain_counter(acknack_count_, data_.acknacks);
  drain_counter(nackfrag_count_, data_.nackfrags);

  // RTPS_LOST: the receiving participant publishes the packets it missed (sequence-number
  // gaps) from a remote sender (src_guid) addressed to one of its own locators (dst_locator).
  // The payload does not name the receiver: it is the sample's publisher.
  st::Entity2LocatorTraffic lost;
  while (retcode_ok(rtps_lost_.reader->take_next_sample(&lost, &info))) {
    if (!info.valid_data) {continue;}
    count_counter_sample(rtps_lost_);
    rtps::GUID_t src = to_rtps(lost.src_guid());
    Locator dst = convert_locator(to_rtps(lost.dst_locator()));
    TrafficSample s;
    s.reporter_participant_prefix = sample_publisher_prefix(info);
    s.src_participant_prefix = prefix_to_string(src.guidPrefix);
    s.dst = dst;
    s.packets = lost.packet_count();
    s.bytes = static_cast<double>(lost.byte_count());
    auto & slot = lost_[LostKey{s.reporter_participant_prefix, s.src_participant_prefix,
          static_cast<int>(dst.kind), dst.address, dst.port}];
    if (slot.samples == 0) {
      s.packets_first = s.packets;
      s.bytes_first = s.bytes;
    } else {
      s.packets_first = slot.packets_first;
      s.bytes_first = slot.bytes_first;
    }
    s.samples = slot.samples + 1;
    slot = s;
    yield_lock();
  }

  st::PhysicalData physical;
  while (retcode_ok(physical_data_.reader->take_next_sample(&physical, &info))) {
    if (!info.valid_data) {continue;}
    count_sample();
    rtps::GUID_t g = to_rtps(physical.participant_guid());
    std::string prefix = prefix_to_string(g.guidPrefix);
    data_.physical[prefix] = HostInfo{physical.host(), physical.user(), physical.process()};
    yield_lock();
  }
}

void StatsObserver::drain_loop()
{
  std::unique_lock<std::mutex> wait(drain_wait_mutex_);
  while (!drain_stop_) {
    drain_cv_.wait_for(
      wait, std::chrono::milliseconds(kStatsDrainIntervalMs),
      [this] {return drain_stop_.load();});
    if (drain_stop_) {break;}
    wait.unlock();
    // One failed drain must not end the ingestion for the rest of the run: it is counted
    // instead, and reported with the drain phase under FTV_PROFILE.
    try {
      drain();
    } catch (...) {
      ++drain_errors_;
    }
    wait.lock();
  }
}

void StatsObserver::poll()
{
  drain();
}

void StatsObserver::set_rate_window(bool sliding)
{
  std::lock_guard<std::mutex> lock(mutex_);
  sliding_window_ = sliding;
  data_.rate_window_s = sliding ? static_cast<double>(kStatsRateWindowSeconds) : 0.0;
  prune_rate_window();
}

void StatsObserver::prune_rate_window()
{
  // Called with mutex_ held. The window ends at the newest second any sample carried, so a
  // clock that differs from the tool's still sees a window of kStatsRateWindowSeconds.
  if (!sliding_window_ || newest_second_ == INT64_MIN) {return;}
  const int64_t oldest = newest_second_ - kStatsRateWindowSeconds + 1;
  for (auto it = pair_seconds_.begin(); it != pair_seconds_.end(); ) {
    auto & d = it->second;
    while (!d.empty() && d.front().sec < oldest) {d.pop_front();}
    it = d.empty() ? pair_seconds_.erase(it) : std::next(it);
  }
  for (auto it = writer_seconds_.begin(); it != writer_seconds_.end(); ) {
    auto & d = it->second;
    while (!d.empty() && d.front().sec < oldest) {d.pop_front();}
    it = d.empty() ? writer_seconds_.erase(it) : std::next(it);
  }
}

StatsObserver::Settle StatsObserver::settle_status()
{
  Settle out;
  std::lock_guard<std::mutex> lock(mutex_);
  std::lock_guard<std::mutex> matched_lock(listener_.matched_mutex);
  for (const auto & [key, t] : traffic_) {
    if (measures_a_pair(t, reader_destinations_)) {++out.measured_instances;}
  }
  for (const auto * r : {&rtps_sent_}) {
    const auto matched = listener_.matched.find(r->reader);
    if (matched == listener_.matched.end()) {continue;}
    const auto heard = heard_.find(r->reader);
    for (const auto & guid : matched->second) {
      ++out.announced;
      if (heard != heard_.end() && heard->second.count(guid) > 0) {
        ++out.heard;
      } else {
        out.unheard.push_back(r->topic->get_name() + " " + guid);
      }
    }
  }
  return out;
}

void StatsObserver::set_reader_destinations(ReaderDestinations destinations)
{
  std::lock_guard<std::mutex> lock(mutex_);
  reader_destinations_ = std::move(destinations);
}

StatsData StatsObserver::snapshot()
{
  // A final sweep before the copy: the thread drains every kStatsDrainIntervalMs, so how long
  // this one still takes is the gauge of whether it keeps up (FTV_PROFILE "drain").
  drain();
  const Settle settle = settle_status();
  std::lock_guard<std::mutex> lock(mutex_);
  StatsData out = data_;
  out.writer_instance_limit = FTV_STATS_WRITER_INSTANCE_LIMIT;
  out.writers_announced = settle.announced;
  out.writers_heard = settle.heard;
  out.measured_instances = settle.measured_instances;
  out.samples_lost = listener_.lost;
  out.samples_lost_at_start = listener_.lost_at_start;
  out.samples_rejected = listener_.rejected;
  out.writers_incompatible_qos = listener_.incompatible_qos;
  out.samples_lost_latency = listener_.lost_latency;
  // #143: the rate window as it stands, reduced from the per-second slots
  out.delivery_window.clear();
  for (const auto & kv : pair_seconds_) {
    DeliveryWindow w;
    for (const auto & s : kv.second) {
      if (w.samples == 0) {w = s.w; continue;}
      w.samples += s.w.samples;
      w.first_s = std::min(w.first_s, s.w.first_s);
      w.last_s = std::max(w.last_s, s.w.last_s);
    }
    if (w.samples > 0) {out.delivery_window[kv.first] = w;}
  }
  out.latency_gaps.clear();
  for (const auto & kv : writer_seconds_) {
    uint64_t min_seq = 0, max_seq = 0, samples = 0;
    for (const auto & s : kv.second) {
      if (samples == 0) {min_seq = s.min_seq; max_seq = s.max_seq;}
      samples += s.samples;
      min_seq = std::min(min_seq, s.min_seq);
      max_seq = std::max(max_seq, s.max_seq);
    }
    if (samples == 0) {continue;}
    const uint64_t numbered = max_seq - min_seq + 1;
    if (numbered > samples) {out.latency_gaps[kv.first] = numbered - samples;}
  }
  out.traffic.clear();
  for (const auto & kv : traffic_) {
    out.traffic.push_back(kv.second);
  }
  out.lost.clear();
  for (const auto & kv : lost_) {
    out.lost.push_back(kv.second);
  }
  return out;
}

}  // namespace fastdds_transport_viz

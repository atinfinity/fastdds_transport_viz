// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Shared-memory usage of the environment the tool runs in: capacity of /dev/shm
// and the files Fast DDS keeps there (segments, port ring buffers, data-sharing
// histories). Pure POSIX; no DDS runtime needed, so it is unit-tested on a temp dir.

#ifndef FASTDDS_TRANSPORT_VIZ__SHM_INFO_HPP_
#define FASTDDS_TRANSPORT_VIZ__SHM_INFO_HPP_

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "fastdds_transport_viz/model.hpp"

namespace fastdds_transport_viz
{

/// Directory Fast DDS uses for shared memory on Linux.
inline constexpr const char * kDefaultShmDir = "/dev/shm";

/// Name of the data-sharing file Fast DDS creates for an endpoint
/// ("fast_datasharing_<guid prefix>_<entity id>"): a writer's history, a reader's
/// notification segment.
std::string datasharing_segment_name(const std::array<uint8_t, 16> & guid);

/// What discovery knows that the scan needs.
struct ShmScanInput
{
  /// SHM locator ports announced by observed endpoints with the tool's host id. Such a
  /// port is "visible" when its `fastrtps_port<N>_el` lock is held by a living process
  /// (the port's listener holds it; senders do not) and it is not one of the tool's own
  /// ports (then the lock is the tool's: the same port number in another IPC namespace),
  /// or when another process holds its lock file after the name was removed (`proc_dir`).
  std::set<uint32_t> node_ports;
  /// SHM ports of the tool's own participants.
  std::set<uint32_t> own_ports;
  /// Participants of observed endpoints with another host id: never in this /dev/shm
  /// (they do not even announce SHM locators to us).
  size_t other_host_participants{0};
  /// data-sharing file name -> writer GUID, to attribute history files to discovered
  /// writers (fills ShmInfo::datasharing_by_writer).
  std::map<std::string, std::string> datasharing_writers;
  /// data-sharing file name -> reader GUID: the readers' notification segments, counted
  /// apart from the histories (fills ShmInfo::datasharing_notification_readers).
  std::map<std::string, std::string> datasharing_readers;
  /// segment_size of the SHM transport the profile of the tool's environment asks for (#252);
  /// 0: none, or Fast DDS's default.
  uint64_t profile_segment_bytes{0};
  /// procfs to look for port locks whose name was removed while their listener holds them
  /// (#461, see unlinked_port_locks()), for node ports not held here; empty: not looked for.
  std::string proc_dir;
  /// the tool's own pid, left out of that search (its ports are `own_ports`); 0: none.
  int self_pid{0};
  /// node ports that two or more discovered participants announce: when there is one, the
  /// processes holding the lock of every node port are looked up under `proc_dir` (#616,
  /// fills ShmInfo::port_holders).
  std::set<uint32_t> shared_ports;
};

/// Scan `path` (statvfs + directory listing + lock probes).
ShmInfo scan_shm(const std::string & path, const ShmScanInput & in);

/// Where a participant with the tool's host id listens for SHM, from the scan result:
/// NotVisible when one of its `ports` is missing here (nobody holds the lock, or the
/// number is one of the tool's own), Visible when every port is held here and one of them
/// is in `proof_ports` (announced by an endpoint other than its `ros_discovery_info`
/// reader) with no other participant announcing it in `participants_per_port`, otherwise
/// Unprobed (no scan, a lock that could not be read, no such port). A number shared by
/// participants in several IPC namespaces does not say whose lock is held, and neither does
/// the reader's 7000+ number, which any Fast DDS participant of the namespace may take,
/// whatever its domain: such ports leave the decision to the others. A shared proof port in
/// `held_twice` (the participant's process holds its lock here, shm_port_held_twice) still
/// proves this namespace: the race of #461 handed the number to two participants of it (#616).
ShmVisibility participant_shm_visibility(
  const std::set<uint32_t> & ports, const std::set<uint32_t> & proof_ports,
  const ShmInfo & info, const std::map<uint32_t, size_t> & participants_per_port,
  const std::set<uint32_t> & held_twice = {});

/// SHM ports whose `fastrtps_port<N>_el` / `fastdds_port<N>_el` lock file this process
/// holds open and flock()ed, from the fd links in `fd_dir` and the `lock:` lines of
/// `fdinfo_dir`: the ports the tool's own participants listen on, including those no
/// discovered endpoint announces. Fast DDS opens the lock of every port it writes to for a
/// moment (its zombie test), without getting it when the listener lives, so an open lock
/// file without a lock is not ours (#416). A lock file whose fdinfo cannot be read counts.
/// nullopt without procfs.
std::optional<std::set<uint32_t>> held_port_locks(
  const std::string & fd_dir = "/proc/self/fd",
  const std::string & fdinfo_dir = "/proc/self/fdinfo");

/// SHM ports whose `fastrtps_port<N>_el` / `fastdds_port<N>_el` lock a living process other
/// than `self_pid` holds flock()ed on the file system of `shm_dir` after the file's name was
/// removed, from the `(deleted)` fd links and `lock:` lines under `proc_dir`. Fast DDS
/// removes a lock file by name right after it releases it, without a check that it is still
/// the file it held, so a release can remove the lock a listener has just taken on the same
/// port: the listener goes on listening in this namespace, but `scan_shm` finds no lock
/// file (#461). Processes whose fds cannot be read are not counted.
std::set<uint32_t> unlinked_port_locks(
  const std::string & shm_dir, const std::string & proc_dir, int self_pid);

/// pids of the living processes other than `self_pid` that hold a port's
/// `fastrtps_port<N>_el` / `fastdds_port<N>_el` lock flock()ed on the file system of
/// `shm_dir`, through its name or through one a Fast DDS release removed (#461), per port.
/// After that race two participants of one IPC namespace listen on one number (#616).
std::map<uint32_t, std::set<int>> port_lock_holders(
  const std::string & shm_dir, const std::string & proc_dir, int self_pid);

/// Whether the participant of a Fast DDS `guid_prefix` holds `port` here while another
/// process does too: two pids in `info.port_holders`, one of them the participant's. Bytes
/// 4 and 5 of the prefix are the low 16 bits of its pid (little-endian), so that holder must
/// also hold another of its `participant_ports` here. False for another vendor's prefix, a
/// participant with no other port, and a node whose pid the tool's /proc does not show (its
/// own PID namespace, or fds the tool cannot read) (#616).
bool shm_port_held_twice(
  const ShmInfo & info, const std::string & guid_prefix, uint32_t port,
  const std::set<uint32_t> & participant_ports);

/// Adds `shm-nearly-full` from total/used/free (90 % used or less than 16 MiB free), or when
/// less is free than `segment_bytes`, one SHM segment of the profile (0: not checked).
void add_capacity_warning(ShmInfo & info, uint64_t segment_bytes = 0);

}  // namespace fastdds_transport_viz

#endif  // FASTDDS_TRANSPORT_VIZ__SHM_INFO_HPP_

// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include "fastdds_transport_viz/shm_info.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>

namespace fastdds_transport_viz
{

namespace
{

// Fast DDS 2.x names its files fastrtps_*, 3.x fastdds_*; data-sharing files kept their name.
constexpr const char * kSegmentPrefixes[] = {"fastrtps_", "fastdds_"};
constexpr const char * kPortPrefixes[] = {"fastrtps_port", "fastdds_port"};
constexpr const char * kSemPrefixes[] = {"sem.fastrtps_", "sem.fastdds_"};
constexpr const char * kDataSharingPrefix = "fast_datasharing_";
constexpr const char * kLockSuffix = "_el";
constexpr uint64_t kNearlyFullFreeBytes = 16ull * 1024 * 1024;   // one large-data segment
constexpr double kNearlyFullRatio = 0.9;

bool starts_with(const std::string & s, const char * prefix)
{
  return s.rfind(prefix, 0) == 0;
}

/// The prefix of `s` among `prefixes`, or nullptr.
template<size_t N>
const char * prefix_of(const std::string & s, const char * const (&prefixes)[N])
{
  for (const char * p : prefixes) {
    if (starts_with(s, p)) {return p;}
  }
  return nullptr;
}

bool ends_with(const std::string & s, const char * suffix)
{
  const std::string suf(suffix);
  return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

bool is_hex(const std::string & s)
{
  if (s.empty()) {return false;}
  for (char c : s) {
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {return false;}
  }
  return true;
}

bool is_digits(const std::string & s)
{
  if (s.empty()) {return false;}
  for (char c : s) {
    if (c < '0' || c > '9') {return false;}
  }
  return true;
}

/// Does nobody hold the lock file? Fast DDS keeps `<name>_el` flock()ed for as long as
/// the owner (segments: exclusive; ports: shared by every user) is alive; a lock that
/// can be taken means the owner died without cleaning up. Same probe `fastdds shm
/// clean` uses, and like it a missing lock file (removed by the last clean release) is
/// not treated as a zombie.
enum class LockState { Held, Free, Missing, Unknown };

LockState probe_lock(const std::string & lock_path)
{
  int fd = ::open(lock_path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return errno == ENOENT ? LockState::Missing : LockState::Unknown;
  }
  LockState st = LockState::Unknown;
  if (::flock(fd, LOCK_EX | LOCK_NB) == 0) {
    st = LockState::Free;
    ::flock(fd, LOCK_UN);
  } else if (errno == EWOULDBLOCK) {
    st = LockState::Held;
  }
  ::close(fd);
  return st;
}

/// Does the open file description of an fd hold a flock()? From the `lock:` lines the
/// kernel lists in its fdinfo (Linux 4.x+); `unreadable` when the fdinfo cannot be read
/// (true for the tool's own fds, so that an environment without it keeps counting every
/// open lock file).
bool fd_holds_flock(const std::string & fdinfo_path, bool unreadable = true)
{
  FILE * f = std::fopen(fdinfo_path.c_str(), "r");
  if (f == nullptr) {
    return unreadable;
  }
  bool held = false;
  char line[256];
  while (std::fgets(line, sizeof(line), f) != nullptr) {
    if (std::strncmp(line, "lock:", 5) == 0 && std::strstr(line, "FLOCK") != nullptr) {
      held = true;
      break;
    }
  }
  std::fclose(f);
  return held;
}

/// The port number of a port lock file name (`fastdds_port7411_el`), or nullopt.
std::optional<uint32_t> port_of_lock(const std::string & name)
{
  const char * prefix = prefix_of(name, kPortPrefixes);
  if (prefix == nullptr || !ends_with(name, kLockSuffix)) {return std::nullopt;}
  const size_t begin = std::strlen(prefix);
  const std::string port = name.substr(begin, name.size() - begin - std::strlen(kLockSuffix));
  if (!is_digits(port)) {return std::nullopt;}
  return static_cast<uint32_t>(std::strtoul(port.c_str(), nullptr, 10));
}

}  // namespace

std::string datasharing_segment_name(const std::array<uint8_t, 16> & g)
{
  char buf[96];
  int n = std::snprintf(buf, sizeof(buf), "%s", kDataSharingPrefix);
  for (int i = 0; i < 12; ++i) {
    n += std::snprintf(buf + n, sizeof(buf) - n, "%02x%s", g[i], i < 11 ? "." : "_");
  }
  // Fast DDS streams the entity id byte by byte in hex without zero padding
  for (int i = 12; i < 16; ++i) {
    n += std::snprintf(buf + n, sizeof(buf) - n, "%x%s", g[i], i < 15 ? "." : "");
  }
  return buf;
}

ShmInfo scan_shm(const std::string & path, const ShmScanInput & in)
{
  ShmInfo info;
  info.path = path;

  struct statvfs vfs {};
  if (::statvfs(path.c_str(), &vfs) != 0) {
    return info;   // no /dev/shm (macOS, or a restricted environment): not available
  }
  info.available = true;
  info.total_bytes = static_cast<uint64_t>(vfs.f_blocks) * vfs.f_frsize;
  info.free_bytes = static_cast<uint64_t>(vfs.f_bavail) * vfs.f_frsize;
  info.used_bytes = info.total_bytes >= info.free_bytes ? info.total_bytes - info.free_bytes : 0;

  DIR * dir = ::opendir(path.c_str());
  if (dir == nullptr) {
    return info;
  }
  info.listed = true;
  std::set<std::string> ports_held;   // port files whose lock a living process holds
  // port files whose lock could not be probed, or is free: a node that just died may still
  // be discovered, so a free lock does not prove that its owner lives in another namespace
  std::set<std::string> ports_undecided;
  std::map<std::string, LockState> port_states;   // every port file found, for port_locks
  while (struct dirent * ent = ::readdir(dir)) {
    const std::string name = ent->d_name;
    const char * segment_prefix = prefix_of(name, kSegmentPrefixes);
    const char * port_prefix = prefix_of(name, kPortPrefixes);
    const bool fastdds_file = segment_prefix != nullptr ||
      starts_with(name, kDataSharingPrefix) || prefix_of(name, kSemPrefixes) != nullptr;
    if (!fastdds_file) {continue;}
    const std::string full = path + "/" + name;
    struct stat st {};
    if (::stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {continue;}
    info.fastdds_bytes += static_cast<uint64_t>(st.st_size);
    if (ends_with(name, kLockSuffix)) {continue;}

    if (port_prefix != nullptr) {
      const std::string port = name.substr(std::string(port_prefix).size());
      if (!is_digits(port)) {continue;}
      ++info.ports;
      const auto st = probe_lock(full + kLockSuffix);
      if (st == LockState::Free) {++info.stale_ports;}
      if (st == LockState::Held) {ports_held.insert(port);}
      if (st == LockState::Free || st == LockState::Unknown) {ports_undecided.insert(port);}
      // A number can have a file under each prefix: a participant of the other Fast DDS
      // major version that left its file behind in a shared /dev/shm (2.x names
      // fastrtps_port<N>, 3.x fastdds_port<N>). The lock that says the most wins, whichever
      // file readdir returns last (#618).
      const auto rank = [](LockState s) {
          return s == LockState::Held ? 3 : s == LockState::Unknown ? 2 :
                 s == LockState::Free ? 1 : 0;
        };
      auto [it, fresh] = port_states.emplace(port, st);
      if (!fresh && rank(st) > rank(it->second)) {it->second = st;}
    } else if (segment_prefix != nullptr) {
      if (!is_hex(name.substr(std::string(segment_prefix).size()))) {continue;}
      ++info.segments;
      if (probe_lock(full + kLockSuffix) == LockState::Free) {++info.stale_segments;}
    } else if (starts_with(name, kDataSharingPrefix)) {
      auto reader = in.datasharing_readers.find(name);
      if (reader != in.datasharing_readers.end()) {
        ++info.datasharing_notifications;
        info.datasharing_notification_readers.insert(reader->second);
        continue;
      }
      ++info.datasharing_histories;
      auto it = in.datasharing_writers.find(name);
      if (it == in.datasharing_writers.end()) {
        ++info.datasharing_unmatched;
      } else {
        info.datasharing_by_writer[it->second] = static_cast<uint64_t>(st.st_size);
      }
    }
  }
  ::closedir(dir);

  // The nodes' SHM locators name ports. A node in this IPC namespace holds the lock of
  // its port file; a port nobody holds here, a port that collides with the tool's own
  // (same number in another network namespace) or a participant with another host id
  // means the node uses another /dev/shm, and this scan says nothing about its memory.
  // A lock whose name a Fast DDS release removed while another process held it still says
  // that process listens here (#461). With the name gone, the tool's participant may have
  // taken the same number, so it counts over `own_ports` too. Looked up once, and only for
  // a node port not held here by name.
  std::optional<std::set<uint32_t>> unlinked;
  // The holders of every node port, once some number is announced by several participants:
  // after the race of #461 two of them listen on it in this namespace, and their other ports
  // say which processes they are (#616).
  if (!in.proc_dir.empty() && std::any_of(
      in.node_ports.begin(), in.node_ports.end(),
      [&in](uint32_t p) {return in.shared_ports.count(p) > 0;}))
  {
    const auto holders = port_lock_holders(path, in.proc_dir, in.self_pid);
    for (uint32_t port : in.node_ports) {
      if (auto it = holders.find(port); it != holders.end()) {
        info.port_holders[port] = it->second;
      }
    }
  }
  for (uint32_t port : in.node_ports) {
    info.checked_ports.push_back(port);
    const bool not_held =
      in.own_ports.count(port) > 0 || ports_held.count(std::to_string(port)) == 0;
    bool held_unlinked = false;
    if (not_held && !in.proc_dir.empty()) {
      if (!unlinked) {unlinked = unlinked_port_locks(path, in.proc_dir, in.self_pid);}
      held_unlinked = unlinked->count(port) > 0;
    }
    if (not_held && !held_unlinked) {
      info.missing_ports.push_back(port);
      if (!in.own_ports.count(port) && ports_undecided.count(std::to_string(port))) {
        info.unknown_ports.push_back(port);
      }
    }
    // the same probe, kept per port for the JSON `participants` (#125)
    PortLock lock = PortLock::Absent;
    if (held_unlinked) {
      lock = PortLock::Held;
    } else if (in.own_ports.count(port)) {
      lock = PortLock::Own;
    } else if (auto st = port_states.find(std::to_string(port)); st != port_states.end()) {
      lock = st->second == LockState::Held ? PortLock::Held :
        st->second == LockState::Free ? PortLock::Stale :
        st->second == LockState::Missing ? PortLock::Absent : PortLock::Unknown;
    }
    info.port_locks[port] = lock;
  }
  info.other_host_participants = in.other_host_participants;
  info.nodes_visible = info.missing_ports.empty() && info.other_host_participants == 0;
  if (!info.nodes_visible) {
    info.warnings.push_back("shm-not-visible");
    if (info.missing_ports.size() == info.checked_ports.size()) {
      // nothing here belongs to the observed nodes: leftovers are not their problem
      info.stale_segments = 0;
      info.stale_ports = 0;
    }
  }
  if (info.stale_segments + info.stale_ports > 0) {
    info.warnings.push_back("shm-stale-files");
  }
  add_capacity_warning(info, in.profile_segment_bytes);
  return info;
}

ShmVisibility participant_shm_visibility(
  const std::set<uint32_t> & ports, const std::set<uint32_t> & proof_ports,
  const ShmInfo & info, const std::map<uint32_t, size_t> & participants_per_port,
  const std::set<uint32_t> & held_twice)
{
  auto contains = [](const std::vector<uint32_t> & v, uint32_t p) {
      return std::find(v.begin(), v.end(), p) != v.end();
    };
  bool all_held = !ports.empty();
  bool proven = false;
  for (uint32_t port : ports) {
    if (!contains(info.checked_ports, port)) {
      all_held = false;   // not probed
    } else if (contains(info.missing_ports, port)) {
      // A unicast SHM port is listened on by one participant per IPC namespace, so a
      // port that is absent or the tool's own here proves another namespace.
      if (!contains(info.unknown_ports, port)) {
        return ShmVisibility::NotVisible;
      }
      all_held = false;
    } else if (proof_ports.count(port) > 0) {
      // Held here and announced by this participant alone: it listens in this namespace.
      // A number that participants of other namespaces announce too does not say whose
      // lock is held, but it does not contradict the other ports either (#118) -- unless the
      // participant's own process holds it here, with another process of this namespace that
      // the race of #461 gave the same number (#616).
      auto it = participants_per_port.find(port);
      proven = proven || it == participants_per_port.end() || it->second <= 1 ||
        held_twice.count(port) > 0;
    }
  }
  return all_held && proven ? ShmVisibility::Visible : ShmVisibility::Unprobed;
}

std::optional<std::set<uint32_t>> held_port_locks(
  const std::string & fd_dir, const std::string & fdinfo_dir)
{
  DIR * dir = ::opendir(fd_dir.c_str());
  if (dir == nullptr) {
    return std::nullopt;   // no procfs (macOS, or a restricted environment)
  }
  std::set<uint32_t> ports;
  while (struct dirent * ent = ::readdir(dir)) {
    const std::string link = fd_dir + "/" + ent->d_name;
    char target[PATH_MAX];
    const ssize_t n = ::readlink(link.c_str(), target, sizeof(target) - 1);
    if (n <= 0) {continue;}
    target[n] = '\0';
    std::string name(target);
    name = name.substr(name.rfind('/') + 1);   // a removed file reads "... (deleted)"
    const auto port = port_of_lock(name);
    if (port && fd_holds_flock(fdinfo_dir + "/" + ent->d_name)) {
      ports.insert(*port);
    }
  }
  ::closedir(dir);
  return ports;
}

namespace
{

/// pids flock()ing each port's lock on the file system of `shm_dir`, from the fd links under
/// `proc_dir`: only through removed names when `removed_only`, else through either.
std::map<uint32_t, std::set<int>> walk_port_locks(
  const std::string & shm_dir, const std::string & proc_dir, int self_pid, bool removed_only)
{
  std::map<uint32_t, std::set<int>> holders;
  struct stat shm {};
  if (::stat(shm_dir.c_str(), &shm) != 0) {
    return holders;
  }
  DIR * procs = ::opendir(proc_dir.c_str());
  if (procs == nullptr) {
    return holders;
  }
  const std::string deleted = " (deleted)";
  const std::string self = std::to_string(self_pid);
  while (struct dirent * proc = ::readdir(procs)) {
    const std::string pid = proc->d_name;
    if (!is_digits(pid) || pid == self) {continue;}
    const std::string fd_dir = proc_dir + "/" + pid + "/fd";
    DIR * fds = ::opendir(fd_dir.c_str());
    if (fds == nullptr) {continue;}   // gone, or another user's
    while (struct dirent * fd = ::readdir(fds)) {
      const std::string link = fd_dir + "/" + fd->d_name;
      char target[PATH_MAX];
      const ssize_t n = ::readlink(link.c_str(), target, sizeof(target) - 1);
      if (n <= 0) {continue;}
      target[n] = '\0';
      std::string name(target);
      if (ends_with(name, deleted.c_str())) {
        name.resize(name.size() - deleted.size());
      } else if (removed_only) {
        continue;
      }
      const auto port = port_of_lock(name.substr(name.rfind('/') + 1));
      if (!port) {continue;}
      // on the file system of this /dev/shm, not a /dev/shm of another mount namespace
      struct stat st {};
      if (::stat(link.c_str(), &st) != 0 || st.st_dev != shm.st_dev) {continue;}
      if (fd_holds_flock(proc_dir + "/" + pid + "/fdinfo/" + fd->d_name, false)) {
        holders[*port].insert(std::atoi(pid.c_str()));
      }
    }
    ::closedir(fds);
  }
  ::closedir(procs);
  return holders;
}

}  // namespace

std::set<uint32_t> unlinked_port_locks(
  const std::string & shm_dir, const std::string & proc_dir, int self_pid)
{
  std::set<uint32_t> ports;
  for (const auto & kv : walk_port_locks(shm_dir, proc_dir, self_pid, true)) {
    ports.insert(kv.first);
  }
  return ports;
}

std::map<uint32_t, std::set<int>> port_lock_holders(
  const std::string & shm_dir, const std::string & proc_dir, int self_pid)
{
  return walk_port_locks(shm_dir, proc_dir, self_pid, false);
}

bool shm_port_held_twice(
  const ShmInfo & info, const std::string & guid_prefix, uint32_t port,
  const std::set<uint32_t> & participant_ports)
{
  const auto it = info.port_holders.find(port);
  // "01.0f.40.ec.ee.00.64.83.00.00.00.00": vendor 01.0f (eProsima), byte 4 at offset 12
  if (it == info.port_holders.end() || it->second.size() < 2 || guid_prefix.size() < 17 ||
    guid_prefix.compare(0, 5, "01.0f") != 0)
  {
    return false;
  }
  const auto byte = [&guid_prefix](size_t i) {
      return static_cast<int>(std::strtoul(guid_prefix.substr(i * 3, 2).c_str(), nullptr, 16));
    };
  const int pid16 = byte(4) | (byte(5) << 8);
  // the prefix keeps 16 bits of the pid: a holder is the participant's process only when it
  // also holds another of the participant's ports here
  const auto holds_another = [&](int pid) {
      return std::any_of(
        participant_ports.begin(), participant_ports.end(), [&](uint32_t other) {
          const auto h = info.port_holders.find(other);
          return other != port && h != info.port_holders.end() && h->second.count(pid) > 0;
        });
    };
  return std::any_of(
    it->second.begin(), it->second.end(),
    [&](int pid) {return (pid & 0xffff) == pid16 && holds_another(pid);});
}

void add_capacity_warning(ShmInfo & info, uint64_t segment_bytes)
{
  if (info.total_bytes > 0 &&
    (info.free_bytes < kNearlyFullFreeBytes || info.free_bytes < segment_bytes ||
    static_cast<double>(info.used_bytes) >=
    kNearlyFullRatio * static_cast<double>(info.total_bytes)))
  {
    info.warnings.push_back("shm-nearly-full");
  }
}

}  // namespace fastdds_transport_viz

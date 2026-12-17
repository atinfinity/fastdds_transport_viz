// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0

#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "fastdds_transport_viz/decision.hpp"
#include "fastdds_transport_viz/shm_info.hpp"

using namespace fastdds_transport_viz;  // NOLINT

namespace
{

bool has(const std::vector<std::string> & v, const std::string & s)
{
  return std::find(v.begin(), v.end(), s) != v.end();
}

/// A fake /dev/shm with the file layout Fast DDS produces.
class FakeShmDir : public ::testing::Test
{
protected:
  void SetUp() override
  {
    char tmpl[] = "/tmp/ftv_shm_XXXXXX";
    ASSERT_NE(::mkdtemp(tmpl), nullptr);
    dir = tmpl;
  }
  void TearDown() override
  {
    for (int fd : held) {::close(fd);}
    for (const auto & f : files) {::unlink((dir + "/" + f).c_str());}
    ::rmdir(dir.c_str());
  }
  void file(const std::string & name, size_t bytes)
  {
    std::ofstream(dir + "/" + name) << std::string(bytes, 'x');
    files.push_back(name);
  }
  /// Create `<name>_el` and keep it flock()ed like a living Fast DDS process.
  void locked(const std::string & name)
  {
    file(name + "_el", 0);
    int fd = ::open((dir + "/" + name + "_el").c_str(), O_RDONLY);
    ASSERT_GE(fd, 0);
    ASSERT_EQ(::flock(fd, LOCK_EX), 0);
    held.push_back(fd);
  }
  std::string dir;
  std::vector<std::string> files;
  std::vector<int> held;
};

}  // namespace

TEST(DataSharingName, MatchesFastDdsFormat)
{
  // fast_datasharing_01.0f.40.ec.26.00.af.24.00.00.00.00_0.0.14.3 for GUID
  // 01.0f.40.ec.26.00.af.24.00.00.00.00|00.00.14.03 (entity id bytes in hex, unpadded)
  std::array<uint8_t, 16> g{
    0x01, 0x0f, 0x40, 0xec, 0x26, 0x00, 0xaf, 0x24, 0, 0, 0, 0, 0x00, 0x00, 0x14, 0x03};
  EXPECT_EQ(
    datasharing_segment_name(g), "fast_datasharing_01.0f.40.ec.26.00.af.24.00.00.00.00_0.0.14.3");
  g[13] = 0x0a;
  EXPECT_EQ(
    datasharing_segment_name(g), "fast_datasharing_01.0f.40.ec.26.00.af.24.00.00.00.00_0.a.14.3");
}

TEST(ScanShm, MissingDirectoryIsNotAvailable)
{
  ShmScanInput in;
  in.node_ports = {7411};
  auto info = scan_shm("/nonexistent/ftv_shm", in);
  EXPECT_FALSE(info.available);
  EXPECT_FALSE(info.listed);
  EXPECT_TRUE(info.warnings.empty());
  EXPECT_TRUE(info.port_locks.empty());   // nothing probed: unprobed in the JSON (#125)
}

TEST_F(FakeShmDir, CountsSizesAndStaleFilesByLock)
{
  file("fastrtps_aaaa", 1000);
  locked("fastrtps_aaaa");                 // living participant
  file("fastrtps_bbbb", 1000);
  file("fastrtps_bbbb_el", 0);             // owner died: lock free
  // no lock file: not a zombie for 'fastdds shm clean' either
  file("fastrtps_cccc", 1000);
  file("fastrtps_port7411", 500);
  locked("fastrtps_port7411");             // port in use
  file("fastrtps_port7000", 500);
  file("fastrtps_port7000_el", 0);         // users died: lock free
  file("fastrtps_port7002", 500);          // released cleanly: no lock file
  file("fastdds_dddd", 1000);              // Fast DDS 3.x naming
  file("fastdds_dddd_el", 0);
  file("fastdds_port7419", 500);
  locked("fastdds_port7419");
  file("sem.fastdds_port7419_mutex", 32);
  file("sem.fastrtps_port7411_mutex", 32);
  file("fast_datasharing_01.02.03.04.05.06.07.08.00.00.00.00_0.0.14.3", 200);
  file("fast_datasharing_01.02.03.04.05.06.07.08.00.00.00.00_0.0.15.3", 300);
  // a discovered reader's notification segment
  file("fast_datasharing_01.02.03.04.05.06.07.08.00.00.00.00_0.0.16.4", 100);
  file("unrelated", 4096);

  ShmScanInput in;
  in.node_ports = {7411, 7419};
  in.datasharing_writers = {
    {"fast_datasharing_01.02.03.04.05.06.07.08.00.00.00.00_0.0.14.3", "W1"}};
  in.datasharing_readers = {
    {"fast_datasharing_01.02.03.04.05.06.07.08.00.00.00.00_0.0.16.4", "R1"}};
  auto info = scan_shm(dir, in);
  EXPECT_TRUE(info.available);
  EXPECT_TRUE(info.listed);
  EXPECT_GT(info.total_bytes, 0u);
  EXPECT_EQ(info.fastdds_bytes, 1000u * 4 + 500 * 4 + 32 * 2 + 200 + 300 + 100);
  EXPECT_EQ(info.segments, 4u);
  EXPECT_EQ(info.stale_segments, 2u);
  EXPECT_EQ(info.ports, 4u);
  EXPECT_EQ(info.stale_ports, 1u);
  EXPECT_EQ(info.datasharing_histories, 2u);
  EXPECT_EQ(info.datasharing_unmatched, 1u);
  ASSERT_EQ(info.datasharing_by_writer.count("W1"), 1u);
  EXPECT_EQ(info.datasharing_by_writer.at("W1"), 200u);
  // the notification segment is neither a history nor unmatched
  EXPECT_EQ(info.datasharing_notifications, 1u);
  EXPECT_EQ(info.datasharing_notification_readers, (std::set<std::string>{"R1"}));
  EXPECT_EQ(info.checked_ports, (std::vector<uint32_t>{7411, 7419}));
  EXPECT_TRUE(info.missing_ports.empty());
  EXPECT_TRUE(info.nodes_visible);
  EXPECT_TRUE(has(info.warnings, "shm-stale-files"));
  EXPECT_FALSE(has(info.warnings, "shm-not-visible"));
}

TEST_F(FakeShmDir, PortLockOfANumberUnderBothPrefixes)
{
  // a 3.x participant holds 7000 while a 2.x one left fastrtps_port7000 behind in the same
  // /dev/shm, without a lock file; 7413 the other way round, with a free lock: the held
  // lock is the number's, whichever file readdir returns last (#618)
  file("fastdds_port7000", 10);
  locked("fastdds_port7000");
  file("fastrtps_port7000", 10);
  file("fastrtps_port7413", 10);
  locked("fastrtps_port7413");
  file("fastdds_port7413", 10);
  file("fastdds_port7413_el", 0);
  ShmScanInput in;
  in.node_ports = {7000, 7413};
  auto info = scan_shm(dir, in);
  EXPECT_EQ(info.port_locks.at(7000), PortLock::Held);
  EXPECT_EQ(info.port_locks.at(7413), PortLock::Held);
  EXPECT_TRUE(info.missing_ports.empty());
  // the files are counted as files: four, one of them stale
  EXPECT_EQ(info.ports, 4u);
  EXPECT_EQ(info.stale_ports, 1u);

  // without a held one, a free lock says more than none
  file("fastrtps_port7415", 10);
  file("fastdds_port7415", 10);
  file("fastdds_port7415_el", 0);
  in.node_ports = {7415};
  info = scan_shm(dir, in);
  EXPECT_EQ(info.port_locks.at(7415), PortLock::Stale);
}

TEST_F(FakeShmDir, CleanDirectoryHasNoWarnings)
{
  file("fastrtps_aaaa", 10);
  locked("fastrtps_aaaa");
  auto info = scan_shm(dir, ShmScanInput{});
  EXPECT_EQ(info.segments, 1u);
  EXPECT_EQ(info.stale_segments, 0u);
  // not warnings.empty(): shm-nearly-full reads the host's /tmp, which a build farm agent may
  // have nearly full (#630); the capacity rule has its own tests with fixed sizes
  EXPECT_FALSE(has(info.warnings, "shm-not-visible"));
  EXPECT_FALSE(has(info.warnings, "shm-stale-files"));
}

TEST_F(FakeShmDir, NodesInAnotherIpcNamespace)
{
  file("fastrtps_bbbb", 10);               // stale leftover of this namespace
  file("fastrtps_bbbb_el", 0);
  file("fastrtps_port7413", 10);           // released port: nobody holds its lock
  ShmScanInput in;
  in.node_ports = {7411, 7413};
  auto info = scan_shm(dir, in);
  EXPECT_EQ(info.missing_ports, (std::vector<uint32_t>{7411, 7413}));
  EXPECT_FALSE(info.nodes_visible);
  EXPECT_TRUE(has(info.warnings, "shm-not-visible"));
  // nothing here belongs to the nodes: leftovers are not reported as theirs
  EXPECT_EQ(info.stale_segments, 0u);
  EXPECT_EQ(info.stale_ports, 0u);
  EXPECT_FALSE(has(info.warnings, "shm-stale-files"));

  // partially visible: still classify what is here
  file("fastrtps_port7411", 10);
  locked("fastrtps_port7411");
  info = scan_shm(dir, in);
  EXPECT_EQ(info.checked_ports, (std::vector<uint32_t>{7411, 7413}));
  EXPECT_EQ(info.missing_ports, (std::vector<uint32_t>{7413}));
  EXPECT_TRUE(has(info.warnings, "shm-not-visible"));
  EXPECT_TRUE(has(info.warnings, "shm-stale-files"));
  // the same probe per port (#125): held here, released (its lock file is gone)
  EXPECT_EQ(info.port_locks.at(7411), PortLock::Held);
  EXPECT_EQ(info.port_locks.at(7413), PortLock::Absent);

  // the held port is the tool's own (same number in another network namespace)
  in.own_ports = {7411};
  info = scan_shm(dir, in);
  EXPECT_EQ(info.missing_ports.size(), 2u);
  EXPECT_EQ(info.port_locks.at(7411), PortLock::Own);

  // participants with another host id are never visible (they announce no SHM locator)
  in = ShmScanInput{};
  in.other_host_participants = 2;
  info = scan_shm(dir, in);
  EXPECT_TRUE(info.checked_ports.empty());
  EXPECT_EQ(info.other_host_participants, 2u);
  EXPECT_FALSE(info.nodes_visible);
  EXPECT_TRUE(has(info.warnings, "shm-not-visible"));
  EXPECT_FALSE(has(info.warnings, "shm-stale-files"));   // nothing here is theirs
}

TEST_F(FakeShmDir, UnreadableLockIsUnknownNotMissing)
{
  file("fastdds_port7415", 10);
  ASSERT_EQ(::symlink("fastdds_port7415_el", (dir + "/fastdds_port7415_el").c_str()), 0);
  files.push_back("fastdds_port7415_el");   // open() fails with ELOOP
  ShmScanInput in;
  in.node_ports = {7411, 7415};
  auto info = scan_shm(dir, in);
  EXPECT_EQ(info.missing_ports, (std::vector<uint32_t>{7411, 7415}));
  EXPECT_EQ(info.unknown_ports, (std::vector<uint32_t>{7415}));
  EXPECT_EQ(info.port_locks.at(7411), PortLock::Absent);   // no such port file
  EXPECT_EQ(info.port_locks.at(7415), PortLock::Unknown);

  // the tool's own port is another namespace's whatever its lock says
  in.own_ports = {7415};
  info = scan_shm(dir, in);
  EXPECT_EQ(info.missing_ports, (std::vector<uint32_t>{7411, 7415}));
  EXPECT_TRUE(info.unknown_ports.empty());
  EXPECT_EQ(info.port_locks.at(7415), PortLock::Own);
}

TEST_F(FakeShmDir, FreeLockIsUndecided)
{
  // a node that just died leaves a free lock and may still be discovered: not proof
  // that it listens in another IPC namespace
  file("fastdds_port7417", 10);
  file("fastdds_port7417_el", 0);
  ShmScanInput in;
  in.node_ports = {7417};
  auto info = scan_shm(dir, in);
  EXPECT_EQ(info.missing_ports, (std::vector<uint32_t>{7417}));
  EXPECT_EQ(info.unknown_ports, (std::vector<uint32_t>{7417}));
  EXPECT_EQ(info.port_locks.at(7417), PortLock::Stale);
  EXPECT_FALSE(info.nodes_visible);
  EXPECT_EQ(participant_shm_visibility({7417}, {7417}, info, {}), ShmVisibility::Unprobed);
}

TEST_F(FakeShmDir, LockWhoseNameWasRemovedStillHoldsThePort)
{
  // Fast DDS removes a port's lock file by name right after it releases it; a listener that
  // took the lock of the same port in between keeps a lock nobody can see by name. The tool
  // then took /listener_xml's port for one of another IPC namespace (#461).
  file("fastdds_port7431", 10);
  locked("fastdds_port7431");
  ASSERT_EQ(::unlink((dir + "/fastdds_port7431_el").c_str()), 0);
  files.erase(std::find(files.begin(), files.end(), "fastdds_port7431_el"));
  // removed too, but open without the lock (a zombie test): not a listener
  file("fastdds_port7433", 10);
  file("fastdds_port7433_el", 0);
  const int probe = ::open((dir + "/fastdds_port7433_el").c_str(), O_RDONLY);
  ASSERT_GE(probe, 0);
  held.push_back(probe);
  ASSERT_EQ(::unlink((dir + "/fastdds_port7433_el").c_str()), 0);
  files.erase(std::find(files.begin(), files.end(), "fastdds_port7433_el"));

  ShmScanInput in;
  in.node_ports = {7431, 7433};
  // without procfs: the signature of #461
  auto info = scan_shm(dir, in);
  EXPECT_EQ(info.missing_ports, (std::vector<uint32_t>{7431, 7433}));
  EXPECT_TRUE(info.unknown_ports.empty());
  EXPECT_EQ(info.port_locks.at(7431), PortLock::Absent);
  EXPECT_EQ(participant_shm_visibility({7431}, {7431}, info, {}), ShmVisibility::NotVisible);

  // this test process stands for the listener: it holds the removed lock
  in.proc_dir = "/proc";
  info = scan_shm(dir, in);
  EXPECT_EQ(info.missing_ports, (std::vector<uint32_t>{7433}));
  EXPECT_EQ(info.port_locks.at(7431), PortLock::Held);
  EXPECT_EQ(info.port_locks.at(7433), PortLock::Absent);
  EXPECT_EQ(participant_shm_visibility({7431}, {7431}, info, {}), ShmVisibility::Visible);

  // with the name gone the tool's participant may take the number too: still held here
  in.own_ports = {7431};
  info = scan_shm(dir, in);
  EXPECT_EQ(info.port_locks.at(7431), PortLock::Held);
  EXPECT_EQ(participant_shm_visibility({7431}, {7431}, info, {}), ShmVisibility::Visible);

  // the tool's own process is left out: its ports are `own_ports`
  in.self_pid = static_cast<int>(::getpid());
  info = scan_shm(dir, in);
  EXPECT_EQ(info.port_locks.at(7431), PortLock::Own);
  EXPECT_EQ(participant_shm_visibility({7431}, {7431}, info, {}), ShmVisibility::NotVisible);

  EXPECT_EQ(unlinked_port_locks(dir, "/proc", 0).count(7431), 1u);
  EXPECT_EQ(unlinked_port_locks(dir, "/proc", 0).count(7433), 0u);
  // a lock on another file system is another /dev/shm's
  EXPECT_EQ(unlinked_port_locks("/proc", "/proc", 0).count(7431), 0u);
  EXPECT_TRUE(unlinked_port_locks(dir, dir + "/no-proc", 0).empty());
}

namespace
{

/// A child process that holds `path` flock()ed until it is killed: another listener.
pid_t hold_in_child(const std::string & path)
{
  int ready[2];
  if (::pipe(ready) != 0) {return -1;}
  const pid_t pid = ::fork();
  if (pid == 0) {
    const int fd = ::open(path.c_str(), O_RDONLY);
    if (fd >= 0 && ::flock(fd, LOCK_EX) == 0) {
      const char c = 'x';
      (void)!::write(ready[1], &c, 1);
    }
    ::pause();
    ::_exit(0);
  }
  char c = 0;
  const bool ok = pid > 0 && ::read(ready[0], &c, 1) == 1;
  ::close(ready[0]);
  ::close(ready[1]);
  if (!ok && pid > 0) {
    ::kill(pid, SIGKILL);
    ::waitpid(pid, nullptr, 0);
    return -1;
  }
  return pid;
}

}  // namespace

TEST_F(FakeShmDir, PortLockHoldersByNameAndThroughRemovedNames)
{
  // #616: a Fast DDS release removed the lock file the talker (a child process here) holds on
  // 7000, and the listener (this process) created and locked a new one
  file("fastdds_port7000", 10);
  file("fastdds_port7000_el", 0);
  const pid_t talker = hold_in_child(dir + "/fastdds_port7000_el");
  ASSERT_GT(talker, 0);
  struct Reap
  {
    pid_t pid;
    ~Reap() {::kill(pid, SIGKILL); ::waitpid(pid, nullptr, 0);}
  } reap{talker};
  ASSERT_EQ(::unlink((dir + "/fastdds_port7000_el").c_str()), 0);
  files.erase(std::find(files.begin(), files.end(), "fastdds_port7000_el"));
  locked("fastdds_port7000");
  // the listener's own port: recorded too, it tells which process the listener is
  file("fastdds_port7413", 10);
  locked("fastdds_port7413");
  const int self = static_cast<int>(::getpid());

  ShmScanInput in;
  in.node_ports = {7000, 7413};
  in.shared_ports = {7000};
  // without procfs nothing is looked up
  auto info = scan_shm(dir, in);
  EXPECT_TRUE(info.port_holders.empty());

  in.proc_dir = "/proc";
  info = scan_shm(dir, in);
  EXPECT_EQ(info.port_holders[7000], (std::set<int>{talker, self}));
  EXPECT_EQ(info.port_holders[7413], std::set<int>{self});
  EXPECT_EQ(info.port_locks.at(7000), PortLock::Held);
  EXPECT_TRUE(info.missing_ports.empty());

  // a second release removes the newer name too: both holders are still found
  ASSERT_EQ(::unlink((dir + "/fastdds_port7000_el").c_str()), 0);
  files.erase(std::find(files.begin(), files.end(), "fastdds_port7000_el"));
  info = scan_shm(dir, in);
  EXPECT_EQ(info.port_holders[7000], (std::set<int>{talker, self}));
  EXPECT_TRUE(info.missing_ports.empty());

  // a number only one participant announces is not looked up
  in.shared_ports.clear();
  info = scan_shm(dir, in);
  EXPECT_TRUE(info.port_holders.empty());

  // the tool's own process is left out
  in.shared_ports = {7000};
  in.self_pid = self;
  info = scan_shm(dir, in);
  EXPECT_EQ(info.port_holders[7000], std::set<int>{talker});
}

TEST(ShmPortHeldTwice, BothHoldersAndThePidOfThePrefix)
{
  // bytes 4 and 5 of a Fast DDS prefix are the low 16 bits of the pid (238 = ee.00)
  const std::string talker = "01.0f.40.ec.ee.00.64.83.00.00.00.00";
  const std::string listener = "01.0f.40.ec.04.01.2b.ed.00.00.00.00";   // pid 260
  const std::set<uint32_t> talker_ports{7000, 7411};
  const std::set<uint32_t> listener_ports{7000, 7413};
  ShmInfo info;
  info.port_holders[7000] = {238, 260};
  info.port_holders[7411] = {238};
  info.port_holders[7413] = {260};
  EXPECT_TRUE(shm_port_held_twice(info, talker, 7000, talker_ports));
  EXPECT_TRUE(shm_port_held_twice(info, listener, 7000, listener_ports));
  EXPECT_FALSE(shm_port_held_twice(info, talker, 7001, talker_ports));   // not looked up
  // the second holder is a process no discovered participant runs in: only that pid's
  // participant is held twice, not one whose pid holds nothing here (review of #617)
  info.port_holders[7000] = {238, 999};
  EXPECT_TRUE(shm_port_held_twice(info, talker, 7000, talker_ports));
  EXPECT_FALSE(shm_port_held_twice(info, listener, 7000, listener_ports));
  // one holder is no race
  info.port_holders[7000] = {238};
  EXPECT_FALSE(shm_port_held_twice(info, talker, 7000, talker_ports));
  // the prefix keeps 16 bits: a pid that matches them is the participant's only when it
  // holds another of its ports here too (review of #617)
  info.port_holders[7000] = {65536 + 260, 238};
  EXPECT_FALSE(shm_port_held_twice(info, listener, 7000, listener_ports));
  info.port_holders[7413] = {65536 + 260};
  EXPECT_TRUE(shm_port_held_twice(info, listener, 7000, listener_ports));
  // nothing else to tell it by: a participant with no other port
  EXPECT_FALSE(shm_port_held_twice(info, listener, 7000, {7000}));
  // another vendor's prefix has no pid there
  EXPECT_FALSE(
    shm_port_held_twice(info, "01.03.40.ec.04.01.2b.ed.00.00.00.00", 7000, listener_ports));
  EXPECT_FALSE(shm_port_held_twice(info, "", 7000, listener_ports));
}

TEST(ParticipantShmVisibility, FromTheScanResult)
{
  ShmInfo info;
  info.available = true;
  info.checked_ports = {7000, 7001, 16161, 16163, 16165};
  info.missing_ports = {7001, 16163, 16165};   // 16165 could not be probed
  info.unknown_ports = {16165};
  const std::map<uint32_t, size_t> single{};
  const std::map<uint32_t, size_t> shared{{7000, 2}};
  const std::map<uint32_t, size_t> both_shared{{7000, 2}, {16161, 2}};
  // 7000 and 7001 as the ros_discovery_info reader's ports, the rest from the other endpoints
  const std::set<uint32_t> proof{16161, 16163, 16165, 17000};
  using SV = ShmVisibility;

  EXPECT_EQ(participant_shm_visibility({16161}, proof, info, single), SV::Visible);
  EXPECT_EQ(participant_shm_visibility({7000, 16161}, proof, info, single), SV::Visible);
  // a held number announced by two participants: whose lock is it? It leaves the decision
  // to the participant's other ports (#118)
  EXPECT_EQ(participant_shm_visibility({7000, 16161}, proof, info, shared), SV::Visible);
  EXPECT_EQ(participant_shm_visibility({7000, 16161}, proof, info, both_shared), SV::Unprobed);
  // ... unless the participant's own process holds that shared number here: the race of
  // #461 gave it to two participants of this namespace (#616)
  EXPECT_EQ(
    participant_shm_visibility({7000, 16161}, proof, info, both_shared, {16161}), SV::Visible);
  // held twice proves only a held proof port, never a missing one or the reader's 7000+
  EXPECT_EQ(
    participant_shm_visibility({7000, 16163}, proof, info, both_shared, {16163}),
    SV::NotVisible);
  EXPECT_EQ(participant_shm_visibility({7000}, proof, info, shared, {7000}), SV::Unprobed);
  // the reader's 7000+ number proves nothing: any participant of the namespace may hold it
  EXPECT_EQ(participant_shm_visibility({7000}, proof, info, single), SV::Unprobed);
  EXPECT_EQ(participant_shm_visibility({7000}, {}, info, single), SV::Unprobed);
  // one missing port is enough, even next to a held one of its own
  EXPECT_EQ(participant_shm_visibility({7000, 16163}, proof, info, shared), SV::NotVisible);
  EXPECT_EQ(participant_shm_visibility({16161, 16163}, proof, info, single), SV::NotVisible);
  EXPECT_EQ(participant_shm_visibility({16161, 7001}, proof, info, single), SV::NotVisible);
  // an unreadable lock or a port that was not probed decides nothing, even next to a held one
  EXPECT_EQ(participant_shm_visibility({16165}, proof, info, single), SV::Unprobed);
  EXPECT_EQ(participant_shm_visibility({16161, 16165}, proof, info, single), SV::Unprobed);
  EXPECT_EQ(participant_shm_visibility({16161, 17000}, proof, info, single), SV::Unprobed);
  EXPECT_EQ(participant_shm_visibility({}, proof, info, single), SV::Unprobed);
  EXPECT_EQ(participant_shm_visibility({16161}, proof, ShmInfo{}, single), SV::Unprobed);
}

TEST_F(FakeShmDir, ExplanationsExistForShmWarnings)
{
  // codes must be documented for --explain / reason_code_descriptions
  for (const char * code : {"shm-stale-files", "shm-nearly-full", "shm-not-visible"}) {
    EXPECT_NE(explain(code), "(no description)") << code;
  }
}

TEST_F(FakeShmDir, HeldPortLocksOfThisProcess)
{
  locked("fastdds_port7421");
  const auto held = held_port_locks();
  ASSERT_TRUE(held.has_value());
  EXPECT_EQ(held->count(7421), 1u);
}

TEST_F(FakeShmDir, PortLockOpenWithoutTheLockIsNotOurs)
{
  // Fast DDS's zombie test opens the lock of a port it writes to for a moment and fails to
  // take it while the listener lives: a reader's port then looked like the tool's own and
  // the pair like an IPC split (#416).
  file("fastdds_port7423_el", 0);
  const int probe = ::open((dir + "/fastdds_port7423_el").c_str(), O_RDONLY);
  ASSERT_GE(probe, 0);
  locked("fastdds_port7425");
  const auto held = held_port_locks();
  ::close(probe);
  ASSERT_TRUE(held.has_value());
  EXPECT_EQ(held->count(7423), 0u);
  EXPECT_EQ(held->count(7425), 1u);
}

TEST(HeldPortLocks, OnlyFlockedFdsWhereFdinfoIsThere)
{
  char fd_tmpl[] = "/tmp/ftv_fd_XXXXXX";
  char info_tmpl[] = "/tmp/ftv_fdinfo_XXXXXX";
  ASSERT_NE(::mkdtemp(fd_tmpl), nullptr);
  ASSERT_NE(::mkdtemp(info_tmpl), nullptr);
  const std::string fd_dir = fd_tmpl;
  const std::string info_dir = info_tmpl;
  const std::vector<std::pair<std::string, std::string>> links = {
    {"3", "/dev/shm/fastdds_port7411_el"},   // locked
    {"4", "/dev/shm/fastdds_port7413_el"},   // open for a zombie test
    {"5", "/dev/shm/fastdds_port7415_el"},   // no fdinfo: counted
  };
  const std::map<std::string, std::string> fdinfo = {
    {"3", "pos:\t0\nflags:\t0100000\nmnt_id:\t1\nino:\t2\n"
      "lock:\t1: FLOCK  ADVISORY  WRITE 42 00:8a:2 0 EOF\n"},
    {"4", "pos:\t0\nflags:\t0100000\nmnt_id:\t1\nino:\t3\n"},
  };
  for (const auto & [fd, target] : links) {
    ASSERT_EQ(::symlink(target.c_str(), (fd_dir + "/" + fd).c_str()), 0);
  }
  for (const auto & [fd, text] : fdinfo) {
    std::ofstream(info_dir + "/" + fd) << text;
  }
  const auto held = held_port_locks(fd_dir, info_dir);
  for (const auto & l : links) {
    ::unlink((fd_dir + "/" + l.first).c_str());
  }
  for (const auto & kv : fdinfo) {
    ::unlink((info_dir + "/" + kv.first).c_str());
  }
  ::rmdir(fd_dir.c_str());
  ::rmdir(info_dir.c_str());
  ASSERT_TRUE(held.has_value());
  EXPECT_EQ(*held, (std::set<uint32_t>{7411, 7415}));
}

TEST(HeldPortLocks, OnlyPortLockFiles)
{
  char tmpl[] = "/tmp/ftv_fd_XXXXXX";
  ASSERT_NE(::mkdtemp(tmpl), nullptr);
  const std::string dir = tmpl;
  const std::vector<std::pair<std::string, std::string>> links = {
    {"3", "/dev/shm/fastrtps_port7411_el"},
    {"4", "/dev/shm/fastdds_port17915_el"},
    {"5", "/dev/shm/fastrtps_port7413"},              // the port itself, not its lock
    {"6", "/dev/shm/fastrtps_port7400_sl"},           // multicast shared lock
    {"7", "/dev/shm/fastrtps_aaaa_el"},               // segment lock
    {"8", "/dev/shm/fastrtps_port7417_el (deleted)"},
    {"9", "socket:[12345]"},
  };
  for (const auto & [fd, target] : links) {
    ASSERT_EQ(::symlink(target.c_str(), (dir + "/" + fd).c_str()), 0);
  }
  const auto held = held_port_locks(dir, dir + "/no-fdinfo");   // every lock file counts
  for (const auto & l : links) {
    ::unlink((dir + "/" + l.first).c_str());
  }
  ::rmdir(dir.c_str());
  ASSERT_TRUE(held.has_value());
  EXPECT_EQ(*held, (std::set<uint32_t>{7411, 17915}));
  EXPECT_FALSE(held_port_locks(dir).has_value());   // no such directory
}

TEST(ScanShm, RegularFileIsNotADirectory)
{
  char tmpl[] = "/tmp/ftv_shm_file_XXXXXX";
  int fd = ::mkstemp(tmpl);
  ASSERT_GE(fd, 0);
  ::close(fd);
  auto info = scan_shm(tmpl, ShmScanInput{});   // statvfs works, opendir does not
  EXPECT_TRUE(info.available);
  EXPECT_FALSE(info.listed);   // no segment visibility without a listing
  EXPECT_EQ(info.segments, 0u);
  ::unlink(tmpl);
}

TEST(ScanShm, CapacityWarning)
{
  ShmInfo info;
  info.total_bytes = 1000; info.used_bytes = 100; info.free_bytes = 900;
  add_capacity_warning(info);
  EXPECT_TRUE(has(info.warnings, "shm-nearly-full"));   // 900 bytes free < 16 MiB
  info.warnings.clear();
  info.total_bytes = 64ull << 20; info.used_bytes = 10ull << 20; info.free_bytes = 54ull << 20;
  add_capacity_warning(info);
  EXPECT_TRUE(info.warnings.empty());
  info.used_bytes = 60ull << 20; info.free_bytes = 4ull << 20;   // < 16 MiB free
  add_capacity_warning(info);
  EXPECT_TRUE(has(info.warnings, "shm-nearly-full"));
  info.warnings.clear();
  // 93 % used
  info.total_bytes = 16ull << 30;
  info.used_bytes = 15ull << 30;
  info.free_bytes = 1ull << 30;
  add_capacity_warning(info);
  EXPECT_TRUE(has(info.warnings, "shm-nearly-full"));
  info.warnings.clear();
  info.total_bytes = 0;
  add_capacity_warning(info);
  EXPECT_TRUE(info.warnings.empty());
}

TEST(ScanShm, CapacityWarningForTheProfilesSegment)   // #252
{
  ShmInfo info;
  info.total_bytes = 1ull << 30; info.used_bytes = 900ull << 20; info.free_bytes = 124ull << 20;
  add_capacity_warning(info);
  EXPECT_TRUE(info.warnings.empty());   // 124 MiB free, 88 % used
  add_capacity_warning(info, 124ull << 20);
  EXPECT_TRUE(info.warnings.empty());   // one segment still fits
  add_capacity_warning(info, (124ull << 20) + 1);
  EXPECT_TRUE(has(info.warnings, "shm-nearly-full"));
  info.warnings.clear();
  add_capacity_warning(info, 0);   // Fast DDS's own size: the 16 MiB rule alone
  EXPECT_TRUE(info.warnings.empty());
  // scan_shm takes the segment from its input
  char dir[] = "/tmp/ftv_shm_profile_XXXXXX";
  ASSERT_NE(::mkdtemp(dir), nullptr);
  ShmScanInput in;
  in.profile_segment_bytes = UINT64_MAX;
  const auto scanned = scan_shm(dir, in);
  EXPECT_TRUE(has(scanned.warnings, "shm-nearly-full"));
  ::rmdir(dir);
}

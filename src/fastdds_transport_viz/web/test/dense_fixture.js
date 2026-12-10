// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
// A synthetic document with one dense process (#499): 21 nodes of one process that talk to each
// other over 43 arrows (a ring, a second ring two nodes on, and a self loop), 4 of them
// warnings, plus three nodes of their own processes that each talk to one of the 21. Two of the
// node names have 48 characters and differ only at their end. Stands in for the nav2 stack, whose
// real data is not committed.
'use strict';

const HEAD = '01.0f.ba.00.1a.00';
const HOST_ID = '010fba00';
const PROCESS = 'aa.01';

/** Participant GUID prefix: `proc` (two bytes) names the process, `n` the participant in it. */
const prefixOf = (proc, n) => `${HEAD}.${proc}.${String(n).padStart(2, '0')}.00.00.00`;

/** The names of the 21 nodes of the dense process; the first two are 48 characters long. */
function denseNodeNames() {
  const names = ['/bt_navigator_navigate_through_poses_rclcpp_node', '/bt_navigator_navigate_through_poses_rclcpp_nod2'];
  for (let i = 2; i < 21; i++) names.push(`/node_${i}`);
  return names;
}

function endpoint(node, prefix, topic, kind, n, process) {
  const guid = `${prefix}|00.00.${String(n).padStart(2, '0')}.${kind === 'w' ? '03' : '04'}`;
  return {
    guid, dds_topic: `rt${topic}`, dds_type: 'std_msgs::msg::dds_::String_', host: 'local', host_id: HOST_ID, host_name: '',
    multicast_locators: [], node, participant_guid_prefix: prefix, process, qos: { reliability: 'RELIABLE' },
    ros_topic: topic, ros_type: 'std_msgs/msg/String', unicast_locators: [{ address: '', kind: 'SHM', port: 7413 }],
  };
}

/**
 * The document; the first `warnings` (default 4) of the 43 inside arrows carry a warning. With `clock`, a node of
 * its own process also publishes /clock to all 21 nodes (21 pairs, one bundle per node pair, one frame edge when folded).
 */
function denseDocument({ warnings = 4, clock = false, proc = PROCESS, pid = '72', tag = '' } = {}) {
  const names = denseNodeNames().map(name => name + tag);
  const nodes = names.map((name, i) => ({ name, prefix: prefixOf(proc, i), process: pid }));
  const singles = ['/lone_a', '/lone_b', '/lone_c'].map((name, i) => ({ name: name + tag, prefix: prefixOf(`${tag ? 'be' : 'bb'}.0${i}`, 0), process: String((tag ? 110 : 100) + i) }));
  const links = [];   // [writer, reader]
  for (let i = 0; i < 21; i++) links.push([nodes[i], nodes[(i + 1) % 21]], [nodes[i], nodes[(i + 2) % 21]]);
  links.push([nodes[0], nodes[0]]);
  singles.forEach((s, i) => links.push([nodes[3 + i], s]));
  const topics = links.map(([w, r], i) => {
    const topic = `/t${i}${tag}`;
    const n = i + 1;
    const warn = i < warnings;
    const writer = endpoint(w.name, w.prefix, topic, 'w', n, w.process);
    const reader = endpoint(r.name, r.prefix, topic, 'r', n, r.process);
    return {
      topic, dds_topic: `rt${topic}`, type: 'std_msgs/msg/String', is_ros_topic: true, latency_s: null, lost_packets: null,
      resent_datas: null, throughput_bytes_per_s: null, unmatched_reasons: [],
      writers: [writer], readers: [reader],
      pairs: [{
        confidence: 'certain', locator: null, measured: { available: false, delivered: false, locators: [], packets: 0, bytes: 0 },
        problem_codes: warn ? ['shm-ipc-namespace-split'] : [], reasons: [], transport: 'SHM',
        warnings: warn ? ['shm-ipc-namespace-split'] : [],
        writer_guid: writer.guid, reader_guid: reader.guid, writer_host: 'local', reader_host: 'local',
        writer_node: w.name, reader_node: r.name,
      }],
    };
  });
  if (clock) {
    const src = { name: '/clock_src', prefix: prefixOf('cc.00', 0), process: '200' };
    const writer = endpoint(src.name, src.prefix, '/clock', 'w', 90, src.process);
    const readers = nodes.map((r, i) => endpoint(r.name, r.prefix, '/clock', 'r', 91 + i, r.process));
    topics.push({
      topic: '/clock', dds_topic: 'rt/clock', type: 'std_msgs/msg/String', is_ros_topic: true, latency_s: null, lost_packets: null,
      resent_datas: null, throughput_bytes_per_s: null, unmatched_reasons: [],
      writers: [writer], readers,
      pairs: readers.map((reader, i) => ({
        confidence: 'certain', locator: null, measured: { available: false, delivered: false, locators: [], packets: 0, bytes: 0 },
        problem_codes: [], reasons: [], transport: 'SHM', warnings: [],
        writer_guid: writer.guid, reader_guid: reader.guid, writer_host: 'local', reader_host: 'local',
        writer_node: src.name, reader_node: nodes[i].name,
      })),
    });
  }
  return {
    schema_version: 1, domain: 0, local_host_id: HOST_ID, observation_seconds: 6, observed_at: '2026-09-18T23:51:18Z',
    discovery: { complete: true }, topics,
    // the first (long-named) node announced itself a discovery client: its box carries a `client` tag
    participants: [{
      guid_prefix: nodes[0].prefix, host_id: HOST_ID, host: 'local', host_name: '', own: false,
      discovery_protocol: 'CLIENT', name: '/', vendor: 'eProsima',
      metatraffic_locators: [{ kind: 'UDPv4', address: '127.0.0.1', port: 7410 }],
      discovery_server: null, shm_visibility: 'unprobed', shm_ports: [],
    }],
  };
}

module.exports = { denseDocument, denseNodeNames, PROCESS };

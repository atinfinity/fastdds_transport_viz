#!/usr/bin/env bash
# Multi-container integration tests (run on the Docker host, not inside a container).
#
#   scripts/integration_test.sh [<scenario>|all|<k>of<n>]        default: multi_container
#   scripts/integration_test.sh list [<scenario>|all|<k>of<n>]   print the names only
#
# `all` runs every scenario in sequence, `1of2` the first half of that sequence.
#
#   multi_container        talker and listener in two bridged containers (separate
#                          network and IPC namespaces => different Fast DDS host ids).
#                          Expect /chatter = UDPv4, reason "different-host".
#   secured_multi_container  same under DDS Security, with an enclave for each node and for
#                          the tool (#649). Expect /chatter = UDPv4, two hosts, and without
#                          credentials no endpoint but a warning that says so.
#   stats_multi_container  same, nodes started with FASTDDS_STATISTICS and transport_viz
#                          run with --stats. Expect measured UDPv4 and two different
#                          PHYSICAL_DATA host names.
#   rate_stats             one container with rate_load pairs of three kinds (SHM between two
#                          processes, Fast DDS intraprocess in one process, shown as SHM
#                          without traffic, and data-sharing) at 10, 100 and
#                          1000 Hz, transport_viz --stats alongside (skipped on Humble). Expect
#                          the HZ column (delivered_per_s) within 3 % of the nominal rate for
#                          every pair (#143); a lower bound is accepted between 0.9 and
#                          1.03 times the rate (runner stalls at 1000 Hz, #186).
#   intra_process          one container with a single `rate_load both` process: writer and
#                          reader in one process, which Fast DDS delivers intra-process and
#                          never sends. Expect the pair's reason "intra-process", a `--stats`
#                          run that stops on "settled" with no warning on stderr (bar the
#                          one on FASTRTPS_DEFAULT_PROFILES_FILE, #327 #329) and
#                          stats.measurable_pairs 0, and the same reason without --stats
#                          (every distribution, #201).
#   stats_loss_multi_container  same with NET_ADMIN and a 20 Hz talker; tc netem drops 30% of
#                          one node's packets to the other at a time (skipped on Humble).
#                          Expect no lost packets on /chatter while the listener drops, lost
#                          packets and rtps-packets-lost while the talker does (RTPS_LOST,
#                          #122).
#   hostnet_shm            talker and listener in two containers that share the Docker
#                          host's network and IPC namespaces (same host id, same
#                          /dev/shm). Expect /chatter = SHM, reason "same-host-guid".
#   hostnet_noipc_shm      talker and listener in one container on the host network without
#                          the host IPC namespace (the tool's host id, another /dev/shm);
#                          transport_viz in `hostnet`. Expect /chatter = SHM and
#                          shm-not-visible with every SHM port of the nodes missing.
#   hostnet_split_shm      talker and listener in two containers on the host network, an
#                          IPC namespace each (same host id, two /dev/shm); transport_viz in
#                          `hostnet`. Expect /chatter = NONE, shm-ipc-namespace-split and
#                          shm-port-collision (both take the same SHM port number).
#   hostnet_split_shm_visible  the same with a node started before the talker in its
#                          container and transport_viz in the talker's IPC namespace (Jazzy
#                          or newer; skipped on Humble). Expect /chatter = NONE,
#                          shm-reader-port-not-visible and no shm-port-collision.
#   hostnet_split_shm_shared_port  the same view with a node started first in each container
#                          and a second one in the listener's, which takes the talker's 7000+
#                          number (Jazzy or newer; skipped on Humble). Expect /chatter = NONE,
#                          shm-reader-port-not-visible and no shm-port-collision (#118).
#   hostnet_split_stats    hostnet_split_shm with FASTDDS_STATISTICS and transport_viz --stats
#                          (skipped on Humble, which has no statistics module). Expect the
#                          writer's statistics (they no longer go over SHM into its own
#                          /dev/shm), /chatter = NONE, measured SHM traffic, not delivered.
#   hostnet_split_datasharing  bounded_pub and bounded_sub with data-sharing in two containers
#                          on the host network, an IPC namespace each; transport_viz in
#                          `hostnet`. Expect /bounded = NONE, shm-ipc-namespace-split,
#                          datasharing-qos-enabled-both and shm-port-collision.
#   hostnet_split_datasharing_udp  the same with FASTDDS_BUILTIN_TRANSPORTS=UDPv4 and
#                          transport_viz in the publisher's IPC namespace (skipped on Humble).
#                          Expect /bounded = NONE, shm-ipc-namespace-split and
#                          datasharing-reader-segment-not-visible, no SHM reason.
#   large_data_tcp         bridged containers with FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA
#                          (UDPv4 discovery, TCPv4 + SHM user data) and statistics.
#                          Expect /chatter = TCPv4, "common-tcpv4-locator", measured TCPv4.
#   udpv6_multi_container  bridged containers (the project network has IPv6) with
#                          FASTDDS_BUILTIN_TRANSPORTS=DEFAULTv6. Expect /chatter = UDPv6.
#   easy_mode_shm          hostnet containers with ROS2_EASY_MODE=127.0.0.1 (Fast DDS 3.2+:
#                          ROS_DISTRO=kilted|lyrical|rolling; skipped otherwise). One Discovery
#                          Server per host, P2P transport. Expect /chatter = SHM, no multicast.
#   easy_mode_tcp          bridged containers with fixed addresses, ROS2_EASY_MODE pointing at
#                          the talker's (Fast DDS 3.2+, skipped otherwise); transport_viz runs
#                          on the talker's host with --stats. Expect /chatter = TCPv4,
#                          "common-tcpv4-locator", measured TCPv4, no multicast.
#   record_flip            one container; the talker is restarted with
#                          FASTDDS_BUILTIN_TRANSPORTS=UDPv4 and back while transport_viz_web
#                          --record (--interval 1, --stats except on Humble) records.
#                          Expect every line a document, /chatter SHM -> UDPv4 -> SHM and
#                          frames with `changes` (#82).
#
# transport_viz always runs in a third container on the same scope as the nodes.
# Results are written to ${TMPDIR:-/tmp}/transport_viz_<scenario>.json.
set -euo pipefail
cd "$(dirname "$0")/.."

# Every scenario, in the order `all` runs them. A shard is a run of neighbours in it, so the
# shards of one <n> cover it once.
scenarios=(
  multi_container stats_multi_container stats_loss_multi_container rate_stats
  intra_process hostnet_shm hostnet_noipc_shm hostnet_split_shm
  hostnet_split_shm_visible hostnet_split_shm_shared_port hostnet_split_stats
  hostnet_split_datasharing hostnet_split_datasharing_udp large_data_tcp
  udpv6_multi_container secured_multi_container easy_mode_shm easy_mode_tcp record_flip
)

# select_scenarios <scenario|all|<k>of<n>>: print the names it stands for, one per line
select_scenarios() {
  local name i k=1 n=1 count=${#scenarios[@]}
  if [[ "$1" =~ ^([1-9][0-9]*)of([1-9][0-9]*)$ ]]; then
    k="${BASH_REMATCH[1]}" n="${BASH_REMATCH[2]}"
    if ((k > n || n > count)); then return 1; fi
  elif [[ "$1" != all ]]; then
    for name in "${scenarios[@]}"; do
      if [[ "$name" == "$1" ]]; then echo "$name"; return 0; fi
    done
    return 1
  fi
  for ((i = count * (k - 1) / n; i < count * k / n; i++)); do echo "${scenarios[i]}"; done
}

list_only=no
if [[ "${1:-}" == list ]]; then list_only=yes; shift; set -- "${1:-all}"; fi
if ! selected="$(select_scenarios "${1:-multi_container}")"; then
  echo "usage: $0 [list] [<scenario>|all|<k>of<n>], the scenarios: ${scenarios[*]}" >&2
  exit 2
fi
if [[ "$list_only" == yes ]]; then echo "$selected"; exit 0; fi
# a leftover network of another project on a subnet of compose.yaml fails every scenario
python3 scripts/check_compose_subnets.py || exit 1
mapfile -t to_run <<< "$selected"
out_dir="${TMPDIR:-/tmp}"
run_containers=()

cleanup() {
  if ((${#run_containers[@]})); then docker rm -f "${run_containers[@]}" >/dev/null 2>&1 || true; fi
  run_containers=()
  docker compose down --remove-orphans >/dev/null 2>&1 || true
}

# Every detached node started so far must still be alive when the tool runs; a node that
# died (#171: demo_nodes_cpp on stale base packages) would otherwise only show as an empty
# document. The nodes are started without --rm so that their output survives for this.
require_running() {
  local name ok=0
  for name in ${run_containers[@]+"${run_containers[@]}"}; do
    if [[ "$(docker inspect -f '{{.State.Running}}' "$name" 2>/dev/null)" != true ]]; then
      echo "ERROR: container $name is not running; its output:" >&2
      docker logs "$name" 2>&1 | tail -20 >&2 || true
      ok=1
    fi
  done
  return $ok
}
trap cleanup EXIT

build() {
  docker compose build dev >/dev/null
  echo "== building workspace"
  # In `hostnet`, not `dev`: host-network nodes started right after a container left the
  # project bridge announced the bridge address (172.28.0.1) and got another Fast DDS host
  # id (a hash of the interface addresses) than the transport_viz started a few seconds
  # later, so the hostnet scenarios saw two hosts over UDPv4 instead of SHM. The image's
  # colcon defaults build into build/<distro>/, which every container's entrypoint sources.
  docker compose run --rm hostnet bash -c \
    "colcon build --symlink-install > /dev/null && echo build ok"
}

# run_viz <service> <output file> [transport_viz args...]; VIZ_ENV holds extra -e flags
VIZ_ENV=()
run_viz() {
  local service="$1" out="$2"; shift 2
  require_running
  echo "== running transport_viz ($service) $*"
  docker compose run --rm -T ${VIZ_ENV[@]+"${VIZ_ENV[@]}"} "$service" \
    ros2 run fastdds_transport_viz transport_viz --json --timeout 6 --quiet 0 "$@" > "$out"
  jq '.topics[] | select(.topic=="/chatter" or .topic=="/bounded") | .pairs[] | {transport, measured: .measured.transports, reasons, warnings, writer_host, reader_host}' "$out"
}

# start_hostnet <name> <ros2 run args...>: detached one-off container on host net/IPC,
# removed by cleanup (not --rm, see require_running)
start_hostnet() {
  local name="$1"; shift
  docker compose run -d --name "$name" hostnet ros2 run "$@" >/dev/null
  run_containers+=("$name")
}

assert() {  # assert <scenario> <json file>
  python3 - "$1" "$2" <<'PY'
import json, sys
scenario, path = sys.argv[1], sys.argv[2]
doc = json.load(open(path))


def topic_doc(name):
    found = [t for t in doc['topics'] if t['topic'] == name]
    assert found, f"no {name} topic in the document; topics: {[t['topic'] for t in doc['topics']]}"
    return found[0]


topic = '/bounded' if scenario.startswith('hostnet_split_datasharing') else '/chatter'
if scenario.startswith('rate_stats_') or scenario.startswith('intra_process'):
    chatter, p = None, None   # its own topics, checked below
else:
    chatter = topic_doc(topic)
    assert len(chatter['pairs']) == 1, chatter
    p = chatter['pairs'][0]
if scenario == 'hostnet_noipc_shm' or scenario.startswith('hostnet_split_'):
    # nodes whose ros_discovery_info goes into another /dev/shm than the tool's: their names
    # come from the tool's own UDP reader (#112)
    names = ('/bounded_pub', '/bounded_sub') if topic == '/bounded' else ('/talker', '/listener')
    assert (p['writer_node'], p['reader_node']) == names, p
if scenario == 'multi_container':
    assert p['transport'] == 'UDPv4', p
    assert 'different-host' in p['reasons'], p
    assert p['writer_host'] != p['reader_host'], p
    # the nodes' /dev/shm is not the tool's (separate IPC namespaces)
    shm = doc['shm']
    assert shm['available'] and not shm['nodes_visible'], shm
    assert shm['other_host_participants'] >= 2 and shm['checked_ports'] == [], shm
    assert 'shm-not-visible' in shm['warnings'], shm
    print('PASS: /chatter across bridged containers uses UDPv4 (different-host); shm-not-visible reported')
elif scenario == 'secured_multi_container':
    assert p['transport'] == 'UDPv4', p
    assert p['confidence'] == 'certain', p
    assert 'different-host' in p['reasons'], p
    assert p['writer_host'] != p['reader_host'], p
    assert (p['writer_node'], p['reader_node']) == ('/talker', '/listener'), p
    print('PASS: secured /chatter across bridged containers uses UDPv4 (different-host)')
elif scenario == 'stats_multi_container':
    assert doc['stats']['enabled'] and doc['stats']['samples'] > 0, doc['stats']
    assert p['transport'] == 'UDPv4', p
    assert 'different-host' in p['reasons'], p
    assert p['measured']['transports'] == ['UDPv4'], p
    assert 'measured-udpv4-traffic' in p['reasons'], p
    assert 'measured-transport-mismatch' not in p['warnings'], p
    w, r = chatter['writers'][0], chatter['readers'][0]
    assert w['host_name'] and r['host_name'], (w, r)
    assert w['host_name'].split(':')[0] != r['host_name'].split(':')[0], (w, r)
    assert p['writer_host'] == w['host_name'].split(':')[0], (p, w)
    # the statistics sources are the two nodes: not the tool, not a peer only named in a sample (#113)
    assert set(doc['stats']['participants_with_stats']) == {
        w['participant_guid_prefix'], r['participant_guid_prefix']}, (w, r, doc['stats'])
    print(f"PASS: --stats measured UDPv4 between hosts {p['writer_host']} and {p['reader_host']}")
elif scenario.startswith('rate_stats_'):
    hz = float(scenario.split('_')[-1])
    # the same-process pair has no transport of its own: Fast DDS delivers it inside the
    # participant, the tool shows the SHM locators both announce and no traffic on them
    expect = {'/rate_shm': ('SHM', ['SHM']), '/rate_intra': ('SHM', []),
              '/rate_ds': ('DATA_SHARING', None)}
    for name, (transport, measured) in expect.items():
        t = topic_doc(name)
        assert len(t['pairs']) == 1, t
        q = t['pairs'][0]
        assert q['transport'] == transport, q
        m = q['measured']
        if measured is not None:
            assert m['transports'] == measured, (name, m['transports'])
        assert m['delivered'], q
        # the same-process pair says why no packet was measured, the others do not (#201)
        assert ('intra-process' in q['reasons']) == (name == '/rate_intra'), q
        assert 'delivered-without-measured-traffic' not in q['warnings'], q
        assert isinstance(m['delivered_per_s'], (int, float)), m
        if m['delivered_per_s_lower_bound']:
            # the load's statistics writer is keep-last 10, ~10 ms of slack at 1000 Hz:
            # a stall of the shared CI runner loses samples and the tool says `>=`, which is
            # honest as long as the bound is below the rate and not far below it (#186)
            assert 0.9 * hz <= m['delivered_per_s'] <= 1.03 * hz, (name, m['delivered_per_s'], hz)
        else:
            assert abs(m['delivered_per_s'] - hz) <= 0.03 * hz, (name, m['delivered_per_s'], hz)
        assert m['delivered_per_s_window_s'] == doc['observation_seconds'], m
        bound = '>= ' if m['delivered_per_s_lower_bound'] else ''
        print(f"PASS: {name} {transport} delivered {bound}{m['delivered_per_s']:.1f}/s at {hz:g} Hz "
              f"over {m['delivered_per_s_window_s']:.1f} s")
elif scenario.startswith('intra_process'):
    # writer and reader of one process: Fast DDS delivers inside the participant and sends
    # nothing, so the pair is explained by the prediction alone (#201)
    t = topic_doc('/rate_intra')
    assert len(t['pairs']) == 1, t
    q = t['pairs'][0]
    assert q['writer_node'] == q['reader_node'], q
    assert 'intra-process' in q['reasons'], q
    assert q['warnings'] == [], q
    stats = doc['stats']
    if scenario == 'intra_process_stats':
        assert stats['enabled'], stats
        # nothing in this system can ever publish an RTPS_SENT sample towards a reader:
        # waiting for one is what burnt --timeout on every run before #201
        assert stats['measurable_pairs'] == 0, stats
        assert doc['discovery']['stopped_on'] == 'settled', doc['discovery']
        assert isinstance(stats['settled_at_s'], (int, float)), stats
        assert stats['settled_at_s'] < doc['observation_seconds'], stats
        # an intra-process pair is not a delivery the tool failed to measure
        assert stats['pairs_delivered'] == 0, stats
        assert stats['pairs_delivered_unmeasured'] == 0, stats
        assert 'rtps-sent-absent' not in stats['warnings'], stats
        assert q['measured']['delivered'], q       # HISTORY_LATENCY still proves the delivery
        assert q['measured']['packets'] == 0, q
        print(f"PASS: the intra-process system settled at {stats['settled_at_s']:.1f} s "
              f"with nothing measurable and no warning")
    else:
        assert not stats['enabled'], stats
        assert doc['discovery']['stopped_on'] == 'quiet', doc['discovery']
        print('PASS: the intra-process pair is named without --stats too')
elif scenario in ('stats_loss_listener_drops', 'stats_loss_talker_drops'):
    # RTPS_LOST is published by the receiving participant: only the talker's drops are the
    # pair's loss, the listener's (its ACKNACKs) are the talker's to report (#122)
    assert doc['stats']['enabled'] and doc['stats']['samples'] > 0, doc['stats']
    assert p['transport'] == 'UDPv4', p
    assert (p['writer_node'], p['reader_node']) == ('/talker', '/listener'), p
    rel = p['measured']['reliability']
    assert rel is not None and rel['lost_packets'] is not None, p   # the listener publishes RTPS_LOST
    w, r = chatter['writers'][0], chatter['readers'][0]
    reports = [l for l in doc['stats']['lost']
               if l['reporter_participant_guid_prefix'] == r['participant_guid_prefix']
               and l['src_participant_guid_prefix'] == w['participant_guid_prefix']]
    if scenario == 'stats_loss_listener_drops':
        assert rel['lost_packets'] == 0, (p, reports)
        assert 'rtps-packets-lost' not in p['warnings'], p
        assert chatter['lost_packets'] == 0, chatter
        print('PASS: the listener dropping its packets to the talker is no loss of /chatter')
    else:
        assert rel['lost_packets'] > 0, (p, reports)
        assert 'rtps-packets-lost' in p['warnings'], p
        assert chatter['lost_packets'] == rel['lost_packets'], chatter
        print(f"PASS: the talker dropping its packets to the listener: /chatter lost {rel['lost_packets']} packets")
elif scenario == 'large_data_tcp':
    assert doc['stats']['enabled'] and doc['stats']['samples'] > 0, doc['stats']
    assert p['transport'] == 'TCPv4', p
    assert 'different-host' in p['reasons'] and 'common-tcpv4-locator' in p['reasons'], p
    assert p['measured']['transports'] == ['TCPv4'], p
    assert 'measured-tcpv4-traffic' in p['reasons'], p
    assert 'measured-transport-mismatch' not in p['warnings'], p
    print(f"PASS: LARGE_DATA across bridged containers uses TCPv4, measured TCPv4 "
          f"({p['measured']['packets']} packets)")
elif scenario == 'udpv6_multi_container':
    assert p['transport'] == 'UDPv6', p
    assert 'different-host' in p['reasons'] and 'common-udpv6-locator' in p['reasons'], p
    print('PASS: DEFAULTv6 across bridged containers uses UDPv6 (different-host)')
elif scenario == 'easy_mode_shm':
    assert p['transport'] == 'SHM', p
    assert 'same-host-guid' in p['reasons'] and 'both-shm-locators' in p['reasons'], p
    for e in chatter['writers'] + chatter['readers']:   # P2P: SHM + TCPv4, no multicast
        assert e['multicast_locators'] == [], e
        assert {l['kind'] for l in e['unicast_locators']} == {'SHM', 'TCPv4'}, e
    servers = [x for x in doc['participants'] if x['discovery_protocol'] == 'SERVER']   # #86
    assert len(servers) == 1 and servers[0]['name'] == 'DiscoveryServerAuto', servers
    for e in chatter['writers'] + chatter['readers']:
        x = next(x for x in doc['participants'] if x['guid_prefix'] == e['participant_guid_prefix'])
        assert x['discovery_server'] == servers[0]['guid_prefix'], x
    print('PASS: Easy Mode on one host uses SHM (same-host-guid); P2P announces no multicast; '
          'one DiscoveryServerAuto serving both nodes')
elif scenario == 'easy_mode_tcp':
    assert doc['stats']['enabled'] and doc['stats']['samples'] > 0, doc['stats']
    assert p['transport'] == 'TCPv4', p
    assert 'different-host' in p['reasons'] and 'common-tcpv4-locator' in p['reasons'], p
    assert p['measured']['transports'] == ['TCPv4'], p
    assert 'measured-tcpv4-traffic' in p['reasons'], p
    assert 'measured-transport-mismatch' not in p['warnings'], p
    for e in chatter['writers'] + chatter['readers']:
        # P2P: TCPv4 (+ SHM on the tool's own host), no multicast
        kinds = {l['kind'] for l in e['unicast_locators']}
        assert e['multicast_locators'] == [] and 'TCPv4' in kinds <= {'SHM', 'TCPv4'}, e
    # #86: one DiscoveryServerAuto per host, every node a client of its own host's server
    servers = [x for x in doc['participants'] if x['discovery_protocol'] == 'SERVER']
    assert len(servers) == 2 and {x['name'] for x in servers} == {'DiscoveryServerAuto'}, servers
    assert len({x['host_id'] for x in servers}) == 2, servers
    for x in servers:
        assert [l['port'] for l in x['metatraffic_locators']] == [7402], x
    by_prefix = {x['guid_prefix']: x for x in doc['participants']}
    for e in chatter['writers'] + chatter['readers']:
        x = by_prefix[e['participant_guid_prefix']]
        assert x['discovery_protocol'] == 'SUPER_CLIENT', x
        assert x['discovery_server'] and by_prefix[x['discovery_server']]['host_id'] == x['host_id'], x
    assert doc['discovery']['observer_protocol'] == 'SUPER_CLIENT' and doc['discovery']['easy_mode'], doc['discovery']
    print(f"PASS: Easy Mode across bridged containers uses TCPv4, measured TCPv4 "
          f"({p['measured']['packets']} packets); P2P announces no multicast; "
          f"two DiscoveryServerAuto, each node a client of its host's")
elif scenario == 'hostnet_shm':
    assert p['transport'] == 'SHM', p
    assert 'same-host-guid' in p['reasons'] and 'both-shm-locators' in p['reasons'], p
    assert 'host-id-match-but-ip-differs' not in p['warnings'], p
    assert p['writer_host'] == p['reader_host'], p
    shm = doc['shm']
    assert shm['available'] and shm['nodes_visible'], shm
    assert 'shm-not-visible' not in shm['warnings'], shm
    assert shm['segments'] - shm['stale_segments'] >= 2, shm   # talker and listener alive
    assert 'shm-ipc-namespace-split' not in p['warnings'], p   # one /dev/shm (#101)
    assert not {'datasharing-reader-segment-not-visible',
                'datasharing-writer-segment-not-visible'} & set(p['reasons']), p   # (#110)
    print('PASS: /chatter across host-network/IPC containers uses SHM (same-host-guid); their segments are visible')
elif scenario == 'hostnet_noipc_shm':
    assert p['transport'] == 'SHM', p
    assert 'same-host-guid' in p['reasons'], p
    shm = doc['shm']
    # same host id, another /dev/shm: none of the nodes' port locks is held here, and
    # the tool's own ports (7000, 7001 on Jazzy+) are not taken for theirs (#51)
    assert shm['available'] and not shm['nodes_visible'], shm
    assert shm['checked_ports'] and shm['missing_ports'] == shm['checked_ports'], shm
    assert shm['other_host_participants'] == 0, shm
    assert 'shm-not-visible' in shm['warnings'], shm
    # talker and listener share that other IPC namespace: no split between them (#101)
    assert 'shm-ipc-namespace-split' not in p['warnings'], p
    print('PASS: host-network nodes in their own IPC namespace: /chatter SHM (same-host-guid), '
          'every SHM port of theirs reported missing')
elif scenario == 'hostnet_split_shm':
    # same host id, an IPC namespace each: Fast DDS selects SHM and loses every sample;
    # both take the same SHM port number (7000 on Jazzy+, the pid-based one on Humble)
    assert p['transport'] == 'NONE' and p['confidence'] == 'certain', p
    assert {'same-host-guid', 'both-shm-locators', 'shm-port-collision'} <= set(p['reasons']), p
    assert p['warnings'] == ['shm-ipc-namespace-split'], p
    assert 'shm-not-visible' in doc['shm']['warnings'], doc['shm']
    print('PASS: host-network talker and listener in separate IPC namespaces: /chatter NONE '
          '(shm-ipc-namespace-split, shm-port-collision)')
elif scenario == 'hostnet_split_shm_visible':
    # from the talker's IPC namespace: its ports are held, the listener's are not
    assert p['transport'] == 'NONE' and p['confidence'] == 'certain', p
    assert {'same-host-guid', 'shm-reader-port-not-visible'} <= set(p['reasons']), p
    assert 'shm-port-collision' not in p['reasons'], p
    assert p['warnings'] == ['shm-ipc-namespace-split'], p
    print('PASS: split seen from the talker\'s IPC namespace: /chatter NONE '
          '(shm-ipc-namespace-split, shm-reader-port-not-visible)')
elif scenario == 'hostnet_split_shm_shared_port':
    # the talker's 7001 is announced by a node in the listener's namespace too; its own port
    # still shows that it listens in the tool's namespace (#118)
    assert p['transport'] == 'NONE' and p['confidence'] == 'certain', p
    assert {'same-host-guid', 'shm-reader-port-not-visible'} <= set(p['reasons']), p
    assert 'shm-port-collision' not in p['reasons'], p
    assert p['warnings'] == ['shm-ipc-namespace-split'], p
    shm = doc['shm']
    assert {7000, 7001} <= set(shm['checked_ports']), shm
    assert 7001 not in shm['missing_ports'], shm   # held here by the talker
    # what the report shows of that (#125): the writer's participant with 7001 held but
    # announced twice and its own port as the proof, the reader's with a port absent here
    by_prefix = {q['guid_prefix']: q for q in doc['participants']}
    by_guid = {e['guid']: e for e in chatter['writers'] + chatter['readers']}
    writer = by_prefix[by_guid[p['writer_guid']]['participant_guid_prefix']]
    reader = by_prefix[by_guid[p['reader_guid']]['participant_guid_prefix']]
    assert writer['shm_visibility'] == 'visible' and not writer['own'], writer
    ports = {sp['port']: sp for sp in writer['shm_ports']}
    assert ports[7001]['lock'] == 'held' and ports[7001]['announced_by'] == 2, writer
    assert not ports[7001]['proof'], writer
    assert any(sp['lock'] == 'held' and sp['proof'] and sp['announced_by'] == 1
               for sp in writer['shm_ports']), writer
    assert reader['shm_visibility'] == 'not-visible', reader
    assert any(sp['lock'] == 'absent' for sp in reader['shm_ports']), reader
    assert any(q['own'] for q in doc['participants']), 'the tool\'s own participants'
    print('PASS: split seen from the talker\'s IPC namespace with its 7000+ number announced '
          'twice: /chatter NONE (shm-ipc-namespace-split, shm-reader-port-not-visible), '
          'participants show 7001 held by 2 and the listener\'s port absent')
elif scenario == 'hostnet_split_stats':
    # the tool (a third IPC namespace) gets the nodes' statistics over UDPv4: its statistics
    # readers announce no SHM locator (#106)
    stats = doc['stats']
    assert stats['enabled'] and stats['samples'] > 0, stats
    w, r = chatter['writers'][0], chatter['readers'][0]
    # exactly the two nodes: not the tool, whose multicast discovery the nodes report in
    # RTPS_LOST, nor a participant only named in a sample (#113)
    assert set(stats['participants_with_stats']) == {
        w['participant_guid_prefix'], r['participant_guid_prefix']}, (w, r, stats)
    assert p['transport'] == 'NONE' and p['confidence'] == 'certain', p
    assert p['warnings'] == ['shm-ipc-namespace-split'], p   # no stats-not-enabled-on-writer
    assert 'measured-shm-traffic' in p['reasons'], p
    m = p['measured']
    assert m['available'] and m['transports'] == ['SHM'] and not m['delivered'], m
    print('PASS: split pair with --stats: the writer\'s statistics arrive, /chatter NONE '
          '(measured SHM traffic, not delivered)')
elif scenario == 'hostnet_split_datasharing':
    # data-sharing pairs on QoS alone: the reader cannot open the writer's history in the
    # other /dev/shm and nothing arrives; both take the same SHM port number (#110)
    assert p['transport'] == 'NONE' and p['confidence'] == 'certain', p
    assert {'same-host-guid', 'datasharing-qos-enabled-both', 'both-shm-locators',
            'shm-port-collision'} <= set(p['reasons']), p
    assert 'datasharing-unverified-by-traffic' not in p['reasons'], p
    assert p['warnings'] == ['shm-ipc-namespace-split'], p
    print('PASS: data-sharing publisher and subscriber in separate IPC namespaces: /bounded NONE '
          '(shm-ipc-namespace-split, datasharing-qos-enabled-both, shm-port-collision)')
elif scenario == 'hostnet_split_datasharing_udp':
    # no SHM locator: from the writer's IPC namespace its history is here and the reader's
    # notification segment is not
    assert p['transport'] == 'NONE' and p['confidence'] == 'certain', p
    assert {'same-host-guid', 'datasharing-qos-enabled-both',
            'datasharing-reader-segment-not-visible'} <= set(p['reasons']), p
    assert not {'both-shm-locators', 'shm-port-collision', 'shm-reader-port-not-visible',
                'shm-writer-port-not-visible'} & set(p['reasons']), p
    assert p['warnings'] == ['shm-ipc-namespace-split'], p
    assert chatter['writers'][0]['datasharing_history_bytes'] > 0, chatter['writers'][0]
    # the evidence behind the reason, per endpoint (#163)
    assert chatter['writers'][0]['datasharing_segment_visibility'] == 'visible', chatter['writers'][0]
    assert chatter['readers'][0]['datasharing_segment_visibility'] == 'not-visible', chatter['readers'][0]
    print('PASS: UDPv4-only data-sharing split seen from the writer\'s IPC namespace: /bounded '
          'NONE (shm-ipc-namespace-split, datasharing-reader-segment-not-visible)')
else:
    sys.exit(f'unknown scenario {scenario}')
PY
}

scenario_multi_container() {
  local out="$out_dir/transport_viz_multi_container.json"
  echo "== starting talker / listener containers"
  docker compose up -d talker listener
  sleep 3
  run_viz dev "$out"
  assert multi_container "$out"
}

scenario_secured_multi_container() {
  local out="$out_dir/transport_viz_secured_multi_container.json" node
  # in the mounted tree, which every container has; the keys are for this run only
  local ks="/ws/build/${ROS_DISTRO:-jazzy}/security_keystore"
  security_env() {  # security_env <enclave>: the -e flags in VIZ_ENV
    VIZ_ENV=(-e ROS_SECURITY_KEYSTORE="$ks" -e ROS_SECURITY_ENABLE=true
      -e ROS_SECURITY_STRATEGY=Enforce -e ROS_SECURITY_ENCLAVE_OVERRIDE="$1")
  }
  echo "== creating a keystore, starting secured talker / listener containers"
  docker compose run --rm -T dev bash -c "rm -rf $ks && ros2 security create_keystore $ks &&
    for e in /talker /listener /viz; do ros2 security create_enclave $ks \$e || exit 1; done" \
    >/dev/null
  for node in talker listener; do
    security_env "/$node"
    docker compose run -d --name "tv_secured_$node" "${VIZ_ENV[@]}" "$node" >/dev/null
    run_containers+=("tv_secured_$node")
  done
  sleep 3
  security_env /viz
  run_viz dev "$out"
  VIZ_ENV=()
  assert secured_multi_container "$out"
  echo "== the same without credentials"
  run_viz dev "$out_dir/transport_viz_secured_no_credentials.json" \
    2> "$out_dir/transport_viz_secured_no_credentials.err"
  cat "$out_dir/transport_viz_secured_no_credentials.err"
  jq -e '[.topics[] | select(.topic == "/chatter")] == []' \
    "$out_dir/transport_viz_secured_no_credentials.json" >/dev/null
  grep -q 'participants use DDS Security and the tool does not' \
    "$out_dir/transport_viz_secured_no_credentials.err"
}

scenario_stats_multi_container() {
  local out="$out_dir/transport_viz_stats_multi_container.json"
  echo "== starting talker_stats / listener_stats containers"
  docker compose up -d talker_stats listener_stats
  sleep 3
  local attempt
  for attempt in 1 2 3; do   # counters need a moment to accumulate
    run_viz dev "$out" --stats
    if assert stats_multi_container "$out"; then return 0; fi
    echo "-- attempt $attempt: statistics incomplete, retrying"
  done
  return 1
}

scenario_stats_loss_multi_container() {
  if [ "${ROS_DISTRO:-jazzy}" = humble ]; then
    echo "SKIP: stats_loss_multi_container needs the Fast DDS statistics module (Jazzy or newer)"
    return 0
  fi
  echo "== starting talker_stats_loss / listener_stats_loss containers"
  docker compose up -d talker_stats_loss listener_stats_loss
  sleep 3
  local phase peer out attempt ok
  for phase in listener talker; do
    if [ "$phase" = listener ]; then peer=talker; else peer=listener; fi
    out="$out_dir/transport_viz_stats_loss_multi_container_$phase.json"
    echo "== dropping 30% of the ${phase}'s packets to the ${peer} (tc netem)"
    # only the packets to the other node: dropping the whole egress also loses the discovery
    # and statistics the tool needs, which a 6 s observation does not always recover from
    docker compose exec -T "${phase}_stats_loss" bash -c "
      set -e
      peer=\$(getent ahostsv4 ${peer}_stats_loss | awk 'NR==1{print \$1}')
      tc qdisc add dev eth0 root handle 1: prio
      tc qdisc add dev eth0 parent 1:3 handle 30: netem loss 30%
      tc filter add dev eth0 parent 1: protocol ip u32 match ip dst \$peer/32 flowid 1:3"
    sleep 2
    ok=
    for attempt in 1 2 3; do   # counters need a moment to accumulate
      run_viz dev "$out" --stats
      if assert "stats_loss_${phase}_drops" "$out"; then ok=1; break; fi
      echo "-- attempt $attempt: statistics incomplete, retrying"
    done
    docker compose exec -T "${phase}_stats_loss" tc qdisc del dev eth0 root
    [ -n "$ok" ] || return 1
  done
}

scenario_rate_stats() {
  if [ "${ROS_DISTRO:-jazzy}" = humble ]; then
    echo "SKIP: rate_stats needs the Fast DDS statistics module (Jazzy or newer)"
    return 0
  fi
  local hz out
  for hz in 10 100 1000; do
    out="$out_dir/transport_viz_rate_stats_$hz.json"
    echo "== rate_load pairs at $hz Hz (SHM, intraprocess, data-sharing) with transport_viz --stats"
    # everything in one container: same host id and /dev/shm; the profile enables
    # statistics and data-sharing AUTO (only the bounded topic qualifies)
    docker compose run --rm -T rate_load bash -c "
      set -e
      ros2 run fastdds_transport_viz rate_load pub --topic /rate_shm --hz $hz > /dev/null 2>&1 &
      ros2 run fastdds_transport_viz rate_load sub --topic /rate_shm > /dev/null 2>&1 &
      ros2 run fastdds_transport_viz rate_load both --topic /rate_intra --hz $hz > /dev/null 2>&1 &
      ros2 run fastdds_transport_viz rate_load pub --topic /rate_ds --hz $hz --bounded > /dev/null 2>&1 &
      ros2 run fastdds_transport_viz rate_load sub --topic /rate_ds --bounded > /dev/null 2>&1 &
      sleep 3
      ros2 run fastdds_transport_viz transport_viz --json --timeout 10 --quiet 0 --stats
      kill %1 %2 %3 %4 %5 2>/dev/null; wait" > "$out"
    jq '.topics[] | select(.topic|startswith("/rate_")) | .topic as $topic | .pairs[] | {topic: $topic, transport, measured: .measured.transports, delivered_per_s: .measured.delivered_per_s, lower_bound: .measured.delivered_per_s_lower_bound, window_s: .measured.delivered_per_s_window_s, reasons}' "$out"
    assert "rate_stats_$hz" "$out"
  done
}

# A system that never sends: Fast DDS delivers between a writer and a reader of one process
# inside the participant, so no RTPS_SENT sample can ever exist for the pair. The tool must
# say so and stop, not wait out --timeout for a packet nobody will send (#201).
run_intra_process() {   # run_intra_process <name> [--stats]
  local name="$1"; shift
  local out="$out_dir/transport_viz_$name.json"
  local err="$out_dir/transport_viz_$name.stderr"
  echo "== rate_load both (writer and reader in one process) with transport_viz $*"
  docker compose run --rm -T rate_load bash -c "
    set -e
    ros2 run fastdds_transport_viz rate_load both --topic /rate_intra --hz 100 > /dev/null 2>&1 &
    sleep 3
    ros2 run fastdds_transport_viz transport_viz --json --timeout 30 --quiet 2 $* 2> /tmp/viz_err
    kill %1 2>/dev/null; wait
    cat /tmp/viz_err >&2" > "$out" 2> "$err"
  # the tool has nothing to warn about here: an intra-process pair is not a lost measurement
  # (the warning on FASTRTPS_DEFAULT_PROFILES_FILE, which compose.yaml sets, is about the
  # environment: on Fast DDS 3.x the tool prints the deprecation in place of rmw_fastrtps, #327,
  # and from rmw_fastrtps_cpp 9.6.3 on, which ignores the variable, says so instead, #329)
  if grep '^warning:' "$err" | grep -v '^warning: FASTRTPS_DEFAULT_PROFILES_FILE is \(used\|set, but\)' \
      | grep -q .; then
    echo "ERROR: transport_viz warned on a system it can fully explain:" >&2
    cat "$err" >&2
    return 1
  fi
  jq '{stopped_on: .discovery.stopped_on, settled_at_s: .stats.settled_at_s,
       measurable_pairs: .stats.measurable_pairs, pairs_delivered: .stats.pairs_delivered,
       pair: (.topics[] | select(.topic == "/rate_intra") | .pairs[0]
              | {transport, reasons, warnings, measured: .measured.transports,
                 delivered: .measured.delivered, packets: .measured.packets})}' "$out"
  assert "$name" "$out"
}

scenario_intra_process() {
  # #201: the settle rule waited for an RTPS_SENT entry the system cannot produce, and every
  # --stats run ended on --timeout with a warning. Only Jazzy or newer has the statistics.
  if [ "${ROS_DISTRO:-jazzy}" != humble ]; then
    run_intra_process intra_process_stats --stats
  else
    echo "SKIP: the --stats half needs the Fast DDS statistics module (Jazzy or newer)"
  fi
  # the reason itself is not a statistics feature: it is on every run and every distribution
  run_intra_process intra_process
}

scenario_large_data_tcp() {
  local out="$out_dir/transport_viz_large_data_tcp.json"
  echo "== starting talker_large_data / listener_large_data containers"
  docker compose up -d talker_large_data listener_large_data
  sleep 3
  VIZ_ENV=(-e FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA)   # the tool needs TCP to receive statistics
  local attempt
  for attempt in 1 2 3; do
    run_viz dev "$out" --stats
    if assert large_data_tcp "$out"; then VIZ_ENV=(); return 0; fi
    echo "-- attempt $attempt: statistics incomplete, retrying"
  done
  VIZ_ENV=()
  return 1
}

scenario_udpv6_multi_container() {
  local out="$out_dir/transport_viz_udpv6_multi_container.json"
  echo "== starting talker_udpv6 / listener_udpv6 containers"
  docker compose up -d talker_udpv6 listener_udpv6
  sleep 3
  VIZ_ENV=(-e FASTDDS_BUILTIN_TRANSPORTS=DEFAULTv6)
  run_viz dev "$out"
  VIZ_ENV=()
  assert udpv6_multi_container "$out"
}

scenario_hostnet_shm() {
  local out="$out_dir/transport_viz_hostnet_shm.json"
  echo "== starting talker / listener on the host network and IPC namespace"
  start_hostnet tv_hostnet_talker demo_nodes_cpp talker
  start_hostnet tv_hostnet_listener demo_nodes_cpp listener
  sleep 3
  run_viz hostnet "$out"
  assert hostnet_shm "$out"
}

scenario_hostnet_noipc_shm() {
  local out="$out_dir/transport_viz_hostnet_noipc_shm.json"
  echo "== starting talker + listener on the host network without the host IPC namespace"
  docker compose up -d pair_hostnet_noipc
  sleep 3
  run_viz hostnet "$out"
  assert hostnet_noipc_shm "$out"
}

scenario_hostnet_split_shm() {
  local out="$out_dir/transport_viz_hostnet_split_shm.json"
  echo "== starting talker and listener on the host network, an IPC namespace each"
  docker compose up -d talker_hostnet_split listener_hostnet_split
  sleep 3
  local attempt
  for attempt in 1 2 3; do   # a node may not announce its SHM locator yet
    run_viz hostnet "$out"
    if assert hostnet_split_shm "$out"; then return 0; fi
    echo "-- attempt $attempt: split not seen yet, retrying"
  done
  return 1
}

# Humble announces only the pid-based SHM port, numbered per IPC namespace: the node started
# first in the talker's namespace would take the listener's number, and a number announced
# by two participants does not say whose lock the tool sees.
scenario_hostnet_split_shm_visible() {
  if [ "${ROS_DISTRO:-jazzy}" = humble ]; then
    echo "SKIP: hostnet_split_shm_visible needs the 7000+ SHM port of Jazzy or newer"
    return 0
  fi
  local out="$out_dir/transport_viz_hostnet_split_shm_visible.json"
  echo "== starting a node and the talker, and the listener, on the host network, an IPC namespace each"
  docker compose up -d talker_hostnet_split_visible listener_hostnet_split
  sleep 6
  local attempt
  for attempt in 1 2 3; do   # a node may not announce its SHM locator yet
    run_viz hostnet_in_talker_ipc "$out"
    if assert hostnet_split_shm_visible "$out"; then return 0; fi
    echo "-- attempt $attempt: split not seen yet, retrying"
  done
  return 1
}

# #118: a second node in the listener's namespace takes the talker's 7000+ number. Humble has no
# such port, and there each participant's only SHM port is numbered per IPC namespace, so the
# talker would have no port of its own to show where it listens.
scenario_hostnet_split_shm_shared_port() {
  if [ "${ROS_DISTRO:-jazzy}" = humble ]; then
    echo "SKIP: hostnet_split_shm_shared_port needs the 7000+ SHM port of Jazzy or newer"
    return 0
  fi
  local out="$out_dir/transport_viz_hostnet_split_shm_shared_port.json"
  echo "== starting a node and the talker, and two nodes and the listener, on the host network, an IPC namespace each"
  docker compose up -d talker_hostnet_split_shared listener_hostnet_split_shared
  sleep 6
  local attempt
  for attempt in 1 2 3; do   # a node may not announce its SHM locator yet
    run_viz hostnet_in_talker_shared_ipc "$out"
    if assert hostnet_split_shm_shared_port "$out"; then return 0; fi
    echo "-- attempt $attempt: split not seen yet, retrying"
  done
  return 1
}

scenario_hostnet_split_stats() {
  if [ "${ROS_DISTRO:-jazzy}" = humble ]; then
    echo "SKIP: hostnet_split_stats needs the Fast DDS statistics module (Jazzy or newer)"
    return 0
  fi
  local out="$out_dir/transport_viz_hostnet_split_stats.json"
  echo "== starting talker_hostnet_split_stats / listener_hostnet_split_stats containers"
  docker compose up -d talker_hostnet_split_stats listener_hostnet_split_stats
  sleep 3
  local attempt
  for attempt in 1 2 3; do   # counters need a moment to accumulate
    run_viz hostnet "$out" --stats
    if assert hostnet_split_stats "$out"; then return 0; fi
    echo "-- attempt $attempt: statistics or split not seen yet, retrying"
  done
  return 1
}

scenario_hostnet_split_datasharing() {
  local out="$out_dir/transport_viz_hostnet_split_datasharing.json"
  echo "== starting bounded_pub and bounded_sub with data-sharing on the host network, an IPC namespace each"
  docker compose up -d bounded_pub_hostnet_split bounded_sub_hostnet_split
  sleep 3
  local attempt
  for attempt in 1 2 3; do   # a node may not announce its SHM locator yet
    run_viz hostnet "$out"
    if assert hostnet_split_datasharing "$out"; then return 0; fi
    echo "-- attempt $attempt: split not seen yet, retrying"
  done
  return 1
}

scenario_hostnet_split_datasharing_udp() {
  if [ "${ROS_DISTRO:-jazzy}" = humble ]; then
    echo "SKIP: hostnet_split_datasharing_udp runs on Jazzy or newer (FASTDDS_BUILTIN_TRANSPORTS, not relied on on Humble)"
    return 0
  fi
  local out="$out_dir/transport_viz_hostnet_split_datasharing_udp.json"
  echo "== starting bounded_pub and bounded_sub with data-sharing over UDPv4 only, an IPC namespace each"
  docker compose up -d bounded_pub_hostnet_split_udp bounded_sub_hostnet_split_udp
  sleep 3
  local attempt
  for attempt in 1 2 3; do   # the endpoints may not be discovered yet
    run_viz hostnet_in_bounded_pub_ipc "$out"
    if assert hostnet_split_datasharing_udp "$out"; then return 0; fi
    echo "-- attempt $attempt: split not seen yet, retrying"
  done
  return 1
}

# Easy Mode needs Fast DDS 3.2+ (ROS 2 Kilted or later); the default jazzy image ignores it.
has_easy_mode() {
  case "${ROS_DISTRO:-jazzy}" in kilted|lyrical|rolling) return 0 ;; *) return 1 ;; esac
}

scenario_easy_mode_shm() {
  local out="$out_dir/transport_viz_easy_mode_shm.json"
  if ! has_easy_mode; then echo "SKIP: easy_mode_shm needs ROS_DISTRO=kilted|lyrical|rolling"; return 0; fi
  echo "== starting talker / listener on the host network in Easy Mode"
  docker compose run -d --name tv_easy_talker -e ROS2_EASY_MODE=127.0.0.1 hostnet \
    ros2 run demo_nodes_cpp talker >/dev/null
  docker compose run -d --name tv_easy_listener -e ROS2_EASY_MODE=127.0.0.1 hostnet \
    ros2 run demo_nodes_cpp listener >/dev/null
  run_containers+=(tv_easy_talker tv_easy_listener)
  sleep 3
  VIZ_ENV=(-e ROS2_EASY_MODE=127.0.0.1)   # the tool must join Easy Mode to see the nodes
  run_viz hostnet "$out" --locators
  VIZ_ENV=()
  assert easy_mode_shm "$out"
}

scenario_easy_mode_tcp() {
  local out="$out_dir/transport_viz_easy_mode_tcp.json"
  if ! has_easy_mode; then echo "SKIP: easy_mode_tcp needs ROS_DISTRO=kilted|lyrical|rolling"; return 0; fi
  echo "== starting talker_easy_mode / listener_easy_mode containers"
  docker compose up -d talker_easy_mode listener_easy_mode
  sleep 3
  # The tool runs on the talker's host (docs/how-it-works.md, Easy Mode): a host's Discovery
  # Server relays an endpoint only once it has resolved its type, which a host without a
  # node of that type never manages.
  local attempt
  for attempt in 1 2 3; do
    echo "== running transport_viz (talker_easy_mode) --stats"
    docker compose exec -T talker_easy_mode /entrypoint.sh \
      ros2 run fastdds_transport_viz transport_viz --json --timeout 6 --quiet 0 --stats --locators > "$out"
    jq '.topics[] | select(.topic=="/chatter") | .pairs[] | {transport, measured: .measured.transports, reasons, warnings, writer_host, reader_host}' "$out"
    if assert easy_mode_tcp "$out"; then return 0; fi
    echo "-- attempt $attempt: statistics incomplete, retrying"
  done
  return 1
}

# A recording of a transport change (#82): the talker restarted with UDPv4 only and back,
# recorded the way docs/web-viewer.md says (transport_viz_web --record). Every line must be a
# document and /chatter must go SHM -> UDPv4 -> SHM with `changes` on the frames that say so.
# The Jazzy capture is the viewer's web/sample/recording.jsonl (web/sample/README.md).
scenario_record_flip() {
  local rec="$out_dir/transport_viz_record_flip.jsonl" service=talker_stats stats=--stats
  if [ "${ROS_DISTRO:-jazzy}" = humble ]; then service=dev; stats=; fi   # no statistics module
  echo "== talker SHM -> UDPv4 -> SHM, recorded by transport_viz_web --record ${stats}"
  # one container: same host id and /dev/shm, so the pair is SHM unless the talker has no SHM
  # the executables themselves, not `ros2 run`: a background job of a non-interactive shell
  # ignores SIGINT, and `ros2 run` forwards SIGTERM only on Lyrical or newer (#195)
  docker compose run --rm -T "$service" bash -c "
    set -e
    demo=\$(ros2 pkg prefix demo_nodes_cpp)/lib/demo_nodes_cpp
    web=\$(ros2 pkg prefix fastdds_transport_viz)/lib/fastdds_transport_viz/transport_viz_web
    \$demo/listener > /dev/null 2>&1 &
    listener=\$!
    \$demo/talker > /dev/null 2>&1 &
    talker=\$!
    sleep 3
    \$web --port 0 --record /tmp/rec.jsonl --interval 1 --topic '^/chatter\$' $stats > /dev/null 2> /tmp/web.err &
    recorder=\$!
    sleep 10
    kill \$talker; wait \$talker || true
    FASTDDS_BUILTIN_TRANSPORTS=UDPv4 \$demo/talker > /dev/null 2>&1 &
    talker=\$!
    sleep 10
    kill \$talker; wait \$talker || true
    \$demo/talker > /dev/null 2>&1 &
    talker=\$!
    sleep 10
    kill \$recorder; wait \$recorder || true
    kill \$talker \$listener; wait || true
    cat /tmp/web.err >&2
    cat /tmp/rec.jsonl" > "$rec"
  python3 - "$rec" "$stats" <<'PY'
import json, sys
path, stats = sys.argv[1], sys.argv[2]
lines = [line for line in open(path) if line.strip()]
docs = [json.loads(line) for line in lines]   # every line a document: --record wrote nothing else
assert len(docs) >= 10, f'{len(docs)} frames'
assert all(d['schema_version'] == 1 for d in docs)
seen = []
for d in docs:
    pairs = [p for t in d['topics'] if t['topic'] == '/chatter' for p in t['pairs']]
    if len(pairs) == 1 and (not seen or seen[-1] != pairs[0]['transport']):
        seen.append(pairs[0]['transport'])
print('/chatter transports:', ' -> '.join(seen))
assert seen == ['SHM', 'UDPv4', 'SHM'], seen
changed = [i for i, d in enumerate(docs) if any(d.get('changes', {}).get(k) for k in ('added_pairs', 'removed_pairs', 'changed_pairs'))]
assert changed, 'no frame carries changes'
if stats:
    assert any(p.get('measured', {}).get('available') for d in docs for t in d['topics'] for p in t['pairs']), 'nothing measured'
print(f'PASS: {len(docs)} frames recorded, /chatter SHM -> UDPv4 -> SHM, changes on frames {changed}')
PY
}

build
for s in "${to_run[@]}"; do
  if ((${#to_run[@]} > 1)); then echo; echo "#### $s"; fi
  "scenario_$s"
  cleanup
done

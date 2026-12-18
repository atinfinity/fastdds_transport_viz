#!/bin/bash
# usage: run.sh shm|udp [stock|patched]  -- in one eprosima/vulcanexus:jazzy-desktop container on the
# default bridge: the demo talker and listener on domain 77 with RTPS_SENT statistics, and probe.cpp
# against the installed statistics backend (stock) or the one build_patched.sh built (patched).
# Writes <repo>/build/probes/p638/out/<mode>_<lib>.{log,json}.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
W="$ROOT/build/probes/p638"; mkdir -p "$W/out"
MODE=${1:-shm}; LIB=${2:-stock}
if [ "$LIB" = patched ] && [ ! -f "$W/build/src/cpp/libfastdds_statistics_backend.so.2" ]; then
  echo "run build_patched.sh first" >&2; exit 1
fi
docker run --rm --init --shm-size=1g -e MODE="$MODE" -e LIB="$LIB" \
  -v "$HERE:/probe:ro" -v "$W:/work" eprosima/vulcanexus:jazzy-desktop bash -c '
  source /opt/vulcanexus/jazzy/setup.bash
  g++ -std=c++17 /probe/probe.cpp -o /tmp/probe -I/opt/vulcanexus/jazzy/include \
    -L/opt/vulcanexus/jazzy/lib -lfastdds_statistics_backend -lfastdds -lfastcdr
  export ROS_DOMAIN_ID=77
  export FASTDDS_STATISTICS="RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;DATA_COUNT_TOPIC;PUBLICATION_THROUGHPUT_TOPIC"
  [ "$MODE" = udp ] && export FASTDDS_BUILTIN_TRANSPORTS=UDPv4
  ros2 run demo_nodes_cpp talker > /dev/null 2>&1 &
  ros2 run demo_nodes_cpp listener > /dev/null 2>&1 &
  unset FASTDDS_STATISTICS FASTDDS_BUILTIN_TRANSPORTS
  [ "$LIB" = patched ] && export LD_LIBRARY_PATH=/work/build/src/cpp:$LD_LIBRARY_PATH
  OUT=/work/out/${MODE}_${LIB}
  /tmp/probe 20 $OUT.json 2>&1 | sed "s/\x1b\[[0-9;]*m//g" > $OUT.log
  echo "warnings: $(grep -c "Error processing RTPS_SENT" $OUT.log)"
  grep -m1 "Error processing RTPS_SENT" $OUT.log
  grep "^participant\|^datawriter" $OUT.log'
python3 - "$W/out/${MODE}_${LIB}.json" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
for pid, p in sorted(d["participants"].items()):
    data = p.get("data", {})
    n = {k: sum(len(v) for v in data.get(k, {}).values()) for k in ("rtps_packets_sent", "rtps_bytes_sent")}
    print("participant", pid, n)
PY

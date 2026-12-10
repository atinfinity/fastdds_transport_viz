#!/usr/bin/env bash
# Collect the --stats --json documents for the prediction-accuracy report (#500).
# Run on the Docker host (not inside a container, not in CI); see docs/prediction-accuracy.md.
#
#   scripts/accuracy_collect.sh [-o <dir>] [--no-build] [-l] [-h] [<config>...]
#
#   -o <dir>     output directory (default docs/data/accuracy)
#   --no-build   skip the colcon build of the workspace (it must exist for ROS_DISTRO)
#   -l, --list   print the configuration names and exit
#   -h, --help   this text
#   <config>...  the configurations to run (default: all, in the order below)
#
# For every configuration the tool runs once with --stats and once without, against the same
# kind of system (the GUIDs differ between the two runs: accuracy_report.py --baseline joins
# them on topic + writer_node + reader_node):
#
#   <dir>/<name>.viz.json.gz          transport_viz --json --stats      (prediction + measurement)
#   <dir>/<name>.nostats.viz.json.gz  transport_viz --json              (the transport as predicted)
#
# Configurations (names are the <name> above; 2 and 3 write one document pair per phase / rate):
#   stats_multi_container   1  bridged containers, UDPv4                 (integration_test.sh)
#   stats_loss_multi_container 2  the same with tc netem loss, _listener / _talker (integration_test.sh)
#   rate_stats              3  SHM, intra-process, data-sharing at 10/100/1000 Hz, _<hz> (integration_test.sh)
#   hostnet_split_stats     4  host network, an IPC namespace each      (integration_test.sh)
#   large_data_tcp          5  FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA, TCPv4 (integration_test.sh)
#   easy_mode_tcp           6  Easy Mode over TCPv4; ROS_DISTRO=kilted|lyrical|rolling (integration_test.sh)
#   whitelist               7  talker_whitelist / listener_whitelist (compose profile multicast)
#   scale_split             8  scale_load_a + scale_load_b, 10 processes x 100 topics, split over two containers
#   nav2_tb3                9  Nav2 + TurtleBot3, Gazebo headless (compose profile scale)
#   moveit_panda           10  MoveIt 2 Panda demo (compose profile scale)
#   udpv6_multi_container  11  talker_udpv6 / listener_udpv6 with the statistics environment added by `run -e`
#   hostnet_shm            12  talker and listener on the host network and IPC namespace, `run -e` statistics
#
# integration_test.sh is called as it is, with TMPDIR pointing at a work directory; every
# compose command uses the project name ftv-v2 so that it cannot touch another project's
# containers. Exit status: 0 all documents written, 1 a configuration failed or was skipped,
# 2 usage.
set -euo pipefail
cd "$(dirname "$0")/.."

PROJECT=ftv-v2
export COMPOSE_PROJECT_NAME="$PROJECT"   # also read by integration_test.sh (same as -p)
export ROS_DISTRO="${ROS_DISTRO:-jazzy}"
configs=(
  stats_multi_container stats_loss_multi_container rate_stats hostnet_split_stats
  large_data_tcp easy_mode_tcp whitelist scale_split nav2_tb3 moveit_panda
  udpv6_multi_container hostnet_shm
)

usage() { sed -n '2,/^set -euo/p' "$0" | sed '$d' | sed 's/^# \{0,1\}//'; }

out="docs/data/accuracy"
build=1
selected=()
while (($#)); do
  case "$1" in
    -o|--out) [[ $# -ge 2 ]] || { echo "$1 needs a directory" >&2; exit 2; }; out="$2"; shift 2 ;;
    --no-build) build=0; shift ;;
    -l|--list) printf '%s\n' "${configs[@]}"; exit 0 ;;
    -h|--help) usage; exit 0 ;;
    -*) echo "unknown option: $1" >&2; usage >&2; exit 2 ;;
    *)
      if [[ " ${configs[*]} " != *" $1 "* ]]; then
        echo "unknown configuration: $1 (see --list)" >&2
        exit 2
      fi
      selected+=("$1"); shift ;;
  esac
done
((${#selected[@]})) || selected=("${configs[@]}")
# a leftover network of another project on a subnet of compose.yaml fails every config
python3 scripts/check_compose_subnets.py || exit 1

mkdir -p "$out"
work="$(mktemp -d)"
containers=()
dc() { docker compose -p "$PROJECT" "$@"; }

cleanup() {
  if ((${#containers[@]})); then docker rm -f "${containers[@]}" >/dev/null 2>&1 || true; fi
  containers=()
  dc --profile multicast --profile scale down --remove-orphans >/dev/null 2>&1 || true
}
trap 'cleanup; rm -rf "$work"' EXIT

# check <kind> <file>: stats = a --stats document with samples and pairs, nostats = pairs only
check() {
  local kind="$1" file="$2"
  if [[ "$kind" == stats ]]; then
    jq -e '.stats.enabled and (.stats.samples > 0) and ([.topics[].pairs[]] | length > 0)' "$file" >/dev/null 2>&1
  else
    jq -e '[.topics[].pairs[]] | length > 0' "$file" >/dev/null 2>&1
  fi
}
# save <kind> <file> <name>: gzip into the output directory (-n: no timestamp, repeatable)
save() {
  local kind="$1" file="$2" name="$3" dest
  if [[ "$kind" == stats ]]; then dest="$out/$name.viz.json.gz"; else dest="$out/$name.nostats.viz.json.gz"; fi
  gzip -9nc "$file" > "$dest"
  echo "== $dest"
}

# viz <kind> <run|exec> <service> <file> [-e VAR=value ...] -- <transport_viz args...>
# The tool in a fresh container (run) or in a running one (exec); retried three times,
# because the counters need a moment to accumulate.
viz() {
  local kind="$1" how="$2" service="$3" file="$4"; shift 4
  local env=()
  while [[ "$1" != -- ]]; do env+=("$1"); shift; done
  shift
  local args=("$@") attempt
  [[ "$kind" == stats ]] && args+=(--stats)
  for attempt in 1 2 3; do
    echo "== transport_viz ($service, $how) ${args[*]}"
    if [[ "$how" == run ]]; then
      dc run --rm -T ${env[@]+"${env[@]}"} "$service" \
        ros2 run fastdds_transport_viz transport_viz --json "${args[@]}" > "$file" || true
    else
      dc exec -T "$service" /entrypoint.sh \
        ros2 run fastdds_transport_viz transport_viz --json "${args[@]}" > "$file" || true
    fi
    if check "$kind" "$file"; then return 0; fi
    echo "-- attempt $attempt: no usable $kind document, retrying" >&2
    sleep 2
  done
  return 1
}

# pair <name> <run|exec> <viz service> <timeout args> <viz env...>: both documents of a
# system that is already up
pair() {
  local name="$1" how="$2" service="$3" targs="$4"; shift 4
  # shellcheck disable=SC2086  # targs is a word list on purpose
  viz stats "$how" "$service" "$work/$name.json" "$@" -- $targs || return 1
  save stats "$work/$name.json" "$name"
  # shellcheck disable=SC2086
  viz nostats "$how" "$service" "$work/$name.nostats.json" "$@" -- $targs || return 1
  save nostats "$work/$name.nostats.json" "$name"
}

# Statistics environment of the stats_* compose services, as -e flags, for `run -e`
stats_env_flags() {
  dc config --format json \
    | jq -r '.services.talker_stats.environment | to_entries[] | "-e\n\(.key)=\(.value)"'
}

# integration <scenario> <name>...: scripts/integration_test.sh as it is, into the work
# directory; the documents it names are saved from there (<file stem> = <name> under
# transport_viz_<name>.json)
integration() {
  local scenario="$1"; shift
  local name
  TMPDIR="$work" scripts/integration_test.sh "$scenario" || return 1
  for name in "$@"; do
    if [[ ! -s "$work/transport_viz_$name.json" ]]; then
      echo "SKIP: integration_test.sh $scenario wrote no transport_viz_$name.json" >&2
      return 3
    fi
    check stats "$work/transport_viz_$name.json" || { echo "ERROR: $name: not a usable --stats document" >&2; return 1; }
    save stats "$work/transport_viz_$name.json" "$name"
  done
}

# --- the configurations ---------------------------------------------------------------------

cfg_stats_multi_container() {
  integration stats_multi_container stats_multi_container || return
  dc up -d talker_stats listener_stats; sleep 3
  viz nostats run dev "$work/n.json" -- --timeout 6 --quiet 0 || return
  save nostats "$work/n.json" stats_multi_container
}
cfg_stats_loss_multi_container() {
  integration stats_loss_multi_container \
    stats_loss_multi_container_listener stats_loss_multi_container_talker || return
  # loss does not change what is predicted: one run without --stats, for both phases
  dc up -d talker_stats_loss listener_stats_loss; sleep 3
  viz nostats run dev "$work/n.json" -- --timeout 6 --quiet 0 || return
  save nostats "$work/n.json" stats_loss_multi_container_listener
  save nostats "$work/n.json" stats_loss_multi_container_talker
}
cfg_rate_stats() {
  local hz
  integration rate_stats rate_stats_10 rate_stats_100 rate_stats_1000 || return
  for hz in 10 100 1000; do   # the same container as integration_test.sh rate_stats, without --stats
    dc run --rm -T rate_load bash -c "
      set -e
      ros2 run fastdds_transport_viz rate_load pub --topic /rate_shm --hz $hz > /dev/null 2>&1 &
      ros2 run fastdds_transport_viz rate_load sub --topic /rate_shm > /dev/null 2>&1 &
      ros2 run fastdds_transport_viz rate_load both --topic /rate_intra --hz $hz > /dev/null 2>&1 &
      ros2 run fastdds_transport_viz rate_load pub --topic /rate_ds --hz $hz --bounded > /dev/null 2>&1 &
      ros2 run fastdds_transport_viz rate_load sub --topic /rate_ds --bounded > /dev/null 2>&1 &
      sleep 3
      ros2 run fastdds_transport_viz transport_viz --json --timeout 10 --quiet 0
      kill %1 %2 %3 %4 %5 2>/dev/null; wait" > "$work/n.json" || true
    check nostats "$work/n.json" || { echo "ERROR: rate_stats_$hz: no usable nostats document" >&2; return 1; }
    save nostats "$work/n.json" "rate_stats_$hz"
  done
}
cfg_hostnet_split_stats() {
  integration hostnet_split_stats hostnet_split_stats || return
  dc up -d talker_hostnet_split_stats listener_hostnet_split_stats; sleep 3
  viz nostats run hostnet "$work/n.json" -- --timeout 6 --quiet 0 || return
  save nostats "$work/n.json" hostnet_split_stats
}
cfg_large_data_tcp() {
  integration large_data_tcp large_data_tcp || return
  dc up -d talker_large_data listener_large_data; sleep 3
  viz nostats run dev "$work/n.json" -e FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA -- --timeout 6 --quiet 0 || return
  save nostats "$work/n.json" large_data_tcp
}
cfg_easy_mode_tcp() {
  case "$ROS_DISTRO" in kilted|lyrical|rolling) ;; *)
    echo "SKIP: easy_mode_tcp needs ROS_DISTRO=kilted|lyrical|rolling (is $ROS_DISTRO)" >&2
    return 3 ;;
  esac
  integration easy_mode_tcp easy_mode_tcp || return
  dc up -d talker_easy_mode listener_easy_mode; sleep 3
  # on the talker's host, as in integration_test.sh
  viz nostats exec talker_easy_mode "$work/n.json" -- --timeout 6 --quiet 0 --locators || return
  save nostats "$work/n.json" easy_mode_tcp
}
cfg_whitelist() {
  dc --profile multicast up -d talker_whitelist listener_whitelist; sleep 5
  pair whitelist run dev "--timeout 6 --quiet 0"
}
cfg_scale_split() {
  # scale_test.sh large_multi, small: processes 0-4 in scale_load_a, 5-9 in scale_load_b
  # a subshell keeps SCALE_* out of the later configurations; "|| return" of the caller still sees its status
  (
    export SCALE_PROCESSES=10 SCALE_TOPICS=100 SCALE_A_FIRST=0 SCALE_A_LAST=4 SCALE_B_FIRST=5 SCALE_B_LAST=9
    dc --profile scale up -d scale_load_a scale_load_b || exit 1
    sleep 30
    pair scale_split exec scale_load_a "--timeout 60"
  )
}
cfg_nav2_tb3() {
  dc --profile scale build nav2_tb3 >/dev/null
  dc --profile scale up -d nav2_tb3; sleep 90
  pair nav2_tb3 exec nav2_tb3 "--timeout 60"
}
cfg_moveit_panda() {
  dc --profile scale build moveit_panda >/dev/null
  dc --profile scale up -d moveit_panda; sleep 60
  pair moveit_panda exec moveit_panda "--timeout 60"
}
cfg_udpv6_multi_container() {
  local flags=() name
  mapfile -t flags < <(stats_env_flags)
  for name in talker listener; do   # the services have no statistics: add them with -e
    dc run -d --name "$PROJECT-$name-v6" "${flags[@]}" "${name}_udpv6" >/dev/null
    containers+=("$PROJECT-$name-v6")
  done
  sleep 5
  pair udpv6_multi_container run dev "--timeout 6 --quiet 0" -e FASTDDS_BUILTIN_TRANSPORTS=DEFAULTv6
}
cfg_hostnet_shm() {
  local flags=() name
  mapfile -t flags < <(stats_env_flags)
  for name in talker listener; do
    dc run -d --name "$PROJECT-$name-hn" "${flags[@]}" hostnet ros2 run demo_nodes_cpp "$name" >/dev/null
    containers+=("$PROJECT-$name-hn")
  done
  sleep 5
  pair hostnet_shm run hostnet "--timeout 6 --quiet 0"
}

# --- main -----------------------------------------------------------------------------------

if ((build)); then
  dc build dev >/dev/null
  echo "== building workspace ($ROS_DISTRO)"
  dc run --rm hostnet bash -c "colcon build --symlink-install > /dev/null && echo build ok"
fi

failed=()
skipped=()
for name in "${selected[@]}"; do
  cleanup
  echo "==== $name"
  rc=0
  "cfg_$name" || rc=$?
  cleanup
  case "$rc" in
    0) ;;
    3) skipped+=("$name") ;;
    *) echo "ERROR: $name failed ($rc)" >&2; failed+=("$name") ;;
  esac
done
echo "==== done: $((${#selected[@]} - ${#failed[@]} - ${#skipped[@]})) of ${#selected[@]} configurations collected into $out"
((${#skipped[@]})) && echo "skipped: ${skipped[*]}"
((${#failed[@]})) && echo "failed: ${failed[*]}"
((${#failed[@]} + ${#skipped[@]} == 0))

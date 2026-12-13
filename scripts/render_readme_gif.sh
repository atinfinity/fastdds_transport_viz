#!/usr/bin/env bash
# Regenerates the GIF at the top of the README:
#   scripts/render_readme_gif.sh [capture|render]     (no argument = both)
#   capture: (Docker host, Linux) docs/images/readme-watch.{typescript,timing,events}
#            a real `ros2 transport list /chatter --watch` on an 80x24 pseudo-terminal, recorded
#            by util-linux `script`: first with a UDPv4-only listener (warning), then, after
#            the listener is restarted without it, with SHM (ok). events = the second of the restart
#   render:  (needs no Docker; macOS or Linux) docs/images/readme-before-after.gif, one frame per
#            repaint of --watch, at the real speed (node >= 22, ffmpeg, ffprobe, headless Chrome)
#
# capture runs one container (FTV_IMAGE overrides the image): no compose, no --net host /
# --ipc host, as talker, listener and the tool all live in that container; --network none keeps
# its discovery off every other container on the host. --watch needs a build that has it:
# build the checkout first, e.g.
#   docker build --target release --build-arg ROS_DISTRO=jazzy -t ftv-release:jazzy -f docker/Dockerfile .
#   FTV_IMAGE=ftv-release:jazzy scripts/render_readme_gif.sh capture
# Not run in CI.
set -euo pipefail
cd "$(dirname "$0")/.."
out=docs/images
image="${FTV_IMAGE:-ghcr.io/atinfinity/fastdds_transport_viz:jazzy}"

capture() {
  mkdir -p "$out"
  # The container runs as root; hand the recording back through a tar stream so that the
  # files in docs/images stay owned by the user running this script. The entrypoint sources
  # ROS, so bash -c sees ros2. Only the tar goes to stdout; everything else goes to stderr.
  # `script` records the real terminal output (raw typescript + timing). The `q` that ends
  # --watch is a real key press, sent to its stdin after 16 s (this also keeps stdin open).
  docker run --rm -i --network none "$image" bash -c '
set -eo pipefail
exec 3>&1 1>&2
ros2 run demo_nodes_cpp talker &> /dev/null &
FASTDDS_BUILTIN_TRANSPORTS=UDPv4 ros2 run demo_nodes_cpp listener &> /dev/null &
sleep 5
t0="$(date +%s.%N)"
(
  sleep 6
  # anchored: the pattern must not match this bash -c command line itself
  pkill -f "^/opt/ros/[^ ]*/demo_nodes_cpp/listener" || true
  ros2 run demo_nodes_cpp listener &> /dev/null &
  echo "$(date +%s.%N) $t0" | awk "{ printf \"restart %.2f\\n\", \$1 - \$2 }" > /tmp/readme-watch.events
) &
restarter=$!
{ sleep 16; printf q; } | script -qf -c "stty cols 80 rows 24; ros2 transport list /chatter --watch" \
  -O /tmp/readme-watch.typescript -T /tmp/readme-watch.timing
wait "$restarter"
pkill -f demo_nodes_cpp || true
tar -C /tmp -c readme-watch.typescript readme-watch.timing readme-watch.events >&3
' | tar -x -C "$out"
  local f="$out/readme-watch.typescript" plain
  # the colour codes split "UDPv4 x1" and the like: match the text without them
  plain="$(LC_ALL=C sed $'s/\x1b\\[[0-9;]*m//g' "$f")"
  grep -qF -- $'\x1b[?1049h' "$f" || { echo "FAIL: --watch did not enter the alternate screen in $f" >&2; exit 1; }
  local s
  for s in "UDPv4 x1" "warning" "reader-no-shm-locator" "fix:" "SHM x1" "ok: shared memory"; do
    grep -qF -- "$s" <<< "$plain" || { echo "FAIL: '$s' is not in $f" >&2; exit 1; }
  done
  # order: SHM x1 first appears after the last UDPv4 x1 (the listener changed in between)
  local last_udp first_shm
  last_udp="$(grep -boF -- "UDPv4 x1" <<< "$plain" | tail -n 1 | cut -d: -f1)"
  first_shm="$(grep -boF -- "SHM x1" <<< "$plain" | head -n 1 | cut -d: -f1)"
  [ "$first_shm" -gt "$last_udp" ] || { echo "FAIL: 'SHM x1' appears before the last 'UDPv4 x1' in $f" >&2; exit 1; }
  ls -l "$out"/readme-watch.*
  cat "$out/readme-watch.events"
}

render() {
  command -v node > /dev/null && command -v ffmpeg > /dev/null && command -v ffprobe > /dev/null ||
    { echo "render needs node (>= 22), ffmpeg and ffprobe, and headless Chrome (\$CHROME)" >&2; exit 1; }
  local gif="$out/readme-before-after.gif"
  # global, and removed on EXIT: also when a check below or set -e ends the script
  tmp="$(mktemp -d)"
  trap 'rm -rf "$tmp"' EXIT
  node scripts/readme_gif.js "$tmp"
  # seconds each frame is shown: the real time between repaints (frames.txt, written by
  # readme_gif.js); the last frame is listed twice because the concat demuxer ignores the
  # duration of the final entry
  local i=0 secs
  : > "$tmp/list.txt"
  while read -r secs; do
    i=$((i + 1))
    printf "file '%s'\nduration %s\n" "$tmp/frame-$i.png" "$secs" >> "$tmp/list.txt"
  done < "$tmp/frames.txt"
  printf "file '%s'\n" "$tmp/frame-$i.png" >> "$tmp/list.txt"
  ffmpeg -v error -y -f concat -safe 0 -i "$tmp/list.txt" \
    -vf "split[a][b];[a]palettegen=stats_mode=full[p];[b][p]paletteuse=dither=none" \
    -loop 0 "$gif"
  local len size
  len="$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$gif")"
  size="$(wc -c < "$gif" | tr -d ' ')"
  echo "$gif: ${len} s, ${size} bytes, $(ffprobe -v error -show_entries stream=width,height -of csv=p=0 "$gif")"
  awk -v l="$len" 'BEGIN { exit !(l >= 13 && l <= 19) }' || { echo "FAIL: length ${len} s is not 13-19 s" >&2; exit 1; }
  [ "$size" -le 1048576 ] || { echo "FAIL: ${size} bytes is over 1 MB (try SCALE = 1 in readme_gif.js)" >&2; exit 1; }
}

case "${1:-all}" in
  capture) capture ;;
  render) render ;;
  all) capture; render ;;
  *) echo "usage: $0 [capture|render]" >&2; exit 2 ;;
esac

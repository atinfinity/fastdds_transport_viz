#!/usr/bin/env bash
# Regenerates the GIF at the top of the README (run on the Docker host):
#   scripts/render_readme_gif.sh [capture|render]     (no argument = both)
#   capture: docs/images/readme-before.ansi / readme-after.ansi
#            real `ros2 transport list --topic '^/chatter$'` output at 80 columns, first with a
#            UDPv4-only listener (warning), then with a default listener (SHM, ok)
#   render:  docs/images/readme-before-after.gif (needs no Docker)
#
# capture runs one container of the published image (FTV_IMAGE overrides it): no compose,
# no --net host / --ipc host, as talker, listener and the tool all live in that container;
# --network none keeps its discovery off every other container on the host.
# Not run in CI.
set -euo pipefail
cd "$(dirname "$0")/.."
out=docs/images
image="${FTV_IMAGE:-ghcr.io/atinfinity/fastdds_transport_viz:jazzy}"

capture() {
  mkdir -p "$out"
  # The container runs as root; hand the captures back through a tar stream so that the
  # files in docs/images stay owned by the user running this script. The entrypoint sources
  # ROS, so bash -c sees ros2. Only the tar goes to stdout; everything else goes to stderr.
  docker run --rm -i --network none "$image" bash -c '
set -eo pipefail
exec 3>&1 1>&2
ros2 run demo_nodes_cpp talker &> /dev/null &
FASTDDS_BUILTIN_TRANSPORTS=UDPv4 ros2 run demo_nodes_cpp listener &> /dev/null &
sleep 5
script -qfec "stty cols 80; ros2 transport list --topic \"^/chatter\$\"" /dev/null | sed "s/\r\$//" > /tmp/readme-before.ansi
# anchored: the pattern must not match this bash -c command line itself
pkill -f "^/opt/ros/[^ ]*/demo_nodes_cpp/listener" || true
sleep 5
ros2 run demo_nodes_cpp listener &> /dev/null &
sleep 5
script -qfec "stty cols 80; ros2 transport list --topic \"^/chatter\$\"" /dev/null | sed "s/\r\$//" > /tmp/readme-after.ansi
pkill -f demo_nodes_cpp || true
tar -C /tmp -c readme-before.ansi readme-after.ansi >&3
' | tar -x -C "$out"
  local f s
  for s in "readme-before.ansi:UDPv4 x1" "readme-before.ansi:warning" \
    "readme-before.ansi:reader-no-shm-locator" "readme-before.ansi:fix:" \
    "readme-after.ansi:SHM x1" "readme-after.ansi:ok: shared memory"; do
    f="$out/${s%%:*}"
    # the colour codes split "UDPv4 x1" and the like: match the text without them
    sed "s/\x1b\[[0-9;]*m//g" "$f" | grep -qF -- "${s#*:}" || { echo "FAIL: '${s#*:}' is not in $f" >&2; exit 1; }
  done
  ls -l "$out"/readme-*.ansi
}

render() {
  command -v node > /dev/null && command -v ffmpeg > /dev/null && command -v ffprobe > /dev/null ||
    { echo "render needs node (>= 22), ffmpeg and ffprobe, and headless Chrome (\$CHROME)" >&2; exit 1; }
  local gif="$out/readme-before-after.gif"
  # global, and removed on EXIT: also when a check below or set -e ends the script
  tmp="$(mktemp -d)"
  trap 'rm -rf "$tmp"' EXIT
  node scripts/readme_gif.js "$tmp"
  # seconds each of the six frames is shown (about 12.5 s in all); the last frame is listed
  # twice because the concat demuxer ignores the duration of the final entry
  local secs=(1.2 0.6 5.0 1.2 0.6 3.8) i
  : > "$tmp/list.txt"
  for i in 1 2 3 4 5 6; do
    printf "file '%s'\nduration %s\n" "$tmp/frame-$i.png" "${secs[i-1]}" >> "$tmp/list.txt"
  done
  printf "file '%s'\n" "$tmp/frame-6.png" >> "$tmp/list.txt"
  ffmpeg -v error -y -f concat -safe 0 -i "$tmp/list.txt" \
    -vf "split[a][b];[a]palettegen=stats_mode=full[p];[b][p]paletteuse=dither=none" \
    -loop 0 "$gif"
  local len size
  len="$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$gif")"
  size="$(stat -c %s "$gif")"
  echo "$gif: ${len} s, ${size} bytes, $(ffprobe -v error -show_entries stream=width,height -of csv=p=0 "$gif")"
  awk -v l="$len" 'BEGIN { exit !(l >= 9 && l <= 13) }' || { echo "FAIL: length ${len} s is not 9-13 s" >&2; exit 1; }
  [ "$size" -le 1048576 ] || { echo "FAIL: ${size} bytes is over 1 MB (try SCALE = 1 in readme_gif.js)" >&2; exit 1; }
}

case "${1:-all}" in
  capture) capture ;;
  render) render ;;
  all) capture; render ;;
  *) echo "usage: $0 [capture|render]" >&2; exit 2 ;;
esac

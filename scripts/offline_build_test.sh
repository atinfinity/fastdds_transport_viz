#!/usr/bin/env bash
# Build and test the way the ROS build farm sees the repository (#494): on a plain
# ubuntu:<codename> image with no ROS package, with dependencies from rosdep only, and with no
# network once they are installed. Run on the Docker host from a clone, by
# .github/workflows/ci.yml and by hand:
#
#   scripts/offline_build_test.sh <distro>        e.g. jazzy or lyrical
#
# The tree used is `git archive HEAD` (uncommitted and untracked files do not leak in), mounted
# read-only, so a test or build step that writes into the source tree fails.
#   1. network on: clean ubuntu:<codename>, the ROS 2 apt repository, python3-rosdep,
#      `rosdep install --from-paths src --ignore-src -y` (no -r: a key that does not resolve
#      fails), plus the build tools the farm brings itself (colcon, compiler); committed to a
#      temporary image. Not ros:<distro> (#611): that is ros-base, so ros2cli, ros_core and the
#      rest are there whether a package.xml declares them or not, and its ENV ROS_DISTRO hides
#      a missing ros_environment. Here only what rosdep installs is there, and the container
#      has no ROS_DISTRO: in stages 2 and 3 only the sourced setup.bash sets it, through the
#      hook of ros_environment, as on the farm.
#   2. `--network none` on that image:
#        - `colcon list` from the repository root gives exactly the three packages
#        - colcon build, colcon test, `colcon test-result --verbose` with 0 failures. The tests
#          run as in .github/actions/colcon-build-test (#265): CTEST_PARALLEL_LEVEL=8, the build
#          with -DFTV_LARGE_DEV_SHM=ON (--shm-size=512m, as CI), and the two Python packages
#          beside the C++ package's tests, on ROS domain 9 and a log base of their own.
#      ament_xmllint is excluded from the ctest run: it fetches package_format3.xsd over http,
#      which cannot work offline (the build farm has a network for its tests).
#   3. still `--network none`: each package alone, from `git archive HEAD src/<pkg>`, in
#      dependency order (core, cli, rqt) with -DBUILD_TESTING=OFF, each on the installs of the
#      previous ones. The core install must have lib/fastdds_transport_viz/transport_viz_web and
#      share/fastdds_transport_viz/web/index.html. A file outside the package directory, or a
#      dependency that is not declared, fails here (or in stage 2).
# Needs docker and git; leaves no container, image, volume or directory behind, apart from the
# ros:<distro> image it pulls.
set -euo pipefail
distro="${1:?usage: $0 <distro>}"
repo="$(git -C "$(dirname "${BASH_SOURCE[0]}")" rev-parse --show-toplevel)"
packages=(fastdds_transport_viz fastdds_transport_viz_cli rqt_fastdds_transport_viz)   # dependency order
case "$distro" in   # the Ubuntu of each distro's Tier 1 platform (REP 2000)
  humble) codename=jammy ;;
  jazzy | kilted) codename=noble ;;
  lyrical | rolling) codename=resolute ;;
  *) echo "unknown distro: $distro" >&2; exit 2 ;;
esac
base="ubuntu:$codename"
tag="ftv-offline-$distro-$$"
image="$tag:deps"
vol="$tag-ws"
cname="$tag-c"
work=""
cleanup() {
  # all stages: a cancelled run (Ctrl-C, CI) may leave a --rm container running on the volume
  docker rm -f "$cname" "$tag-s2" "$tag-s3" >/dev/null 2>&1 || true
  docker rmi -f "$image" >/dev/null 2>&1 || true
  docker volume rm -f "$vol" >/dev/null 2>&1 || true
  [[ -z "$work" ]] || rm -rf "$work"
}
trap cleanup EXIT
stage() { echo; echo "== $(date +%T) $*"; }

work="$(mktemp -d)"
mkdir "$work/repo"
git -C "$repo" archive HEAD | tar -x -C "$work/repo"
for p in "${packages[@]}"; do
  mkdir -p "$work/pkgs/$p"
  git -C "$repo" archive HEAD "src/$p" | tar -x -C "$work/pkgs/$p"
done
# The user of the container may differ from the owner of the files, which must stay readable.
chmod -R a+rX "$work"

stage "stage 1: rosdep install on clean $base (network on)"
docker run --name "$cname" -v "$work/repo:/repo:ro" -w /repo -e DISTRO="$distro" \
  -e DEBIAN_FRONTEND=noninteractive "$base" bash -ec '
  apt-get update
  apt-get install -y --no-install-recommends ca-certificates curl
  # the ROS 2 apt repository, as in the ROS 2 installation guide
  curl -fsSL https://raw.githubusercontent.com/ros/rosdistro/master/ros.key \
    -o /usr/share/keyrings/ros-archive-keyring.gpg
  echo "deb [signed-by=/usr/share/keyrings/ros-archive-keyring.gpg] http://packages.ros.org/ros2/ubuntu $(. /etc/os-release && echo "$VERSION_CODENAME") main" \
    > /etc/apt/sources.list.d/ros2.list
  apt-get update
  apt-get install -y --no-install-recommends python3-rosdep
  rosdep init
  rosdep update --rosdistro "$DISTRO"
  # --rosdistro: the container has no ROS_DISTRO, and the conditions of the package.xmls
  # are evaluated against it
  rosdep install --rosdistro "$DISTRO" --from-paths src --ignore-src -y
  # what the build farm provides itself, not declared by the packages
  apt-get install -y --no-install-recommends build-essential python3-colcon-common-extensions
  rm -rf /var/lib/apt/lists/*'
docker commit "$cname" "$image" >/dev/null
docker rm "$cname" >/dev/null

# --shm-size as in ci.yml: the tests share /dev/shm, 64 MB by default (#265)
# DISTRO only names the setup.bash to source; ROS_DISTRO comes from it, or not at all
offline=(--rm --network none --shm-size=512m -v "$vol:/ws" -w /ws -e DISTRO="$distro")

stage "stage 2: colcon list, build and test of the whole repository (--network none)"
docker run "${offline[@]}" --name "$tag-s2" -v "$work/repo:/repo:ro" "$image" bash -ec '
  set -o pipefail
  source "/opt/ros/$DISTRO/setup.bash"
  n="$(cd /repo && colcon --log-base /ws/log list -n | tee /dev/stderr | wc -l)"
  [ "$n" -eq 3 ] || { echo "FAIL: colcon list from the repository root gives $n packages, not 3" >&2; exit 1; }
  # -DFTV_LARGE_DEV_SHM=ON as in .github/actions/colcon-build-test: the --shm-size above is
  # large, so the tests that fill /dev/shm need no lock
  colcon build --base-paths /repo --event-handlers console_cohesion+ \
    --cmake-args -DFTV_LARGE_DEV_SHM=ON
  # as in the action: eight CTest tests at a time, each launch test on a ROS domain of its own
  export CTEST_PARALLEL_LEVEL=8 QT_QPA_PLATFORM=offscreen
  # The Python packages beside the C++ tests, on ROS domain 9 (no test of the C++
  # package uses it) and a log base of their own. env --default-signal: a background command
  # of a script ignores SIGINT, and so would the processes these tests interrupt.
  # ctest-args: see the header for xmllint
  ROS_DOMAIN_ID=9 env --default-signal=INT,QUIT \
    colcon --log-base /ws/log/python test --base-paths /repo --packages-skip fastdds_transport_viz \
    --event-handlers console_cohesion+ --return-code-on-test-failure --ctest-args -E xmllint \
    > /ws/log_python_tests.txt 2>&1 &
  python_tests=$!
  failed=0
  colcon test --base-paths /repo --packages-select fastdds_transport_viz \
    --event-handlers console_direct+ --return-code-on-test-failure --ctest-args -E xmllint || failed=$?
  wait "$python_tests" || failed=$?
  echo "== colcon test of the Python packages"
  cat /ws/log_python_tests.txt
  colcon test-result --verbose
  exit "$failed"'

stage "stage 3: each package alone, BUILD_TESTING=OFF (--network none)"
docker run "${offline[@]}" --name "$tag-s3" -v "$work/pkgs:/pkgs:ro" "$image" bash -ec '
  source "/opt/ros/$DISTRO/setup.bash"
  for p in '"${packages[*]}"'; do
    mkdir "/ws/$p"
    (cd "/ws/$p" && colcon build --base-paths "/pkgs/$p/src/$p" --cmake-args -DBUILD_TESTING=OFF)
    # the next package builds on this install
    source "/ws/$p/install/setup.bash"
  done
  core=/ws/fastdds_transport_viz/install/fastdds_transport_viz
  for f in lib/fastdds_transport_viz/transport_viz_web share/fastdds_transport_viz/web/index.html; do
    [ -e "$core/$f" ] || { echo "FAIL: $core/$f is not installed" >&2; exit 1; }
  done
  "$core/lib/fastdds_transport_viz/transport_viz_hosts" --help >/dev/null \
    || { echo "FAIL: transport_viz_hosts --help" >&2; exit 1; }'

stage "offline build and test on $base passed"

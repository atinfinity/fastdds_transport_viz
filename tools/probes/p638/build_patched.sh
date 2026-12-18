#!/bin/bash
# usage: build_patched.sh  -- builds Fast DDS Statistics Backend v2.5.0 with participant-lookup.patch
# into <repo>/build/probes/p638/build, inside eprosima/vulcanexus:jazzy-desktop (about 5 min).
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
W="$ROOT/build/probes/p638"; mkdir -p "$W"
if [ ! -d "$W/sb" ]; then
  git clone -q --depth 1 --branch v2.5.0 https://github.com/eProsima/Fast-DDS-statistics-backend.git "$W/sb"
  git -C "$W/sb" apply "$HERE/participant-lookup.patch"
fi
docker run --rm -v "$W:/work" eprosima/vulcanexus:jazzy-desktop bash -c '
  set -e; source /opt/vulcanexus/jazzy/setup.bash
  cmake -S /work/sb -B /work/build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=OFF > /work/build.log 2>&1
  cmake --build /work/build -j6 >> /work/build.log 2>&1'
ls "$W"/build/src/cpp/libfastdds_statistics_backend.so.2

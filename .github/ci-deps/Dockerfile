# The job container of ci.yml's build-and-test and coverage jobs (#276, #400): ros:<distro>
# with its packages upgraded and the rosdep dependencies of src/ installed, so that a pull
# request job neither upgrades nor installs. Built by .github/workflows/ci-deps-image.yml
# with src/ as the context (the repository's .dockerignore would leave rqt_fastdds_transport_viz
# out), one image per distribution,
# architecture and GUI flag. FTV_CI_DEPS_BUILT tells the job that it runs on such an image and
# how old it is.
ARG ROS_DISTRO=jazzy
FROM ros:${ROS_DISTRO}
ARG ROS_DISTRO
# true for a GUI job's image, which has rqt (#258)
ARG GUI=false
ARG BUILT
COPY . /tmp/ftv-src
# Upgrade first, as the jobs did: the image lags the apt repo (#171). git for the checkout,
# iproute2 for Easy Mode's `ss`, gcovr for the coverage job (#400; scripts/coverage.sh installs
# it where it is missing), ccache for the builds and zstd for their actions/cache (#265; the
# jobs install them where they are missing).
RUN apt-get update \
    && apt-get upgrade -y --no-install-recommends \
    && apt-get install -y --no-install-recommends git iproute2 gcovr ccache zstd \
    && rosdep update --rosdistro "$ROS_DISTRO" \
    && skip="python_qt_binding rqt_gui rqt_gui_py" && if [ "$GUI" = true ]; then skip=" "; fi \
    && rosdep install --from-paths /tmp/ftv-src --ignore-src --rosdistro "$ROS_DISTRO" -y \
      --skip-keys "$skip" \
    && rm -rf /tmp/ftv-src /var/lib/apt/lists/*
ENV FTV_CI_DEPS_BUILT=${BUILT}

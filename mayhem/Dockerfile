# syntax=docker/dockerfile:1.7
#
# Commit-image Dockerfile for gz-sim (STANDALONE form).
#
# Why not the org base image (savantenvs base): gz-sim `main` needs the Gazebo "rotary" stack
# (sdformat16, gz-transport15, gz-msgs12, gz-common7, ...), which is only packaged for Ubuntu
# noble (packages.osrfoundation.org). Those packages cannot be installed on the Debian trixie
# base (they depend on noble sonames: libtinyxml2-10, libspdlog1.12-fmt9, libjsoncpp25, ...), and
# building the ~12-library stack from source is out of scope. So this image replicates the base's
# contract (SPEC 6.1) on a digest-pinned ubuntu:24.04: identities mayhem 2000 / agent 1000 /
# sandbox 10000, the build-contract ENV (CC/CXX/SANITIZER_FLAGS/LIB_FUZZING_ENGINE/SRC/
# STANDALONE_FUZZ_MAIN), clang + version-matched libFuzzer/ASan/UBSan runtimes.
FROM ubuntu:24.04@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391

ARG COMMIT
ARG REPO_URL
ARG SOURCE_DATE_EPOCH
ARG SANITIZER_FLAGS
ARG COVERAGE_FLAGS=
ARG MAYHEM_JOBS=

ENV DEBIAN_FRONTEND=noninteractive
USER root
# Toolchain (clang-18 + its compiler-rt for libFuzzer/ASan/UBSan) and the Gazebo rotary dev stack.
# With SOURCE_DATE_EPOCH set, Ubuntu's archive is pinned via snapshot.ubuntu.com.
RUN if [ -n "$SOURCE_DATE_EPOCH" ]; then \
      ts=$(date -u -d "@$SOURCE_DATE_EPOCH" +%Y%m%dT%H%M%SZ); \
      sed -i "s|^URIs: http://archive.ubuntu.com/ubuntu/|URIs: https://snapshot.ubuntu.com/ubuntu/$ts/|; s|^URIs: http://security.ubuntu.com/ubuntu/|URIs: https://snapshot.ubuntu.com/ubuntu/$ts/|" /etc/apt/sources.list.d/ubuntu.sources; \
    fi \
 && apt-get update -qq \
 && apt-get install -y -qq --no-install-recommends ca-certificates wget gnupg git \
      clang-18 libclang-rt-18-dev llvm-18 lld-18 cmake ninja-build pkg-config make >/dev/null \
 && wget -q https://packages.osrfoundation.org/gazebo.gpg -O /usr/share/keyrings/gz.gpg \
 && for r in stable nightly; do echo "deb [signed-by=/usr/share/keyrings/gz.gpg] http://packages.osrfoundation.org/gazebo/ubuntu-$r noble main" > /etc/apt/sources.list.d/gz-$r.list; done \
 && apt-get update -qq \
 && apt-get install -y -qq --no-install-recommends \
      libgz-rotary-cmake-dev libgz-rotary-common-dev libgz-rotary-fuel-tools-dev libgz-rotary-math-eigen3-dev \
      libgz-rotary-plugin-dev libgz-rotary-physics-dev libgz-rotary-rendering-dev libgz-rotary-tools-dev \
      libgz-rotary-transport-dev libgz-rotary-msgs-dev libgz-rotary-sensors-dev libgz-rotary-utils-cli-dev \
      libgz-rotary-sdformat-dev libwebsockets-dev libgl-dev >/dev/null \
 && for t in clang clang++ llvm-symbolizer llvm-ar llvm-nm llvm-ranlib llvm-profdata llvm-cov; do ln -sf /usr/bin/$t-18 /usr/local/bin/$t; done \
 && rm -rf /var/lib/apt/lists/*

# Identities (SPEC 4): mayhem 2000 builds/fuzzes, agent 1000, sandbox 10000. noble ships an
# `ubuntu` user at 1000; drop it so `agent` gets uid/gid 1000.
RUN userdel -r ubuntu 2>/dev/null || true; \
    groupadd -g 2000 mayhem && useradd -m -u 2000 -g 2000 -s /bin/bash mayhem \
 && groupadd -g 1000 agent && useradd -m -u 1000 -g 1000 -s /bin/bash agent \
 && groupadd -g 10000 sandbox && useradd -M -u 10000 -g 10000 -s /usr/sbin/nologin sandbox \
 && mkdir -p /mayhem /opt/mayhem && chown 2000:2000 /mayhem

# Build contract (same values the org base bakes).
ENV CC=clang CXX=clang++ \
    LIB_FUZZING_ENGINE=-fsanitize=fuzzer \
    SANITIZER_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g" \
    SRC=/mayhem \
    STANDALONE_FUZZ_MAIN=/mayhem/mayhem/StandaloneFuzzTargetMain.c

USER mayhem
WORKDIR /mayhem
COPY --chown=2000:2000 . /mayhem

RUN bash mayhem/build.sh

RUN if [ -f mayhem/test.sh ]; then bash mayhem/test.sh; else echo "no mayhem/test.sh"; fi

LABEL org.opencontainers.image.source="${REPO_URL}" \
      org.opencontainers.image.revision="${COMMIT}" \
      rlenv.tier="commit" \
      rlenv.source_date_epoch="${SOURCE_DATE_EPOCH}" \
      rlenv.user="mayhem"

USER mayhem
WORKDIR /mayhem

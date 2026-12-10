#!/usr/bin/env bash
#
# mayhem/build.sh — build gz-sim's fuzz harnesses and the upstream unit tests used by test.sh.
#
# 1) libgz-sim + a set of system plugins, instrumented with $SANITIZER_FLAGS + $DEBUG_FLAGS
#    (build_fuzz/, gitignored by upstream's `build_*`).
# 2) Each harness in mayhem/harnesses/ twice: libFuzzer binary + `-standalone` reproducer.
# 3) Upstream gtest unit tests with normal flags (build_tests/), RUN by mayhem/test.sh.
# Dependencies (the Gazebo rotary stack) come from the image's apt packages: no network needed.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${STANDALONE_FUZZ_MAIN:=$SRC/mayhem/StandaloneFuzzTargetMain.c}"
export CC CXX

cd "$SRC"

# System plugins loadable by the world_sdf harness (pure ECM/SDF systems; physics is not built:
# the nightly gz-physics package lags behind gz-sim main).
SYSTEMS="buoyancy hydrodynamics lift-drag thruster wind-effects buoyancy-engine triggered-publisher
         elevator diff-drive apply-link-wrench detachable-joint joint-controller touchplugin
         user-commands lighter_than_air_dynamics advanced-lift-drag log"

# --- 1) instrumented library + systems -----------------------------------------------------------
# SanitizerCoverage on the library itself (not only the harness), so libFuzzer/Mayhem see
# edges inside gz-sim and its systems.
COV_FLAGS=""
case "$LIB_FUZZING_ENGINE" in *-fsanitize=fuzzer*) COV_FLAGS="-fsanitize=fuzzer-no-link" ;; esac
FUZZ_FLAGS="-O1 $SANITIZER_FLAGS $COV_FLAGS $DEBUG_FLAGS"
cmake -G Ninja -S . -B build_fuzz \
  -DCMAKE_BUILD_TYPE=None \
  -DCMAKE_C_FLAGS="$FUZZ_FLAGS" -DCMAKE_CXX_FLAGS="$FUZZ_FLAGS" \
  -DENABLE_GUI=OFF -DBUILD_TESTING=OFF -DSKIP_PYBIND11=ON -DBUILD_DOCS=OFF
targets="gz-sim"
for s in $SYSTEMS; do targets="$targets gz-sim-$s-system"; done
cmake --build build_fuzz -j"$MAYHEM_JOBS" --target $targets

# --- 2) harnesses ---------------------------------------------------------------------------------
GZ_PKGS="gz-common gz-common-events gz-common-graphics gz-math gz-msgs gz-transport gz-plugin-loader sdformat gz-utils"
PKG_CFLAGS=$(pkg-config --cflags $GZ_PKGS)
PKG_LIBS=$(pkg-config --libs $GZ_PKGS)
HFLAGS="-std=c++17 $SANITIZER_FLAGS $DEBUG_FLAGS -O1 -I$SRC/include -I$SRC/build_fuzz/include -I$SRC/src $PKG_CFLAGS
        -DGZ_FUZZ_SYSTEM_DIR=\"$SRC/build_fuzz/lib\""
HLIBS="-L$SRC/build_fuzz/lib -lgz-sim $PKG_LIBS -lfmt -lspdlog -Wl,-rpath,$SRC/build_fuzz/lib"

$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o build_fuzz/lsan_off.o
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o build_fuzz/standalone_main.o
for h in mayhem/harnesses/*.cc; do
  name=$(basename "$h" .cc)
  # shellcheck disable=SC2086
  $CXX $HFLAGS $LIB_FUZZING_ENGINE "$h" build_fuzz/lsan_off.o $HLIBS -o "$SRC/$name"
  # shellcheck disable=SC2086
  $CXX $HFLAGS "$h" build_fuzz/standalone_main.o build_fuzz/lsan_off.o $HLIBS -o "$SRC/$name-standalone"
done

# --- 3) upstream unit tests, normal flags -----------------------------------------------------------
cmake -G Ninja -S . -B build_tests \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS" \
  -DENABLE_GUI=OFF -DBUILD_TESTING=ON -DSKIP_PYBIND11=ON -DBUILD_DOCS=OFF
cmake --build build_tests -j"$MAYHEM_JOBS" --target \
  UNIT_Conversions_TEST UNIT_ServerConfig_TEST UNIT_EntityComponentManager_TEST UNIT_SdfEntityCreator_TEST

#!/usr/bin/env bash
#
# mayhem/build.sh — builds MuseScore's engraving core (score model, native .mscx/.mscz readers,
# layout), the Guitar Pro, MusicXML and MNX importers, and the fuzz harnesses in mayhem/fuzz, using
# upstream's Qt-free configuration (tools/check_build_without_qt) — all instrumented with
# $SANITIZER_FLAGS + SanitizerCoverage. Outputs (in /mayhem/mayhem/bin):
#   fuzz_mscx fuzz_mscz fuzz_gtp fuzz_musicxml fuzz_mnx   libFuzzer targets
#   <target>-standalone                          run-once reproducers
#   score_dump                                   the functional oracle mayhem/test.sh runs
# Re-runnable and offline: the external deps come from $EXTDEPS_CACHE (filled by the Dockerfile).
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${EXTDEPS_CACHE:=/opt/toolchains/deps/extdeps}"
: "${SRC:=/mayhem}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS EXTDEPS_CACHE

cd "$SRC"
B="$SRC/mayhem/build"     # gitignored by upstream's `build` pattern
mkdir -p "$B"

# SanitizerCoverage on every object (project + harness); the engine itself is linked only into the fuzzers.
COV_FLAGS=""
[ -n "$LIB_FUZZING_ENGINE" ] && COV_FLAGS="-fsanitize=fuzzer-no-link"
# Two UBSan checks are relaxed (only these; ASan and the rest of UBSan stay on and halting):
#  - vptr: EngravingObject's constructor stores static_cast<Score*>(this) while the Score is still
#    being constructed (dom/engravingobject.cpp), reported on every score creation before any input
#    is read;
#  - float-cast-overflow: ChordDescription/ParsedChord::renderList (dom/chordlist.cpp) computes
#    `size_t finalModIdx = double(m_modifierList.size()) - 1`, which is -1.0 -> size_t for every
#    chord symbol without modifiers, so any score with a chord symbol stopped there.
NO_VPTR=""
case "$SANITIZER_FLAGS" in *undefined*|*vptr*) NO_VPTR="-fno-sanitize=vptr,float-cast-overflow" ;; esac
FLAGS="$SANITIZER_FLAGS $NO_VPTR $COV_FLAGS $DEBUG_FLAGS"

$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o "$B/standalone_main.o"
# LeakSanitizer off (build time) in every fuzz, standalone and oracle binary; ASan/UBSan stay on.
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c "$SRC/mayhem/lsan_off.cc" -o "$B/lsan_off.o"

# mnxdom (the MNX document model src/importexport/mnx FetchContent's from git at a pinned commit) is
# cloned into the image by the Dockerfile; point FetchContent at it and keep it offline.
: "${MNXDOM_SRC:=/opt/toolchains/deps/mnxdom-45bf462/src}"
[ -f "$MNXDOM_SRC/CMakeLists.txt" ] || { echo "missing $MNXDOM_SRC (cloned by mayhem/Dockerfile)" >&2; exit 1; }

# Debug build type at -O1: muse's SetupBuildEnvironment.cmake defines NDEBUG/QT_NO_DEBUG for every
# config that is not Debug, which would compile out upstream's assert/DO_ASSERT/IF_ASSERT_FAILED and turn
# checked_cast into a plain static_cast. Debug keeps them; CMAKE_*_FLAGS_DEBUG replaces CMake's -O0 -g.
cmake -S "$SRC/mayhem/fuzz" -B "$B" -GNinja \
    -DFETCHCONTENT_SOURCE_DIR_MNXDOM="$MNXDOM_SRC" -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
    -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_C_FLAGS_DEBUG="-O1" -DCMAKE_CXX_FLAGS_DEBUG="-O1" \
    -DCMAKE_C_FLAGS="$FLAGS" -DCMAKE_CXX_FLAGS="$FLAGS" \
    -DFUZZ_ENGINE="$LIB_FUZZING_ENGINE" \
    -DSTANDALONE_OBJ="$B/standalone_main.o" \
    -DLSAN_OFF_OBJ="$B/lsan_off.o"
cmake --build "$B" -j"$MAYHEM_JOBS"

OUT="$SRC/mayhem/bin"     # gitignored (mayhem/.gitignore)
mkdir -p "$OUT"
for t in fuzz_mscx fuzz_mscz fuzz_gtp fuzz_musicxml fuzz_mnx; do
    cp -f "$B/$t" "$B/$t-standalone" "$OUT/"
done
cp -f "$B/score_dump" "$OUT/"

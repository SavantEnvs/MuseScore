# Fuzz harnesses for MuseScore's score readers + layout, on top of upstream's Qt-free build
# (tools/check_build_without_qt): muse::global, muse::draw, engraving, iex_guitarpro, iex_musicxml,
# plus the Qt-free iex_mnx module (mnxdom).
# FUZZ_ENGINE (e.g. -fsanitize=fuzzer) links the fuzzers; STANDALONE_OBJ (the compiled
# StandaloneFuzzTargetMain.c) links the run-once *-standalone reproducers. LSAN_OFF_OBJ (mayhem/lsan_off.cc,
# compiled by build.sh) turns leak detection off in every binary.
cmake_minimum_required(VERSION 3.16)

project(musescore_fuzz LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

set(MU_ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(MUSE_FRAMEWORK_PATH ${MU_ROOT}/muse)
set(MUSE_FRAMEWORK_SRC_PATH ${MUSE_FRAMEWORK_PATH}/framework)

set(CMAKE_MODULE_PATH
    ${MU_ROOT}/buildscripts
    ${MU_ROOT}/buildscripts/cmake
    ${MUSE_FRAMEWORK_PATH}/buildscripts/cmake
    ${MUSE_FRAMEWORK_SRC_PATH}/cmake
    ${CMAKE_MODULE_PATH}
)

include(GetCompilerInfo)
include(SetupBuildEnvironment)
include(GetPlatformInfo)

include_directories(${CMAKE_CURRENT_LIST_DIR} ${MU_ROOT}/src)

set(MUSE_QT_SUPPORT OFF)
include(${MUSE_FRAMEWORK_SRC_PATH}/cmake/MuseSetupConfiguration.cmake)

set(EXTDEPS_DIR "${MU_ROOT}/muse_deps")
include(${EXTDEPS_DIR}/buildtools/manifest.cmake)
include(${MUSE_FRAMEWORK_PATH}/buildscripts/cmake/ExtDepsManifest.cmake)

set(GLOBAL_NO_INTERNAL ON)
add_subdirectory(${MUSE_FRAMEWORK_SRC_PATH}/global global)

set(DRAW_NO_INTERNAL ON)
add_subdirectory(${MUSE_FRAMEWORK_SRC_PATH}/draw draw)

set(ENGRAVING_NO_INTERNAL ON)
set(ENGRAVING_NO_ACCESSIBILITY ON)
add_subdirectory(${MU_ROOT}/src/engraving engraving)

add_subdirectory(${MU_ROOT}/src/importexport/guitarpro guitarpro)

set(MUSICXML_NO_INTERNAL ON)
add_subdirectory(${MU_ROOT}/src/importexport/musicxml musicxml)

# MNX importer: upstream's module CMake, unchanged. Its JSON deps come from muse_deps, as upstream's
# buildscripts/cmake/DependencyManifest.cmake requires them; mnxdom itself is a git FetchContent at the
# commit the module pins, which build.sh points at the copy the Dockerfile cloned (offline re-runs).
set(MUE_BUILD_IMPEXP_MNX_MODULE ON)
require_dep(nlohmann_json)
require_dep(json_schema_validator)
add_subdirectory(${MU_ROOT}/src/importexport/mnx mnx)
# Three make_ret(Code, String) calls rely on Qt's QString overload; mnx_qtfree_shim.h supplies a String one.
target_compile_options(iex_mnx PRIVATE -include ${CMAKE_CURRENT_LIST_DIR}/mnx_qtfree_shim.h)

# Harness environment + upstream's SMuFL font class (Qt-free, excluded by ENGRAVING_NO_INTERNAL).
add_library(mayhem_fuzz_env STATIC
    fuzz_env.cpp
    ${MU_ROOT}/src/engraving/internal/engravingfont.cpp
)
target_include_directories(mayhem_fuzz_env PUBLIC
    ${MU_ROOT} ${MU_ROOT}/src ${MU_ROOT}/src/engraving ${MU_ROOT}/src/engraving/infrastructure ${MUSE_FRAMEWORK_SRC_PATH} ${MUSE_FRAMEWORK_SRC_PATH}/global
)
target_link_libraries(mayhem_fuzz_env PUBLIC muse::global muse::draw engraving iex_guitarpro iex_musicxml iex_mnx)

function(mayhem_fuzzer name src)
    add_executable(${name} ${src} ${LSAN_OFF_OBJ})
    target_link_libraries(${name} PRIVATE mayhem_fuzz_env)
    target_link_options(${name} PRIVATE ${FUZZ_ENGINE})
    add_executable(${name}-standalone ${src} ${LSAN_OFF_OBJ} ${STANDALONE_OBJ})
    target_link_libraries(${name}-standalone PRIVATE mayhem_fuzz_env)
    foreach(t ${name} ${name}-standalone)
        target_compile_definitions(${t} PRIVATE ${ARGN})
    endforeach()
endfunction()

separate_arguments(FUZZ_ENGINE)
mayhem_fuzzer(fuzz_mscx fuzz_score.cpp SCORE_SUFFIX=".mscx")
mayhem_fuzzer(fuzz_mscz fuzz_score.cpp SCORE_SUFFIX=".mscz")
mayhem_fuzzer(fuzz_gtp fuzz_gtp.cpp)
mayhem_fuzzer(fuzz_musicxml fuzz_musicxml.cpp)
mayhem_fuzzer(fuzz_mnx fuzz_mnx.cpp)

# The functional oracle run by mayhem/test.sh.
add_executable(score_dump score_dump.cpp ${LSAN_OFF_OBJ})
target_link_libraries(score_dump PRIVATE mayhem_fuzz_env)

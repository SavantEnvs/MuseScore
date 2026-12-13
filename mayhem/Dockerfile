# syntax=docker/dockerfile:1.7
#
# Commit image for MuseScore: the engraving core + Guitar Pro + MusicXML + MNX importers built Qt-free
# (upstream's tools/check_build_without_qt configuration) with ASan+UBSan, plus libFuzzer harnesses.
#
#   DOCKER_BUILDKIT=1 docker build -f mayhem/Dockerfile --build-arg COMMIT=$(git rev-parse HEAD) -t musescore .
FROM ghcr.io/savantenvs/base:20261023

ARG COMMIT
ARG REPO_URL
ARG SOURCE_DATE_EPOCH
ARG SANITIZER_FLAGS
ARG COVERAGE_FLAGS=
ARG MAYHEM_JOBS=

# muse_deps (the git submodule upstream's CMake resolves external deps with) downloads zlib,
# nlohmann_json and json_schema_validator (prebuilt), pugixml, utfcpp and picojson at configure time, each checked against the sha256 in
# muse_deps' recipes. Its download cache is pinned here, $HOME-independent, so build.sh's configure
# resolves them offline on every re-run (SPEC §6.5).
ENV EXTDEPS_CACHE=/opt/toolchains/deps/extdeps

USER mayhem
WORKDIR /mayhem
COPY --chown=2000:2000 . /mayhem

# mnxdom (the MNX document model): src/importexport/mnx/CMakeLists.txt FetchContent's it from git at
# MNXDOM_GIT_TAG; clone that commit once so build.sh's FETCHCONTENT_SOURCE_DIR_MNXDOM resolves offline.
# Its own JSON deps (nlohmann_json, json_schema_validator) come from muse_deps below.
ARG MNXDOM_COMMIT=45bf46221c00411e968c851ff9a1be4e202af5c2
ENV MNXDOM_SRC=/opt/toolchains/deps/mnxdom-45bf462/src

# Fill the extdeps cache once (network): a configure-only run of the harness tree in a scratch dir.
USER root
RUN mkdir -p "$MNXDOM_SRC" && cd "$MNXDOM_SRC" \
 && git init -q && git remote add origin https://github.com/rpatters1/mnxdom.git \
 && git fetch -q --depth 1 origin "$MNXDOM_COMMIT" && git checkout -q FETCH_HEAD \
 && test "$(git rev-parse HEAD)" = "$MNXDOM_COMMIT" \
 && chmod -R a+rX "$MNXDOM_SRC"
RUN mkdir -p "$EXTDEPS_CACHE" \
 && cmake -S /mayhem/mayhem/fuzz -B /tmp/extdeps-prefetch -GNinja \
    -DFETCHCONTENT_SOURCE_DIR_MNXDOM="$MNXDOM_SRC" -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
    >/tmp/extdeps-prefetch.log 2>&1 \
    || (cat /tmp/extdeps-prefetch.log; exit 1) \
 && rm -rf /tmp/extdeps-prefetch /tmp/extdeps-prefetch.log \
 && chmod -R a+rX "$EXTDEPS_CACHE"
USER mayhem

RUN if [ -x /opt/mayhem/ccache/prefill ]; then /opt/mayhem/ccache/prefill bash mayhem/build.sh; \
    else bash mayhem/build.sh; fi

RUN if [ -f mayhem/test.sh ]; then bash mayhem/test.sh; else echo "no mayhem/test.sh"; fi

LABEL org.opencontainers.image.source="${REPO_URL}" \
      org.opencontainers.image.revision="${COMMIT}" \
      rlenv.tier="commit" \
      rlenv.source_date_epoch="${SOURCE_DATE_EPOCH}" \
      rlenv.user="mayhem"

USER mayhem
WORKDIR /mayhem

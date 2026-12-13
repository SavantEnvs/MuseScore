#!/usr/bin/env bash
#
# mayhem/test.sh — functional oracle. Upstream's own unit tests need the Qt build (gtest + Qt6 >= 6.10),
# which this Qt-free commit image does not have, so this runs mayhem/bin/score_dump (built by
# build.sh from upstream's readers + layout) on upstream test scores and diffs the printed summary
# (parts, staves, measures, chords, notes, rests, excerpts, pages, systems) against golden files in
# mayhem/oracle/<score>.expected. A no-op or broken reader/layout changes the summary and fails.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SRC:=/mayhem}"
cd "$SRC"

emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

DUMP="$SRC/mayhem/bin/score_dump"
if [ ! -x "$DUMP" ]; then
  echo "missing $DUMP — run mayhem/build.sh first" >&2
  emit_ctrf "score-dump-golden" 0 1
  exit 1
fi

passed=0; failed=0
while IFS='|' read -r input expected; do
  [ -n "$input" ] || continue
  # score_dump's summary lines only (the engraving core also logs to stdout)
  got="$("$DUMP" "$SRC/$input" 2>/dev/null | grep -E '^(parts|staves|measures|chords|notes|rests|excerpts|pages|systems|load failed)( |$)')"
  if [ "$got" == "$(cat "$SRC/mayhem/oracle/$expected")" ]; then
    passed=$((passed + 1)); echo "PASS $input"
  else
    failed=$((failed + 1)); echo "FAIL $input"; diff <(echo "$got") "$SRC/mayhem/oracle/$expected" | head -20
  fi
done < "$SRC/mayhem/oracle/cases.txt"

emit_ctrf "score-dump-golden" "$passed" "$failed"

#!/bin/sh
# Bindings, then everything (or the named targets). Shows errors and warnings only.
# BUILD=build-cargo FEATURES="presence;cargo" tools/build.sh st2     a folder of one's own, with only these features
cd "$(dirname "$0")/.." || exit 1
B=${BUILD:-build}
python tools/re/genbindings.py | grep -v "the first is used"
cmake -S . -B "$B" -DST2_FEATURE_LIST="$FEATURES" >/dev/null || exit 1
cmake --build "$B" --config Release ${1:+--target "$@"} -- -v:m -nologo > "$B/build.log" 2>&1; r=$?
grep -E "error|warning" "$B/build.log" | sed 's/ \[C:.*//; s/.*stranded-together-2[\\/]//' | sort -u | head -${LINES_MAX:-40}
[ $r = 0 ] && echo "built $B" || echo "BUILD FAILED"
exit $r

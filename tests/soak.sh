#!/bin/bash
# Many random seeds of the tests where everybody writes everything and where players come and go, side by side (900 in about a minute): [BUILD=build] [JOBS=12] tests/soak.sh [seeds] [first]
cd "$(dirname "$0")/.." && export B=${BUILD:-build} && seq "${2:-1}" "$((${2:-1} + ${1:-160} - 1))" | xargs -P "${JOBS:-12}" -I{} sh -c './$B/tests/Release/core_tests.exe seed {} > $B/soak-{}.txt 2>&1 || { echo "seed {}: $(tail -1 $B/soak-{}.txt)"; }'
echo "failed: $(grep -l FAILED $B/soak-*.txt | wc -l) of $(ls $B/soak-*.txt | wc -l)"; rm -f $B/soak-*.txt

#!/bin/sh
# Two games, up to the point where all stand in the world:  FEATURES="presence;..." tools/live2.sh [explore3: three games]     then tools/ask.py -g host|g1|g2
cd "$(dirname "$0")/.." || exit 1
python -c "import sys; sys.path.insert(0, 'tools'); import turn; turn.check()" || exit 1     # tools/turn.py
[ -d build/turn.lock ] || [ -n "$ST2_TURN" ] || { echo "refused: nobody has the turn. File a test instead: python tools/testq.py submit <file> --label <you>. Or, for games of your own: ST2_TURN=<your label> $0 $*"; exit 1; }
out=$(tools/build.sh st2 st2_phantoms) || { echo "$out" | tail -20; exit 1; }     # never test the old build by mistake
(build/tools/st2-testenv.exe run "${1:-explore2}" --bin "${BUILD:-build}/Release" > build/live2.txt 2>&1 &)
last=g1; [ "$1" = explore3 ] && last=g2
for i in $(seq 80); do
  sleep 1                      # first of all: was it refused? Else the games of somebody's other run would answer here
  grep -q "^[0-9:.]* *\(fail\|refused\)\|^another run is going on" build/live2.txt && { tail -12 build/live2.txt; exit 1; }
  python tools/ask.py -g "$last" status 2>/dev/null | grep -q '"take": "done"' && break
done
echo "all in the world after $i s"

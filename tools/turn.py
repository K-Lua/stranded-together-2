# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""Several people or agents test on one PC, one run at a time (build/turn.sh). A command goes to whatever game is running, so a loop
somebody forgot would reach the next one's game: it is refused unless ST2_TURN names whose turn it is. Without build/turn.sh nothing changes."""
import os, sys
_lock = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "build", "turn.lock")
def check():
    try:
        if not os.path.exists(os.path.join(_lock, "strict")): return
        with open(os.path.join(_lock, "who"), encoding="utf-8") as f: who = f.read().strip()
    except OSError:
        return
    me = os.environ.get("ST2_TURN", "")
    if me != who:
        sys.exit("refused: it is the turn of '%s', and you are '%s'. Set ST2_TURN=<your label> for the command, and send only while the turn is yours" % (who, me or "nobody"))

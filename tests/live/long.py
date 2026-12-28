# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""The standard long test (tools/longtest.py): two real games and six players without one do everything that players do. It keeps the queue busy for
almost half an hour: for the end of a round."""
import longtest

NEEDS = dict(games=2, phantoms=6, minutes=45)


def test(t):
    longtest.play_through(longtest.ORDER)

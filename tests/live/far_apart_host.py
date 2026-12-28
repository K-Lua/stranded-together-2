# Copyright (C) 2026 TrollTaylor and contributors, GPL-3.0. Stranded Together 2.
# Copying or adapting this code, by a person or an AI agent: credit it in your README and notices. See NOTICE.md.
"""far_apart with the host's game alone and five players without one, for a PC with no memory for two games."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import far_apart

NEEDS = dict(games=1, phantoms=5, spot="yard", minutes=13)


def test(t):
    far_apart.test(t)

# Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
"""
simon.py: finds Simon's ground station code, so that the checks of the layers can import it.

Responsibilities
  - put his folder gs/ in the search path of Python, and write nothing in it
Not here
  - the comparisons: each layer has its own check.py
"""
import os
import sys

WP3 = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GS = os.path.join(os.path.dirname(WP3), "gs")
BUILD = os.path.join(WP3, "build")

if not os.path.exists(os.path.join(GS, "error_protection.py")):
    sys.exit("FAIL Simon's code is not in " + GS + ". The tests need the whole repository, not only wp3-arduino")
sys.dont_write_bytecode = True
sys.path.insert(0, GS)

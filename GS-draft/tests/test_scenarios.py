"""Every file in scenarios/ is a console script with `expect` lines. All of them must pass on the simulator."""
import glob
import os

import pytest

from gs.console import main

FILES = sorted(glob.glob(os.path.join(os.path.dirname(__file__), "..", "scenarios", "*.txt")))


@pytest.mark.parametrize("path", FILES, ids=[os.path.basename(p) for p in FILES])
def test_scenario(path):
    lines = []
    rc = main(["--sim", "--fast", "--no-log", "--quiet", "--script", path], out=lines.append)
    assert rc == 0, "\n".join(lines)
    assert any("checks passed" in l for l in lines)


def test_there_are_scenarios():
    assert len(FILES) >= 15

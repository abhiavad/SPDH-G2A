#!/usr/bin/env python3
# Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
"""
run_tests.py: tests every layer that exists, from the lowest to the highest.

Usage, on Windows, Linux or Mac. Needs Python and g++:
    python tests/run_tests.py        all layers that exist
    python tests/run_tests.py 6      the layers up to and including step 6

Responsibilities
  - find the layers: src/wp3_abhi/<number>_<name>/ has the code, and the folder with the same name in
    tests/wp3_abhi/ has its test. 01_team_code has only a test: its code is from Jos and Lucho
  - build each layer from a copy that holds only that layer and the ones below it. A layer that
    needs a higher one does not build
  - run the check.py of a layer, if it has one, and then its test.cpp
Not here
  - the checks themselves: they are in the folder of each layer
  - a build for the Uno: the Arduino IDE does that, from the step that has a sketch
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(HERE, "build")
LAYERS = os.path.join(BUILD, "layers")  # the copy that grows with every layer
CODE = "src/wp3_abhi"
TESTS = "tests/wp3_abhi"
TEAM = ["src/wp2_jos", "src/wp4_lucho"]

# ==========================================================
# THE COMPILER
# ==========================================================

NO_COMPILER = """NOT TESTED: g++ was not found.
  Windows: run this once in PowerShell, then open a new PowerShell window:
      winget install --exact --id BrechtSanders.WinLibs.POSIX.UCRT
  Ubuntu: sudo apt install g++"""


def run(command):
    """Runs a command in the folder wp3-arduino and shows what it prints. True when it succeeds."""
    return subprocess.run(command, cwd=HERE).returncode == 0


def compiler_flags():
    """The memory checks stop a test that reads or writes outside an array. g++ on Windows often lacks them."""
    strict = ["-std=c++11", "-fsanitize=address,undefined"]
    source, program = os.path.join(BUILD, "try.cpp"), os.path.join(BUILD, "try.exe")
    with open(source, "w") as f:
        f.write("int main() { return 0; }\n")
    try:
        quiet = {"stdout": subprocess.DEVNULL, "stderr": subprocess.DEVNULL}
        if subprocess.run(["g++"] + strict + ["-o", program, source], **quiet).returncode == 0 \
                and subprocess.run([program], **quiet).returncode == 0:
            return strict
    except OSError:
        pass
    print("Note: this g++ has no memory checks. The tests run without them.")
    return ["-std=c++11", "-static"]


def build_and_run(name, flags, sources):
    program = os.path.join(BUILD, name + ".exe")
    return run(["g++"] + flags + ["-Wall", "-o", program] + sources) and run([program])


# ==========================================================
# THE LAYERS
# ==========================================================

def numbered(folder):
    """The folders <number>_<name>, in the order of their number."""
    place = os.path.join(HERE, folder)
    names = os.listdir(place) if os.path.isdir(place) else []
    return sorted(n for n in names if n[:2].isdigit() and n[2:3] == "_")


def copy(folder):
    shutil.copytree(os.path.join(HERE, folder), os.path.join(LAYERS, folder))


def sources(folder):
    """All .cpp files of the copy below `folder`."""
    return sorted(os.path.join(place, name) for place, _, names in os.walk(os.path.join(LAYERS, folder))
                  for name in names if name.endswith(".cpp"))


def test_lucho(flags):
    """His own tests print every step, so they go to a file. Only the last line is shown."""
    program, output = os.path.join(BUILD, "test_wp4.exe"), os.path.join(BUILD, "test_wp4.txt")
    if not run(["g++", "-std=c++11", "-Wall", "-Isrc/wp4_lucho", "-o", program, "tests/wp4_lucho/test.cpp"]
               + [f for f in flags if f == "-static"] + sources("src/wp4_lucho")):
        return False
    with open(output, "w") as f:
        passed = subprocess.run([program], cwd=HERE, stdout=f).returncode == 0
    with open(output) as f:
        print("Lucho's own tests: " + f.read().strip().splitlines()[-1])
    return passed


def test_layer(layer, flags):
    print("\n" + layer)
    place = TESTS + "/" + layer
    if not os.path.exists(os.path.join(HERE, place, "test.cpp")):
        print("FAIL there is no " + place + "/test.cpp")
        return False
    if os.path.isdir(os.path.join(HERE, CODE, layer)):
        copy(CODE + "/" + layer)
    copy(place)
    if os.path.exists(os.path.join(HERE, place, "check.py")) and not run([sys.executable, "-I", place + "/check.py"]):
        return False
    test = os.path.join(LAYERS, place, "test.cpp")
    return build_and_run("test_" + layer, flags + ["-Wextra", "-Wshadow", "-I" + BUILD], [test] + sources("src"))


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(line_buffering=True)  # our lines stay in order with those of the tests
    last = int(sys.argv[1]) if len(sys.argv) > 1 else 99
    layers = [n for n in sorted(set(numbered(CODE) + numbered(TESTS))) if int(n[:2]) <= last]
    if shutil.which("g++") is None:
        print(NO_COMPILER)
        return 1
    shutil.rmtree(LAYERS, ignore_errors=True)
    os.makedirs(LAYERS)
    for folder in TEAM:
        copy(folder)
    for name in os.listdir(os.path.join(HERE, TESTS)):  # the files that several layers use
        if name.endswith(".h"):
            os.makedirs(os.path.join(LAYERS, TESTS), exist_ok=True)
            shutil.copy(os.path.join(HERE, TESTS, name), os.path.join(LAYERS, TESTS, name))

    flags = compiler_flags()
    for layer in layers:
        passed = test_layer(layer, flags) and (layer != "01_team_code" or test_lucho(flags))
        if not passed:
            print("\nFAILED at " + layer + ". The layers above it were not tested.")
            return 1
    print("\nPASSED. Layers: " + ", ".join(layers))
    return 0


if __name__ == "__main__":
    sys.exit(main())

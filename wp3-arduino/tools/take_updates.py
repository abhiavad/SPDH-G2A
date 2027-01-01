#!/usr/bin/env python3
# Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
"""
take_updates.py: brings the newest code of Jos, Lucho and Simon into WP3. Run it after
every git pull.

Usage, in the folder wp3-arduino:
    python tools/take_updates.py            take what is new, test it, undo it if it does not fit
    python tools/take_updates.py --check    only say whether our copies are the newest
    python tools/take_updates.py --keep     take it and keep it, also if it does not fit yet
    python tools/take_updates.py --from X   look only on branch X, such as origin/wp4-fdir-draft
    python tools/take_updates.py --test     take nothing, only test what is here now

It reads the branches that "git fetch --all" brought in, such as origin/main. No other branch has
to be checked out or merged for this.

Why copies: the Arduino IDE only builds files inside the sketch folder.

Responsibilities
  - find a teammate's folder by one of its files, so that folder and branch names may change
  - copy the files unchanged, and write in SOURCE.txt where they came from
  - test each teammate's update separately, and put the old copy back if it does not fit
  - without g++: build the sketches for the Uno with the Arduino IDE's own compiler program
  - notice when somebody edited a copy
Not here
  - changing their code, committing, or pushing. It only changes files on this computer.
"""
import glob
import hashlib
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# ==========================================================
# WHAT WE TAKE
# ==========================================================

# marker: the file that tells which folder is theirs
# names:  the files to take. None = every .h and .cpp file, with the tests kept apart
# copy:   where the sketch has them
# check:  the USB check that needs the same files, and what else belongs in that folder.
#         None = only our computer tests use them, so the board does not need them
TEAMMATES = [
    {"who": "Jos (CRC and Hamming)", "marker": "codec.h", "names": ["codec.h", "codec.cpp"],
     "copy": "src/wp2", "tests": None, "adapter": "src/can_frame.cpp",
     "check": "bringup/uno_check", "others": {"can_frame.h", "can_frame.cpp", "icd.h"}},
    {"who": "Lucho (storage)", "marker": "fdir.h", "names": None,
     "copy": "src/wp4", "tests": "tests/wp4", "adapter": "src/wp4_store.cpp or src/uno_eeprom.h",
     "check": "bringup/storage_check", "others": {"uno_eeprom.h"}},
    {"who": "Simon (expected answers in the tests)", "marker": "error_protection.py",
     "names": ["error_protection.py", "fake_STM32.py", "icd.py", "logbook.py", "meanings.py",
               "packets.py", "settings.py"],
     "copy": "tests/wp1", "tests": None, "adapter": "tests/check_with_simon.py",
     "check": None, "others": set()},
]


def path(name):
    return os.path.join(HERE, *name.split("/"))


def git(*args):
    r = subprocess.run(["git", "-C", HERE] + list(args), stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    return r.stdout if r.returncode == 0 else None


def text(data):
    return data.decode("utf-8", "replace").replace("\r\n", "\n")


def fingerprint(files):
    joined = "".join(name + "\n" + files[name] for name in sorted(files))
    return hashlib.sha256(joined.encode("utf-8")).hexdigest()[:16]


# ==========================================================
# THEIR FILES
# ==========================================================

def newest(mate, only):
    """(branch, commit, folder) of the newest version outside our own folder, or None."""
    ours = text(git("rev-parse", "--show-prefix") or b"").strip()
    names = text(git("for-each-ref", "--format=%(refname:short)", "refs/remotes") or b"").split()
    refs = [only] if only else ["HEAD"] + [n for n in names if "/" in n and not n.endswith("/HEAD")]
    found = []
    for ref in refs:
        listing = text(git("ls-tree", "-r", "--name-only", "--full-tree", ref) or b"").splitlines()
        for name in listing:
            if os.path.basename(name) != mate["marker"] or (ours and name.startswith(ours)):
                continue
            folder = os.path.dirname(name)
            watched = [":/" + folder + "/" + n for n in mate["names"]] if mate["names"] else [":/" + folder]
            when, commit = text(git("log", "-1", "--format=%ct %h", ref, "--", *watched)).split()
            found.append((int(when), ref == "origin/main", ref, commit, folder))  # main wins when equal
    return sorted(found, reverse=True)[0][2:] if found else None


def read_theirs(mate, ref, folder):
    """The program files and the test files, as two dictionaries."""
    program, tests = {}, {}
    for full in text(git("ls-tree", "--name-only", "--full-tree", ref, folder + "/")).splitlines():
        name = os.path.basename(full)
        wanted = name in mate["names"] if mate["names"] else name.endswith((".h", ".cpp"))
        if not wanted:
            continue
        content = text(git("show", ref + ":" + full))
        is_test = mate["tests"] and ("int main(" in content or name.startswith("fake"))
        (tests if is_test else program)[name] = content
    return program, tests


# ==========================================================
# OUR COPIES
# ==========================================================

def read_copy(folder):
    result = {}
    for name in os.listdir(path(folder)):
        if name.endswith((".h", ".cpp", ".py")):
            with open(os.path.join(path(folder), name), encoding="utf-8", newline="") as f:
                result[name] = f.read().replace("\r\n", "\n")
    return result


def write_copy(folder, files, leave=()):
    for name in read_copy(folder):
        if name not in files and name not in leave:
            os.remove(os.path.join(path(folder), name))
    for name, content in files.items():
        with open(os.path.join(path(folder), name), "w", encoding="utf-8", newline="\n") as f:
            f.write(content)


def read_source(mate):
    with open(os.path.join(path(mate["copy"]), "SOURCE.txt"), encoding="utf-8") as f:
        return dict(line.strip().split(": ", 1) for line in f if ": " in line)


def install(mate, program, tests, ref, commit, folder):
    write_copy(mate["copy"], program)
    if mate["check"]:
        write_copy(mate["check"], program, mate["others"])
    if mate["tests"]:
        write_copy(mate["tests"], tests)
    with open(os.path.join(path(mate["copy"]), "SOURCE.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("Unchanged copy of a teammate's code. Do not edit it: tools/take_updates.py replaces it.\n"
                "from: %s\nbranch: %s\ncommit: %s\nfolder: %s\nfingerprint: %s\n"
                % (mate["who"], ref, commit, folder, fingerprint(program)))


# ==========================================================
# TEST
# ==========================================================

def shell():
    """The sh program. On Windows it comes with Git, but is not always in the search path."""
    found = shutil.which("sh")
    if found or os.name != "nt":
        return found
    folder = os.path.dirname(os.path.dirname(shutil.which("git") or ""))
    for place in ("bin/sh.exe", "usr/bin/sh.exe"):
        if os.path.exists(os.path.join(folder, place)):
            return os.path.join(folder, place)
    return None


def run(title, command):
    """Runs one test and shows the lines that matter. True when it passes."""
    print("  " + title + " ...", flush=True)
    r = subprocess.run(command, cwd=HERE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    lines = text(r.stdout).splitlines()
    important = [l for l in lines if any(w in l for w in ("rror", "FAIL", "checks", "differ", "Sketch uses"))]
    print("\n".join("    " + l for l in important[:25]))
    return r.returncode == 0


def arduino_cli():
    """The compiler program of the Arduino IDE, or None. The IDE does not put it in the search path."""
    found = shutil.which("arduino-cli")
    if found or os.name != "nt":
        return found
    # Place since IDE 2.3, and the older one:
    # https://forum.arduino.cc/t/arudino-cli-exe-missing-from-2-3-2/1282627
    for base in ("LOCALAPPDATA", "ProgramFiles", "ProgramFiles(x86)"):
        for middle in ("", "Programs"):
            for end in ("lib/backend/resources", "node_modules/arduino-ide-extension/build"):
                exe = glob.glob(os.path.join(glob.escape(os.environ.get(base) or "-"), middle, "*rduino*",
                                             "resources", "app", *end.split("/"), "arduino-cli.exe"))
                if exe:
                    return exe[0]
    return None


def builds(cli, sketches):
    """Options: https://docs.arduino.cc/arduino-cli/commands-reference/arduino-cli_compile"""
    compile_for_uno = [cli, "compile", "-b", "arduino:avr:uno", "--libraries", path("libraries")]
    usb_test = ["--build-property", "compiler.cpp.extra_flags=-DWP3_USB_TEST=1"]
    return (run("Building the real program for the Uno", compile_for_uno + [HERE])
            and run("Building the USB test for the Uno", compile_for_uno + usb_test + [HERE])
            and all(run("Building " + s, compile_for_uno + [path(s)]) for s in sketches))


def simon_answers():
    """Everything Simon's code answers to a fixed list of questions. None when it does not run."""
    os.makedirs(path("build"), exist_ok=True)
    name = path("build/simon_reference.h")
    r = subprocess.run([sys.executable, "-I", path("tests/check_with_simon.py"), "--reference", name],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode != 0:
        return None
    with open(name, encoding="utf-8") as f:
        return f.read()


def tests_pass(mate=None, answers_before=None):
    """TAKEN, BUILDS, NOT TESTED, or None when something fails. Without a teammate: tests everything."""
    if not run("Comparing with Simon's code", [sys.executable, "-I", "tests/check_with_simon.py"]):
        return None
    if shutil.which("g++") and shell():
        ok = run("Running all computer tests, about a minute", [shell(), "tests/run_tests.sh"])
        return "TAKEN" if ok else None
    if mate and not mate["check"]:
        # The board does not use these files. Our code was tested with his earlier answers, so
        # equal answers mean that it still fits.
        if simon_answers() == answers_before:
            return "TAKEN"
        print("    FAIL his code gives other answers than before. Ask Simon, or run the tests with g++")
        return None
    cli = arduino_cli()
    if not cli:
        return "NOT TESTED"
    sketches = [mate["check"]] if mate else [m["check"] for m in TEAMMATES if m["check"]] + ["bringup/can_check"]
    return "BUILDS" if builds(cli, sketches) else None


# ==========================================================
# ONE TEAMMATE
# ==========================================================

def update(mate, only, options):
    """Returns SAME, TAKEN, BUILDS, NOT TESTED, OLD, NOT TAKEN, KEPT, EDITED or NOT FOUND."""
    ours = read_copy(mate["copy"])
    source = read_source(mate)
    print(mate["who"] + ":")
    if fingerprint(ours) != source["fingerprint"]:
        print("  Somebody edited %s. See the change with: git diff %s" % (mate["copy"], mate["copy"]))
        return "EDITED"
    found = newest(mate, only)
    if not found:
        print("  No %s found. Run 'git fetch --all' first. If the file was renamed, change TEAMMATES"
              " in this script." % mate["marker"])
        return "NOT FOUND"
    ref, commit, folder = found
    program, tests = read_theirs(mate, ref, folder)
    old_tests = read_copy(mate["tests"]) if mate["tests"] else {}
    print("  Newest: %s, commit %s, folder %s" % (ref, commit, folder))
    changed = sorted(n for n in set(ours) | set(program) if ours.get(n) != program.get(n))
    if not changed and old_tests == tests:
        return "SAME"
    print("  Changed: " + (", ".join(changed) or "only the tests"))
    if "--check" in options:
        return "OLD"

    answers_before = None if mate["check"] else simon_answers()
    install(mate, program, tests, ref, commit, folder)
    passed = tests_pass(mate, answers_before)
    if passed:
        return passed
    if "--keep" in options:
        print("  Adapt " + mate["adapter"])
        return "KEPT"
    install(mate, ours, old_tests, source["branch"], source["commit"], source["folder"])
    print("  The lines above say what does not fit. The old copy is back.")
    return "NOT TAKEN"


MEANING = {
    "SAME": "our copy is the newest",
    "TAKEN": "new version taken and tested. Commit the folder wp3-arduino",
    "BUILDS": "new version taken. It builds for the Uno, but it is NOT TESTED yet.\n"
              "    Run the USB tests of the README on the Uno, then commit",
    "NOT TESTED": "new version taken, NOT TESTED: no g++ and no arduino-cli found.\n    Click Verify in the Arduino IDE for wp3-arduino.ino and the sketches in bringup",
    "OLD": "OUR COPY IS OLD. Run: python tools/take_updates.py",
    "NOT TAKEN": "NEW VERSION DOES NOT FIT YET. The old copy still works",
    "KEPT": "NEW VERSION KEPT, BUT IT DOES NOT FIT YET",
    "EDITED": "STOPPED: the copy was edited by hand. Undo that first",
    "NOT FOUND": "STOPPED: their files were not found",
}


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(errors="replace")  # a Windows terminal may lack a character
    options = sys.argv[1:]
    only = options[options.index("--from") + 1] if "--from" in options else None
    if "--test" in options:
        print("Testing what is here now. Nothing is taken or changed.")
        passed = tests_pass()
        print("\nRESULT\n  " + {"TAKEN": "all computer tests pass",
                                "BUILDS": "all sketches build for the Uno. The computer tests need g++, which is not here",
                                "NOT TESTED": "only Simon's values are compared: no g++ and no arduino-cli found",
                                None: "SOMETHING FAILS. See the lines above"}[passed])
        return 0 if passed else 1
    if git("rev-parse", "HEAD") is None:
        print("STOPPED: this folder is not inside a git repository.")
        return 1
    results = [(mate["who"], update(mate, only, options)) for mate in TEAMMATES]
    print("\nRESULT")
    for who, result in results:
        print("  %s: %s" % (who, MEANING[result]))
    return 0 if all(r in ("SAME", "TAKEN", "BUILDS", "NOT TESTED") for _, r in results) else 1


if __name__ == "__main__":
    sys.exit(main())

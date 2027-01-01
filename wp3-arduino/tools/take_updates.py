#!/usr/bin/env python3
# Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
"""
take_updates.py: brings the newest code of Jos, Lucho and Simon into WP3. Run it after
every git pull.

Usage, in the folder wp3-arduino:
    python tools/take_updates.py            take what is new, test it, undo it if it does not fit
    python tools/take_updates.py --check    only say whether we use the newest
    python tools/take_updates.py --keep     take it and keep it, also if it does not fit yet
    python tools/take_updates.py --from X   look only on branch X, such as origin/wp4-fdir-draft
    python tools/take_updates.py --test     take nothing, only test what is here now

It reads the branches that "git fetch --all" brought in, such as origin/main. No other branch has
to be checked out or merged for this.

Jos and Lucho: the Arduino IDE only builds files inside the sketch folder, so src/ has copies.
Simon: only our computer tests use his code. They read it from his own folder gs/, so nothing is
copied. This script tests his newest version; it arrives here when his branch is merged.

Responsibilities
  - find a teammate's folder by one of its files, so that folder and branch names may change
  - copy the files of Jos and Lucho unchanged, and write in SOURCE.txt where they came from
  - test each teammate's update separately, and put the old copy back if it does not fit
  - without g++: build the sketch for the Uno with the Arduino IDE's own compiler program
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
# copy:   where the sketch has them. None = nothing is copied
TEAMMATES = [
    {"who": "Jos (CRC and Hamming)", "marker": "codec.h", "names": ["codec.h", "codec.cpp"],
     "copy": "src/wp2_jos", "tests": None, "adapter": "src/wp3_abhi/program/can_frame.cpp"},
    {"who": "Lucho (storage)", "marker": "fdir.h", "names": None,
     "copy": "src/wp4_lucho", "tests": "tests/wp4_lucho",
     "adapter": "src/wp3_abhi/program/wp4_store.cpp, src/wp3_abhi/program/icd.h or"
                " src/wp3_abhi/board/uno_eeprom.h"},
    {"who": "Simon (expected answers in the tests)", "marker": "error_protection.py",
     "names": ["error_protection.py", "fake_STM32.py", "icd.py", "logbook.py", "meanings.py",
               "packets.py", "settings.py"],
     "copy": None, "tests": None, "adapter": "tests/wp3_abhi/check_with_simon.py"},
]
SIMON_CHECK = "tests/wp3_abhi/check_with_simon.py"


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


def write_copy(folder, files):
    for name in read_copy(folder):
        if name not in files:
            os.remove(os.path.join(path(folder), name))
    for name, content in files.items():
        with open(os.path.join(path(folder), name), "w", encoding="utf-8", newline="\n") as f:
            f.write(content)


def read_source(mate):
    with open(os.path.join(path(mate["copy"]), "SOURCE.txt"), encoding="utf-8") as f:
        return dict(line.strip().split(": ", 1) for line in f if ": " in line)


def install(mate, program, tests, ref, commit, folder):
    write_copy(mate["copy"], program)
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


def builds(cli):
    """Options: https://docs.arduino.cc/arduino-cli/commands-reference/arduino-cli_compile"""
    compile_for_uno = [cli, "compile", "-b", "arduino:avr:uno", "--libraries", path("libraries")]
    return all(run("Building %s for the Uno" % name, compile_for_uno + [
                   "--build-property", "compiler.cpp.extra_flags=-DWP3_BUILD=%d" % number, HERE])
               for number, name in enumerate(["the real program", "the USB tests", "the CAN check"]))


def simon_answers(code):
    """Everything his code in that folder answers to a fixed list of questions. None = it does not run,
    or a fixed value differs from ours."""
    os.makedirs(path("build"), exist_ok=True)
    name = path("build/simon_answers.h")
    if not run("Comparing with Simon's code", [sys.executable, "-I", SIMON_CHECK, "--code", code,
                                               "--reference", name]):
        return None
    with open(name, encoding="utf-8") as f:
        return f.read()


def tests_pass():
    """TAKEN, BUILDS, NOT TESTED, or None when something fails."""
    if not run("Comparing with Simon's code", [sys.executable, "-I", SIMON_CHECK]):
        return None
    if shutil.which("g++") and shell():
        ok = run("Running all computer tests, about a minute", [shell(), "tests/run_tests.sh"])
        return "TAKEN" if ok else None
    cli = arduino_cli()
    if not cli:
        return "NOT TESTED"
    return "BUILDS" if builds(cli) else None


# ==========================================================
# ONE TEAMMATE
# ==========================================================

def find(mate, only):
    """(branch, commit, folder) of the newest version, printed, or None."""
    found = newest(mate, only)
    if found:
        print("  Newest: %s, commit %s, folder %s" % found)
    else:
        print("  No %s found. Run 'git fetch --all' first. If the file was renamed, change TEAMMATES"
              " in this script." % mate["marker"])
    return found


def differences(ours, theirs):
    return sorted(n for n in set(ours) | set(theirs) if ours.get(n) != theirs.get(n))


def check_simon(mate, only):
    """SAME, FITS, DOES NOT FIT or NOT FOUND. Our code was tested with the answers of gs/ here, so a
    version that gives the same answers fits too."""
    print(mate["who"] + ":")
    found = find(mate, only)
    if not found:
        return "NOT FOUND"
    theirs, _ = read_theirs(mate, found[0], found[2])
    here = os.path.join(os.path.dirname(HERE), "gs")
    ours = {}
    for name in mate["names"]:
        if os.path.exists(os.path.join(here, name)):
            with open(os.path.join(here, name), "rb") as f:
                ours[name] = text(f.read())
    changed = differences(ours, theirs)
    if not changed:
        return "SAME"
    print("  Changed: " + ", ".join(changed))
    new = path("build/simon")
    shutil.rmtree(new, ignore_errors=True)
    os.makedirs(new)
    for name, content in theirs.items():
        with open(os.path.join(new, name), "w", encoding="utf-8", newline="\n") as f:
            f.write(content)
    before, after = simon_answers(here), simon_answers(new)
    if before is not None and before == after:
        return "FITS"
    print("  FAIL his new code gives other answers. Ask Simon, or adapt " + mate["adapter"])
    return "DOES NOT FIT"


def update(mate, only, options):
    """SAME, TAKEN, BUILDS, NOT TESTED, OLD, NOT TAKEN, KEPT, EDITED or NOT FOUND."""
    ours = read_copy(mate["copy"])
    source = read_source(mate)
    print(mate["who"] + ":")
    if fingerprint(ours) != source["fingerprint"]:
        print("  Somebody edited %s. See the change with: git diff %s" % (mate["copy"], mate["copy"]))
        return "EDITED"
    found = find(mate, only)
    if not found:
        return "NOT FOUND"
    ref, commit, folder = found
    program, tests = read_theirs(mate, ref, folder)
    old_tests = read_copy(mate["tests"]) if mate["tests"] else {}
    changed = differences(ours, program)
    if not changed and old_tests == tests:
        return "SAME"
    print("  Changed: " + (", ".join(changed) or "only the tests"))
    if "--check" in options:
        return "OLD"

    install(mate, program, tests, ref, commit, folder)
    passed = tests_pass()
    if passed:
        return passed
    if "--keep" in options:
        print("  Adapt " + mate["adapter"])
        return "KEPT"
    install(mate, ours, old_tests, source["branch"], source["commit"], source["folder"])
    print("  The lines above say what does not fit. The old copy is back.")
    return "NOT TAKEN"


MEANING = {
    "SAME": "what we use is the newest",
    "TAKEN": "new version taken and tested. Commit the folder wp3-arduino",
    "BUILDS": "new version taken. It builds for the Uno, but it is NOT TESTED yet.\n"
              "    Run the USB tests of the README on the Uno, then commit",
    "NOT TESTED": "new version taken, NOT TESTED: no g++ and no arduino-cli found.\n    Click Verify in the Arduino IDE",
    "OLD": "OUR COPY IS OLD. Run: python tools/take_updates.py",
    "NOT TAKEN": "NEW VERSION DOES NOT FIT YET. The old copy still works",
    "KEPT": "NEW VERSION KEPT, BUT IT DOES NOT FIT YET",
    "EDITED": "STOPPED: the copy was edited by hand. Undo that first",
    "FITS": "a new version exists and fits. It arrives here when his branch is merged",
    "DOES NOT FIT": "A NEW VERSION EXISTS AND DOES NOT FIT. The one in gs/ here still works",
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
                                "BUILDS": "the sketch builds for the Uno in its three forms. The computer tests need g++, which is not here",
                                "NOT TESTED": "only Simon's values are compared: no g++ and no arduino-cli found",
                                None: "SOMETHING FAILS. See the lines above"}[passed])
        return 0 if passed else 1
    if git("rev-parse", "HEAD") is None:
        print("STOPPED: this folder is not inside a git repository.")
        return 1
    results = [(mate["who"], update(mate, only, options) if mate["copy"] else check_simon(mate, only))
               for mate in TEAMMATES]
    print("\nRESULT")
    for who, result in results:
        print("  %s: %s" % (who, MEANING[result]))
    return 0 if all(r in ("SAME", "TAKEN", "BUILDS", "NOT TESTED", "FITS") for _, r in results) else 1


if __name__ == "__main__":
    sys.exit(main())

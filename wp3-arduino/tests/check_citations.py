#!/usr/bin/env python3
"""
check_citations.py: checks that every citation in the WP3 code is true.

Usage: python3 -I tests/check_citations.py [folder with the project documents]

Responsibilities
  - every quote [KEY place "text"] stands word for word in the named source
  - every P-number is in README.md, every D-number in SOURCES.md
  - every code file and every constant in icd.h and wp3_config.h names a source
Not here
  - the MCP2515 and ATmega328P data sheets (DS, AVR) and the DomoticX page (DX) are not in the
    project folder. Their quotes are compared with the table in SOURCES.md, which was read from the source by hand.
"""
import glob
import os
import re
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = sys.argv[1] if len(sys.argv) > 1 else "/mnt/project-files"
CORE = "/usr/share/arduino/hardware/arduino/avr"

# ==========================================================
# SOURCES
# ==========================================================

DOCUMENTS = {  # key -> start of the file name, as exported from Notion
    "ICD": "Software ICD v1 0",
    "WP3": "WP3 - Arduino firmware",
    "WP4": "WP4 - Memory management",
    "INT": "Integration and verification",
    "ARCH": "Requirements & system architecture",
}


def plain(text):
    """Table cells become 'a | b'; bold, code marks and line breaks disappear."""
    text = text.replace("**", "").replace("`", "").replace("\\", "")
    text = re.sub(r"\s*\|\s*", " | ", text)
    return re.sub(r"\s+", " ", text).strip()


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def document(key):
    found = glob.glob(os.path.join(DOCS, glob.escape(DOCUMENTS[key]) + "*.md"))
    return read(found[0]) if len(found) == 1 else None


def icd_section(number):
    text = document("ICD")
    if text is None:
        return None
    start = re.search(r"^#+ .*?\b" + re.escape(number) + r"\b.*$", text, re.M)
    if not start:
        return None
    level = len(start.group(0)) - len(start.group(0).lstrip("#"))
    end = re.search(r"^#{1," + str(level) + r"} ", text[start.end():], re.M)
    return text[start.start(): start.end() + end.start() if end else len(text)]


def source_text(key, place):
    """The text to search, or None when the source is not available here."""
    if key == "ICD":
        return icd_section(place)
    if key in DOCUMENTS:
        return document(key)
    if key == "WP4-CODE":
        return read(os.path.join(ROOT, "src/wp4", place))
    if key == "WP2-CODE":
        return read(os.path.join(ROOT, "src/wp2", place))
    if key == "WP4-README":
        archive = os.path.join(DOCS, "supplied/SPDH-G2A-wp4-fdir-draft.zip")
        if not os.path.exists(archive):
            return None
        with zipfile.ZipFile(archive) as z:
            names = [n for n in z.namelist() if n.endswith("WP4-draft/README.md")]
            return z.read(names[0]).decode("utf-8") if len(names) == 1 else None
    if key == "LIB":
        found = glob.glob(os.path.join(ROOT, "libraries/*", place))
        return read(found[0]) if len(found) == 1 else None
    if key == "CORE":
        found = [p for d in ("cores/arduino", "libraries/EEPROM/src", "variants/standard",
                             "bootloaders/optiboot")
                 for p in glob.glob(os.path.join(CORE, d, place))]
        return read(found[0]) if len(found) == 1 else None
    if key == "AVRLIBC":
        path = os.path.join("/usr/lib/avr/include", place)
        return read(path) if os.path.exists(path) else None
    if key == "STM32":
        path = os.path.join(DOCS, "supplied/stm32-main.cpp")
        return read(path) if os.path.exists(path) else None
    raise KeyError(key)


# ==========================================================
# CITATIONS IN THE CODE
# ==========================================================

KEYS = "ICD|WP3|WP2-CODE|WP4-CODE|WP4-README|WP4|INT|ARCH|LIB|CORE|STM32|DS|AVRLIBC|AVR|DX"
CITATION = re.compile(r'\[(' + KEYS + r')\b ?([^"\]]*?) ?"(.*?)"\]')


def joined(text):
    """A quote may continue on the next comment line."""
    return re.sub(r"[ \t]*\n[ \t]*(?://|\*(?!/)|#)?[ \t]*", " ", text)


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(errors="replace")
    files = sorted(glob.glob(ROOT + "/src/*.*") + glob.glob(ROOT + "/tests/own_codec.*") + glob.glob(ROOT + "/*.ino")
                   + glob.glob(ROOT + "/bringup/*/*.ino"))
    sources = plain(read(ROOT + "/SOURCES.md"))
    readme = read(ROOT + "/README.md")
    checked, wrong, unavailable = 0, [], []

    for path in files:
        name = os.path.relpath(path, ROOT)
        raw = read(path)
        text = joined(raw)

        for key, place, quote in CITATION.findall(text):
            if key in ("DS", "AVR", "DX"):
                ok = plain(quote) in sources and (not place or key + " " + place in sources)
            else:
                body = source_text(key, place)
                if body is None:
                    unavailable.append("%s: %s %s" % (name, key, place))
                    continue
                ok = plain(quote) in plain(body)
            checked += 1
            if not ok:
                wrong.append('%s: not found: [%s %s "%s"]' % (name, key, place, quote))

        # A citation without closing marks would be skipped above, so look for those too.
        starts = len(re.findall(r"\[(?:" + KEYS + r")\b(?!\])", text))
        if starts != len(CITATION.findall(text)):
            wrong.append("%s: a citation is not written as [KEY place \"text\"]" % name)

        for number in set(re.findall(r"\[(P-\d\d)\]", text)):
            if not re.search(r"^\| *" + number + r" *\|", readme, re.M):
                wrong.append("%s: %s is not in README.md" % (name, number))
        for number in set(re.findall(r"\[(D-\d\d)\]", text)):
            if "| " + number + " |" not in sources:
                wrong.append("%s: %s is not in SOURCES.md" % (name, number))
        if not re.search(r"\[(?:" + KEYS + r"|P-\d\d|D-\d\d|OWN)\b", raw):
            wrong.append("%s: names no source" % name)

    # Constants: a source on the same line or in the comment block above the group.
    constants = 0
    for name in ("icd.h", "wp3_config.h"):
        block_has_source = False
        previous_was_comment = False
        for line in read(os.path.join(ROOT, "src", name)).splitlines():
            is_comment = line.strip().startswith("//")
            if not line.strip():
                block_has_source = False
            if is_comment and not previous_was_comment and block_has_source is None:
                block_has_source = False
            if "[" in line and re.search(r"\[(?:" + KEYS + r"|P-\d\d|OWN)\b", line):
                block_has_source = True
            if line.startswith("const "):
                constants += 1
                if not block_has_source:
                    wrong.append("%s: no source: %s" % (name, line.strip()))
            previous_was_comment = is_comment

    # Functions: every function body in the .cpp files has a source in it or just above it.
    functions = 0
    for path in sorted(glob.glob(ROOT + "/src/*.cpp")):
        if "[OWN] The whole file" in read(path[:-4] + ".h"):
            continue  # a test aid, marked as such at the top of its .h file
        lines = read(path).splitlines()
        for i, line in enumerate(lines):
            if not re.match(r"^[A-Za-z].*\)\s*(const)?\s*(\{.*|:.*|)$", line) or line.startswith(
                    ("return", "static_assert", "namespace")) or line.rstrip().endswith(";"):
                continue
            functions += 1
            j = i
            while j > 0 and lines[j - 1].strip().startswith("//"):
                j -= 1
            k = i
            while k < len(lines) - 1 and not lines[k].startswith("}") and not lines[k].endswith("}"):
                k += 1
            if not re.search(r"\[(?:" + KEYS + r"|P-\d\d|OWN)\b", "\n".join(lines[j:k + 1])):
                wrong.append("%s:%d: no source: %s" % (os.path.basename(path), i + 1, line.strip()))

    print("Citations: %d quotes checked, %d constants, %d functions, %d files, %d problems"
          % (checked, constants, functions, len(files), len(wrong)))
    for line in wrong:
        print("  " + line)
    if unavailable:
        print("Not checked, the source is not on this computer:")
        for line in sorted(set(unavailable)):
            print("  " + line)
    return 1 if wrong else 0


sys.exit(main())

#!/usr/bin/env python3
# Origin: written with AI (Claude) for Abhi. ORIGIN.md says what came from whom.
"""
check_diagrams.py: compares the PlantUML diagrams in design/explain/ and design/code/ with the code of WP3.

Usage, in the folder wp3-arduino. Needs only Python:
  python tools/check_diagrams.py                        compare everything
  python tools/check_diagrams.py --show UnoNode::poll   print how the code of one function is drawn
  python tools/check_diagrams.py --show TcReceiver      print the state changes of one class
  python tools/check_diagrams.py --show modules         print the files, functions and includes
  python tools/check_diagrams.py --show undrawn         print the functions that no diagram shows step by step

Responsibilities
  - read the lines of a diagram that have a counterpart in the code, and say where the two differ
Not here
  - drawing the pictures: PlantUML does that
  - other words in notes and titles, and the words after a state change: a person has to compare those

What is compared stands in each diagram, in a line that starts with "' check:"
  modules          files of program/ and board/, their public functions, and who includes whom
  states <class>   the states, and which function changes to which state
  flow             every step, condition, loop and return of each drawn function, in order
  facts            CAN frames "NAME (0x100)", also their bytes, and the names of saved states and program steps.
                   The order of events, the arrows and the other words are not compared
In every diagram: a line "!$NAME = value" must give the value that the code has for NAME.
A function of program/, board/ or the sketch that has a condition, a comparison or a loop must be drawn.
"""
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WP3 = os.path.join(ROOT, "src", "wp3_abhi")
# Everybody includes these two, so arrows to them would say nothing.
NO_ARROWS_TO = ("icd", "wp3_config")
# The expected frames in this test are copied from the ICD, and the program has to produce or accept them.
TEST_FRAMES = os.path.join(ROOT, "tests", "wp3_abhi", "test_logic.cpp")
WP4_VALUES = os.path.join(ROOT, "src", "wp4_lucho", "config.h")
SKETCH = "sketch"
SKETCH_FILE = os.path.join(ROOT, "wp3-arduino.ino")


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def code_files():
    return sorted(p for d in ("program", "board") for p in glob.glob(os.path.join(WP3, d, "*.*")))


def diagram_files():
    return sorted(glob.glob(os.path.join(ROOT, "design", "*", "*.puml")))


def stem(path):
    return os.path.splitext(os.path.basename(path))[0]


# ==========================================================
# READING C++
# ==========================================================

def without_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def without_literals(text):
    """The same length, but with the content of strings and characters blanked."""
    return re.sub(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])+\'', lambda m: "_" * len(m.group(0)), text)


def closing(text, start):
    """Position of the bracket that closes the one at `start`."""
    pairs = {"(": ")", "{": "}", "[": "]"}
    opening, end, depth = text[start], pairs[text[start]], 0
    text = without_literals(text)
    for i in range(start, len(text)):
        depth += (text[i] == opening) - (text[i] == end)
        if depth == 0:
            return i
    raise ValueError("bracket is never closed: " + text[start:start + 60])


def function_bodies():
    """{"Class::name" or "name": [body, ...]} for all functions of the program."""
    found = {}
    for path in code_files() + [SKETCH_FILE]:
        text = without_comments(read(path))
        for m in re.finditer(r"^(?:[A-Za-z][\w:<>&* ]*[ &*])?((?:\w+::)?\w+)\(", text, re.M):
            add_body(found, m.group(1), text, m.end() - 1)
        for m in re.finditer(r"\b(?:class|struct) (\w+)[^;{]*\{", text):
            inside = text[m.end():closing(text, m.end() - 1)]
            for f in re.finditer(r"\b(\w+)\(", inside):
                if re.search(r",\s*$|\)\s*:\s*$", inside[:f.start()]):
                    continue  # a member in the start list of a constructor
                if inside[:f.start()].count("{") == inside[:f.start()].count("}"):
                    add_body(found, m.group(1) + "::" + f.group(1), inside, f.end() - 1)
    return found


def add_body(found, name, text, bracket):
    after = closing(text, bracket) + 1
    m = re.match(r"\s*(?:const|override|final|\s)*(:[^{;]*)?\{", text[after:])
    if m:
        start = after + m.end() - 1
        found.setdefault(name, []).append((m.group(1) or "", text[start + 1:closing(text, start)]))


def words(text):
    """One statement as it is drawn: no types, and no icd:: or cfg::."""
    text = re.sub(r"\s+", " ", text).strip().rstrip(";")
    text = re.sub(r"\b(?:icd|cfg)::", "", text)
    return re.sub(r"^(?:const )?(?:unsigned )?\w[\w:]*[&*]? [&*]?(\w+(?:\[[^\]]*\])?) = ", r"\1 = ", text)


# A declaration that gives no value, or only zero, is not a step.
NO_STEP = re.compile(r"^(?:const )?\w[\w:]* \w+(?:\[[^\]]*\])?(?: = 0)?$")


def flow(body):
    """The steps of a function body, as a list of (kind, text)."""
    out, extra = [], []
    body = body.strip()
    while body:
        pre = re.match(r"#(if|endif|else|elif)\b([^\n]*)\n?", body)
        m = re.match(r"(if|while|for|switch) ?\(", body)
        if pre:
            kind = pre.group(1)
            if kind in ("else", "elif"):
                out.append(("else", ""))
            if kind in ("if", "elif"):
                out.append(("if", words(pre.group(2)) + " is on"))
            if kind == "if":
                extra.append(1)
            elif kind == "elif":
                extra[-1] += 1  # an if inside the else: both end at the same #endif
            elif kind == "endif":
                out += [("endif", "")] * extra.pop()
            body = body[pre.end():].strip()
        elif m:
            end = closing(body, m.end() - 1)
            head = body[m.end():end]
            inner, body = next_statement(body[end + 1:].strip())
            if m.group(1) == "if":
                out += [("if", words(head))] + flow(inner)
                if re.match(r"else\b", body):
                    inner, body = next_statement(body[4:].strip())
                    out += [("else", "")] + flow(inner)
                out.append(("endif", ""))
            elif m.group(1) == "switch":
                out += [("switch", words(head))] + cases(inner) + [("endswitch", "")]
            else:
                out += [("while", words(head))] + flow(inner) + [("endwhile", "")]
        else:
            statement, body = next_statement(body)
            statement = re.sub(r"\s+", " ", statement).strip().rstrip(";")
            if statement == "break":
                out.append(("break", ""))
            elif re.match(r"return\b", statement):
                out.append(("return", words(statement[6:])))
            elif statement and not NO_STEP.match(statement):
                out.append(("step", words(statement)))
    return out


def next_statement(text):
    """The next statement or block without its braces, and the rest."""
    if text.startswith("{"):
        end = closing(text, 0)
        return text[1:end], text[end + 1:].strip()
    m = re.match(r"(?:if|while|for|switch) ?\(", text)
    if m:
        end = closing(text, m.end() - 1) + 1
        _, rest = next_statement(text[end:].strip())
        if re.match(r"else\b", rest):
            _, rest = next_statement(rest[4:].strip())
        return text[:len(text) - len(rest)], rest
    i, plain = 0, without_literals(text)
    while plain[i] != ";":
        i = closing(text, i) + 1 if plain[i] in "({[" else i + 1
    return text[:i + 1], text[i + 1:].strip()


def cases(text):
    label = r"case ([\w:]+|'.'):|(default):"
    parts = re.split(r"((?:\b(?:case (?:[\w:]+|'.')|default):\s*)+)", text)
    out = []
    if parts[0].strip() or any("case " in p for p in parts[2::2]):
        raise ValueError("this switch cannot be read: " + text.strip()[:60])
    for labels, inner in zip(parts[1::2], parts[2::2]):
        names = [words(n) for n in re.findall(label, labels) for n in n if n]
        steps = flow(inner)
        if steps and steps[-1] == ("break", ""):
            steps.pop()
        out += [("case", ", ".join(names))] + steps
    return out


def state_changes(name):
    """(states, {(function, new state)}) of a class with `enum State` and `state_`."""
    header = next((t for t in map(read, code_files()) if re.search(r"class %s \{" % name, t)), None)
    if header is None:
        raise ValueError("no class " + name)
    states = re.search(r"enum State[^{]*\{([^}]*)\}", without_comments(header)).group(1)
    states = [s.strip() for s in states.split(",")]
    changes = set()
    for function, bodies in function_bodies().items():
        if not function.startswith(name + "::"):
            continue
        short = function.split("::")[1]
        for start, body in bodies:
            for target in re.findall(r"\bstate_\((\w+)\)", start):
                changes.add(("[*]", target))
            for target in re.findall(r"\bstate_ = (\w+);|\bmoveTo\((\w+)\);", body):
                target = target[0] or target[1]
                if target in states:
                    changes.add((short, target))
    return set(states), changes


def module_list():
    """({file: public functions}, {(file, included file)}). The teammates' files have no functions here."""
    functions, arrows = {}, set()
    for path in code_files():
        text = without_comments(read(path))
        for other in re.findall(r'#include "([^"]+)"', text):
            arrows.add((stem(path), stem(other)))
        functions.setdefault(stem(path), set())
        if path.endswith(".h"):
            functions[stem(path)] |= public_functions(text)
    sketch = without_comments(read(SKETCH_FILE))
    functions[SKETCH] = set(re.findall(r"^\w+ (\w+)\([^;]*?\) \{", sketch, re.M))
    for other in re.findall(r'#include "src/wp3_abhi/(?:program|board)/([^"]+)"', sketch):
        arrows.add((SKETCH, stem(other)))
    arrows = {(a, b) for a, b in arrows if a != b and b not in NO_ARROWS_TO}
    for name in {b for _, b in arrows} - set(functions):
        functions[name] = None
    return functions, arrows


def constants():
    """{name: number} of the fixed values and settings. WDTO_4S counts as 4 (seconds)."""
    found = {}
    for path in (WP4_VALUES, os.path.join(WP3, "program", "icd.h"), os.path.join(WP3, "program", "wp3_config.h"),
                 os.path.join(WP3, "board", "watchdog.h")):
        for name, value in re.findall(r"^const \w+ +(\w+)\s*= (?:WDTO_)?(\w+?)[LS]?;", without_comments(read(path)), re.M):
            if re.fullmatch(r"0x[0-9A-Fa-f]+|\d+", value):
                found[name] = int(value, 0)
    return found


def tested_frames():
    """{(CAN ID, (byte, ...))} of the frames that are written out in the test."""
    found = set()
    for frame_id, data in re.findall(r"0x([0-9A-F]{3}), \{([^{}]*)\}", read(TEST_FRAMES)):
        try:
            found.add((int(frame_id, 16), tuple(int(b, 0) for b in data.split(","))))
        except ValueError:
            pass  # this one is calculated in the test
    return found


def public_functions(text):
    text = re.sub(r"^[ \t]*#[^\n]*", "", text, flags=re.M)
    names = set()

    def scan(body, owner, public):
        i = 0
        while i < len(body):
            m = re.compile(r"(public|private|protected):|\b(?:class|struct) (\w+)[^;{(]*\{|"
                           r"\benum [^;{]*\{|\bnamespace \w+ \{|(~?\w+)\(|[{(]").search(body, i)
            if not m:
                return
            if m.group(1):
                public = m.group(1) == "public"
                i = m.end()
                continue
            end = closing(body, m.end() - 1)
            if m.group(2):
                scan(body[m.end():end], m.group(2), "class " + m.group(2) not in m.group(0))
            elif m.group(3) and public and m.group(3).strip("~") != owner:
                before = body[:m.start()].rstrip()
                if before and (before[-1].isalnum() or before[-1] in "&*_"):
                    names.add(m.group(3))
            i = end + 1

    scan(text, None, True)
    return names - {"static_assert"}


# ==========================================================
# READING PLANTUML
# ==========================================================

def diagram_lines(text):
    """The lines without comments, notes and the legend."""
    out, in_note = [], False
    for raw in text.splitlines():
        line = raw.strip()
        if in_note:
            in_note = not re.match(r"end ?(note|legend)\b", line)
        elif re.match(r"(floating )?(note|legend)\b", line) and ":" not in line.split('"')[-1]:
            in_note = True
        elif line and not line.startswith("'") and not re.match(r"(floating )?note\b", line):
            out.append(line)
    return out


NOTHING = ":(go on below);"  # an empty case. Without a box its label would cover the line next to it
FLOW_LINES = (
    (r"if \((.*)\) then \(yes\)", "if"), (r"else \(no\)", "else"), (r"endif", "endif"),
    (r"while \((.*)\) is \(yes\)", "while"), (r"endwhile \(no\)", "endwhile"),
    (r"switch \((.*)\)", "switch"), (r"case \((.*)\)", "case"), (r"endswitch", "endswitch"),
    (r":?break;?", "break"), (r":return(?: (.*))?;", "return"), (r":(.*);", "step"),
)


def drawn_flows(text):
    """{function: [(kind, text), ...]} of the partitions in a diagram."""
    found, current = {}, None
    for line in diagram_lines(text):
        m = re.match(r'partition "([\w:]+)\(\)"', line)
        if m:
            current = found.setdefault(m.group(1), [])
            continue
        if line == NOTHING:
            continue
        for pattern, kind in FLOW_LINES:
            m = re.fullmatch(pattern, line)
            if m and current is not None:
                current.append((kind, (m.group(1) or "").strip() if m.groups() else ""))
                break
        else:
            if line not in ("start", "stop", "detach", "}") and not re.match(
                    r"@|title|!|skinparam|caption|footer", line):
                raise ValueError("this line cannot be compared with the code: " + line)
    return found


def drawn_states(text, name):
    groups, states, changes, problems = set(), set(), set(), []
    for line in diagram_lines(text):
        m = re.match(r'state (?:"[^"]*" as )?(\w+)( \{)?', line)
        if m:
            (groups if m.group(2) else states).add(m.group(1))
        m = re.match(r"(\[\*\]|\w+) -\w*-?> (\w+)(?: : (\w+)\(\))?", line)
        if m:
            source, target, function = m.groups()
            if source != "[*]" and source not in states | groups:
                problems.append("unknown state " + source)
            if source != "[*]" and not function:
                problems.append("no function on the arrow: " + line)
            changes.add(("[*]" if source == "[*]" else function, target))
    # In the legend: "giveUp(): from ... to IDLE", for changes that would only make the picture unreadable.
    changes |= set(re.findall(r"^\s*(\w+)\(\): from .*? to (\w+)", text, re.M))
    return states, changes, problems


def drawn_modules(text):
    functions, arrows, current = {}, set(), None
    for line in diagram_lines(text):
        m = re.match(r'class (?:"[^"]*" as )?(\w+)( \{)?', line)
        arrow = re.match(r"(\w+) -\w*-?> (\w+)$", line)
        if m:
            functions[m.group(1)] = set()
            current = m.group(1) if m.group(2) else None
        elif arrow:
            arrows.add(arrow.groups())
        elif current and line == "}":
            current = None
        elif current:
            functions[current] |= set(re.findall(r"(\w+)\(\)", line))
    return functions, arrows


# ==========================================================
# COMPARING
# ==========================================================

def decides(body):
    """True when a function body has a condition, a comparison or a loop."""
    return any(kind in ("if", "while", "switch") or re.search(r"\?|&&|\|\||[=!<>]=| [<>] ", without_literals(text))
               for kind, text in flow(body))


def draw(steps):
    """PlantUML lines of a flow."""
    forms = {"if": "if (%s) then (yes)", "else": "else (no)%s", "endif": "endif%s", "while": "while (%s) is (yes)",
             "endwhile": "endwhile (no)%s", "switch": "switch (%s)", "case": "case (%s)",
             "endswitch": "endswitch%s", "break": "break%s", "step": ":%s;"}
    out, depth, around = [], 1, []
    for i, (kind, text) in enumerate(steps):
        if kind in ("while", "switch"):
            around.append(kind)
        if kind in ("endwhile", "endswitch"):
            around.pop()
        if kind in ("else", "endif", "endwhile", "endswitch", "case"):
            depth -= kind != "case" or out[-1].strip().split(" ")[0] != "switch"
        line = ":return %s;" % text if kind == "return" else forms[kind] % text
        out.append("  " * depth + line.replace("return ;", "return;"))
        if kind == "break" and around[-1] == "switch":
            out[-1] = "  " * depth + ":break;"  # PlantUML has no arrow for a break out of a switch
        if kind == "return" or out[-1].endswith(":break;"):
            out.append("  " * depth + "detach")
        if kind in ("if", "else", "while", "case"):
            depth += 1
        if kind == "case" and text != "default" and steps[i + 1][0] in ("case", "endswitch"):
            out.append("  " * depth + NOTHING)
    return out


def ends_with_return(steps):
    """True when nothing can come after these steps."""
    if steps and steps[-1][0] == "endswitch":
        ends = [i for i, step in enumerate(steps) if step[0] in ("case", "endswitch")]
        return all(steps[i - 1][0] == "return" for i in ends[1:])
    return bool(steps) and steps[-1][0] == "return"


def compare_flow(name, drawn, bodies):
    if name not in bodies:
        return ["%s() is drawn, but it is not in the code" % name]
    code = flow(bodies[name][0][1])
    for i in range(max(len(drawn), len(code))):
        a = drawn[i] if i < len(drawn) else None
        b = code[i] if i < len(code) else None
        if a != b:
            show = lambda x: " ".join(x).strip() if x else "nothing more"
            return ["%s(), step %d\n      diagram: %s\n      code:    %s" % (name, i + 1, show(a), show(b))]
    return []


def compare_sets(what, drawn, code):
    show = lambda x: "%s -> %s" % (x[0] or "?", x[1]) if isinstance(x, tuple) else x
    return ["%s only in the diagram: %s" % (what, show(x)) for x in sorted(drawn - code, key=str)] + \
           ["%s only in the code: %s" % (what, show(x)) for x in sorted(code - drawn, key=str)]


def compare_values(text):
    values = constants()
    lines = re.findall(r"^!\$([A-Z]\w*) = (\S+)$", text, re.M)
    return len(lines), ["%s is %s in the diagram and %s in the code" % (name, value, values.get(name, "unknown"))
                        for name, value in lines if str(values.get(name)) != value]


def compare_facts(text):
    """Frames written as "NAME (0x100)", with their bytes after it, and the names of states."""
    values, tested, problems, count = constants(), tested_frames(), [], 0
    for name, number, data in re.findall(r"(\w+) \(0x([0-9A-F]{3})\)(?: ((?:[0-9A-F]{2}\b ?)+))?", text):
        count += 1 + bool(data)
        if values.get("ID_" + name) != int(number, 16):
            problems.append("%s does not have CAN ID 0x%s in the code" % (name, number))
        if data and (int(number, 16), tuple(int(b, 16) for b in data.split())) not in tested:
            problems.append("frame %s %s is not in %s" % (name, data.strip(), os.path.basename(TEST_FRAMES)))
    drawn = set(re.findall(r" as ((?:WORK|STATE)_\w+)", text))
    if drawn:
        work = re.search(r"enum Work[^{]*\{([^}]*)\}", read(os.path.join(WP3, "program", "uno_node.h"))).group(1)
        names = {n.strip() for n in work.split(",")} | {n for n in values if n.startswith("STATE_")}
        count += len(names)
        problems += compare_sets("state", drawn, names)
    return count, problems


def check(path, bodies, drawn_functions):
    """(number of things compared, problems) for one diagram."""
    count, problems = compare_values(read(path))
    more, others = check_kind(read(path), bodies, drawn_functions)
    return count + more, problems + others


def check_kind(text, bodies, drawn_functions):
    m = re.search(r"^' check: (modules|states (\w+)|flow|facts)$", text, re.M)
    if not m:
        return 0, ["no line that starts with \"' check:\""]
    if m.group(1) == "facts":
        return compare_facts(text)
    if m.group(1) == "flow":
        flows, problems = drawn_flows(text), []
        for name, steps in flows.items():
            problems += compare_flow(name, steps, bodies)
            drawn_functions.add(name)
        return sum(map(len, flows.values())), problems or ([] if flows else ["no function is drawn"])
    if m.group(1) == "modules":
        functions, arrows = module_list()
        d_functions, d_arrows = drawn_modules(text)
        problems = compare_sets("file", set(d_functions), set(functions))
        problems += compare_sets("include", d_arrows, arrows)
        for name in sorted(set(functions) & set(d_functions)):
            if functions[name] is not None:
                problems += compare_sets(name + ": function", d_functions[name], functions[name])
        return len(functions) + len(arrows) + sum(len(f or ()) for f in functions.values()), problems
    states, changes = state_changes(m.group(2))
    d_states, d_changes, problems = drawn_states(text, m.group(2))
    problems += compare_sets("state", d_states, states) + compare_sets("state change", d_changes, changes)
    return len(states) + len(changes), problems


def show(name):
    if name == "modules":
        functions, arrows = module_list()
        for f in sorted(functions):
            print("class %s {\n%s}" % (f, "".join("  %s()\n" % n for n in sorted(functions[f] or ()))))
        print("\n".join("%s --> %s" % a for a in sorted(arrows)))
    elif name == "undrawn":
        drawn = set()
        for path in diagram_files():
            if re.search(r"^' check: flow$", read(path), re.M):
                drawn |= set(drawn_flows(read(path)))
        print("\n".join(sorted(set(function_bodies()) - drawn)))
    elif "::" in name or name[0].islower():
        if name not in function_bodies():
            raise ValueError("no function " + name)
        print('partition "%s()" {\nstart' % name)
        steps = flow(function_bodies()[name][0][1])
        print("\n".join(draw(steps)) + ("\n}" if ends_with_return(steps) else "\nstop\n}"))
    else:
        for function, state in sorted(state_changes(name)[1]):
            print("%s --> %s%s" % ("[*]" if function == "[*]" else "?", state,
                                   "" if function == "[*]" else " : %s()" % function))


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(errors="replace")
    if len(sys.argv) == 3 and sys.argv[1] == "--show":
        try:
            return show(sys.argv[2])
        except ValueError as e:
            sys.exit("error: %s" % e)
    if len(sys.argv) != 1:
        sys.exit(__doc__)
    bodies, drawn, total, bad = function_bodies(), set(), 0, 0
    diagrams = diagram_files()
    for path in diagrams:
        try:
            count, problems = check(path, bodies, drawn)
        except ValueError as e:
            count, problems = 0, [str(e)]
        total += count
        bad += len(problems)
        for p in problems:
            print("  FAIL %s: %s" % (os.path.basename(path), p))
    print("%d of %d functions are drawn step by step" % (len(drawn), len(bodies)))
    for name in sorted(set(bodies) - drawn):
        if any(decides(body) for _, body in bodies[name]):
            print("  FAIL not drawn, but it has a condition, a comparison or a loop: %s()" % name)
            bad += 1
    print("Diagrams against the code: %d diagrams, %d parts compared, %d differences" % (len(diagrams), total, bad))
    return 1 if bad or not diagrams else 0


if __name__ == "__main__":
    sys.exit(main())

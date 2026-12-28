"""AE4901 ground station: operator console (the program you actually run).

    python -m gs.console --sim                       # practise against a virtual STM32 (no hardware)
    python -m gs.console --list-ports                # find the ST-LINK virtual COM port
    python -m gs.console --port COM5                 # real board (Windows);  --port /dev/ttyACM0 on Linux
    python -m gs.console --port auto                 # first port with the ST vendor ID
    python -m gs.console --sim --fast --script scenarios/01_reference_packets.txt   # scenario file, exit code 0 = all pass

Every command you type becomes ONE transaction (ICD 3.1-3.4): send, wait for ACK_STORED, wait for DONE,
retry / ask RESULT_REQ when something goes missing. The console then waits until the transaction is finished
(or UNCERTAIN) before giving the prompt back. Type `help` for the command list.

This file only parses text and calls gs.runtime.Runtime; it holds no protocol logic.
"""
from __future__ import annotations

import argparse
import os
import shlex
import sys
import time
from typing import Callable, List, Optional

from . import messages as M
from .codec import from_hex
from .faults import FaultInjector
from .runtime import LinkError, Runtime
from .transaction import GsEngine, IdStoreError, JsonFileIdStore, MemoryIdStore, State

# State and logs live in the PROJECT folder (next to gs/), not in the folder you happened to start from.
# Otherwise starting the console from an IDE and from a terminal would give two different MSG_ID files.
PROJECT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_STATE_FILE = os.path.join(PROJECT_DIR, "state", "gs_state.json")
DEFAULT_LOG_DIR = os.path.join(PROJECT_DIR, "logs")

# Operator decisions after UNCERTAIN / WAIT_OPERATOR. They are typed as plain words: `executed`, `resend`, ...
RECONCILE_WORDS = ("requery", "executed", "not_executed", "abandon", "resend", "go_ahead", "cancel")

HELP = """\
COMMANDS TO THE STM32 (each is one transaction; the console waits for the result)
  ping                          PING
  get_status                    GET_STATUS
  set_output <id> <0|1>         SET_OUTPUT, e.g. set_output 0 1
  get_output <id>               GET_OUTPUT
  get_fault_counters            GET_FAULT_COUNTERS
  test_data <text>              TEST_DATA, 1..100 characters A-Z a-z 0-9
  tc <hex bytes>                raw TC payload, CMD byte first, e.g. tc 03 00 01   (unknown commands allowed)
  status                        STATUS_REQ (housekeeping, MSG_ID FF); the TM reply is printed
BRING-UP ONLY (bypass the state machine: no retries, no timers, replies are shown but not acted on)
  msg <type> <id> [hex payload] any packet type (hex) and any MSG_ID (hex), e.g. msg 08 00  = RESULT_REQ for id 00
  raw <hex bytes>               these exact bytes to the wire
WHEN SOMETHING WENT WRONG (state UNCERTAIN or WAIT_OPERATOR)
  requery | executed | not_executed | abandon | resend      (UNCERTAIN)    see README "UNCERTAIN"
  go_ahead | cancel                                         (NACK 12: STM32 storage full)
INSPECT
  state                         state machine, MSG_IDs, counters
  wait [s]                      keep waiting for the pending transaction
  listen <s>                    just receive for s seconds
  hex on|off                    show raw bytes of every packet (default on)
  log                           path of the JSONL log file
FAULT INJECTION (applied AFTER Hamming encoding, BEFORE the UART write)
  fault <kind> [type=TC id=0A attempt=1 times=1 codeword=0 bit=3 ...]     id= and type= are HEX, as printed
        kinds: single_bit double_bit bad_crc bad_framing lose_message lose_reply duplicate delay
  fault list | fault clear | fault disarm <n> | fault off | fault on
SIMULATOR ONLY (--sim)
  sim done_delay=2 lose_done_n=1 go_silent=1 busy_for=+5 ...    (busy_for=+5 means "5 s from now")
SCRIPTS
  expect outcome <name> | state <NAME> | counter <name> <op> <n> | notify <kind>\n  expect executions <n> | output <id> <0|1> | sim <stat> <n>      (--sim only)
  # comment, echo <text>
  help | quit
"""


# The simulator settings the `sim` command may change (see SimStm32.__init__ for what each does).
SIM_KNOBS = ("done_delay", "ack_delay", "lose_ack_stored_n", "lose_done_n", "busy_for", "corrupt_reply", "go_silent")


def _seconds(text: str) -> float:
    """A waiting time: finite and at most one hour (so `listen inf` cannot hang the console)."""
    value = float(text)
    if not 0 <= value <= 3600:
        raise ValueError("seconds must be between 0 and 3600")
    return value


def _num(text: str) -> int:
    """Decimal ('10', '00', '01') or hex with a prefix ('0x0A'). Plain int(x, 0) refuses '00' and '01'."""
    return int(text, 16) if text.lower().startswith("0x") else int(text, 10)


class Console:
    def __init__(self, rt: Runtime, out: Callable[[str], None] = print, sim=None):
        self.rt = rt
        self.out = out
        self.sim = sim  # SimStm32 when running with --sim, else None
        self.wait_s = 2.0  # how long msg / raw listen for a reply
        self.failures = 0  # failed `expect` lines
        self.checks = 0  # all `expect` lines

    # ------------------------------------------------------------------ command table
    # name -> (kind for GsEngine.submit, number of integer arguments)
    NAMED = {
        "ping": ("PING", 0),
        "get_status": ("GET_STATUS", 0),
        "set_output": ("SET_OUTPUT", 2),
        "get_output": ("GET_OUTPUT", 1),
        "get_fault_counters": ("GET_FAULT_COUNTERS", 0),
    }

    def execute(self, line: str) -> bool:
        """Run one console line. Returns False when the operator wants to quit."""
        line = line.strip()
        if not line or line.startswith("#"):
            return True
        try:
            parts = shlex.split(line, posix=False) if line.lower().startswith("test_data") else shlex.split(line)
            cmd, args = parts[0].lower(), parts[1:]
            if cmd in ("quit", "exit", "q"):
                return False
            elif cmd in ("help", "?"):
                self.out(HELP)
            elif cmd in self.NAMED:
                self._named(cmd, args)
            elif cmd == "test_data":
                self._run(lambda: self.rt.submit("TEST_DATA", " ".join(args)))
            elif cmd == "tc":
                self._run(lambda: self.rt.submit("TC", from_hex(" ".join(args))))
            elif cmd == "msg":  # msg <type hex> <id hex> [payload hex]
                self.rt.send_manual(int(args[0], 16), int(args[1], 16), from_hex(" ".join(args[2:])))
                self.rt.listen(self.wait_s)
            elif cmd == "raw":
                self.rt.send_raw(from_hex(" ".join(args)))
                self.rt.listen(self.wait_s)
            elif cmd == "status":
                self.rt.status_req()
                self.rt.listen(1.0)
            elif cmd in RECONCILE_WORDS:
                self._run(lambda: self.rt.reconcile(cmd, " ".join(args)))
            elif cmd == "reconcile":  # long form: reconcile <word>
                self._run(lambda: self.rt.reconcile(args[0], " ".join(args[1:])))
            elif cmd == "state":
                self._state()
            elif cmd == "wait":
                self.rt.run_until_settled(_seconds(args[0]) if args else None)
                self._verdict()
            elif cmd == "listen":
                self.rt.listen(_seconds(args[0]))
            elif cmd == "hex":
                self.rt.verbose = args[0].lower() == "on"
            elif cmd == "log":
                lg = self.rt.logger
                self.out(f"log file: {lg.path}" if lg is not None else "logging is off (--no-log)")
            elif cmd == "fault":
                self._fault(args)
            elif cmd == "sim":
                self._sim(args)
            elif cmd == "expect":
                self._expect(args)
            elif cmd == "echo":
                self.out(" ".join(args))
            else:
                self.out(f"unknown command '{cmd}' (type help)")
        except (M.MessageError, ValueError, IndexError, KeyError) as exc:
            self.out(f"error: {exc}   (type help)")
        return True

    # ------------------------------------------------------------------ sending
    def _named(self, cmd: str, args: List[str]) -> None:
        kind, n = self.NAMED[cmd]
        if len(args) != n:
            raise ValueError(f"{cmd} needs {n} argument(s), got {len(args)}")
        params = [_num(a) for a in args]
        self._run(lambda: self.rt.submit(kind, params))

    def _run(self, start: Callable[[], None]) -> None:
        """Start something, then wait until the engine has nothing left to wait for."""
        first_new = len(self.rt.events)
        try:
            start()
            self.rt.run_until_settled()
        except KeyboardInterrupt:
            self.out("\n  interrupted: the transaction is still outstanding. `wait` continues, `state` shows it.")
            return
        self._verdict(first_new)

    def _verdict(self, first_new: Optional[int] = None) -> None:
        """One closing line telling the operator where things stand."""
        e = self.rt.engine
        new = self.rt.events[first_new:] if first_new is not None else []
        if any(n.kind in ("rejected", "blocked", "session_exhausted") for n in new) and not any(n.kind == "submitted" for n in new):
            self.out("  => NOT SENT (see the message above)")
        elif e.state is State.IDLE:
            self.out(f"  => {e.last_outcome or 'ready'}")
        elif e.state is State.UNCERTAIN:
            self.out(f"  => UNCERTAIN for id={e.pending_id:02X}: type requery | executed | not_executed | abandon | resend")
        elif e.state is State.WAIT_OPERATOR:
            self.out(f"  => STM32 storage full (NACK 12) for id={e.pending_id:02X}: type go_ahead or cancel")
        else:
            self.out(f"  => still {e.state.name} (type `wait`)")

    # ------------------------------------------------------------------ inspect
    def _state(self) -> None:
        s = self.rt.summary()
        pend = f"{s['pending_id']:02X}" if s["pending_id"] is not None else "-"
        self.out(f"  state={s['state']}  pending_id={pend}  next_id={s['next_id']:02X}  last_outcome={s['last_outcome']}"
                 f"  noise_bytes={s['noise_bytes']}")
        self.out("  counters: " + " ".join(f"{k}={v}" for k, v in s["counters"].items()))
        inj = self.rt.injector
        if inj is not None and inj.describe():
            self.out("  armed faults:\n    " + inj.describe().replace("\n", "\n    "))

    # ------------------------------------------------------------------ faults and simulator knobs
    def _fault(self, args: List[str]) -> None:
        inj = self.rt.injector
        if inj is None:
            inj = self.rt.injector = FaultInjector()
        if not args or args[0] == "list":
            self.out(inj.describe() or "no faults armed")
        elif args[0] == "clear":
            inj.clear()
            self.out("all faults cleared")
        elif args[0] == "disarm":
            self.out("disarmed" if inj.disarm(int(args[1])) else "no such fault")
        elif args[0] in ("on", "off"):
            inj.enabled = args[0] == "on"
            self.out(f"fault injection {'ON' if inj.enabled else 'OFF (armed faults are kept)'}")
        else:
            self.out(f"armed: {inj.arm_spec(' '.join(args)).describe()}")

    def _sim(self, args: List[str]) -> None:
        if self.sim is None:
            raise ValueError("`sim` only works with --sim")
        for a in args:
            key, _, val = a.partition("=")
            if key not in SIM_KNOBS:
                raise ValueError(f"unknown simulator knob '{key}' (known: {' '.join(SIM_KNOBS)})")
            if val.startswith("+"):  # relative to now: busy_for=+5 (the simulator keeps its own clock)
                num: float = self.rt.link.now() + float(val[1:])
            else:
                num = float(val)
            if num != num or num in (float("inf"), float("-inf")):
                raise ValueError("value must be a finite number")
            old = getattr(self.sim, key)
            setattr(self.sim, key, bool(num) if isinstance(old, bool) else (int(num) if isinstance(old, int) else num))
            self.out(f"  sim.{key} = {getattr(self.sim, key)}")

    # ------------------------------------------------------------------ expect (for scenario scripts)
    def _expect(self, args: List[str]) -> None:
        what, rest = args[0].lower(), args[1:]
        e = self.rt.engine
        if what == "outcome":
            ok, got = e.last_outcome == rest[0], e.last_outcome
        elif what == "state":
            ok, got = e.state.name == rest[0].upper(), e.state.name
        elif what == "counter":
            got = e.counters.as_dict()[rest[0]]
            ok = {"==": got == int(rest[2]), ">=": got >= int(rest[2]), "<=": got <= int(rest[2]),
                  ">": got > int(rest[2]), "<": got < int(rest[2])}[rest[1]]
        elif what == "executions":
            got = len(self._need_sim().executions)
            ok = got == int(rest[0])
        elif what == "sim":  # expect sim <stat> <n>, e.g. expect sim fec_corrected 1
            got = self._need_sim().stats[rest[0]]
            ok = got == int(rest[1])
        elif what == "output":
            got = self._need_sim().outputs.get(int(rest[0]), 0)
            ok = got == int(rest[1])
        elif what == "notify":
            got = sorted({n.kind for n in self.rt.events})
            ok = rest[0] in got
        else:
            raise ValueError(f"unknown expect '{what}'")
        self.checks += 1
        self.failures += 0 if ok else 1
        self.out(f"  {'PASS' if ok else 'FAIL'}: expect {' '.join(args)}" + ("" if ok else f"   (got {got})"))

    def _need_sim(self):
        if self.sim is None:
            raise ValueError("this expect needs --sim")
        return self.sim

    # ------------------------------------------------------------------ scripts
    def run_script(self, lines: List[str]) -> int:
        """Run console lines. Returns the number of failed `expect` lines."""
        for line in lines:
            self.out(f"gs> {line.rstrip()}") if line.strip() and not line.lstrip().startswith("#") else None
            if not self.execute(line):
                break
        self.out(f"\n{self.checks - self.failures}/{self.checks} checks passed")
        return self.failures


def _warn_if_pending(path: str, out: Callable[[str], None]) -> None:
    """--new-session throws the state file away: say what is in it first."""
    try:
        import json
        with open(path, encoding="utf-8-sig") as fh:
            data = json.load(fh)
        pend = data.get("pending")
        out(f"state file {path}: next MSG_ID {int(data.get('next_id', 0)):02X}"
            + (f", PENDING transaction id={int(pend['id']):02X} {pend.get('kind', '')} ({pend.get('state', '')})" if pend else ""))
    except (OSError, ValueError, KeyError, TypeError):
        out(f"state file {path}: unreadable")


# ---------------------------------------------------------------------- program entry
def build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(prog="python -m gs.console", description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group()
    src.add_argument("--port", help="serial port (COM5, /dev/ttyACM0) or 'auto' = first ST-LINK port")
    src.add_argument("--sim", action="store_true", help="talk to a virtual STM32 instead of hardware")
    src.add_argument("--list-ports", action="store_true", help="show serial ports and exit")
    ap.add_argument("--fast", action="store_true", help="with --sim: virtual time (a 60 s timeout takes no real time)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--parity", default="E", choices=["N", "E", "O"], help="ICD v1.0 = E (8E1)")
    ap.add_argument("--state", help=f"MSG_ID/pending file (default {DEFAULT_STATE_FILE}; with --sim none, IDs live in memory)")
    ap.add_argument("--new-session", action="store_true", help="forget all used MSG_IDs (only after resetting BOTH boards)")
    ap.add_argument("--yes", action="store_true", help="do not ask for confirmation (--new-session)")
    ap.add_argument("--log-dir", default=DEFAULT_LOG_DIR, help="folder for the JSONL session log (default: logs/ in the project folder)")
    ap.add_argument("--no-log", action="store_true")
    ap.add_argument("--quiet", action="store_true", help="do not print raw hex of every packet")
    ap.add_argument("--fault", action="append", default=[], help="arm a fault at start, e.g. --fault 'single_bit type=TC id=1'")
    ap.add_argument("--seed", type=int, default=0, help="seed for random fault choices (default 0 = repeatable)")
    ap.add_argument("--do", action="append", default=[], help="run this console line, then exit (repeatable)")
    ap.add_argument("--script", help="run a scenario file (one console line per line), exit code = failed expects")
    return ap


def main(argv: Optional[List[str]] = None, out: Callable[[str], None] = print, link=None,
         clock: Callable[[], float] = time.monotonic, sleep: Callable[[float], None] = time.sleep,
         ask: Callable[[str], str] = input) -> int:
    args = build_parser().parse_args(argv)
    if args.fast:
        if not args.sim:
            out("--fast only makes sense with --sim")
            return 2
        from .sim_stm32 import VirtualClock
        vclock = VirtualClock()
        clock, sleep = vclock, vclock.sleep

    if args.list_ports:
        try:
            from .link import list_serial_ports
            ports = list_serial_ports()
        except ImportError:
            out("pySerial is not installed:  python -m pip install pyserial")
            return 2
        for device, desc, is_st in ports:
            out(f"{device}\t{desc}{'   <-- ST-LINK' if is_st else ''}")
        if not ports:
            out("no serial ports found (cable? driver?)")
        return 0

    # ---- MSG_ID store
    state_path = os.path.abspath(args.state) if args.state else (None if args.sim else DEFAULT_STATE_FILE)
    try:
        if args.new_session and state_path and os.path.exists(state_path):
            _warn_if_pending(state_path, out)
            try:
                answer = "YES" if args.yes else ask("This forgets every used MSG_ID. Reset BOTH boards first! Type YES to continue: ")
            except EOFError:
                answer = ""
            if answer != "YES":
                out("cancelled")
                return 1
            os.remove(state_path)
            out(f"removed {state_path}")
        store = JsonFileIdStore(state_path) if state_path else MemoryIdStore()  # creates the folder
        engine = GsEngine(store)
    except IdStoreError as exc:
        out(f"ERROR: {exc}")
        return 2
    except OSError as exc:
        out(f"ERROR: cannot use the state file {state_path}: {exc}")
        return 2

    # ---- link
    sim = None
    if link is None:
        if args.sim:
            from .sim_stm32 import SimLink, SimStm32
            sim = SimStm32()
            link = SimLink(sim, clock)
        elif args.port:
            try:
                from .link import SerialLink, find_st_link_port
                port = find_st_link_port() if args.port == "auto" else args.port
            except ImportError:
                out("pySerial is not installed:  python -m pip install pyserial")
                return 2
            if not port:
                out("no ST-LINK port found; run with --list-ports")
                return 2
            try:
                link = SerialLink(port, baudrate=args.baud, parity=args.parity)
            except ImportError:
                out("pySerial is not installed:  pip install pyserial")
                return 2
            except Exception as exc:  # SerialException: port busy / missing / permission
                out(f"cannot open {port}: {exc}")
                return 2
        else:
            out("give --sim or --port (try --list-ports)")
            return 2

    logger = None
    if not args.no_log:
        from .logger import EventLogger
        try:
            logger = EventLogger(log_dir=args.log_dir)
        except OSError as exc:
            out(f"ERROR: cannot create the log in {args.log_dir}: {exc}   (use --log-dir or --no-log)")
            return 2
        out(f"logging to {logger.path}")
    injector = FaultInjector(seed=args.seed, clock=clock)
    rt = Runtime(link, engine, injector=injector, logger=logger, clock=clock, sleep=sleep, out=out,
                 verbose=not args.quiet)
    console = Console(rt, out=out, sim=sim)
    if logger is not None:  # first record of every log file: how this session was started
        logger.info(f"session start: link={getattr(link, 'name', '?')} baud={args.baud} parity={args.parity} "
                    f"state_file={state_path or 'memory'} next_msg_id={engine.next_id:02X} python={sys.version.split()[0]}")
    rc = 0
    try:
        for spec in args.fault:
            console.execute("fault " + spec)
        out(f"link: {getattr(link, 'name', '?')}   next MSG_ID {engine.next_id:02X}   "
            f"state file: {state_path or '(memory only)'}   type 'help'")
        rt.start()  # a pending transaction from the last run is reconciled with RESULT_REQ here
        rt.run_until_settled()
        if args.script:
            try:
                with open(args.script, encoding="utf-8") as fh:
                    lines = fh.read().splitlines()
            except OSError as exc:
                out(f"cannot read the script {args.script}: {exc}")
                return 2  # (the `finally` below still closes the link)
            rc = 1 if console.run_script(lines) else 0
        elif args.do:
            for line in args.do:
                if not console.execute(line):
                    break
        else:
            while True:
                try:
                    if not console.execute(ask("gs> ")):
                        break
                except KeyboardInterrupt:
                    out("\n(Ctrl-C: type quit to leave)")
    except (EOFError, KeyboardInterrupt):
        pass
    except OSError as exc:  # most likely the MSG_ID file: without it we must not send anything
        out(f"\nFILE ERROR: {exc}\nCheck the state/ and logs/ folders (permissions, disk full, OneDrive lock).")
        rc = 4
    except LinkError as exc:
        out(f"\nLINK LOST: {exc}\nThe transaction in progress (if any) is saved. Plug the board back in, restart the "
            f"console, and it will ask the STM32 for the result with RESULT_REQ.")
        rc = 3
    finally:
        link.close()
        if logger is not None:
            logger.close()
    return rc


if __name__ == "__main__":
    sys.exit(main())

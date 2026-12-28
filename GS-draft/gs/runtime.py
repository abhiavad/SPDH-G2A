"""AE4901 ground station: the runtime driver.

WHAT THIS FILE IS
    The glue between the pure logic (GsEngine) and the outside world (a serial port, a log file, the screen).
    It is deliberately SINGLE-THREADED and POLLING: there is only ever one outstanding command, so a plain
    loop "read bytes -> parse -> tell the engine -> do what the engine says -> sleep 10 ms" is all we need.
    No threads, no asyncio. (The logger keeps a lock only so a future GUI thread could log as well.)

THE LOOP (Runtime.pump(), called every ~10 ms while we wait for the STM32)

        link.read_available() --> StreamParser --> [rx fault injection] --> log --> engine.on_packet()
                                                                                          |
        link.write() <-- [tx fault injection] <-- log <-- Send actions <-- engine.tick() <+

    The engine never touches the link and never reads the clock; it only receives `now` and returns
    Actions (Send / Notify / StateChange).  Runtime.execute() carries those actions out.

TESTING WITHOUT HARDWARE
    Give Runtime a fake clock and sleep (see tests/test_runtime.py) and a SimLink (gs/sim_stm32.py) and the
    whole GS runs in milliseconds with a virtual STM32 on the other end.

FAULT INJECTION RULE (Work Package requirement)
    Bit faults are applied to the Hamming-coded packet AFTER encoding and BEFORE the UART write.
    That is exactly where `Runtime._send()` calls `injector.apply_tx()`.
"""
from __future__ import annotations

import time
from typing import Any, Callable, Dict, List, Optional

from . import messages as M
from .codec import PacketType, RxEvent, StreamParser, encode_packet, hexs
from .transaction import GsEngine, Notify, Send, State, StateChange

# States in which the engine is waiting for NOTHING by itself: run_until_settled() returns in these.
#   IDLE          - ready for the next command
#   UNCERTAIN     - we could not find out whether the STM32 executed the command; operator must reconcile
#   WAIT_OPERATOR - the STM32 refused with NACK 12 (storage full); operator must say go_ahead / cancel
SETTLED_STATES = (State.IDLE, State.UNCERTAIN, State.WAIT_OPERATOR)

# Engine notices that only repeat the "RX ..." line printed just before them. They are still logged.
_ECHO_KINDS = ("ack_stored", "nack", "housekeeping")

MAX_STEP = 1.0  # seconds: largest time step handed to the engine in one call (see Runtime.now)


class LinkError(RuntimeError):
    """The serial link failed (unplugged, write timeout, ...). Pending transaction stays saved on disk."""


def _type_name(ptype: int) -> str:
    try:
        return PacketType(ptype).name
    except ValueError:
        return f"TYPE_0x{ptype:02X}"


class Runtime:
    def __init__(
        self,
        link,
        engine: GsEngine,
        injector=None,
        logger=None,
        clock: Callable[[], float] = time.monotonic,
        sleep: Callable[[float], None] = time.sleep,
        out: Callable[[str], None] = print,
        poll_s: float = 0.01,
        verbose: bool = True,
    ):
        self.link = link
        self.engine = engine
        self.injector = injector  # gs.faults.FaultInjector or None
        self.logger = logger  # gs.logger.EventLogger or None
        self._clock = clock
        self._sleep = sleep
        self.out = out
        self.poll_s = poll_s
        self.verbose = verbose  # True: also print the raw hex of every packet
        self.parser = StreamParser(timeout_s=2.0, clock=self.now)  # ICD: discard a partial packet after 2 s
        self.events: List[Notify] = []  # every Notify the engine produced (handy for tests and scripts)
        self._delayed: List[tuple] = []  # (due_time, [frames]) for the DELAY fault
        self.rx_packets = 0  # valid packets received (after fault injection)
        self._noise_seen = 0  # parser.noise_bytes already reported
        self._t = 0.0  # engine time: the clock, but a stall (laptop sleep, debugger pause) counts for 1 s at most
        self._clock_prev: Optional[float] = None

    # ------------------------------------------------------------------ small helpers
    def now(self) -> float:
        """Engine time in seconds. It follows the real clock, except that it never moves more than MAX_STEP
        between two calls and never goes backwards. Without this, a laptop that sleeps for 10 minutes would wake
        up with every timer expired and the engine would declare the pending command UNCERTAIN at once."""
        real = self._clock()
        if self._clock_prev is not None:
            self._t += min(max(real - self._clock_prev, 0.0), MAX_STEP)
        self._clock_prev = real
        return self._t

    @property
    def settled(self) -> bool:
        """True when nothing is in flight: engine at rest and no delayed frame waiting to be written."""
        return self.engine.state in SETTLED_STATES and not self._delayed

    def _log(self, kind: str, text: str, msg_id: Optional[int] = None, **extra: Any) -> None:
        if self.logger is not None:
            self.logger.log("INFO", kind, msg_id=msg_id, notes=text, state=self.engine.state.name, **extra)

    # ------------------------------------------------------------------ operator inputs (thin wrappers)
    def start(self) -> None:
        """Call once after creating the runtime. If the previous session ended with a transaction still
        pending, the engine asks the STM32 for its result (RESULT_REQ) instead of re-sending the command."""
        self._execute(self.engine.start(self.now()))

    def submit(self, kind, arg=None) -> None:
        """Start one command. kind: PING | GET_STATUS | SET_OUTPUT | GET_OUTPUT | GET_FAULT_COUNTERS | TEST_DATA | TC.
        Returns immediately; call run_until_settled() to wait for the answer."""
        self._execute(self.engine.submit(kind, arg, self.now()))

    def send_manual(self, ptype: int, msg_id: int, payload: bytes = b"") -> None:
        """Bring-up only: encode and send ANY packet with ANY MSG_ID. The engine knows nothing about it
        (no retries, no timers, no MSG_ID bookkeeping); replies are shown and logged, then ignored."""
        self._execute([Send(encode_packet(ptype, msg_id, payload), "manual")])

    def send_raw(self, data: bytes) -> None:
        """Bring-up only: these exact bytes straight to the wire (no packet building at all)."""
        self.out(f"TX  RAW {hexs(data)}   ({len(data)} bytes)")
        self._log("raw_tx", hexs(data))
        self._write([bytes(data)])

    def status_req(self) -> None:
        """Housekeeping request (MSG_ID FF). Allowed at any time; the TM reply arrives via pump()."""
        self._execute(self.engine.request_status(self.now()))

    def reconcile(self, decision: str, note: str = "") -> None:
        """Operator decision after UNCERTAIN / WAIT_OPERATOR (see GsEngine.reconcile)."""
        self._execute(self.engine.reconcile(decision, self.now(), note))

    # ------------------------------------------------------------------ the loop
    def pump(self) -> None:
        """One polling step: read -> parse -> deliver -> flush delayed frames -> engine timers."""
        now = self.now()
        try:
            data = self.link.read_available()
        except Exception as exc:  # pyserial raises SerialException when the adapter disappears
            self._link_failed("read", exc)
        events: List[RxEvent] = []
        if data:
            events += self.parser.feed(data, now)
        events += self.parser.tick(now)  # drops a half-received packet after 2 s
        self._report_noise(data)
        for ev in events:
            self._on_rx(ev, now)
        self._flush_delayed(now)
        self._execute(self.engine.tick(now))

    def _report_noise(self, chunk: bytes) -> None:
        """Bytes that arrive without a start byte (0x02) are thrown away by the parser. Say so: it is the
        classic sign of a wrong baud rate or parity, or of a board that is still booting."""
        n = self.parser.noise_bytes - self._noise_seen
        if n > 0:
            self._noise_seen = self.parser.noise_bytes
            self.out(f"RX  NOISE: {n} byte(s) without a start byte were ignored"
                     + (f"  [{hexs(chunk[:24])}{' ...' if len(chunk) > 24 else ''}]" if chunk else "")
                     + "  (wrong baud/parity, board resetting, or the tail of a cut-off packet)")
            self._log("rx_noise", f"{n} byte(s) ignored: {hexs(chunk[:48])}")

    def run_until_settled(self, timeout_s: Optional[float] = None) -> State:
        """Pump until the engine is IDLE / UNCERTAIN / WAIT_OPERATOR (or the safety timeout expires).
        The engine has its own timers (2 s ACK, 5 s DONE, 60 s give-up) so this normally ends by itself;
        timeout_s is only a safety net and defaults to give-up time + 15 s."""
        limit = timeout_s if timeout_s is not None else self.engine.timing.GIVE_UP + 15.0
        t_end = self.now() + limit
        while True:
            self.pump()
            if self.settled:
                return self.engine.state
            if self.now() >= t_end:
                self.out(f"  (still waiting after {limit:g} s; state {self.engine.state.name})")
                return self.engine.state
            self._sleep(self.poll_s)

    def listen(self, seconds: float) -> None:
        """Just receive for a while (e.g. to see unsolicited housekeeping, or the reply to status_req)."""
        t_end = self.now() + seconds
        while self.now() < t_end:
            self.pump()
            self._sleep(self.poll_s)
        self.pump()

    # ------------------------------------------------------------------ receiving
    def _on_rx(self, ev: RxEvent, now: float) -> None:
        """Optional receiver-side fault injection, then deliver."""
        inj = self.injector
        if inj is None or not inj.enabled or not ev.ok:
            self._deliver(ev, now, [])
            return
        faults: List[Any] = []
        # (a) bit flips / bad CRC / bad framing on the bytes the STM32 sent us: tests OUR decoder.
        raw2 = inj.apply_rx_bytes(ev.raw, now)
        if raw2 != ev.raw:
            faults += list(inj.last_rx_faults)
            events = StreamParser(timeout_s=2.0, clock=self.now).feed(raw2, now)
            if not events:
                self._note_rx_lost(ev, faults, "bytes swallowed by the injected fault (incomplete packet)")
                return
        else:
            events = [ev]
        # (b) LOSE_REPLY: pretend the reply never arrived (tests our timers and retries).
        for e in events:
            if e.ok:
                res = inj.apply_rx_event(e, now)
                if not res.deliver:
                    self._note_rx_lost(e, faults + list(res.faults), "reply dropped by fault injection")
                    continue
                self._deliver(e, now, faults + list(res.faults))
            else:
                self._deliver(e, now, faults)

    def _note_rx_lost(self, ev: RxEvent, faults: List[Any], why: str) -> None:
        for rec in faults:
            self.out(f"    FAULT INJECTED: {rec.text}")
        self.out(f"RX  (lost) {why}")
        if self.logger is not None:
            self.logger.log_rx(ev, kind="reply_lost", state=self.engine.state.name, notes=why, faults=faults)

    def _deliver(self, ev: RxEvent, now: float, faults: List[Any]) -> None:
        eng = self.engine
        before = eng.state.name
        for rec in faults:
            self.out(f"    FAULT INJECTED: {rec.text}")
        if ev.ok:
            self.rx_packets += 1
            sent_text = eng.txn.sent_text if eng.txn is not None else None
            text = M.format_packet(ev.packet, sent_text)
            self.out(text)
            if self.verbose:
                self.out(f"    {hexs(ev.raw)}")
            if self.logger is not None:
                self.logger.log_rx(ev, kind=ev.packet.type_name.lower(), decoded=text, state=before, faults=faults)
            self._execute(eng.on_packet(ev, now))
        else:
            self.out(f"RX  REJECTED ({ev.error.name if ev.error is not None else '?'}): {ev.detail}")
            if self.verbose:
                self.out(f"    {hexs(ev.raw)}")
            if self.logger is not None:
                self.logger.log_rx(ev, kind="rx_error", state=before, faults=faults)
            self._execute(eng.on_rx_error(ev, now))

    # ------------------------------------------------------------------ doing what the engine says
    def _execute(self, actions: List[Any]) -> None:
        for act in actions:
            if isinstance(act, Send):
                self._send(act)
            elif isinstance(act, Notify):
                self._notify(act)
            elif isinstance(act, StateChange):
                self.out(f"  state {act.old.name} -> {act.new.name}" + (f"   ({act.reason})" if act.reason else ""))
                self._log("state", f"{act.old.name} -> {act.new.name}: {act.reason}")

    def _notify(self, act: Notify) -> None:
        self.events.append(act)
        if act.kind not in _ECHO_KINDS:
            self.out(f"  [{act.kind}] {act.text}")
        mid = act.data.get("msg_id")
        self._log(act.kind, act.text, msg_id=mid if isinstance(mid, int) else None, outcome=act.data.get("outcome"))

    def _send(self, act: Send) -> None:
        """Inject faults (if armed) AFTER Hamming encoding, log, then write to the link."""
        enc, now = act.packet, self.now()
        try:
            result = self.injector.apply_tx(enc, now) if (self.injector is not None and self.injector.enabled) else None
        except ValueError as exc:  # a fault spec that cannot be applied: say so, and send the packet clean
            self.out(f"    FAULT NOT APPLIED ({exc}); sending the packet unmodified. `fault clear` removes it.")
            result = None
        frames = result.frames if result is not None else [enc.to_bytes()]
        delay = result.delay_s if result is not None else 0.0
        self.out(f"TX  {_type_name(enc.ptype)} id={enc.msg_id:02X} ({act.purpose})"
                 + (f" payload [{hexs(enc.payload)}]" if enc.payload else ""))
        if result is not None:
            for rec in result.faults:
                self.out(f"    FAULT INJECTED: {rec.text}")
            if not frames:
                self.out("    (nothing written: message lost by fault injection)")
        if self.verbose:
            for f in frames[:1]:
                self.out(f"    {hexs(f)}")
        try:
            if frames and delay > 0:
                self._delayed.append((now + delay, frames))  # written later by _flush_delayed
            else:
                self._write(frames)
        except LinkError:
            self._log_tx(act, enc, result, "WRITE FAILED: the packet did NOT reach the UART")
            raise
        self._log_tx(act, enc, result, None)

    def _log_tx(self, act: Send, enc, result, notes: Optional[str]) -> None:
        if self.logger is not None:
            self.logger.log_tx(enc, result, kind=act.purpose, state=self.engine.state.name, notes=notes)

    def _flush_delayed(self, now: float) -> None:
        due = [d for d in self._delayed if d[0] <= now]
        self._delayed = [d for d in self._delayed if d[0] > now]
        for _t, frames in due:
            self._write(frames)

    def _write(self, frames: List[bytes]) -> None:
        for frame in frames:
            try:
                self.link.write(frame)
            except Exception as exc:
                self._link_failed("write", exc)

    def _link_failed(self, what: str, exc: Exception) -> None:
        msg = f"serial {what} failed: {exc}"
        self.out(f"  !! LINK ERROR: {msg}")
        self._log("link_error", msg)
        raise LinkError(msg) from exc

    # ------------------------------------------------------------------ status
    def summary(self) -> Dict[str, Any]:
        """Everything the console 'state' command shows."""
        e = self.engine
        return {
            "state": e.state.name,
            "pending_id": e.pending_id,
            "next_id": e.next_id,
            "last_outcome": e.last_outcome,
            "counters": e.counters.as_dict(),
            "noise_bytes": self.parser.noise_bytes,
        }

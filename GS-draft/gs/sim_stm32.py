"""AE4901 ground station: pure-logic virtual STM32 for tests and hardware-free demos.

`SimStm32.handle(raw_rx_bytes, now)` -> list of (due_time, raw_tx_bytes). No I/O, no clocks.
`run_scenario(engine, sim, script, ...)` couples a GsEngine and a SimStm32 on a virtual clock.
"""
from __future__ import annotations

import heapq
import time
from dataclasses import dataclass, field
from typing import Any, Callable, Dict, List, Optional, Tuple

from . import messages as M
from .link import Link
from .codec import (
    Command,
    DecodedPacket,
    EncodedPacket,
    ErrorCode,
    PacketType,
    ResultCode,
    StreamParser,
    crc16_ccitt_false,
    encode_packet,
)

Reply = Tuple[float, bytes]


@dataclass
class _Cmd:
    msg_id: int
    ptype: int
    payload: bytes
    done_at: float
    result: bytes  # DONE payload


class SimStm32:
    def __init__(self, done_delay: float = 0.5, ack_delay: float = 0.02, lose_ack_stored_n: int = 0,
                 lose_done_n: int = 0, busy_for: float = 0.0, corrupt_reply: Any = False, go_silent: bool = False):
        # --- scenario knobs (may be changed at any time)
        self.done_delay = done_delay
        self.ack_delay = ack_delay
        self.lose_ack_stored_n = lose_ack_stored_n  # drop the next n ACK_STORED replies
        self.lose_done_n = lose_done_n  # drop the next n DONE replies (also RESULT_REQ replies)
        self.busy_for = busy_for  # NACK 07 for new commands while now < busy_for (absolute virtual time)
        self.corrupt_reply = int(corrupt_reply)  # next n replies leave with a bad CRC
        self.go_silent = go_silent  # keeps receiving and executing, but sends nothing
        # --- state
        self.parser = StreamParser(timeout_s=2.0)
        self.outputs: Dict[int, int] = {0: 0}
        self.last_id: Optional[int] = None
        self.current: Optional[_Cmd] = None
        self.results: Dict[int, _Cmd] = {}
        self.executions: List[Tuple[int, bytes]] = []  # (msg_id, payload): every real execution
        self.stats = dict(rx=0, tx=0, nacks=0, duplicates=0, faulty=0, fec_corrected=0, dropped_replies=0)
        self.last_error = 0
        self.log: List[str] = []

    # ------------------------------------------------------------------ public
    def handle(self, raw: bytes, now: float) -> List[Reply]:
        """Feed received bytes (may be empty = just advance time); returns replies with due times."""
        out: List[Reply] = []
        events = self.parser.feed(raw, now) if raw else self.parser.tick(now)
        if raw:
            events += self.parser.tick(now)
        for ev in events:
            if ev.ok:
                self.stats["rx"] += 1
                self.stats["fec_corrected"] += ev.packet.corrected
                self._on_packet(ev.packet, now, out)
            elif ev.error == ErrorCode.CRC_ERROR and len(ev.raw) >= 3:
                self.stats["faulty"] += 1
                self._nack(ev.raw[2], ErrorCode.CRC_ERROR, now, out)
            elif ev.error == ErrorCode.FEC_UNCORRECTABLE and len(ev.raw) >= 3:
                self.stats["faulty"] += 1
                self._nack(ev.raw[2], ErrorCode.FEC_UNCORRECTABLE, now, out)
            elif ev.error == ErrorCode.MESSAGE_TIMEOUT and len(ev.raw) >= 3:
                self._nack(ev.raw[2], ErrorCode.MESSAGE_TIMEOUT, now, out)
            else:  # framing garbage: dropped silently, the sender recovers through its timers
                self.stats["faulty"] += 1
        return out

    # ------------------------------------------------------------------ replies
    def _emit(self, ptype: int, msg_id: int, payload: bytes, due: float, out: List[Reply]) -> None:
        pkt = encode_packet(ptype, msg_id, payload)
        if ptype == PacketType.ACK_STORED and self.lose_ack_stored_n > 0:
            self.lose_ack_stored_n -= 1
            self.stats["dropped_replies"] += 1
            return
        if ptype == PacketType.DONE and self.lose_done_n > 0:
            self.lose_done_n -= 1
            self.stats["dropped_replies"] += 1
            return
        if self.corrupt_reply > 0:
            self.corrupt_reply -= 1
            pkt = pkt.replace(crc=pkt.crc ^ 0x0001)
        if self.go_silent:
            self.stats["dropped_replies"] += 1
            return
        self.stats["tx"] += 1
        out.append((due, pkt.to_bytes()))

    def _nack(self, msg_id: int, code: int, now: float, out: List[Reply]) -> None:
        self.stats["nacks"] += 1
        self.last_error = int(code)
        self._emit(PacketType.NACK, msg_id, bytes([code]), now + self.ack_delay, out)

    def _ack(self, msg_id: int, status: int, now: float, out: List[Reply]) -> None:
        self._emit(PacketType.ACK_STORED, msg_id, bytes([status]), now + self.ack_delay, out)

    # ------------------------------------------------------------------ logic
    def _unfinished(self, now: float) -> bool:
        return self.current is not None and now < self.current.done_at

    def _on_packet(self, pkt: DecodedPacket, now: float, out: List[Reply]) -> None:
        t, mid = pkt.ptype, pkt.msg_id
        if t == PacketType.STATUS_REQ:
            hk = M.build_housekeeping(1, 0, self.last_error, 0, self.stats["duplicates"], self.stats["faulty"],
                                      self.stats["fec_corrected"], 0,
                                      1 if self._unfinished(now) else 0)
            self._emit(PacketType.TM, 0xFF, hk, now + self.ack_delay, out)
        elif t == PacketType.RESULT_REQ:
            self._on_result_req(mid, now, out)
        elif t in (PacketType.TC, PacketType.TEST_DATA):
            self._on_command(pkt, now, out)
        else:
            self._nack(mid, ErrorCode.INVALID_COMMAND, now, out)

    def _on_result_req(self, mid: int, now: float, out: List[Reply]) -> None:
        cur = self.current
        if cur is not None and cur.msg_id == mid:
            if now < cur.done_at:
                return self._nack(mid, ErrorCode.RECEIVER_BUSY, now, out)
            return self._emit(PacketType.DONE, mid, cur.result, now + self.ack_delay, out)
        if mid in self.results:
            return self._emit(PacketType.DONE, mid, self.results[mid].result, now + self.ack_delay, out)
        self._nack(mid, ErrorCode.UNKNOWN_OR_STALE_ID, now, out)

    def _validate(self, pkt: DecodedPacket) -> Optional[ErrorCode]:
        p = pkt.payload
        if pkt.ptype == PacketType.TEST_DATA:
            if not 1 <= len(p) <= 100:
                return ErrorCode.INVALID_LENGTH_OR_FRAMING
            try:
                M.validate_test_data(p)
            except ValueError:
                return ErrorCode.INVALID_CHARACTER
            return None
        if not p:
            return ErrorCode.INVALID_LENGTH_OR_FRAMING
        try:
            cmd = Command(p[0])
        except ValueError:
            return ErrorCode.INVALID_COMMAND
        want = {Command.PING: 1, Command.GET_STATUS: 1, Command.SET_OUTPUT: 3, Command.GET_OUTPUT: 2,
                Command.GET_FAULT_COUNTERS: 1}[cmd]
        if len(p) != want:
            return ErrorCode.INVALID_COMMAND
        if cmd == Command.SET_OUTPUT and (p[1] not in self.outputs or p[2] > 1):
            return ErrorCode.INVALID_PARAMETER
        if cmd == Command.GET_OUTPUT and p[1] not in self.outputs:
            return ErrorCode.INVALID_PARAMETER
        return None

    def _on_command(self, pkt: DecodedPacket, now: float, out: List[Reply]) -> None:
        mid = pkt.msg_id
        if mid == 0xFF:
            return self._nack(mid, ErrorCode.INVALID_COMMAND, now, out)
        if self.last_id is not None and mid <= self.last_id:
            known = self.current if (self.current and self.current.msg_id == mid) else self.results.get(mid)
            if mid == self.last_id and known is not None:
                if known.ptype == pkt.ptype and known.payload == pkt.payload:
                    self.stats["duplicates"] += 1  # identical duplicate: no re-execution
                    return self._ack(mid, 1, now, out)
                return self._nack(mid, ErrorCode.ID_CONFLICT, now, out)
            return self._nack(mid, ErrorCode.UNKNOWN_OR_STALE_ID, now, out)  # lower ID
        # a new, higher ID
        if self._unfinished(now) or now < self.busy_for:
            return self._nack(mid, ErrorCode.RECEIVER_BUSY, now, out)
        err = self._validate(pkt)
        if err is not None:
            return self._nack(mid, err, now, out)
        result = self._execute(pkt, now)
        cmd = _Cmd(mid, pkt.ptype, pkt.payload, now + self.done_delay, result)
        self.current = cmd
        self.results[mid] = cmd
        self.last_id = mid
        self._ack(mid, 0, now, out)
        self._emit(PacketType.DONE, mid, result, cmd.done_at, out)

    def _execute(self, pkt: DecodedPacket, now: float) -> bytes:
        p = pkt.payload
        self.executions.append((pkt.msg_id, p))
        if pkt.ptype == PacketType.TEST_DATA:
            return bytes([0, 0]) + len(p).to_bytes(2, "big") + crc16_ccitt_false(p).to_bytes(2, "big")
        cmd = p[0]
        head = bytes([ResultCode.SUCCESS, cmd])
        if cmd == Command.PING:
            return head
        if cmd == Command.GET_STATUS:
            return head + bytes([0, 1]) + int(now).to_bytes(2, "big") + (0).to_bytes(2, "big")
        if cmd == Command.SET_OUTPUT:
            self.outputs[p[1]] = p[2]
            return head + bytes([p[1], p[2]])
        if cmd == Command.GET_OUTPUT:
            return head + bytes([p[1], self.outputs[p[1]]])
        counters = (0, self.stats["duplicates"], self.stats["faulty"], self.stats["fec_corrected"], 0)
        return head + b"".join(c.to_bytes(4, "big") for c in counters)


# --------------------------------------------------------------------------- scenario helper
@dataclass
class ScenarioResult:
    engine: Any
    sim: SimStm32
    end_time: float = 0.0
    actions: List[Tuple[float, Any]] = field(default_factory=list)  # every engine action with its time
    sent: List[Tuple[float, bytes, str]] = field(default_factory=list)  # (t, bytes on the wire, purpose)
    received: List[Tuple[float, bytes]] = field(default_factory=list)

    @property
    def notifies(self) -> List[Any]:
        return [a for _, a in self.actions if type(a).__name__ == "Notify"]

    def kinds(self) -> List[str]:
        return [n.kind for n in self.notifies]

    def states(self) -> List[str]:
        return [a.new.name for _, a in self.actions if type(a).__name__ == "StateChange"]

    def find(self, kind: str) -> List[Any]:
        return [n for n in self.notifies if n.kind == kind]

    def sent_purposes(self) -> List[str]:
        return [p for _, _, p in self.sent]


def run_scenario(engine, sim: SimStm32, script: List[tuple], step: float = 0.05, duration: float = 120.0,
                 start: float = 0.0, stop_when_settled: bool = True,
                 tx_hook: Optional[Callable[[float, EncodedPacket, str], Optional[bytes]]] = None,
                 rx_hook: Optional[Callable[[float, bytes], Optional[bytes]]] = None) -> ScenarioResult:
    """Run engine + sim on a virtual clock.

    script items: (t, op, *args) with op one of
      'submit' (kind, payload_or_text) | 'status' | 'reconcile' (decision) | 'start' |
      'sim' (dict of SimStm32 attributes to set) | 'inject' (raw bytes arriving at the GS) | 'call' (fn(t))
    tx_hook(t, EncodedPacket, purpose) may return replacement wire bytes (fault injection after Hamming
    encoding) or None to drop the packet. rx_hook(t, bytes) does the same for sim replies.
    Stops when the script is exhausted, no replies are in flight and the engine is IDLE/UNCERTAIN/WAIT_OPERATOR,
    or at `duration`.
    """
    res = ScenarioResult(engine, sim)
    rx_parser = StreamParser(timeout_s=2.0)
    pending: List[Tuple[float, int, bytes]] = []  # heap of sim replies in flight
    seq = 0
    items = sorted(enumerate(script), key=lambda kv: (kv[1][0], kv[0]))
    items = [kv[1] for kv in items]
    idx = 0
    t = start

    def apply(acts: List[Any], now: float) -> None:
        nonlocal seq
        for a in acts:
            res.actions.append((now, a))
            if type(a).__name__ != "Send":
                continue
            wire: Optional[bytes] = a.packet.to_bytes()
            if tx_hook is not None:
                wire = tx_hook(now, a.packet, a.purpose)
            res.sent.append((now, wire if wire is not None else b"", a.purpose + ("" if wire is not None else " (dropped)")))
            if wire is None:
                continue
            for due, data in sim.handle(wire, now):
                heapq.heappush(pending, (due, seq, data))
                seq += 1

    while t <= start + duration:
        while idx < len(items) and items[idx][0] <= t:
            _, op, *args = items[idx]
            idx += 1
            if op == "submit":
                apply(engine.submit(args[0], args[1] if len(args) > 1 else None, t), t)
            elif op == "status":
                apply(engine.request_status(t), t)
            elif op == "reconcile":
                apply(engine.reconcile(*args, t), t)
            elif op == "start":
                apply(engine.start(t), t)
            elif op == "sim":
                for k, v in args[0].items():
                    setattr(sim, k, v)
            elif op == "inject":
                _feed_gs(engine, rx_parser, args[0], t, res, apply)
            elif op == "call":
                args[0](t)
            else:
                raise ValueError(f"unknown script op {op!r}")
        while pending and pending[0][0] <= t:
            _, _, data = heapq.heappop(pending)
            if rx_hook is not None:
                data = rx_hook(t, data)
                if data is None:
                    continue
            _feed_gs(engine, rx_parser, data, t, res, apply)
        for ev in rx_parser.tick(t):
            apply(engine.on_packet(ev, t), t)
        for due, data in sim.handle(b"", t):
            heapq.heappush(pending, (due, seq, data))
            seq += 1
        apply(engine.tick(t), t)
        if stop_when_settled and idx >= len(items) and not pending:
            if engine.state.name in ("IDLE", "UNCERTAIN", "WAIT_OPERATOR"):
                break
        t = round(t + step, 9)
    res.end_time = t
    return res


def _feed_gs(engine, rx_parser: StreamParser, data: bytes, t: float, res: ScenarioResult, apply) -> None:
    res.received.append((t, data))
    for ev in rx_parser.feed(data, t):
        apply(engine.on_packet(ev, t), t)


# --------------------------------------------------------------------------- a Link that talks to the simulator
class SimLink(Link):
    """Drop-in replacement for SerialLink: bytes written here go to a SimStm32, its replies come back from
    read_available() once their (virtual or real) due time has passed.

        link = SimLink(SimStm32(), clock)      # clock = time.monotonic, or a fake clock in tests
    """

    name = "simulated STM32"

    def __init__(self, sim: SimStm32, clock=time.monotonic):
        self.sim = sim
        self._clock = clock
        self._heap: List[Tuple[float, int, bytes]] = []  # replies in flight: (due_time, sequence, bytes)
        self._seq = 0

    def now(self) -> float:
        """The simulator's own time (the console's `sim busy_for=+5` needs it)."""
        return self._clock()

    def write(self, data: bytes) -> None:
        for due, raw in self.sim.handle(bytes(data), self._clock()):
            self._seq += 1
            heapq.heappush(self._heap, (due, self._seq, raw))

    def read_available(self) -> bytes:
        now = self._clock()
        out = b""
        while self._heap and self._heap[0][0] <= now:
            out += heapq.heappop(self._heap)[2]
        return out


class VirtualClock:
    """A clock that only moves when somebody sleeps: lets `--sim --fast` run a 60 s timeout in a blink.
    Use `clock = VirtualClock()`; pass `clock` as the clock and `clock.sleep` as the sleep function."""

    def __init__(self, start: float = 0.0):
        self.t = start

    def __call__(self) -> float:
        return self.t

    def sleep(self, seconds: float) -> None:
        self.t += seconds

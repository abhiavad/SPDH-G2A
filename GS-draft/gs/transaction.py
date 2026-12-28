"""AE4901 ground station: PC-side transaction engine (ICD 3.1-3.4), sans-IO.

One outstanding transaction (stop-and-wait). GsEngine has no serial port, threads, sleeping or clock:
every method takes `now` (seconds) and returns a list of Action objects for the front-end to carry out.
(Only the small ID-store classes further down touch the disk.)
"""
from __future__ import annotations

import json
import os
import tempfile
import time
from dataclasses import dataclass, field
from enum import Enum
from typing import Any, Dict, List, Optional, Sequence, Union

from . import messages as M
from .codec import (
    Command,
    DecodedPacket,
    EncodedPacket,
    ErrorCode,
    PacketType,
    ResultCode,
    encode_packet,
    hexs,
)

LAST_ID = 0xFE


# --------------------------------------------------------------------------- actions
@dataclass
class Send:
    """Write this packet to the link (front-end may inject faults on the EncodedPacket first)."""

    packet: EncodedPacket
    purpose: str  # submit | resend | retry_nack | go_ahead | result_req | status_req


@dataclass
class Notify:
    """Operator-visible event."""

    kind: str
    text: str
    data: Dict[str, Any] = field(default_factory=dict)


@dataclass
class StateChange:
    old: "State"
    new: "State"
    reason: str = ""


Action = Union[Send, Notify, StateChange]


class State(Enum):
    IDLE = "IDLE"
    WAIT_ACK_STORED = "WAIT_ACK_STORED"
    WAIT_RETRY = "WAIT_RETRY"  # NACK 07 received: waiting before the next attempt
    WAIT_DONE = "WAIT_DONE"
    WAIT_RESULT_REPLY = "WAIT_RESULT_REPLY"
    WAIT_OPERATOR = "WAIT_OPERATOR"  # NACK 12: needs operator go-ahead (blocked)
    UNCERTAIN = "UNCERTAIN"  # blocked until reconcile()
    RECOVER = "RECOVER"  # restarted with a pending transaction; RESULT_REQ goes out on start()/tick()


BLOCKING = (State.UNCERTAIN, State.WAIT_OPERATOR)


@dataclass
class TimingConfig:
    ACK_STORED: float = 2.0
    DONE: float = 5.0
    GIVE_UP: float = 60.0
    MAX_ATTEMPTS: int = 4
    MAX_RESULT_REQS: int = 3
    RESULT_REQ: float = 2.0  # wait for the reply to one RESULT_REQ (ICD silent: same as ACK wait)
    BUSY_BACKOFF: float = 2.0  # wait after NACK 07 before the next attempt (ICD silent)


@dataclass
class Counters:
    tx: int = 0
    rx: int = 0
    retries: int = 0
    result_reqs: int = 0
    rx_errors: int = 0
    corrected: int = 0
    nacks: int = 0
    timeouts: int = 0
    ignored: int = 0
    housekeeping: int = 0

    def as_dict(self) -> Dict[str, int]:
        return dict(self.__dict__)


# --------------------------------------------------------------------------- ID stores
class IdStoreError(RuntimeError):
    pass


class MemoryIdStore:
    def __init__(self, data: Optional[Dict[str, Any]] = None):
        self._data = json.loads(json.dumps(data)) if data else {"version": 1, "next_id": 0, "pending": None}
        self.saves = 0

    def load(self) -> Dict[str, Any]:
        return json.loads(json.dumps(self._data))

    def save(self, data: Dict[str, Any]) -> None:
        self._data = json.loads(json.dumps(data))
        self.saves += 1


class JsonFileIdStore:
    """Persistent next-ID and pending transaction. Atomic: temp file + fsync + os.replace."""

    def __init__(self, path: Union[str, os.PathLike]):
        self.path = os.fspath(path)
        # A fresh clone has no state/ folder (it is git-ignored): create it now, not at the first command.
        os.makedirs(os.path.dirname(os.path.abspath(self.path)), exist_ok=True)

    def load(self) -> Dict[str, Any]:
        try:
            with open(self.path, "r", encoding="utf-8-sig") as fh:  # -sig: tolerate a Notepad BOM
                data = json.load(fh)
        except FileNotFoundError:
            return {"version": 1, "next_id": 0, "pending": None}
        except (OSError, ValueError) as exc:
            # Never silently start at 0: that could reuse IDs the boards remember.
            raise IdStoreError(f"ID store {self.path} unreadable ({exc}); fix or remove it deliberately") from exc
        if not isinstance(data, dict) or not isinstance(data.get("next_id"), int) or data.get("version", 1) != 1:
            raise IdStoreError(f"ID store {self.path} has an unexpected format")
        return data

    def save(self, data: Dict[str, Any]) -> None:
        d = os.path.dirname(os.path.abspath(self.path))
        fd, tmp = tempfile.mkstemp(prefix=".idstore-", suffix=".tmp", dir=d)
        try:
            with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as fh:
                json.dump(data, fh, indent=1)
                fh.flush()
                os.fsync(fh.fileno())
            self._replace(tmp)
        except BaseException:
            try:
                os.unlink(tmp)
            except OSError:
                pass
            raise
        try:  # make the rename itself durable. POSIX only: on Windows this open() fails and is skipped.
            dfd = os.open(d, os.O_RDONLY)
            try:
                os.fsync(dfd)
            finally:
                os.close(dfd)
        except OSError:
            pass

    def _replace(self, tmp: str) -> None:
        """os.replace, retried a few times: on Windows an antivirus scan, OneDrive or an editor can hold
        the target file for a moment and make the rename fail with PermissionError."""
        for attempt in range(6):
            try:
                os.replace(tmp, self.path)
                return
            except PermissionError:
                if attempt == 5:
                    raise
                time.sleep(0.05)


# --------------------------------------------------------------------------- transaction
@dataclass
class Txn:
    msg_id: int
    ptype: int
    payload: bytes
    kind: str
    attempts: int = 0
    result_reqs: int = 0
    rr_unanswered: int = 0
    stored: bool = False
    started_at: float = 0.0
    deadline: Optional[float] = None

    @property
    def expected_cmd(self) -> int:
        return 0 if self.ptype == PacketType.TEST_DATA else self.payload[0]

    @property
    def sent_text(self) -> Optional[str]:
        return self.payload.decode("ascii") if self.ptype == PacketType.TEST_DATA else None


class GsEngine:
    def __init__(self, store=None, timing: Optional[TimingConfig] = None):
        self.timing = timing or TimingConfig()
        self.store = store if store is not None else MemoryIdStore()
        self.counters = Counters()
        self.state = State.IDLE
        self.txn: Optional[Txn] = None
        self.last_outcome: Optional[str] = None
        data = self.store.load()
        try:
            self.next_id: int = int(data.get("next_id", 0))
            pend = data.get("pending")
            if pend:
                self.txn = Txn(
                    msg_id=int(pend["id"]),
                    ptype=int(pend["type"]),
                    payload=bytes.fromhex(pend["payload_hex"]),
                    kind=pend.get("kind", "TC"),
                    attempts=int(pend.get("attempts", 0)),
                    result_reqs=int(pend.get("result_reqs", 0)),
                    stored=bool(pend.get("stored", False)),
                )
                st = pend.get("state")
                self.state = State(st) if st in ("UNCERTAIN", "WAIT_OPERATOR") else State.RECOVER
            # An ID that was used must never come round again: next_id has to be ahead of the pending ID.
            if not 0 <= self.next_id <= LAST_ID + 1 or (self.txn is not None and self.txn.msg_id >= self.next_id):
                raise ValueError(f"next_id={self.next_id} is inconsistent with the pending ID")
        except (KeyError, ValueError, TypeError, AttributeError) as exc:
            raise IdStoreError(f"ID store content is damaged ({exc!r}); fix or remove it deliberately") from exc

    # ------------------------------------------------------------------ properties
    @property
    def blocked(self) -> bool:
        return self.state in BLOCKING

    @property
    def session_exhausted(self) -> bool:
        return self.next_id > LAST_ID

    @property
    def pending_id(self) -> Optional[int]:
        return self.txn.msg_id if self.txn else None

    # ------------------------------------------------------------------ persistence / state helpers
    def _persist(self) -> None:
        pend = None
        t = self.txn
        if t is not None:
            pend = {
                "id": t.msg_id,
                "type": t.ptype,
                "kind": t.kind,
                "payload_hex": t.payload.hex(),
                "state": self.state.name,
                "attempts": t.attempts,
                "result_reqs": t.result_reqs,
                "stored": t.stored,
            }
        self.store.save({"version": 1, "next_id": self.next_id, "pending": pend})

    def _set_state(self, new: State, reason: str, acts: List[Action]) -> None:
        old = self.state
        self.state = new
        self._persist()  # write-ahead: the caller only sees the Send after this returned
        if old is not new:
            acts.append(StateChange(old, new, reason))

    def _notify(self, acts: List[Action], kind: str, text: str, **data: Any) -> None:
        if self.txn is not None:
            data.setdefault("msg_id", self.txn.msg_id)
        acts.append(Notify(kind, text, data))

    def _packet(self) -> EncodedPacket:
        t = self.txn
        return encode_packet(t.ptype, t.msg_id, t.payload)

    def _send_tc(self, now: float, acts: List[Action], purpose: str) -> None:
        t = self.txn
        t.attempts += 1
        t.deadline = now + self.timing.ACK_STORED
        self.counters.tx += 1
        if t.attempts > 1:
            self.counters.retries += 1
        self._set_state(State.WAIT_ACK_STORED, purpose, acts)
        acts.append(Send(self._packet(), purpose))

    def _send_result_req(self, now: float, acts: List[Action]) -> None:
        t = self.txn
        t.result_reqs += 1
        t.rr_unanswered += 1
        t.deadline = now + self.timing.RESULT_REQ
        self.counters.tx += 1
        self.counters.result_reqs += 1
        self._set_state(State.WAIT_RESULT_REPLY, f"RESULT_REQ #{t.rr_unanswered}", acts)
        acts.append(Send(encode_packet(PacketType.RESULT_REQ, t.msg_id, b""), "result_req"))
        self._notify(acts, "result_req", f"RESULT_REQ id={t.msg_id:02X} ({t.rr_unanswered}/{self.timing.MAX_RESULT_REQS})")

    def _begin_result_phase(self, now: float, acts: List[Action], why: str) -> None:
        self.txn.rr_unanswered = 0
        self._notify(acts, "retry", f"{why}: asking with RESULT_REQ instead of re-sending")
        self._send_result_req(now, acts)

    def _wait_done(self, now: float, acts: List[Action], reason: str) -> None:
        t = self.txn
        t.stored = True
        t.rr_unanswered = 0
        t.deadline = now + self.timing.DONE
        self._set_state(State.WAIT_DONE, reason, acts)

    def _finish(self, acts: List[Action], outcome: str, kind: str, text: str, **data: Any) -> None:
        mid = self.txn.msg_id if self.txn else None
        data.update(outcome=outcome, msg_id=mid)
        acts.append(Notify(kind, text, data))
        self.txn = None
        self.last_outcome = outcome
        self._set_state(State.IDLE, outcome, acts)

    def _to_uncertain(self, acts: List[Action], reason: str) -> None:
        t = self.txn
        self.last_outcome = "uncertain"
        self._set_state(State.UNCERTAIN, reason, acts)
        self._notify(
            acts,
            "uncertain",
            f"UNCERTAIN OUTCOME for id={t.msg_id:02X} {t.kind}: {reason}. New commands are blocked until reconcile().",
            outcome="uncertain",
            reason=reason,
        )

    # ------------------------------------------------------------------ operator inputs
    def submit(self, kind, payload_or_text, now: float) -> List[Action]:
        """Start a new transaction.

        kind: 'PING' | 'GET_STATUS' | 'SET_OUTPUT' | 'GET_OUTPUT' | 'GET_FAULT_COUNTERS' (or Command),
              'TEST_DATA' (payload_or_text = text) or 'TC' (payload_or_text = raw payload bytes, CMD first).
        For named commands payload_or_text is None, a list/tuple of parameters, or the full payload bytes.
        """
        acts: List[Action] = []
        if self.state is not State.IDLE:
            why = {
                State.UNCERTAIN: "previous outcome is UNCERTAIN: reconcile() first",
                State.WAIT_OPERATOR: "waiting for operator decision (NACK 12): reconcile() first",
                State.RECOVER: "recovering a pending transaction after restart",
            }.get(self.state, "a transaction is still outstanding")
            self._notify(acts, "blocked", f"submit refused: {why}", reason=self.state.name)
            return acts
        if self.session_exhausted:
            self._notify(acts, "session_exhausted",
                         "MSG_ID 0xFE was used: a new test session (cleared history on PC and boards) is required",
                         msg_id=None)
            return acts
        try:
            ptype, payload, label = self._build(kind, payload_or_text)
        except (ValueError, TypeError) as exc:
            self._notify(acts, "rejected", f"command rejected locally: {exc}", msg_id=None)
            return acts
        saved_id = self.next_id
        try:
            self._start_txn(ptype, payload, label, now, acts)
        except OSError as exc:  # the ID file could not be written: nothing was sent, so undo cleanly
            self.next_id, self.txn, self.state = saved_id, None, State.IDLE
            return [Notify("rejected", f"command NOT sent: cannot save the MSG_ID file ({exc}); "
                                       "fix the folder/permissions and retry", {"msg_id": None})]
        return acts

    def _build(self, kind, arg):
        if isinstance(kind, str) and kind.strip().upper() == "TEST_DATA":
            return int(PacketType.TEST_DATA), M.validate_test_data(arg), "TEST_DATA"
        if isinstance(kind, str) and kind.strip().upper() == "TC":
            raw = bytes(arg or b"")
            if not 1 <= len(raw) <= 100:
                raise M.MessageError("TC payload must be 1..100 bytes")
            return int(PacketType.TC), raw, M.command_name(raw[0])
        if isinstance(arg, (bytes, bytearray)):
            cmd = M.parse_command(kind)
            raw = bytes(arg)
            if not raw or raw[0] != cmd:
                raise M.MessageError("payload does not start with the CMD byte")
            return int(PacketType.TC), raw, cmd.name
        params = tuple(arg) if arg is not None else ()
        cmd = M.parse_command(kind)
        return int(PacketType.TC), M.build_command(cmd, *params), cmd.name

    def _start_txn(self, ptype: int, payload: bytes, label: str, now: float, acts: List[Action]) -> None:
        msg_id = self.next_id
        self.next_id = msg_id + 1  # consumed for good, persisted together with the pending transaction
        self.txn = Txn(msg_id, ptype, payload, label, started_at=now)
        self._notify(acts, "submitted", f"submitted {label} id={msg_id:02X} payload {hexs(payload)}")
        self._send_tc(now, acts, "submit")

    def request_status(self, now: float) -> List[Action]:
        """STATUS_REQ (MSG_ID FF, never stored, never a pending transaction); allowed in any state."""
        self.counters.tx += 1
        return [Send(encode_packet(PacketType.STATUS_REQ, 0xFF, b""), "status_req")]

    def reconcile(self, decision: str, now: float, note: str = "") -> List[Action]:
        """Explicit operator decision.

        In UNCERTAIN: 'requery' (new RESULT_REQ round), 'executed', 'not_executed', 'abandon'
        (clear the block without claiming an outcome), 'resend' (same content under a NEW MSG_ID;
        all current commands and TEST_DATA are replay-safe).
        In WAIT_OPERATOR (NACK 12): 'go_ahead' (retry same ID, fresh attempt budget) or 'cancel'.
        """
        acts: List[Action] = []
        d = str(decision).strip().lower()
        t = self.txn
        suffix = f" ({note})" if note else ""
        if self.state is State.WAIT_OPERATOR:
            if d == "go_ahead":
                t.attempts = 0
                t.started_at = now
                self._notify(acts, "reconciled", f"operator go-ahead for id={t.msg_id:02X}{suffix}")
                self._send_tc(now, acts, "go_ahead")
            elif d == "cancel":
                self._finish(acts, "cancelled", "reconciled",
                             f"operator cancelled id={t.msg_id:02X}; STM32 refused it before storage (ID stays unused){suffix}")
            else:
                self._notify(acts, "reconcile_refused", f"decision {decision!r} not valid in WAIT_OPERATOR (go_ahead | cancel)")
        elif self.state is State.UNCERTAIN:
            if d == "requery":
                t.started_at = now
                self._notify(acts, "reconciled", f"operator asked to query id={t.msg_id:02X} again{suffix}")
                self._begin_result_phase(now, acts, "operator requery")
            elif d in ("executed", "not_executed", "abandon"):
                self._finish(acts, f"operator_{d}", "reconciled",
                             f"operator reconciled id={t.msg_id:02X} as {d.upper()}{suffix}")
            elif d == "resend":
                ptype, payload, label = t.ptype, t.payload, t.kind
                if ptype == PacketType.TC and payload[0] not in [int(c) for c in Command]:
                    self._notify(acts, "reconcile_refused", "unknown command is not known to be replay-safe")
                    return acts
                old = t.msg_id
                self._finish(acts, "operator_resend", "reconciled",
                             f"operator re-issues {label} (old id={old:02X}) under a new MSG_ID{suffix}")
                if self.session_exhausted:
                    self._notify(acts, "session_exhausted", "no MSG_ID left (0xFE used): new session required", msg_id=None)
                else:
                    self._start_txn(ptype, payload, label, now, acts)
            else:
                self._notify(acts, "reconcile_refused",
                             f"decision {decision!r} not valid (requery | executed | not_executed | abandon | resend)")
        else:
            self._notify(acts, "reconcile_refused", f"nothing to reconcile in state {self.state.name}", msg_id=None)
        return acts

    def start(self, now: float) -> List[Action]:
        """After a restart with a pending transaction: reconcile via RESULT_REQ (never re-issue)."""
        acts: List[Action] = []
        if self.state is State.RECOVER:
            t = self.txn
            t.started_at = now
            t.rr_unanswered = 0
            self._notify(acts, "recovered",
                         f"restart: pending id={t.msg_id:02X} {t.kind} found; asking STM32 with RESULT_REQ (not re-issuing)")
            self._send_result_req(now, acts)
        return acts

    # ------------------------------------------------------------------ link inputs
    def on_rx_error(self, rx_event, now: float) -> List[Action]:
        """A reply failed framing/Hamming/CRC: counted, treated as 'no answer' (timers keep running)."""
        self.counters.rx_errors += 1
        err = getattr(rx_event, "error", None)
        name = err.name if err is not None else "?"
        acts: List[Action] = []
        self._notify(acts, "rx_error", f"corrupt/unparsable reply ({name}): {getattr(rx_event, 'detail', '')}",
                     error=name, raw=getattr(rx_event, "raw", b""))
        return acts

    def on_packet(self, pkt, now: float) -> List[Action]:
        acts: List[Action] = []
        if hasattr(pkt, "packet") and hasattr(pkt, "error"):  # RxEvent from StreamParser
            if not pkt.ok:
                return self.on_rx_error(pkt, now)
            pkt = pkt.packet
        if self.state is State.RECOVER:
            acts += self.start(now)
        self.counters.rx += 1
        self.counters.corrected += pkt.corrected
        try:
            if pkt.ptype == PacketType.ACK_STORED:
                self._on_ack(pkt, now, acts)
            elif pkt.ptype == PacketType.NACK:
                self._on_nack(pkt, now, acts)
            elif pkt.ptype == PacketType.DONE:
                self._on_done(pkt, now, acts)
            elif pkt.ptype == PacketType.TM:
                self._on_tm(pkt, acts)
            else:
                self._unexpected(pkt, acts, "unexpected packet type from STM32")
        except M.MessageError as exc:
            self.counters.ignored += 1
            self._notify(acts, "anomaly", f"ignored malformed {pkt.type_name} id={pkt.msg_id:02X}: {exc}")
        return acts

    def _unexpected(self, pkt: DecodedPacket, acts: List[Action], why: str) -> None:
        self.counters.ignored += 1
        self._notify(acts, "unexpected", f"{why}: {M.format_packet(pkt)}", raw=pkt.raw)

    def _wrong_id(self, pkt: DecodedPacket, acts: List[Action]) -> None:
        self.counters.ignored += 1
        pend = f"{self.txn.msg_id:02X}" if self.txn else "none"
        self._notify(acts, "wrong_id", f"ignored (pending id {pend}): {M.format_packet(pkt)}", raw=pkt.raw)

    def _matches(self, pkt: DecodedPacket) -> bool:
        return self.txn is not None and pkt.msg_id == self.txn.msg_id

    # ---- ACK_STORED
    def _on_ack(self, pkt, now, acts) -> None:
        status, txt = M.decode_ack_stored(pkt.payload)
        if not self._matches(pkt):
            return self._wrong_id(pkt, acts)
        t = self.txn
        self._notify(acts, "ack_stored", f"ACK_STORED id={t.msg_id:02X}: {txt}", status=status)
        if self.state in (State.WAIT_ACK_STORED, State.WAIT_RETRY, State.WAIT_RESULT_REPLY):
            self._wait_done(now, acts, f"ACK_STORED ({txt})")
        elif self.state is State.WAIT_DONE:
            pass  # duplicate / late ACK accepted, timers unchanged
        else:  # UNCERTAIN / WAIT_OPERATOR: remember that the STM32 stored it
            t.stored = True
            self._persist()

    # ---- NACK
    def _on_nack(self, pkt, now, acts) -> None:
        code, name = M.decode_nack(pkt.payload)
        self.counters.nacks += 1
        if not self._matches(pkt):
            return self._wrong_id(pkt, acts)
        t = self.txn
        pol = M.nack_policy(code)
        tm = self.timing
        info = f"NACK id={t.msg_id:02X} {code:02X} {name}"
        self._notify(acts, "nack", f"{info} (policy: {pol})", code=code, policy=pol)
        st = self.state
        if st in (State.WAIT_ACK_STORED, State.WAIT_RETRY):
            if pol == M.NACK_RETRY:
                if t.attempts < tm.MAX_ATTEMPTS:
                    self._send_tc(now, acts, "retry_nack")
                else:
                    self._begin_result_phase(now, acts, f"{t.attempts} attempts used up (last NACK {code:02X})")
            elif pol == M.NACK_WAIT:
                if t.attempts < tm.MAX_ATTEMPTS:
                    t.deadline = now + tm.BUSY_BACKOFF
                    self._set_state(State.WAIT_RETRY, f"busy: retry at +{tm.BUSY_BACKOFF:g}s", acts)
                else:
                    self._begin_result_phase(now, acts, f"{t.attempts} attempts used up (busy)")
            elif pol == M.NACK_OPERATOR:
                self._set_state(State.WAIT_OPERATOR, "NACK 12 storage full", acts)
                self._notify(acts, "needs_operator",
                             f"STM32 storage full for id={t.msg_id:02X}; command NOT stored. reconcile('go_ahead') once space is free, or 'cancel'.")
            elif pol == M.NACK_REFUSED and t.attempts == 1:
                self._finish(acts, "refused", "refused", f"STM32 refused id={t.msg_id:02X} before storage: {name}", code=code)
            else:
                self._to_uncertain(acts, f"NACK {code:02X} {name} on attempt {t.attempts}; no automatic retry")
        elif st is State.WAIT_RESULT_REPLY:
            if pol == M.NACK_WAIT:  # busy = an answer: still pending on the STM32
                self._wait_done(now, acts, "RESULT_REQ answered NACK 07 busy")
                self._notify(acts, "busy", f"STM32 busy with id={t.msg_id:02X}: still pending, waiting")
            elif pol == M.NACK_RETRY:  # our RESULT_REQ was damaged; not a real answer about the ID
                if t.rr_unanswered < tm.MAX_RESULT_REQS:
                    self._send_result_req(now, acts)
                else:
                    self._to_uncertain(acts, "RESULT_REQ repeatedly damaged / unanswered")
            elif pol == M.NACK_NO_RETRY:
                self._to_uncertain(acts, f"RESULT_REQ answered NACK {code:02X} {name}")
        elif st is State.WAIT_DONE and pol == M.NACK_NO_RETRY:
            self._to_uncertain(acts, f"NACK {code:02X} {name} after ACK_STORED")
        # other combinations: reported only

    # ---- DONE
    def _on_done(self, pkt, now, acts) -> None:
        if not self._matches(pkt):
            return self._wrong_id(pkt, acts)
        t = self.txn
        info = M.decode_done(pkt.payload, t.sent_text)
        if info.cmd != t.expected_cmd:
            self.counters.ignored += 1
            self._notify(acts, "anomaly",
                         f"DONE id={t.msg_id:02X} has CMD {info.cmd:02X}, expected {t.expected_cmd:02X}: ignored")
            return
        text = f"DONE id={t.msg_id:02X}: {info.summary}"
        data = dict(done=info, result_code=info.result_code, fields=info.fields, verified=info.verified)
        rc = info.result_code
        if rc == ResultCode.UNCERTAIN_OUTCOME:
            self._notify(acts, "done", text, outcome="device_uncertain", **data)
            if self.state is not State.UNCERTAIN:
                self._to_uncertain(acts, "STM32 reports result 04 (uncertain outcome); do not repeat blindly")
        elif info.verified is False:
            self._finish(acts, "test_data_mismatch", "done", text + " -- TEST_DATA INTEGRITY CHECK FAILED", **data)
        elif rc == ResultCode.SUCCESS:
            self._finish(acts, "success", "done", text, **data)
        elif rc == ResultCode.CONFIRMED_FAILURE:
            self._finish(acts, "confirmed_failure", "done", text, **data)
        elif rc == ResultCode.UNSUPPORTED_COMMAND:
            self._finish(acts, "unsupported", "done", text, **data)
        elif rc == ResultCode.EXECUTION_FAILED:
            self._finish(acts, "execution_failed", "done", text, **data)
        else:  # a result code the ICD does not define: we cannot tell what happened, so block (never guess)
            self._notify(acts, "done", text, outcome="unknown_result", **data)
            self._to_uncertain(acts, f"DONE with undefined result code {rc:02X}")

    # ---- TM
    def _on_tm(self, pkt, acts) -> None:
        if pkt.msg_id != 0xFF:
            return self._unexpected(pkt, acts, "TM with MSG_ID != FF")
        hk = M.decode_housekeeping(pkt.payload)
        self.counters.housekeeping += 1
        acts.append(Notify("housekeeping", "TM " + M.format_housekeeping(hk), {"record": hk, "msg_id": 0xFF}))

    # ------------------------------------------------------------------ timers
    def tick(self, now: float) -> List[Action]:
        acts: List[Action] = []
        if self.state is State.RECOVER:
            return self.start(now)
        t = self.txn
        if t is None or self.state is State.IDLE or self.state in BLOCKING:
            return acts
        tm = self.timing
        if now - t.started_at >= tm.GIVE_UP:
            self.counters.timeouts += 1
            self._to_uncertain(acts, f"{tm.GIVE_UP:g} s without resolution")
            return acts
        if t.deadline is None or now < t.deadline:
            return acts
        st = self.state
        if st is State.WAIT_ACK_STORED:
            self.counters.timeouts += 1
            if t.attempts < tm.MAX_ATTEMPTS:
                self._notify(acts, "timeout", f"no ACK_STORED for id={t.msg_id:02X}: resending identical packet "
                             f"(attempt {t.attempts + 1}/{tm.MAX_ATTEMPTS})")
                self._send_tc(now, acts, "resend")
            else:
                self._begin_result_phase(now, acts, f"no ACK_STORED after {t.attempts} attempts")
        elif st is State.WAIT_RETRY:
            if t.attempts < tm.MAX_ATTEMPTS:
                self._send_tc(now, acts, "resend")
            else:
                self._begin_result_phase(now, acts, "busy wait over, attempts used up")
        elif st is State.WAIT_DONE:
            self.counters.timeouts += 1
            self._begin_result_phase(now, acts, f"no DONE within {tm.DONE:g} s")
        elif st is State.WAIT_RESULT_REPLY:
            self.counters.timeouts += 1
            if t.rr_unanswered >= tm.MAX_RESULT_REQS:
                self._to_uncertain(acts, f"{t.rr_unanswered} RESULT_REQ without any answer")
            else:
                self._send_result_req(now, acts)
        return acts

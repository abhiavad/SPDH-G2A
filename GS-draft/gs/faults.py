"""AE4901 ground station: selectable, deterministic fault injection on the PC <-> STM32 link.

ICD rule: single/double-bit *application* faults are made AFTER Hamming encoding and BEFORE the bytes
are handed to the UART API, so the physical UART still produces normal parity and the application
decoder on the STM32 (and our own gs.codec) is genuinely exercised.

Usage (link layer):
    inj = FaultInjector(seed=1)
    inj.arm(FaultKind.SINGLE_BIT, ptype=PacketType.TC, msg_id=1, attempts=1, codeword=0, bit=0)
    res = inj.apply_tx(encode_packet(1, 1, b"\\x03\\x00\\x01"), now)   # TxResult
    for frame in res.frames: uart.write(frame)
    ...
    rr = inj.apply_rx_event(event)                                   # RxResult
    if rr.deliver: engine.on_rx(event)

Everything random uses one seeded random.Random, so the same seed + same call sequence = same faults.
Standard library only.
"""
from __future__ import annotations

import random
import time
from dataclasses import dataclass, field
from enum import Enum
from typing import Any, Callable, Dict, Iterable, List, Optional, Tuple, Union

from .codec import (
    EOF,
    MAX_PAYLOAD,
    OVERHEAD,
    SOF,
    EncodedPacket,
    ErrorCode,
    PacketType,
    RxEvent,
    hexs,
)


class FaultKind(str, Enum):
    SINGLE_BIT = "single_bit"
    DOUBLE_BIT = "double_bit"
    BAD_CRC = "bad_crc"
    BAD_FRAMING = "bad_framing"
    LOSE_MESSAGE = "lose_message"
    LOSE_REPLY = "lose_reply"
    DUPLICATE = "duplicate"
    DELAY = "delay"


class FramingMode(str, Enum):
    BAD_EOF = "bad_eof"  # last byte != 03
    BAD_LENGTH = "bad_length"  # LENGTH field disagrees with the real size (default L+1)
    LENGTH_TOO_LARGE = "length_too_large"  # LENGTH > 100 (default 101)
    TRUNCATED = "truncated"  # last n bytes missing (default 3)
    BAD_SOF = "bad_sof"  # first byte != 02
    TRAILING_GARBAGE = "trailing_garbage"  # extra bytes behind EOF (extra)


_BIT_KINDS = (FaultKind.SINGLE_BIT, FaultKind.DOUBLE_BIT, FaultKind.BAD_CRC, FaultKind.BAD_FRAMING)


def _fset(value) -> Optional[frozenset]:
    """None/int/PacketType/iterable -> frozenset[int] or None (= any)."""
    if value is None:
        return None
    if isinstance(value, (int, str)):
        value = [value]
    out = set()
    for v in value:
        if isinstance(v, str):
            v = int(v, 0) if v[:1].isdigit() else int(PacketType[v.upper()])
        out.add(int(v))
    return frozenset(out)


def _tname(ptype: Optional[int]) -> str:
    if ptype is None:
        return "?"
    try:
        return PacketType(ptype).name
    except ValueError:
        return f"0x{ptype:02X}"


def _word(b: bytes, i: int) -> int:
    return (b[2 * i] << 8) | b[2 * i + 1]


@dataclass
class Fault:
    """An armed fault: what to do (kind, params) and when (filter + count + probability)."""

    id: int
    kind: FaultKind
    where: str = "tx"  # "tx": outgoing frame / "rx": incoming reply
    ptype: Optional[frozenset] = None  # packet types it applies to (None = any)
    msg_id: Optional[frozenset] = None
    attempts: Optional[frozenset] = None  # transmission attempt numbers (1 = first); rx: n-th reply seen
    nth: Optional[frozenset] = None  # n-th packet that passed the ptype/msg_id filter (1-based)
    times: Optional[int] = 1  # None = always (unlimited)
    probability: float = 1.0
    params: Dict[str, Any] = field(default_factory=dict)
    fired: int = 0
    matched: int = 0
    enabled: bool = True

    @property
    def exhausted(self) -> bool:
        return self.times is not None and self.fired >= self.times

    def describe(self) -> str:
        def fs(x):
            return "any" if x is None else ",".join(f"{v:02X}" for v in sorted(x))

        mode = ""
        if self.kind == FaultKind.BAD_FRAMING:
            mode = f"/{FramingMode(self.params.get('mode', FramingMode.BAD_EOF)).value}"
        cnt = "always" if self.times is None else f"{self.fired}/{self.times}"
        extra = " ".join(f"{k}={v}" for k, v in self.params.items() if k != "mode")
        return (
            f"#{self.id} {self.kind.value}{mode} [{self.where}] type={fs(self.ptype)} id={fs(self.msg_id)} "
            f"attempt={'any' if self.attempts is None else sorted(self.attempts)} "
            f"nth={'any' if self.nth is None else sorted(self.nth)} fired={cnt} p={self.probability:g}"
            f"{' ' + extra if extra else ''}{'' if self.enabled else ' (disabled)'}"
        )


@dataclass
class FaultRecord:
    """One injection that actually happened."""

    kind: FaultKind
    where: str
    original: bytes  # bytes before this fault
    sent: Optional[bytes]  # bytes after (None = lost)
    text: str
    fault_id: int = 0
    ptype: Optional[int] = None
    msg_id: Optional[int] = None
    attempt: int = 0
    t: Optional[float] = None
    params: Dict[str, Any] = field(default_factory=dict)

    def to_dict(self) -> Dict[str, Any]:
        return {
            "kind": self.kind.value,
            "where": self.where,
            "fault_id": self.fault_id,
            "type": _tname(self.ptype) if self.ptype is not None else None,
            "msg_id": self.msg_id,
            "attempt": self.attempt,
            "original_hex": hexs(self.original),
            "sent_hex": None if self.sent is None else hexs(self.sent),
            "text": self.text,
            "params": {k: (v.value if isinstance(v, Enum) else (hexs(v) if isinstance(v, bytes) else v)) for k, v in self.params.items()},
            "expected": expected_reaction(self)["summary"],
        }


@dataclass
class TxResult:
    frames: List[bytes]  # what to write to the UART (empty = message lost)
    faults: List[FaultRecord]
    original: bytes = b""  # the clean packet
    attempt: int = 1
    delay_s: float = 0.0  # DELAY marker: link layer may hold the frames back this long

    @property
    def lost(self) -> bool:
        return not self.frames


@dataclass
class RxResult:
    deliver: bool
    faults: List[FaultRecord]


# --------------------------------------------------------------------------- expected reaction
def _reply_type(obj) -> Optional[int]:
    pt = getattr(obj, "ptype", None)
    if isinstance(pt, (frozenset, set)):
        return next(iter(pt)) if len(pt) == 1 else None
    return pt


def expected_reaction(fault: Union[Fault, FaultRecord]) -> Dict[str, Any]:
    """What the receiver (STM32 / decoder) and the GS are expected to do. For demo display and test asserts.

    Keys: summary (one line), receiver, gs, error (ErrorCode or None: error the decoder detects),
    nack (int NACK code or None: ICD 3.1 table), corrected_delta (FEC counter change), stored, executed, retry (GS resends same MSG_ID).
    """
    k, p = fault.kind, fault.params
    r: Dict[str, Any] = dict(error=None, nack=None, corrected_delta=0, stored=True, executed=True, retry=False)
    if k == FaultKind.SINGLE_BIT:
        r.update(corrected_delta=1, receiver="Hamming corrects the bit; command accepted normally", gs="no reaction needed; normal ACK_STORED (00), FEC_CORRECTED counter +1")
        r["summary"] = "corrected counter +1, payload decoded unchanged, normal ACK_STORED"
    elif k == FaultKind.DOUBLE_BIT:
        if p.get("same_codeword", True):
            r.update(error=ErrorCode.FEC_UNCORRECTABLE, nack=0x02, stored=False, executed=False, retry=True,
                     receiver="two wrong bits in one codeword: reject, NACK 02, do not store/execute", gs="NACK 02 -> retry same MSG_ID (attempt+1)")
            r["summary"] = "NACK 02 (Hamming uncorrectable), not stored; GS retries same MSG_ID"
        else:
            r.update(corrected_delta=2, receiver="each wrong bit sits in its own codeword: both corrected", gs="no reaction needed; normal ACK_STORED, FEC_CORRECTED counter +2")
            r["summary"] = "corrected counter +2 (bits in different codewords are both fixed), accepted normally"
    elif k == FaultKind.BAD_CRC:
        r.update(error=ErrorCode.CRC_ERROR, nack=0x01, stored=False, executed=False, retry=True,
                 receiver="CRC mismatch after Hamming decode: reject, NACK 01, do not store/execute", gs="NACK 01 -> retry same MSG_ID (attempt+1)")
        r["summary"] = "NACK 01 (CRC error), not stored; GS retries same MSG_ID"
    elif k == FaultKind.BAD_FRAMING:
        mode = FramingMode(p.get("mode", FramingMode.BAD_EOF))
        r.update(error=ErrorCode.INVALID_LENGTH_OR_FRAMING, stored=False, executed=False, retry=True)
        if mode == FramingMode.BAD_SOF:
            r.update(error=None, receiver="no SOF: bytes are skipped as noise, receiver never sees a packet", gs="no reply within 2 s -> resend same MSG_ID")
        elif mode == FramingMode.TRUNCATED:
            r.update(nack=0x09, receiver="partial packet: 2 s without data -> discard (message timeout 09)", gs="no ACK_STORED within 2 s (or NACK 09) -> resend same MSG_ID")
        elif mode == FramingMode.TRAILING_GARBAGE:
            r.update(stored=True, executed=True, retry=False, error=None,
                     receiver="packet itself is valid; extra bytes are noise (a strict decoder given the whole chunk would reject)", gs="normal ACK_STORED expected")
        else:
            r.update(nack=0x04, receiver="LENGTH/EOF check fails: reject (error 04), look for new SOF after 2 s timeout", gs="NACK 04 or silence -> after 2 s resend same MSG_ID")
        r["summary"] = f"framing error ({mode.value}): rejected/ignored, no store; GS timeout (2 s) + resend same MSG_ID" if r["retry"] else f"{mode.value}: packet still valid"
    elif k == FaultKind.LOSE_MESSAGE:
        r.update(stored=False, executed=False, retry=True, receiver="nothing received", gs="no ACK_STORED within 2 s -> resend same MSG_ID (attempt 2, max 4)")
        r["summary"] = "timeout 2 s + resend of the same MSG_ID"
    elif k == FaultKind.LOSE_REPLY:
        rt = _reply_type(fault)
        if rt == PacketType.ACK_STORED:
            r.update(retry=True, receiver="command stored/executed once", gs="ACK timeout 2 s -> resend same packet -> STM32 answers ACK_STORED status 01 (duplicate), no second execution")
            r["summary"] = "timeout + resend of same MSG_ID; STM32 replies ACK_STORED status 01 (duplicate)"
        elif rt == PacketType.DONE:
            r.update(retry=True, receiver="result stored on STM32", gs="no DONE within 5 s -> RESULT_REQ for same MSG_ID -> STM32 returns saved DONE (or NACK 07 busy / 16 unknown)")
            r["summary"] = "5 s without DONE -> RESULT_REQ same MSG_ID"
        elif rt == PacketType.NACK:
            r.update(stored=False, executed=False, retry=True, receiver="rejected the packet", gs="NACK missing -> same as no reply: 2 s timeout, resend same MSG_ID")
            r["summary"] = "lost NACK looks like silence: timeout + resend same MSG_ID"
        else:
            r.update(receiver="reply never reaches the GS state machine", gs="treated like silence; timers decide (2 s ACK / 5 s DONE -> RESULT_REQ)")
            r["summary"] = "reply missing: timeout handling, silence is NOT proof of failure"
    elif k == FaultKind.DUPLICATE:
        r.update(receiver="2nd identical copy: ACK_STORED status 01 (duplicate), not executed again", gs="tolerate the extra ACK_STORED (01)")
        r["summary"] = "STM32 answers the 2nd copy with ACK_STORED status 01; executed once"
    elif k == FaultKind.DELAY:
        r.update(receiver="packet arrives late", gs="if delay > 2 s the GS resends: duplicate path (ACK_STORED 01)")
        r["summary"] = "late delivery; > 2 s triggers a resend"
    else:  # pragma: no cover
        r["summary"] = r["receiver"] = r["gs"] = "?"
    r["text"] = f"{r['summary']} | receiver: {r['receiver']} | GS: {r['gs']}"
    return r


# --------------------------------------------------------------------------- mutations (pure helpers)
def _flip(enc_payload: bytes, idx: int, bit: int) -> bytes:
    b = bytearray(enc_payload)
    w = _word(b, idx) ^ (1 << bit)
    b[2 * idx], b[2 * idx + 1] = w >> 8, w & 0xFF
    return bytes(b)


def _parse_rx_packet(raw: bytes) -> Optional[EncodedPacket]:
    """Split a complete, well-sized incoming packet into an EncodedPacket (payload is a same-length dummy)."""
    if len(raw) < OVERHEAD or raw[0] != SOF:
        return None
    length = int.from_bytes(raw[3:5], "big")
    if length > MAX_PAYLOAD or len(raw) != OVERHEAD + 2 * length:
        return None
    return EncodedPacket(raw[1], raw[2], bytes(length), raw[5 : 5 + 2 * length], int.from_bytes(raw[5 + 2 * length : 7 + 2 * length], "big"))


def _hex_or_name(x: str):
    """'0A' -> 10, '07' -> 7, 'TC' -> 'TC' (a name is resolved later)."""
    try:
        return int(x, 16)
    except ValueError:
        return x


_INT_PARAMS = ("codeword", "codeword2", "bit", "bit2", "mask", "crc", "value")  # numeric options of arm_spec


class FaultInjector:
    """Holds the armed faults, the seeded RNG and the injection history."""

    def __init__(self, seed: Optional[int] = 0, clock: Callable[[], float] = time.monotonic):
        self.seed = seed
        self._rng = random.Random(seed)
        self._clock = clock
        self._faults: List[Fault] = []
        self._next_id = 1
        self._tx_attempts: Dict[Tuple[int, int], int] = {}
        self._rx_seen: Dict[Tuple[int, int], int] = {}
        self.history: List[FaultRecord] = []
        self.last_rx_faults: List[FaultRecord] = []
        self.enabled = True

    # ---- arming / CLI helpers
    def arm(self, kind: Union[FaultKind, str], *, ptype=None, msg_id=None, attempts=None, nth=None, times: Optional[int] = 1,
            probability: float = 1.0, where: Optional[str] = None, **params) -> Fault:
        """Arm a fault. times=None -> always; probability<1 uses the seeded RNG. Extra kwargs are fault params:
        SINGLE_BIT: codeword=None|i, bit=None|0..12;  DOUBLE_BIT: codeword, bit, bit2, same_codeword=True, codeword2;
        BAD_CRC: mask=0x0001 (xor) or crc=value;  BAD_FRAMING: mode=FramingMode, value=optional;  DELAY: seconds."""
        kind = FaultKind(kind)
        if where is None:
            where = "rx" if kind == FaultKind.LOSE_REPLY else "tx"
        if where not in ("tx", "rx"):
            raise ValueError("where must be 'tx' or 'rx'")
        if where == "rx" and kind not in (FaultKind.LOSE_REPLY,) + _BIT_KINDS:
            raise ValueError(f"{kind.value} cannot be armed on rx")
        if kind == FaultKind.LOSE_REPLY and where != "rx":
            raise ValueError("LOSE_REPLY is an rx fault")
        if kind == FaultKind.BAD_FRAMING:
            params["mode"] = FramingMode(params.get("mode", FramingMode.BAD_EOF))
        for key in ("bit", "bit2"):
            if params.get(key) is not None and not 0 <= params[key] <= 15:
                raise ValueError(f"{key} must be 0..15 (0..12 = real codeword bits, 13..15 = unused bits)")
        if (kind == FaultKind.DOUBLE_BIT and params.get("same_codeword", True) and params.get("bit") is not None
                and params.get("bit") == params.get("bit2")):
            raise ValueError("double_bit needs two DIFFERENT bits (bit= and bit2=)")  # else it would only fail at send time
        if not 0.0 <= probability <= 1.0:
            raise ValueError("probability must be 0..1")
        f = Fault(self._next_id, kind, where, _fset(ptype), _fset(msg_id), _fset(attempts), _fset(nth), times, probability, dict(params))
        self._next_id += 1
        self._faults.append(f)
        return f

    def arm_spec(self, spec: str) -> Fault:
        """CLI form: 'single_bit type=TC id=1 attempt=1 codeword=0 bit=0 times=1'. times=always|N, p=0.5, where=rx, mode=bad_eof.
        id= and type= are HEX like everywhere else on screen (id=0A); attempt=, nth=, codeword=, bit= are decimal."""
        parts = spec.split()
        if not parts:
            raise ValueError("empty fault spec")
        kw: Dict[str, Any] = {}
        alias = {"type": "ptype", "id": "msg_id", "attempt": "attempts", "p": "probability", "prob": "probability", "seconds": "seconds"}
        for tok in parts[1:]:
            if "=" not in tok:
                raise ValueError(f"bad token {tok!r}")
            k, v = tok.split("=", 1)
            k = alias.get(k, k)
            if k in ("ptype", "msg_id"):  # HEX, exactly as the console prints them: id=0A, type=07; type=TC also works
                kw[k] = [_hex_or_name(x) for x in v.split(",")]
            elif k in ("attempts", "nth"):  # decimal: attempt=2 means the second send
                kw[k] = [int(x, 10) for x in v.split(",")]
            elif k == "times":
                kw[k] = None if v.lower() in ("always", "inf", "none") else int(v)
            elif k in ("probability", "seconds"):
                kw[k] = float(v)
            elif k == "same_codeword":
                kw[k] = v.lower() in ("1", "true", "yes", "y")
            elif k in ("where", "mode"):
                kw[k] = v
            elif k in _INT_PARAMS:
                kw[k] = int(v, 0)  # decimal, or 0x.. hex
            else:  # a typo such as "ids=1" must not silently turn into "hit every packet"
                raise ValueError(f"unknown fault option {k!r}; known: type id attempt nth times p where mode seconds same_codeword "
                                 + " ".join(sorted(_INT_PARAMS)))
        return self.arm(parts[0], **kw)

    def disarm(self, fault_id: int) -> bool:
        n = len(self._faults)
        self._faults = [f for f in self._faults if f.id != fault_id]
        return len(self._faults) != n

    def clear(self) -> None:
        self._faults.clear()

    def list(self) -> List[Fault]:
        return list(self._faults)

    def describe(self) -> str:
        return "\n".join(f.describe() for f in self._faults) or "(no faults armed)"

    def reset_counters(self) -> None:
        """Forget attempt counters (start of a new test scenario). Armed faults keep their fired counts."""
        self._tx_attempts.clear()
        self._rx_seen.clear()

    def reseed(self, seed: Optional[int]) -> None:
        self.seed = seed
        self._rng = random.Random(seed)

    # ---- matching
    def _match(self, f: Fault, where: str, ptype: int, msg_id: int, attempt: int) -> bool:
        if not f.enabled or f.where != where or f.exhausted:
            return False
        if f.ptype is not None and ptype not in f.ptype:
            return False
        if f.msg_id is not None and msg_id not in f.msg_id:
            return False
        f.matched += 1
        if f.nth is not None and f.matched not in f.nth:
            return False
        if f.attempts is not None and attempt not in f.attempts:
            return False
        if f.probability < 1.0 and self._rng.random() >= f.probability:
            return False
        return True

    def _rec(self, f: Fault, where, before, after, text, ptype, msg_id, attempt, now, params=None) -> FaultRecord:
        rec = FaultRecord(f.kind, where, before, after, text, f.id, ptype, msg_id, attempt, now, params if params is not None else dict(f.params))
        self.history.append(rec)
        return rec

    # ---- TX path
    def apply_tx(self, enc: EncodedPacket, now: Optional[float] = None, attempt: Optional[int] = None) -> TxResult:
        now = self._clock() if now is None else now
        key = (enc.ptype, enc.msg_id)
        if attempt is None:
            attempt = self._tx_attempts.get(key, 0) + 1
        self._tx_attempts[key] = attempt
        clean = enc.to_bytes()
        n = len(enc.payload)
        fired: List[Fault] = []
        for f in self._faults:
            if f.where != "tx":
                continue
            if f.kind in (FaultKind.SINGLE_BIT, FaultKind.DOUBLE_BIT) and (n == 0 or (f.kind == FaultKind.DOUBLE_BIT and not f.params.get("same_codeword", True) and n < 2)):
                continue  # nothing (or too little) to corrupt: not applicable, does not consume the fault
            if self._match(f, "tx", enc.ptype, enc.msg_id, attempt):
                f.fired += 1
                fired.append(f)
        records: List[FaultRecord] = []
        cur = enc
        # stage 1: Hamming-payload / CRC faults on the EncodedPacket (after encoding)
        for f in (x for x in fired if x.kind in (FaultKind.SINGLE_BIT, FaultKind.DOUBLE_BIT, FaultKind.BAD_CRC)):
            before = cur.to_bytes()
            cur, text, actual = self._mutate_enc(f, cur)
            records.append(self._rec(f, "tx", before, cur.to_bytes(), f"{f.kind.name} {_tname(enc.ptype)} id={enc.msg_id:02X} attempt {attempt}: {text}", enc.ptype, enc.msg_id, attempt, now, actual))
        data = cur.to_bytes()
        # stage 2: framing faults on the byte string
        for f in (x for x in fired if x.kind == FaultKind.BAD_FRAMING):
            before = data
            data, text, actual = self._mutate_framing(f, data)
            records.append(self._rec(f, "tx", before, data, f"BAD_FRAMING {_tname(enc.ptype)} id={enc.msg_id:02X} attempt {attempt}: {text}", enc.ptype, enc.msg_id, attempt, now, actual))
        # stage 3: delivery faults
        frames = [data]
        delay = 0.0
        for f in (x for x in fired if x.kind in (FaultKind.LOSE_MESSAGE, FaultKind.DUPLICATE, FaultKind.DELAY)):
            tag = f"{_tname(enc.ptype)} id={enc.msg_id:02X} attempt {attempt}"
            if f.kind == FaultKind.LOSE_MESSAGE:
                frames = []
                records.append(self._rec(f, "tx", data, None, f"LOSE_MESSAGE {tag}: frame not sent", enc.ptype, enc.msg_id, attempt, now))
            elif f.kind == FaultKind.DUPLICATE:
                if frames:
                    frames = frames + [frames[0]]
                records.append(self._rec(f, "tx", data, data, f"DUPLICATE {tag}: frame sent twice", enc.ptype, enc.msg_id, attempt, now))
            else:
                delay = float(f.params.get("seconds", 2.5))
                records.append(self._rec(f, "tx", data, data, f"DELAY {tag}: hold back {delay:g} s", enc.ptype, enc.msg_id, attempt, now, {"seconds": delay}))
        return TxResult(frames, records, clean, attempt, delay)

    def _mutate_enc(self, f: Fault, enc: EncodedPacket):
        n = len(enc.payload)
        p = f.params
        if f.kind == FaultKind.BAD_CRC:
            crc = p["crc"] & 0xFFFF if p.get("crc") is not None else enc.crc ^ (p.get("mask", 0x0001) & 0xFFFF)
            return enc.replace(crc=crc), f"CRC {enc.crc:04X} -> {crc:04X}", {"crc_before": enc.crc, "crc_after": crc}
        idx = p.get("codeword")
        idx = self._rng.randrange(n) if idx is None else (idx + n if idx < 0 else idx) % n  # out of range wraps
        bit = p.get("bit")
        bit = self._rng.randrange(13) if bit is None else bit
        ep = enc.enc_payload
        w0 = _word(ep, idx)
        if f.kind == FaultKind.SINGLE_BIT:
            ep = _flip(ep, idx, bit)
            return enc.replace(enc_payload=ep), f"codeword {idx} bit {bit}: {w0:04X} -> {_word(ep, idx):04X}", {"codeword": idx, "bit": bit}
        # DOUBLE_BIT
        same = p.get("same_codeword", True)
        if same:
            bit2 = p.get("bit2")
            if bit2 is None:
                bit2 = self._rng.choice([b for b in range(13) if b != bit])
            if bit2 == bit:
                raise ValueError("DOUBLE_BIT needs two different bits")
            ep = _flip(_flip(ep, idx, bit), idx, bit2)
            return (enc.replace(enc_payload=ep), f"codeword {idx} bits {bit}+{bit2}: {w0:04X} -> {_word(ep, idx):04X}",
                    {"codeword": idx, "bit": bit, "bit2": bit2, "same_codeword": True})
        idx2 = p.get("codeword2")
        idx2 = self._rng.choice([i for i in range(n) if i != idx]) if idx2 is None else idx2 % n
        if idx2 == idx:
            idx2 = (idx + 1) % n
        bit2 = p.get("bit2")
        bit2 = self._rng.randrange(13) if bit2 is None else bit2
        w1 = _word(ep, idx2)
        ep = _flip(_flip(ep, idx, bit), idx2, bit2)
        return (enc.replace(enc_payload=ep),
                f"codeword {idx} bit {bit}: {w0:04X} -> {_word(ep, idx):04X}; codeword {idx2} bit {bit2}: {w1:04X} -> {_word(ep, idx2):04X} (different codewords: both correctable)",
                {"codeword": idx, "bit": bit, "codeword2": idx2, "bit2": bit2, "same_codeword": False})

    def _mutate_framing(self, f: Fault, data: bytes):
        mode = FramingMode(f.params.get("mode", FramingMode.BAD_EOF))
        v = f.params.get("value")
        b = bytearray(data)
        actual: Dict[str, Any] = {"mode": mode}
        if mode == FramingMode.BAD_EOF:
            new = 0x04 if v is None else v & 0xFF
            if new == EOF:
                new = 0x04
            b[-1] = new
            text = f"EOF {data[-1]:02X} -> {new:02X}"
        elif mode == FramingMode.BAD_LENGTH:
            length = int.from_bytes(b[3:5], "big")
            new = (length + 1 if length < MAX_PAYLOAD else length - 1) if v is None else v
            b[3:5] = (new & 0xFFFF).to_bytes(2, "big")
            text = f"LENGTH {length} -> {new}"
        elif mode == FramingMode.LENGTH_TOO_LARGE:
            new = MAX_PAYLOAD + 1 if v is None else v
            b[3:5] = (new & 0xFFFF).to_bytes(2, "big")
            text = f"LENGTH -> {new} (> {MAX_PAYLOAD})"
        elif mode == FramingMode.TRUNCATED:
            cut = min(3 if v is None else v, len(b) - 1)
            del b[len(b) - cut :]
            text = f"last {cut} byte(s) missing ({len(data)} -> {len(b)} bytes)"
        elif mode == FramingMode.BAD_SOF:
            new = 0x00 if v is None else v & 0xFF
            if new == SOF:
                new = 0x00
            b[0] = new
            text = f"SOF 02 -> {new:02X}"
        else:  # TRAILING_GARBAGE
            extra = b"\xAA\x55" if v is None else (bytes(v) if isinstance(v, (bytes, bytearray)) else bytes([v & 0xFF]))
            b += extra
            text = f"{len(extra)} extra byte(s) appended"
        return bytes(b), text, actual

    # ---- RX path
    def apply_rx_event(self, event: RxEvent, now: Optional[float] = None) -> RxResult:
        """Drop a parsed reply (LOSE_REPLY). Rejected/error events pass through (nothing to lose)."""
        now = self._clock() if now is None else now
        if not self.enabled or event.packet is None:
            return RxResult(True, [])
        pk = event.packet
        key = (pk.ptype, pk.msg_id)
        seen = self._rx_seen.get(key, 0) + 1
        self._rx_seen[key] = seen
        records: List[FaultRecord] = []
        deliver = True
        for f in self._faults:
            if f.kind == FaultKind.LOSE_REPLY and self._match(f, "rx", pk.ptype, pk.msg_id, seen):
                f.fired += 1
                deliver = False
                records.append(self._rec(f, "rx", event.raw, None, f"LOSE_REPLY {pk.type_name} id={pk.msg_id:02X} (#{seen}): reply dropped before the state machine", pk.ptype, pk.msg_id, seen, now))
        return RxResult(deliver, records)

    def apply_rx_bytes(self, raw: bytes, now: Optional[float] = None) -> bytes:
        """Optional bit flips on incoming bytes (tests the GS receiver). Works on a chunk that is exactly one packet;
        other chunks pass unchanged. Records are in self.last_rx_faults (and history)."""
        now = self._clock() if now is None else now
        self.last_rx_faults = []
        raw = bytes(raw)
        enc = _parse_rx_packet(raw) if self.enabled else None
        if enc is None:
            return raw
        key = (enc.ptype, enc.msg_id)
        seen = self._rx_seen.get(("b",) + key, 0) + 1  # type: ignore[arg-type]
        self._rx_seen[("b",) + key] = seen  # type: ignore[index]
        n = len(enc.payload)
        data = raw
        for f in self._faults:
            if f.where != "rx" or f.kind not in _BIT_KINDS:
                continue
            if f.kind in (FaultKind.SINGLE_BIT, FaultKind.DOUBLE_BIT) and (n == 0 or (f.kind == FaultKind.DOUBLE_BIT and not f.params.get("same_codeword", True) and n < 2)):
                continue
            if not self._match(f, "rx", enc.ptype, enc.msg_id, seen):
                continue
            f.fired += 1
            before = data
            if f.kind == FaultKind.BAD_FRAMING:
                data, text, actual = self._mutate_framing(f, data)
            else:
                cur = _parse_rx_packet(data) or enc
                cur, text, actual = self._mutate_enc(f, cur)
                data = cur.to_bytes()
            self.last_rx_faults.append(self._rec(f, "rx", before, data, f"{f.kind.name} on incoming {_tname(enc.ptype)} id={enc.msg_id:02X}: {text}", enc.ptype, enc.msg_id, seen, now, actual))
        return data

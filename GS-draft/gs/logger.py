"""AE4901 ground station: JSONL event logger, console formatter and CSV export (standard library only).

One JSON object per line, flushed after every line, thread-safe. Session files:
    <log_dir>/YYYYMMDD_HHMMSS_session.jsonl     (log_dir and the clocks are injectable for tests)

Record fields: ts (ISO-8601), t_mono, dir (TX/RX/INFO), kind, type, msg_id, original_hex (decoded payload sent),
encoded_hex (packet as produced by the codec), sent_hex (bytes actually written, after faults; null = lost),
received_hex (raw bytes received), decoded (text), corrected, error, error_code, faults (list), state, notes.
"""
from __future__ import annotations

import csv
import datetime as _dt
import json
import os
import threading
import time
from typing import Any, Callable, Dict, Iterable, List, Optional, Union

from .codec import ErrorCode, PacketType, hexs

FIELDS = [
    "ts", "t_mono", "dir", "kind", "type", "msg_id", "original_hex", "encoded_hex", "sent_hex",
    "received_hex", "decoded", "corrected", "error", "error_code", "faults", "state", "notes",
]
DIRECTIONS = ("TX", "RX", "INFO")

BytesLike = Union[bytes, bytearray, str, None]


def _hex(value: BytesLike) -> Optional[str]:
    """bytes -> '02 01 ..'; str is assumed to be hex already and is normalised; None stays None."""
    if value is None:
        return None
    if isinstance(value, str):
        return hexs(bytes.fromhex(value.replace(",", " "))) if value.strip() else ""
    return hexs(bytes(value))


def _type_name(ptype) -> Optional[str]:
    if ptype is None:
        return None
    if isinstance(ptype, str):
        return ptype
    try:
        return PacketType(int(ptype)).name
    except ValueError:
        return f"0x{int(ptype):02X}"


def _error(err):
    if err is None:
        return None, None
    if isinstance(err, str):
        return err, None
    try:
        e = ErrorCode(int(err))
        return e.name, int(e)
    except ValueError:
        return f"0x{int(err):02X}", int(err)


def _fault_dicts(faults) -> List[Dict[str, Any]]:
    out = []
    for f in faults or []:
        out.append(f.to_dict() if hasattr(f, "to_dict") else (dict(f) if isinstance(f, dict) else {"text": str(f)}))
    return out


class EventLogger:
    """Append-only JSONL session log."""

    def __init__(
        self,
        log_dir: str = "logs",
        clock: Optional[Callable[[], _dt.datetime]] = None,
        monotonic: Callable[[], float] = time.monotonic,
        suffix: str = "session",
        echo: Optional[Callable[[str], None]] = None,
    ):
        self._clock = clock or (lambda: _dt.datetime.now().astimezone())
        self._mono = monotonic
        self._lock = threading.Lock()
        self.echo = echo  # e.g. print: called with format_event(record) for every record
        os.makedirs(log_dir, exist_ok=True)
        stamp = self._clock().strftime("%Y%m%d_%H%M%S")
        suffix = "".join(c if (c.isalnum() or c in "-_") else "_" for c in suffix)  # no / : \\ in file names
        n = 1
        while True:  # mode "x" = create, fail if it exists: two sessions in the same second get _2, _3 ...
            path = os.path.join(log_dir, f"{stamp}_{suffix}.jsonl" if n == 1 else f"{stamp}_{suffix}_{n}.jsonl")
            try:
                self._fh = open(path, "x", encoding="utf-8", newline="\n")
                break
            except FileExistsError:
                n += 1
        self.path = path
        self.count = 0

    # ---- core
    def log(
        self,
        direction: str,
        kind: str,
        *,
        ptype=None,
        msg_id: Optional[int] = None,
        original: BytesLike = None,
        encoded: BytesLike = None,
        sent: BytesLike = None,
        received: BytesLike = None,
        decoded: Optional[str] = None,
        corrected: Optional[int] = None,
        error=None,
        faults=None,
        state: Optional[str] = None,
        notes: Optional[str] = None,
        **extra: Any,
    ) -> Dict[str, Any]:
        direction = direction.upper()
        if direction not in DIRECTIONS:
            raise ValueError(f"direction must be one of {DIRECTIONS}")
        err_name, err_code = _error(error)
        rec: Dict[str, Any] = {
            "ts": self._clock().isoformat(timespec="milliseconds"),
            "t_mono": round(self._mono(), 6),
            "dir": direction,
            "kind": kind,
            "type": _type_name(ptype),
            "msg_id": None if msg_id is None else int(msg_id),
            "original_hex": _hex(original),
            "encoded_hex": _hex(encoded),
            "sent_hex": _hex(sent),
            "received_hex": _hex(received),
            "decoded": decoded,
            "corrected": corrected,
            "error": err_name,
            "error_code": err_code,
            "faults": _fault_dicts(faults),
            "state": state,
            "notes": notes,
        }
        rec.update(extra)
        line = json.dumps(rec, ensure_ascii=False, separators=(",", ":"))
        with self._lock:
            self._fh.write(line + "\n")
            self._fh.flush()
            self.count += 1
        if self.echo:
            self.echo(format_event(rec))
        return rec

    # ---- conveniences used by the link layer / engine
    def log_tx(self, enc, result=None, kind: str = "send", state: Optional[str] = None, notes: Optional[str] = None, **extra) -> Dict[str, Any]:
        """enc: gs.codec.EncodedPacket; result: gs.faults.TxResult (optional). sent_hex = frames written (joined)."""
        sent: BytesLike = enc.to_bytes() if result is None else (b"".join(result.frames) if result.frames else None)
        faults = [] if result is None else result.faults
        try:
            text = bytes(enc.payload).decode("ascii") if enc.ptype == PacketType.TEST_DATA else None
        except UnicodeDecodeError:
            text = None
        return self.log("TX", kind, ptype=enc.ptype, msg_id=enc.msg_id, original=enc.payload, encoded=enc.to_bytes(), sent=sent,
                        decoded=text, faults=faults, state=state, notes=notes, **extra)

    def log_rx(self, event, kind: Optional[str] = None, decoded: Optional[str] = None, state: Optional[str] = None,
               notes: Optional[str] = None, faults=None, **extra) -> Dict[str, Any]:
        """event: gs.codec.RxEvent (valid packet or rejected one)."""
        pk = event.packet
        if pk is not None:
            return self.log("RX", kind or "reply", ptype=pk.ptype, msg_id=pk.msg_id, original=pk.payload, received=event.raw,
                            decoded=decoded, corrected=pk.corrected, faults=faults, state=state, notes=notes, **extra)
        return self.log("RX", kind or "rx_error", received=event.raw, error=event.error, decoded=decoded,
                        state=state, notes=notes or event.detail or None, faults=faults, **extra)

    def info(self, text: str, state: Optional[str] = None, **extra) -> Dict[str, Any]:
        return self.log("INFO", "info", state=state, notes=text, **extra)

    def close(self) -> None:
        with self._lock:
            if not self._fh.closed:
                self._fh.close()

    def __enter__(self) -> "EventLogger":
        return self

    def __exit__(self, *exc) -> None:
        self.close()


# --------------------------------------------------------------------------- reading / formatting / export
def read_jsonl(path: str) -> List[Dict[str, Any]]:
    out = []
    with open(path, "r", encoding="utf-8") as fh:
        for line in fh:
            line = line.strip()
            if line:
                out.append(json.loads(line))
    return out


def _short(h: Optional[str], max_bytes: Optional[int]) -> str:
    if h is None:
        return ""
    parts = h.split()
    if max_bytes and len(parts) > max_bytes:
        return " ".join(parts[:max_bytes]) + f" ...(+{len(parts) - max_bytes} B)"
    return h


def format_event(rec: Dict[str, Any], max_hex_bytes: Optional[int] = 40) -> str:
    """One readable console line, hex grouped like the ICD: '14:15:00.123 TX  TC id=01 | enc 02 01 01 .. | ...'."""
    ts = str(rec.get("ts", ""))
    clock = ts[11:23] if len(ts) >= 23 else ts
    mid = rec.get("msg_id")
    head = f"{clock} {rec.get('dir', '?'):<4}{rec.get('kind', '')}"
    if rec.get("type"):
        head += f" {rec['type']}"
    if mid is not None:
        head += f" id={int(mid):02X}"
    parts = [head]
    if rec.get("original_hex"):
        parts.append("orig " + _short(rec["original_hex"], max_hex_bytes))
    enc, sent = rec.get("encoded_hex"), rec.get("sent_hex")
    if enc and sent == enc:
        parts.append("enc/sent " + _short(enc, max_hex_bytes))
    else:
        if enc:
            parts.append("enc " + _short(enc, max_hex_bytes))
        if rec.get("dir") == "TX" and "sent_hex" in rec and sent is None:
            parts.append("sent LOST")
        elif sent:
            parts.append("sent " + _short(sent, max_hex_bytes))
    if rec.get("received_hex"):
        parts.append("rx " + _short(rec["received_hex"], max_hex_bytes))
    if rec.get("decoded"):
        parts.append(f"text={rec['decoded']!r}")
    if rec.get("corrected"):
        parts.append(f"corrected={rec['corrected']}")
    if rec.get("error"):
        code = rec.get("error_code")
        parts.append(f"error={rec['error']}" + (f"({code:02X})" if code is not None else ""))
    for f in rec.get("faults") or []:
        parts.append("FAULT[" + str(f.get("text", f.get("kind", "?"))) + "]")
    if rec.get("state"):
        parts.append(f"state={rec['state']}")
    if rec.get("notes"):
        parts.append(str(rec["notes"]))
    return " | ".join(parts)


def _cell(value: Any) -> str:
    if value is None:
        return ""
    if isinstance(value, (list, dict)):
        if isinstance(value, list):
            return "; ".join(str(v.get("text", v.get("kind", v))) if isinstance(v, dict) else str(v) for v in value)
        return json.dumps(value, ensure_ascii=False)
    return str(value)


def export_csv(jsonl_path: str, csv_path: Optional[str] = None, extra_fields: Iterable[str] = ()) -> str:
    """Convert a JSONL session to CSV (columns = FIELDS + any extra keys seen). Returns the CSV path."""
    records = read_jsonl(jsonl_path)
    if csv_path is None:
        csv_path = os.path.splitext(jsonl_path)[0] + ".csv"
    cols = list(FIELDS) + [c for c in extra_fields if c not in FIELDS]
    for r in records:
        for k in r:
            if k not in cols:
                cols.append(k)
    with open(csv_path, "w", newline="", encoding="utf-8-sig") as fh:  # -sig: Excel shows umlauts etc. correctly
        w = csv.writer(fh)
        w.writerow(cols)
        for r in records:
            w.writerow([_cell(r.get(c)) for c in cols])
    return csv_path

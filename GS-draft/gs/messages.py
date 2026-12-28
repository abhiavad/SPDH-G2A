"""AE4901 ground station: ICD payload builders and decoders (pure functions, no I/O).

Covers command payloads, TEST_DATA validation, DONE / ACK_STORED / NACK / housekeeping decoding
and a one-line human readable formatter for every received packet.
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field
from typing import Any, Dict, List, Optional, Tuple, Union

from .codec import (
    Command,
    DecodedPacket,
    ErrorCode,
    PacketType,
    ResultCode,
    crc16_ccitt_false,
    hexs,
)


class MessageError(ValueError):
    """A payload cannot be built or decoded."""


# --------------------------------------------------------------------------- names
def error_name(code: int) -> str:
    try:
        return ErrorCode(code).name
    except ValueError:
        return f"UNKNOWN_0x{code:02X}"


def result_name(code: int) -> str:
    try:
        return ResultCode(code).name
    except ValueError:
        return f"UNKNOWN_0x{code:02X}"


def command_name(cmd: int) -> str:
    if cmd == 0:
        return "TEST_DATA"
    try:
        return Command(cmd).name
    except ValueError:
        return f"CMD_0x{cmd:02X}"


# --------------------------------------------------------------------------- command builders
_PARAM_COUNT = {
    Command.PING: 0,
    Command.GET_STATUS: 0,
    Command.SET_OUTPUT: 2,
    Command.GET_OUTPUT: 1,
    Command.GET_FAULT_COUNTERS: 0,
}


def parse_command(kind: Union[str, int, Command]) -> Command:
    if isinstance(kind, Command):
        return kind
    if isinstance(kind, int):
        try:
            return Command(kind)
        except ValueError:
            raise MessageError(f"unknown command 0x{kind:02X}") from None
    try:
        return Command[str(kind).strip().upper()]
    except KeyError:
        raise MessageError(f"unknown command {kind!r}") from None


def build_command(kind: Union[str, int, Command], *params: int) -> bytes:
    """CMD byte followed by single-byte parameters (0..255)."""
    cmd = parse_command(kind)
    if len(params) != _PARAM_COUNT[cmd]:
        raise MessageError(f"{cmd.name} takes {_PARAM_COUNT[cmd]} parameter(s), got {len(params)}")
    for p in params:
        if not isinstance(p, int) or isinstance(p, bool) or not 0 <= p <= 255:
            raise MessageError(f"parameter {p!r} must be an integer 0..255")
    return bytes([int(cmd), *params])


def cmd_ping() -> bytes:
    return build_command(Command.PING)


def cmd_get_status() -> bytes:
    return build_command(Command.GET_STATUS)


def cmd_set_output(output_id: int, state: int) -> bytes:
    return build_command(Command.SET_OUTPUT, output_id, state)


def cmd_get_output(output_id: int) -> bytes:
    return build_command(Command.GET_OUTPUT, output_id)


def cmd_get_fault_counters() -> bytes:
    return build_command(Command.GET_FAULT_COUNTERS)


_TEXT_RE = re.compile(r"[A-Za-z0-9]{1,100}")


def validate_test_data(text: Union[str, bytes]) -> bytes:
    """TEST_DATA text: 1..100 characters A-Z a-z 0-9. Returns the ASCII bytes; raises ValueError."""
    if isinstance(text, (bytes, bytearray)):
        try:
            text = bytes(text).decode("ascii")
        except UnicodeDecodeError:
            raise MessageError("TEST_DATA must be ASCII") from None
    if not isinstance(text, str):
        raise MessageError("TEST_DATA must be text")
    if not _TEXT_RE.fullmatch(text):
        raise MessageError("TEST_DATA must be 1..100 characters from A-Z a-z 0-9")
    return text.encode("ascii")


def test_data_crc(text: Union[str, bytes]) -> int:
    """CRC-16 of the text alone (what the DONE of a TEST_DATA carries)."""
    return crc16_ccitt_false(validate_test_data(text))


# --------------------------------------------------------------------------- NACK / ACK
NACK_RETRY = "retry"  # retry immediately (same ID)
NACK_WAIT = "wait_retry"  # busy: wait, then retry
NACK_OPERATOR = "operator"  # only on operator go-ahead
NACK_NO_RETRY = "no_retry"  # reconcile first
NACK_REFUSED = "refused"  # command content refused by the STM32 (ICD silent; see decisions)

_NACK_POLICY = {
    0x01: NACK_RETRY,
    0x02: NACK_RETRY,
    0x03: NACK_RETRY,
    0x04: NACK_RETRY,  # framing/length damaged in transit: assumed transient (ICD silent)
    0x09: NACK_RETRY,
    0x0B: NACK_RETRY,
    0x07: NACK_WAIT,
    0x12: NACK_OPERATOR,
    0x13: NACK_NO_RETRY,
    0x16: NACK_NO_RETRY,
    0x05: NACK_REFUSED,
    0x06: NACK_REFUSED,
    0x0A: NACK_REFUSED,
    0x0F: NACK_REFUSED,
    0x15: NACK_REFUSED,
}


def nack_policy(code: int) -> str:
    return _NACK_POLICY.get(code, NACK_NO_RETRY)


def decode_nack(payload: bytes) -> Tuple[int, str]:
    if len(payload) != 1:
        raise MessageError(f"NACK payload must be 1 byte, got {len(payload)}")
    return payload[0], error_name(payload[0])


def decode_ack_stored(payload: bytes) -> Tuple[int, str]:
    """(status, text). 00 newly stored, 01 identical duplicate."""
    if len(payload) != 1:
        raise MessageError(f"ACK_STORED payload must be 1 byte, got {len(payload)}")
    status = payload[0]
    if status not in (0, 1):
        raise MessageError(f"unknown ACK_STORED status 0x{status:02X}")
    return status, "newly stored" if status == 0 else "duplicate"


# --------------------------------------------------------------------------- DONE
@dataclass
class DoneInfo:
    result_code: int
    cmd: int
    data: bytes
    fields: Dict[str, Any] = field(default_factory=dict)
    error_code: Optional[int] = None
    verified: Optional[bool] = None  # TEST_DATA: length+CRC match what the GS sent (None: not checked)
    warnings: List[str] = field(default_factory=list)
    summary: str = ""

    @property
    def ok(self) -> bool:
        return self.result_code == ResultCode.SUCCESS

    @property
    def cmd_name(self) -> str:
        return command_name(self.cmd)

    @property
    def result_name(self) -> str:
        return result_name(self.result_code)


def _u16(b: bytes) -> int:
    return int.from_bytes(b, "big")


def decode_done(payload: bytes, sent_text: Union[str, bytes, None] = None) -> DoneInfo:
    """Decode a DONE payload: RESULT_CODE, CMD, then result data (success) or one error code (failure).

    For TEST_DATA (CMD 00) pass `sent_text` to verify length and CRC-16 of the text.
    """
    if len(payload) < 2:
        raise MessageError(f"DONE payload needs at least 2 bytes, got {len(payload)}")
    rc, cmd, data = payload[0], payload[1], bytes(payload[2:])
    info = DoneInfo(rc, cmd, data)
    name = command_name(cmd)

    if rc != ResultCode.SUCCESS:
        if data:
            info.error_code = data[0]
            info.fields["error"] = f"{data[0]:02X} {error_name(data[0])}"
            if len(data) > 1:
                info.warnings.append(f"{len(data) - 1} extra byte(s) after error code")
        else:
            info.warnings.append("failure DONE without error code")
        err = f", error {info.fields['error']}" if info.error_code is not None else ""
        info.summary = f"{result_name(rc)} {name}{err}"
        return info

    def need(n: int) -> bool:
        if len(data) != n:
            info.warnings.append(f"result data {len(data)} bytes, expected {n}")
            info.fields["raw"] = hexs(data)
            return False
        return True

    text = ""
    if cmd == 0:  # TEST_DATA
        if need(4):
            length, crc = _u16(data[0:2]), _u16(data[2:4])
            info.fields.update(length=length, crc=crc)
            if sent_text is not None:
                raw = validate_test_data(sent_text) if not isinstance(sent_text, bytes) else sent_text
                info.fields["expected_length"] = len(raw)
                info.fields["expected_crc"] = crc16_ccitt_false(raw)
                info.verified = length == len(raw) and crc == info.fields["expected_crc"]
            text = f"length {length}, CRC {crc:04X}"
            if info.verified is True:
                text += " (verified)"
            elif info.verified is False:
                text += f" (MISMATCH: sent length {len(raw)}, CRC {info.fields['expected_crc']:04X})"
        elif sent_text is not None:
            info.verified = False
    elif cmd == Command.PING:
        need(0)
        text = "pong"
    elif cmd == Command.GET_STATUS:
        if need(6):
            health, flags, uptime, buf = data[0], data[1], _u16(data[2:4]), _u16(data[4:6])
            info.fields.update(health=health, flags=flags, uptime_s=uptime, buffer_occupancy=buf)
            text = f"health {health:02X}, flags {flags:02X}, uptime {uptime} s, {buf} pending"
    elif cmd in (Command.SET_OUTPUT, Command.GET_OUTPUT):
        if need(2):
            info.fields.update(output_id=data[0], state=data[1])
            text = f"output {data[0]} = {'ON' if data[1] else 'OFF'}"
    elif cmd == Command.GET_FAULT_COUNTERS:
        if need(20):
            keys = ("resets", "resends", "faulty_messages", "fec_corrected", "storage_errors")
            for i, k in enumerate(keys):
                info.fields[k] = int.from_bytes(data[4 * i : 4 * i + 4], "big")
            text = ", ".join(f"{k} {info.fields[k]}" for k in keys)
    else:
        info.fields["raw"] = hexs(data)
        text = f"data {hexs(data)}" if data else ""
    info.summary = f"{result_name(rc)} {name}" + (f": {text}" if text else "")
    if info.warnings:
        info.summary += " [" + "; ".join(info.warnings) + "]"
    return info


# --------------------------------------------------------------------------- housekeeping
HK_LEN = 27
_HEALTH = {0: "healthy", 1: "degraded", 2: "error"}
_NODE = {1: "STM32", 2: "Nano"}


def decode_housekeeping(payload: bytes) -> Dict[str, Any]:
    if len(payload) != HK_LEN:
        raise MessageError(f"housekeeping record must be {HK_LEN} bytes, got {len(payload)}")
    p = payload

    def u32(i: int) -> int:
        return int.from_bytes(p[i : i + 4], "big")

    return {
        "node_id": p[0],
        "node": _NODE.get(p[0], f"node{p[0]:02X}"),
        "health": p[1],
        "health_name": _HEALTH.get(p[1], f"0x{p[1]:02X}"),
        "last_error": p[2],
        "last_error_name": error_name(p[2]),
        "reset_count": u32(3),
        "resend_count": u32(7),
        "faulty_message_count": u32(11),
        "fec_corrected_count": u32(15),
        "storage_error_count": u32(19),
        "buffer_used": _u16(p[23:25]),
        "can_tec": p[25],
        "can_rec": p[26],
    }


def build_housekeeping(node_id=1, health=0, last_error=0, resets=0, resends=0, faulty=0, fec=0, storage=0,
                       buffer_used=0, can_tec=0, can_rec=0) -> bytes:
    """Inverse of decode_housekeeping (used by the simulator and tests)."""
    b = bytes([node_id, health, last_error])
    for v in (resets, resends, faulty, fec, storage):
        b += v.to_bytes(4, "big")
    return b + buffer_used.to_bytes(2, "big") + bytes([can_tec, can_rec])


def format_housekeeping(hk: Dict[str, Any]) -> str:
    return (
        f"{hk['node']} health={hk['health_name']} last_error={hk['last_error']:02X} "
        f"resets={hk['reset_count']} resends={hk['resend_count']} faulty={hk['faulty_message_count']} "
        f"fec_corrected={hk['fec_corrected_count']} storage_err={hk['storage_error_count']} "
        f"buffer={hk['buffer_used']} can_tec={hk['can_tec']} can_rec={hk['can_rec']}"
    )


# --------------------------------------------------------------------------- one-line formatter
def format_packet(pkt: DecodedPacket, sent_text: Union[str, bytes, None] = None) -> str:
    """Human readable one-liner for a received packet. Never raises."""
    head = f"RX {pkt.type_name} id={pkt.msg_id:02X}"
    try:
        t = pkt.ptype
        if t == PacketType.ACK_STORED:
            status, txt = decode_ack_stored(pkt.payload)
            body = f"stored ({txt}, status {status:02X})"
        elif t == PacketType.NACK:
            code, name = decode_nack(pkt.payload)
            body = f"error {code:02X} {name}, policy {nack_policy(code)}"
        elif t == PacketType.DONE:
            body = decode_done(pkt.payload, sent_text).summary
        elif t == PacketType.TM:
            body = format_housekeeping(decode_housekeeping(pkt.payload))
        else:
            body = f"payload {hexs(pkt.payload)}" if pkt.payload else "no payload"
    except (MessageError, ValueError) as exc:
        body = f"undecodable payload ({exc}): {hexs(pkt.payload)}"
    extra = f" [FEC corrected {pkt.corrected} codeword(s)]" if pkt.corrected else ""
    return f"{head} {body}{extra}"

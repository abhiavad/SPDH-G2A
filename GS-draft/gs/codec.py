"""AE4901 ground station: ICD v1.0 UART codec (no I/O, standard library only).

Contents
  * Hamming extended (13,8) SECDED encode/decode, one byte -> one 16-bit word
  * CRC-16/CCITT-FALSE
  * Packet build (EncodedPacket / build_packet) and parse (decode_packet)
  * StreamParser: LENGTH-based framing of a raw UART byte stream

ICD packet:  SOF(02) TYPE MSG_ID LENGTH(2, big endian) PAYLOAD(2*L, Hamming) CRC(2) EOF(03)
The CRC covers TYPE, MSG_ID, LENGTH and the ORIGINAL payload (not the Hamming bytes).
"""
from __future__ import annotations

import dataclasses
import time
from dataclasses import dataclass
from enum import IntEnum
from typing import Callable, List, Optional, Tuple

SOF = 0x02
EOF = 0x03
MAX_PAYLOAD = 100
HEADER_LEN = 5  # SOF, TYPE, MSG_ID, LENGTH(2)
OVERHEAD = 8  # header (5) + CRC (2) + EOF (1)
MSG_ID_HOUSEKEEPING = 0xFF
MSG_ID_LAST_COMMAND = 0xFE


class PacketType(IntEnum):
    TC = 0x01
    ACK_STORED = 0x02
    NACK = 0x03
    DONE = 0x04
    TM = 0x05
    STATUS_REQ = 0x06
    TEST_DATA = 0x07
    RESULT_REQ = 0x08


class Command(IntEnum):
    PING = 0x01
    GET_STATUS = 0x02
    SET_OUTPUT = 0x03
    GET_OUTPUT = 0x04
    GET_FAULT_COUNTERS = 0x05


class ResultCode(IntEnum):
    SUCCESS = 0x00
    UNSUPPORTED_COMMAND = 0x01
    EXECUTION_FAILED = 0x02
    CONFIRMED_FAILURE = 0x03
    UNCERTAIN_OUTCOME = 0x04


class ErrorCode(IntEnum):
    NONE = 0x00
    CRC_ERROR = 0x01
    FEC_UNCORRECTABLE = 0x02
    SEQUENCE_ERROR = 0x03
    INVALID_LENGTH_OR_FRAMING = 0x04
    UNSUPPORTED_VERSION = 0x05
    INVALID_COMMAND = 0x06
    RECEIVER_BUSY = 0x07
    EXECUTION_ERROR = 0x08
    MESSAGE_TIMEOUT = 0x09
    INVALID_CHARACTER = 0x0A
    LINK_TIMEOUT = 0x0B
    SENSOR_ERROR = 0x0C
    STORAGE_ERROR = 0x0D
    RESET_DETECTED = 0x0E
    INVALID_FLAGS = 0x0F
    CAN_BUS_OFF = 0x10
    HEARTBEAT_MISSING = 0x11
    STORAGE_FULL = 0x12
    ID_CONFLICT = 0x13
    UNCERTAIN_RECOVERY = 0x14
    INVALID_PARAMETER = 0x15
    UNKNOWN_OR_STALE_ID = 0x16


# --------------------------------------------------------------------------- Hamming (13,8)
_DATA_POS = (3, 5, 6, 7, 9, 10, 11, 12)  # codeword position of original bit 0..7
_CHECK_GROUPS = {
    1: (1, 3, 5, 7, 9, 11),
    2: (2, 3, 6, 7, 10, 11),
    4: (4, 5, 6, 7, 12),
    8: (8, 9, 10, 11, 12),
}


class HammingError(ValueError):
    """Codeword cannot be decoded (double error, impossible syndrome, or unused bits set)."""


def hamming_encode_byte(value: int) -> int:
    """Return the 16-bit word for one byte. Position p is word bit (p-1); bits 13-15 are zero."""
    if not 0 <= value <= 0xFF:
        raise ValueError("byte out of range")
    word = 0
    for i, pos in enumerate(_DATA_POS):
        if (value >> i) & 1:
            word |= 1 << (pos - 1)
    for check_pos, group in _CHECK_GROUPS.items():
        parity = 0
        for pos in group:
            parity ^= (word >> (pos - 1)) & 1
        if parity:
            word |= 1 << (check_pos - 1)
    if bin(word).count("1") & 1:  # overall parity bit, position 13
        word |= 1 << 12
    return word


def hamming_decode_word(word: int) -> Tuple[int, bool]:
    """Return (byte, corrected). Raises HammingError when the word must be rejected."""
    if word & 0xE000 or not 0 <= word <= 0xFFFF:
        raise HammingError("unused codeword bits 13-15 are not zero")
    syndrome = 0
    for pos in range(1, 13):
        if (word >> (pos - 1)) & 1:
            syndrome ^= pos
    parity = bin(word & 0x1FFF).count("1") & 1
    corrected = False
    if syndrome == 0 and parity == 0:
        pass
    elif parity == 1:
        if syndrome == 0:
            word ^= 1 << 12  # only the overall bit was wrong
        elif syndrome <= 12:
            word ^= 1 << (syndrome - 1)
        else:
            raise HammingError(f"impossible error position {syndrome}")
        corrected = True
    else:
        raise HammingError("double-bit error")
    value = 0
    for i, pos in enumerate(_DATA_POS):
        if (word >> (pos - 1)) & 1:
            value |= 1 << i
    return value, corrected


def hamming_encode(data: bytes) -> bytes:
    out = bytearray()
    for b in data:
        out += hamming_encode_byte(b).to_bytes(2, "big")
    return bytes(out)


def hamming_decode(enc: bytes) -> Tuple[bytes, int]:
    """Decode a Hamming-coded byte string. Returns (data, number_of_corrected_codewords)."""
    if len(enc) % 2:
        raise HammingError("odd number of encoded bytes")
    out = bytearray()
    corrected = 0
    for i in range(0, len(enc), 2):
        value, fixed = hamming_decode_word((enc[i] << 8) | enc[i + 1])
        out.append(value)
        corrected += fixed
    return bytes(out), corrected


# --------------------------------------------------------------------------- CRC-16/CCITT-FALSE
def crc16_ccitt_false(data: bytes, init: int = 0xFFFF) -> int:
    crc = init
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def packet_crc(ptype: int, msg_id: int, payload: bytes) -> int:
    return crc16_ccitt_false(bytes([ptype, msg_id]) + len(payload).to_bytes(2, "big") + payload)


# --------------------------------------------------------------------------- packets
@dataclass(frozen=True)
class EncodedPacket:
    """A packet split into its parts, so a fault injector can change one part and re-assemble."""

    ptype: int
    msg_id: int
    payload: bytes  # original (decoded) payload
    enc_payload: bytes  # Hamming-encoded payload, 2 bytes per original byte
    crc: int

    def to_bytes(self) -> bytes:
        return (
            bytes([SOF, self.ptype, self.msg_id])
            + len(self.payload).to_bytes(2, "big")
            + self.enc_payload
            + self.crc.to_bytes(2, "big")
            + bytes([EOF])
        )

    def replace(self, **changes) -> "EncodedPacket":
        return dataclasses.replace(self, **changes)


def encode_packet(ptype: int, msg_id: int, payload: bytes = b"") -> EncodedPacket:
    payload = bytes(payload)
    if len(payload) > MAX_PAYLOAD:
        raise ValueError(f"payload {len(payload)} > {MAX_PAYLOAD}")
    if not 0 <= msg_id <= 0xFF:
        raise ValueError("msg_id out of range")
    return EncodedPacket(int(ptype), msg_id, payload, hamming_encode(payload), packet_crc(ptype, msg_id, payload))


def build_packet(ptype: int, msg_id: int, payload: bytes = b"") -> bytes:
    return encode_packet(ptype, msg_id, payload).to_bytes()


class PacketError(Exception):
    """A received packet is invalid. `code` is the ICD error code that fits best."""

    def __init__(self, code: ErrorCode, detail: str = ""):
        super().__init__(f"{code.name}: {detail}" if detail else code.name)
        self.code = code
        self.detail = detail


@dataclass(frozen=True)
class DecodedPacket:
    ptype: int
    msg_id: int
    payload: bytes
    corrected: int  # Hamming codewords repaired while decoding
    raw: bytes

    @property
    def type_name(self) -> str:
        try:
            return PacketType(self.ptype).name
        except ValueError:
            return f"0x{self.ptype:02X}"


def decode_packet(raw: bytes) -> DecodedPacket:
    """Validate and decode one complete packet. Order follows ICD 3.5: framing, Hamming, CRC."""
    raw = bytes(raw)
    if len(raw) < OVERHEAD:
        raise PacketError(ErrorCode.INVALID_LENGTH_OR_FRAMING, "shorter than 8 bytes")
    if raw[0] != SOF:
        raise PacketError(ErrorCode.INVALID_LENGTH_OR_FRAMING, "missing SOF")
    length = int.from_bytes(raw[3:5], "big")
    if length > MAX_PAYLOAD:
        raise PacketError(ErrorCode.INVALID_LENGTH_OR_FRAMING, f"LENGTH {length} > {MAX_PAYLOAD}")
    if len(raw) != OVERHEAD + 2 * length:
        raise PacketError(ErrorCode.INVALID_LENGTH_OR_FRAMING, "size does not match LENGTH")
    if raw[-1] != EOF:
        raise PacketError(ErrorCode.INVALID_LENGTH_OR_FRAMING, "missing EOF")
    try:
        payload, corrected = hamming_decode(raw[5 : 5 + 2 * length])
    except HammingError as exc:
        raise PacketError(ErrorCode.FEC_UNCORRECTABLE, str(exc)) from None
    ptype, msg_id = raw[1], raw[2]
    received_crc = int.from_bytes(raw[5 + 2 * length : 7 + 2 * length], "big")
    if packet_crc(ptype, msg_id, payload) != received_crc:
        raise PacketError(ErrorCode.CRC_ERROR, f"received {received_crc:04X}")
    return DecodedPacket(ptype, msg_id, payload, corrected, raw)


# --------------------------------------------------------------------------- stream parser
@dataclass
class RxEvent:
    """Either a valid packet (`packet` set) or a rejected one (`error` set)."""

    t: float
    raw: bytes
    packet: Optional[DecodedPacket] = None
    error: Optional[ErrorCode] = None
    detail: str = ""

    @property
    def ok(self) -> bool:
        return self.packet is not None


class StreamParser:
    """Turns raw UART bytes into packets. Uses LENGTH to find the end, never the first 0x03.

    Resynchronisation: after an error caused by wrong framing, one byte is dropped and the
    search for the next SOF continues inside the buffer, so a following valid packet is not lost.
    After a packet that was framed correctly but failed Hamming/CRC, the whole packet is dropped.
    `tick()` discards a partly received packet after `timeout_s` (ICD: 2 s) without new bytes.
    """

    def __init__(self, timeout_s: float = 2.0, clock: Callable[[], float] = time.monotonic):
        self.timeout_s = timeout_s
        self._clock = clock
        self._buf = bytearray()
        self._last_rx = 0.0
        self.noise_bytes = 0

    @property
    def pending(self) -> int:
        return len(self._buf)

    def feed(self, data: bytes, now: Optional[float] = None) -> List[RxEvent]:
        now = self._clock() if now is None else now
        if data:
            self._buf.extend(data)
            self._last_rx = now
        return self._drain(now)

    def tick(self, now: Optional[float] = None) -> List[RxEvent]:
        now = self._clock() if now is None else now
        events: List[RxEvent] = []
        if self._buf and now - self._last_rx >= self.timeout_s:
            events.append(RxEvent(now, bytes(self._buf), error=ErrorCode.MESSAGE_TIMEOUT, detail="incomplete packet discarded"))
            del self._buf[:1]
            events += self._drain(now)
            if self._buf:
                self._last_rx = now
        return events

    def _drain(self, now: float) -> List[RxEvent]:
        events: List[RxEvent] = []
        while True:
            start = self._buf.find(SOF)
            if start < 0:
                self.noise_bytes += len(self._buf)
                self._buf.clear()
                break
            if start:
                self.noise_bytes += start
                del self._buf[:start]
            if len(self._buf) < HEADER_LEN:
                break
            length = int.from_bytes(self._buf[3:5], "big")
            if length > MAX_PAYLOAD:
                events.append(RxEvent(now, bytes(self._buf[:HEADER_LEN]), error=ErrorCode.INVALID_LENGTH_OR_FRAMING, detail=f"LENGTH {length} > {MAX_PAYLOAD}"))
                del self._buf[:1]
                continue
            total = OVERHEAD + 2 * length
            if len(self._buf) < total:
                break
            raw = bytes(self._buf[:total])
            try:
                packet = decode_packet(raw)
            except PacketError as exc:
                events.append(RxEvent(now, raw, error=exc.code, detail=exc.detail))
                del self._buf[: 1 if exc.code == ErrorCode.INVALID_LENGTH_OR_FRAMING else total]
                continue
            events.append(RxEvent(now, raw, packet=packet))
            del self._buf[:total]
        return events


# --------------------------------------------------------------------------- small helpers
def hexs(data: bytes) -> str:
    """'02 01 00 ...' formatting used in logs and in the ICD."""
    return " ".join(f"{b:02X}" for b in data)


def from_hex(text: str) -> bytes:
    return bytes.fromhex(text.replace(",", " ").replace("0x", " "))

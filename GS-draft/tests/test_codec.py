"""Codec tests against the ICD v1.0 reference bytes (section 3.6). No hardware needed."""
import random

import pytest

from gs.codec import (
    ErrorCode, HammingError, PacketError, PacketType, StreamParser,
    build_packet, crc16_ccitt_false, decode_packet, encode_packet, from_hex,
    hamming_decode, hamming_decode_word, hamming_encode, hamming_encode_byte, packet_crc,
)

TEXT_100 = b"0123456789" * 10
HOUSEKEEPING = bytes([0x02, 0, 0, 0, 0, 0, 1]) + bytes(20)  # Nano, healthy, no error, 1 reset

# (name, type, msg_id, decoded payload, packet bytes from the ICD)
REFERENCE = [
    ("PING id0", PacketType.TC, 0x00, bytes([0x01]), "02 01 00 00 01 10 07 98 4D 03"),
    ("SET_OUTPUT id1", PacketType.TC, 0x01, bytes([3, 0, 1]), "02 01 01 00 03 00 1E 00 00 10 07 DE A2 03"),
    ("ACK_STORED new", PacketType.ACK_STORED, 0x01, bytes([0x00]), "02 02 01 00 01 00 00 10 0A 03"),
    ("ACK_STORED dup", PacketType.ACK_STORED, 0x01, bytes([0x01]), "02 02 01 00 01 10 07 00 2B 03"),
    ("DONE id1", PacketType.DONE, 0x01, bytes([0, 3, 0, 1]), "02 04 01 00 04 00 00 00 1E 00 00 10 07 46 45 03"),
    ("RESULT_REQ id1", PacketType.RESULT_REQ, 0x01, b"", "02 08 01 00 00 36 33 03"),
    ("TEST_DATA A1bZ", PacketType.TEST_DATA, 0x02, b"A1bZ", "02 07 02 00 04 14 84 13 04 06 18 05 50 63 89 03"),
    ("NACK crc id1", PacketType.NACK, 0x01, bytes([0x01]), "02 03 01 00 01 10 07 AA 7A 03"),
]


def test_crc_check_value():
    assert crc16_ccitt_false(b"123456789") == 0x29B1


@pytest.mark.parametrize("byte,word", [(0x00, 0x0000), (0x01, 0x1007), (0x03, 0x001E), (0x41, 0x1484), (0xFF, 0x0F77)])
def test_hamming_reference_words(byte, word):
    assert hamming_encode_byte(byte) == word
    assert hamming_decode_word(word) == (byte, False)


def test_hamming_fault_injection_examples():
    assert hamming_decode_word(0x1494) == (0x41, True)  # position 5 flipped, S=5 P=1
    assert hamming_decode_word(0x1485) == (0x41, True)  # one bit flipped
    with pytest.raises(HammingError):
        hamming_decode_word(0x1487)  # two bits flipped


def test_hamming_exhaustive_sec_ded():
    for value in range(256):
        word = hamming_encode_byte(value)
        assert hamming_decode_word(word) == (value, False)
        for i in range(13):  # every single-bit flip is corrected
            assert hamming_decode_word(word ^ (1 << i)) == (value, True)
        for i in range(13):  # every double-bit flip is rejected
            for j in range(i + 1, 13):
                with pytest.raises(HammingError):
                    hamming_decode_word(word ^ (1 << i) ^ (1 << j))
        for i in (13, 14, 15):  # unused bits must be zero
            with pytest.raises(HammingError):
                hamming_decode_word(word | (1 << i))


@pytest.mark.parametrize("name,ptype,msg_id,payload,hexstr", REFERENCE, ids=[r[0] for r in REFERENCE])
def test_reference_packets_build_and_parse(name, ptype, msg_id, payload, hexstr):
    expected = from_hex(hexstr)
    assert build_packet(ptype, msg_id, payload) == expected
    pkt = decode_packet(expected)
    assert (pkt.ptype, pkt.msg_id, pkt.payload, pkt.corrected) == (ptype, msg_id, payload, 0)
    assert len(expected) == 8 + 2 * len(payload)


def test_set_output_crc_value():
    assert packet_crc(1, 1, bytes([3, 0, 1])) == 0xDEA2


def test_test_data_crcs():
    assert packet_crc(PacketType.TEST_DATA, 2, b"A1bZ") == 0x6389
    assert crc16_ccitt_false(b"A1bZ") == 0xF88A  # CRC of the text alone, returned in the result
    done = bytes([0, 0, 0, 4, 0xF8, 0x8A])
    assert decode_packet(build_packet(PacketType.DONE, 2, done)).payload == done


def test_max_length_test_data():
    raw = build_packet(PacketType.TEST_DATA, 3, TEXT_100)
    assert len(raw) == 208
    assert raw[-3:-1] == bytes.fromhex("5B61")
    assert crc16_ccitt_false(TEXT_100) == 0xE331
    assert decode_packet(raw).payload == TEXT_100


def test_housekeeping_packet():
    raw = build_packet(PacketType.TM, 0xFF, HOUSEKEEPING)
    assert len(HOUSEKEEPING) == 27 and len(raw) == 62
    assert raw[-3:-1] == bytes.fromhex("E4F0")


def test_fault_crc_flip_is_rejected_with_error_01():
    raw = bytearray(from_hex("02 01 01 00 03 00 1E 00 00 10 07 DE A3 03"))  # CRC DEA3, codewords unchanged
    with pytest.raises(PacketError) as exc:
        decode_packet(bytes(raw))
    assert exc.value.code == ErrorCode.CRC_ERROR


def test_fault_payload_bit_flips_on_encoded_bytes():
    enc = encode_packet(PacketType.TC, 1, bytes([3, 0, 1]))
    one = bytearray(enc.to_bytes())
    one[5 + 1] ^= 0x02  # one bit inside the first codeword
    pkt = decode_packet(bytes(one))
    assert pkt.payload == bytes([3, 0, 1]) and pkt.corrected == 1
    two = bytearray(enc.to_bytes())
    two[5 + 1] ^= 0x03  # two bits inside the first codeword
    with pytest.raises(PacketError) as exc:
        decode_packet(bytes(two))
    assert exc.value.code == ErrorCode.FEC_UNCORRECTABLE


def test_framing_errors():
    good = build_packet(PacketType.TC, 1, bytes([1]))
    for bad in (good[:-1] + b"\x04", good[:-1], b"\x00" + good[1:], good[:3] + b"\x00\x65" + good[5:]):
        with pytest.raises(PacketError) as exc:
            decode_packet(bad)
        assert exc.value.code == ErrorCode.INVALID_LENGTH_OR_FRAMING


def test_stream_parser_handles_noise_split_and_inner_eof_bytes():
    rng = random.Random(4901)
    packets = [build_packet(r[1], r[2], r[3]) for r in REFERENCE]
    packets.append(build_packet(PacketType.TEST_DATA, 3, TEXT_100))
    # a payload byte pair that contains 0x03 and 0x02 inside the packet body
    packets.append(build_packet(PacketType.TC, 9, bytes([0x03, 0x02, 0x03])))
    stream = b"".join(packets)
    parser = StreamParser()
    events = []
    i = 0
    while i < len(stream):  # random chunking, including single bytes
        n = rng.choice([1, 1, 2, 3, 7, 50])
        events += parser.feed(stream[i : i + n], now=0.0)
        i += n
    assert [e.raw for e in events] == packets and all(e.ok for e in events)
    assert parser.pending == 0


def test_stream_parser_resyncs_after_garbage_and_bad_length():
    good = build_packet(PacketType.ACK_STORED, 1, bytes([0]))
    parser = StreamParser()
    events = parser.feed(b"\x55\xaa\x02\x01\x01\x00\xff" + good, now=0.0)  # fake SOF with LENGTH 255
    assert [e.ok for e in events] == [False, True]
    assert events[0].error == ErrorCode.INVALID_LENGTH_OR_FRAMING and events[1].raw == good


def test_stream_parser_crc_error_drops_whole_packet_and_continues():
    bad = bytearray(build_packet(PacketType.DONE, 1, bytes([0, 3, 0, 1])))
    bad[-2] ^= 0x01
    good = build_packet(PacketType.ACK_STORED, 1, bytes([1]))
    events = StreamParser().feed(bytes(bad) + good, now=0.0)
    assert events[0].error == ErrorCode.CRC_ERROR and events[1].ok


def test_stream_parser_partial_packet_times_out_after_2s():
    good = build_packet(PacketType.TC, 1, bytes([1]))
    parser = StreamParser(timeout_s=2.0)
    assert parser.feed(good[:6], now=10.0) == []
    assert parser.tick(now=11.9) == []
    events = parser.tick(now=12.0)
    assert events and events[0].error == ErrorCode.MESSAGE_TIMEOUT and parser.pending == 0
    assert parser.feed(good, now=12.1)[0].ok  # next packet is read normally

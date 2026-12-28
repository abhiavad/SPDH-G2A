import pytest

from gs.codec import (ErrorCode, PacketError, PacketType, StreamParser, decode_packet, encode_packet,
                      build_packet, hexs)
from gs.faults import FaultInjector, FaultKind, FramingMode, expected_reaction

SET_OUT = bytes([0x03, 0x00, 0x01])
REF = "02 01 01 00 03 00 1E 00 00 10 07 DE A2 03"


def pkt(msg_id=1):
    return encode_packet(PacketType.TC, msg_id, SET_OUT)


def test_reference_packet_unchanged_without_faults():
    res = FaultInjector().apply_tx(pkt(), 0.0)
    assert hexs(res.frames[0]) == REF and res.faults == []


def test_single_bit_1484_to_1485_corrected():
    inj = FaultInjector(seed=1)
    inj.arm(FaultKind.SINGLE_BIT, codeword=0, bit=0)
    res = inj.apply_tx(pkt(), 0.0)
    assert len(res.faults) == 1 and res.faults[0].kind == FaultKind.SINGLE_BIT
    # first codeword 001E -> 001F, rest and CRC untouched
    assert hexs(res.frames[0]) == "02 01 01 00 03 00 1F 00 00 10 07 DE A2 03"
    d = decode_packet(res.frames[0])
    assert d.payload == SET_OUT and d.corrected == 1
    assert expected_reaction(res.faults[0])["corrected_delta"] == 1


def test_single_bit_icd_word_1484():
    inj = FaultInjector()
    inj.arm("single_bit", codeword=0, bit=0)
    test = encode_packet(PacketType.TEST_DATA, 2, b"A")
    res = inj.apply_tx(test)
    assert test.enc_payload.hex().upper() == "1484" and res.frames[0][5:7].hex().upper() == "1485"
    d = decode_packet(res.frames[0])
    assert d.payload == b"A" and d.corrected == 1


@pytest.mark.parametrize("cw", range(3))
@pytest.mark.parametrize("bit", range(13))
def test_single_bit_every_position_corrected(cw, bit):
    inj = FaultInjector()
    inj.arm(FaultKind.SINGLE_BIT, codeword=cw, bit=bit)
    d = decode_packet(inj.apply_tx(pkt()).frames[0])
    assert d.payload == SET_OUT and d.corrected == 1


def test_double_bit_same_codeword_rejected_error_02():
    inj = FaultInjector()
    inj.arm(FaultKind.DOUBLE_BIT, codeword=0, bit=0, bit2=1)
    res = inj.apply_tx(pkt())
    with pytest.raises(PacketError) as e:
        decode_packet(res.frames[0])
    assert e.value.code == ErrorCode.FEC_UNCORRECTABLE == 0x02
    r = expected_reaction(res.faults[0])
    assert r["nack"] == 2 and not r["stored"] and r["retry"]


def test_double_bit_icd_1484_to_1487():
    inj = FaultInjector()
    inj.arm(FaultKind.DOUBLE_BIT, codeword=0, bit=0, bit2=1)
    res = inj.apply_tx(encode_packet(PacketType.TEST_DATA, 2, b"A"))
    assert res.frames[0][5:7].hex().upper() == "1487"


def test_double_bit_random_same_codeword_always_rejected():
    for seed in range(40):
        inj = FaultInjector(seed=seed)
        inj.arm(FaultKind.DOUBLE_BIT)
        res = inj.apply_tx(pkt())
        r = res.faults[0].params
        assert r["same_codeword"] and r["bit"] != r["bit2"]
        with pytest.raises(PacketError) as e:
            decode_packet(res.frames[0])
        assert e.value.code == ErrorCode.FEC_UNCORRECTABLE


def test_double_bit_different_codewords_both_corrected():
    inj = FaultInjector(seed=3)
    inj.arm(FaultKind.DOUBLE_BIT, same_codeword=False)
    res = inj.apply_tx(pkt())
    p = res.faults[0].params
    assert p["codeword"] != p["codeword2"]
    d = decode_packet(res.frames[0])
    assert d.payload == SET_OUT and d.corrected == 2
    assert expected_reaction(res.faults[0])["corrected_delta"] == 2
    assert expected_reaction(res.faults[0])["nack"] is None


def test_double_bit_different_codewords_needs_two_bytes():
    inj = FaultInjector()
    f = inj.arm(FaultKind.DOUBLE_BIT, same_codeword=False)
    res = inj.apply_tx(encode_packet(PacketType.TEST_DATA, 2, b"A"))
    assert res.faults == [] and f.fired == 0  # not applicable: not consumed


def test_bad_crc_dea2_to_dea3():
    inj = FaultInjector()
    inj.arm(FaultKind.BAD_CRC)
    res = inj.apply_tx(pkt())
    assert hexs(res.frames[0]) == "02 01 01 00 03 00 1E 00 00 10 07 DE A3 03"
    # codewords unchanged
    assert res.frames[0][5:11] == pkt().enc_payload
    with pytest.raises(PacketError) as e:
        decode_packet(res.frames[0])
    assert e.value.code == ErrorCode.CRC_ERROR == 0x01
    assert expected_reaction(res.faults[0])["nack"] == 1


def test_lose_message_one_shot_attempt_1_only():
    inj = FaultInjector()
    inj.arm(FaultKind.LOSE_MESSAGE, ptype=PacketType.TC, msg_id=1, attempts=1)
    r1 = inj.apply_tx(pkt())
    r2 = inj.apply_tx(pkt())  # resend, same MSG_ID
    r3 = inj.apply_tx(pkt())
    assert r1.lost and r1.attempt == 1 and r1.faults[0].kind == FaultKind.LOSE_MESSAGE and r1.faults[0].sent is None
    assert not r2.lost and r2.attempt == 2 and hexs(r2.frames[0]) == REF
    assert not r3.lost and r3.attempt == 3


def test_lose_message_always_and_times_n():
    inj = FaultInjector()
    inj.arm(FaultKind.LOSE_MESSAGE, times=2)
    assert [inj.apply_tx(pkt()).lost for _ in range(4)] == [True, True, False, False]
    inj.clear()
    inj.reset_counters()
    inj.arm(FaultKind.LOSE_MESSAGE, times=None)
    assert all(inj.apply_tx(pkt()).lost for _ in range(6))


def test_lose_reply_ack_stored_only():
    inj = FaultInjector()
    f = inj.arm(FaultKind.LOSE_REPLY, ptype=PacketType.ACK_STORED, msg_id=1)
    ack = StreamParser().feed(bytes.fromhex("02 02 01 00 01 00 00 10 0A 03".replace(" ", "")))[0]
    done = StreamParser().feed(build_packet(PacketType.DONE, 1, bytes([0, 3, 0, 1])))[0]
    r_done = inj.apply_rx_event(done)
    r_ack = inj.apply_rx_event(ack)
    r_ack2 = inj.apply_rx_event(ack)  # duplicate ACK of the resend gets through (one-shot)
    assert r_done.deliver and r_done.faults == []
    assert not r_ack.deliver and r_ack.faults[0].kind == FaultKind.LOSE_REPLY and r_ack.faults[0].original == ack.raw
    assert r_ack2.deliver and f.fired == 1
    r = expected_reaction(f)
    assert r["retry"] and "duplicate" in r["gs"]


def test_lose_reply_done_any_type_and_error_events_pass():
    inj = FaultInjector()
    inj.arm(FaultKind.LOSE_REPLY, ptype=PacketType.DONE, times=None)
    inj.arm(FaultKind.LOSE_REPLY, ptype="NACK", times=1)
    sp = StreamParser()
    done = sp.feed(build_packet(PacketType.DONE, 1, b"\x00\x03\x00\x01"))[0]
    nack = sp.feed(build_packet(PacketType.NACK, 1, b"\x01"))[0]
    bad = sp.feed(b"\x02\x04\x01\x00\x01\x00\x00\x00\x00\x00\x00\x03")[0]
    assert not inj.apply_rx_event(done).deliver and not inj.apply_rx_event(nack).deliver
    assert not bad.ok and inj.apply_rx_event(bad).deliver
    assert inj.apply_rx_event(nack).deliver  # one-shot used up


def test_deterministic_same_seed_and_different_seed():
    def run(seed):
        inj = FaultInjector(seed=seed)
        inj.arm(FaultKind.SINGLE_BIT, times=None)
        inj.arm(FaultKind.LOSE_MESSAGE, times=None, probability=0.5)
        out = []
        for i in range(30):
            r = inj.apply_tx(encode_packet(PacketType.TEST_DATA, i, b"hello world"))
            out.append((r.frames, [x.text for x in r.faults]))
        return out
    assert run(7) == run(7)
    assert run(7) != run(8)


def test_probability_zero_and_one():
    inj = FaultInjector()
    inj.arm(FaultKind.LOSE_MESSAGE, times=None, probability=0.0)
    assert not any(inj.apply_tx(pkt()).lost for _ in range(20))
    inj.clear()
    inj.arm(FaultKind.LOSE_MESSAGE, times=None, probability=1.0)
    assert all(inj.apply_tx(pkt()).lost for _ in range(5))


def test_filters_type_msg_id_nth():
    inj = FaultInjector()
    inj.arm(FaultKind.BAD_CRC, ptype=PacketType.TC, msg_id=[2, 3], times=None)
    assert inj.apply_tx(pkt(1)).faults == []
    assert inj.apply_tx(encode_packet(PacketType.TEST_DATA, 2, b"x")).faults == []
    assert len(inj.apply_tx(pkt(2)).faults) == 1 and len(inj.apply_tx(pkt(3)).faults) == 1
    inj.clear()
    inj.arm(FaultKind.LOSE_MESSAGE, nth=2, times=None)
    assert [inj.apply_tx(pkt(i)).lost for i in range(4)] == [False, True, False, False]


def test_arm_disarm_clear_list_and_spec():
    inj = FaultInjector()
    a = inj.arm_spec("single_bit type=TC id=1 attempt=1 codeword=0 bit=3 times=1")
    b = inj.arm_spec("lose_reply type=ACK_STORED times=always")
    c = inj.arm_spec("bad_framing mode=truncated")
    assert [f.id for f in inj.list()] == [a.id, b.id, c.id]
    assert "single_bit" in inj.describe() and a.params == {"codeword": 0, "bit": 3}
    assert b.times is None and b.where == "rx" and c.params["mode"] == FramingMode.TRUNCATED
    assert inj.disarm(b.id) and not inj.disarm(b.id)
    inj.clear()
    assert inj.list() == [] and "no faults" in inj.describe()
    with pytest.raises(ValueError):
        inj.arm(FaultKind.LOSE_REPLY, where="tx")


def test_duplicate():
    inj = FaultInjector()
    inj.arm(FaultKind.DUPLICATE, msg_id=1)
    res = inj.apply_tx(pkt())
    assert len(res.frames) == 2 and res.frames[0] == res.frames[1] and hexs(res.frames[0]) == REF
    ev = StreamParser().feed(b"".join(res.frames))
    assert len(ev) == 2 and all(e.ok and e.packet.payload == SET_OUT for e in ev)
    assert "duplicate" in expected_reaction(res.faults[0])["receiver"]
    assert len(inj.apply_tx(pkt()).frames) == 1


def test_delay_marker():
    inj = FaultInjector()
    inj.arm(FaultKind.DELAY, seconds=2.5)
    res = inj.apply_tx(pkt())
    assert res.delay_s == 2.5 and len(res.frames) == 1


@pytest.mark.parametrize("mode", [FramingMode.BAD_EOF, FramingMode.BAD_LENGTH, FramingMode.LENGTH_TOO_LARGE,
                                  FramingMode.TRUNCATED, FramingMode.BAD_SOF])
def test_bad_framing_decode_packet_rejects(mode):
    inj = FaultInjector()
    inj.arm(FaultKind.BAD_FRAMING, mode=mode)
    res = inj.apply_tx(pkt())
    assert res.frames[0] != pkt().to_bytes()
    with pytest.raises(PacketError) as e:
        decode_packet(res.frames[0])
    assert e.value.code == ErrorCode.INVALID_LENGTH_OR_FRAMING == 0x04
    assert expected_reaction(res.faults[0])["retry"]


@pytest.mark.parametrize("mode", [FramingMode.BAD_EOF, FramingMode.BAD_LENGTH, FramingMode.LENGTH_TOO_LARGE,
                                  FramingMode.TRUNCATED, FramingMode.BAD_SOF])
def test_bad_framing_stream_parser_keeps_next_valid_packet(mode):
    inj = FaultInjector()
    inj.arm(FaultKind.BAD_FRAMING, mode=mode)
    bad = inj.apply_tx(pkt(1)).frames[0]
    good = pkt(2).to_bytes()
    events = StreamParser().feed(bad + good)
    oks = [e for e in events if e.ok]
    assert len(oks) == 1 and oks[0].packet.msg_id == 2 and oks[0].packet.payload == SET_OUT
    assert not any(e.ok and e.packet.msg_id == 1 for e in events)


def test_bad_framing_incomplete_packet_times_out():
    inj = FaultInjector()
    inj.arm(FaultKind.BAD_FRAMING, mode=FramingMode.BAD_LENGTH)  # L+1: receiver waits for 2 more bytes
    sp = StreamParser(timeout_s=2.0)
    assert sp.feed(inj.apply_tx(pkt()).frames[0], now=0.0) == []
    ev = sp.tick(now=2.1)
    assert ev and ev[0].error == ErrorCode.MESSAGE_TIMEOUT


def test_trailing_garbage_is_noise_for_stream_parser():
    inj = FaultInjector()
    inj.arm(FaultKind.BAD_FRAMING, mode="trailing_garbage")
    sp = StreamParser()
    ev = sp.feed(inj.apply_tx(pkt()).frames[0])
    assert len(ev) == 1 and ev[0].ok and sp.noise_bytes == 2


def test_apply_rx_bytes_flips_incoming_bits():
    inj = FaultInjector()
    inj.arm(FaultKind.SINGLE_BIT, where="rx", codeword=0, bit=2)
    raw = build_packet(PacketType.DONE, 1, bytes([0, 3, 0, 1]))
    out = inj.apply_rx_bytes(raw)
    assert out != raw and len(inj.last_rx_faults) == 1
    d = decode_packet(out)
    assert d.payload == bytes([0, 3, 0, 1]) and d.corrected == 1
    assert inj.apply_rx_bytes(raw) == raw  # one-shot
    assert inj.apply_rx_bytes(b"\x02\x01") == b"\x02\x01"  # not a whole packet: untouched
    inj.arm(FaultKind.BAD_CRC, where="rx")
    with pytest.raises(PacketError):
        decode_packet(inj.apply_rx_bytes(raw))


def test_fault_record_contents_and_original_untouched():
    inj = FaultInjector()
    inj.arm(FaultKind.SINGLE_BIT, codeword=0, bit=0)
    enc = pkt()
    res = inj.apply_tx(enc, now=12.5)
    rec = res.faults[0]
    assert rec.original == enc.to_bytes() and rec.sent == res.frames[0] and rec.original != rec.sent
    assert rec.t == 12.5 and rec.msg_id == 1 and rec.ptype == 1 and "1E" in rec.text.upper()
    assert enc.to_bytes() == bytes.fromhex(REF.replace(" ", ""))  # engine's packet is not mutated
    assert res.original == enc.to_bytes()
    d = rec.to_dict()
    assert d["kind"] == "single_bit" and d["sent_hex"] != d["original_hex"] and d["expected"]


def test_expected_reaction_all_kinds():
    inj = FaultInjector()
    for k in FaultKind:
        kw = {"ptype": PacketType.ACK_STORED} if k == FaultKind.LOSE_REPLY else {}
        r = expected_reaction(inj.arm(k, **kw))
        assert r["summary"] and r["gs"] and r["receiver"]

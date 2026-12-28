"""Extra tests written to kill surviving mutants (see mutation report). Each test names the rule it protects."""
import os
import types

import pytest

from gs import messages as M
from gs.codec import (EncodedPacket, ErrorCode, PacketType, ResultCode, StreamParser, build_packet, decode_packet,
                      hamming_decode, hamming_decode_word, hamming_encode_byte, encode_packet)
from gs.transaction import GsEngine, JsonFileIdStore, MemoryIdStore, Notify, Send, State


# ---------------------------------------------------------------- helpers
def pkt(ptype, mid, payload=b""):
    return decode_packet(build_packet(ptype, mid, payload))


def ack(mid):
    return pkt(PacketType.ACK_STORED, mid, b"\x00")


def nack(mid, code):
    return pkt(PacketType.NACK, mid, bytes([code]))


def done(mid, rc=0, cmd=1, data=b""):
    return pkt(PacketType.DONE, mid, bytes([rc, cmd]) + data)


def kinds(acts):
    return [a.kind for a in acts if isinstance(a, Notify)]


def purposes(acts):
    return [a.purpose for a in acts if isinstance(a, Send)]


def ping_engine():
    eng = GsEngine(MemoryIdStore())
    eng.submit("PING", None, 0.0)  # id 0, attempt 1
    return eng


def to_result_phase(eng):
    """Exhaust the 4 TC attempts with NACK 01; the 4th NACK must switch to RESULT_REQ."""
    for _ in range(3):
        assert purposes(eng.on_packet(nack(0, 0x01), 0.1)) == ["retry_nack"]
    return eng.on_packet(nack(0, 0x01), 0.1)


# ---------------------------------------------------------------- transaction: retry budget
def test_attempt_budget_is_exactly_four_tc_sends():  # MAX_ATTEMPTS=4: no 5th TC, RESULT_REQ instead
    eng = ping_engine()
    acts = to_result_phase(eng)
    assert purposes(acts) == ["result_req"] and eng.state is State.WAIT_RESULT_REPLY
    assert eng.txn.attempts == 4 and eng.counters.retries == 3


def test_busy_nack_with_attempts_used_up_goes_to_result_req():  # busy on the last attempt must not wait for a 5th TC
    eng = ping_engine()
    for _ in range(3):
        eng.on_packet(nack(0, 0x01), 0.1)
    acts = eng.on_packet(nack(0, 0x07), 0.2)
    assert purposes(acts) == ["result_req"] and eng.state is State.WAIT_RESULT_REPLY


def test_result_req_bookkeeping_counts_tx_and_persists():  # RESULT_REQ is a real tx and its count survives a restart
    store = MemoryIdStore()
    eng = GsEngine(store)
    eng.submit("PING", None, 0.0)
    to_result_phase(eng)
    assert eng.counters.tx == 5 and eng.counters.result_reqs == 1
    assert store.load()["pending"]["result_reqs"] == 1


def test_damaged_result_req_is_repeated_three_times_then_uncertain():  # NACK 01 to RESULT_REQ = no real answer
    eng = ping_engine()
    to_result_phase(eng)
    assert purposes(eng.on_packet(nack(0, 0x01), 0.2)) == ["result_req"]
    assert purposes(eng.on_packet(nack(0, 0x01), 0.3)) == ["result_req"]
    eng.on_packet(nack(0, 0x01), 0.4)
    assert eng.state is State.UNCERTAIN


def test_busy_answer_to_result_req_keeps_waiting_for_done():  # NACK 07 to RESULT_REQ = still pending on STM32
    eng = ping_engine()
    to_result_phase(eng)
    acts = eng.on_packet(nack(0, 0x07), 0.2)
    assert eng.state is State.WAIT_DONE and "busy" in kinds(acts)


@pytest.mark.parametrize("setup", ["result_reply", "wait_done"])
def test_hard_nack_after_storage_or_to_result_req_is_uncertain(setup):  # ID_CONFLICT (13) is never auto-retried
    eng = ping_engine()
    if setup == "result_reply":
        to_result_phase(eng)
    else:
        eng.on_packet(ack(0), 0.1)
    eng.on_packet(nack(0, 0x13), 0.2)
    assert eng.state is State.UNCERTAIN and eng.last_outcome == "uncertain"


def test_timeouts_are_counted_for_done_and_result_reply():  # operator statistics: every timer expiry counts
    eng = ping_engine()
    eng.on_packet(ack(0), 0.1)
    eng.tick(5.1)  # DONE timer (5 s) -> RESULT_REQ
    assert eng.counters.timeouts == 1 and eng.state is State.WAIT_RESULT_REPLY
    eng.tick(7.1)  # RESULT_REQ reply timer (2 s)
    assert eng.counters.timeouts == 2


def test_give_up_after_60s_even_while_timers_are_running():  # 60 s hard limit -> UNCERTAIN, boundary inclusive
    eng = GsEngine(MemoryIdStore())
    eng.timing.ACK_STORED = 1000.0
    eng.submit("PING", None, 0.0)
    assert eng.tick(59.9) == [] and eng.state is State.WAIT_ACK_STORED
    eng.tick(60.0)
    assert eng.state is State.UNCERTAIN and eng.counters.timeouts == 1


# ---------------------------------------------------------------- transaction: DONE results
@pytest.mark.parametrize("rc,outcome", [(ResultCode.UNSUPPORTED_COMMAND, "unsupported"),
                                        (ResultCode.EXECUTION_FAILED, "execution_failed"),
                                        (ResultCode.CONFIRMED_FAILURE, "confirmed_failure")])
def test_each_done_result_code_has_its_own_outcome(rc, outcome):  # outcome labels drive operator decisions
    eng = ping_engine()
    eng.on_packet(ack(0), 0.1)
    eng.on_packet(done(0, rc, 1, b"\x08"), 0.2)
    assert eng.state is State.IDLE and eng.last_outcome == outcome


def test_done_for_wrong_command_is_ignored_and_counted():  # DONE must echo the CMD we sent
    eng = ping_engine()
    eng.on_packet(ack(0), 0.1)
    eng.on_packet(done(0, 0, 2), 0.2)
    assert eng.state is State.WAIT_DONE and eng.counters.ignored == 1


def test_tm_only_with_msg_id_ff_is_housekeeping():  # TM with another ID is an anomaly, not housekeeping
    eng = GsEngine(MemoryIdStore())
    hk = M.build_housekeeping()
    assert kinds(eng.on_packet(pkt(PacketType.TM, 0xFE, hk), 0.0)) == ["unexpected"]
    assert kinds(eng.on_packet(pkt(PacketType.TM, 0xFF, hk), 0.0)) == ["housekeeping"]
    assert eng.counters.housekeeping == 1


def test_rx_error_without_error_attribute_is_reported():  # a corrupt reply must never crash the engine
    eng = GsEngine(MemoryIdStore())
    acts = eng.on_rx_error(types.SimpleNamespace(raw=b"\x02", detail="x"), 0.0)
    assert acts[0].data["error"] == "?" and eng.counters.rx_errors == 1


# ---------------------------------------------------------------- transaction: uncertain / operator
def make_uncertain(eng):
    eng.timing.ACK_STORED = 1000.0
    eng.tick(60.0)
    assert eng.state is State.UNCERTAIN


def test_late_ack_while_uncertain_is_remembered_in_the_store():  # restart after UNCERTAIN must know it was stored
    store = MemoryIdStore()
    eng = GsEngine(store)
    eng.submit("PING", None, 0.0)
    make_uncertain(eng)
    assert store.load()["pending"]["stored"] is False
    eng.on_packet(ack(0), 61.0)
    assert eng.txn.stored is True and store.load()["pending"]["stored"] is True


def test_late_ack_in_wait_done_does_not_move_deadline():  # duplicate ACK_STORED is accepted, timers unchanged
    eng = ping_engine()
    eng.on_packet(ack(0), 0.1)
    dl = eng.txn.deadline
    eng.on_packet(ack(0), 3.0)
    assert eng.txn.deadline == dl and eng.state is State.WAIT_DONE


def test_resend_of_unknown_command_is_refused():  # only known replay-safe commands may be re-issued under a new ID
    eng = GsEngine(MemoryIdStore())
    eng.submit("TC", b"\x7f", 0.0)
    make_uncertain(eng)
    assert "reconcile_refused" in kinds(eng.reconcile("resend", 61.0))
    assert eng.state is State.UNCERTAIN
    eng.txn.payload = b"\x01"  # a known command: allowed, new ID
    acts = eng.reconcile("resend", 62.0)
    assert purposes(acts) == ["submit"] and eng.txn.msg_id == 1


def test_storage_full_needs_operator_and_go_ahead_resets_budget():  # NACK 12: operator decides, fresh attempts
    eng = ping_engine()
    eng.on_packet(nack(0, 0x12), 0.1)
    assert eng.state is State.WAIT_OPERATOR
    assert "reconcile_refused" in kinds(eng.reconcile("bogus", 0.2)) and eng.state is State.WAIT_OPERATOR
    acts = eng.reconcile("go_ahead", 0.3)
    assert "reconciled" in kinds(acts) and purposes(acts) == ["go_ahead"] and eng.txn.attempts == 1


def test_restart_recovery_sends_result_req_before_handling_first_packet():  # never re-issue a pending TC after restart
    store = MemoryIdStore()
    GsEngine(store).submit("PING", None, 0.0)
    eng2 = GsEngine(store)
    assert eng2.state is State.RECOVER
    acts = eng2.on_packet(ack(0), 5.0)
    assert purposes(acts) == ["result_req"] and eng2.state is State.WAIT_DONE


def test_pending_record_defaults_when_fields_missing():  # old/partial ID store files load with safe defaults
    store = MemoryIdStore({"version": 1, "next_id": 4, "pending": {"id": 3, "type": 1, "payload_hex": "01"}})
    eng = GsEngine(store)
    assert eng.next_id == 4 and eng.txn.kind == "TC"
    assert (eng.txn.attempts, eng.txn.result_reqs, eng.txn.stored) == (0, 0, False)


def test_id_store_format_version_and_defaults(tmp_path):  # ID store schema: version 1, next_id 0, no pending
    expect = {"version": 1, "next_id": 0, "pending": None}
    assert MemoryIdStore().load() == expect
    assert JsonFileIdStore(tmp_path / "none.json").load() == expect
    store = MemoryIdStore()
    ping_engine_with = GsEngine(store)
    ping_engine_with.submit("PING", None, 0.0)
    assert store.load()["version"] == 1 and store.load()["next_id"] == 1


def test_tc_payload_length_limits():  # TC payload must be 1..100 bytes
    for ok in (b"\x01", bytes([1]) + bytes(99)):
        assert GsEngine(MemoryIdStore()).submit("TC", ok, 0.0)[0].kind == "submitted"
    for bad in (b"", bytes([1]) + bytes(100)):
        assert GsEngine(MemoryIdStore()).submit("TC", bad, 0.0)[0].kind == "rejected"


def test_json_store_is_fsynced_and_leaks_no_fd(tmp_path, monkeypatch):  # durability of the write-ahead ID store
    calls = []
    real = os.fsync
    monkeypatch.setattr(os, "fsync", lambda fd: (calls.append(fd), real(fd))[1])
    st = JsonFileIdStore(tmp_path / "ids.json")
    st.save({"version": 1, "next_id": 1, "pending": None})
    assert len(calls) == 2  # file + directory
    before = len(os.listdir("/proc/self/fd"))
    for _ in range(20):
        st.save({"version": 1, "next_id": 1, "pending": None})
    assert len(os.listdir("/proc/self/fd")) == before


# ---------------------------------------------------------------- codec
def test_icd_numeric_constants():  # packet types and error codes are fixed by the ICD
    assert [int(t) for t in PacketType] == [1, 2, 3, 4, 5, 6, 7, 8]
    assert [int(e) for e in ErrorCode] == list(range(0x17))
    assert ErrorCode.HEARTBEAT_MISSING == 0x11 and ErrorCode.UNCERTAIN_RECOVERY == 0x14
    assert ErrorCode.INVALID_CHARACTER == 0x0A and ErrorCode.CAN_BUS_OFF == 0x10 and ErrorCode.INVALID_PARAMETER == 0x15


def test_hamming_odd_byte_count_is_rejected():  # a half codeword must raise HammingError, not IndexError
    with pytest.raises(ValueError):
        hamming_decode(b"\x00\x00\x00")


def test_hamming_impossible_syndrome_is_rejected_not_corrected():  # 3-bit damage with syndrome > 12 must be refused
    def syndrome(w):
        s = 0
        for pos in range(1, 13):
            if (w >> (pos - 1)) & 1:
                s ^= pos
        return s
    hits = [w for w in range(0x2000) if bin(w).count("1") & 1 and syndrome(w) > 12]
    assert hits
    for w in hits:
        with pytest.raises(ValueError):
            hamming_decode_word(w)


def test_hamming_corrects_every_single_bit_flip():  # SECDED: any single flip in 13 bits is repaired and reported
    for v in (0x00, 0x5A, 0xFF):
        w = hamming_encode_byte(v)
        for bit in range(13):
            assert hamming_decode_word(w ^ (1 << bit)) == (v, True)


def test_encoded_packet_is_immutable():  # fault injectors must use replace(), never mutate in place
    p = encode_packet(1, 0, b"\x01")
    with pytest.raises(Exception):
        p.msg_id = 5
    assert isinstance(p, EncodedPacket)


def test_stream_timeout_drops_exactly_one_byte_and_restarts_timer():  # ICD 2 s partial-packet timeout
    sp = StreamParser(timeout_s=2.0)
    sp.feed(b"\x02\x02\x00\x00\x05", now=0.0)  # incomplete; 2nd byte is a SOF that must be kept
    ev = sp.tick(now=2.0)
    assert [e.error for e in ev] == [ErrorCode.MESSAGE_TIMEOUT] and sp.pending == 4
    assert sp.tick(now=2.5) == []  # timer restarted at 2.0 because bytes remain
    assert [e.error for e in sp.tick(now=4.0)] == [ErrorCode.MESSAGE_TIMEOUT]


# ---------------------------------------------------------------- messages
def test_housekeeping_field_offsets():  # every field of the 27-byte record sits at its ICD offset
    p = bytes([2, 1, 0x03]) + (1).to_bytes(4, "big") + (2).to_bytes(4, "big") + (3).to_bytes(4, "big") \
        + (4).to_bytes(4, "big") + (5).to_bytes(4, "big") + (0x0102).to_bytes(2, "big") + bytes([7, 8])
    hk = M.decode_housekeeping(p)
    assert (hk["node_id"], hk["node"], hk["health"], hk["health_name"]) == (2, "Nano", 1, "degraded")
    assert hk["last_error"] == 3 and hk["last_error_name"] == M.error_name(3)
    assert [hk[k] for k in ("reset_count", "resend_count", "faulty_message_count", "fec_corrected_count",
                            "storage_error_count")] == [1, 2, 3, 4, 5]
    assert (hk["buffer_used"], hk["can_tec"], hk["can_rec"]) == (0x0102, 7, 8)
    assert M.decode_housekeeping(bytes([1, 0]) + bytes(25))["health_name"] == "healthy"
    assert M.decode_housekeeping(bytes([1, 2]) + bytes(25))["health_name"] == "error"


def test_build_housekeeping_roundtrip_and_defaults():  # build/decode are inverse; default node is the STM32
    d = M.decode_housekeeping(M.build_housekeeping())
    assert d["node_id"] == 1 and d["health"] == 0 and d["can_tec"] == 0 and d["buffer_used"] == 0
    d = M.decode_housekeeping(M.build_housekeeping(2, 1, 9, 10, 11, 12, 13, 14, 515, 16, 17))
    assert (d["node_id"], d["health"], d["last_error"], d["reset_count"], d["resend_count"]) == (2, 1, 9, 10, 11)
    assert (d["faulty_message_count"], d["fec_corrected_count"], d["storage_error_count"]) == (12, 13, 14)
    assert (d["buffer_used"], d["can_tec"], d["can_rec"]) == (515, 16, 17)


def test_nack_decode_returns_code_and_name():  # operator sees the ICD name of the NACK code
    assert M.decode_nack(b"\x07") == (7, M.error_name(7))
    assert M.decode_nack(b"\x00")[0] == 0


def test_nack_policy_table_matches_decisions():  # which NACK codes may be retried automatically is a safety decision
    retry, wait, op, hard, refused = M.NACK_RETRY, M.NACK_WAIT, M.NACK_OPERATOR, M.NACK_NO_RETRY, M.NACK_REFUSED
    expect = {1: retry, 2: retry, 3: retry, 4: retry, 9: retry, 0x0B: retry, 7: wait, 0x12: op, 0x13: hard,
              0x16: hard, 5: refused, 6: refused, 0x0A: refused, 0x0F: refused, 0x15: refused}
    for code, pol in expect.items():
        assert M.nack_policy(code) == pol, hex(code)
    assert M.nack_policy(0x08) == hard and M.nack_policy(0x7F) == hard  # unknown codes: never auto-retry


def test_done_get_status_field_offsets():  # GET_STATUS result: health, flags, uptime(2), buffer(2)
    info = M.decode_done(bytes([0, 2, 1, 2, 0x01, 0x02, 0x03, 0x04]))
    assert info.fields == {"health": 1, "flags": 2, "uptime_s": 0x0102, "buffer_occupancy": 0x0304}
    assert info.warnings == []
    bad = M.decode_done(bytes([0, 2, 1, 2, 3]))  # wrong length is flagged, not guessed
    assert bad.warnings and "raw" in bad.fields


def test_done_ping_with_unexpected_data_warns():  # PING must have an empty result; extra bytes are reported
    assert M.decode_done(bytes([0, 1])).warnings == []
    assert M.decode_done(bytes([0, 1, 9])).warnings


def test_test_data_done_with_wrong_length_is_unverified():  # bad TEST_DATA result size must fail verification
    info = M.decode_done(bytes([0, 0, 0, 4]), "A1bZ")
    assert info.verified is False and info.warnings


def test_housekeeping_notify_carries_msg_id_ff():  # operator log keys housekeeping on MSG_ID FF
    eng = GsEngine(MemoryIdStore())
    acts = eng.on_packet(pkt(PacketType.TM, 0xFF, M.build_housekeeping()), 0.0)
    assert acts[0].data["msg_id"] == 0xFF

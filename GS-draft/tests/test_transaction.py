"""Transaction engine scenarios (engine <-> virtual STM32 on a virtual clock)."""
import json
import os
import random

import pytest

from gs import messages as M
from gs.codec import (ErrorCode, PacketType, build_packet, decode_packet, from_hex, hexs)
from gs.sim_stm32 import SimStm32, run_scenario
from gs.transaction import (GsEngine, IdStoreError, JsonFileIdStore, MemoryIdStore, Notify, Send, State,
                            TimingConfig)


def engine_at(next_id=0, **kw):
    return GsEngine(MemoryIdStore({"version": 1, "next_id": next_id, "pending": None}), **kw)


def pkt(ptype, mid, payload=b""):
    return decode_packet(build_packet(ptype, mid, payload))


def sends(acts):
    return [a for a in acts if isinstance(a, Send)]


def kinds(acts):
    return [a.kind for a in acts if isinstance(a, Notify)]


# ------------------------------------------------------------------ happy paths
def test_happy_path_set_output_matches_icd_bytes():
    eng, sim = engine_at(1), SimStm32()
    res = run_scenario(eng, sim, [(0.0, "submit", "SET_OUTPUT", [0, 1])])
    assert res.sent[0][1] == from_hex("02 01 01 00 03 00 1E 00 00 10 07 DE A2 03")
    assert res.sent_purposes() == ["submit"]
    assert eng.state is State.IDLE and eng.last_outcome == "success"
    done = res.find("done")[0].data["done"]
    assert done.ok and done.fields == {"output_id": 0, "state": 1}
    assert sim.outputs[0] == 1 and len(sim.executions) == 1
    assert "ack_stored" in res.kinds()
    assert res.states() == ["WAIT_ACK_STORED", "WAIT_DONE", "IDLE"]
    assert eng.counters.tx == 1 and eng.counters.rx == 2 and eng.counters.retries == 0


def test_get_output_reads_back_state():
    eng, sim = engine_at(), SimStm32()
    res = run_scenario(eng, sim, [(0.0, "submit", "SET_OUTPUT", [0, 1]), (3.0, "submit", "GET_OUTPUT", [0])])
    last = res.find("done")[-1].data["done"]
    assert last.cmd == 4 and last.fields == {"output_id": 0, "state": 1}


def test_test_data_a1bz_with_crc_check():
    eng, sim = engine_at(2), SimStm32()
    res = run_scenario(eng, sim, [(0.0, "submit", "TEST_DATA", "A1bZ")])
    assert res.sent[0][1] == from_hex("02 07 02 00 04 14 84 13 04 06 18 05 50 63 89 03")
    done = res.find("done")[0].data["done"]
    assert done.data == from_hex("00 04 F8 8A") and done.cmd == 0
    assert done.verified is True and done.fields["crc"] == 0xF88A
    assert eng.last_outcome == "success"


def test_test_data_100_chars():
    eng, sim = engine_at(3), SimStm32()
    res = run_scenario(eng, sim, [(0.0, "submit", "TEST_DATA", "0123456789" * 10)])
    assert len(res.sent[0][1]) == 208
    assert res.find("done")[0].data["done"].fields["crc"] == 0xE331


def test_test_data_mismatch_is_flagged():
    eng = engine_at()
    eng.submit("TEST_DATA", "A1bZ", 0.0)
    acts = eng.on_packet(pkt(PacketType.DONE, 0, from_hex("00 00 00 04 F8 8B")), 0.5)
    assert eng.last_outcome == "test_data_mismatch" and eng.state is State.IDLE
    assert "INTEGRITY" in [a for a in acts if isinstance(a, Notify) and a.kind == "done"][0].text


@pytest.mark.parametrize("bad", ["", "a" * 101, "hello world", "ab_c", "äb", "A\n"])
def test_test_data_validation(bad):
    with pytest.raises(ValueError):
        M.validate_test_data(bad)
    eng = engine_at()
    acts = eng.submit("TEST_DATA", bad, 0.0)
    assert kinds(acts) == ["rejected"] and not sends(acts) and eng.next_id == 0


# ------------------------------------------------------------------ losses
def test_lost_ack_stored_resends_same_id_and_gets_duplicate_ack():
    eng, sim = engine_at(), SimStm32(lose_ack_stored_n=1, done_delay=3.0)
    res = run_scenario(eng, sim, [(0.0, "submit", "SET_OUTPUT", [0, 1])])
    assert res.sent_purposes() == ["submit", "resend"]
    assert res.sent[0][1] == res.sent[1][1]  # identical packet, same MSG_ID
    assert [n.data["status"] for n in res.find("ack_stored")] == [1]  # duplicate accepted
    assert len(sim.executions) == 1 and sim.stats["duplicates"] == 1
    assert eng.last_outcome == "success" and eng.counters.retries == 1 and eng.counters.timeouts == 1


def test_lost_ack_but_done_arrives_first_is_accepted():
    eng, sim = engine_at(), SimStm32(lose_ack_stored_n=1, done_delay=0.5)
    res = run_scenario(eng, sim, [(0.0, "submit", "PING")])
    assert res.sent_purposes() == ["submit"] and eng.last_outcome == "success"


def test_lost_done_triggers_result_req():
    eng, sim = engine_at(), SimStm32(lose_done_n=1)
    res = run_scenario(eng, sim, [(0.0, "submit", "SET_OUTPUT", [0, 1])])
    assert res.sent_purposes() == ["submit", "result_req"]
    t_rr = res.sent[1][0]
    assert 5.0 <= t_rr <= 5.2
    assert res.sent[1][1] == from_hex("02 08 00 00 00 5B C5 03")[:5] + res.sent[1][1][5:] and res.sent[1][1][1:3] == b"\x08\x00"
    assert eng.last_outcome == "success" and len(sim.executions) == 1


def test_corrupt_replies_count_as_no_answer():
    eng, sim = engine_at(), SimStm32(corrupt_reply=2)  # ACK_STORED and DONE both arrive with a bad CRC
    res = run_scenario(eng, sim, [(0.0, "submit", "PING")])
    assert eng.counters.rx_errors == 2 and "rx_error" in res.kinds()
    assert res.sent_purposes()[:2] == ["submit", "resend"]
    assert eng.last_outcome == "success" and len(sim.executions) == 1


# ------------------------------------------------------------------ NACKs
def _corrupt_first(t, p, purpose):
    return (p.replace(crc=p.crc ^ 1) if purpose == "submit" else p).to_bytes()


def test_nack_01_retries_same_id_immediately():
    eng, sim = engine_at(), SimStm32()
    res = run_scenario(eng, sim, [(0.0, "submit", "SET_OUTPUT", [0, 1])], tx_hook=_corrupt_first)
    assert res.sent_purposes() == ["submit", "retry_nack"]
    assert res.sent[1][0] < 1.0  # immediate, not after the 2 s timeout
    assert eng.counters.nacks == 1 and eng.last_outcome == "success" and len(sim.executions) == 1


def test_nack_02_double_bit_hamming_retries():
    def hook(t, p, purpose):
        if purpose == "submit":
            enc = bytearray(p.enc_payload)
            enc[1] ^= 0x03  # two bits in one codeword
            return p.replace(enc_payload=bytes(enc)).to_bytes()
        return p.to_bytes()

    eng, sim = engine_at(), SimStm32()
    res = run_scenario(eng, sim, [(0.0, "submit", "SET_OUTPUT", [0, 1])], tx_hook=hook)
    assert res.sent_purposes() == ["submit", "retry_nack"] and eng.last_outcome == "success"


def test_nack_07_busy_waits_then_retries():
    eng, sim = engine_at(), SimStm32(busy_for=3.0)
    res = run_scenario(eng, sim, [(0.0, "submit", "PING")])
    assert res.sent_purposes() == ["submit", "resend", "resend"]
    assert [round(t) for t, _, _ in res.sent] == [0, 2, 4]  # waited between attempts
    assert "WAIT_RETRY" in res.states() and eng.last_outcome == "success"
    assert eng.counters.nacks == 2 and len(sim.executions) == 1


@pytest.mark.parametrize("code", [0x13, 0x16])
def test_nack_13_16_no_retry_and_blocked(code):
    eng = engine_at()
    eng.submit("PING", None, 0.0)
    acts = eng.on_packet(pkt(PacketType.NACK, 0, bytes([code])), 0.1)
    assert not sends(acts) and eng.state is State.UNCERTAIN and "uncertain" in kinds(acts)
    assert eng.tick(100.0) == []  # stays blocked, no timers
    assert kinds(eng.submit("PING", None, 101.0)) == ["blocked"]
    assert eng.counters.retries == 0


def test_nack_12_needs_operator_go_ahead():
    eng = engine_at()
    first = sends(eng.submit("PING", None, 0.0))[0]
    acts = eng.on_packet(pkt(PacketType.NACK, 0, bytes([0x12])), 0.1)
    assert eng.state is State.WAIT_OPERATOR and not sends(acts)
    assert eng.tick(50.0) == [] and kinds(eng.submit("PING", None, 50.0)) == ["blocked"]
    acts = eng.reconcile("go_ahead", 60.0)
    assert sends(acts)[0].packet.to_bytes() == first.packet.to_bytes() and eng.state is State.WAIT_ACK_STORED
    eng2 = engine_at()
    eng2.submit("PING", None, 0.0)
    eng2.on_packet(pkt(PacketType.NACK, 0, bytes([0x12])), 0.1)
    eng2.reconcile("cancel", 1.0)
    assert eng2.state is State.IDLE and eng2.next_id == 1


def test_nack_06_first_attempt_is_a_refusal_not_uncertainty():
    eng = engine_at()
    eng.submit("PING", None, 0.0)
    eng.on_packet(pkt(PacketType.NACK, 0, bytes([0x06])), 0.1)
    assert eng.state is State.IDLE and eng.last_outcome == "refused"


def test_device_result_04_is_uncertain_and_late_done_resolves():
    eng = engine_at()
    eng.submit("SET_OUTPUT", [0, 1], 0.0)
    acts = eng.on_packet(pkt(PacketType.DONE, 0, from_hex("04 03 14")), 0.5)
    assert eng.state is State.UNCERTAIN and "uncertain" in kinds(acts)
    eng.on_packet(pkt(PacketType.DONE, 0, from_hex("00 03 00 01")), 9.0)
    assert eng.state is State.IDLE and eng.last_outcome == "success"


def test_confirmed_failure_only_from_verified_done_03():
    eng = engine_at()
    eng.submit("SET_OUTPUT", [0, 1], 0.0)
    eng.on_packet(pkt(PacketType.DONE, 0, from_hex("03 03 0D")), 0.5)
    assert eng.last_outcome == "confirmed_failure" and eng.state is State.IDLE


# ------------------------------------------------------------------ silence / give-up
def test_silence_ends_uncertain_after_three_result_reqs_and_blocks():
    eng, sim = engine_at(), SimStm32(go_silent=True)
    res = run_scenario(eng, sim, [(0.0, "submit", "SET_OUTPUT", [0, 1])])
    assert res.sent_purposes() == ["submit", "resend", "resend", "resend", "result_req", "result_req", "result_req"]
    assert eng.state is State.UNCERTAIN and eng.last_outcome == "uncertain"
    assert res.find("uncertain")[0].data["outcome"] == "uncertain" and "confirmed_failure" not in res.states()
    assert 13.9 <= res.end_time <= 14.5 and eng.counters.result_reqs == 3
    assert len(sim.executions) == 1  # it did run: silence is not failure
    assert kinds(eng.submit("PING", None, 20.0)) == ["blocked"]
    acts = eng.reconcile("executed", 21.0, "saw the LED")
    assert eng.state is State.IDLE and eng.last_outcome == "operator_executed"
    assert sends(eng.submit("PING", None, 22.0))[0].packet.msg_id == 1  # old ID never reused


def test_busy_answers_keep_waiting_until_60_s_then_uncertain():
    eng, sim = engine_at(), SimStm32(done_delay=10_000.0)  # accepted, never finishes: RESULT_REQ -> NACK 07
    res = run_scenario(eng, sim, [(0.0, "submit", "PING")], duration=120.0)
    assert eng.state is State.UNCERTAIN
    t_unc = [t for t, a in res.actions if isinstance(a, Notify) and a.kind == "uncertain"][0]
    assert 60.0 <= t_unc <= 61.0
    assert eng.counters.result_reqs > 3  # busy counted as an answer, so no give-up after 3
    assert "60" in res.find("uncertain")[0].data["reason"]


def test_reconcile_requery_and_resend():
    eng, sim = engine_at(), SimStm32(go_silent=True)
    res = run_scenario(eng, sim, [(0.0, "submit", "PING")])
    assert eng.state is State.UNCERTAIN
    sim.go_silent = False
    res2 = run_scenario(eng, sim, [(30.0, "reconcile", "requery")], start=30.0)
    assert eng.state is State.IDLE and eng.last_outcome == "success" and len(sim.executions) == 1
    eng_b, sim_b = engine_at(), SimStm32(go_silent=True)
    run_scenario(eng_b, sim_b, [(0.0, "submit", "PING")])
    sim_b.go_silent = False
    run_scenario(eng_b, sim_b, [(30.0, "reconcile", "resend")], start=30.0)
    assert eng_b.last_outcome == "success" and [i for i, _ in sim_b.executions] == [0, 1]


# ------------------------------------------------------------------ persistence
def test_id_persistence_across_restart_with_json_file(tmp_path):
    path = tmp_path / "ids.json"
    eng, sim = GsEngine(JsonFileIdStore(path)), SimStm32()
    run_scenario(eng, sim, [(0.0, "submit", "PING"), (2.0, "submit", "PING")])
    assert json.loads(path.read_text())["next_id"] == 2
    eng2 = GsEngine(JsonFileIdStore(path))  # restart
    assert eng2.next_id == 2 and eng2.state is State.IDLE
    assert sends(eng2.submit("PING", None, 0.0))[0].packet.msg_id == 2
    assert os.listdir(tmp_path) == ["ids.json"]  # no temp files left behind


def test_pending_transaction_is_reconciled_with_result_req_after_restart(tmp_path):
    path = tmp_path / "ids.json"
    sim = SimStm32()
    eng = GsEngine(JsonFileIdStore(path))
    first = sends(eng.submit("SET_OUTPUT", [0, 1], 0.0))[0]
    sim.handle(first.packet.to_bytes(), 0.0)  # the STM32 got it; the PC "crashes" before any reply
    assert json.loads(path.read_text())["pending"]["state"] == "WAIT_ACK_STORED"
    eng2 = GsEngine(JsonFileIdStore(path))
    assert eng2.state is State.RECOVER and kinds(eng2.submit("PING", None, 1.0)) == ["blocked"]
    res = run_scenario(eng2, sim, [(10.0, "start")], start=10.0)
    assert res.sent_purposes() == ["result_req"]  # not re-issued
    assert eng2.last_outcome == "success" and len(sim.executions) == 1
    assert json.loads(path.read_text())["pending"] is None and json.loads(path.read_text())["next_id"] == 1


def test_uncertain_state_survives_restart():
    store = MemoryIdStore()
    eng = GsEngine(store)
    eng.submit("PING", None, 0.0)
    eng.on_packet(pkt(PacketType.NACK, 0, bytes([0x13])), 0.1)
    eng2 = GsEngine(store)
    assert eng2.state is State.UNCERTAIN and eng2.next_id == 1


def test_corrupt_id_file_is_an_error_not_a_silent_reset(tmp_path):
    path = tmp_path / "ids.json"
    path.write_text("{not json")
    with pytest.raises(IdStoreError):
        GsEngine(JsonFileIdStore(path))


def test_no_wrap_past_fe():
    store = MemoryIdStore({"version": 1, "next_id": 0xFE, "pending": None})
    eng, sim = GsEngine(store), SimStm32()
    res = run_scenario(eng, sim, [(0.0, "submit", "PING")])
    assert res.sent[0][1][2] == 0xFE and eng.last_outcome == "success"
    acts = eng.submit("PING", None, 10.0)
    assert kinds(acts) == ["session_exhausted"] and not sends(acts)
    assert eng.next_id == 0xFF and GsEngine(store).next_id == 0xFF  # also after a restart
    assert kinds(GsEngine(store).submit("PING", None, 0.0)) == ["session_exhausted"]


# ------------------------------------------------------------------ robustness
def test_wrong_id_done_ignored_and_reported():
    eng = engine_at(4)
    eng.submit("PING", None, 0.0)
    acts = eng.on_packet(pkt(PacketType.DONE, 9, from_hex("00 01")), 0.5)
    assert kinds(acts) == ["wrong_id"] and eng.state is State.WAIT_ACK_STORED
    assert eng.counters.ignored == 1
    acts = eng.on_packet(pkt(PacketType.ACK_STORED, 7, b"\x00"), 0.6)
    assert kinds(acts) == ["wrong_id"] and eng.state is State.WAIT_ACK_STORED
    eng.on_packet(pkt(PacketType.DONE, 4, from_hex("00 01")), 0.7)
    assert eng.state is State.IDLE and eng.last_outcome == "success"


def test_done_for_nothing_pending_and_unexpected_types_do_not_crash():
    eng = engine_at()
    assert kinds(eng.on_packet(pkt(PacketType.DONE, 0, from_hex("00 01")), 0.0)) == ["wrong_id"]
    assert kinds(eng.on_packet(pkt(PacketType.TC, 0, from_hex("01")), 0.0)) == ["unexpected"]
    assert kinds(eng.on_packet(pkt(PacketType.TM, 0xFF, b"\x01\x02"), 0.0)) == ["anomaly"]
    assert kinds(eng.on_packet(pkt(PacketType.ACK_STORED, 0, b"\x07"), 0.0)) == ["anomaly"]
    assert kinds(eng.on_packet(pkt(PacketType.NACK, 0, b""), 0.0)) == ["anomaly"]
    assert eng.state is State.IDLE


def test_done_with_wrong_cmd_is_ignored():
    eng = engine_at()
    eng.submit("SET_OUTPUT", [0, 1], 0.0)
    acts = eng.on_packet(pkt(PacketType.DONE, 0, from_hex("00 01")), 0.5)
    assert kinds(acts) == ["anomaly"] and eng.state is State.WAIT_ACK_STORED


def test_garbage_bytes_are_ignored():
    rnd = random.Random(7)
    garbage = bytes(rnd.randrange(256) for _ in range(300)) + b"\x02\x03\x02\xff\xff\x03"
    eng, sim = engine_at(), SimStm32(done_delay=1.0)
    script = [(0.0, "submit", "SET_OUTPUT", [0, 1]), (0.3, "inject", garbage), (0.6, "inject", b"\x02\x04\x00")]
    res = run_scenario(eng, sim, script)
    assert eng.state is State.IDLE and eng.last_outcome == "success"
    assert len(sim.executions) == 1


def test_status_req_works_in_any_state_and_decodes_housekeeping():
    eng, sim = engine_at(), SimStm32(go_silent=False)
    res = run_scenario(eng, sim, [(0.0, "submit", "PING"), (0.1, "status")])
    assert [p for p in res.sent_purposes()] == ["submit", "status_req"]
    assert res.sent[1][1][1:3] == bytes([PacketType.STATUS_REQ, 0xFF])
    hk = res.find("housekeeping")[0].data["record"]
    assert hk["node"] == "STM32" and hk["health_name"] == "healthy"
    # blocked engines still allow STATUS_REQ
    eng2 = engine_at()
    eng2.submit("PING", None, 0.0)
    eng2.on_packet(pkt(PacketType.NACK, 0, bytes([0x16])), 0.1)
    assert sends(eng2.request_status(1.0))[0].packet.ptype == PacketType.STATUS_REQ


# ------------------------------------------------------------------ messages
def test_decode_done_icd_examples():
    d = M.decode_done(from_hex("00 02 00 01 00 78 00 00"))
    assert d.fields == {"health": 0, "flags": 1, "uptime_s": 120, "buffer_occupancy": 0}
    d = M.decode_done(from_hex("02 03 08"))
    assert not d.ok and d.error_code == 8 and "EXECUTION_ERROR" in d.summary
    d = M.decode_done(from_hex("04 03 14"))
    assert d.result_code == 4 and d.error_code == 0x14
    d = M.decode_done(bytes([0, 5]) + b"".join(i.to_bytes(4, "big") for i in (1, 2, 3, 4, 5)))
    assert [d.fields[k] for k in ("resets", "resends", "faulty_messages", "fec_corrected", "storage_errors")] == [1, 2, 3, 4, 5]
    with pytest.raises(M.MessageError):
        M.decode_done(b"\x00")


def test_housekeeping_reference_record_and_formatter():
    rec = bytes([2, 0, 0, 0, 0, 0, 1]) + bytes(20)
    hk = M.decode_housekeeping(rec)
    assert hk["node"] == "Nano" and hk["reset_count"] == 1
    line = M.format_packet(pkt(PacketType.TM, 0xFF, rec))
    assert line.startswith("RX TM id=FF Nano health=healthy")
    assert M.format_packet(pkt(PacketType.NACK, 1, b"\x01")).startswith("RX NACK id=01 error 01 CRC_ERROR")
    assert "duplicate" in M.format_packet(pkt(PacketType.ACK_STORED, 1, b"\x01"))
    assert "SUCCESS SET_OUTPUT" in M.format_packet(pkt(PacketType.DONE, 1, from_hex("00 03 00 01")))
    with pytest.raises(M.MessageError):
        M.decode_housekeeping(b"\x00" * 26)


def test_command_builders():
    assert M.cmd_ping() == b"\x01" and M.cmd_get_status() == b"\x02"
    assert M.cmd_set_output(0, 1) == b"\x03\x00\x01" and M.cmd_get_output(0) == b"\x04\x00"
    assert M.cmd_get_fault_counters() == b"\x05"
    with pytest.raises(M.MessageError):
        M.build_command("SET_OUTPUT", 0)
    with pytest.raises(M.MessageError):
        M.build_command("SET_OUTPUT", 0, 256)

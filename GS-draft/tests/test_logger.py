import csv
import datetime as dt
import json
import os
import threading

from gs.codec import PacketType, StreamParser, build_packet, encode_packet
from gs.faults import FaultInjector, FaultKind
from gs.logger import EventLogger, export_csv, format_event, read_jsonl


def make(tmp_path, **kw):
    t = dt.datetime(2026, 12, 28, 14, 15, 0)
    return EventLogger(str(tmp_path / "logs"), clock=lambda: t, monotonic=lambda: 123.5, **kw)


def test_session_filename_and_dir_created(tmp_path):
    lg = make(tmp_path)
    assert os.path.basename(lg.path) == "20261228_141500_session.jsonl"
    assert os.path.isdir(tmp_path / "logs")
    lg2 = make(tmp_path)  # same second: no overwrite
    assert lg2.path != lg.path and os.path.basename(lg2.path).startswith("20261228_141500_session")
    lg.close(); lg2.close()


def test_jsonl_round_trip_and_flush(tmp_path):
    lg = make(tmp_path)
    inj = FaultInjector()
    inj.arm(FaultKind.SINGLE_BIT, codeword=0, bit=0)
    enc = encode_packet(PacketType.TC, 1, b"\x03\x00\x01")
    res = inj.apply_tx(enc, 0.0)
    lg.log_tx(enc, res, state="WAIT_ACK", notes="demo")
    ev = StreamParser().feed(build_packet(PacketType.ACK_STORED, 1, b"\x00"))[0]
    lg.log_rx(ev, kind="ack", decoded="stored new", state="WAIT_DONE")
    lg.info("hello")
    # flushed per line: readable without close
    recs = read_jsonl(lg.path)
    assert len(recs) == 3 and lg.count == 3
    tx, rx, info = recs
    assert tx["dir"] == "TX" and tx["type"] == "TC" and tx["msg_id"] == 1
    assert tx["original_hex"] == "03 00 01"
    assert tx["encoded_hex"] == "02 01 01 00 03 00 1E 00 00 10 07 DE A2 03"
    assert tx["sent_hex"] == "02 01 01 00 03 00 1F 00 00 10 07 DE A2 03"
    assert tx["faults"][0]["kind"] == "single_bit" and tx["state"] == "WAIT_ACK" and tx["notes"] == "demo"
    assert tx["ts"].startswith("2026-12-28T14:15:00") and tx["t_mono"] == 123.5
    assert rx["dir"] == "RX" and rx["type"] == "ACK_STORED" and rx["received_hex"].startswith("02 02 01")
    assert rx["corrected"] == 0 and rx["decoded"] == "stored new"
    assert info["dir"] == "INFO" and info["notes"] == "hello"
    for line in open(lg.path, encoding="utf-8"):
        json.loads(line)  # one valid object per line
    lg.close()


def test_lost_message_logged_with_sent_null(tmp_path):
    lg = make(tmp_path)
    inj = FaultInjector()
    inj.arm(FaultKind.LOSE_MESSAGE)
    enc = encode_packet(PacketType.TC, 1, b"\x01")
    rec = lg.log_tx(enc, inj.apply_tx(enc, 0.0))
    assert rec["sent_hex"] is None and rec["faults"][0]["kind"] == "lose_message"
    assert "sent LOST" in format_event(rec)
    lg.close()


def test_rx_error_event_logged(tmp_path):
    lg = make(tmp_path)
    ev = StreamParser().feed(b"\x02\x01\x01\x00\x01\x00\x00\x00\x00\x03")[0]
    rec = lg.log_rx(ev)
    assert not ev.ok and rec["error"] == ev.error.name and rec["error_code"] == int(ev.error)
    lg.close()


def test_format_event_groups_hex(tmp_path):
    lg = make(tmp_path)
    enc = encode_packet(PacketType.TC, 1, b"\x03\x00\x01")
    rec = lg.log_tx(enc, state="WAIT_ACK")
    line = format_event(rec)
    assert "\n" not in line
    assert "02 01 01 00 03 00 1E 00 00 10 07 DE A2 03" in line and "TX" in line and "TC" in line and "id=01" in line
    assert "14:15:00" in line and "state=WAIT_ACK" in line
    big = lg.log_tx(encode_packet(PacketType.TEST_DATA, 3, b"0123456789" * 10))
    assert "(+" in format_event(big, max_hex_bytes=32) and "(+" not in format_event(big, max_hex_bytes=None)
    err = lg.log("RX", "rx_error", received=b"\x02\x01", error=2, corrected=1)
    assert "error=FEC_UNCORRECTABLE(02)" in format_event(err) and "corrected=1" in format_event(err)
    lg.close()


def test_echo_callback(tmp_path):
    lines = []
    lg = make(tmp_path, echo=lines.append)
    lg.info("x")
    assert len(lines) == 1 and "x" in lines[0]
    lg.close()


def test_csv_export(tmp_path):
    lg = make(tmp_path)
    inj = FaultInjector()
    inj.arm(FaultKind.BAD_CRC)
    enc = encode_packet(PacketType.TC, 1, b"\x03\x00\x01")
    lg.log_tx(enc, inj.apply_tx(enc, 0.0), notes="a,b \"quoted\"")
    lg.log("INFO", "info", notes="two\nlines", custom_field=5)
    lg.close()
    out = export_csv(lg.path)
    assert out.endswith(".csv")
    rows = list(csv.DictReader(open(out, newline="", encoding="utf-8-sig")))
    assert len(rows) == 2
    assert rows[0]["encoded_hex"] == "02 01 01 00 03 00 1E 00 00 10 07 DE A2 03"
    assert rows[0]["sent_hex"].endswith("DE A3 03") and "BAD_CRC" in rows[0]["faults"]
    assert rows[0]["notes"] == 'a,b "quoted"' and rows[1]["custom_field"] == "5"
    assert list(rows[0])[:4] == ["ts", "t_mono", "dir", "kind"]


def test_thread_safety_four_threads(tmp_path):
    lg = make(tmp_path)
    n_threads, per = 4, 250
    def work(i):
        for j in range(per):
            lg.log("INFO", "info", msg_id=i, notes=f"thread {i} item {j} " + "x" * 200)
    ts = [threading.Thread(target=work, args=(i,)) for i in range(n_threads)]
    [t.start() for t in ts]
    [t.join() for t in ts]
    lg.close()
    recs = read_jsonl(lg.path)  # raises if any line is interleaved/corrupt
    assert len(recs) == n_threads * per == lg.count
    for i in range(n_threads):
        items = [int(r["notes"].split()[3]) for r in recs if r["msg_id"] == i]
        assert items == list(range(per))  # per-thread order preserved

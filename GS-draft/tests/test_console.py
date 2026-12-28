"""Operator console: run through main() with a fake clock, a virtual STM32 and scripted input."""
import json

import pytest

from gs.console import main
from tests.test_runtime import FakeClock


def run(argv, inputs=None, tmp_path=None):
    clk, lines = FakeClock(), []
    it = iter(inputs or [])

    def ask(prompt):
        try:
            return next(it)
        except StopIteration:
            raise EOFError

    argv = list(argv) + (["--log-dir", str(tmp_path / "logs")] if tmp_path else ["--no-log"])
    rc = main(argv, out=lines.append, clock=clk, sleep=clk.sleep, ask=ask)
    return rc, "\n".join(lines)


def test_do_commands_against_simulator(tmp_path):
    rc, text = run(["--sim", "--do", "ping", "--do", "set_output 0 1", "--do", "test_data A1bZ"], tmp_path=tmp_path)
    assert rc == 0
    assert text.count("=> success") == 3
    # the three ICD reference packets leave the GS byte-for-byte
    assert "02 01 00 00 01 10 07 98 4D 03" in text
    assert "02 01 01 00 03 00 1E 00 00 10 07 DE A2 03" in text
    assert "02 07 02 00 04 14 84 13 04 06 18 05 50 63 89 03" in text


def test_interactive_prompt_and_quit():
    rc, text = run(["--sim", "--no-log"], inputs=["ping", "state", "quit"])
    assert rc == 0 and "=> success" in text and "state=IDLE" in text


def test_bad_input_does_not_crash():
    rc, text = run(["--sim"], inputs=["set_output 0", "set_output 0 300", "nonsense", "test_data bad!", "tc zz", "quit"])
    assert rc == 0
    assert text.count("error:") == 2 and text.count("=> NOT SENT") == 2 and "unknown command" in text


def test_script_pass_and_fail(tmp_path):
    ok = tmp_path / "ok.txt"
    ok.write_text("ping\nexpect outcome success\nexpect executions 1\n")
    bad = tmp_path / "bad.txt"
    bad.write_text("ping\nexpect outcome refused\n")
    assert run(["--sim", "--script", str(ok)])[0] == 0
    rc, text = run(["--sim", "--script", str(bad)])
    assert rc == 1 and "FAIL: expect outcome refused" in text


def test_uncertain_flow_and_reconcile():
    rc, text = run(["--sim"], inputs=["sim go_silent=1", "set_output 0 1", "state", "ping", "executed", "quit"])
    assert "=> UNCERTAIN for id=00" in text
    assert "[blocked]" in text  # ping refused while UNCERTAIN
    assert "reconciled id=00 as EXECUTED" in text.replace("operator ", "")


def test_state_file_survives_restart_and_ids_are_not_reused(tmp_path):
    st = str(tmp_path / "s" / "ids.json")
    run(["--sim", "--state", st, "--do", "ping", "--do", "ping"])
    assert json.load(open(st))["next_id"] == 2
    rc, text = run(["--sim", "--state", st, "--do", "ping"])
    assert "next MSG_ID 02" in text and "TX  TC id=02" in text


def test_new_session_needs_confirmation(tmp_path):
    st = tmp_path / "ids.json"
    run(["--sim", "--state", str(st), "--do", "ping"])
    rc, text = run(["--sim", "--state", str(st), "--new-session", "--do", "state"], inputs=["no"])
    assert rc == 1 and st.exists()
    rc, text = run(["--sim", "--state", str(st), "--new-session", "--do", "state"], inputs=["YES"])
    assert "next MSG_ID 00" in text


def test_corrupt_state_file_refuses_to_start(tmp_path):
    st = tmp_path / "ids.json"
    st.write_text("{not json")
    rc, text = run(["--sim", "--state", str(st), "--do", "ping"])
    assert rc == 2 and "ERROR" in text


def test_fault_flag_and_commands():
    rc, text = run(["--sim", "--fault", "single_bit type=TC id=0 attempt=1 codeword=0 bit=3", "--do", "ping"])
    assert "FAULT INJECTED" in text and "=> success" in text
    rc, text = run(["--sim"], inputs=["fault lose_message type=TC id=0", "fault list", "ping", "fault off", "quit"])
    assert "message lost by fault injection" in text and "OFF" in text


def test_missing_source_and_no_pyserial(monkeypatch):
    rc, text = run([])
    assert rc == 2 and "--sim or --port" in text
    rc, text = run(["--port", "COM99"])
    assert rc == 2 and ("pySerial" in text or "cannot open" in text)


# ------------------------------------------------------------------ regressions from the audit agents
def test_unbalanced_quote_does_not_kill_the_session():
    rc, text = run(["--sim"], inputs=['test_data "abc', "ping", "quit"])
    assert rc == 0 and "error:" in text and "=> success" in text


def test_huge_or_infinite_waits_are_refused():
    rc, text = run(["--sim"], inputs=["listen inf", "listen 99999999999", "wait nan", "quit"])
    assert text.count("seconds must be between") >= 2 and rc == 0


def test_sim_knobs_are_whitelisted():
    rc, text = run(["--sim"], inputs=["sim parser=1", "sim lose_done_n=inf", "ping", "quit"])
    assert "unknown simulator knob" in text and "finite" in text and "=> success" in text


def test_misspelled_fault_options_are_refused():
    rc, text = run(["--sim"], inputs=["fault single_bit ids=1", "fault double_bit bit=3 bit2=3", "fault list", "quit"])
    assert "unknown fault option" in text and "two DIFFERENT bits" in text and "no faults armed" in text


def test_fault_ids_and_types_are_hex_as_printed():
    rc, text = run(["--sim"], inputs=["fault single_bit type=07 id=0A", "quit"])
    assert rc == 0 and "type=07 id=0A" in text


def test_command_numbers_accept_leading_zeros():
    rc, text = run(["--sim", "--do", "set_output 00 01"])
    assert "=> success" in text


def test_msg_and_raw_bypass_the_state_machine():
    rc, text = run(["--sim"], inputs=["msg 08 00", "raw 02 03", "quit"])
    assert "TX  RESULT_REQ id=00 (manual)" in text and "TX  RAW 02 03" in text and rc == 0


def test_busy_for_relative_uses_the_simulators_clock():
    rc, text = run(["--sim", "--fast"], inputs=["sim busy_for=+3", "ping", "quit"])
    assert "NACK" in text and "=> success" in text


def test_list_ports_without_pyserial_is_one_line(monkeypatch):
    import sys
    monkeypatch.setitem(sys.modules, "serial", None)  # makes `import serial` raise ImportError
    rc, text = run(["--list-ports"])
    assert rc == 2 and "pySerial is not installed" in text and "Traceback" not in text


def test_state_file_location_is_printed_and_unwritable_folders_are_reported(tmp_path):
    rc, text = run(["--sim", "--state", str(tmp_path / "a" / "ids.json"), "--do", "state"])
    assert str(tmp_path / "a" / "ids.json") in text
    blocker = tmp_path / "file"
    blocker.write_text("x")
    rc, text = run(["--sim", "--state", str(blocker / "ids.json"), "--do", "ping"])
    assert rc == 2 and "ERROR" in text and "Traceback" not in text


def test_new_session_without_stdin_cancels_and_shows_pending(tmp_path):
    st = tmp_path / "ids.json"
    run(["--sim", "--state", str(st), "--do", "sim go_silent=1", "--do", "ping"])
    rc, text = run(["--sim", "--state", str(st), "--new-session", "--do", "state"], inputs=[])
    assert rc == 1 and "cancelled" in text and st.exists()


def test_unreadable_script_is_reported():
    rc, text = run(["--sim", "--script", "/nonexistent/x.txt"])
    assert rc == 2 and "cannot read the script" in text


def test_port_auto_without_pyserial_is_one_line(monkeypatch):
    import sys
    monkeypatch.setitem(sys.modules, "serial", None)
    rc, text = run(["--port", "auto"])
    assert rc == 2 and "pySerial is not installed" in text and "Traceback" not in text

"""Runtime driver: engine + parser + fault injection + logger + a virtual STM32, all on a fake clock."""
import json

import pytest

from gs.codec import from_hex
from gs.faults import FaultInjector
from gs.logger import EventLogger, read_jsonl
from gs.runtime import LinkError, Runtime
from gs.sim_stm32 import SimLink, SimStm32
from gs.transaction import GsEngine, JsonFileIdStore, MemoryIdStore, State


class FakeClock:
    """Time only moves when somebody sleeps, so a 60 s timeout costs no real time."""

    def __init__(self):
        self.t = 0.0

    def __call__(self):
        return self.t

    def sleep(self, s):
        self.t += s


def make(sim=None, injector=None, logger=None, store=None, verbose=False):
    clk = FakeClock()
    sim = sim or SimStm32()
    lines = []
    rt = Runtime(SimLink(sim, clk), GsEngine(store or MemoryIdStore()), injector=injector, logger=logger,
                 clock=clk, sleep=clk.sleep, out=lines.append, verbose=verbose)
    return rt, sim, clk, lines


def outcomes(rt):
    return [e.data.get("outcome") for e in rt.events if e.data.get("outcome")]


def test_ping_round_trip():
    rt, sim, clk, lines = make()
    rt.submit("PING")
    assert rt.run_until_settled() is State.IDLE
    assert rt.engine.last_outcome == "success"
    assert any("RX ACK_STORED" in l for l in lines) and any("RX DONE" in l for l in lines)
    assert len(sim.executions) == 1


def test_set_output_then_get_output():
    rt, sim, clk, _ = make()
    rt.submit("SET_OUTPUT", [0, 1])
    rt.run_until_settled()
    rt.submit("GET_OUTPUT", [0])
    rt.run_until_settled()
    assert sim.outputs[0] == 1
    assert outcomes(rt) == ["success", "success"]
    assert [e.data["msg_id"] for e in rt.events if e.kind == "submitted"] == [0, 1]


def test_test_data_round_trip_checks_crc_in_done():
    rt, sim, clk, lines = make()
    rt.submit("TEST_DATA", "A1bZ")
    rt.run_until_settled()
    assert rt.engine.last_outcome == "success"


def test_lost_message_is_resent_with_the_same_id():
    inj = FaultInjector()
    inj.arm_spec("lose_message type=TC id=0 attempt=1")
    rt, sim, clk, lines = make(injector=inj)
    rt.submit("PING")
    rt.run_until_settled()
    assert rt.engine.last_outcome == "success"
    assert rt.engine.counters.retries >= 1
    assert len(sim.executions) == 1  # executed once, even though the GS sent it twice
    assert any("message lost by fault injection" in l for l in lines)


def test_single_bit_fault_is_corrected_by_the_stm32():
    inj = FaultInjector()
    inj.arm_spec("single_bit type=TC id=0 attempt=1 codeword=0 bit=3")
    rt, sim, clk, _ = make(injector=inj)
    rt.submit("PING")
    rt.run_until_settled()
    assert rt.engine.last_outcome == "success"
    assert sim.stats["fec_corrected"] == 1


def test_double_bit_in_one_codeword_gives_nack_02_then_retry_succeeds():
    inj = FaultInjector()
    inj.arm_spec("double_bit type=TC id=0 attempt=1 codeword=0 bit=0 bit2=5")
    rt, sim, clk, lines = make(injector=inj)
    rt.submit("PING")
    rt.run_until_settled()
    assert rt.engine.last_outcome == "success"
    assert any("NACK" in l and "02" in l for l in lines)
    assert len(sim.executions) == 1


def test_lost_done_triggers_result_req():
    sim = SimStm32(lose_done_n=1)
    rt, sim, clk, lines = make(sim=sim)
    rt.submit("SET_OUTPUT", [0, 1])
    rt.run_until_settled()
    assert rt.engine.last_outcome == "success"
    assert rt.engine.counters.result_reqs >= 1
    assert len(sim.executions) == 1


def test_silent_stm32_ends_uncertain_and_blocks_new_commands():
    rt, sim, clk, lines = make(sim=SimStm32(go_silent=True))
    rt.submit("PING")
    assert rt.run_until_settled() is State.UNCERTAIN
    rt.submit("PING")  # refused
    assert any("[blocked]" in l for l in lines)
    rt.reconcile("abandon")
    assert rt.engine.state is State.IDLE


def test_status_req_returns_housekeeping():
    rt, sim, clk, lines = make()
    rt.status_req()
    rt.listen(1.0)
    assert any("RX TM" in l for l in lines)
    assert rt.engine.counters.housekeeping == 1


def test_lose_reply_fault_on_rx_path():
    inj = FaultInjector()
    inj.arm_spec("lose_reply type=ACK_STORED id=0")
    rt, sim, clk, lines = make(injector=inj)
    rt.submit("PING")
    rt.run_until_settled()
    assert rt.engine.last_outcome == "success"
    assert any("reply dropped by fault injection" in l for l in lines)


def test_rx_bit_fault_is_corrected_by_our_decoder():
    inj = FaultInjector()
    inj.arm_spec("single_bit where=rx type=DONE id=0 codeword=0 bit=2")
    rt, sim, clk, lines = make(injector=inj)
    rt.submit("PING")
    rt.run_until_settled()
    assert rt.engine.last_outcome == "success"
    assert rt.engine.counters.corrected >= 1


def test_delay_fault_holds_the_frame_back():
    inj = FaultInjector()
    inj.arm_spec("delay type=TC id=0 attempt=1 seconds=1")
    rt, sim, clk, _ = make(injector=inj)
    rt.submit("PING")
    assert rt._delayed and not sim.executions
    rt.run_until_settled()
    assert rt.engine.last_outcome == "success"


def test_logger_records_tx_rx_and_faults(tmp_path):
    inj = FaultInjector()
    inj.arm_spec("single_bit type=TC id=0 attempt=1 codeword=0 bit=3")
    with EventLogger(str(tmp_path)) as lg:
        rt, sim, clk, _ = make(injector=inj, logger=lg)
        rt.submit("PING")
        rt.run_until_settled()
        path = lg.path
    recs = read_jsonl(path)
    tx = [r for r in recs if r["dir"] == "TX"]
    rx = [r for r in recs if r["dir"] == "RX"]
    assert tx and rx
    assert tx[0]["faults"] and tx[0]["sent_hex"] != tx[0]["encoded_hex"]  # corrupted AFTER encoding
    assert any(r["kind"] == "done" for r in rx)
    assert any(r["dir"] == "INFO" and r["kind"] == "state" for r in recs)


def test_restart_with_pending_transaction_asks_result_req_instead_of_resending(tmp_path):
    path = tmp_path / "ids.json"
    # session 1: command goes out, the STM32 never answers, and we "crash" (just stop) mid-transaction
    sim1 = SimStm32(go_silent=True)
    rt1, _, clk1, _ = make(sim=sim1, store=JsonFileIdStore(path))
    rt1.submit("SET_OUTPUT", [0, 1])
    for _ in range(50):
        rt1.pump()
        clk1.sleep(0.01)
    assert json.loads(path.read_text())["pending"]["id"] == 0
    # session 2: same state file, a responsive STM32 that already executed the command
    sim2 = SimStm32()
    rt2, _, clk2, lines2 = make(sim=sim2, store=JsonFileIdStore(path))
    rt2.start()
    rt2.run_until_settled()
    assert any("[recovered]" in l for l in lines2)
    assert not sim2.executions  # the command was NOT re-executed
    assert rt2.engine.next_id == 1  # and the ID is not reused


def test_link_failure_raises_linkerror_and_state_stays_pending(tmp_path):
    class DeadLink:
        def write(self, d):
            raise OSError("device unplugged")

        def read_available(self):
            return b""

    clk = FakeClock()
    store = JsonFileIdStore(tmp_path / "ids.json")
    rt = Runtime(DeadLink(), GsEngine(store), clock=clk, sleep=clk.sleep, out=lambda s: None)
    with pytest.raises(LinkError):
        rt.submit("PING")
    assert json.loads((tmp_path / "ids.json").read_text())["pending"]["id"] == 0


# ------------------------------------------------------------------ findings from the audit agents
def test_noise_bytes_are_reported_not_silent():
    rt, sim, clk, lines = make()
    rt.link._heap.append((0.0, 1, b"\x55\x55\x55"))  # three bytes with no start byte, e.g. wrong baud rate
    rt.pump()
    assert any("NOISE" in l and "3 byte" in l for l in lines)


def test_failed_write_is_logged_as_failed_not_as_sent(tmp_path):
    class DeadLink:
        def write(self, d):
            raise OSError("device unplugged")

        def read_available(self):
            return b""

    clk = FakeClock()
    with EventLogger(str(tmp_path)) as lg:
        rt = Runtime(DeadLink(), GsEngine(MemoryIdStore()), logger=lg, clock=clk, sleep=clk.sleep, out=lambda s: None)
        with pytest.raises(LinkError):
            rt.submit("PING")
        path = lg.path
    tx = [r for r in read_jsonl(path) if r["dir"] == "TX"]
    assert tx and "WRITE FAILED" in tx[0]["notes"]


def test_a_long_stall_does_not_expire_every_timer():
    """Laptop sleep / debugger pause: the clock jumps 10 minutes. The engine must not give up at once."""
    rt, sim, clk, lines = make(sim=SimStm32(done_delay=0.5))
    rt.submit("PING")
    clk.t += 600.0  # the machine "slept"
    rt.pump()
    assert rt.engine.state is not State.UNCERTAIN
    rt.run_until_settled()
    assert rt.engine.last_outcome == "success"


def test_unwritable_state_folder_rejects_the_command_and_sends_nothing(tmp_path):
    class BrokenStore(MemoryIdStore):
        def save(self, data):
            raise OSError("disk full")

    rt, sim, clk, lines = make(store=BrokenStore())
    rt.submit("PING")
    assert rt.engine.state is State.IDLE and rt.engine.next_id == 0
    assert any("cannot save the MSG_ID file" in l for l in lines) and not sim.stats["rx"]


def test_undefined_done_result_code_blocks_instead_of_releasing():
    from gs.codec import build_packet, decode_packet
    rt, sim, clk, lines = make(sim=SimStm32(go_silent=True))  # the real reply never comes; we inject our own
    rt.submit("PING")
    rt.engine.on_packet(decode_packet(build_packet(2, 0, b"\x00")), rt.now())  # ACK_STORED
    done = decode_packet(build_packet(4, 0, bytes([0x7F, 0x01, 0x00])))  # RESULT_CODE 7F is not in the ICD
    rt._execute(rt.engine.on_packet(done, rt.now()))
    assert rt.engine.state is State.UNCERTAIN
    assert rt.engine.last_outcome == "uncertain"

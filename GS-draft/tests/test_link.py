"""Link tests. No hardware: loopback and a fake pySerial module."""
import sys
import types

from gs.link import LoopbackLink, SerialLink


def test_loopback_pair_is_two_ended():
    a, b = LoopbackLink.pair()
    a.write(b"abc")
    assert a.read_available() == b"" and b.read_available() == b"abc"


def test_serial_link_opens_port_with_icd_settings(monkeypatch):
    calls = {}

    class FakeSerial:
        in_waiting = 0

        def __init__(self):
            calls["order"] = []

        def __setattr__(self, k, v):  # remember every setting and the moment open() is called
            if k != "in_waiting":
                calls[k] = v
                calls.setdefault("order", []).append(k)
            object.__setattr__(self, k, v)

        def open(self): calls.setdefault("order", []).append("OPEN")
        def reset_input_buffer(self): calls["flushed"] = True
        def write(self, d): calls["written"] = d
        def flush(self): pass
        def read(self, n): return b""
        def close(self): calls["closed"] = True

    fake = types.SimpleNamespace(Serial=FakeSerial, PARITY_NONE="N", PARITY_EVEN="E", PARITY_ODD="O",
                                 EIGHTBITS=8, STOPBITS_ONE=1, STOPBITS_TWO=2)
    monkeypatch.setitem(sys.modules, "serial", fake)
    link = SerialLink("COM5", settle_s=0)
    link.write(b"\x02")
    link.close()
    assert (calls["port"], calls["baudrate"], calls["bytesize"], calls["parity"], calls["stopbits"]) == ("COM5", 115200, 8, "E", 1)
    assert calls["written"] == b"\x02" and calls["closed"] and calls["flushed"]
    assert calls["dtr"] is False and calls["rts"] is False
    assert calls["order"].index("dtr") < calls["order"].index("OPEN")  # DTR/RTS lowered BEFORE the port opens

"""Byte links for the ground station: a real serial port and an in-memory loopback.

A link only moves bytes. Framing, retries and faults live in other modules, so the same logic
runs against the ST-LINK virtual COM port, a loopback, or a simulated STM32.
"""
from __future__ import annotations

import threading
import time
from collections import deque
from typing import List, Optional, Tuple

ST_VID = 0x0483  # STMicroelectronics (ST-LINK virtual COM port shows up with this vendor ID)


class Link:
    name = "link"

    def write(self, data: bytes) -> None:  # pragma: no cover - interface
        raise NotImplementedError

    def read_available(self) -> bytes:  # pragma: no cover - interface
        """Return the bytes that have arrived (possibly b'') without blocking."""
        raise NotImplementedError

    def close(self) -> None:
        pass


class SerialLink(Link):
    """UART over a COM port (pySerial). ICD v1.0 settings: 115200 baud, 8 data bits, even parity, 1 stop bit."""

    def __init__(self, port: str, baudrate: int = 115200, parity: str = "E", stopbits: float = 1, timeout: float = 0.0,
                 settle_s: float = 0.3):
        import serial  # imported here so the rest of the package works without pySerial installed

        if not hasattr(serial, "Serial"):  # the PyPI package "serial" is a different library
            raise ImportError("wrong 'serial' package installed: pip uninstall serial; pip install pyserial")

        parity_map = {"N": serial.PARITY_NONE, "E": serial.PARITY_EVEN, "O": serial.PARITY_ODD}
        self.name = port
        # Create the port object UNOPENED, set everything, and only then open it. Reason: on many USB-serial
        # adapters opening the port pulses DTR/RTS, which can reset the board that is wired to them
        # (pySerial issue #729). Setting dtr/rts to False first lowers (not removes) that risk.
        ser = serial.Serial()
        ser.port = port
        ser.baudrate = baudrate
        ser.bytesize = serial.EIGHTBITS
        ser.parity = parity_map[parity.upper()]
        ser.stopbits = serial.STOPBITS_ONE if stopbits == 1 else serial.STOPBITS_TWO
        ser.timeout = timeout  # 0 = non-blocking reads
        ser.write_timeout = 1.0
        ser.dtr = False
        ser.rts = False
        ser.open()
        time.sleep(settle_s)  # let the ST-LINK re-configure its UART after the open
        ser.reset_input_buffer()  # throw away anything the board said before we started listening
        self._ser = ser

    def write(self, data: bytes) -> None:
        self._ser.write(data)
        self._ser.flush()  # waits until the OS has handed the bytes to the USB driver

    def read_available(self) -> bytes:
        n = self._ser.in_waiting
        return self._ser.read(n) if n else b""

    def reset_input_buffer(self) -> None:
        self._ser.reset_input_buffer()

    def close(self) -> None:
        self._ser.close()


class LoopbackLink(Link):
    """In-memory link. Use `LoopbackLink.echo()` (TX comes straight back) or `LoopbackLink.pair()` (two ends)."""

    def __init__(self, name: str = "loopback"):
        self.name = name
        self._rx: deque = deque()
        self._lock = threading.Lock()
        self._peer: Optional["LoopbackLink"] = self  # echo by default

    @classmethod
    def echo(cls) -> "LoopbackLink":
        return cls("loopback-echo")

    @classmethod
    def pair(cls) -> Tuple["LoopbackLink", "LoopbackLink"]:
        a, b = cls("loopback-a"), cls("loopback-b")
        a._peer, b._peer = b, a
        return a, b

    def write(self, data: bytes) -> None:
        peer = self._peer
        with peer._lock:
            peer._rx.extend(data)

    def read_available(self) -> bytes:
        with self._lock:
            data = bytes(self._rx)
            self._rx.clear()
        return data


def list_serial_ports() -> List[Tuple[str, str, bool]]:
    """Return (device, description, looks_like_st_link) for every serial port pySerial can see."""
    from serial.tools import list_ports

    return [(p.device, p.description, p.vid == ST_VID) for p in list_ports.comports()]


def find_st_link_port() -> Optional[str]:
    """First port with the ST vendor ID, or None. With several boards connected, choose the port yourself."""
    for device, _desc, is_st in list_serial_ports():
        if is_st:
            return device
    return None

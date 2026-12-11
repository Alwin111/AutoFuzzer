"""Protocol profiles (spec section 6 final per-profile table)."""
from __future__ import annotations
from dataclasses import dataclass


@dataclass(frozen=True)
class Profile:
    id: str
    iface: str
    rate: int
    interval_ms: int
    reply_timeout_ms: int
    t_hb_ms: int
    max_payload: int
    overlength_len: int
    i2c_addr: int = 0


def _p(id, iface, rate, itv, to, mx, ov, addr=0):
    return Profile(id, iface, rate, itv, to, 350, mx, ov, addr)


PROFILES = {p.id: p for p in [
    _p("uno_uart", "uart", 9600, 100, 40, 32, 45),
    _p("uno_i2c", "i2c", 100000, 50, 20, 16, 24, 0x10),
    _p("nucleo_uart", "uart", 115200, 50, 20, 32, 45),
    _p("nucleo_uart_9600", "uart", 9600, 100, 40, 32, 45),
    _p("nucleo_spi", "spi", 100000, 50, 20, 32, 45),
    _p("nucleo_i2c", "i2c", 100000, 50, 20, 16, 24, 0x10),
    _p("nano_uart", "uart", 9600, 100, 40, 32, 45),
    _p("nano_i2c", "i2c", 100000, 50, 20, 16, 24, 0x10),
    _p("esp32_uart", "uart", 115200, 50, 20, 32, 45),
]}


def profile_get(pid: str):
    """Unknown id returns None (caller aborts with ABORTED_NO_DUT)."""
    return PROFILES.get(pid)


def uart_wire_time_ms(nbytes: int, baud: int) -> float:
    """19.4: 10 bits per byte (8N1)."""
    return 10.0 * nbytes / baud * 1000.0

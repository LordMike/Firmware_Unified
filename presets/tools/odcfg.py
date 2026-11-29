"""Config packet layouts read from shared/protocol/opendisplay_structs.h, and an encoder.

The layouts are parsed from the vendored header, so the encoder follows the wire contract the
firmware is built against: a field renamed or resized there changes what this encodes, and a
preset naming a field the header does not have is an error.

Field values are ints. A uint8_t array field takes an int (little-endian, like
battery_capacity_mah[3]), a str (UTF-8, zero-padded, DataExtended) or a list of byte values
written from offset 0 and zero-padded (a `reserved` prefix the firmware reads, see README).
Fields not given are 0, except those the header marks `@default 0xFF`.
"""
from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
STRUCTS_H = REPO / "shared" / "protocol" / "opendisplay_structs.h"

_TYPES = {"uint8_t": 1, "int8_t": 1, "char": 1, "uint16_t": 2, "int16_t": 2,
          "uint32_t": 4, "int32_t": 4}

# Packet id -> (packet name used in the presets, struct name in the header).
PACKETS: dict[int, tuple[str, str]] = {
    0x01: ("system_config", "SystemConfig"),
    0x02: ("manufacturer_data", "ManufacturerData"),
    0x04: ("power_option", "PowerOption"),
    0x20: ("display", "DisplayConfig"),
    0x21: ("led", "LedConfig"),
    0x23: ("sensor_data", "SensorData"),
    0x24: ("data_bus", "DataBus"),
    0x25: ("binary_inputs", "BinaryInputs"),
    0x26: ("wifi_config", "WifiConfig"),
    0x27: ("security_config", "SecurityConfig"),
    0x28: ("touch_controller", "TouchController"),
    0x29: ("buzzer", "BuzzerConfig"),
    0x2A: ("nfc_config", "NfcConfig"),
    0x2B: ("flash_config", "FlashConfig"),
    0x2C: ("data_extended", "DataExtended"),
    0x2D: ("findmy_config", "FindMyConfig"),
}
PACKET_ID = {name: pid for pid, (name, _) in PACKETS.items()}
CONFIG_VERSION = 1


@dataclass(frozen=True)
class Field:
    name: str
    offset: int
    size: int        # total bytes
    elem: int        # element size (array of elem)
    signed: bool
    default_ff: bool


@dataclass(frozen=True)
class Layout:
    struct: str
    size: int
    fields: tuple[Field, ...]

    def field(self, name: str) -> Field | None:
        for f in self.fields:
            if f.name == name:
                return f
        return None


_FIELD_RE = re.compile(r"^\s*(u?int\d+_t|char)\s+(\w+)\s*(?:\[(\d+)\])?\s*;(.*)$")


def _parse(text: str) -> dict[str, Layout]:
    out: dict[str, Layout] = {}
    for m in re.finditer(r"^struct (\w+) \{\n(.*?)^\} __attribute__\(\(packed\)\);", text,
                         re.M | re.S):
        name, body = m.group(1), m.group(2)
        fields, off = [], 0
        for line in body.splitlines():
            fm = _FIELD_RE.match(line)
            if not fm:
                continue
            typ, fname, n, rest = fm.group(1), fm.group(2), fm.group(3), fm.group(4)
            elem = _TYPES[typ]
            size = elem * (int(n) if n else 1)
            fields.append(Field(fname, off, size, elem, typ.startswith("int"),
                                "@default 0xFF" in rest))
            off += size
        out[name] = Layout(name, off, tuple(fields))
    asserted = dict(re.findall(r"OD_STATIC_ASSERT\(sizeof\(struct (\w+)\) == (\d+)", text))
    for sname, size in asserted.items():
        if sname in out and out[sname].size != int(size):
            raise ValueError(f"{sname}: parsed {out[sname].size} B, header asserts {size} B")
    return out


_LAYOUTS: dict[str, Layout] | None = None


def layouts() -> dict[str, Layout]:
    global _LAYOUTS
    if _LAYOUTS is None:
        _LAYOUTS = _parse(STRUCTS_H.read_text(encoding="utf-8"))
    return _LAYOUTS


def layout(pid: int) -> Layout:
    return layouts()[PACKETS[pid][1]]


def encode(pid: int, fields: dict) -> bytes:
    """Encode one legacy-range packet body. Raises ValueError on an unknown field or overflow."""
    lay = layout(pid)
    buf = bytearray(lay.size)
    for f in lay.fields:
        if f.default_ff and f.elem == 1 and f.size == 1:
            buf[f.offset] = 0xFF
    for key, val in fields.items():
        f = lay.field(key)
        if f is None:
            raise ValueError(f"{PACKETS[pid][0]}: no field {key!r} in struct {lay.struct}")
        buf[f.offset:f.offset + f.size] = _field_bytes(pid, f, val)
    return bytes(buf)


def _field_bytes(pid: int, f: Field, val) -> bytes:
    where = f"{PACKETS[pid][0]}.{f.name}"
    if isinstance(val, bool):
        raise ValueError(f"{where}: bool is not a field value")
    if isinstance(val, str):
        raw = val.encode("utf-8")
        if f.elem != 1 or len(raw) >= f.size:
            raise ValueError(f"{where}: string does not fit {f.size} B with its terminator")
        return raw.ljust(f.size, b"\0")
    if isinstance(val, list):
        if f.elem != 1 or len(val) > f.size or any(not 0 <= v <= 0xFF for v in val):
            raise ValueError(f"{where}: byte list does not fit {f.size} B")
        return bytes(val).ljust(f.size, b"\0")
    if not isinstance(val, int):
        raise ValueError(f"{where}: {val!r} is not an int")
    try:
        return val.to_bytes(f.size, "little", signed=f.signed and f.size == f.elem)
    except OverflowError:
        raise ValueError(f"{where}: {val} does not fit {f.size} B") from None


def decode(pid: int, body: bytes) -> dict:
    """Every non-reserved field of a body, as ints (arrays as one LE int)."""
    lay = layout(pid)
    out = {}
    for f in lay.fields:
        if f.name.startswith("reserved"):
            continue
        out[f.name] = int.from_bytes(body[f.offset:f.offset + f.size], "little",
                                     signed=f.signed and f.size == f.elem)
    return out


def frame_legacy(number: int, pid: int, body: bytes) -> bytes:
    return bytes([number & 0xFF, pid]) + body


def frame_ext(number: int, pid: int, body: bytes) -> bytes:
    return bytes([number & 0xFF, pid]) + len(body).to_bytes(2, "little") + body


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def blob(packets: list[tuple[int, bytes]]) -> bytes:
    """The config blob a host writes: [len:2][version] packets [crc:2], numbered in order.

    `packets` are (id, body); ids >= 0x80 get the length-prefixed header. The CRC is computed
    with the length field zero, then the length is patched, as the toolbox does.
    """
    body = bytearray()
    for n, (pid, b) in enumerate(packets):
        body += frame_ext(n, pid, b) if pid >= 0x80 else frame_legacy(n, pid, b)
    head = bytearray(b"\0\0" + bytes([CONFIG_VERSION])) + body
    crc = crc16_ccitt(bytes(head))
    out = head + crc.to_bytes(2, "little")
    out[0:2] = len(out).to_bytes(2, "little")
    return bytes(out)

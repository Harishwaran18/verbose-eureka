#!/usr/bin/env python3
"""Reference codec for the BirdieNet frame and the 2005 4-byte packet.

Examples:
    python tools/hci_frame.py --demo
    python tools/hci_frame.py --hex "43 48 02 05 03 00 08 00 2a 00 8c 0f d3 04 00 00 25 5b 3a 69 0a 01"
    python tools/hci_frame.py --encode --type 5 --src 3 --seq 8 --data1 42 --data2 3980
"""

from __future__ import annotations

import argparse
import json
import struct
import sys

MAGIC = 0x4843
VERSION = 2
FRAME_SIZE = 22
CRC_OFFSET = 20

PACKET_TYPES = {
    1: "Discovery",
    2: "Count",
    3: "Reset",
    4: "AckDiscovery",
    5: "AckCount",
    6: "AckReset",
    7: "BirdieTelemetry",
    8: "TempoTelemetry",
    9: "Heartbeat",
}
PACKET_IDS = {name: value for value, name in PACKET_TYPES.items()}


def crc16_ccitt(data: bytes) -> int:
    """CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def encode_frame(
    packet_type: int,
    src: int = 0,
    dst: int = 0xFF,
    seq: int = 0,
    data1: int = 0,
    data2: int = 0,
    uptime_s: int = 0,
    epoch: int = 0,
) -> bytes:
    body = struct.pack(
        "<HBBBBHhhII",
        MAGIC,
        VERSION,
        packet_type,
        src,
        dst,
        seq & 0xFFFF,
        max(-32768, min(32767, int(data1))),
        max(-32768, min(32767, int(data2))),
        uptime_s,
        epoch,
    )
    return body + struct.pack("<H", crc16_ccitt(body))


def decode_frame(data: bytes) -> dict:
    if len(data) != FRAME_SIZE:
        raise ValueError(f"expected {FRAME_SIZE} bytes, got {len(data)}")
    magic, version, packet_type, src, dst, seq, data1, data2, uptime_s, epoch, crc = (
        struct.unpack("<HBBBBHhhIIH", data)
    )
    if magic != MAGIC:
        raise ValueError(f"bad magic 0x{magic:04X}")
    if version != VERSION:
        raise ValueError(f"unsupported version {version}")
    expected = crc16_ccitt(data[:CRC_OFFSET])
    if expected != crc:
        raise ValueError(f"bad crc 0x{crc:04X}, expected 0x{expected:04X}")
    return {
        "type": PACKET_TYPES.get(packet_type, f"Unknown({packet_type})"),
        "type_id": packet_type,
        "src": src,
        "dst": dst,
        "seq": seq,
        "data1": data1,
        "data2": data2,
        "uptime_s": uptime_s,
        "epoch": epoch,
        "crc": f"0x{crc:04X}",
        "size": len(data),
        "hex": " ".join(f"{byte:02X}" for byte in data),
    }


def _odd_parity(value: int) -> int:
    """Return the parity bit that makes the byte have an odd number of 1s."""
    bits = 0
    while value:
        bits ^= value & 1
        value >>= 1
    return bits ^ 1


def _add_parity(value: int) -> int:
    value &= 0x7F
    return value | (_odd_parity(value) << 7)


def legacy_encode(packet_type: int, node: int, count: int) -> bytes:
    count &= 0x3FFF
    return bytes(
        [
            _add_parity(packet_type),
            _add_parity(node),
            _add_parity((count & 0x3F80) >> 7),
            _add_parity(count & 0x7F),
        ]
    )


def legacy_decode(data: bytes) -> dict:
    if len(data) != 4:
        raise ValueError("legacy packets are exactly 4 bytes")
    values = []
    for byte in data:
        value = byte & 0x7F
        parity = (byte >> 7) & 1
        if parity != _odd_parity(value):
            raise ValueError(f"parity error in byte 0x{byte:02X}")
        values.append(value)
    count = (values[2] << 7) | values[3]
    if count & 0x2000:
        count -= 0x4000
    return {
        "type_id": values[0],
        "node": values[1],
        "count": count,
        "size": len(data),
        "hex": " ".join(f"{byte:02X}" for byte in data),
    }


def _parse_hex(text: str) -> bytes:
    cleaned = text.replace("0x", "").replace(",", " ").replace(":", " ")
    return bytes(int(part, 16) for part in cleaned.split())


def _demo() -> int:
    print(f"CRC-16/CCITT check('123456789') = 0x{crc16_ccitt(b'123456789'):04X}")
    examples = [
        ("Count broadcast", dict(packet_type=2, src=0, dst=0xFF, seq=7, uptime_s=1234, epoch=1765432100)),
        (
            "AckCount node 3",
            dict(packet_type=5, src=3, dst=0, seq=8, data1=42, data2=3980, uptime_s=1235, epoch=1765432101),
        ),
    ]
    for label, kwargs in examples:
        frame = encode_frame(**kwargs)
        print(f"\n{label}: {len(frame)} bytes")
        print("  " + " ".join(f"{byte:02X}" for byte in frame))
        print("  " + json.dumps(decode_frame(frame)))
    legacy = legacy_encode(5, 3, 42)
    print(f"\n2005 ACK_CNT_PKT: {len(legacy)} bytes")
    print("  " + " ".join(f"{byte:02X}" for byte in legacy))
    print("  " + json.dumps(legacy_decode(legacy)))
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--hex", help="decode a frame or legacy packet from hex")
    parser.add_argument("--encode", action="store_true", help="encode a v2 frame")
    parser.add_argument("--legacy", action="store_true", help="encode/decode the 2005 4-byte packet")
    parser.add_argument("--type", type=int, default=5, help="packet type id (default 5)")
    parser.add_argument("--src", type=int, default=0)
    parser.add_argument("--dst", type=int, default=0xFF)
    parser.add_argument("--seq", type=int, default=0)
    parser.add_argument("--data1", type=int, default=0)
    parser.add_argument("--data2", type=int, default=0)
    parser.add_argument("--uptime", type=int, default=0)
    parser.add_argument("--epoch", type=int, default=0)
    parser.add_argument("--demo", action="store_true", help="print worked examples")
    parser.add_argument("--json", action="store_true", help="machine-readable output")
    args = parser.parse_args()

    if args.demo:
        return _demo()

    if args.hex:
        try:
            data = _parse_hex(args.hex)
            decoded = legacy_decode(data) if len(data) == 4 else decode_frame(data)
        except ValueError as error:
            print(f"error: {error}", file=sys.stderr)
            return 1
        print(json.dumps(decoded, indent=2) if args.json else decoded)
        return 0

    if args.encode:
        if args.legacy:
            data = legacy_encode(args.type, args.src, args.data1)
        else:
            data = encode_frame(
                args.type,
                args.src,
                args.dst,
                args.seq,
                args.data1,
                args.data2,
                args.uptime,
                args.epoch,
            )
        print(" ".join(f"{byte:02X}" for byte in data))
        return 0

    parser.print_help()
    return 0


if __name__ == "__main__":
    sys.exit(main())

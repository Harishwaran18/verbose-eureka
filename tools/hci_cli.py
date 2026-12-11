#!/usr/bin/env python3
"""Serial console for BirdieNet devices.

Requires pyserial:  pip install pyserial

Examples:
    python tools/hci_cli.py --port /dev/ttyUSB0 monitor
    python tools/hci_cli.py --port /dev/ttyUSB0 menu
    python tools/hci_cli.py --port /dev/ttyUSB0 dump > birdie-log.txt
    python tools/hci_cli.py --port /dev/ttyUSB0 send "4 9"
"""

from __future__ import annotations

import argparse
import sys
import time

try:
    import serial
except ImportError:  # pragma: no cover - depends on the host
    serial = None


def open_port(port: str, baud: int) -> "serial.Serial":
    if serial is None:
        raise SystemExit("pyserial is required: pip install pyserial")
    return serial.Serial(port, baud, timeout=0.2)


def read_for(link: "serial.Serial", seconds: float) -> str:
    deadline = time.monotonic() + seconds
    chunks: list[bytes] = []
    while time.monotonic() < deadline:
        data = link.read(4096)
        if data:
            chunks.append(data)
    return b"".join(chunks).decode("utf-8", errors="replace")


def read_until_quiet(link: "serial.Serial", idle: float = 1.0, limit: float = 20.0) -> str:
    deadline = time.monotonic() + limit
    last = time.monotonic()
    chunks: list[bytes] = []
    while time.monotonic() < deadline:
        data = link.read(4096)
        if data:
            chunks.append(data)
            last = time.monotonic()
        elif time.monotonic() - last >= idle:
            break
    return b"".join(chunks).decode("utf-8", errors="replace")


def send_line(link: "serial.Serial", text: str) -> None:
    link.write((text + "\r").encode("utf-8"))
    link.flush()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", required=True, help="serial device, e.g. /dev/ttyUSB0 or COM4")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument(
        "command",
        choices=["monitor", "menu", "dump", "clear", "record", "start", "end", "time", "send",
                 "discover", "count", "reset"],
    )
    parser.add_argument("value", nargs="?", help="argument for start/end/time/send")
    parser.add_argument("--seconds", type=float, default=3.0, help="how long to listen")
    args = parser.parse_args()

    link = open_port(args.port, args.baud)
    try:
        if args.command == "monitor":
            print(read_for(link, args.seconds), end="")
            return 0

        if args.command == "dump":
            send_line(link, "1")
            print(read_until_quiet(link), end="")
            return 0

        if args.command == "clear":
            send_line(link, "2")
        elif args.command == "record":
            send_line(link, "3")
        elif args.command == "discover":
            send_line(link, "1")
        elif args.command == "count":
            send_line(link, "2")
        elif args.command == "reset":
            send_line(link, "3")
        elif args.command == "start":
            send_line(link, f"4 {args.value or ''}".strip())
        elif args.command == "end":
            send_line(link, f"5 {args.value or ''}".strip())
        elif args.command == "time":
            send_line(link, f"6 {args.value or ''}".strip())
        elif args.command == "send":
            if not args.value:
                raise SystemExit("send needs a value")
            send_line(link, args.value)
        else:  # menu
            send_line(link, "?")

        print(read_until_quiet(link, idle=0.8, limit=args.seconds), end="")
        return 0
    finally:
        link.close()


if __name__ == "__main__":
    sys.exit(main())

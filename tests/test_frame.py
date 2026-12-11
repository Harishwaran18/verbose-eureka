import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from tools.hci_frame import (  # noqa: E402
    PACKET_TYPES,
    crc16_ccitt,
    decode_frame,
    encode_frame,
    legacy_decode,
    legacy_encode,
)

EXAMPLE = bytes.fromhex("43 48 02 05 03 00 08 00 2a 00 8c 0f d3 04 00 00 25 5b 3a 69 0a 01")


class CrcTests(unittest.TestCase):
    def test_check_value(self):
        self.assertEqual(crc16_ccitt(b"123456789"), 0x29B1)

    def test_empty(self):
        self.assertEqual(crc16_ccitt(b""), 0xFFFF)


class FrameTests(unittest.TestCase):
    def test_round_trip(self):
        frame = encode_frame(5, src=3, dst=0, seq=8, data1=42, data2=3980,
                             uptime_s=1235, epoch=1765432101)
        decoded = decode_frame(frame)
        self.assertEqual(decoded["type"], "AckCount")
        self.assertEqual(decoded["src"], 3)
        self.assertEqual(decoded["dst"], 0)
        self.assertEqual(decoded["seq"], 8)
        self.assertEqual(decoded["data1"], 42)
        self.assertEqual(decoded["data2"], 3980)
        self.assertEqual(decoded["uptime_s"], 1235)
        self.assertEqual(decoded["epoch"], 1765432101)
        self.assertEqual(decoded["size"], 22)

    def test_documented_example(self):
        decoded = decode_frame(EXAMPLE)
        self.assertEqual(decoded["type"], "AckCount")
        self.assertEqual(decoded["src"], 3)
        self.assertEqual(decoded["data1"], 42)
        self.assertEqual(decoded["data2"], 3980)

    def test_all_packet_types_round_trip(self):
        for type_id, name in PACKET_TYPES.items():
            frame = encode_frame(type_id, src=1, dst=0xFF)
            self.assertEqual(decode_frame(frame)["type"], name)

    def test_bad_crc(self):
        corrupted = bytearray(EXAMPLE)
        corrupted[8] ^= 0xFF
        with self.assertRaises(ValueError):
            decode_frame(bytes(corrupted))

    def test_bad_magic(self):
        corrupted = bytearray(EXAMPLE)
        corrupted[0] = 0
        with self.assertRaises(ValueError):
            decode_frame(bytes(corrupted))

    def test_bad_version(self):
        corrupted = bytearray(EXAMPLE)
        corrupted[2] = 9
        with self.assertRaises(ValueError):
            decode_frame(bytes(corrupted))

    def test_wrong_length(self):
        with self.assertRaises(ValueError):
            decode_frame(EXAMPLE[:-1])

    def test_signed_data(self):
        frame = encode_frame(8, src=101, data1=-7, data2=-1)
        decoded = decode_frame(frame)
        self.assertEqual(decoded["data1"], -7)
        self.assertEqual(decoded["data2"], -1)


class LegacyTests(unittest.TestCase):
    def test_odd_parity_on_every_byte(self):
        packet = legacy_encode(5, 3, 42)
        for byte in packet:
            self.assertEqual(bin(byte).count("1") % 2, 1, f"0x{byte:02X} is not odd parity")

    def test_round_trip(self):
        packet = legacy_encode(5, 3, 42)
        decoded = legacy_decode(packet)
        self.assertEqual(decoded["type_id"], 5)
        self.assertEqual(decoded["node"], 3)
        self.assertEqual(decoded["count"], 42)

    def test_negative_count(self):
        packet = legacy_encode(5, 2, -5)
        self.assertEqual(legacy_decode(packet)["count"], -5)

    def test_bad_parity(self):
        packet = bytearray(legacy_encode(5, 3, 42))
        packet[0] ^= 0x80
        with self.assertRaises(ValueError):
            legacy_decode(bytes(packet))

    def test_size(self):
        self.assertEqual(len(legacy_encode(5, 3, 42)), 4)


if __name__ == "__main__":
    unittest.main()

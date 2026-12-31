"""Test the RX adapter using the installed UHD bindings and a memory-backed stream."""

import sys
import unittest
from pathlib import Path

import numpy as np
import uhd

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "fpga" / "scripts"))
from capture import SIGNATURE, WORDS, capture


class Device:
    def __init__(self, packets):
        self.data = packets
        self.signature = SIGNATURE
        self.writes = []
        self.commands = []
        self.pos = 0
        self.mode = 0

    def get_user_settings_iface(self, channel):
        assert channel == 0
        return self

    def peek64(self, addr):
        assert addr == 8
        return self.signature

    def peek32(self, addr):
        assert addr == 0
        return self.mode

    def poke32(self, addr, value):
        self.writes.append(value)
        self.mode = value

    def get_rx_rate(self, channel):
        return 8e6

    def get_rx_stream(self, args):
        assert args.channels == [0]
        return self

    def issue_stream_cmd(self, cmd):
        self.commands.append(cmd.stream_mode)
        if len(self.commands) == 1:
            assert cmd.num_samps == self.expected

    def recv(self, dst, metadata, timeout):
        chunk = self.data[self.pos : self.pos + 137]
        self.pos += len(chunk)
        dst[0, : len(chunk)] = (chunk << 16) | (chunk >> 16)
        return len(chunk)


class Tests(unittest.TestCase):
    def setUp(self):
        words = np.zeros(WORDS, dtype="<u4")
        words[:6] = [0x31465256, 0x010A0800, 0, 123, 2, 0]
        words[6:8] = [0xFFFEABCD, 0xFF80]
        self.device = Device(words)
        self.device.expected = WORDS

    def test_multiple_groups(self):
        self.device.data = np.tile(self.device.data, 2)
        self.device.expected = 2 * WORDS
        self.device.data[WORDS + 2] = 1
        self.device.data[WORDS + 3] += 8192
        self.assertEqual(capture(self.device, groups=2), self.device.data.tobytes())

    def test_corruption(self):
        for field in [0, 1, 2, 5, 7]:
            with self.subTest(field=field):
                bad = Device(self.device.data.copy())
                bad.expected = WORDS
                bad.data[field] ^= 0x10000
                with self.assertRaises(RuntimeError):
                    capture(bad)
                self.assertEqual(bad.mode, 0)

    def test_busy_register(self):
        self.device.mode = 1
        with self.assertRaises(RuntimeError):
            capture(self.device)
        self.assertEqual(self.device.writes, [])

    def test_fragmentation(self):
        self.assertEqual(capture(self.device), self.device.data.tobytes())
        self.assertEqual(self.device.writes, [0x56520100, 0])

    def test_wrong_device(self):
        self.device.signature = 0
        with self.assertRaises(RuntimeError):
            capture(self.device)
        self.assertEqual(self.device.writes, [])

    def test_link_failure(self):
        self.device.data = self.device.data[:10]
        with self.assertRaises(RuntimeError):
            capture(self.device)
        self.assertEqual(self.device.commands[-1], uhd.types.StreamMode.stop_cont)
        self.assertEqual(self.device.mode, 0)

    def test_xsim(self):
        file = Path(__file__).resolve().parents[1] / "build-fpga" / "verify" / "validated.vrf"
        if not file.exists():
            self.skipTest("Run XSim to obtain the RTL test data")
        self.device.data = np.fromfile(file, dtype="<u4", count=WORDS)
        self.assertEqual(capture(self.device), self.device.data.tobytes())


if __name__ == "__main__":
    unittest.main()

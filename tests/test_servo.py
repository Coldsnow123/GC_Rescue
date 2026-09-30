"""舵机线上协议、旧固件兼容和停机调试策略；不连接硬件。"""
import csv
import random
import struct
import sys
import tempfile
import time
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import c03d_host as h
from c03d_console import DemoSerial, ConsoleEngine
from test_host import telemetry, FakeSerial


class ServoTests(unittest.TestCase):
    def test_wire_layout_and_argument_validation(self):
        frame = h.build_command(10, 123, session=456, deadline=1000,
                                servo_id=1, action=0, angle_deg=105.5)
        self.assertEqual(len(frame), 24)
        cmd, seq, payload = h.decode_command(frame)
        self.assertEqual((cmd, seq), (10, 123))
        self.assertEqual(struct.unpack('<IIBBf', payload), (456, 1000, 1, 0, 105.5))
        for args in (dict(servo_id=0, action=0), dict(servo_id=3, action=0),
                     dict(servo_id=True, action=0), dict(servo_id=1, action=4),
                     dict(servo_id=1, action=1, angle_deg=1),
                     *(dict(servo_id=1, action=0, angle_deg=v) for v in (-1, 181, float('nan'), float('inf')))):
            with self.assertRaises(ValueError):
                h.build_command(10, 1, session=1, deadline=1000, **args)

    def test_mixed_telemetry_fragmentation_noise_and_schema(self):
        v = list(h.decode_frame(telemetry(), 32))
        v[29] = 2
        v += [90, 180, 1500, 2500, 180, 180, 3, 0]
        new = h.encode_channels(v)
        stream = b''.join(b'noise' + (new if i % 2 else telemetry()) for i in range(100))
        decoder = h.StreamDecoder()
        result = []
        rng = random.Random(10)
        while stream:
            count = rng.randrange(1, 181)
            result += decoder.feed(stream[:count]);stream = stream[count:]
            self.assertLess(len(decoder.buffer), 196)
        self.assertEqual([len(v) for v in result], [32, 40]*50)
        self.assertFalse(h.valid_telemetry([0]))
        v[31] = 32
        self.assertTrue(h.valid_telemetry(v))  # IMU不可用不妨碍整帧舵机/轮速遥测。
        v[34] = 499
        self.assertFalse(h.valid_telemetry(v))
        v[34] = 1500;v[29] = 1
        self.assertFalse(h.valid_telemetry(v))

    def test_legacy_rejected_before_write(self):
        serial = FakeSerial();client = h.C30DClient(serial)
        with self.assertRaisesRegex(RuntimeError, 'firmware'):
            client.set_servo(1, angle_deg=90)
        self.assertEqual(serial.writes, [])

    def test_two_servos_hold_and_reopen_after_idle(self):
        serial = DemoSerial();client = h.C30DClient(serial)
        packet = client.set_servo(1, angle_deg=120.5)
        self.assertEqual(packet.ack[1:], (10, 0))
        self.assertAlmostEqual(packet.values[32], 120.51, places=3)
        self.assertFalse(packet.armed)
        self.assertIsNone(client.session)
        time.sleep(.42)  # 超过会话有效期，下一次自动建立新的临时会话。
        packet = client.set_servo(2, angle_deg=15)
        self.assertAlmostEqual(packet.values[33], 15.03, places=3)
        self.assertAlmostEqual(packet.values[32], 120.51, places=3)
        for action in (1, 2, 3):
            packet = client.set_servo(2, action=action)
            self.assertEqual(packet.values[33], 90)
            self.assertEqual(packet.values[39], action)
        commands = [h.decode_command(f)[0] for f in serial.writes]
        self.assertNotIn(h.RUN, commands)
        self.assertEqual(commands.count(h.OPEN_SESSION), 5)

    def test_armed_tuning_refused_without_stop_or_servo_write(self):
        serial = DemoSerial();client = h.C30DClient(serial)
        client.arm()
        before = list(serial.writes)
        with self.assertRaisesRegex(RuntimeError, 'stop wheels'):
            client.set_servo(1, angle_deg=0)
        self.assertEqual(list(serial.writes), before)
        self.assertTrue(serial.armed)
        client.stop_best_effort()

    def test_invalid_input_no_session_side_effect(self):
        serial = DemoSerial();client = h.C30DClient(serial)
        with self.assertRaises(ValueError):client.set_servo(1, angle_deg=181)
        self.assertEqual(len(serial.writes), 0)

    def test_legacy_csv_rows_keep_empty_servo_columns(self):
        engine = ConsoleEngine()
        try:
            engine._action('connect', dict(demo=True, port='demo', baud=921600, ttl=250))
            with tempfile.TemporaryDirectory() as folder:
                path = Path(folder)/'old.csv'
                engine._action('record', dict(path=str(path)))
                engine._receive(h.Telemetry(h.decode_frame(telemetry(sample=1), 32)))
                engine._record_stop()
                with path.open(encoding='utf-8-sig', newline='') as file:
                    rows = list(csv.reader(file))
                self.assertEqual(len(rows[0]), 50)
                self.assertTrue(all(len(row)==50 for row in rows))
                self.assertEqual(rows[-1][-16:], ['']*16)
        finally:
            engine._disconnect()


if __name__ == '__main__':unittest.main()

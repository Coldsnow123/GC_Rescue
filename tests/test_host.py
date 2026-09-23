"""Host codec/client tests; no board or pyserial required."""
import random
import struct
import sys
import unittest
from unittest import mock
from types import SimpleNamespace
import contextlib
import io
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import c03d_host as h


def telemetry(seq=-1, cmd=0, status=-1, sample=0):
    v = [0.0] * 32
    v[21:24] = [seq, cmd, status]
    v[28:32] = [3030, 1, sample, 0]
    return h.encode_channels(v)


class FakeSerial:
    def __init__(self, status=0, reply=True, initial=True):
        self.data = bytearray(telemetry() if initial else b'')
        self.status, self.reply = status, reply
        self.writes = []

    @property
    def in_waiting(self):
        return len(self.data)

    def read(self, n):
        n = min(n, 7)  # all responses fragmented across read calls
        chunk = bytes(self.data[:n])
        del self.data[:n]
        return chunk

    def write(self, frame):
        self.writes.append(frame)
        v = h.decode_frame(frame, 6)
        if self.reply:
            self.data.extend(telemetry(v[3], v[2], self.status))
        return len(frame)


class JustFloatTests(unittest.TestCase):
    def test_reference_run(self):
        expected = bytes.fromhex('00 60 3D 45 00 00 80 3F 00 00 80 40 00 00 80 3F 00 00 00 00 00 00 00 00 00 00 80 7F')
        self.assertEqual(h.build_command(h.RUN, 1), expected)

    def test_random_fragments_and_noise(self):
        rng = random.Random(3030)
        decoder = h.StreamDecoder()
        stream = b''.join(b'garbage' + telemetry(sample=i) for i in range(300))
        frames = []
        while stream:
            size = rng.randrange(1, 250)
            frames.extend(decoder.feed(stream[:size]))
            stream = stream[size:]
            self.assertLess(len(decoder.buffer), 132)
        self.assertEqual([int(v[30]) for v in frames], list(range(300)))
        self.assertEqual(decoder.discarded, 7 * 300)

    def test_corruption_recovers(self):
        for bad in (telemetry()[:20] + telemetry()[21:],
                    telemetry()[:20] + b'X' + telemetry()[20:],
                    telemetry()[:-1] + b'X',
                    struct.pack('<f', float('inf')) + telemetry()[4:]):
            frames = h.StreamDecoder().feed(bad + telemetry(sample=42))
            self.assertEqual(int(frames[-1][30]), 42)

    def test_reject_invalid_values(self):
        for a, b in [(101, 0), (0, -101), (float('nan'), 0), (0, float('inf'))]:
            with self.assertRaises(ValueError):
                h.build_command(h.SET_SPEED, 1, a, b)
        for seq in (-1, 65536, 1.5):
            with self.assertRaises(ValueError):
                h.build_command(h.RUN, seq)
        with self.assertRaises(ValueError):
            h.encode_channels([1e100])
        with self.assertRaises(ValueError):
            h.build_command(h.RUN, 1, 1, 0)

    def test_client_ack_and_sequence_wrap(self):
        port = FakeSerial()
        client = h.C30DClient(port)
        client.sequence = 65535
        packet = client.arm()
        self.assertEqual(packet.ack, (0, h.RUN, 0))
        self.assertEqual(client.set_speed(20, -20).ack, (1, h.SET_SPEED, 0))
        self.assertEqual(client.stop().ack, (2, h.STOP, 0))

    def test_rejection_and_no_automatic_retry(self):
        port = FakeSerial(status=2)
        with self.assertRaises(RuntimeError):
            h.C30DClient(port).set_speed(20, 20)
        self.assertEqual(len(port.writes), 1)
        port = FakeSerial(reply=False)
        with self.assertRaises(TimeoutError):
            h.C30DClient(port, ack_timeout=.05).arm()
        self.assertEqual(len(port.writes), 1)

    def test_stop_without_initial_telemetry(self):
        port = FakeSerial(initial=False)
        self.assertEqual(h.C30DClient(port).stop().ack[1:], (h.STOP, 0))

    def test_pwm_float_bounds_and_reference(self):
        for a, b in ((0, 0), (1000, 1000), (500.5, 250.25), (0.125, 999.875)):
            self.assertEqual(h.decode_frame(h.build_command(h.SET_PWM, 1, a, b), 6),
                             (3030, 1, 7, 1, a, b))
        for a, b in ((1000.001, 0), (0, 1000.001), (-.1, 0), (0, -.1),
                     (float('nan'), 0), (0, float('inf'))):
            with self.assertRaises(ValueError):
                h.build_command(h.SET_PWM, 1, a, b)
        expected = bytes.fromhex('00 60 3D 45 00 00 80 3F 00 00 E0 40 00 00 80 3F 00 40 FA 43 00 40 7A 43 00 00 80 7F')
        self.assertEqual(h.build_command(h.SET_PWM, 1, 500.5, 250.25), expected)

    def test_pwm_client_does_not_arm_on_its_own(self):
        port = FakeSerial()
        self.assertEqual(h.C30DClient(port).set_pwm(500.5, 250.25).ack[1:], (h.SET_PWM, 0))
        self.assertEqual([h.decode_frame(f, 6)[2] for f in port.writes], [h.SET_PWM])
        self.assertEqual(h.decode_frame(port.writes[0], 6)[4:], (500.5, 250.25))
        rejected = FakeSerial(status=2)
        with self.assertRaises(RuntimeError):
            h.C30DClient(rejected).set_pwm(200, 200)
        self.assertEqual(len(rejected.writes), 1)

    def test_pwm_mode_telemetry_and_hex_cli(self):
        v = list(h.decode_frame(telemetry(), 32))
        for flag in range(8):
            v[31] = flag
            self.assertTrue(h.valid_telemetry(v))
            self.assertEqual(h.Telemetry(tuple(v)).control_mode, 'pwm' if flag & 4 else 'speed')
        self.assertEqual(len(h.StreamDecoder().feed(h.encode_channels(v))), 1)
        v[31] = 8
        self.assertFalse(h.valid_telemetry(v))
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(h.main(['--hex', 'pwm', '500.5', '250.25']), 0)
        self.assertEqual(bytes.fromhex(out.getvalue()), h.build_command(h.SET_PWM, 1, 500.5, 250.25))

    def test_pwm_cli_runs_refreshes_and_stops(self):
        class SerialContext(FakeSerial):
            def __enter__(self):
                return self
            def __exit__(self, *args):
                return False
            def reset_input_buffer(self):
                pass
        port = SerialContext()
        clock = [0.0]
        with mock.patch.dict(sys.modules, {'serial': SimpleNamespace(Serial=lambda *a, **kw: port)}):
            with mock.patch.object(h.time, 'monotonic', side_effect=lambda: clock[0]):
                with mock.patch.object(h.time, 'sleep', side_effect=lambda t: clock.__setitem__(0, clock[0] + t)):
                    with contextlib.redirect_stdout(io.StringIO()):
                        self.assertEqual(h.main(['--port', 'TEST', '--duration', '0.2', 'pwm', '500.5', '250.25']), 0)
        cmds = [int(h.decode_frame(f, 6)[2]) for f in port.writes]
        self.assertEqual(cmds, [h.RUN, h.SET_PWM, h.SET_PWM, h.STOP, h.STOP])
        for frame in port.writes[1:3]:
            self.assertEqual(h.decode_frame(frame, 6)[4:], (500.5, 250.25))


if __name__ == '__main__':
    unittest.main()

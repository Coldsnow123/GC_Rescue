"""Heading/buzzer protocol and host integration; no physical serial devices."""
import math
import random
import struct
import sys
import time
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import c03d_host as h
from c03d_console import DemoSerial, ConsoleEngine
from test_host import FakeSerial, telemetry

class HeadingTests(unittest.TestCase):
    def test_wire_layout_and_limits(self):
        frame = h.build_command(11, 7, 90, session=42, deadline=1000,
                                task_id=3, max_rpm=40, relative=True)
        self.assertEqual(frame.hex(), "a55a020b180007002a000000e8030000030000000000b44200002042010000004eed")
        self.assertEqual(len(frame), 34)
        self.assertEqual(h.decode_command(frame)[:2], (11, 7))
        self.assertEqual(struct.unpack('<IIIffI', frame[8:-2]), (42, 1000, 3, 90, 40, 1))
        for angle,rpm,relative in [(181,40,True),(float('nan'),40,True),(90,0,True),
                                   (90,101,True),(90,1e-99,True),(90,40,1)]:
            with self.assertRaises(ValueError):
                h.build_command(11,1,angle,session=1,deadline=1,task_id=1,max_rpm=rpm,relative=relative)
        for ms in [-1,10001,1.5,True]:
            with self.assertRaises(ValueError):
                h.build_command(13,1,session=1,deadline=1,duration_ms=ms)
        b=h.build_command(13,8,session=42,deadline=1000,duration_ms=500)
        self.assertEqual(struct.unpack('<III', b[8:-2]), (42,1000,500))
        self.assertEqual(len(b),22)
        g=h.build_command(12,9,2,.15,session=42,deadline=1000)
        self.assertEqual(len(g),26)
        self.assertAlmostEqual(struct.unpack_from('<f',g,20)[0],.15,places=6)

    def test_three_telemetry_versions_noisy_fragments(self):
        demo=DemoSerial(); v3=h.StreamDecoder().feed(demo.read(demo.in_waiting))[0]
        self.assertEqual(len(v3),48)
        v2=list(v3[:40]);v2[29]=2
        data=(b'noise'+telemetry()+h.encode_channels(v2)+h.encode_channels(v3))*20
        decoder=h.StreamDecoder();packets=[];rng=random.Random(11)
        while data:
            n=rng.randrange(1,200);packets+=decoder.feed(data[:n]);data=data[n:]
        self.assertEqual([len(p) for p in packets],[32,40,48]*20)

    def test_settings_never_arm_and_legacy_rejected(self):
        ser=DemoSerial();c=h.C30DClient(ser)
        self.assertEqual(c.set_heading_gains(3,.2).ack[1:],(12,0))
        self.assertEqual(c.set_buzzer(100).values[44],1)
        self.assertEqual(c.set_buzzer(0).values[44],0)
        self.assertNotIn(h.RUN,[h.decode_command(f)[0] for f in ser.writes])
        old=FakeSerial();c=h.C30DClient(old)
        with self.assertRaises(RuntimeError):c.set_heading(1,90)
        self.assertEqual(old.writes,[])

    def test_turn_completion_and_auxiliary_motion(self):
        e=ConsoleEngine();e._action('connect',dict(demo=True,port='DEMO',baud=921600,ttl=250))
        try:
            e.client.poll();e.heartbeat()
            e._action('start',dict(command=11,a=12,b=0,max_rpm=40,relative=True,period=.02,duration=30))
            e._action('buzzer',dict(duration_ms=500))
            e.client.send_servo(1,angle_deg=100)
            end=time.monotonic()+6
            while e.motion and time.monotonic()<end:
                e.heartbeat();e.step();time.sleep(.005)
            self.assertIsNone(e.motion)
            self.assertEqual(e.position_task['status'],'已到位')
            self.assertFalse(e.serial.armed)
            self.assertLessEqual(abs(e.serial.yaw-12),1.1)
            self.assertAlmostEqual(e.serial.servo_angles[0],99.99,places=2)
            targets=[h.decode_command(f) for f in e.serial.writes if h.decode_command(f)[0]==11]
            self.assertGreater(len(targets),3)
            self.assertEqual(len({x[2][8:] for x in targets}),1)
            self.assertEqual(len({x[1] for x in targets}),len(targets))
        finally:e._disconnect()

if __name__=='__main__':unittest.main()

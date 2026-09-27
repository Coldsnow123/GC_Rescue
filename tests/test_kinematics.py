import math
import struct
import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import c03d_kinematics as k
import c03d_host as h
from test_host import FakeSerial, telemetry


class KinematicsTests(unittest.TestCase):
    def test_conversion_and_roundtrip(self):
        self.assertAlmostEqual(k.rpm_to_mps(60), math.pi*.065)
        self.assertAlmostEqual(k.mps_to_rpm(1), 293.8245103235, places=7)
        for rpm in (0, 60, -260, 300, .125):
            self.assertAlmostEqual(k.mps_to_rpm(k.rpm_to_mps(rpm)), rpm)
        for value in (float('nan'), float('inf'), -float('inf')):
            with self.assertRaises(ValueError): k.rpm_to_mps(value)
            with self.assertRaises(ValueError): k.mps_to_rpm(value)
        with self.assertRaises(ValueError): k.mps_to_rpm(1e308)

    def test_twist_explicit_track_and_mapping(self):
        self.assertEqual(k.twist_to_wheel_mps(.3, 1, .2),(.19999999999999998,.4))
        self.assertEqual(k.twist_to_wheel_mps(0, 1, .2),(-.1,.1))
        for width in (0,-1,float('nan')):
            with self.assertRaises(ValueError): k.twist_to_wheel_mps(1,1,width)
        serial=FakeSerial();client=h.C30DClient(serial);client.arm()
        client.send_twist(.3,1,track_width_m=.2,a_is_left=False)
        a,b=struct.unpack('<IIff',h.decode_command(serial.writes[-1])[2])[-2:]
        self.assertAlmostEqual(a,k.mps_to_rpm(.4),places=4)
        self.assertAlmostEqual(b,k.mps_to_rpm(.2),places=4)

    def test_mps_uses_original_rpm_command(self):
        serial=FakeSerial();client=h.C30DClient(serial);client.arm()
        client.send_speed_mps(k.rpm_to_mps(260),k.rpm_to_mps(-300))
        cmd,seq,payload=h.decode_command(serial.writes[-1])
        self.assertEqual(cmd,h.SET_SPEED)
        self.assertEqual(struct.unpack('<IIff',payload)[-2:],(260,-300))
        client.set_speed_mps(0,0)
        self.assertEqual(struct.unpack('<IIff',h.decode_command(serial.writes[-1])[2])[-2:],(0,0))

    def test_distance_frame_and_refresh(self):
        frame=h.build_command(h.SET_DISTANCE,2,.5,-.5,session=42,deadline=250,task_id=123,max_rpm=60)
        self.assertEqual(len(frame),34)
        self.assertEqual(struct.unpack('<IIIfff',h.decode_command(frame)[2]),(42,250,123,.5,-.5,60))
        serial=FakeSerial();client=h.C30DClient(serial);client.arm()
        client.set_distance(1,.5,-.5,60)
        client.send_distance(1,.5,-.5,60)
        self.assertEqual(h.decode_command(serial.writes[-1])[2][8:],h.decode_command(serial.writes[-2])[2][8:])
        for args in ((0,1,1,60),(1,21,0,60),(1,0,0,0),(1,0,0,float("inf")),(1,0,0,1e39),(1,0,0,-1),(1,0,0,1e-50),(1,float('nan'),0,60)):
            task,a,b,maximum=args
            with self.assertRaises(ValueError):
                h.build_command(9,1,a,b,session=1,deadline=2,task_id=task,max_rpm=maximum)

    def test_distance_speed_above_300_preserved(self):
        for maximum in (301, 600, 1200, h.FLOAT32_MAX):
            frame=h.build_command(9,1,.5,-.5,session=1,deadline=250,task_id=1,max_rpm=maximum)
            self.assertEqual(struct.unpack('<IIIfff',h.decode_command(frame)[2])[-1],maximum)

    def test_telemetry_units_and_position_flags(self):
        values=list(h.decode_frame(telemetry(),32));values[:4]=[60,-60,120,-120];values[31]=24
        self.assertTrue(h.valid_telemetry(values))
        t=h.Telemetry(tuple(values));self.assertEqual(t.control_mode,'position');self.assertTrue(t.position_done)
        self.assertAlmostEqual(t.speed_mps[0],math.pi*.065)
        self.assertAlmostEqual(t.target_mps[1],-2*math.pi*.065)


if __name__=='__main__':unittest.main()

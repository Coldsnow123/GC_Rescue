"""GUI后台的运动时效、停车优先级、记录与重连测试；不访问硬件。"""
import csv
from pathlib import Path
import sys
import tempfile
import time
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import c03d_host as h
from c03d_console import ConsoleEngine


class EngineTests(unittest.TestCase):
    def setUp(self):
        self.engine=ConsoleEngine()
        self.engine._action('connect',dict(demo=True,port='DEMO',baud=921600,ttl=250))
        self.engine.client.poll()

    def tearDown(self):
        self.engine._disconnect()

    def pump(self,seconds=.1,heartbeat=True):
        end=time.monotonic()+seconds
        while time.monotonic()<end:
            if heartbeat:self.engine.heartbeat()
            self.engine.step()
            time.sleep(.004)

    def start_motion(self,duration=5):
        self.engine.heartbeat()
        self.engine._action('start',dict(command=h.SET_PWM,a=500.5,b=250.25,period=.02,duration=duration))

    def test_connect_never_arms(self):
        self.pump()
        self.assertEqual(len(self.engine.serial.writes),0)
        self.assertFalse(self.engine.latest.armed)

    def test_start_apply_and_stop(self):
        self.start_motion();self.pump(.12)
        self.assertTrue(self.engine.latest.armed)
        self.assertEqual(self.engine.serial.target,[500.5,250.25])
        self.engine._action('apply',dict(command=h.SET_SPEED,a=12.5,b=-8.25,period=.02,duration=5))
        self.pump(.06)
        self.assertEqual(self.engine.serial.mode,'speed')
        self.engine.emergency_stop();self.pump(.05)
        self.assertIsNone(self.engine.motion)
        self.assertFalse(self.engine.latest.armed)
        self.assertIsNone(self.engine.client.session)

    def test_stop_invalidates_queued_start(self):
        self.engine.post('start',command=h.SET_PWM,a=500,b=500,period=.02,duration=5)
        self.engine.emergency_stop();self.pump(.08)
        self.assertFalse(self.engine.latest.armed)
        self.assertNotIn(h.RUN,[h.decode_command(f)[0] for f in self.engine.serial.writes])

    def test_gui_freeze_revokes_motion(self):
        self.start_motion();self.pump(.05)
        with self.engine.lock:self.engine.ui_beat-=1
        self.engine.step()
        self.assertIsNone(self.engine.motion)
        self.assertFalse(self.engine.serial.armed)
        self.pump(.1)
        self.assertFalse(self.engine.latest.armed)

    def test_telemetry_loss_revokes_motion(self):
        self.start_motion();self.engine.serial.silent=True
        self.engine.client.latest_at-=.3
        self.engine.step()
        self.assertIsNone(self.engine.motion)
        self.assertFalse(self.engine.serial.armed)

    def test_duration_stops_without_automatic_restart(self):
        self.start_motion(duration=.08);self.pump(.18)
        self.assertIsNone(self.engine.motion)
        self.assertFalse(self.engine.latest.armed)
        cmds=[h.decode_command(f)[0] for f in self.engine.serial.writes]
        self.assertEqual(cmds.count(h.RUN),1)
        self.assertEqual(cmds[-1],h.STOP)

    def test_csv_has_all_channels_and_does_not_overwrite(self):
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory)/'telemetry.csv'
            self.engine._action('record',dict(path=str(path)));self.pump(.1)
            self.engine._action('record_stop',{})
            with path.open(encoding='utf-8-sig',newline='') as f:rows=list(csv.reader(f))
            self.assertEqual(len(rows[0]),34)
            self.assertGreater(len(rows),2)
            self.assertTrue(all(len(row)==34 for row in rows))
            before=path.read_bytes()
            with self.assertRaises(FileExistsError):self.engine._action('record',dict(path=str(path)))
            self.assertEqual(before,path.read_bytes())

    def test_read_only_disconnect_does_not_stop_other_owner(self):
        serial=self.engine.serial
        self.engine._disconnect()
        self.assertEqual(len(serial.writes),0)
        self.assertTrue(serial.closed)

    def test_disconnect_owned_session_stops(self):
        self.start_motion();serial=self.engine.serial
        self.engine._disconnect()
        self.assertEqual(h.decode_command(serial.writes[-1])[0],h.STOP)
        self.assertTrue(serial.closed)

    def test_pi_in_monitor_mode_releases_session(self):
        self.engine.heartbeat();self.engine._action('pi',dict(kp=3,ki=.5))
        self.assertIsNone(self.engine.client.session)
        self.assertFalse(self.engine.serial.armed)
        cmds=[h.decode_command(f)[0] for f in self.engine.serial.writes]
        self.assertEqual(cmds,[h.HELLO,h.OPEN_SESSION,h.SET_PI,h.STOP])

    def test_csv_close_failure_still_releases_serial(self):
        class FailedFile:
            def close(self): raise OSError("disk full")
        self.start_motion();serial=self.engine.serial
        self.engine.csv_file=FailedFile();self.engine.record_path='failed.csv'
        with self.assertRaises(OSError):self.engine._disconnect()
        self.assertFalse(serial.armed)
        self.assertTrue(serial.closed)
        self.assertIsNone(self.engine.client)
        self.assertIsNone(self.engine.csv_file)
        self.assertEqual(self.engine.record_path,'')

    def test_publish_queue_bounded(self):
        for _ in range(100):self.engine.publish()
        self.assertLessEqual(self.engine.output.qsize(),2)

    def test_invalid_target_never_arms(self):
        with self.assertRaises(ValueError):
            self.engine._action('start',dict(command=h.SET_PWM,a=-1,b=0,period=.02,duration=5))
        self.assertEqual(len(self.engine.serial.writes),0)

    def start_position(self,a=.5,b=-.5,maximum=60):
        self.engine.heartbeat()
        self.engine._action('start',dict(command=h.SET_DISTANCE,a=a,b=b,max_rpm=maximum,period=.02,duration=5))

    def test_position_refresh_keeps_origin_and_task(self):
        self.start_position();self.pump(.2)
        frames=[h.decode_command(f) for f in self.engine.serial.writes if h.decode_command(f)[0]==9]
        self.assertGreater(len(frames),3)
        self.assertEqual(len({f[2][8:] for f in frames}),1)
        self.assertGreater(len({f[1] for f in frames}),3)
        self.assertGreater(self.engine.serial.travel[0],0)
        self.assertLess(self.engine.serial.travel[1],0)
        self.assertEqual(self.engine.position_task['status'],'运行中')
        with self.assertRaisesRegex(ValueError,'先停车'):
            self.engine._action('apply',dict(command=9,a=1,b=1,max_rpm=60,period=.02,duration=5))
        self.engine.emergency_stop();self.pump(.06)
        self.assertEqual(self.engine.position_task['status'],'已中止')
        previous=self.engine.position_task['task_id']
        self.start_position()
        self.assertGreater(self.engine.position_task['task_id'],previous)

    def test_position_done_stops_and_does_not_restart(self):
        self.start_position(.015,0);self.pump(2)
        self.assertIsNone(self.engine.motion)
        self.assertEqual(self.engine.position_task['status'],'已到位')
        self.assertFalse(self.engine.serial.armed)
        self.assertEqual(self.engine.serial.travel[1],0)
        frames=list(self.engine.serial.writes);self.pump(.15)
        self.assertEqual(list(self.engine.serial.writes),frames)
        self.assertEqual(h.decode_command(frames[-1])[0],h.STOP)
        self.engine.publish()
        self.assertEqual(self.engine.drain()[-1]['position_task']['status'],'已到位')

    def test_position_invalid_or_unsupported_never_continues(self):
        for a,b,maximum in ((21,0,60),(0,0,0),(0,0,float("inf")),(float('nan'),0,60)):
            with self.assertRaises(ValueError):self.start_position(a,b,maximum)
        self.assertEqual(len(self.engine.serial.writes),0)
        # 模拟旧固件拒绝cmd9，运行线程的错误路径必须撤销已经建立的使能。
        def reject(*args):raise RuntimeError('command rejected: unsupported')
        self.engine.client.set_distance=reject
        self.engine.start();self.engine.heartbeat()
        self.engine.post('start',command=9,a=.1,b=.1,max_rpm=60,period=.02,duration=30)
        until=time.monotonic()+1
        while time.monotonic()<until and not self.engine.error:
            self.engine.heartbeat();time.sleep(.01)
        self.engine.close()
        self.assertIn('unsupported',self.engine.error)
        self.assertIsNone(self.engine.motion)

    def test_position_accepts_speed_above_300(self):
        self.start_position(maximum=600)
        self.pump(.08)
        self.assertEqual(self.engine.serial.distance_task[-1],600)
        self.assertEqual(self.engine.position_task['max_rpm'],600)

    def test_position_lease_loss_and_timeout_mark_aborted(self):
        for cause in ('lease','telemetry','duration','disconnect'):
            self.start_position()
            if cause=='lease':
                with self.engine.lock:self.engine.ui_beat-=1
            elif cause=='telemetry':
                self.engine.serial.silent=True
                self.engine.client.latest_at-=.3
            elif cause=='duration':self.engine.motion['end']=time.monotonic()-1
            else:self.engine.disconnect()
            serial=self.engine.serial
            self.engine.step()
            self.assertIsNone(self.engine.motion)
            self.assertEqual(self.engine.position_task['status'],'已中止')
            self.assertFalse(serial.armed)
            if cause!='disconnect':
                serial.silent=False;self.pump(.04)


if __name__=='__main__':unittest.main()

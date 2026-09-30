"""事件留档测试：位置任务可追溯，文件故障不阻塞串口停车。"""
import json
from pathlib import Path
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from c03d_console import ConsoleEngine
from c03d_event_log import EventLog


class EventLogTests(unittest.TestCase):
    def test_separate_files_and_ordered_flush(self):
        with tempfile.TemporaryDirectory() as directory:
            a, b = EventLog(directory), EventLog(directory)
            self.assertNotEqual(a.path, b.path)
            for i in range(20):
                a.append(dict(index=i, message='位置测试'))
            self.assertTrue(a.close());self.assertTrue(b.close())
            rows = [json.loads(line) for line in a.path.read_text(encoding='utf-8').splitlines()]
            self.assertEqual([row['index'] for row in rows], list(range(20)))

    def test_position_request_and_abort_saved_with_context(self):
        with tempfile.TemporaryDirectory() as directory:
            engine = ConsoleEngine(event_log_dir=directory)
            try:
                engine._action('connect', dict(port='DEMO',demo=True,baud=921600,ttl=250))
                engine.client.poll();engine.heartbeat()
                engine._action('start', dict(command=9,a=1,b=-1,max_rpm=60,period=.02,duration=30))
                engine.emergency_stop();engine.step();engine._disconnect()
            finally:
                engine.close()
            rows = [json.loads(line) for line in engine.event_log.path.read_text(encoding='utf-8').splitlines()]
            requested = next(row for row in rows if row.get('event') == 'motion_request')
            self.assertEqual(requested['arguments']['max_rpm'],60)
            started = next(row for row in rows if row.get('event') == 'motion_started')
            self.assertTrue(started['demo'])
            self.assertEqual(started['position_task']['a'],1)
            self.assertEqual(started['position_task']['b'],-1)
            stopped = next(row for row in rows if row['message'].startswith('人工停车'))
            self.assertEqual(stopped['position_task']['status'],'已中止')
            self.assertTrue(stopped['stop_sent'])
            self.assertGreaterEqual(stopped['elapsed_s'],0)
            self.assertEqual(len(stopped['telemetry']),48)

    def test_unwritable_directory_does_not_prevent_stop(self):
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory)/'file';path.write_text('not a directory',encoding='utf-8')
            engine=ConsoleEngine(event_log_dir=path)
            try:
                engine._action('connect',dict(port='DEMO',demo=True,baud=921600,ttl=250))
                engine.client.poll();engine.heartbeat()
                engine._action('start',dict(command=9,a=1,b=1,max_rpm=60,period=.02,duration=30))
                engine.emergency_stop();engine.step()
                until=time.monotonic()+1
                while not engine.event_log.error and time.monotonic()<until:time.sleep(.01)
                self.assertTrue(engine.event_log.error)
                self.assertFalse(engine.serial.armed)
                engine.publish()
                self.assertTrue(engine.drain()[-1]['event_log_error'])
                engine._disconnect()
            finally:
                engine.close()


if __name__ == '__main__':
    unittest.main()

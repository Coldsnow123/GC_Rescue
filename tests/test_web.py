"""真实本机HTTP + 模拟串口，验证网页边界和控制撤销，不打开物理端口。"""
import json
from pathlib import Path
import sys
import threading
import tempfile
import time
import unittest
from urllib.request import Request, urlopen
from urllib.error import HTTPError
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from c03d_web import Studio
from c03d_ports import PortScanner


class WebTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.app = Studio(preferences_path=Path(self.temp.name)/'preferences.json')
        self.server = threading.Thread(target=self.app.server.serve_forever, daemon=True)
        self.server.start()
        self.base = self.app.url.split('/#')[0]
        self.client = 'test-page-123'

    def tearDown(self):
        self.app.stop()
        self.server.join(2)
        self.assertFalse(self.app.engine.thread.is_alive())
        self.temp.cleanup()

    def request(self, path, data=None, headers=None):
        h = {'X-Studio-Token': self.app.token}
        if headers: h.update(headers)
        req = Request(self.base + path, json.dumps(data).encode() if data else None, h)
        try:
            with urlopen(req, timeout=2) as r:
                return r.status, r.read(), r.headers
        except HTTPError as exc:
            with exc:
                return exc.code, exc.read(), exc.headers

    def action(self, action, args=None, client=None):
        code, body, _ = self.request('/api/command', dict(client=client or self.client, action=action, args=args or {}))
        return code, json.loads(body)

    def wait_for(self, predicate, heartbeat=True):
        end = time.monotonic()+2
        while time.monotonic()<end:
            if heartbeat: self.action('heartbeat')
            if predicate(): return
            time.sleep(.025)
        self.fail('状态未到达：'+repr(self.app.state))

    def connect(self):
        self.assertEqual(self.action('claim')[0],200)
        code, result=self.action('connect',dict(demo=True,baud=921600,ttl=250))
        self.assertEqual(code,200)
        self.wait_for(lambda:self.app.state.get('latest') is not None)
        self.assertGreaterEqual(self.app.state['completed_id'],result['operation'])

    def test_static_and_authentication(self):
        for path in ('/','/app.js','/app.css'):
            code, body, h=self.request(path)
            self.assertEqual(code,200);self.assertGreater(len(body),100)
            self.assertIn("frame-ancestors 'none'",h['Content-Security-Policy'])
        for header in ({'X-Studio-Token':'bad'},{'Origin':'https://example.org'},{'Host':'example.org'}):
            self.assertEqual(self.request('/api/command',dict(client=self.client,action='claim'),header)[0],403)
        self.assertEqual(self.request('/api/state',headers={'X-Studio-Token':''})[0],403)
        self.assertEqual(self.request('/api/recording/unknown.csv')[0],400)

    def test_servo_action_field_reaches_worker_without_collision(self):
        self.connect()
        code, result = self.action('servo', dict(servo_id=1, action=0, angle_deg=120.5))
        self.assertEqual(code, 200)
        self.wait_for(lambda: self.app.state.get('completed_id', 0) >= result['operation'])
        self.assertEqual(self.app.state['completed_error'], '')
        self.wait_for(lambda: abs(self.app.state['latest'][32]-120.51) < .01)
        self.assertFalse(self.app.state['latest'][20])
        code, result = self.action('servo', dict(servo_id=2, action=1, angle_deg=1))
        self.assertEqual(code, 200)
        self.wait_for(lambda: self.app.state.get('completed_id', 0) >= result['operation'])
        self.assertTrue(self.app.state['completed_error'])
        self.assertEqual(self.app.state['latest'][33], 90)

    def test_owner_validation_and_command_errors(self):
        self.assertEqual(self.action('stop')[0],400)
        self.connect()
        self.assertEqual(self.action('claim',client='another-page')[0],400)
        self.assertEqual(self.action('pi',{'kp':float('nan'),'ki':0})[0],400)
        code,result=self.action('start',dict(command=7,a=1001,b=0,period=.02,duration=5))
        self.assertEqual(code,200)
        self.wait_for(lambda:self.app.state.get('completed_id',0)>=result['operation'])
        self.assertTrue(self.app.state['completed_error'])
        self.assertFalse(self.app.state['controlling'])

    def test_heartbeat_expiry_stops_and_does_not_resume(self):
        self.connect()
        self.action('start',dict(command=2,a=20,b=15,period=.02,duration=0))
        self.wait_for(lambda:self.app.state.get('controlling'))
        self.wait_for(lambda:not self.app.state.get('controlling') and self.app.owner is None,heartbeat=False)
        self.assertEqual(self.action('claim',client='new-page-123')[0],200)
        self.assertFalse(self.app.state['controlling'])

    def test_release_cancels_queued_start(self):
        self.connect()
        self.action('start',dict(command=2,a=10,b=10,period=.02,duration=0))
        self.action('release')
        self.wait_for(lambda: not self.app.engine.motion and self.app.engine.commands.empty(),heartbeat=False)
        self.assertFalse(self.app.engine.client.armed)

    def test_release_monitor_does_not_send_stop(self):
        self.connect()
        self.action('release')
        time.sleep(.1)
        self.assertEqual(self.app.engine.tx_frames,0)

    def test_preferences_store_connection_only(self):
        self.connect()
        saved=json.loads(self.app.preferences_path.read_text(encoding='utf-8'))
        self.assertEqual(set(saved),{'port','baud','ttl'})
        code,body,_=self.request('/api/preferences')
        self.assertEqual(code,200)
        self.assertEqual(json.loads(body),saved)

    def test_ports_route_returns_all_sources_without_opening_serial(self):
        self.app.port_scanner=PortScanner([('test',lambda:[dict(device='COM2'),dict(device='COM19')])],interval=0)
        code,body,_=self.request('/api/ports')
        self.assertEqual(code,200)
        self.assertEqual([p['device'] for p in json.loads(body)['ports']],['COM2','COM19'])
        self.assertIsNone(self.app.engine.serial)

    def test_csv_recording_and_download(self):
        self.connect()
        self.action('record')
        self.wait_for(lambda:self.app.state.get('record_rows',0)>2)
        name=next(iter(self.app.recordings))
        self.assertEqual(self.request('/api/recording/'+name)[0],400)
        self.action('record_stop')
        self.wait_for(lambda:not self.app.state.get('record_path'))
        code,body,_=self.request('/api/recording/'+name)
        self.assertEqual(code,200)
        self.assertIn(b'host_utc,host_monotonic_s,speed_a_rpm',body)
        self.assertGreater(len(body.splitlines()),3)
        self.app.recordings[name].unlink()


if __name__=='__main__':unittest.main()

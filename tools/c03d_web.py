"""本机网页上位机服务：仅标准库HTTP + 既有串口线程，无Node/Qt依赖。"""
from collections import deque
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import math
from pathlib import Path
import secrets
import threading
import time
import webbrowser

from c03d_console import ConsoleEngine
from c03d_host import CHANNEL_NAMES
from c03d_ports import PortScanner

ROOT = Path(__file__).resolve().parents[1]
WEB = Path(__file__).resolve().parent / 'web'


class Studio:
    def __init__(self, engine=None, preferences_path=None):
        self.engine = engine or ConsoleEngine(event_log_dir=ROOT / "recordings" / "events")
        self.port_scanner = PortScanner()
        self.engine.UI_LEASE = .6
        self.preferences_path = preferences_path or ROOT / 'build' / 'studio-preferences.json'
        self.preferences = {}
        try:
            prefs = json.loads(self.preferences_path.read_text(encoding='utf-8'))
            if (isinstance(prefs, dict) and isinstance(prefs.get('port'), str)
                    and prefs.get('baud') in (115200, 921600) and prefs.get('ttl') in (150, 250, 400)):
                self.preferences = {k: prefs[k] for k in ('port', 'baud', 'ttl')}
        except (OSError, ValueError):
            pass
        self.token = secrets.token_urlsafe(32)
        self.lock = threading.RLock()
        self.owner = None
        self.owner_at = 0.0
        self.last_seen = time.monotonic()
        self.state = {'connected': False, 'controlling': False, 'state': '未连接'}
        self.samples = deque(maxlen=3000)
        self.logs = deque(maxlen=500)
        self.sample_id = self.log_id = 0
        self.recordings = {}
        self.finished = threading.Event()
        self.server = ThreadingHTTPServer(('127.0.0.1', 0), self.handler())
        self.port = self.server.server_port
        self.url = f'http://127.0.0.1:{self.port}/#{self.token}'
        self.engine.start()
        self.collector = threading.Thread(target=self.collect, daemon=True)
        self.collector.start()

    def collect(self):
        while not self.finished.wait(.03):
            with self.lock:
                for state in self.engine.drain():
                    for sample in state.pop('samples', []):
                        self.sample_id += 1
                        self.samples.append([self.sample_id, *sample])
                    for stamp, text in state.pop('logs', []):
                        self.log_id += 1
                        self.logs.append([self.log_id, stamp, text])
                    self.state = state
                if self.owner and time.monotonic()-self.owner_at > .8:
                    self.engine.release_control()
                    self.owner = None
                # 关闭页面后的后台自动退出；控制在600ms租约失效时已撤销。
                if time.monotonic()-self.last_seen > 120:
                    threading.Thread(target=self.stop, daemon=True).start()
                    return

    def stop(self):
        if self.finished.is_set(): return
        self.finished.set()
        self.engine.close()
        self.server.shutdown()
        self.server.server_close()

    def check_owner(self, client, touch=False):
        if self.owner != client:
            raise ValueError('此页面没有操作权，请点击“接管本页操作”')
        if touch:
            self.owner_at = time.monotonic()
            self.engine.heartbeat()

    def command(self, data):
        with self.lock:
            client = data.get('client')
            if not isinstance(client, str) or not 8 <= len(client) <= 100:
                raise ValueError('页面标识无效')
            action = data.get('action')
            self.last_seen = time.monotonic()
            if action == 'claim':
                if self.owner and self.owner != client:
                    raise ValueError('另一个页面正在操作，请先在原页面释放或关闭原页面')
                self.owner = client
                self.check_owner(client, touch=True)
                return {'ok': True}
            self.check_owner(client)
            if action == 'heartbeat':
                self.check_owner(client, touch=True)
                return {'ok': True}
            if action in ('stop', 'release', 'disconnect', 'exit'):
                if action == 'disconnect': self.engine.disconnect()
                elif action == 'stop': self.engine.emergency_stop()
                else: self.engine.release_control()
                if action in ('release', 'exit'): self.owner = None
                if action == 'exit': threading.Thread(target=self.stop, daemon=True).start()
                return {'ok': True}
            self.check_owner(client, touch=True)
            args = data.get('args', {})
            if not isinstance(args, dict): raise ValueError('参数格式无效')
            if action == 'connect':
                args = dict(port=str(args.get('port', '')), baud=int(args.get('baud', 921600)),
                            ttl=int(args.get('ttl', 250)), demo=args.get('demo') is True)
                if not args['demo'] and not args['port'].strip(): raise ValueError('请选择或输入串口')
                if args['baud'] not in (115200, 921600) or args['ttl'] not in (150, 250, 400):
                    raise ValueError('波特率或有效期无效')
                self.preferences = {k: args[k] for k in ('port', 'baud', 'ttl')}
                try:
                    self.preferences_path.parent.mkdir(parents=True, exist_ok=True)
                    temporary = self.preferences_path.with_suffix('.tmp')
                    temporary.write_text(json.dumps(self.preferences, ensure_ascii=False), encoding='utf-8')
                    temporary.replace(self.preferences_path)
                except OSError:
                    pass  # 只读目录不影响本次连接；不会保存会话或使能状态。
            elif action in ('start', 'apply'):
                maximum = float(args.get('max_rpm', 60.0))
                relative = args.get('relative', True)
                args = dict(command=int(args['command']), a=float(args['a']), b=float(args['b']),
                            period=float(args['period']), duration=float(args['duration']))
                if args['command'] in (9,11):
                    args['max_rpm'] = maximum
                if args['command'] == 11: args['relative'] = relative
            elif action == 'servo':
                args = dict(servo_id=args['servo_id'], servo_action=args['action'], angle_deg=float(args.get('angle_deg', 0)))
            elif action == 'buzzer':
                args = dict(duration_ms=args['duration_ms'])
            elif action in ('pi','heading_gains'):
                args = dict(kp=float(args['kp']), **({'ki':float(args['ki'])} if action=='pi' else {'kd':float(args['kd'])}))
            elif action == 'record':
                folder = ROOT / 'recordings'
                folder.mkdir(exist_ok=True)
                name = datetime.now().strftime('telemetry-%Y%m%d-%H%M%S-')+secrets.token_hex(3)+'.csv'
                self.recordings[name] = folder/name
                args = {'path': str(folder/name)}
            elif action in ('record_stop', 'hello', 'status'):
                args = {}
            else:
                raise ValueError('不支持的操作')
            if any(isinstance(v, float) and not math.isfinite(v) for v in args.values()):
                raise ValueError('参数必须为有限数')
            operation = self.engine.post(action, **args)
            return {'ok': True, 'operation': operation}

    def handler(self):
        studio = self
        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *args): pass
            def reply(self, body, code=200, kind='application/json; charset=utf-8', extra=None):
                if not isinstance(body, bytes): body=json.dumps(body,ensure_ascii=False,allow_nan=False).encode('utf-8')
                self.send_response(code)
                self.send_header('Content-Type',kind)
                self.send_header('Content-Length',str(len(body)))
                self.send_header('Cache-Control','no-store')
                self.send_header('X-Content-Type-Options','nosniff')
                self.send_header('Referrer-Policy','no-referrer')
                self.send_header('Content-Security-Policy',"default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; frame-ancestors 'none'")
                if extra:
                    for k,v in extra.items():self.send_header(k,v)
                try:
                    self.end_headers()
                    self.wfile.write(body)
                except ConnectionError:
                    pass  # 刷新/关闭页面可能取消正在扫描的HTTP请求。
            def authorized(self):
                host=f'127.0.0.1:{studio.port}'
                return (self.headers.get('Host')==host and
                        self.headers.get('Origin',f'http://{host}')==f'http://{host}' and
                        secrets.compare_digest(self.headers.get('X-Studio-Token',''),studio.token))
            def do_GET(self):
                from urllib.parse import urlsplit,parse_qs
                path=urlsplit(self.path).path
                if path in ('/','/app.css','/app.js','/waveform.js'):
                    if self.headers.get('Host')!=f'127.0.0.1:{studio.port}':return self.reply({'error':'host'},403)
                    file=WEB/({'/':'index.html','/app.css':'app.css','/app.js':'app.js','/waveform.js':'waveform.js'}[path])
                    kind={'/':'text/html','/app.css':'text/css','/app.js':'text/javascript','/waveform.js':'text/javascript'}[path]
                    return self.reply(file.read_bytes(),kind=kind+'; charset=utf-8')
                if not self.authorized():return self.reply({'error':'请从Python启动器打开页面'},403)
                try:
                    if path=='/api/preferences':
                        with studio.lock:
                            return self.reply(studio.preferences)
                    if path=='/api/state':
                        query=parse_qs(urlsplit(self.path).query)
                        cursor=int(query.get('cursor',['0'])[0]);log_cursor=int(query.get('log',['0'])[0])
                        with studio.lock:
                            studio.last_seen=time.monotonic()
                            state=dict(studio.state)
                            state.update(samples=[v for v in studio.samples if v[0]>cursor],
                                         logs=[v for v in studio.logs if v[0]>log_cursor],
                                         owner=studio.owner,channels=CHANNEL_NAMES,
                                         recordings=[n for n,p in studio.recordings.items() if str(p)!=state.get('record_path') and p.exists()])
                        return self.reply(state)
                    if path=='/api/ports':
                        return self.reply(studio.port_scanner.scan())
                    if path.startswith('/api/recording/'):
                        name=path.rsplit('/',1)[1]
                        with studio.lock:
                            p=studio.recordings.get(name)
                            if not p or str(p)==studio.state.get('record_path'):raise ValueError('请先结束记录')
                        return self.reply(p.read_bytes(),kind='text/csv; charset=utf-8',extra={'Content-Disposition':f'attachment; filename="{name}"'})
                    return self.reply({'error':'not found'},404)
                except (ValueError,OSError) as exc:return self.reply({'error':str(exc)},400)
            def do_POST(self):
                if not self.authorized():return self.reply({'error':'无效请求来源'},403)
                if self.path!='/api/command':return self.reply({'error':'not found'},404)
                try:
                    length=int(self.headers.get('Content-Length','0'))
                    if not 0<length<=8192:raise ValueError('请求大小无效')
                    self.connection.settimeout(2)
                    data=json.loads(self.rfile.read(length))
                    if not isinstance(data,dict):raise ValueError('请求格式无效')
                    self.reply(studio.command(data))
                except (ValueError,KeyError,TypeError,RuntimeError,OverflowError,OSError) as exc:self.reply({'error':str(exc)},400)
        return Handler


def main():
    studio=Studio()
    print('C03D Studio 已启动。关闭程序请点击页面左下角“退出上位机”。',flush=True)
    print(studio.url,flush=True)
    threading.Timer(.25,lambda:webbrowser.open(studio.url)).start()
    try: studio.server.serve_forever(poll_interval=.1)
    except KeyboardInterrupt: pass
    finally:
        studio.finished.set()
        studio.engine.close()
        studio.server.server_close()

if __name__=='__main__':main()

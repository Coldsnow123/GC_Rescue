"""只枚举、不打开串口：pyserial信息 + Windows系统端口名兜底。"""
import re
import sys
import threading
import time


def serial_ports():
    from serial.tools import list_ports
    return [dict(device=p.device, description=p.description or '', hwid=p.hwid or '',
                 manufacturer=p.manufacturer or '', serial_number=p.serial_number or '')
            for p in list_ports.comports()]


def windows_device_names():
    """QueryDosDevice包含USB、蓝牙及注册了COM名称的虚拟设备。"""
    import ctypes
    from ctypes import wintypes
    api = ctypes.WinDLL('kernel32', use_last_error=True).QueryDosDeviceW
    api.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, wintypes.DWORD]
    api.restype = wintypes.DWORD
    size = 32768
    while size <= 1048576:
        buffer = ctypes.create_unicode_buffer(size)
        count = api(None, buffer, size)
        if count:
            return [dict(device=name.upper()) for name in buffer[:count].split('\0')
                    if re.fullmatch(r'COM\d+', name, re.IGNORECASE)]
        code = ctypes.get_last_error()
        if code != 122:  # ERROR_INSUFFICIENT_BUFFER
            raise ctypes.WinError(code)
        size *= 2
    raise OSError('Windows设备名列表超过枚举缓冲区上限')


def windows_registry_ports():
    import winreg
    try:
        key = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r'HARDWARE\DEVICEMAP\SERIALCOMM')
    except FileNotFoundError:
        return []
    result = []
    with key:
        for i in range(winreg.QueryInfoKey(key)[1]):
            _, value, _ = winreg.EnumValue(key, i)
            if isinstance(value, str) and re.fullmatch(r'COM\d+', value, re.IGNORECASE):
                result.append(dict(device=value.upper()))
    return result


def port_key(device):
    return device.upper() if re.fullmatch(r'COM\d+', device, re.IGNORECASE) else device


def natural_key(port):
    # COM2排在COM10之前；Linux设备名大小写保持原样。
    return tuple((1, int(s)) if s.isdigit() else (0, s.casefold())
                 for s in re.split(r'(\d+)', port['device']))


class PortScanner:
    def __init__(self, sources=None, rounds=2, interval=.15):
        self.sources = sources if sources is not None else [('pyserial', serial_ports)]
        if sources is None and sys.platform == 'win32':
            self.sources += [('Windows设备名', windows_device_names), ('Windows注册表', windows_registry_ports)]
        self.rounds, self.interval = rounds, interval
        self.lock = threading.Lock()
        self.cached = None
        self.cached_at = 0.0

    def scan(self):
        # 多页面刷新串行化；短缓存合并同时到达的请求，不积累已拔出的历史设备。
        with self.lock:
            if self.cached is not None and time.monotonic()-self.cached_at < .5:
                return self.cached
            ports, failures, succeeded = {}, {}, set()
            for round_index in range(self.rounds):
                for source, enumerate_ports in self.sources:
                    try:
                        rows = enumerate_ports()
                        for row in rows:
                            device = str(row.get('device', '')).strip()
                            if not device:
                                continue
                            device = port_key(device)
                            port = ports.setdefault(device, dict(device=device, description='', hwid='',
                                                                 manufacturer='', serial_number='', sources=[]))
                            if source not in port['sources']:
                                port['sources'].append(source)
                            for field in ('description', 'hwid', 'manufacturer', 'serial_number'):
                                value = row.get(field)
                                if value and value != 'n/a' and not port[field]:
                                    port[field] = str(value)
                        succeeded.add(source)
                        failures.pop(source, None)
                    except (ImportError, OSError, RuntimeError) as exc:
                        failures[source] = ('当前Python未安装pyserial；实物连接需要安装它'
                                            if isinstance(exc, ImportError) else str(exc))
                if round_index+1 < self.rounds:
                    time.sleep(self.interval)
            for port in ports.values():
                if not port['description']:
                    port['description'] = '系统串口（驱动未提供描述）'
            warnings = [f'{source}：{message}' for source, message in failures.items()]
            self.cached = dict(ports=sorted(ports.values(), key=natural_key), warnings=warnings,
                               ok=bool(succeeded), scanned_at=time.time())
            self.cached_at = time.monotonic()
            return self.cached

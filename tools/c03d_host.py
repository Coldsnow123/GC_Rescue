#!/usr/bin/env python3
"""C30D紧凑二进制下行/JustFloat上行客户端，Python 3.10+，Windows / Ubuntu 22.04。
协议处理仅依赖标准库；实际串口使用 pyserial。"""
import argparse
import binascii
from functools import lru_cache
from dataclasses import dataclass
import math
import secrets
import struct
import sys
import time
from c03d_kinematics import rpm_to_mps, mps_to_rpm, twist_to_wheel_mps

TAIL = bytes.fromhex("00 00 80 7F")
MAGIC, VERSION = 3030.0, 3.0
TELEMETRY_CHANNELS = 48
DOWNLINK_VERSION = 2
MAX_PAYLOAD = 64
DEFAULT_TTL_MS = 250
MAX_TTL_MS = 400
OPEN_SESSION = 8
SET_DISTANCE = 9
SERVO_CONTROL = 10
SET_HEADING, HEADING_GAINS, BUZZER = 11, 12, 13
UINT32_MASK = 0xffffffff
FLOAT32_MAX = float.fromhex("0x1.fffffep+127")  # 协议数值格式上限，不是电机转速限幅。
MAX_PWM = 1000.0  # float千分比：500.5=50.05%，1000=100%；板端按实际ARR换算。
HELLO, SET_SPEED, STOP, RUN, GET_STATUS, SET_PI, SET_PWM = range(1, 8)
COMMANDS = {"hello": HELLO, "speed": SET_SPEED, "stop": STOP,
            "run": RUN, "status": GET_STATUS, "pi": SET_PI, "pwm": SET_PWM, "open": OPEN_SESSION}
STATUS_NAMES = {0: "OK", 1: "unknown command", 2: "not armed (send RUN first)", 3: "bad argument", 4: "wrong/retired session",
                5: "expired/future deadline", 6: "duplicate conflict/old sequence", 7: "controller busy", 8: "yaw unavailable/stale"}
CHANNEL_NAMES = (
    "speed_a_rpm", "speed_b_rpm", "target_a_rpm", "target_b_rpm",
    "ax_g", "ay_g", "az_g", "gx_dps", "gy_dps", "gz_dps",
    "pitch_deg", "roll_deg", "imu_yaw_deg", "nav_x_m", "nav_y_m",
    "nav_vx_mps", "nav_vy_mps", "nav_yaw_deg", "nav_yaw_rate_dps",
    "uptime_s", "armed", "ack_sequence", "ack_command", "ack_status",
    "rx_error_discard_count", "rx_dropped_bytes", "tx_skipped",
    "port", "magic", "version", "sample_sequence", "flags",
    "servo1_target_deg", "servo2_target_deg", "servo1_pulse_us", "servo2_pulse_us",
    "servo1_max_deg", "servo2_max_deg", "servo1_action", "servo2_action",
    "heading_target_deg", "heading_error_deg", "heading_state", "heading_task_low16",
    "buzzer_on", "yaw_age_ms", "heading_kp", "heading_kd",
)


def encode_channels(values):
    values = tuple(float(v) for v in values)
    if not 1 <= len(values) <= 48 or not all(math.isfinite(v) for v in values):
        raise ValueError("JustFloat requires 1..48 finite float32 values")
    try:
        body = struct.pack("<" + "f" * len(values), *values)
    except (OverflowError, struct.error) as exc:
        raise ValueError("value exceeds float32") from exc
    return body + TAIL


def decode_frame(frame, channels):
    if not 1 <= channels <= 48 or len(frame) != 4 * (channels + 1) or frame[-4:] != TAIL:
        raise ValueError("bad JustFloat size/tail")
    values = struct.unpack("<" + "f" * channels, frame[:-4])
    if not all(math.isfinite(v) for v in values):
        raise ValueError("non-finite channel")
    return values


def build_command(command, sequence, a=0.0, b=0.0, *, session=None, deadline=None, task_id=None, max_rpm=None, servo_id=None, action=None, angle_deg=0.0, relative=None, duration_ms=None):
    if command not in (*COMMANDS.values(), SET_DISTANCE, SERVO_CONTROL, SET_HEADING, HEADING_GAINS, BUZZER) or int(command) != command:
        raise ValueError("unknown command")
    if type(sequence) is not int or not 0 <= sequence <= 65535:
        raise ValueError("sequence must be an integer in 0..65535")
    a, b = float(a), float(b)
    if not (math.isfinite(a) and math.isfinite(b)):
        raise ValueError("arguments must be finite")
    if max(abs(a), abs(b)) > FLOAT32_MAX:
        raise ValueError("arguments exceed finite float32 range")
    if command == SET_PI and not (0 <= a <= 100 and 0 <= b <= 100):
        raise ValueError("PI gains must be in 0..100")
    if command == SET_PWM and not (0 <= a <= MAX_PWM and 0 <= b <= MAX_PWM):
        raise ValueError("PWM must be finite float values in 0..1000")
    if command not in (SET_SPEED, SET_PI, SET_PWM, SET_DISTANCE, SET_HEADING, HEADING_GAINS) and (a != 0 or b != 0):
        raise ValueError("reserved arguments must be zero")
    if command == SET_DISTANCE:
        if type(task_id) is not int or not 1 <= task_id <= UINT32_MASK:
            raise ValueError("distance task_id must be nonzero uint32, increasing per session")
        if max_rpm is None or not math.isfinite(max_rpm) or not 0 < max_rpm <= FLOAT32_MAX:
            raise ValueError("distance max_rpm must be a positive finite float32 value")
        if _f32(max_rpm) == 0:
            raise ValueError("distance max_rpm is too small for float32")
        if max(abs(a), abs(b)) > 20:
            raise ValueError("relative wheel distances must be in [-20,20] metres")
    elif command == SET_HEADING:
        if type(task_id) is not int or not 1 <= task_id <= UINT32_MASK:
            raise ValueError("heading task_id must be increasing nonzero uint32")
        if abs(a) > 180 or b != 0 or type(relative) is not bool:
            raise ValueError("heading angle must be -180..180, b=0, relative bool")
        if max_rpm is None or not math.isfinite(max_rpm) or not 0 < max_rpm <= 100 or _f32(max_rpm) == 0:
            raise ValueError("heading max_rpm must be in (0,100] (gyro measurement range)")
    elif task_id is not None or max_rpm is not None:
        raise ValueError("distance arguments only apply to SET_DISTANCE")
    if command == SERVO_CONTROL:
        if type(servo_id) is not int or servo_id not in (1, 2):
            raise ValueError("servo_id must be 1 (camera) or 2 (ring)")
        if type(action) is not int or action not in (0, 1, 2, 3):
            raise ValueError("servo action must be 0..3")
        angle_deg = float(angle_deg)
        if not math.isfinite(angle_deg) or not 0 <= angle_deg <= 180:
            raise ValueError("servo angle must be finite 0..180 degrees")
        if action != 0 and angle_deg != 0:
            raise ValueError("preset/center command angle must be zero")
    elif servo_id is not None or action is not None or angle_deg != 0:
        raise ValueError("servo arguments only apply to SERVO_CONTROL")
    if command != SET_HEADING and relative is not None:
        raise ValueError("relative applies only to heading")
    if command == HEADING_GAINS and not (0 < a <= 20 and 0 <= b <= 5):
        raise ValueError("heading Kp must be (0,20], Kd [0,5]")
    if command == BUZZER:
        if type(duration_ms) is not int or not 0 <= duration_ms <= 10000:
            raise ValueError("buzzer duration_ms must be integer 0..10000")
    elif duration_ms is not None:
        raise ValueError("duration_ms applies only to buzzer")
    payload = b""
    if command in (OPEN_SESSION, RUN, SET_SPEED, SET_PWM, SET_PI, SET_DISTANCE, SERVO_CONTROL, SET_HEADING, HEADING_GAINS, BUZZER):
        if type(session) is not int or not 1 <= session <= UINT32_MASK:
            raise ValueError("this command requires a nonzero uint32 session")
        if type(deadline) is not int or not 0 <= deadline <= UINT32_MASK:
            raise ValueError("this command requires a board-tick deadline")
        payload = struct.pack("<II", session, deadline)
        if command in (SET_SPEED, SET_PI, SET_PWM, HEADING_GAINS):
            payload += struct.pack("<ff", a, b)
        elif command == SET_DISTANCE:
            payload += struct.pack("<Ifff", task_id, a, b, max_rpm)
        elif command == SET_HEADING:
            payload += struct.pack("<IffI", task_id, a, max_rpm, int(relative))
        elif command == BUZZER:
            payload += struct.pack("<I", duration_ms)
        elif command == SERVO_CONTROL:
            payload += struct.pack("<BBf", servo_id, action, angle_deg)
    body = struct.pack("<BBBBH", DOWNLINK_VERSION, command, len(payload), 0, sequence) + payload
    return b"\xa5\x5a" + body + struct.pack("<H", binascii.crc_hqx(body, 0xffff))


def decode_command(frame):
    if len(frame) < 10 or frame[:2] != b"\xa5\x5a":
        raise ValueError("bad compact frame")
    version, command, length, flags, sequence = struct.unpack_from("<BBBBH", frame, 2)
    if version != DOWNLINK_VERSION or flags != 0 or length > MAX_PAYLOAD or len(frame) != length + 10:
        raise ValueError("bad compact header/length")
    if binascii.crc_hqx(frame[2:-2], 0xffff) != struct.unpack_from("<H", frame, len(frame)-2)[0]:
        raise ValueError("CRC mismatch")
    return command, sequence, frame[8:-2]


def _f32(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


MILLI_F32 = _f32(0.001)


def _board_uptime(tick):
    # 精确模拟固件的两次float32舍入和0.001f常数。
    return _f32(_f32(tick) * MILLI_F32)


@lru_cache(maxsize=64)
def uptime_tick_bounds(seconds):
    """二分求产生该遥测值的最早/最晚HAL tick；不把不确定度推到未来。"""
    if not math.isfinite(seconds) or seconds < 0 or seconds > _board_uptime(UINT32_MASK):
        raise ValueError("invalid board uptime")
    def bound(strict):
        low, high = 0, 1 << 32
        while low < high:
            middle = (low + high) // 2
            value = _board_uptime(middle)
            if value > seconds or (not strict and value == seconds):
                high = middle
            else:
                low = middle + 1
        return low
    earliest, latest = bound(False), bound(True) - 1
    if earliest > latest or earliest > UINT32_MASK or _board_uptime(earliest) != seconds:
        raise ValueError("uptime does not match firmware float32 encoding")
    return earliest, latest


def _integer(v, lo, hi):
    return math.isfinite(v) and lo <= v <= hi and v == int(v)


def valid_telemetry(v):
    return (len(v) in (32, 40, 48) and (len(v), v[29]) in ((32, 1.0), (40, 2.0), (48, 3.0)) and v[28] == MAGIC
            and v[20] in (0.0, 1.0) and _integer(v[21], -1, 65535)
            and _integer(v[22], 0, 255) and _integer(v[23], -1, 8 if len(v) == 48 else 7)
            and v[27] in (0.0, 1.0) and _integer(v[30], 0, 65535)
            and _integer(v[31], 0, 255 if len(v) == 48 else 63 if len(v) == 40 else 31)
            and (len(v) == 32 or (
                all(0 <= v[i] <= 180 for i in (32, 33))
                and all(_integer(v[i], 500, 2500) for i in (34, 35))
                and v[36] == v[37] == 180
                and all(_integer(v[i], 0, 3) for i in (38, 39))))
            and (len(v) != 48 or (-180 <= v[40] <= 180 and -180 <= v[41] <= 180
                and _integer(v[42], 0, 2) and _integer(v[43], 0, 65535)
                and v[44] in (0, 1) and _integer(v[45], 0, 65535)
                and 0 < v[46] <= 20 and 0 <= v[47] <= 5)))


class StreamDecoder:
    """有界滑窗；默认识别32路v1、40路v2和48路v3，也支持显式指定通道数。"""
    def __init__(self, channels=None, validator=valid_telemetry):
        if channels is not None and not 1 <= channels <= 48:
            raise ValueError("invalid channel count")
        self.channels, self.validator = channels, validator
        self.frame_bytes = 4 * ((channels or 48) + 1)
        self.buffer = bytearray()
        self.discarded = 0

    def feed(self, data):
        frames = []
        for byte in data:
            self.buffer.append(byte)
            if self.buffer[-4:] == TAIL:
                for channels in ((self.channels,) if self.channels else (48, 40, 32)):
                    size = 4 * (channels + 1)
                    if len(self.buffer) < size:
                        continue
                    try:
                        values = decode_frame(bytes(self.buffer[-size:]), channels)
                        if self.validator is not None and not self.validator(values):
                            continue
                    except ValueError:
                        continue
                    self.discarded += len(self.buffer) - size
                    self.buffer.clear()
                    frames.append(values)
                    break
            if len(self.buffer) >= self.frame_bytes:
                del self.buffer[0]
                self.discarded += 1
        return frames


@dataclass(frozen=True)
class Telemetry:
    values: tuple

    @property
    def ack(self):
        return tuple(int(self.values[i]) for i in (21, 22, 23))

    @property
    def armed(self):
        return bool(self.values[20])

    @property
    def control_mode(self):
        flags = int(self.values[31])
        return "heading" if flags & 64 else "position" if flags & 8 else "pwm" if flags & 4 else "speed"

    @property
    def position_done(self):
        return self.control_mode == "position" and bool(int(self.values[31]) & 16)

    @property
    def heading_done(self):
        return self.control_mode == "heading" and bool(int(self.values[31]) & 128)

    @property
    def speed_mps(self):
        return tuple(rpm_to_mps(v) for v in self.values[:2])

    @property
    def target_mps(self):
        return tuple(rpm_to_mps(v) for v in self.values[2:4])

    def as_dict(self):
        return dict(zip(CHANNEL_NAMES, self.values))


class C30DClient:
    """单线程调用；request等待ACK，send_speed/send_pwm不等逐包ACK。"""
    def __init__(self, serial_port, ack_timeout=0.25, ttl_ms=DEFAULT_TTL_MS,
                 telemetry_callback=None):
        if not math.isfinite(ack_timeout) or not 0.05 <= ack_timeout <= 0.4:
            raise ValueError("ack_timeout must be 0.05..0.4 seconds")
        if type(ttl_ms) is not int or not 80 <= ttl_ms <= MAX_TTL_MS:
            raise ValueError("ttl_ms must be integer 80..400")
        self.serial, self.ack_timeout, self.ttl_ms = serial_port, ack_timeout, ttl_ms
        self.decoder = StreamDecoder()
        self.sequence = secrets.randbelow(65536)
        self.latest = None
        self.latest_at = 0.0
        self.session = None
        self.may_control = False
        self.armed = False
        self._reset_seen = False
        self.telemetry_callback = telemetry_callback
        self._control_fault = None
        self.cancelled = None

    def _check_cancelled(self):
        if self.cancelled is not None and self.cancelled():
            raise InterruptedError("control operation cancelled")

    def poll(self):
        waiting = self.serial.in_waiting
        if waiting <= 0:
            return []
        packets = []
        for values in self.decoder.feed(self.serial.read(min(4096, waiting))):
            packet = Telemetry(values)
            if self.latest is not None:
                if values[19] < self.latest.values[19]:
                    self.session = None
                    self.armed = False
                    self._reset_seen = True
                else:
                    delta = (int(values[30])-int(self.latest.values[30])) & 0xffff
                    if delta == 0 or delta >= 0x8000:
                        continue
            self.latest, self.latest_at = packet, time.monotonic()
            if self.armed and (not packet.armed or packet.ack[2] > 0):
                self.armed = False
                self._control_fault = "board stopped/rejected control: " + str(packet.ack)
            packets.append(packet)
            if self.telemetry_callback is not None:
                self.telemetry_callback(packet)
        return packets

    def _wait_telemetry(self):
        end = time.monotonic()+self.ack_timeout
        while time.monotonic() < end:
            self._check_cancelled()
            self.poll()
            if self.latest is not None and time.monotonic()-self.latest_at < 0.1:
                return
            time.sleep(0.001)
        raise TimeoutError("no fresh JustFloat telemetry")

    def _deadline(self):
        self.poll()
        if self.latest is None:
            raise TimeoutError("no board uptime; read telemetry before control")
        low, high = uptime_tick_bounds(self.latest.values[19])
        age_ms = (time.monotonic()-self.latest_at)*1000
        baud = getattr(self.serial, "baudrate", 115200)
        wire_ms = (len(self.latest.values)+1)*4*10*1000/max(baud, 1)
        # 延迟只消耗有效期，不从PC时间外推并延长板端deadline。
        if high-low > 50 or self.ttl_ms-(high-low)-age_ms-wire_ms < 20:
            raise TimeoutError("telemetry stale/coarse; refusing to extend a motion target")
        return (low+self.ttl_ms) & UINT32_MASK

    def _next_sequence(self):
        self.sequence = (self.sequence+1) & 0xffff
        if self.latest is not None and self.sequence == self.latest.ack[0]:
            self.sequence = (self.sequence+1) & 0xffff
        return self.sequence

    def _write(self, frame):
        if frame[3] != STOP:
            self._check_cancelled()
        if self.serial.write(frame) != len(frame):
            raise IOError("incomplete serial write")

    def _wait_ack(self, sequence, command):
        end = time.monotonic()+self.ack_timeout
        while time.monotonic() < end:
            self._check_cancelled()
            for packet in self.poll():
                seq, cmd, status = packet.ack
                if (seq, cmd) == (sequence, command) and status >= 0:
                    if status != 0:
                        raise RuntimeError("command rejected: "+STATUS_NAMES.get(status, str(status)))
                    return packet
            time.sleep(0.001)
        raise TimeoutError("ACK timed out; command may have arrived; no automatic retry/RUN")

    def request(self, command, a=0.0, b=0.0, *, task_id=None, max_rpm=None, relative=None, duration_ms=None):
        if command == OPEN_SESSION:
            return self.open_session()
        if command in (RUN, SET_SPEED, SET_PWM, SET_PI, SET_DISTANCE, SET_HEADING, HEADING_GAINS, BUZZER) and self.session is None:
            raise RuntimeError("no session; call open_session/arm explicitly")
        if command != STOP:
            self._wait_telemetry()
        seq = self._next_sequence()
        deadline = self._deadline() if command in (RUN, SET_SPEED, SET_PWM, SET_PI, SET_DISTANCE, SET_HEADING, HEADING_GAINS, BUZZER) else None
        frame = build_command(command, seq, a, b, session=self.session, deadline=deadline,
                              task_id=task_id, max_rpm=max_rpm, relative=relative, duration_ms=duration_ms)
        self._write(frame)
        if command == STOP:
            self.session = None
            self.armed = False
            self.may_control = False
        return self._wait_ack(seq, command)

    def open_session(self):
        if self.session is not None:
            raise RuntimeError("session already open; stop before opening another")
        self._wait_telemetry()
        # HELLO ACK确认当前固件接收v2下行帧。
        self.request(HELLO)
        sid = secrets.randbelow(UINT32_MASK)+1
        seq = self._next_sequence()
        self._write(build_command(OPEN_SESSION, seq, session=sid, deadline=self._deadline()))
        packet = self._wait_ack(seq, OPEN_SESSION)
        self.session, self.may_control, self._reset_seen = sid, True, False
        self._control_fault = None
        return packet

    def arm(self):
        if self.session is None:
            self.open_session()
        packet = self.request(RUN)
        self.armed = True
        return packet

    def set_servo(self, servo_id, action=0, angle_deg=0.0):
        """停机调试用：打开临时会话、等待ACK后释放；不发送RUN，不改变舵机保持。"""
        # 在任何写操作之前完成参数与固件能力校验。
        build_command(SERVO_CONTROL, 0, session=1, deadline=1,
                      servo_id=servo_id, action=action, angle_deg=angle_deg)
        self._wait_telemetry()
        if len(self.latest.values) < 40:
            raise RuntimeError("firmware has no servo telemetry; flash the new firmware first")
        if self.armed or self.latest.armed:
            raise RuntimeError("stop wheels before synchronous servo tuning")
        opened = self.session is None
        try:
            if opened:
                self.open_session()
            seq = self._next_sequence()
            self._write(build_command(SERVO_CONTROL, seq, session=self.session,
                                      deadline=self._deadline(), servo_id=servo_id,
                                      action=action, angle_deg=angle_deg))
            return self._wait_ack(seq, SERVO_CONTROL)
        finally:
            if opened and self.may_control:
                self.stop_best_effort()  # STOP只停车和释放会话，舵机保持最后目标。

    def set_speed(self, a, b):
        return self.request(SET_SPEED, a, b)

    def set_pwm(self, a, b):
        return self.request(SET_PWM, a, b)

    def send_target(self, command, a, b, *, task_id=None, max_rpm=None, relative=None):
        if command not in (SET_SPEED, SET_PWM, SET_DISTANCE, SET_HEADING):
            raise ValueError("stream only supports speed/PWM/distance/heading")
        self.poll()
        deadline = self._deadline()
        if self.session is None or not self.armed or self._reset_seen:
            raise RuntimeError(self._control_fault or "not armed/reconnected; explicit arm required")
        seq = self._next_sequence()
        self._write(build_command(command, seq, a, b, session=self.session, deadline=deadline,
                                  task_id=task_id, max_rpm=max_rpm, relative=relative))
        return seq

    def send_speed(self, a, b):
        return self.send_target(SET_SPEED, a, b)

    def send_pwm(self, a, b):
        return self.send_target(SET_PWM, a, b)

    def set_speed_mps(self, a_mps, b_mps):
        """双轮切向速度m/s→rpm；不自动使能，等待本条ACK。"""
        return self.set_speed(mps_to_rpm(a_mps), mps_to_rpm(b_mps))

    def send_speed_mps(self, a_mps, b_mps):
        """ROS定时器中周期调用；仍发送兼容原固件的rpm速度命令。"""
        return self.send_speed(mps_to_rpm(a_mps), mps_to_rpm(b_mps))

    def send_twist(self, linear_mps, angular_rad_s, *, track_width_m, a_is_left):
        if type(a_is_left) is not bool:
            raise ValueError("a_is_left must explicitly identify the left wheel")
        left, right = twist_to_wheel_mps(linear_mps, angular_rad_s, track_width_m)
        return self.send_speed_mps(left, right) if a_is_left else self.send_speed_mps(right, left)

    def set_distance(self, task_id, a_m, b_m, max_rpm=60.0):
        """新相对任务，等待接受ACK；之后必须周期send_distance同ID/参数续期。"""
        return self.request(SET_DISTANCE, a_m, b_m, task_id=task_id, max_rpm=max_rpm)

    def send_distance(self, task_id, a_m, b_m, max_rpm=60.0):
        """同ID重发只续期，不重置原点；换目标须使用更大的ID。"""
        return self.send_target(SET_DISTANCE, a_m, b_m, task_id=task_id, max_rpm=max_rpm)

    def require_heading(self):
        self._wait_telemetry()
        if len(self.latest.values) != 48 or self.latest.values[45] > 50 or int(self.latest.values[31]) & 33:
            raise RuntimeError("heading requires v3 telemetry and fresh valid yaw")

    def set_heading(self, task_id, angle_deg, max_rpm=40.0, relative=True):
        """接受原地转角任务；相对当前航向或开机零点绝对航向，最短路径。"""
        self.require_heading()
        return self.request(SET_HEADING, angle_deg, task_id=task_id, max_rpm=max_rpm, relative=relative)

    def send_heading(self, task_id, angle_deg, max_rpm=40.0, relative=True):
        return self.send_target(SET_HEADING, angle_deg, 0, task_id=task_id, max_rpm=max_rpm, relative=relative)

    def _setting(self, command, a=0.0, b=0.0, **kwargs):
        build_command(command, 0, a, b, session=1, deadline=1, **kwargs)
        self._wait_telemetry()
        if len(self.latest.values) != 48:
            raise RuntimeError("command requires v3 firmware")
        if self.armed or self.latest.armed:
            raise RuntimeError("use asynchronous send_buzzer/send_servo during wheel motion")
        opened = self.session is None
        try:
            if opened: self.open_session()
            return self.request(command, a, b, **kwargs)
        finally:
            if opened and self.may_control: self.stop_best_effort()

    def set_heading_gains(self, kp, kd):
        return self._setting(HEADING_GAINS, kp, kd)

    def set_buzzer(self, duration_ms=500):
        """停车调试：0关闭，1..10000ms定时鸣叫；不使能车轮。"""
        return self._setting(BUZZER, duration_ms=duration_ms)

    def _send_aux(self, command, **kwargs):
        self.poll()
        if self.session is None or self._reset_seen:
            raise RuntimeError("open a session before auxiliary command")
        if self.latest is None or len(self.latest.values) < (48 if command == BUZZER else 40):
            raise RuntimeError("firmware does not support this auxiliary command")
        seq = self._next_sequence()
        self._write(build_command(command, seq, session=self.session, deadline=self._deadline(), **kwargs))
        return seq

    def send_servo(self, servo_id, action=0, angle_deg=0.0):
        """鲁班猫非阻塞接口，可与车轮共存；不续车轮期限，后续继续运动续期。"""
        return self._send_aux(SERVO_CONTROL, servo_id=servo_id, action=action, angle_deg=angle_deg)

    def send_buzzer(self, duration_ms=500):
        return self._send_aux(BUZZER, duration_ms=duration_ms)

    def stop(self):
        return self.request(STOP)

    def stop_best_effort(self):
        self.session = None
        self.armed = self.may_control = False
        try:
            self._write(build_command(STOP, self._next_sequence()))
            return True
        except Exception:
            return False


def print_packet(packet):
    v = packet.values
    print(f"port={int(v[27])} seq={int(v[30])} armed={int(v[20])} mode={packet.control_mode} "
          f"rpm=({v[0]:.2f},{v[1]:.2f}) target=({v[2]:.2f},{v[3]:.2f}) "
          f"xyz_g=({v[4]:.3f},{v[5]:.3f},{v[6]:.3f}) yaw={v[12]:.2f} "
          f"nav=({v[13]:.3f},{v[14]:.3f}) ack={packet.ack} flags={int(v[31])}")


def main(argv=None):
    parser = argparse.ArgumentParser(description="C30D二进制v2下行 / 兼容32/40/48通道JustFloat上行")
    parser.add_argument("--port", help="COM7 / /dev/ttyUSB0")
    parser.add_argument("--baud", type=int, default=921600)
    parser.add_argument("--hex", action="store_true", help="离线组帧；运动帧需要真实会话和板端deadline")
    parser.add_argument("--sequence", type=int, default=1)
    parser.add_argument("--session", type=lambda x: int(x, 0))
    parser.add_argument("--deadline", type=lambda x: int(x, 0), help="板端HAL tick绝对毫秒")
    parser.add_argument("--ttl", type=int, default=DEFAULT_TTL_MS)
    parser.add_argument("--duration", type=float, default=5.0)
    parser.add_argument("--period", type=float, default=0.05, help="目标刷新周期0.005..0.1秒")
    parser.add_argument("command", choices=[*COMMANDS, "stream", "ports"])
    parser.add_argument("a", nargs="?", type=float)
    parser.add_argument("b", nargs="?", type=float)
    args = parser.parse_args(argv)
    if args.command in ("speed", "pi", "pwm") and (args.a is None or args.b is None):
        parser.error("speed/pi/pwm需要两个数值")
    a = 0.0 if args.a is None else args.a
    b = 0.0 if args.b is None else args.b
    try:
        if args.hex:
            if args.command not in COMMANDS:
                parser.error("--hex仅用于下行命令")
            print(build_command(COMMANDS[args.command], args.sequence, a, b,
                                session=args.session, deadline=args.deadline).hex(" ").upper())
            return 0
        if not (math.isfinite(args.duration) and args.duration > 0 and
                math.isfinite(args.period) and 0.005 <= args.period <= 0.1):
            parser.error("duration>0，period在0.005..0.1秒")
        import serial
        if args.command == "ports":
            from serial.tools import list_ports
            for port in list_ports.comports():
                print(port.device, port.description)
            return 0
        if not args.port:
            parser.error("请指定--port")
        with serial.Serial(args.port, args.baud, timeout=0, write_timeout=0.1) as ser:
            ser.reset_input_buffer()
            ser.reset_output_buffer()
            client = C30DClient(ser, ttl_ms=args.ttl)
            try:
                if args.command == "stream":
                    while True:
                        for packet in client.poll():
                            print_packet(packet)
                        time.sleep(0.002)
                elif args.command in ("speed", "pwm"):
                    client.arm()
                    send = client.send_speed if args.command == "speed" else client.send_pwm
                    end, next_print = time.monotonic()+args.duration, 0.0
                    while time.monotonic() < end:
                        begin = time.monotonic()
                        send(a, b)
                        if client.latest and client.latest.ack[2] > 0:
                            raise RuntimeError("board rejected streamed command: "+str(client.latest.ack))
                        if begin >= next_print and client.latest:
                            print_packet(client.latest)
                            next_print = begin+0.2
                        time.sleep(max(0.0, args.period-(time.monotonic()-begin)))
                    print_packet(client.stop())
                elif args.command == "run":
                    print_packet(client.arm())
                    print("RUN只使能零目标；单独CLI退出后会STOP。持续运动请使用speed/pwm。")
                elif args.command == "open":
                    print_packet(client.open_session())
                elif args.command == "pi":
                    client.open_session()
                    print_packet(client.request(SET_PI, a, b))
                else:
                    print_packet(client.request(COMMANDS[args.command], a, b))
            finally:
                if client.may_control or args.command == "stop":
                    client.stop_best_effort()
        return 0
    except KeyboardInterrupt:
        return 130
    except ImportError:
        print("缺少pyserial：python -m pip install pyserial", file=sys.stderr)
        return 2
    except Exception as exc:
        print(str(exc), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())

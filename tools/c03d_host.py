#!/usr/bin/env python3
"""C30D JustFloat 调试工具/客户端，Python 3.10+，Windows / Ubuntu 22.04。
协议处理仅依赖标准库；实际串口使用 pyserial。"""
import argparse
from dataclasses import dataclass
import math
import secrets
import struct
import sys
import time

TAIL = bytes.fromhex("00 00 80 7F")
MAGIC, VERSION = 3030.0, 1.0
COMMAND_CHANNELS, TELEMETRY_CHANNELS = 6, 32
MAX_TARGET_RPM = 100.0  # 与 protocol.h 的软件调试限幅同步，不是电机规格。
MAX_PWM = 1000.0  # float千分比：500.5=50.05%，1000=100%；板端按实际ARR换算。
HELLO, SET_SPEED, STOP, RUN, GET_STATUS, SET_PI, SET_PWM = range(1, 8)
COMMANDS = {"hello": HELLO, "speed": SET_SPEED, "stop": STOP,
            "run": RUN, "status": GET_STATUS, "pi": SET_PI, "pwm": SET_PWM}
STATUS_NAMES = {0: "OK", 1: "unknown command", 2: "not armed (send RUN first)", 3: "bad argument"}
CHANNEL_NAMES = (
    "speed_a_rpm", "speed_b_rpm", "target_a_rpm", "target_b_rpm",
    "ax_g", "ay_g", "az_g", "gx_dps", "gy_dps", "gz_dps",
    "pitch_deg", "roll_deg", "imu_yaw_deg", "nav_x_m", "nav_y_m",
    "nav_vx_mps", "nav_vy_mps", "nav_yaw_deg", "nav_yaw_rate_dps",
    "uptime_s", "armed", "ack_sequence", "ack_command", "ack_status",
    "rx_error_discard_count", "rx_dropped_bytes", "tx_skipped",
    "port", "magic", "version", "sample_sequence", "flags",
)


def encode_channels(values):
    values = tuple(float(v) for v in values)
    if not 1 <= len(values) <= 32 or not all(math.isfinite(v) for v in values):
        raise ValueError("JustFloat requires 1..32 finite float32 values")
    try:
        body = struct.pack("<" + "f" * len(values), *values)
    except (OverflowError, struct.error) as exc:
        raise ValueError("value exceeds float32") from exc
    return body + TAIL


def decode_frame(frame, channels):
    if not 1 <= channels <= 32 or len(frame) != 4 * (channels + 1) or frame[-4:] != TAIL:
        raise ValueError("bad JustFloat size/tail")
    values = struct.unpack("<" + "f" * channels, frame[:-4])
    if not all(math.isfinite(v) for v in values):
        raise ValueError("non-finite channel")
    return values


def build_command(command, sequence, a=0.0, b=0.0):
    if command not in COMMANDS.values() or int(command) != command:
        raise ValueError("unknown command")
    if not isinstance(sequence, int) or not 0 <= sequence <= 65535:
        raise ValueError("sequence must be an integer in 0..65535")
    a, b = float(a), float(b)
    if not (math.isfinite(a) and math.isfinite(b)):
        raise ValueError("arguments must be finite")
    if command == SET_SPEED:
        if max(abs(a), abs(b)) > MAX_TARGET_RPM:
            raise ValueError("speed exceeds software limit +/-100 rpm")
    elif command == SET_PI:
        if not (0 <= a <= 100 and 0 <= b <= 100):
            raise ValueError("PI gains must be in 0..100")
    elif command == SET_PWM:
        if not (0.0 <= a <= MAX_PWM and 0.0 <= b <= MAX_PWM):
            raise ValueError("PWM must be finite float values in 0.0..1000.0")
    elif a != 0 or b != 0:
        raise ValueError("reserved arguments must be zero")
    return encode_channels((MAGIC, VERSION, command, sequence, a, b))


def _integer(v, lo, hi):
    return math.isfinite(v) and lo <= v <= hi and v == int(v)


def valid_telemetry(v):
    return (len(v) == 32 and v[28] == MAGIC and v[29] == VERSION
            and v[20] in (0.0, 1.0) and _integer(v[21], -1, 65535)
            and _integer(v[22], 0, 255) and _integer(v[23], -1, 3)
            and v[27] in (0.0, 1.0) and _integer(v[30], 0, 65535)
            and _integer(v[31], 0, 7))


class StreamDecoder:
    """持久、有界的滑动窗口；read超时不丢掉半帧。"""
    def __init__(self, channels=32, validator=valid_telemetry):
        if not 1 <= channels <= 32:
            raise ValueError("invalid channel count")
        self.channels, self.validator = channels, validator
        self.frame_bytes = 4 * (channels + 1)
        self.buffer = bytearray()
        self.discarded = 0

    def feed(self, data):
        frames = []
        for byte in data:
            self.buffer.append(byte)
            if len(self.buffer) < self.frame_bytes:
                continue
            try:
                values = decode_frame(bytes(self.buffer), self.channels)
                if self.validator is not None and not self.validator(values):
                    raise ValueError("invalid schema")
            except ValueError:
                del self.buffer[0]
                self.discarded += 1
                continue
            self.buffer.clear()
            frames.append(values)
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
        return "pwm" if int(self.values[31]) & 4 else "speed"

    def as_dict(self):
        return dict(zip(CHANNEL_NAMES, self.values))


class C30DClient:
    """同一串口只允许一个未完成请求；不自动重试或重使能电机。"""
    def __init__(self, serial_port, ack_timeout=0.25):
        if not math.isfinite(ack_timeout) or not 0.05 <= ack_timeout <= 0.4:
            raise ValueError("ack_timeout must be 0.05..0.4 seconds")
        self.serial = serial_port
        self.decoder = StreamDecoder()
        self.ack_timeout = ack_timeout
        self.sequence = secrets.randbelow(65536)
        self.latest = None

    def poll(self):
        packets = []
        data = self.serial.read(min(4096, self.serial.in_waiting or 1))
        for values in self.decoder.feed(data):
            packet = Telemetry(values)
            self.latest = packet
            packets.append(packet)
        return packets

    def _next_sequence(self):
        self.sequence = (self.sequence + 1) & 0xFFFF
        if self.latest is not None and self.sequence == self.latest.ack[0]:
            self.sequence = (self.sequence + 1) & 0xFFFF
        return self.sequence

    def request(self, command, a=0.0, b=0.0):
        # 先取得板端锁存序号，避免新会话把遗留ACK当本次确认。
        if self.latest is None and command != STOP:
            deadline = time.monotonic() + self.ack_timeout
            while self.latest is None and time.monotonic() < deadline:
                self.poll()
            if self.latest is None:
                raise TimeoutError("no JustFloat telemetry (check port/baud/firmware)")
        sequence = self._next_sequence()
        frame = build_command(command, sequence, a, b)
        count = self.serial.write(frame)
        if count != len(frame):
            raise IOError("incomplete serial write")
        deadline = time.monotonic() + self.ack_timeout
        while time.monotonic() < deadline:
            for packet in self.poll():
                seq, cmd, status = packet.ack
                if seq == sequence and cmd == command and status >= 0:
                    if status != 0:
                        raise RuntimeError("command rejected: " + STATUS_NAMES.get(status, str(status)))
                    return packet
        raise TimeoutError("ACK timed out; command may have arrived, no automatic retry")

    def arm(self):
        return self.request(RUN)

    def set_speed(self, a, b):
        return self.request(SET_SPEED, a, b)

    def set_pwm(self, a, b):
        """设置双轮正向PWM：float 0..1000，500.5=50.05%；需先arm并周期刷新。"""
        return self.request(SET_PWM, a, b)

    def stop(self):
        return self.request(STOP)

    def stop_best_effort(self):
        # 不等待遥测，失联/异常退出时仍尝试发STOP；真正保障是板端500ms看门狗。
        frame = build_command(STOP, self._next_sequence())
        try:
            self.serial.write(frame)
        except Exception:
            return False
        return True


def print_packet(packet):
    v = packet.values
    print(f"port={int(v[27])} seq={int(v[30])} armed={int(v[20])} mode={packet.control_mode} "
          f"rpm=({v[0]:.2f},{v[1]:.2f}) target=({v[2]:.2f},{v[3]:.2f}) "
          f"xyz_g=({v[4]:.3f},{v[5]:.3f},{v[6]:.3f}) yaw={v[12]:.2f} "
          f"nav=({v[13]:.3f},{v[14]:.3f}) ack={packet.ack} flags={int(v[31])}")


def main(argv=None):
    parser = argparse.ArgumentParser(description="C30D / VOFA+ JustFloat 双串口调试",
        epilog="speed/pwm：先RUN一次、周期设值、结束STOP。pwm A B为0.0..1000.0浮点千分比；500.5=50.05%，1000=100%。")
    parser.add_argument("--port", help="Windows COM7 / Ubuntu /dev/ttyUSB0")
    parser.add_argument("--baud", type=int, default=921600, help="USART3=921600，USART2=115200")
    parser.add_argument("--hex", action="store_true", help="只打印可粘贴到VOFA Hex发送框的命令，不连接串口")
    parser.add_argument("--sequence", type=int, default=1, help="Hex命令序号")
    parser.add_argument("--duration", type=float, default=5.0, help="speed/pwm持续秒数，结束发送STOP")
    parser.add_argument("--period", type=float, default=0.1, help="speed/pwm刷新周期0.05..0.2秒")
    parser.add_argument("command", choices=[*COMMANDS, "stream", "ports"])
    parser.add_argument("a", nargs="?", type=float)
    parser.add_argument("b", nargs="?", type=float)
    args = parser.parse_args(argv)
    if args.command in ("speed", "pi", "pwm") and (args.a is None or args.b is None):
        parser.error("speed/PI/pwm需要两个数值参数")
    a = 0.0 if args.a is None else args.a
    b = 0.0 if args.b is None else args.b
    try:
        if args.command in COMMANDS:
            frame = build_command(COMMANDS[args.command], args.sequence, a, b)
        if args.hex:
            if args.command not in COMMANDS:
                parser.error("--hex只用于命令")
            print(frame.hex(" ").upper())
            return 0
        if not (math.isfinite(args.duration) and args.duration > 0
                and math.isfinite(args.period) and 0.05 <= args.period <= 0.2):
            parser.error("duration必须>0，period必须在0.05..0.2秒")
        import serial
        if args.command == "ports":
            from serial.tools import list_ports
            for port in list_ports.comports():
                print(port.device, port.description)
            return 0
        if not args.port:
            parser.error("请指定--port；--hex和ports不需要串口")
        with serial.Serial(args.port, args.baud, timeout=0.02, write_timeout=0.2) as ser:
            ser.reset_input_buffer()
            client = C30DClient(ser)
            if args.command == "stream":
                while True:
                    for packet in client.poll():
                        print_packet(packet)
            elif args.command in ("speed", "pwm"):
                try:
                    client.arm()
                    set_output = client.set_speed if args.command == "speed" else client.set_pwm
                    end = time.monotonic() + args.duration
                    while time.monotonic() < end:
                        start = time.monotonic()
                        print_packet(set_output(a, b))
                        time.sleep(max(0.0, args.period - (time.monotonic() - start)))
                    print_packet(client.stop())
                finally:
                    client.stop_best_effort()
            elif args.command == "stop":
                try:
                    print_packet(client.stop())
                finally:
                    client.stop_best_effort()
            else:
                print_packet(client.request(COMMANDS[args.command], a, b))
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

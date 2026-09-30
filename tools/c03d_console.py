"""上位机串口工作线程与离线演示；不依赖Qt，便于单独测试。"""
from collections import deque
import csv
from datetime import datetime, timezone
import math
from pathlib import Path
import queue
import struct
import threading
import time

import c03d_host as h
from c03d_event_log import EventLog


class DemoSerial:
    """仅用于界面演示的简化底盘；收发仍经过真实协议编解码，不代表物理模型。"""
    def __init__(self, baudrate=921600):
        self.baudrate = baudrate
        self.started = time.monotonic()
        self.data = bytearray()
        self.sample = 0
        self.last_sample = 0.0
        self.armed = False
        self.session = None
        self.deadline = 0
        self.mode = "speed"
        self.target = [0.0, 0.0]
        self.rpm = [0.0, 0.0]
        self.ack = [-1, 0, -1]
        self.timeout = False
        self.closed = False
        self.silent = False
        self.servo_angles = [90.0, 90.0]
        self.servo_actions = [3, 3]
        self.writes = deque(maxlen=1000)
        self.heading_task = None
        self.heading_target = self.yaw = self.yaw_rate = self.heading_settle = 0.0
        self.heading_done = False
        self.heading_gains = [2.0, .15]
        self.buzzer_until = 0.0
        self.distance_task = None
        self.travel = [0.0, 0.0]
        self.settle = [0.0, 0.0]
        self.distance_done = [False, False]

    def tick(self):
        return int((time.monotonic() - self.started) * 1000) & h.UINT32_MASK

    def _sample(self):
        now = time.monotonic()
        if now - self.last_sample < .02 or self.silent:
            return
        dt = min(.1, now-self.last_sample) if self.last_sample else .02
        self.last_sample = now
        tick = self.tick()
        if self.session and tick >= self.deadline:
            self.armed = False
            self.session = None
            self.target = [0.0, 0.0]
            self.timeout = True
            self.mode = "speed"
        if self.mode == "position" and self.armed:
            _, a, b, maximum = self.distance_task
            for i, distance in enumerate((a, b)):
                error = distance-self.travel[i]
                if self.distance_done[i]:
                    self.target[i] = 0.0
                elif abs(error) <= .003:
                    self.target[i] = 0.0
                    self.settle[i] = self.settle[i]+dt if abs(self.rpm[i]) <= 5 else 0.0
                    self.distance_done[i] = self.settle[i] >= .1
                else:
                    self.settle[i] = 0.0
                    self.target[i] = max(-maximum, min(maximum, h.mps_to_rpm(2*error)))
        if self.mode == "heading" and self.armed:
            error = (self.heading_target-self.yaw+180) % 360-180
            if self.heading_done or abs(error) <= 1:
                self.target = [0.0, 0.0]
                stable = abs(self.yaw_rate) <= 3 and max(map(abs,self.rpm)) <= 5
                self.heading_settle = self.heading_settle+dt if stable else 0
                self.heading_done |= self.heading_settle >= .2
            else:
                self.heading_settle = 0
                omega = self.heading_gains[0]*error-self.heading_gains[1]*self.yaw_rate
                rpm = max(-self.heading_task[2], min(self.heading_task[2], omega*.175/6/.065))
                self.target = [-rpm, rpm]
        for i in range(2):
            desired = self.target[i] * .08 if self.mode == "pwm" else self.target[i]
            self.rpm[i] += .16 * ((desired if self.armed else 0) - self.rpm[i])
            if self.mode == "position" and self.armed:
                self.travel[i] += h.rpm_to_mps(self.rpm[i])*dt
        self.yaw_rate = math.degrees((h.rpm_to_mps(self.rpm[1])-h.rpm_to_mps(self.rpm[0]))/.175)
        self.yaw = (self.yaw+self.yaw_rate*dt+180)%360-180
        t = tick * .001
        v = [0.0] * 48
        v[:2] = self.rpm
        v[2:4] = self.target if self.mode != "pwm" else [0.0, 0.0]
        v[4:7] = [.004 * math.sin(t), .003 * math.cos(t), 1.0]
        v[7:10] = [.05 * math.cos(t), .04 * math.sin(t), .2 * math.sin(t/3)]
        v[10:13] = [.5 * math.sin(t), .3 * math.cos(t), self.yaw]
        v[13:19] = [.2 * math.sin(t/5), .1 * math.cos(t/5), .04 * math.cos(t/5),
                     -.02 * math.sin(t/5), v[12], self.yaw_rate]
        v[19:24] = [h._board_uptime(tick), int(self.armed), *self.ack]
        v[27:32] = [1 if self.baudrate == 921600 else 0, 3030, 3,
                     self.sample, (4 if self.mode == "pwm" else 0) | (2 if self.timeout else 0)]
        if self.mode == "position":
            v[31] |= 8 | (16 if all(self.distance_done) else 0)
        v[32:40] = [*self.servo_angles, *(round(500+a*2000/180) for a in self.servo_angles),
                    180, 180, *self.servo_actions]
        if self.mode == "heading":
            v[31] |= 64 | (128 if self.heading_done else 0)
        v[40:48] = [self.heading_target, (self.heading_target-self.yaw+180)%360-180,
                     (2 if self.heading_done else 1) if self.mode == "heading" else 0,
                     self.heading_task[0]&65535 if self.heading_task else 0,
                     int(now < self.buzzer_until), 0, *self.heading_gains]
        self.sample = (self.sample + 1) & 65535
        self.data.extend(h.encode_channels(v))

    @property
    def in_waiting(self):
        if self.closed:
            raise OSError("demo transport closed")
        self._sample()
        return len(self.data)

    def read(self, n):
        data = bytes(self.data[:n])
        del self.data[:n]
        return data

    def write(self, frame):
        if self.closed:
            raise OSError("demo transport closed")
        self.writes.append(frame)
        cmd, seq, payload = h.decode_command(frame)
        self._sample()
        status = 0
        if cmd == h.STOP:
            self.armed, self.session, self.target = False, None, [0.0, 0.0]
            self.mode = "speed"
        elif payload:
            sid, deadline = struct.unpack_from("<II", payload)
            if not 0 < deadline - self.tick() <= h.MAX_TTL_MS:
                status = 5
            elif cmd == h.OPEN_SESSION:
                if self.session:
                    status = 7
                else:
                    self.session, self.deadline = sid, deadline
            elif sid != self.session:
                status = 4
            elif cmd == h.SERVO_CONTROL:
                servo_id, action, angle = struct.unpack_from("<BBf", payload, 8)
                if servo_id not in (1, 2) or action not in (0, 1, 2, 3) or not math.isfinite(angle) or not 0 <= angle <= 180 or (action != 0 and angle != 0):
                    status = 3
                else:
                    target = angle if action == 0 else 90.0
                    pulse = math.floor(500+target*2000/180+.5)
                    self.servo_angles[servo_id-1] = (pulse-500)*180/2000
                    self.servo_actions[servo_id-1] = action
                    if not self.armed:
                        self.deadline = deadline
            elif cmd == h.BUZZER:
                ms, = struct.unpack_from("<I", payload, 8)
                if ms > 10000: status = 3
                else:
                    self.buzzer_until = time.monotonic()+ms/1000
                    if not self.armed: self.deadline = deadline
            elif cmd == h.HEADING_GAINS:
                kp,kd = struct.unpack_from("<ff",payload,8)
                if not 0 < kp <= 20 or not 0 <= kd <= 5: status = 3
                else:
                    self.heading_gains = [kp,kd]
                    if not self.armed: self.deadline = deadline
            elif cmd == h.SET_HEADING:
                task = struct.unpack_from("<IffI", payload, 8)
                if not self.armed: status = 2
                elif self.heading_task and task[0] <= self.heading_task[0]:
                    if task != self.heading_task or self.mode != "heading": status = 6
                    else: self.deadline = deadline
                else:
                    self.heading_task = task
                    self.heading_target = (task[1]+(self.yaw if task[3] else 0)+180)%360-180
                    self.heading_done = False
                    self.heading_settle = 0
                    self.mode,self.deadline = "heading",deadline
            elif cmd == h.RUN:
                self.armed, self.deadline, self.timeout = True, deadline, False
                self.distance_task = self.heading_task = None
            elif cmd == h.SET_DISTANCE:
                task = struct.unpack_from("<Ifff", payload, 8)
                if not self.armed:
                    status = 2
                elif self.distance_task and task[0] <= self.distance_task[0]:
                    if task != self.distance_task or self.mode != "position":
                        status = 6
                    else:
                        self.deadline = deadline
                else:
                    self.distance_task = task
                    self.travel, self.settle = [0.0, 0.0], [0.0, 0.0]
                    self.distance_done = [task[1] == 0, task[2] == 0]
                    self.mode, self.deadline = "position", deadline
            elif cmd in (h.SET_SPEED, h.SET_PWM):
                if not self.armed:
                    status = 2
                else:
                    self.target = list(struct.unpack_from("<ff", payload, 8))
                    self.mode = "pwm" if cmd == h.SET_PWM else "speed"
                    self.deadline = deadline
        self.ack = [seq, cmd, status]
        return len(frame)

    def reset_input_buffer(self):
        self.data.clear()

    def reset_output_buffer(self):
        pass

    def close(self):
        self.closed = True


class LoggedSerial:
    """所有串口访问由一个工作线程完成；记录有限长度的发送诊断。"""
    def __init__(self, serial, engine):
        self.raw, self.engine = serial, engine
        self.baudrate = serial.baudrate

    @property
    def in_waiting(self):
        return self.raw.in_waiting

    def read(self, n):
        data = self.raw.read(n)
        self.engine.rx_bytes += len(data)
        return data

    def write(self, frame):
        n = self.raw.write(frame)
        self.engine.tx_bytes += n
        self.engine.tx_frames += 1
        self.engine.last_tx = frame.hex(" ").upper()
        return n


class ConsoleEngine:
    """工作线程拥有客户端；UI仅投递任务、续租心跳、取有界快照。

    STOP独立事件优先处理并使之前排队任务失效，不因GUI事件积压再次RUN。
    """
    UI_LEASE = .30
    POSITION_TIMEOUT_S = 30.0
    FEEDBACK_TIMEOUT_S = .2

    def __init__(self, serial_factory=None, event_log_dir=None):
        self.serial_factory = serial_factory
        self.event_log = EventLog(event_log_dir) if event_log_dir is not None else None
        self.commands = queue.Queue(maxsize=32)
        self.stop_event = threading.Event()
        self.release_event = threading.Event()
        self.close_event = threading.Event()
        self.shutdown = threading.Event()
        self.lock = threading.Lock()
        self.ui_beat = time.monotonic()
        self.generation = 0
        self.operation_id = 0
        self.completed_id = 0
        self.completed_error = ""
        self.output = queue.Queue(maxsize=2)
        self.messages = deque(maxlen=80)
        self.samples = deque(maxlen=300)
        self.thread = None
        self.serial = self.client = None
        self.motion = None
        self.position_task = None
        self.next_task_id = 0
        self.state = "未连接"
        self.error = ""
        self.endpoint = ""
        self.demo = False
        self.latest = None
        self.rx_frames = self.rx_bytes = self.tx_frames = self.tx_bytes = 0
        self.sample_gaps = 0
        self.last_sample = None
        self.last_tx = ""
        self.connected_at = time.monotonic()
        self.next_target = self.last_publish = 0.0
        self.csv_file = self.csv_writer = None
        self.record_path = ""
        self.record_rows = 0
        self.last_flush = 0.0

    def start(self):
        self.thread = threading.Thread(target=self.run, name="C03D-serial", daemon=True)
        self.thread.start()

    def heartbeat(self):
        with self.lock:
            self.ui_beat = time.monotonic()

    def _cancelled(self):
        with self.lock:
            stale = time.monotonic() - self.ui_beat > self.UI_LEASE
        return stale or self.stop_event.is_set() or self.release_event.is_set() or self.close_event.is_set() or self.shutdown.is_set()

    def post(self, action, **args):
        with self.lock:
            generation = self.generation
            self.operation_id += 1
            operation = self.operation_id
        try:
            self.commands.put_nowait((generation, operation, action, args))
            return operation
        except queue.Full:
            self.emergency_stop()
            raise RuntimeError("操作队列已满，已请求停车")

    def emergency_stop(self):
        with self.lock:
            self.generation += 1
        self.stop_event.set()

    def disconnect(self):
        with self.lock:
            self.generation += 1
        self.close_event.set()

    def release_control(self):
        """撤销本工具会话和待执行操作；只监视时不干扰其他串口控制者。"""
        with self.lock:
            self.generation += 1
        self.release_event.set()

    def close(self):
        self.shutdown.set()
        if self.thread:
            self.thread.join(timeout=1.5)
            if self.thread.is_alive():
                return False
        return self.event_log.close() if self.event_log else True

    def log(self, message, **details):
        self.messages.append((datetime.now().strftime("%H:%M:%S"), message))
        if self.event_log:
            self.event_log.append(dict(
                time=datetime.now().astimezone().isoformat(timespec="milliseconds"),
                monotonic_s=time.monotonic(), message=message,
                endpoint=self.endpoint, demo=self.demo,
                position_task=dict(self.position_task) if self.position_task else None,
                telemetry=list(self.latest.values) if self.latest else None,
                **details,
            ))

    def _receive(self, packet):
        now = time.monotonic()
        if self.last_sample is not None:
            delta = (int(packet.values[30]) - self.last_sample) & 65535
            if 1 < delta < 32768:
                self.sample_gaps += delta - 1
        self.last_sample = int(packet.values[30])
        self.latest = packet
        self.rx_frames += 1
        self.samples.append((now, packet.values))
        if self.csv_writer:
            self.csv_writer.writerow([datetime.now(timezone.utc).isoformat(), f"{now:.6f}", *packet.values, *([""] * (h.TELEMETRY_CHANNELS-len(packet.values)))])
            self.record_rows += 1
            if now - self.last_flush > 1:
                self.csv_file.flush()
                self.last_flush = now

    def _stop(self, reason, explicit=False):
        owned = bool(self.client and self.client.may_control)
        motion = self.motion
        if self.position_task and self.position_task["status"] == "运行中":
            self.position_task = dict(self.position_task, status="已中止", reason=reason)
        self.motion = None
        sent = self.client.stop_best_effort() if self.client and (owned or explicit) else False
        self.state = "停车已发送，等待反馈" if sent else ("已连接 · 监视" if self.client else "未连接")
        self.log(reason + ("；已发STOP" if sent else ""), event="stop", stop_sent=sent,
                 elapsed_s=time.monotonic()-motion["started"] if motion else None)

    def _record_stop(self):
        file = self.csv_file
        self.csv_file = self.csv_writer = None
        self.record_path = ""
        if file:
            file.close()
            self.log(f"记录结束：{self.record_rows}帧")

    def _disconnect(self):
        self._stop("断开连接")
        try:
            self._record_stop()
        finally:
            try:
                if self.serial:
                    self.serial.close()
            finally:
                self.serial = self.client = self.motion = None
                self.latest = None
                self.state, self.endpoint = "未连接", ""

    def _action(self, action, args):
        if action == "connect":
            if self.client:
                raise RuntimeError("请先断开当前端口")
            self.demo = bool(args.get("demo"))
            baud, ttl = int(args["baud"]), int(args["ttl"])
            if not 80 <= ttl <= 400 or baud not in (115200, 230400, 460800, 921600):
                raise ValueError("串口参数或TTL无效")
            if self.demo:
                self.serial = DemoSerial(baud)
            elif self.serial_factory:
                self.serial = self.serial_factory(args["port"], baud)
            else:
                import serial
                self.serial = serial.Serial(args["port"], baud, timeout=0, write_timeout=.05)
            self.serial.reset_input_buffer()
            self.serial.reset_output_buffer()
            self.client = h.C30DClient(LoggedSerial(self.serial, self), ttl_ms=ttl,
                                       telemetry_callback=self._receive)
            self.client.cancelled = self._cancelled
            self.rx_frames = self.rx_bytes = self.tx_frames = self.tx_bytes = 0
            self.sample_gaps, self.last_sample = 0, None
            self.samples.clear()
            self.position_task = None
            self.connected_at = time.monotonic()
            self.endpoint = "离线演示（模拟数据）" if self.demo else args["port"]
            self.state, self.error = "串口已打开 · 等待遥测", ""
            self.log(f"{self.endpoint} / {baud} / TTL {ttl}ms；未使能电机")
            return
        if action == "record_stop":
            self._record_stop()
            return
        if not self.client:
            raise RuntimeError("请先连接串口或进入离线演示")
        if action in ("start", "apply"):
            self._start_or_update_motion(action, args)
        elif action == "servo":
            if self.motion:
                raise RuntimeError("请先停止车轮，再进行舵机调试")
            packet = self.client.set_servo(args["servo_id"], args["servo_action"], args["angle_deg"])
            self.log(f"舵机{args['servo_id']}命令ACK成功：动作{args['servo_action']}，目标{packet.values[31+args['servo_id']]:.2f}°",
                     event="servo", servo_id=args["servo_id"], action=args["servo_action"],
                     requested_angle_deg=args["angle_deg"], ack=packet.ack)
        elif action in ("buzzer", "heading_gains"):
            if self.motion:
                if action == "buzzer":
                    self.client.send_buzzer(args["duration_ms"])
                    self.log("蜂鸣器命令已发送，请观察状态回读")
                    return
                raise RuntimeError("停车后再修改角度环参数")
            if action == "buzzer": self.client.set_buzzer(args["duration_ms"])
            else: self.client.set_heading_gains(args["kp"],args["kd"])
            self.log(action+" ACK成功")
        elif action == "pi":
            opened = self.client.session is None
            try:
                if opened:
                    self.client.open_session()
                self.client.request(h.SET_PI, args["kp"], args["ki"])
                self.log(f"PI设置ACK成功：Kp={args['kp']:g}, Ki={args['ki']:g}（仅RAM）")
            finally:
                if opened and self.client.may_control:
                    self._stop("释放调参会话")
        elif action in ("hello", "status"):
            packet = self.client.request(h.HELLO if action == "hello" else h.GET_STATUS)
            self.log(f"{action.upper()} ACK {packet.ack}")
        elif action == "record":
            if self.csv_file:
                raise RuntimeError("正在记录")
            path = Path(args["path"])
            # x模式避免覆盖已有实测记录；文件选择器由用户决定目录。
            self.csv_file = path.open("x", encoding="utf-8-sig", newline="")
            self.csv_writer = csv.writer(self.csv_file)
            self.csv_writer.writerow(["host_utc", "host_monotonic_s", *h.CHANNEL_NAMES])
            self.record_path, self.record_rows = str(path), 0
            self.log("开始CSV记录："+str(path))
        else:
            raise ValueError("未知界面操作")

    def _validate_motion(self, action, args):
        """使能前完成校验；非法参数不能先RUN再报错。"""
        command = args["command"]
        if command not in (h.SET_SPEED, h.SET_PWM, h.SET_DISTANCE, h.SET_HEADING):
            raise ValueError("仅支持速度、PWM或位置环")
        position = command in (h.SET_DISTANCE, h.SET_HEADING)
        updating_position = self.motion and self.motion["command"] in (h.SET_DISTANCE, h.SET_HEADING)
        if action == "apply" and (position or updating_position):
            raise ValueError("位置任务请先停车，再开始新行程")

        extra = dict(task_id=1, max_rpm=args.get("max_rpm", 60.0)) if position else {}
        if command == h.SET_HEADING:
            extra["relative"] = args.get("relative", True)
        h.build_command(command, 1, args["a"], args["b"], session=1, deadline=1, **extra)
        period, duration = float(args["period"]), float(args["duration"])
        if not math.isfinite(duration) or not 0 <= duration <= 3600:
            raise ValueError("持续时间必须在0..3600秒")
        if not math.isfinite(period) or not .005 <= period <= .1:
            raise ValueError("刷新周期必须在5..100ms")
        return period, duration

    def _start_position(self, args):
        """一段行程只创建一次任务号；等到接受ACK后才可判断到位。"""
        self.next_task_id = self.next_task_id % h.UINT32_MASK + 1
        extra = dict(task_id=self.next_task_id, max_rpm=args.get("max_rpm", 60.0))
        if args["command"] == h.SET_HEADING:
            extra["relative"] = args.get("relative", True)
            self.client.set_heading(extra["task_id"], args["a"], extra["max_rpm"], extra["relative"])
        else:
            self.client.set_distance(extra["task_id"], args["a"], args["b"], extra["max_rpm"])
        self.position_task = dict(
            kind="heading" if args["command"] == h.SET_HEADING else "position",
            task_id=extra["task_id"], a=args["a"], b=args["b"], max_rpm=extra["max_rpm"],
            status="运行中", reason="等待下位机到位反馈",
        )
        return extra

    def _start_or_update_motion(self, action, args):
        """入口顺序：检查参数 → 手动使能 → 首次下发 → 设置周期续期。"""
        period, duration = self._validate_motion(action, args)
        if action == "start":
            if self.motion or self.client.armed:
                raise RuntimeError("正在控制，请使用应用目标")
        elif not self.motion:
            raise RuntimeError("当前未在控制；请显式使能并开始")

        command = args["command"]
        position = command in (h.SET_DISTANCE, h.SET_HEADING)
        mode = {h.SET_SPEED: "速度环", h.SET_PWM: "PWM", h.SET_DISTANCE: "位置环", h.SET_HEADING: "角度环"}[command]
        self.log("准备下发" + mode + "目标", event="motion_request", action=action, arguments=dict(args))
        if action == "start":
            if command == h.SET_HEADING: self.client.require_heading()
            self.client.arm()
            self.error = ""

        if position:
            extra = self._start_position(args)
            duration = self.POSITION_TIMEOUT_S
        else:
            self.client.send_target(command, args["a"], args["b"])
            self.position_task = None
            extra = {}

        now = time.monotonic()
        self.motion = dict(args, extra=extra, period=period, started=now,
                           end=now+duration if duration else None)
        self.next_target = now+period
        self.state = "控制中 · " + mode
        self.log(f"{'开始' if action == 'start' else '更新'}{mode}目标 A={args['a']:g}, B={args['b']:g}",
                 event="motion_started", command=command, period_s=period, duration_s=duration)

    def _service_motion(self, now, feedback_age):
        """每次轮询只做一件事：故障停车、到位停车、超时停车或续期。"""
        motion = self.motion
        position = motion["command"] in (h.SET_DISTANCE,h.SET_HEADING)
        if not self.client.armed or feedback_age > self.FEEDBACK_TIMEOUT_S or self.client._reset_seen:
            self._stop("反馈失效/下位机锁止，需手动重新使能")
            self.error = "运动已停止：检查反馈、ACK和连接"
            return
        if position and (self.client.latest.heading_done if motion["command"] == h.SET_HEADING else self.client.latest.position_done):
            self.position_task = dict(self.position_task, status="已到位", reason="下位机报告任务到位；已发送STOP")
            self._stop("位置任务已到位")
            return
        if motion["end"] and now >= motion["end"]:
            self._stop("位置任务30秒超时" if position else "设定时长结束")
            return
        if now >= self.next_target:
            # extra中的任务号和参数固定，只刷新帧序号及有效期；不重置起点。
            self.client.send_target(motion["command"], motion["a"], motion["b"], **motion["extra"])
            self.next_target = now + motion["period"]  # 不补发积压周期。

    def step(self):
        if self.release_event.is_set():
            try:
                self._stop("页面释放操作权")
            finally:
                self.release_event.clear()
        if self.close_event.is_set():
            try:
                self._disconnect()
            finally:
                self.close_event.clear()
        if self.stop_event.is_set():
            try:
                self._stop("人工停车", explicit=True)
            finally:
                self.stop_event.clear()
        if self.client and self._cancelled() and self.client.may_control:
            self._stop("界面心跳超时，已撤销控制")
            with self.lock:
                self.generation += 1
        try:
            generation, operation, action, args = self.commands.get_nowait()
        except queue.Empty:
            pass
        else:
            with self.lock:
                current = self.generation
            self.completed_error = ""
            try:
                if generation == current and not self._cancelled():
                    self.error = ""
                    self._action(action, args)
                else:
                    self.completed_error = "操作已取消，请重新操作"
            except Exception as exc:
                self.completed_error = str(exc)
                raise
            finally:
                self.completed_id = operation
        if not self.client:
            return
        self.client.poll()
        now = time.monotonic()
        age = now-self.client.latest_at if self.client.latest else float("inf")
        if self.motion:
            self._service_motion(now, age)
        elif self.latest and not self.latest.armed:
            self.state = "已连接 · 已停机"
        elif self.latest and self.latest.armed:
            self.state = "已连接 · 底盘使能（监视）"
        if age > .5:
            self.state = "遥测中断 · 检查波特率/接线" if self.latest else "等待遥测 · 检查波特率/接线"

    def publish(self):
        now = time.monotonic()
        snapshot = dict(state=self.state, error=self.error, endpoint=self.endpoint, demo=self.demo,
                        connected=self.client is not None, controlling=self.motion is not None,
                        motion_command=self.motion["command"] if self.motion else None,
                        position_task=dict(self.position_task) if self.position_task else None,
                        event_log_path=str(self.event_log.path) if self.event_log else "",
                        event_log_error=self.event_log.error if self.event_log else "",
                        completed_id=self.completed_id, completed_error=self.completed_error,
                        latest=self.latest.values if self.latest else None,
                        age=now-self.client.latest_at if self.client and self.client.latest else None,
                        rx_frames=self.rx_frames, rx_bytes=self.rx_bytes, tx_frames=self.tx_frames,
                        tx_bytes=self.tx_bytes, gaps=self.sample_gaps, last_tx=self.last_tx,
                        fps=self.rx_frames/max(.001, now-self.connected_at),
                        discarded=self.client.decoder.discarded if self.client else 0,
                        session=self.client.session if self.client else None,
                        record_path=self.record_path, record_rows=self.record_rows,
                        samples=list(self.samples), logs=list(self.messages))
        self.samples.clear()
        self.messages.clear()
        try:
            self.output.put_nowait(snapshot)
        except queue.Full:
            # GUI失去响应时只保留最新快照，避免无限排队。
            try:
                old = self.output.get_nowait()
                snapshot["logs"] = (old["logs"]+snapshot["logs"])[-80:]
            except queue.Empty:
                pass
            self.output.put_nowait(snapshot)
        self.last_publish = now

    def drain(self):
        result = []
        while True:
            try:
                result.append(self.output.get_nowait())
            except queue.Empty:
                return result

    def run(self):
        try:
            while not self.shutdown.is_set():
                try:
                    self.step()
                except Exception as exc:
                    self.error = str(exc)
                    self._stop("操作失败："+self.error)
                    if isinstance(exc, OSError) and not isinstance(exc, (TimeoutError, InterruptedError)):
                        try:
                            self._disconnect()
                        except Exception:
                            pass
                if time.monotonic()-self.last_publish >= .05:
                    self.publish()
                self.shutdown.wait(.004)
        finally:
            try:
                self._disconnect()
            finally:
                self.publish()
                if self.event_log:
                    self.event_log.close()

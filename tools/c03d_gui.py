"""C03D Rescue Console：Windows / Ubuntu 22.04 的完整串口调试界面。"""
import argparse
from collections import deque
from datetime import datetime
import json
import math
from pathlib import Path
import sys
import time

try:
    from PySide6.QtCore import Qt, QTimer, QPointF, QRectF, QSettings, QUrl
    from PySide6.QtGui import QColor, QPainter, QPen, QPainterPath, QKeySequence, QShortcut, QDesktopServices
    from PySide6.QtWidgets import (QApplication, QMainWindow, QWidget, QVBoxLayout, QHBoxLayout,
        QGridLayout, QLabel, QPushButton, QComboBox, QDoubleSpinBox, QSpinBox, QGroupBox,
        QFormLayout, QTabWidget, QSplitter, QScrollArea, QTableWidget, QTableWidgetItem,
        QHeaderView, QPlainTextEdit, QFileDialog, QCheckBox, QMessageBox, QSizePolicy)
except ImportError as exc:
    raise SystemExit("缺少PySide6，请先执行 python -m pip install -r tools/requirements-gui.txt") from exc

import c03d_host as h
from c03d_console import ConsoleEngine

ROOT = Path(__file__).resolve().parents[1]
COLORS = ["#087f8c", "#d17016", "#5970c7", "#c64b77", "#269873", "#9058b4"]
UNITS = (["rpm"]*4+["g"]*3+["°/s"]*3+["°"]*3+["m"]*2+["m/s"]*2+
         ["°", "°/s", "s"]+[""]*12+["°","°","μs","μs","°","°","",""])
UNITS += ["°", "°", "", "", "", "ms", "1/s", ""]
ZH = ("A轮实际转速", "B轮实际转速", "A轮目标转速", "B轮目标转速",
      "加速度 X", "加速度 Y", "加速度 Z", "陀螺仪 X", "陀螺仪 Y", "陀螺仪 Z",
      "俯仰 pitch", "横滚 roll", "陀螺积分 yaw", "惯导 X", "惯导 Y", "惯导 Vx", "惯导 Vy",
      "惯导航向", "惯导角速度", "板端运行时间", "控制使能", "ACK序号", "ACK命令", "ACK状态",
      "板端接收错误/丢弃", "RX丢弃字节", "TX跳帧", "串口编号", "魔数", "上行版本", "遥测序号", "状态位", "摄像头目标", "套圈目标", "摄像头脉宽", "套圈脉宽", "摄像头最大角度", "套圈最大角度", "摄像头动作", "套圈动作", "航向目标", "航向误差", "航向任务状态", "航向任务号低16位", "蜂鸣器", "航向采样年龄", "航向Kp", "航向Kd")
STYLE = """
QMainWindow, QWidget {background:#f3f6f8; color:#233545; font-family:'Microsoft YaHei UI','Noto Sans CJK SC','Segoe UI'; font-size:13px;}
QLabel#title {font-size:25px; font-weight:700; color:#163346;}
QLabel#subtitle {color:#627484;}
QLabel#badge {background:#dbeff0; color:#076571; border-radius:5px; padding:7px 13px; font-weight:600;}
QLabel#notice {background:#fff1d8; color:#795319; border:1px solid #ebd3a4; border-radius:6px; padding:9px;}
QLabel#error {background:#fbe3e5; color:#8c2635; padding:8px; border-radius:5px;}
QLabel#metric {font-family:'Consolas','DejaVu Sans Mono'; font-size:25px; font-weight:700; color:#087580;}
QGroupBox {background:white; border:1px solid #d8e2e8; border-radius:7px; margin-top:12px; padding:13px 10px 9px; font-weight:600;}
QGroupBox::title {subcontrol-origin:margin; left:12px; padding:0 4px;}
QGroupBox QLabel, QGroupBox QWidget {background:transparent;}
QPushButton {background:white; border:1px solid #c4d1da; border-radius:5px; padding:9px 11px; min-height:18px; font-weight:500;}
QPushButton:hover {background:#e6f0f2; border-color:#087f8c;}
QPushButton:focus {border:2px solid #087f8c;}
QPushButton:disabled {color:#9ba7af; background:#edf1f4; border-color:#dfe6ec;}
QPushButton#primary {background:#087f8c; color:white; border:1px solid #087f8c; font-weight:700;}
QPushButton#primary:hover {background:#076875;}
QPushButton#primary:disabled {background:#b8cdd1; border-color:#b8cdd1;}
QPushButton#stop {background:#b83246; color:white; font-size:17px; font-weight:700; padding:13px 22px; border:1px solid #a6253b;}
QPushButton#stop:hover {background:#992339;}
QLineEdit,QComboBox,QSpinBox,QDoubleSpinBox {background:white; border:1px solid #c8d4dc; border-radius:4px; padding:6px; min-height:19px;}
QComboBox::drop-down {width:22px; border:0;}
QTabWidget::pane {background:white; border:1px solid #d8e2e8; border-radius:6px;}
QTabBar::tab {padding:11px 16px; background:#e6edf1; margin-right:3px;}
QTabBar::tab:selected {background:white; color:#076c78; border-top:3px solid #087f8c;}
QTableWidget {background:white; alternate-background-color:#f4f8fa; gridline-color:#e1e9ed; border:0;}
QHeaderView::section {background:#e9f0f4; padding:8px; border:0; font-weight:600;}
QPlainTextEdit {background:#162d3c; color:#d7e7ec; border:0; padding:10px; font-family:'Consolas','DejaVu Sans Mono'; font-size:12px;}
QCheckBox {spacing:6px; padding:4px;}
QScrollArea {border:0;}
QSplitter::handle {background:#e0e8ed; width:8px;}
QStatusBar {background:#e1eaf0; color:#3a566a;}
"""


def label(text, name=None):
    obj = QLabel(text)
    if name:
        obj.setObjectName(name)
    return obj


def button(text, callback, name=None):
    obj = QPushButton(text)
    if name:
        obj.setObjectName(name)
    obj.setCursor(Qt.CursorShape.PointingHandCursor)
    obj.clicked.connect(callback)
    return obj


def spin(low, high, value, decimals=2, suffix=""):
    obj = QDoubleSpinBox()
    obj.setRange(low, high)
    obj.setDecimals(decimals)
    obj.setValue(value)
    obj.setSuffix(suffix)
    obj.setKeyboardTracking(False)
    return obj


class Plot(QWidget):
    """有限历史窗口，原生QPainter绘制；不需要在线资源或额外绘图库。"""
    def __init__(self, channels, title, unit, xy=False):
        super().__init__()
        self.channels, self.title, self.unit, self.xy = channels, title, unit, xy
        self.data = deque(maxlen=3000)
        self.seconds = 20
        self.paused = False
        self.stale = True
        self.setMinimumSize(380, 210)
        self.setAccessibleName(title)

    def append(self, samples):
        if not self.paused:
            self.data.extend(samples)

    def paintEvent(self, event):
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        p.fillRect(self.rect(), QColor("#ffffff"))
        box = QRectF(62, 46, max(10, self.width()-86), max(10, self.height()-92))
        p.setPen(QColor("#233545"))
        p.drawText(16, 25, self.title + ("   [显示已暂停]" if self.paused else ""))
        data = list(self.data)
        if data:
            end = data[-1][0]
            data = [v for v in data if v[0] >= end-self.seconds]
        if self.xy:
            valid = [(v[13], v[14]) for _, v in data if not int(v[31]) & 33]
            xs, ys = ([v[0] for v in valid] or [0]), ([v[1] for v in valid] or [0])
            span = max(.2, max(xs)-min(xs), max(ys)-min(ys))*1.25
            cx, cy = (max(xs)+min(xs))/2, (max(ys)+min(ys))/2
            # X/Y等比例，避免把距离不同的轨迹变形。
            xspan = span*max(1, box.width()/box.height())
            yspan = span*max(1, box.height()/box.width())
            xmin, xmax, ymin, ymax = cx-xspan/2, cx+xspan/2, cy-yspan/2, cy+yspan/2
        else:
            allv = [v[c] for _, v in data for c in self.channels if not (int(v[31]) & 1 or (4 <= c <= 18 and int(v[31]) & 32))]
            ymin, ymax = min(allv or [-1]), max(allv or [1])
            margin = max((ymax-ymin)*.15, .1)
            ymin, ymax = ymin-margin, ymax+margin
            xmin, xmax = -self.seconds, 0
        def point(x,y):
            return QPointF(box.left()+(x-xmin)/(xmax-xmin)*box.width(),
                           box.bottom()-(y-ymin)/(ymax-ymin)*box.height())
        for i in range(5):
            fraction = i/4
            x, y = box.left()+box.width()*fraction, box.top()+box.height()*fraction
            p.setPen(QPen(QColor("#e4edf1"),1))
            p.drawLine(QPointF(x,box.top()),QPointF(x,box.bottom()))
            p.drawLine(QPointF(box.left(),y),QPointF(box.right(),y))
            p.setPen(QColor("#657b89"))
            p.drawText(QRectF(1,y-10,55,20), Qt.AlignmentFlag.AlignRight|Qt.AlignmentFlag.AlignVCenter,
                       f"{ymax-fraction*(ymax-ymin):.2f}")
            p.drawText(QRectF(x-25,box.bottom()+7,60,20),Qt.AlignmentFlag.AlignCenter,
                       f"{xmin+fraction*(xmax-xmin):.1f}")
        if data:
            curves = [None] if self.xy else self.channels
            p.save()
            p.setClipRect(box.adjusted(-2,-2,2,2))
            for j,c in enumerate(curves):
                path, first = QPainterPath(), True
                for t,v in data:
                    if int(v[31]) & 1 or (int(v[31]) & 32 and (self.xy or 4 <= c <= 18)):
                        first = True
                        continue
                    pt = point(v[13],v[14]) if self.xy else point(t-data[-1][0],v[c])
                    if first:
                        path.moveTo(pt);first=False
                    else:
                        path.lineTo(pt)
                p.setPen(QPen(QColor(COLORS[j%len(COLORS)]),2))
                p.drawPath(path)
            p.restore()
        else:
            p.setPen(QColor("#8495a0"))
            p.drawText(box, Qt.AlignmentFlag.AlignCenter, "等待数据 · 可使用离线演示")
        p.setPen(QColor("#657b89"))
        p.drawText(10,self.height()-9,self.unit)
        p.drawText(self.width()-135,self.height()-9,"X / m" if self.xy else "相对时间 / s")
        if self.stale and data:
            p.setPen(QColor("#ad4d31"))
            p.drawText(box,Qt.AlignmentFlag.AlignTop|Qt.AlignmentFlag.AlignRight,"历史数据 · 遥测不新鲜")
        p.end()


class MainWindow(QMainWindow):
    def __init__(self, demo=False, engine=None):
        super().__init__()
        self.engine = engine or ConsoleEngine(event_log_dir=ROOT / "recordings" / "events")
        self.settings = QSettings("C03D", "RescueConsole")
        self.snapshot = {}
        self.last_error = ""
        self.pending_start = False
        self.draw_tick = 0
        self.setWindowTitle("C03D Rescue Console | 底盘调试工作台")
        self.resize(1370, 890)
        self.setMinimumSize(980, 700)
        self.setStyleSheet(STYLE)
        root = QWidget();self.setCentralWidget(root)
        layout = QVBoxLayout(root);layout.setContentsMargins(20,15,20,10);layout.setSpacing(10)
        head = QHBoxLayout()
        titles = QVBoxLayout()
        titles.addWidget(label("C03D  /  救援底盘工作台", "title"))
        titles.addWidget(label("BINARY v2 ↓  ·  JUSTFLOAT ↑     USART3 / 鲁班猫     USART2 / 调试", "subtitle"))
        head.addLayout(titles);head.addStretch()
        self.badge = label("未连接", "badge");head.addWidget(self.badge)
        self.stop_button = button("立即停车  ·  Esc", self.stop, "stop")
        self.stop_button.setToolTip("发送无会话STOP并撤销当前控制；不是硬件急停")
        head.addWidget(self.stop_button);layout.addLayout(head)
        self.error_label = label("", "error");self.error_label.setWordWrap(True);self.error_label.hide()
        layout.addWidget(self.error_label)
        split = QSplitter();layout.addWidget(split,1)
        scroll = QScrollArea();scroll.setWidgetResizable(True);scroll.setMinimumWidth(325);scroll.setMaximumWidth(390)
        controls = QWidget();self.control_layout = QVBoxLayout(controls)
        self.control_layout.setContentsMargins(0,0,8,0);scroll.setWidget(controls);split.addWidget(scroll)
        self.make_controls()
        self.tabs = QTabWidget();split.addWidget(self.tabs);split.setSizes([320,1000])
        self.make_tabs()
        self.statusBar().showMessage("串口未连接。可先进入离线演示，确认操作流程。")
        self.shortcuts = []
        for key in ("Escape", "F12"):
            shortcut = QShortcut(QKeySequence(key), self);shortcut.activated.connect(self.stop)
            self.shortcuts.append(shortcut)
        self.engine.start()
        self.timer = QTimer(self);self.timer.timeout.connect(self.refresh);self.timer.start(50)
        self.scan_ports()
        self.restore_settings()
        self.refresh_controls()
        if demo:
            QTimer.singleShot(200, self.connect_demo)

    def make_controls(self):
        group=QGroupBox("01  连接与链路");form=QFormLayout(group)
        self.port=QComboBox();self.port.setEditable(True);self.port.setMinimumWidth(130)
        self.port.setSizeAdjustPolicy(QComboBox.SizeAdjustPolicy.AdjustToMinimumContentsLengthWithIcon)
        self.port.setSizePolicy(QSizePolicy.Policy.Ignored,QSizePolicy.Policy.Fixed)
        form.addRow("串口",self.port)
        self.baud=QComboBox();self.baud.addItems(["921600", "115200", "460800", "230400"])
        form.addRow("波特率",self.baud)
        self.ttl=QSpinBox();self.ttl.setRange(80,400);self.ttl.setValue(250);self.ttl.setSuffix(" ms")
        form.addRow("命令有效期",self.ttl)
        self.scan=button("刷新端口",self.scan_ports)
        self.connect_btn=button("连接串口",self.connect_serial,"primary")
        row=QHBoxLayout();row.addWidget(self.scan);row.addWidget(self.connect_btn);form.addRow(row)
        self.demo_btn=button("离线演示 / 不连接硬件",self.connect_demo);form.addRow(self.demo_btn)
        self.disconnect_btn=button("断开连接",self.engine.disconnect);form.addRow(self.disconnect_btn)
        tip=label("USART3：921600 · USART2：115200\n同一串口不能同时被VOFA与本工具占用。")
        tip.setWordWrap(True);form.addRow(tip);self.control_layout.addWidget(group)
        group=QGroupBox("02  双轮控制");form=QFormLayout(group)
        self.mode=QComboBox();self.mode.addItems(["速度闭环 / rpm", "直接PWM / 千分比", "位置环 / 相对距离 m"])
        self.mode.currentIndexChanged.connect(self.mode_changed);form.addRow("控制方式",self.mode)
        self.a=spin(-h.FLOAT32_MAX,h.FLOAT32_MAX,0,3);self.b=spin(-h.FLOAT32_MAX,h.FLOAT32_MAX,0,3)
        self.target_mps=[]
        self.target_labels=[]
        for title,field in (("A轮目标 / rpm",self.a),("B轮目标 / rpm",self.b)):
            container=QWidget();column=QVBoxLayout(container);column.setContentsMargins(0,0,0,0)
            field.setMinimumWidth(0);field.setSizePolicy(QSizePolicy.Policy.Ignored,QSizePolicy.Policy.Fixed)
            container.setMinimumWidth(0);container.setSizePolicy(QSizePolicy.Policy.Ignored,QSizePolicy.Policy.Preferred)
            column.addWidget(field);hint=label("0.0000 m/s");hint.setWordWrap(True);column.addWidget(hint)
            self.target_mps.append(hint);form.addRow(title,container)
            self.target_labels.append(form.labelForField(container))
            field.valueChanged.connect(self.update_target_units)
        self.period=QSpinBox();self.period.setRange(5,100);self.period.setValue(20);self.period.setSuffix(" ms")
        form.addRow("刷新周期",self.period)
        self.duration=spin(0,3600,5,1," s");form.addRow("持续时长",self.duration)
        self.duration_label=form.labelForField(self.duration)
        self.position_max=spin(.001,h.FLOAT32_MAX,60,3," rpm");form.addRow("位置速度上限",self.position_max)
        self.position_max_label=form.labelForField(self.position_max)
        self.position_max.hide();self.position_max_label.hide()
        tip=label("0 s = 持续运行，直到停车。\n输入框改值后需点击「应用目标」。\n速度目标不再限制±100 rpm。\nPWM：90=9%，900=90%，1000=100%。")
        tip.setWordWrap(True);form.addRow(tip)
        self.control_tip=tip
        self.confirm=QCheckBox("已确认轮子可安全转动")
        self.confirm.stateChanged.connect(self.refresh_controls);form.addRow(self.confirm)
        self.start_btn=button("使能并开始控制",self.start_motion,"primary");form.addRow(self.start_btn)
        row=QHBoxLayout();self.apply_btn=button("应用目标",self.apply_target)
        self.zero_btn=button("零目标",self.zero_target);row.addWidget(self.apply_btn);row.addWidget(self.zero_btn)
        form.addRow(row);self.control_layout.addWidget(group)
        group=QGroupBox("03  PI 参数与诊断");form=QFormLayout(group)
        self.kp=spin(0,100,0,4);self.ki=spin(0,100,0,4)
        form.addRow("Kp",self.kp);form.addRow("Ki / 5ms",self.ki)
        self.pi_btn=button("写入 PI（仅RAM）",lambda:self.post("pi",kp=self.kp.value(),ki=self.ki.value()))
        form.addRow(self.pi_btn)
        tip=label("输入框不是板端参数回读；0为未设置。\n当前协议没有PI参数回读和掉电保存。")
        tip.setWordWrap(True);form.addRow(tip)
        row=QHBoxLayout();self.hello_btn=button("HELLO",lambda:self.post("hello"))
        self.status_btn=button("查询状态",lambda:self.post("status"))
        row.addWidget(self.hello_btn);row.addWidget(self.status_btn);form.addRow(row)
        self.control_layout.addWidget(group)
        row=QHBoxLayout();row.addWidget(button("保存配置",self.save_config));row.addWidget(button("加载配置",self.load_config))
        self.control_layout.addLayout(row)
        self.control_layout.addWidget(button("打开使用文档",self.open_manual))
        self.control_layout.addStretch()

    def make_tabs(self):
        overview=QWidget();v=QVBoxLayout(overview)
        cards=QHBoxLayout();self.metrics=[];self.metric_mps=[]
        for title in ("A轮实际 / rpm","B轮实际 / rpm","底盘使能","反馈年龄 / ms"):
            box=QGroupBox(title);inner=QVBoxLayout(box);value=label("—","metric")
            inner.addWidget(value);cards.addWidget(box);self.metrics.append(value)
            if len(self.metrics)<=2:
                converted=label("— m/s");inner.addWidget(converted);self.metric_mps.append(converted)
        v.addLayout(cards)
        self.speed_plot=Plot([0,1,2,3],"轮速响应：实测与目标","rpm");v.addWidget(self.speed_plot,1)
        legend=QHBoxLayout()
        for i,text in enumerate(("A实测","B实测","A目标","B目标")):
            item=label("━━ "+text);item.setStyleSheet("color:"+COLORS[i]);legend.addWidget(item)
        legend.addStretch();v.addLayout(legend)
        self.motion_label=label("尚未下发运动目标");v.addWidget(self.motion_label)
        self.position_result=label("位置环：等待开始");self.position_result.setWordWrap(True)
        v.addWidget(self.position_result);self.position_result.hide()
        note=label("直接PWM模式的ch2/3仍为0；它们不是PWM回读。A/B与物理左/右轮的对应以实际接线为准。","notice")
        note.setWordWrap(True);v.addWidget(note)
        controls=QHBoxLayout();self.pause=QCheckBox("暂停曲线显示（继续采集/控制）")
        self.pause.toggled.connect(self.pause_plots);controls.addWidget(self.pause)
        self.window_seconds=QComboBox();self.window_seconds.addItems(["10 s","20 s","60 s"]);self.window_seconds.setCurrentIndex(1)
        self.window_seconds.currentIndexChanged.connect(self.set_plot_window);controls.addWidget(self.window_seconds)
        controls.addWidget(button("清空曲线",self.clear_plots));controls.addStretch()
        self.record_btn=button("开始CSV记录",self.record);controls.addWidget(self.record_btn)
        v.addLayout(controls);self.record_label=label("未记录 · CSV包含主机时间和32/40路原始通道");v.addWidget(self.record_label)
        self.tabs.addTab(overview,"轮速与控制")
        imu=QWidget();v=QVBoxLayout(imu)
        self.imu_mode=QComboBox();self.imu_mode.addItems(["姿态：pitch / roll / yaw","陀螺仪：gx / gy / gz","加速度：ax / ay / az"])
        self.imu_mode.currentIndexChanged.connect(self.change_imu);v.addWidget(self.imu_mode)
        self.imu_plot=Plot([10,11,12],"姿态角 · pitch / roll / yaw","°");v.addWidget(self.imu_plot,1)
        self.imu_values=label("等待IMU数据");self.imu_values.setWordWrap(True);v.addWidget(self.imu_values)
        tip=label("加速度含重力；yaw为陀螺积分。没有传感器新鲜度字段，通信有数据不等于IMU正常。","notice")
        tip.setWordWrap(True);v.addWidget(tip);self.tabs.addTab(imu,"IMU")
        nav=QWidget();v=QVBoxLayout(nav)
        self.nav_plot=Plot([13,14],"惯导轨迹 · 仅实验观察","Y / m",xy=True);v.addWidget(self.nav_plot,1)
        self.nav_values=label("等待惯导数据");v.addWidget(self.nav_values)
        tip=label("当前x/y来自惯导积分，尚未融合可靠定位；存在轴向、固定dt和漂移限制。不能直接把这条轨迹当比赛定位结果。","notice")
        tip.setWordWrap(True);v.addWidget(tip);self.tabs.addTab(nav,"惯导轨迹")
        self.table=QTableWidget(len(h.CHANNEL_NAMES),5);self.table.setHorizontalHeaderLabels(["通道","含义","字段名","数值","单位"])
        self.table.verticalHeader().hide();self.table.setAlternatingRowColors(True)
        self.table.setEditTriggers(QTableWidget.EditTrigger.NoEditTriggers)
        for i,name in enumerate(h.CHANNEL_NAMES):
            for j,value in enumerate((str(i),ZH[i],name,"—",UNITS[i])):
                self.table.setItem(i,j,QTableWidgetItem(value))
        self.table.horizontalHeader().setSectionResizeMode(QHeaderView.ResizeMode.ResizeToContents)
        self.table.horizontalHeader().setSectionResizeMode(2,QHeaderView.ResizeMode.Stretch)
        self.tabs.addTab(self.table,"32/40/48路遥测")
        diagnostics=QWidget();v=QVBoxLayout(diagnostics)
        self.stats=label("连接后显示链路统计");self.stats.setWordWrap(True);v.addWidget(self.stats)
        self.ack_label=label("ACK：尚无应答");self.ack_label.setWordWrap(True);v.addWidget(self.ack_label)
        self.event_log_label=label("事件日志准备中");self.event_log_label.setWordWrap(True);v.addWidget(self.event_log_label)
        v.addWidget(label("最近发送帧 / HEX"));self.hex_view=QPlainTextEdit();self.hex_view.setReadOnly(True);self.hex_view.setMaximumHeight(85);v.addWidget(self.hex_view)
        row=QHBoxLayout();row.addWidget(label("事件日志"));row.addStretch()
        row.addWidget(button("导出日志",self.export_log));row.addWidget(button("清空日志",lambda:self.logs.clear()));v.addLayout(row)
        self.logs=QPlainTextEdit();self.logs.setReadOnly(True);self.logs.document().setMaximumBlockCount(1200);v.addWidget(self.logs,1)
        self.tabs.addTab(diagnostics,"协议与日志")
        help_page=QWidget();v=QVBoxLayout(help_page)
        help_text=label("操作顺序\n\n1. 选择正确端口与波特率，连接后检查32/40/48路遥测。\n2. 选择速度、PWM或位置环；位置环输入相对距离m和速度上限rpm。\n3. 确认轮子安全后，点击「使能并开始控制」。\n4. 修改目标后点击「应用目标」；Esc / F12立即发STOP。\n5. 控制结束、失联或程序退出后，需要手动重新使能。\n\n当前已实现\n\n速度、双轮浮点PWM、位置环、PI调参、查询、使能与停车。位置任务到位自动停车，最长30秒；新行程先停车再开始。\n\n尚未接入固件的业务\n\n航向目标、LED、蜂鸣器。界面不发送不存在的命令。\n\n比赛分工\n\n鲁班猫负责自主任务决策；本界面用于开发调试，不是比赛中的遥控入口。\n上行JustFloat不带CRC；软件STOP和看门狗不能替代硬件急停。")
        help_text.setWordWrap(True);help_text.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
        v.addWidget(help_text);v.addStretch();v.addWidget(button("查看详细使用说明",self.open_manual));self.tabs.addTab(help_page,"使用说明")
        self.plots=[self.speed_plot,self.imu_plot,self.nav_plot]

    def post(self, action, **args):
        try:
            self.engine.post(action,**args)
        except Exception as exc:
            self.show_error(str(exc))

    def show_error(self,text):
        self.error_label.setText(text);self.error_label.show()

    def scan_ports(self):
        selected=self.port.currentText().split("  ")[0]
        self.port.clear()
        try:
            from serial.tools import list_ports
            for port in list_ports.comports():
                self.port.addItem(port.device)
                self.port.setItemData(self.port.count()-1,port.description,Qt.ItemDataRole.ToolTipRole)
        except Exception as exc:
            self.show_error("枚举串口失败："+str(exc))
        if selected:
            self.port.setEditText(selected)
        if not self.port.count() and not selected:
            self.port.setEditText("COM7" if sys.platform=='win32' else "/dev/ttyUSB0")

    def connect_serial(self):
        self.clear_plots();self.confirm.setChecked(False)
        self.post("connect",port=self.port.currentText().split("  ")[0].strip(),baud=int(self.baud.currentText()),ttl=self.ttl.value(),demo=False)

    def connect_demo(self):
        if self.snapshot.get("connected"):
            return
        self.clear_plots();self.confirm.setChecked(False)
        self.post("connect",port="DEMO",baud=int(self.baud.currentText()),ttl=self.ttl.value(),demo=True)

    def mode_changed(self):
        mode=self.mode.currentIndex()
        maximum=(h.FLOAT32_MAX,1000,20)[mode]
        minimum=(-h.FLOAT32_MAX,0,-20)[mode]
        if hasattr(self,"a"):
            self.a.setRange(minimum,maximum);self.b.setRange(minimum,maximum)
            self.a.setValue(0);self.b.setValue(0)
            self.update_target_units()
            for wheel,item in zip(("A","B"),self.target_labels):
                item.setText(f"{wheel}轮目标 / {('rpm','‰','m')[mode]}")
            self.duration.setVisible(mode!=2);self.duration_label.setVisible(mode!=2)
            self.position_max.setVisible(mode==2);self.position_max_label.setVisible(mode==2)
            self.control_tip.setText("相对本次启动位置，正数前进，负数后退；0保持零输出。到位自动停车，最长30秒。修改行程请先停车。" if mode==2 else
                "0 s = 持续运行，直到停车。输入框改值后需点击应用目标。PWM：90=9%，900=90%。")
            self.confirm.setChecked(False)
            self.refresh_controls()

    def update_target_units(self):
        if not hasattr(self,"target_mps"):return
        for hint,field in zip(self.target_mps,(self.a,self.b)):
            hint.setText("相对本次启动位置" if self.mode.currentIndex()==2 else "PWM不能直接换算成m/s" if self.mode.currentIndex() else f"{h.rpm_to_mps(field.value()):.4f} m/s")

    def target_args(self):
        return dict(command=(h.SET_SPEED,h.SET_PWM,h.SET_DISTANCE)[self.mode.currentIndex()],
                    a=self.a.value(),b=self.b.value(),period=self.period.value()/1000,
                    duration=30 if self.mode.currentIndex()==2 else self.duration.value(),
                    max_rpm=self.position_max.value())

    def start_motion(self):
        if not self.confirm.isChecked() or self.pending_start:
            return
        self.pending_start=True;self.start_btn.setEnabled(False)
        self.post("start",**self.target_args())

    def apply_target(self):
        self.post("apply",**self.target_args())

    def zero_target(self):
        if self.mode.currentIndex()==2:
            self.stop();return
        self.a.setValue(0);self.b.setValue(0)
        if self.snapshot.get("controlling"):
            self.apply_target()

    def stop(self):
        self.engine.emergency_stop();self.confirm.setChecked(False)
        self.statusBar().showMessage("STOP已排入最高优先级；等待下位机停机反馈。")

    def pause_plots(self,value):
        for plot in self.plots:
            plot.paused=value

    def clear_plots(self):
        if hasattr(self,"plots"):
            for plot in self.plots:
                plot.data.clear();plot.update()

    def set_plot_window(self):
        for plot in self.plots:
            plot.seconds=int(self.window_seconds.currentText().split()[0])

    def change_imu(self):
        i=self.imu_mode.currentIndex()
        self.imu_plot.channels=([10,11,12],[7,8,9],[4,5,6])[i]
        self.imu_plot.title=("姿态角 · pitch / roll / yaw","陀螺仪 · X / Y / Z","加速度 · X / Y / Z")[i]
        self.imu_plot.unit=("°","°/s","g")[i]

    def record(self):
        if self.snapshot.get("record_path"):
            self.post("record_stop");return
        name=datetime.now().strftime("telemetry-%Y%m%d-%H%M%S.csv")
        path,_=QFileDialog.getSaveFileName(self,"选择新的CSV记录文件",str(ROOT/"build"/name),"CSV (*.csv)")
        if path:
            self.post("record",path=path)

    def export_log(self):
        path,_=QFileDialog.getSaveFileName(self,"导出事件日志",str(ROOT/"build"/"console.log"),"日志 (*.log)")
        if path:
            try:
                Path(path).write_text(self.logs.toPlainText(),encoding="utf-8")
            except OSError as exc:
                self.show_error(str(exc))

    def config(self):
        return dict(schema=1,port=self.port.currentText().split("  ")[0],baud=self.baud.currentText(),
                    ttl=self.ttl.value(),mode=self.mode.currentIndex(),a=self.a.value(),b=self.b.value(),
                    period=self.period.value(),duration=self.duration.value(),kp=self.kp.value(),ki=self.ki.value(),
                    max_rpm=self.position_max.value())

    def apply_config(self,c):
        if c.get("schema")!=1:
            raise ValueError("配置版本不支持")
        for name in ("ttl","mode","a","b","period","duration","kp","ki"):
            if name not in c or type(c[name]) not in (int,float) or not math.isfinite(c[name]):
                raise ValueError("配置字段非法："+name)
        if c['mode'] not in (0,1,2) or str(c.get('baud')) not in ("115200","230400","460800","921600"):
            raise ValueError("模式或波特率非法")
        if not isinstance(c.get("port"),str) or len(c["port"])>256:
            raise ValueError("串口字段非法")
        limits=((-h.FLOAT32_MAX,h.FLOAT32_MAX),(0,1000),(-20,20))[int(c['mode'])]
        bounds={'ttl':(80,400),'period':(5,100),'duration':(0,3600),'kp':(0,100),'ki':(0,100),'a':limits,'b':limits}
        maximum=c.get('max_rpm',60)
        if type(maximum) not in (int,float) or not math.isfinite(maximum) or not .001<=maximum<=h.FLOAT32_MAX:
            raise ValueError("位置速度上限必须不小于0.001 rpm，且在有限float32范围内")
        if any(not low<=c[k]<=high for k,(low,high) in bounds.items()):
            raise ValueError("配置参数超出范围")
        self.port.setEditText(c['port']);self.baud.setCurrentText(str(c['baud']))
        self.ttl.setValue(int(c['ttl']));self.mode.setCurrentIndex(int(c['mode']))
        for name in ('a','b','duration','kp','ki'):
            getattr(self,name).setValue(c[name])
        self.period.setValue(int(c['period']));self.confirm.setChecked(False)
        self.position_max.setValue(maximum)

    def save_config(self):
        path,_=QFileDialog.getSaveFileName(self,"保存界面配置",str(ROOT/"build"/"console-config.json"),"JSON (*.json)")
        if path:
            try:
                Path(path).write_text(json.dumps(self.config(),ensure_ascii=False,indent=2),encoding='utf-8')
            except OSError as exc:
                self.show_error(str(exc))

    def load_config(self):
        if self.snapshot.get('connected'):
            self.show_error("请先断开串口再加载配置，避免改变当前链路参数")
            return
        path,_=QFileDialog.getOpenFileName(self,"加载界面配置",str(ROOT/"build"),"JSON (*.json)")
        if path:
            try:
                if Path(path).stat().st_size>32768:
                    raise ValueError("配置文件过大")
                self.apply_config(json.loads(Path(path).read_text(encoding='utf-8')))
            except (ValueError,OSError,TypeError,KeyError) as exc:
                self.show_error(str(exc))

    def restore_settings(self):
        try:
            raw=self.settings.value('connection')
            if raw:
                c=self.config();c.update(json.loads(raw));self.apply_config(c)
        except (ValueError,TypeError,KeyError):
            pass

    def open_manual(self):
        QDesktopServices.openUrl(QUrl.fromLocalFile(str(ROOT/'doc'/'host_gui.md')))

    def refresh_controls(self):
        connected=self.snapshot.get('connected',False)
        active=self.snapshot.get('controlling',False)
        age=self.snapshot.get('age')
        fresh=age is not None and age<.2
        position=self.mode.currentIndex()==2
        for widget in (self.port,self.baud,self.ttl,self.scan,self.connect_btn,self.demo_btn):
            widget.setEnabled(not connected)
        self.disconnect_btn.setEnabled(connected)
        self.start_btn.setEnabled(connected and fresh and not active and not self.pending_start and self.confirm.isChecked())
        self.mode.setEnabled(not active and not self.pending_start)
        self.apply_btn.setEnabled(active and not position and self.snapshot.get('motion_command')!=h.SET_DISTANCE)
        self.zero_btn.setEnabled(active)
        self.start_btn.setText("开始本次行程" if position else "使能并开始控制")
        self.zero_btn.setText("停止行程" if position else "零目标")
        for widget in (self.pi_btn,self.hello_btn,self.status_btn):
            widget.setEnabled(connected and fresh and not active)
        self.record_btn.setEnabled(connected)

    def refresh(self):
        self.engine.heartbeat()
        for snapshot in self.engine.drain():
            if self.snapshot.get('controlling') and not snapshot.get('controlling'):
                self.confirm.setChecked(False)
            self.snapshot=snapshot
            self.pending_start=False
            for stamp,message in snapshot['logs']:
                self.logs.appendPlainText(stamp+'  '+message)
            if snapshot['error']!=self.last_error:
                self.last_error=snapshot['error']
                self.error_label.setText(self.last_error);self.error_label.setVisible(bool(self.last_error))
            for plot in self.plots:
                plot.append(snapshot['samples']);plot.stale=snapshot['age'] is None or snapshot['age']>.2
        s=self.snapshot
        task=s.get('position_task')
        self.position_result.setVisible(bool(task) or self.mode.currentIndex()==2)
        self.position_result.setText((f"{'模拟 · ' if s.get('demo') else ''}任务 {task['task_id']} · {task['status']}\n"
            f"已下发 A {task['a']:.3f} m / B {task['b']:.3f} m，上限 {task['max_rpm']:g} rpm。{task['reason']}\n"
            "当前遥测未上传两轮累计距离与剩余误差；曲线显示目标与实测轮速。") if task else "位置环：等待开始。距离以本次启动位置为起点。")
        self.badge.setText(("模拟 · " if s.get('demo') and s.get('connected') else "")+s.get('state','未连接'))
        values=s.get('latest')
        if values:
            self.metrics[0].setText(f"{values[0]:.2f}");self.metrics[1].setText(f"{values[1]:.2f}")
            for i,hint in enumerate(self.metric_mps):hint.setText(f"{h.rpm_to_mps(values[i]):.4f} m/s")
            self.metrics[2].setText("到位" if int(values[31])&24==24 else "使能" if values[20] else "停机")
            self.metrics[3].setText(f"{s['age']*1000:.0f}")
            for i in range(len(h.CHANNEL_NAMES)):
                self.table.item(i,3).setText(f"{values[i]:.5g}" if i<len(values) else "—")
            flags=int(values[31])
            self.motion_label.setText(f"板端模式：{'距离到位' if flags&24==24 else '距离环' if flags&8 else '直接PWM' if flags&4 else '速度闭环'}   |   运行 {values[19]:.2f} s   |   "
                f"{'数值异常 ' if flags&1 else ''}{'超时锁止 ' if flags&2 else ''}{'IMU不可用 ' if flags&32 else ''}  会话：{s.get('session') or '无'}")
            self.imu_values.setText(f"加速度 / g     X {values[4]:.4f}    Y {values[5]:.4f}    Z {values[6]:.4f}\n"
                f"陀螺 / °/s      X {values[7]:.3f}    Y {values[8]:.3f}    Z {values[9]:.3f}\n"
                f"姿态 / °        pitch {values[10]:.2f}    roll {values[11]:.2f}    yaw {values[12]:.2f}")
            self.nav_values.setText(f"X {values[13]:.4f} m   Y {values[14]:.4f} m   |   Vx {values[15]:.4f}   Vy {values[16]:.4f} m/s   |   yaw {values[17]:.2f}°")
            if flags & 32:
                self.imu_values.setText("IMU不可用：初始化或最近读取失败")
                self.nav_values.setText("惯导不可用：IMU异常")
            self.ack_label.setText(f"ACK  seq={int(values[21])}   cmd={int(values[22])}   status={int(values[23])}  "
                +h.STATUS_NAMES.get(int(values[23]),'尚无应答')+f"   |   板端 RX丢弃={values[25]:g} / TX跳帧={values[26]:g}")
        else:
            for value in self.metrics:value.setText('—')
            for value in self.metric_mps:value.setText('— m/s')
            for i in range(len(h.CHANNEL_NAMES)):self.table.item(i,3).setText('—')
        if s:
            self.event_log_label.setText(s.get('event_log_error') or "事件自动保存："+s.get('event_log_path','未启用'))
            self.stats.setText(f"RX {s['rx_frames']}帧 / {s['rx_bytes']}B   TX {s['tx_frames']}帧 / {s['tx_bytes']}B   "
                f"平均 {s['fps']:.1f} Hz\n遥测序号间隙 {s['gaps']}（含板端跳帧）  主机解析丢弃 {s['discarded']}B")
            if self.hex_view.toPlainText()!=s['last_tx']:self.hex_view.setPlainText(s['last_tx'])
            self.record_btn.setText('结束CSV记录' if s['record_path'] else '开始CSV记录')
            self.record_label.setText(f"记录中：{s['record_rows']}帧  {s['record_path']}" if s['record_path'] else '未记录 · CSV包含主机时间和32/40路原始通道')
            self.statusBar().showMessage(f"{s.get('endpoint') or '未连接'}   |   {s.get('state')}   |   本工具用于开发调试；Esc / F12停车")
        self.refresh_controls()
        self.draw_tick+=1
        if self.draw_tick%2==0:
            for plot in self.plots:plot.update()

    def closeEvent(self,event):
        self.timer.stop()
        self.settings.setValue('connection',json.dumps(dict(port=self.port.currentText().split('  ')[0],baud=self.baud.currentText(),ttl=self.ttl.value())))
        if not self.engine.close():
            self.show_error('串口线程正在退出，请稍后再次关闭窗口')
            self.timer.start(50);event.ignore();return
        event.accept()


def main(argv=None):
    parser=argparse.ArgumentParser(description='C03D 图形化调试工作台')
    parser.add_argument('--demo',action='store_true',help='自动进入离线演示，仍需手动使能')
    args=parser.parse_args(argv)
    app=QApplication(sys.argv[:1]);app.setStyle('Fusion')
    window=MainWindow(demo=args.demo);window.show()
    return app.exec()


if __name__=='__main__':
    raise SystemExit(main())

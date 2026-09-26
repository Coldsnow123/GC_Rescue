# 图形化上位机使用说明

`tools/c03d_gui.py` 是可连接串口的PySide6桌面应用，复用 `c03d_host.py` 的二进制v2下行和32通道JustFloat上行。当前电机配置见[MG370说明](mg370_motor_control.md)。

## 安装与启动

Windows在工程根目录执行：

```powershell
python -m pip install -r tools\requirements-gui.txt
python tools\c03d_gui.py
# 不接硬件先看界面
python tools\c03d_gui.py --demo
```

Ubuntu22.04 / 鲁班猫的桌面环境中：

```text
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r tools/requirements-gui.txt
python tools/c03d_gui.py
```

Ubuntu需安装python3-venv并具备Qt所需X11/Wayland运行库；中文字体可安装fonts-noto-cjk。普通用户需有对应串口权限（常见设备组为dialout，组变更重新登录）。依赖文件将Linux PySide6限制为6.5..6.7系列，兼顾Ubuntu22.04及aarch64；Windows允许6.x。Windows本机已运行测试，Ubuntu22.04/RK3588实机未运行验收。不要求Linux使用Windows的cube-cmake路径，GUI与固件构建相互独立。

## 操作

1. 选择端口。USART3为921600，USART2为115200，均8N1；同一串口不可与VOFA同时打开。
2. 连接仅观察，不自动RUN。检查反馈、ACK和模式后，选择速度或直接PWM，设置双轮目标。
3. 速度单位rpm，范围±100；PWM是0..1000浮点千分比。物理左右轮由接线确定。
4. 刷新周期5..100ms，默认20ms；TTL默认250ms；持续时长默认5秒，0表示持续到人工停止。普通桌面系统不保证硬实时。
5. 勾选轮子安全确认，点击“使能并开始控制”。修改输入框后点击“应用目标”才下发。“零目标”继续刷新零值；“立即停车”撤销会话和控制。
6. Esc或F12发送STOP。断开、关闭、反馈失效或UI心跳超时会撤销本工具控制；不会自动重连并RUN。监视其他端口拥有的控制时，普通断开不会发送STOP；显式停车按钮仍可停止全车。

## 页面与记录

- 轮速与控制：双轮实际/目标曲线、使能与反馈时效、10/20/60秒显示窗、暂停显示、CSV。
- IMU：姿态/陀螺/加速度切换。加速度含重力，上行没有传感器独立新鲜度字段。
- 惯导轨迹：现有实验x/y，等比例绘制；不冒充实际定位精度。
- 32路遥测：全部原始字段和单位。
- 协议与日志：ACK、收发字节与帧数、遥测序号间隙、解析丢弃、最近TX十六进制、事件日志导出。
- PI参数：共用Kp/Ki，仅写RAM；输入值不是下位机回读。调参不会给旧目标续期。
- CSV：主机UTC、monotonic时间和32路值，所有收到的有效新样本由串口线程记录，UTF-8带BOM便于Excel打开；选择新文件名，拒绝覆盖已有记录。
- JSON配置：保存输入设置，不保存会话、使能和自动运动。加载配置前断开；启动只记住端口/波特率/TTL。

“暂停曲线”只是暂停显示，仍会控制和记录。界面右上角明确标识模拟模式，模拟数据不能用作性能验证。通信STOP不是硬件急停；程序或操作系统完全阻塞时依靠板端目标deadline和看门狗。

距离/位置/航向控制、LED、蜂鸣器尚未接入固件业务，界面使用说明中明确列出，没有提供虚假的可执行按钮。本工具用于比赛开发调试，实际救援自主决策运行在鲁班猫任务程序。

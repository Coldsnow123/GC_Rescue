# 鲁班猫4上位机交接

直接把整个“鲁班猫4上位机交接”文件夹发给队友或他的 AI 即可。本文档和配套 Python 文件可独立使用，不需要把 STM32 工程、网页界面或构建产物一起复制。

接口对应固件提交：`44ca389c84812c81008542daa5778fa0cf5649f0`。下行二进制v2，上行JustFloat v3、48通道。这里的Python文件是该版本的完整副本；原工程运行时仍使用根目录 `tools`。以后协议或SDK修改时，请同步本交接目录，避免队友拿到旧版。

## 文件清单

| 文件 | 用途 |
|---|---|
| [鲁班猫4通信协议与AI接入指南.md](鲁班猫4通信协议与AI接入指南.md) | 全部13条命令、48路遥测、时效、会话、角度环和ROS接入约定 |
| [tools/c03d_host.py](tools/c03d_host.py) | 通信SDK、二进制组帧与JustFloat解析 |
| [tools/c03d_kinematics.py](tools/c03d_kinematics.py) | rpm、m/s、车体v/omega换算 |
| [tools/lubancat_example.py](tools/lubancat_example.py) | 各项功能的可运行调用示例 |
| [tools/c03d_console.py](tools/c03d_console.py) | 示例所需的离线DemoSerial模拟器；保留原版，便于与工程对照 |
| [tools/c03d_event_log.py](tools/c03d_event_log.py) | c03d_console的日志依赖，复制完整避免缺少模块 |
| [requirements.txt](requirements.txt) | 实际串口所需的pyserial依赖 |
| LICENSE | 配套源码许可证 |

## 开始使用

Python 3.10及以上；Windows和Ubuntu22.04共用这些文件。在本文件夹打开终端：

```text
python -m pip install -r requirements.txt
python tools/lubancat_example.py
```

第二条命令默认只进行5秒离线监看，不连接真实串口。Ubuntu可将`python`换成`python3`。离线模拟本身只需要Python标准库，不要求安装pyserial。

离线验证相对转向和蜂鸣器：

```text
python tools/lubancat_example.py --action heading --a 90 --seconds 10
python tools/lubancat_example.py --action buzzer --ms 500
```

实际串口只监看：

```text
python tools/lubancat_example.py --port COM19 --baud 115200
python3 tools/lubancat_example.py --port /dev/ttyUSB0 --baud 921600
```

设备号要按实际修改。USART3是鲁班猫接口，921600；USART2是调试接口，115200。添加运动action才会执行对应任务，详细参数见示例`--help`和完整协议。

## 给队友 AI 的说明

请先阅读完整协议，再基于现有SDK实现鲁班猫4的ROS/视觉/救援任务逻辑。复用SDK的组帧、CRC、session、deadline与反馈解析。串口由一个工作线程独占，ROS回调向它更新目标；运动中按20ms周期续期，异常停车后不要自动RUN恢复旧任务。

硬件约定：A左轮、逻辑B接实物D右轮；轮径65mm、轮距175mm；摄像头舵机1、套圈舵机2。角度环是原地转向，正角左转；yaw以开机为零点，不是地图绝对方位。SDK的send_twist使用rad/s，而航向命令使用度。

本包提供通信与调用示例，未包含ROS节点、YOLO模型或完整比赛任务程序。当前参数经过软件与模拟测试，未进行新增角度环的实车整定；不要把模拟到位误认为实车精度验收。

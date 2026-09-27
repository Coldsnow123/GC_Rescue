# 轮速 m/s 接口与相对距离环

2026-09-27。当前逻辑 A 接 MOTORA、逻辑 B 接 MOTORD。轮径 65 mm，MG370 霍尔13 PPR、32:1、TI1两倍频=832计数/输出轴圈。以下为软件实现和测试结果，尚未做距离环实物整定或距离精度验证。

## 速度显示与换算

轮周长 C=π×0.065≈0.204203522 m。

```text
m/s = rpm × C / 60
rpm = m/s × 60 / C
60 rpm = 0.204203522 m/s
260 rpm = 0.884881931 m/s
1 m/s ≈ 293.82451 rpm
```

网页和Qt均在目标rpm输入下方显示m/s，实际rpm下方显示由编码器转速换算的m/s。网页另显示板端反馈的目标rpm及m/s，以区分尚未应用的编辑值和已执行目标。切换模式、同步两轮、归零、配置导入会更新换算。PWM模式不把占空比换算成速度，实际轮速仍可以换算。

换算由轮子几何关系得到，是轮缘切向速度，不包含打滑修正。轮径变更时需要同步BSP/motor_config.h、tools/c03d_kinematics.py及网页rpmToMps，当前均为65mm。

## Python / ROS端接口

`tools/c03d_kinematics.py` 不依赖ROS，提供rpm_to_mps、mps_to_rpm和twist_to_wheel_mps。`tools/c03d_host.py` 中C30DClient增加：

| 接口 | 作用 |
|---|---|
| set_speed_mps(a_mps,b_mps) | 转为rpm发送原SET_SPEED，等待接受ACK |
| send_speed_mps(a_mps,b_mps) | 同样换算，但不逐帧等待ACK，适合周期控制 |
| send_twist(v,w,track_width_m=...,a_is_left=...) | v单位m/s、w单位rad/s，差速换算后下发 |
| latest.speed_mps | A/B实际轮速的m/s二元组 |
| latest.target_mps | 板端A/B目标rpm换算的m/s二元组；PWM模式ch2/3为0，不是PWM反算 |

速度协议仍为命令2的rpm字段，未增加第二套速度单位命令，兼容原速度固件。所有方法都不隐式使能，调用前需要显式client.arm()。依旧不设置±100rpm业务限幅，只检查协议数值范围。

下面函数可以供ROS节点复用，轮距必须实测，A/B与左右轮对应必须明确：

```python
def send_ros_twist(client, msg, track_width_m, a_is_left):
    # msg为ROS Twist，正angular.z对应向左转。
    return client.send_twist(
        msg.linear.x, msg.angular.z,
        track_width_m=track_width_m,
        a_is_left=a_is_left,
    )
```

公式为v_left=v−w×轮距/2，v_right=v+w×轮距/2。两轮逻辑正方向必须先校准为车体前进，a_is_left只映射左右，不自动校准电机/编码器符号。本工程没有假定轮距，也没有安装ROS依赖或创建ROS发布订阅节点。

C30DClient由一个串口工作线程独占。ROS订阅回调只更新带时间戳的目标，工作线程或单线程定时器约20ms发送一次最新目标；源Twist过期后发送STOP，不能无期限重发失效的旧目标。不要让订阅和定时器同时调用同一个client。当前GUI和ROS程序也不能同时独占同一个串口。

## 独立位置外环

算法在BSP/position_loop.c/.h，与speed_pi.c速度PI分开。motor_control.c负责模式切换、任务编号和所有停车保护。

```text
相对距离目标(m)
  → 当前编码器计数 - 任务起点计数
  → 距离误差(m)
  → 位置P外环 + 轨迹速度限幅
  → 目标rpm
  → 现有速度PI内环
  → PWM / AT8236
```

每5ms运行一次，位置增益默认2 s⁻¹：v_target=2×距离误差，再换成rpm并限制到本任务max_rpm。内部先用int64做相对计数差，再换为float米，避免大累计里程直接相减导致精度损失。

| 参数 | 当前值 / 语义 |
|---|---|
| A/B距离 | 各自相对任务首次接受时的当前位置，允许[-20,20]m |
| max_rpm | 两轮外环输出上限，(0,300]rpm；Python默认60rpm |
| 距离容差 | 0.003m，软件判断阈值，不是已验证的地面定位精度 |
| 到位速度阈值 | 5rpm |
| 稳定时间 | 每轮连续20次，即100ms |
| 总任务时限 | 30秒，从该ID首次接受起计时，续期不重置 |
| 零距离轮 | 不参与驱动，输出0；被外力移动也不纠偏 |
| 到位 | 每轮分别满足误差和低速条件后锁存，两轮均完成才报告任务完成 |

完成后输出为0，采用既有00滑行，不主动驻车；已完成的轮子被外力推动时不会自动重新纠偏。因此不保证任务完成后两轮永远同时保持在误差带内。这里控制编码器轮程，不融合IMU、不保证车体直线轨迹、不等同地图坐标位置控制。P参数、容差、限速和实物速度环仍需调试；未实现专门的堵转电流/高PWM无编码器检测。

STOP、运动命令过期、串口错误或会话撤销、任务30秒到期、编码器累计计数饱和、数值异常都会取消输出；切换到速度或PWM会取消位置任务。累计计数终点超出int32表示范围时拒绝创建任务。

## 距离协议与重复指令

新增命令9 SET_DISTANCE，沿用紧凑下行v2、CRC16、序号、单一会话和板端截止时间。总长34字节：10字节封装+24字节payload，小端：

| payload偏移 | 字段 | 类型 |
|---:|---|---|
| 0 | session_id | uint32 |
| 4 | valid_until_ms | uint32，板端时基 |
| 8 | task_id | uint32，非零 |
| 12 | A相对距离m | float32 |
| 16 | B相对距离m | float32 |
| 20 | max_rpm | float32 |

- 同一使能会话内task_id单调递增，不回绕；用尽后停车并建立新会话。
- 新ID首次接受时同时采样两个轮子的起点；新任务可以替换正在执行的任务。
- 同ID、相同参数、新序号和新截止时间：只续期，不重置起点、到位状态或30秒总时限。
- 同ID修改参数、旧ID、速度/PWM切换后重发旧ID：返回STALE(6)，不能重新启动。
- 完全相同序号和帧的重传仍按原规则只重报ACK，不延长截止时间。
- 到位后同ID可以续期保持完成状态；STOP或TTL到期后撤销使能/会话，需要显式重新arm。
- ACK OK只表示接受或续期，不代表到位。

上行仍为132字节、32通道JustFloat，各原通道不改用途。ch2/3在位置模式中反馈外环生成的目标rpm；ch31 flags新增bit3(8)=位置模式、bit4(16)=两轮完成。位置完成通常flags=24；超时/故障取消模式并沿用bit1保护标志。没有新增距离或task_id上行通道，也没有占用惯导坐标字段。

Python最新解析器支持这些状态位；旧版限制flags为0..7的客户端会拒收位置模式遥测，必须更新。上行仍没有CRC，到位反馈不能被当成独立、抗误码的安全认证。读取完成状态应在本任务set_distance获得ACK之后，使用当前单一控制会话的最新遥测；不要用旧缓存判断新任务完成。

## 距离任务调用示例

实际运行前需烧录本次固件，并确认轮子方向。这个示例只展示接口，本轮没有执行串口运动。COM19是此前电脑调试口，鲁班猫串口名和921600波特率应按USART3实际接线设置。

```python
import time
import serial
from c03d_host import C30DClient

with serial.Serial("COM19", 115200, timeout=0, write_timeout=0.05) as port:
    client = C30DClient(port)
    try:
        client.arm()
        client.set_distance(1, 0.5, 0.5, max_rpm=60)  # 接受ACK后，原点已固定
        end = time.monotonic() + 30.0
        while True:
            client.poll()
            if client.latest is not None and client.latest.position_done:
                break
            if time.monotonic() >= end:
                raise TimeoutError("distance task did not finish")
            client.send_distance(1, 0.5, 0.5, max_rpm=60)  # 只续期，不再追加0.5m
            time.sleep(0.02)
    finally:
        client.stop_best_effort()
```

网页和 Qt 已加入位置环输入面板；Python/ROS接口继续可用。离线DemoSerial新增简化位置模型，仅用于演示操作流程，不代表实物精度或响应。

## 验证范围

新增真实C位置算法测试、控制模式/任务重传测试、协议34字节分片/到位位/旧ID拒绝测试。新增Python运动学、m/s下发帧、左右映射、距离帧及状态位测试；Web/Qt验证目标/实际m/s显示、模式切换和配置导入。

纯软件测试不能代替轮径实测、编码器方向校准、负载和地面打滑验证。未连接串口、未烧录、未启动电机。


## 图形界面位置环调试（2026-09-27）

1. 退出旧上位机后台，重新运行工程根目录 `启动上位机.py`，连接设备并等待新鲜遥测。
2. 在控制台的“运动控制”选择“位置环”。Qt版在“控制方式”选择“位置环 / 相对距离 m”。
3. 设置A/B轮相对距离，单位米，范围−20～20；正数前进、负数后退、0保持该轮零输出。逻辑A接MOTORA，逻辑B接MOTORD。
4. 设置位置速度上限，范围0.001～300 rpm，默认60 rpm。网页在下面显示对应m/s。选择刷新周期，默认20 ms。
5. 勾选轮子安全确认，点击“开始本次行程”。下位机接受指令时记录原点；后台以同任务号和相同参数续期，不重复追加距离。
6. 观察轮速曲线和位置任务结果。收到本任务接受ACK后的到位反馈，后台发送STOP，保留“已到位”结果。人工停车、反馈失效、界面心跳超时、断开和30秒超时均中止任务。
7. 运行期间模式选择和“应用新目标”禁用；编辑距离不会改变正在执行的行程。改变距离请先停车，然后再次确认并启动新任务。“停止本次行程”、顶部停车和Esc均发送STOP。

位置模式不使用速度模式的5秒运行时长，而是到位结束，最长30秒。新任务号自动生成，无需手填。任务结果保存到下一次开始或重新连接，不会自动重启行程。当前协议没有上传轮子累计距离、剩余误差和任务号，界面不显示推算进度，也不把惯导XY当轮子位置。到位结果依据现有无CRC的JustFloat状态位，仍保留其完整性边界。

需要上一轮包含cmd9的位置环固件。本次仅修改上位机，无需CubeMX更改；旧固件拒绝cmd9时后台撤销使能并报错。离线体验的位置运行/到位均明确标注模拟，不打开物理串口。

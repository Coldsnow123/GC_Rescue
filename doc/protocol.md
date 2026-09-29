# 双串口协议：紧凑二进制 v2 下行 / JustFloat v2 上行

更新：2026-09-28。**当前下行仍为二进制v2；上行升级40通道JustFloat、164B、20ms名义周期。ch0～31位置保留，ch29版本改为2，ch32～39为舵机遥测。新上位机兼容旧32通道v1；旧上位机需要升级。舵机完整说明见[舵机控制与串口协议](舵机控制与串口协议.md)。**

修改前留档：Git提交 `35aa39f`，标签 `backup/justfloat-v1-20260923`。开发分支 `feat/compact-downlink-v2`。原版本可从Git查看，不需要恢复C盘入口。

## 串口和线路

- USART3：PD8/PD9，921600、8N1，鲁班猫/电脑机器控制。
- USART2：PA2/PA3，115200、8N1，原调试口/VOFA观察。
- 两口使用同一下行解析和业务；ACK只在来源口原遥测21/22/23通道返回。
- 仍采用用户CubeMX生成的Normal DMA+IDLE，未改引脚、时钟、NVIC或DMA配置。主循环按字节流解析，不把DMA事件当帧边界。Normal DMA重装窗口仍需实测，未承诺满线速无丢包。

## 下行帧

```text
A5 5A | version:u8 | command:u8 | length:u8 | flags:u8 | sequence:u16 | payload[N] | CRC16:u16
```

所有多字节字段小端。`version=2`；`flags=0`（保留位，非零拒绝）；length只计算payload，最大64，完整帧长度`10+N`；业务还检查每个命令的精确长度。float使用IEEE-754 binary32，小数不预先截断成整数。

CRC参数：poly=0x1021、init=0xFFFF、refin=false、refout=false、xorout=0。校验覆盖version至payload末尾，包含命令、长度、flags、seq；不包括SOF及CRC自身。CRC低字节先发。测试串`123456789`得到`0x29B1`。Python可用`binascii.crc_hqx(body,0xffff)`。

解析器有74B上限、50ms候选帧超时和CRC失败后的逐字节重同步；CRC/版本/flags/长度失败不会触发控制。CRC不是认证，不能防恶意伪造。

## 命令表（当前已实现）

`E = session:u32 + valid_until:u32`，共8B；valid_until为板端HAL_GetTick绝对毫秒，按uint32回绕规则计算。

| ID | 命令 | payload | 全帧字节 | 行为 |
|---:|---|---|---:|---|
|1|HELLO|无|10|检查v2通信；不使能、不续期|
|2|SET_SPEED|E + a:f32 + b:f32|26|A/B轮rpm，有限float32、无业务幅度限制；需要当前会话且已RUN|
|3|STOP|无|10|任一口可停车、清目标和积分、撤销当前会话|
|4|RUN|E|18|使能零目标；同一运行会话不能用新RUN重置控制|
|5|GET_STATUS|无|10|ACK随原遥测返回，不刷新运动时效|
|6|SET_PI|E + kp:f32 + ki:f32|26|各0..100，两轮共用，仅RAM，不刷新运动时效|
|7|SET_PWM|E + a:f32 + b:f32|26|两个float 0..1000，500.5=50.05%；仅原正向通道|
|8|OPEN_SESSION|E|18|停机时领取单一控制权，不使能电机|
|10|SERVO_CONTROL|E + id:u8 + action:u8 + angle:f32|24|独立舵机角度/抬起/降落/归中，不使能或续期车轮|
|9|SET_DISTANCE|E + task_id:u32 + a_m:f32 + b_m:f32 + max_rpm:f32|34|相对双轮距离；同ID相同参数的新序号只续期，不重置原点|

相对编码器距离已由命令9实现，细节见[position_control.md](position_control.md)。Python提供m/s与车体v/omega到轮速的换算，最终使用命令2；轮距和左右映射必须显式提供。地图位置、航向、LED和蜂鸣器业务尚未实现。

## 会话、序号和控制权

1. 读取新鲜遥测 → HELLO确认v2 → OPEN_SESSION → RUN → 周期SET_SPEED、SET_PWM或同task_id的SET_DISTANCE → STOP。
2. session由主机随机生成的非零uint32。OPEN仅在停机且无控制所有者时接受；领取后须在OPEN的deadline之前提交业务；舵机无须RUN，未使能会话的占用期限可由成功舵机命令更新。两口同一处理轮同时排队OPEN时USART3先处理；活动控制权不能被另一口抢走。
3. 会话内序号使用uint16半范围比较：差值1..32767为新命令，回绕65535→0有效。相同seq及完整相同载荷只重报成功，不重复执行、不续期；相同seq不同内容和旧seq拒绝。需要确认的同步调用只保留一条未完成请求。
4. STOP任一口可用，不需要session或deadline，也不受旧seq限制。STOP、目标超时或owner接收故障后撤销控制权；旧RUN/目标不能重新启动，需显式新session与RUN。RAM保存16个短期会话记录；撤销后至少保留400ms。表满拒绝新OPEN，过期后回收，不覆盖仍有效的撤销记录。
5. ACK仍是每口最近一次状态，高频流不会为每包排队保存ACK。`send_speed/send_pwm`不等逐包ACK，`set_speed/set_pwm/request`同步等待ACK。两种调用都必须先arm，不自动复位后再RUN。

## 有效期与失联保护

所有带E的命令必须满足`0 < int32(valid_until-now) <= 400ms`。主机默认TTL=250ms。运动目标、模式、A/B参数和deadline在同一临界区提交；TIM4每5ms独立检查deadline及500ms命令看门狗，先到者触发锁止、清目标/积分和输出。软件检查可能晚于截止时间一个控制周期；实际电机停车还受中断延迟、PWM预装载及机械因素影响，需实测。

RUN也带deadline。OPEN/HELLO/GET_STATUS/SET_PI/SERVO_CONTROL/重复包/非法包都不能续期旧运动目标。目标过期后即使主循环先于下一次TIM4收到新命令，也不能悄悄复活已过期会话。

### 上行不变时如何取得时间

Python直接利用原ch19：固件表达式为`float32(float32(tick) * float32(0.001))`。客户端对这条单调映射二分反查产生该值的最早/最晚tick，包含0.001f常数误差和两次舍入，取**最早tick+TTL**作为deadline，绝不从PC时间向前外推。因此通讯排队只会缩短可用期，不会给旧目标延寿。

同一遥测seq重发不更新新鲜度；样本过旧、时间区间宽度>50ms或预算不足20ms时拒发。预算考虑样本到达后的monotonic时间和实际132B/164B串行传输时间。uptime倒退（重启或HAL tick回绕）清主机会话，禁止自动恢复运动。高uptime时float精度会变粗，客户端主动拒发是有意的保护。

### 保留的边界

上行按要求保留JustFloat，没有CRC：状态、ACK和时间字段仍没有端到端完整性校验。此版本只增强下行，不能称整条双向链路均具备完整校验。session在RAM且由主机生成；没有板端boot nonce/持久启动代数，不能承诺跨重启的严格防重放。模拟中一整段旧OPEN/RUN/目标若在相同uptime窗口重放仍可能通过，必须明确这个边界。CLI启动清本机TX/RX缓冲，重连生成新session并要求显式RUN；这不是认证，也不是跨复位防重放证明。

## 遥测通道（从 0 开始）

| 通道 | 含义 | 单位/约定 |
|---|---|---|
| 0 / 1 | A / B 实际轮速 | rpm |
| 2 / 3 | A / B 目标轮速 | rpm；位置模式为外环产生的速度目标，直接PWM模式下为0，不是PWM值 |
| 4 / 5 / 6 | ax / ay / az | g，含重力 |
| 7 / 8 / 9 | gx / gy / gz | °/s |
| 10 | 互补滤波 pitch | °，沿用原项目轴向定义 |
| 11 | IMU roll | °，加速度反算值，未做互补滤波 |
| 12 | IMU yaw_gyro | °，陀螺积分 |
| 13 / 14 | 惯导 x / y | m，仅实验值 |
| 15 / 16 | 惯导 vx / vy | m/s，仅实验值 |
| 17 / 18 | 惯导航向 / 角速度 | ° / °/s |
| 19 | 开机时间 | s，float32，长时间运行精度降低；HAL毫秒计数约49.7天回绕 |
| 20 | 电机控制使能 | 0 / 1，适用于速度、PWM和位置模式 |
| 21 | 当前串口最近 ACK sequence | 启动时 -1 |
| 22 | 当前串口最近 ACK command | 启动时 0 |
| 23 | 当前串口最近 ACK status | -1 尚无应答；0 成功；1 未知命令；2 未使能；3 参数错误；4 会话无效；5 过期/过远；6 旧序号/冲突；7 控制权忙 |
| 24 | 接收错误/丢弃综合计数 | 混合了非法帧、解析时丢弃的字节和接收故障；不是严格坏帧数 |
| 25 | RX 环形缓冲丢弃字节 | 计数 |
| 26 | TX 忙或发送失败时跳过的遥测帧 | 计数 |
| 27 | 此帧来自哪个口 | 0=USART2 调试；1=USART3 鲁班猫 |
| 28 / 29 | 魔数 / 上行布局版本 | 3030 / 2 |
| 30 | 遥测序号 | 0..65535 回绕；忙时可跳号 |
| 31 | flags 位集合 | bit0=非有限值被替换；bit1=超时/控制异常锁止；bit2=直接PWM模式；bit3=位置模式；bit4=位置任务完成；bit5=IMU初始化/最近读取失败（v2） |

计数上传最多为 16777215，保持 float32 整数精确性。IMU 读取失败时现有驱动保留旧数据；flags bit0 只代表数值异常，不代表 IMU 新鲜度或 I2C 正常。v2新增bit5标记IMU初始化或最近一次读取失败；没有独立传感器采样时间戳。

输出定向：同一个命令处理函数接收来源端口；各端口分别锁存 ACK，并在自己的 40 通道帧中发送。USART2 的命令不会覆盖 USART3 的 ACK，反之亦然；两口看到的轮速和使能等底盘状态是共享的。此设计保持 VOFA 固定曲线数，不会穿插短 ACK 帧导致通道错位。

## 电机与图形界面

当前MG370霍尔版、32:1、65mm轮径；速度rpm语义不变，2026-09-27已取消±100业务限幅（仅接收有限float32）。PWM仍为0～1000千分比，900=90%，90=9%。参见[电机说明](mg370_motor_control.md)、[桌面GUI](host_gui.md)。

## 上位机用法

Windows用python，Ubuntu22.04用python3；依赖Python3.10+和pyserial。示例COM7、/dev/ttyUSB0应替换为实际端口。

```powershell
python tools\c03d_host.py ports
python tools\c03d_host.py --port COM7 --baud 921600 hello
python tools\c03d_host.py --port COM7 --baud 921600 --period 0.02 --duration 5 speed 20 -20
python tools\c03d_host.py --port COM7 --baud 921600 --period 0.01 --duration 5 pwm 500.5 250.25
python tools\c03d_host.py --port COM7 --baud 921600 pi 3 0.5
python tools\c03d_host.py --port COM7 --baud 921600 stop
python tools\c03d_host.py --port COM8 --baud 115200 stream
```

速度/PWM CLI自动OPEN/RUN，以周期目标流发送，退出/异常尽力STOP。period支持0.005..0.1秒，不代表Windows/Linux普通用户态调度有实时保证。打印限制到5Hz，避免每包打印。

```python
import serial
from c03d_host import C30DClient
# Windows: COM7；Ubuntu: /dev/ttyUSB0
with serial.Serial("COM7", 921600, timeout=0, write_timeout=0.1) as ser:
    client = C30DClient(ser)
    try:
        client.arm()
        # 调用方定时调度，持续读取反馈；每次写入会处理已到达遥测。
        client.send_pwm(500.5, 250.25)  # 返回序号，不等待ACK
        # set_pwm(500.5, 250.25)则同步等待ACK，适合单次调试。
    finally:
        client.stop_best_effort()
```

实际持续控制需调用方循环刷新，示例只说明API，不启动后台线程。一个串口由一个调用线程拥有。

## VOFA与旧工具

VOFA继续选择JustFloat观察原32路数据。固定HEX只适合HELLO/GET_STATUS/STOP；运动命令每次要更新session、seq、deadline和CRC，旧28B模板已停用。推荐USART2连接VOFA观察、USART3由Python/鲁班猫控制。不能承诺现有VOFA滑块自动重算CRC；本轮没有交付动态滑块桥接器。

详见[当前VOFA手册](vofa_debug_commands.md)、[交互讲解](protocol_demo.html)、[验证记录](validation.md)。

位置任务仍需周期刷新deadline；ACK不是完成通知，完成读取flags bit3/bit4。旧Python客户端仅接受flags0..7，位置模式必须更新客户端；上行当前为40通道164字节；前32路位置保留。

新增通道：32/33舵机1/2量化目标角度（°），34/35脉宽（μs），36/37最大角度（180°），38/39最后动作类型（0角度、1抬起、2降落、3归中）。ACK不表示机械到位。

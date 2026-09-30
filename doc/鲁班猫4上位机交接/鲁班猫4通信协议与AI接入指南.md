# C03D → 鲁班猫4：通信协议与 AI 开发交接

更新：2026-09-30。以当前仓库 `APP/protocol.c/.h`、`tools/c03d_host.py` 为实现依据。本说明覆盖全部 **13 条已实现命令**。下行仍是紧凑二进制 **v2**，上行升级到 **JustFloat v3 / 48 通道**；上下行版本不是同一个概念。

给队友 AI 的任务入口：先读本文，复用 `tools/c03d_host.py` 和 `tools/c03d_kinematics.py`；参考 `tools/lubancat_example.py` 组织单线程串口工作循环。不要在 ROS 回调里各自打开串口、重复 RUN 或自动重启已失效任务。无需运行网页即可调用全部控制功能。

## 1. 硬件、坐标与控制架构

| 项目 | 当前约定 |
|---|---|
| MCU | STM32F407VET6，C30D-V2.2 |
| 主机口 | USART3，PD8=TX、PD9=RX，921600 / 8N1，无流控 |
| 调试口 | USART2，PA2=TX、PA3=RX，115200 / 8N1 |
| 连接 | 共地、TX接RX；板端UART为3.3V逻辑，不是RS232电平 |
| 电机 | MG370 霍尔13 PPR、32减速比；当前TI1双边沿832计数/输出轴转 |
| 左右映射 | A=左轮=MOTORA；协议B=右轮=实物MOTORD（不是MOTORB） |
| 轮径/轮距 | 0.065m / 0.175m |
| 正方向 | 两轮正rpm表示前进；从上向下看左转/逆时针yaw为正 |
| IMU安装 | 车头沿传感器−Y，传感器Z向下；yaw角速度使用−gz |
| 舵机 | 1=摄像头PB15/TIM12_CH2；2=套圈PB14/TIM12_CH1；DS3115 180° |
| 蜂鸣器 | BUZ=PA8，高电平响；原理图H2的PA8与ON跳线需接通 |

当前有四个互斥的车轮模式：速度、直接PWM、双轮距离、原地航向转角。模式切换清PI历史。航向与距离各作为速度环的外环，**不需要把距离→航向→速度串成三个环**：

```text
距离任务 → 各轮距离误差 → 各轮目标rpm ┐
                                     ├→ 两轮速度PI → PWM/AT8236 → 电机
航向任务 → 最短角误差+角速度阻尼 → ±rpm ┘
```

航向命令只执行原地转向，不同时前进、不做距离行驶中的自动保向。上层可顺序安排距离→STOP→航向→STOP；如要连续轨迹，鲁班猫直接发送车体v/omega换算出的双轮速度。不存在另一个独立角速度闭环。

## 2. 线上帧格式

```text
A5 5A | version:u8 | cmd:u8 | len:u8 | flags:u8 | seq:u16 | payload[len] | crc:u16
```

所有多字节字段 **小端**；浮点数为IEEE754 float32。`version=2`，`flags=0`，`len<=64`，整帧10+len字节。偏移：SOF 0..1、version 2、cmd 3、len 4、flags 5、seq 6..7、payload从8开始、CRC在最后2字节。UART/DMA分块不是帧边界，必须按字节流缓存、解帧。

CRC-16/CCITT-FALSE：poly=0x1021、init=0xFFFF、refin/refout=false、xorout=0。覆盖 **version到payload末尾**，不含A5 5A及CRC本身，结果低字节先发。Python `binascii.crc_hqx(frame_body,0xffff)`。标准测试 `123456789 → 0x29B1`。解析器候选帧50ms超时、CRC失败逐字节重同步。

以下 `E` 指 `session:u32 + valid_until:u32`，共8字节；二者payload偏移分别0和4。`valid_until`是板端HAL_GetTick的绝对毫秒时间，不是TTL数值，更不是PC时间。

| ID | 名称 | E之后的payload（无E会注明） | payload/全帧B | 语义 |
|---:|---|---|---:|---|
|1|HELLO|无E、空|0/10|通信探测，不续电机期限|
|2|SET_SPEED|a:f32、b:f32|16/26|双轮rpm，有限float32，无业务幅度限制|
|3|STOP|无E、空|0/10|任一串口无条件停车并撤销会话|
|4|RUN|无其他字段|8/18|使能，初始零目标；不隐含任何运动|
|5|GET_STATUS|无E、空|0/10|状态请求，ACK在周期遥测返回|
|6|SET_PI|kp:f32、ki:f32|16/26|两轮相同速度PI参数，分别0..100，RAM|
|7|SET_PWM|a:f32、b:f32|16/26|双轮正向PWM千分比0..1000；900=90%，90=9%|
|8|OPEN_SESSION|无其他字段|8/18|领取单一控制权，不使能电机|
|9|SET_DISTANCE|task:u32、a_m:f32、b_m:f32、max_rpm:f32|24/34|相对双轮距离，需RUN|
|10|SERVO_CONTROL|id:u8、action:u8、angle_deg:f32|14/24|舵机控制，不需要RUN|
|11|SET_HEADING|task:u32、angle_deg:f32、max_rpm:f32、relative:u32|24/34|航向转角，需RUN及有效yaw|
|12|HEADING_GAINS|kp:f32、kd:f32|16/26|航向PD参数，RAM；kp∈(0,20]、kd∈[0,5]|
|13|BUZZER|duration_ms:u32|12/22|0立即关闭，1..10000ms定时鸣叫，不需要RUN|

E后首字段偏移为payload的8；float两参数偏移8和12；距离task/距离A/距离B/限速偏移8/12/16/20；航向task/角度/限速/relative偏移8/12/16/20；舵机id/action/角度偏移8/9/10（不要添加结构体对齐填充）。

### 距离任务

每轮距离[-20,20]m，正前进、负倒车、0表示该轮保持零输出。**当前固件速度上限参数(0,300]rpm**；此前PC界面已取消输入幅度限制，但大于300仍会被板端拒绝，不能把界面能输入等同于板端接受。到位依据每轮误差≤3mm、实际转速≤5rpm持续100ms；这是编码器坐标判据，不保证地面实测精度。最长30s。当前没有上传累计里程和位置剩余误差。

### 航向任务（新增）

- `relative=1`：相对第一次接受任务时的yaw转过angle；`relative=0`：目标为开机零点坐标中的绝对yaw。绝对不等于磁北/地图朝向。
- angle∈[-180,180]°。统一最短路径，恰好180°统一右转；如要完整360°，拆成几个任务。
- max_rpm∈(0,100]。仅航向模式此限制：当前陀螺仪量程±250°/s，100rpm原地转向约223°/s，保留测量余量。
- 默认Kp=2.0/s、Kd=0.15。`ω_deg/s=Kp*wrap(target-yaw)-Kd*yaw_rate`；右轮rpm=`ω*π/180*0.175*30/(π*0.065)`，左轮取反，并限幅至max_rpm。
- 角误差≤1°、yaw角速度≤3°/s、两轮实际速度≤5rpm，持续200ms才锁存到位。到位后零输出，不做驻车角度保持；任务最长30s。
- yaw快照超过50ms或无效会拒绝命令/停止正在进行的转向。IMU成功采样间隔>50ms、gz非有限或达到245°/s时，锁存航向参考丢失，ch45=65535；需要重启重新建立零点。本轮没有远程清除此故障命令。仅恢复I²C通信不足以弥补丢失的旋转。
- 50ms与1°分别是软件数据时效、到位阈值，**不是实际角度精度承诺**。默认参数未实车整定。倒置轴向只修正yaw用的gz；原pitch/roll与实验惯导xy还未整体重构。减速带倾斜、轮胎打滑、gyro偏置都会影响yaw，未来需标定/完整姿态补偿或视觉观测。

### task编号与续期（距离/航向相同）

task为非零u32，在本次RUN内同类型任务递增；首次接受记录原点/航向。每20ms用**新seq、新deadline、相同task与完全相同参数**刷新。相同task但参数改变、旧task、切换其他模式后复用旧task均拒绝。已到位任务重发不会重启。切换任务请STOP后重新arm，或在同模式使用更大的task。主机必须先收到首次cmd9/11的匹配成功ACK，才能用到位位判断该任务完成。

### 舵机与蜂鸣器

舵机action：0指定angle；1抬起；2降落；3归中。action≠0时angle必须传0。角度0..180°，脉宽500..2500μs。预设与初始角度在 `BSP/duoji.h`，当前抬/降均90°等待实测；当前摄像头延迟宏160ms（保留现有值）。反馈角度是量化后的目标，不是有角度传感器的实际位置。

蜂鸣器使用非阻塞主循环20ms调度，定时关闭可能比请求晚一个调度周期及主循环延迟；不是精密波形发生器。相同seq完全相同重传不重新计时；新seq相同duration视为新鸣叫、重新计时。状态反馈是软件驱动GPIO状态，不检测硬件是否发声。

STOP、会话到期不会改变舵机保持目标，也不取消已开始的蜂鸣器定时。明确关蜂鸣器请发cmd13 duration=0；最久10s自行结束。舵机、蜂鸣器、参数写入均不使能车轮，也不续车轮期限。

## 3. 会话、时效、ACK与异常处理

1. 两口协议相同、共用一份控制所有权；ACK各返回来源口。调试口可以旁观，不能用新OPEN抢夺鲁班猫的运动会话；任一口STOP都能停车。
2. 流程：收到新鲜遥测→HELLO→OPEN_SESSION（随机非零u32）→RUN→周期目标→STOP。纯舵机/蜂鸣器/参数：OPEN→命令→STOP，无需RUN。
3. 所有E的deadline要求 `0 < int32(deadline-now) <= 400ms`。SDK默认TTL250ms。运动每5ms检查deadline和500ms本地命令看门狗，先到者停止；任务超时、owner RX故障等也撤销会话。新包不能复活已过期运动。
4. 会话内seq按u16半范围比较，新旧差1..32767为新。完全相同seq+帧只重复报告接受，不执行也不续期；相同seq不同内容/旧seq拒绝。重复RUN不作为心跳。HELLO、GET_STATUS、辅助命令、非法包均不续运动期限。
5. 一个串口只保留最近ACK，可能被下一命令覆盖；下行高频流不保证每帧都有独立ACK。同步 `set_*`/`request`等待匹配seq+cmd；周期 `send_*`返回seq，不等待ACK。对关键辅助动作，保持车轮周期发送的同时检查ACK/目标回读；必要时先停机再用同步接口。
6. ACK成功仅表示指令已接受，不表示电机到位、舵机到位或蜂鸣硬件确实响。状态码：0成功，1命令未知，2未使能，3参数错误，4会话无效，5期限过期/过远，6序号或任务冲突，7控制权忙，8航向传感器不可用；-1尚无ACK。
7. 超时或错误应结束当前任务、STOP、提示上层决策；不要在异常处理循环里不断RUN。主机重连/板端重启后显式创建新任务；不自动恢复之前的运动。一个线程独占C30DClient，ROS回调只更新该线程的待发送目标。

### 时钟不要自行猜

ch19是`float32(float32(HAL_GetTick())*float32(0.001))`。SDK `uptime_tick_bounds` 反查可能的最早/最晚板端tick，选最早tick+TTL，计入遥测年龄及实际帧串行时间；**不按PC时间向前外推旧遥测**。重复采样seq不刷新新鲜度；范围宽度>50ms/剩余预算不足20ms拒发，uptime倒退（重启或49.7天HAL回绕）撤销主机会话。长期开机时float32时间精度降低，主机可能主动拒绝控制。

不要绕过SDK直接把250写进deadline，也不要缓存一条运动HEX循环发送。

## 4. JustFloat v3上行（48个float32）

`48×float32小端 + 00 00 80 7F`，共196B。名义周期20ms，两口各50Hz。无文本、无长度头、无CRC，尾标+通道数+magic/version/范围校验帮助重同步；使用SDK StreamDecoder按流解析。新SDK兼容32路v1/40路v2，旧SDK须升级后才能接受v3。

| ch | 名称 | 单位/说明 |
|---|---|---|
|0,1|speed_a,b|实际rpm，A左/B右|
|2,3|target_a,b|目标rpm；距离/航向时为外环输出；PWM时为0|
|4..6|accel_x,y,z|g，传感器原坐标含重力|
|7..9|gyro_x,y,z|°/s，原坐标；车体yaw rate取反gz|
|10,11|pitch,roll|°，沿用原定义，不作为角度环输入|
|12|yaw_gyro|°，名称保留，当前是gyro+轮程互补yaw|
|13,14|nav_x,y|m，实验值，不作为ROS定位真值|
|15,16|nav_vx,vy|m/s，实验值|
|17,18|nav_yaw,yaw_rate|°和°/s；ch17与ch12来自同一融合yaw|
|19|uptime_s|float32板端时间|
|20|armed|0/1电机使能|
|21,22,23|ack_seq,cmd,status|本串口最近ACK；启动-1/0/-1|
|24|rx_errors|非法帧/解析丢弃/接收故障综合计数，不是严格坏帧数|
|25|rx_dropped|环形缓冲丢弃字节|
|26|tx_skipped|忙/发送失败跳过遥测次数|
|27|port|0=USART2，1=USART3|
|28,29,30|magic,version,sample_seq|3030、3、0..65535递增回绕|
|31|flags|见下表，按整数位操作|
|32,33|servo1,2_target|°，目标角度，非实测轴角|
|34,35|servo1,2_pulse|μs，目标脉宽|
|36,37|servo1,2_max|当前均180°|
|38,39|servo1,2_action|0/1/2/3|
|40|heading_target_deg|[-180,180)目标航向，空闲0|
|41|heading_error_deg|最短角误差，空闲0|
|42|heading_state|0空闲/1执行/2已到位|
|43|heading_task_low16|只上传任务号低16位，不能还原完整u32|
|44|buzzer_on|0/1驱动输出状态|
|45|yaw_age_ms|快照年龄ms，65535表示无效/年龄饱和|
|46,47|heading_kp,kd|参数回读，默认2.0/0.15|

| flags掩码 | 含义 |
|---:|---|
|1|某遥测非有限值已替换0，不要当有效测量|
|2|电机超时/故障锁止|
|4|直接PWM模式|
|8|距离模式|
|16|距离任务到位（结合8使用）|
|32|IMU最近初始化/读取失败；不等同于航向参考完整性|
|64|航向模式|
|128|航向任务到位（结合64使用）|

航向有效必须同时检查整帧新鲜、flags无1/32、ch45≤50；仅看到flags32为0不能保证yaw可用于闭环。STOP会清任务状态；上层看到到位后应先保存结果再STOP。任务号low16只供观察，不能代替首次接受ACK的确认。

吞吐：196×50=9800B/s。8N1下USART2能力11520B/s，占85.1%；USART3能力92160B/s，占10.6%。串口全双工，上下行分开计，仍需关注无线桥接延迟、DMA重装窗口和TX跳帧。921600适合鲁班猫控制，建议目标刷新50Hz；固件速度控制始终200Hz本地执行。

**可靠性界限**：下行有CRC、序号、deadline、失联停止；上行JustFloat没有CRC，ACK/角度可能被线路错误损坏后仍落在合法范围。因此不是双向完整校验协议，也不是身份认证。session保存在RAM，无boot nonce，不能承诺跨复位严格防重放。不要把本协议说成工业功能安全协议。

## 5. Python SDK调用清单

安装：Python3.10+，`python -m pip install pyserial`。Windows用COM19；Ubuntu22.04用实际枚举到的`/dev/ttyUSB*`、`ttyACM*`或板载UART（不要猜设备号）。Linux串口权限由本机设备组/规则决定。串口必须由一个进程占用。

| 能力 | SDK调用 |
|---|---|
|监视|`client.poll()`→Telemetry；`packet.as_dict()`字段映射，`packet.values`原数组|
|握手/状态|`request(HELLO)`、`request(GET_STATUS)`|
|会话/使能|`open_session()`、`arm()`（无session时内部OPEN，随后RUN）|
|停车|`stop()`等待ACK；`stop_best_effort()`异常退出时尽力发送，不等ACK|
|轮速rpm|`set_speed(a,b)`首次确认；`send_speed(a,b)`周期发送|
|轮速m/s|`set_speed_mps(a,b)` / `send_speed_mps(a,b)`|
|ROS车体速度|`send_twist(linear_mps,angular_rad_s,track_width_m=.175,a_is_left=True)`|
|正向PWM|`set_pwm(a,b)` / `send_pwm(a,b)`，千分比|
|速度PI|`open_session(); request(SET_PI,kp,ki); stop()`；Ki是5ms一次的离散积分系数|
|距离|`set_distance(task,a_m,b_m,max_rpm)`，周期`send_distance(...)`；`packet.position_done`|
|航向|`set_heading(task,angle,max_rpm=40,relative=True)`，周期`send_heading(...)`；`packet.heading_done`|
|航向PD|`set_heading_gains(kp,kd)`停车调参，自动临时会话|
|停车舵机|`set_servo(id,action=0,angle_deg=90)`，等待ACK，自动临时会话，不RUN|
|运动中舵机|`send_servo(id,action=0,angle_deg=90)`，已有会话，不等ACK、不续车轮期限|
|停车蜂鸣|`set_buzzer(duration_ms=500)`；`set_buzzer(0)`关，自动临时会话|
|运动中蜂鸣|`send_buzzer(500)` / `send_buzzer(0)`，已有会话，不等ACK|

运动中禁止用同步舵机/蜂鸣方法阻塞周期发送；使用send方法，并继续每20ms下发车轮目标。低层raw构帧 `build_command()` 只负责字节/参数校验，不管理session；一般不要自行重写状态机。

换算：`m/s=rpm×π×0.065/60`；`left=v−ω×0.175/2`、`right=v+ω×0.175/2`。ROS角速度是rad/s，航向命令角度是度。LED、地图坐标目标、远程yaw归零、磁北校准、升降舵机实测角度反馈均**未实现**，不能虚构相应命令。

### 可运行示例

以下在本交接文件夹根目录运行（完整工程根目录也适用），不带`--port`只用离线模拟器：

```powershell
python tools/lubancat_example.py
python tools/lubancat_example.py --action heading --a 90 --seconds 10
python tools/lubancat_example.py --action distance --a 0.2 --b 0.2 --seconds 10
python tools/lubancat_example.py --action heading-gains --a 2 --b 0.15
python tools/lubancat_example.py --action buzzer --ms 500
python tools/lubancat_example.py --action servo --servo-id 1 --a 90
```

实际连接示例（只监视，不运动）：

```powershell
python tools/lubancat_example.py --port COM19 --baud 115200
```

Ubuntu示例：`python3 tools/lubancat_example.py --port /dev/ttyUSB0 --baud 921600`。在这些命令上显式加`--action speed --a 40 --b 40`才会执行运动；距离/航向默认主机最长5秒，可用`--seconds 10`等调整到≤30秒。示例使用finally停车和关闭串口；未到位超时抛异常，不自动重试。

### 离线组帧黄金向量

```text
HELLO seq1:
A5 5A 02 01 00 00 01 00 30 1C
STOP seq2:
A5 5A 02 03 00 00 02 00 E0 0D
HEADING seq7 session42 deadline1000 task3 angle90 max40 relative1:
A5 5A 02 0B 18 00 07 00 2A 00 00 00 E8 03 00 00 03 00 00 00 00 00 B4 42 00 00 20 42 01 00 00 00 4E ED
BUZZER seq8 session42 deadline1000 duration500:
A5 5A 02 0D 0C 00 08 00 2A 00 00 00 E8 03 00 00 F4 01 00 00 A1 BC
```

后两条仅用于验证字节布局与CRC，固定session/deadline不能当实车调试命令直接反复发送。VOFA+可选择JustFloat观察48通道，控制仍用二进制下行，不发送字符串或JustFloat控制帧。

## 6. 本轮交付与验证边界

以下固件路径位于完整工程中，不包含在独立交接包：新增 `BSP/heading_loop.c/.h`；控制状态由 `BSP/motor_control.c` 统一仲裁，主循环发布yaw，TIM4只用快照，不在中断读I²C。沿用Cube配置，无新增引脚或定时器。蜂鸣器在 `APP/buzzer.c/.h`。

完整工程的网页主入口仍为无参数点击运行 `启动上位机.py`（网页未包含在此独立交接包中）；网页增加角度任务、实际/目标航向曲线、角误差、传感器年龄、Kp/Kd读写、蜂鸣器定时/关闭。Qt旧入口可显示48通道，但完整新增控制面板在网页入口。

原生C测试、Python协议/SDK/模拟器、网页浏览器自动化及Cube Debug构建分别验证不同层次；不把模拟器收敛当成实车转角精度。此次没有车，没有烧录、串口实测或电机动作。上车后优先核对A左D右与编码器正负、小角度左右转向、±180°边界、断联停止，再整定参数和测试减速带。实际精度、打滑、倾斜补偿仍需实测闭环验证。

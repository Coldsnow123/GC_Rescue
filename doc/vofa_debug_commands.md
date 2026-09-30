# VOFA+调试手册：二进制v2下行 / JustFloat上行

> 2026-09-30：新增航向角度环、蜂鸣器和网页控制。当前上行48通道JustFloat v3（ch29=3），下行二进制v2；完整13条命令及鲁班猫SDK见[鲁班猫4通信协议与AI接入指南](鲁班猫4上位机交接/鲁班猫4通信协议与AI接入指南.md)。

更新时间：2026-09-23。旧版28字节命令和PWM滑块HEX模板已停止适用，历史版本保存在Git标签`backup/justfloat-v1-20260923`。所有当前指令的参数、返回值和时效见[协议文档](protocol.md)。

## 推荐连接

USART2调试口：115200、8N1、JustFloat，观察48路曲线。USART3：921600、8N1，由电脑Python或鲁班猫控制。两口共享控制代码，只有一个运动所有者，另一口可查询和STOP。一个物理串口不能同时被Python和VOFA占用。

## 可以直接配置的VOFA按钮

发送方式必须为HEX原始字节，不追加CR/LF。以下按钮无session和有效期需求，可重复发送。STOP对当前运动所有者生效，即使来自另一个串口。

### HELLO（seq=1）

```text
A5 5A 02 01 00 00 01 00 30 1C
```

### GET_STATUS（seq=1）

```text
A5 5A 02 05 00 00 01 00 36 95
```

### STOP（seq=1）

```text
A5 5A 02 03 00 00 01 00 B3 58
```

## 全部当前指令

|ID|名称|操作入口|
|---:|---|---|
|1|HELLO|上述固定HEX或CLI hello|
|2|SET_SPEED|CLI speed A B；A/B轮rpm，-100..100|
|3|STOP|上述固定HEX或CLI stop|
|4|RUN|Python client.arm()；自动先开会话|
|5|GET_STATUS|上述固定HEX或CLI status|
|6|SET_PI|CLI pi kp ki；各0..100，仅RAM|
|7|SET_PWM|CLI pwm A B；float 0..1000，500.5=50.05%|
|8|OPEN_SESSION|client.open_session()；通常由arm自动处理|

命令4、8的payload为session和板端deadline，命令2、6、7再带两个float32，且都有CRC。固定的旧RUN/PWM十六进制不能用于v2；不能拿离线示例的deadline重复操控。

## 连续调试示例

```powershell
python tools\c03d_host.py --port COM7 --baud 921600 --duration 5 --period 0.02 speed 20 20
python tools\c03d_host.py --port COM7 --baud 921600 --duration 5 --period 0.01 pwm 500.5 250.25
python tools\c03d_host.py --port COM7 --baud 921600 pi 3 0.5
python tools\c03d_host.py --port COM7 --baud 921600 stop
```

CLI负责会话、递增序号、读取板端时间、生成deadline与CRC，退出时STOP。直接PWM仍只有原正向通道，两轮仍为10kHz；速度环支持反向。方向与带载需实物确认。

## ACK与错误

上行ch21=sequence、ch22=command、ch23=status，仅显示该口最近一次命令结果：0成功；1未知命令；2未使能；3参数错误；4会话错误/已撤销；5过期或未来过远；6旧seq或同seq内容冲突；7控制权忙/重复RUN。坏CRC等帧头层错误不产生ACK，而累计ch24丢弃统计。

ch20=使能，ch31 bit1=超时锁止、bit2=PWM模式。ch0/1实际轮速；ch2/3仅速度模式目标，PWM模式为0。完整32通道表保持在[protocol.md](protocol.md)。

## 动态滑块限制

保留JustFloat上行意味着波形不受下行迁移影响；但动态运动命令新增session/序号/有效期/CRC，VOFA现有静态替换模板不能自动完成整个会话。可以使用支持该协议的专门桥接/插件后再绑定滑块，本轮尚未实现桥接，不将其说成开箱即用。当前可靠用法是VOFA观察、Python/鲁班猫下发。

## 排错

- 无曲线：检查串口/波特率/JustFloat以及固件是否已烧录。
- 老HEX无响应：v1下行已停止支持，使用当前工具。
- status4：重新显式OPEN/RUN，不能只续发旧目标。
- status5：检查遥测是否新鲜、发送队列和调度；不得任意加长有效期掩盖延迟。
- status6：同一会话序号必须前进，同seq改变参数会拒绝。
- status7：另一口持有控制权；先明确STOP，再开新会话，不能抢占活动控制。
- 客户端报告uptime过粗：当前上行float时间分辨率已不足，拒发是预期保护。

软件测试不等于VOFA实物联调；本轮没有生成VOFA配置文件或连接硬件。


## 2026-09-27 位置任务扩展
新增命令9 SET_DISTANCE（34字节，含task_id、两轮相对距离和max_rpm），需要会话/序号/有效期动态生成，不使用固定循环Hex按钮。上行仍为32通道，flags新增bit3位置模式、bit4到位；细节见[position_control.md](position_control.md)。此前8条基础指令保持，速度目标已取消±100rpm业务限制。

## 新增命令11～13及48通道

VOFA仍选JustFloat上行解析器，最新通道ch40目标yaw、41角误差、42任务状态、43任务号低16位、44蜂鸣状态、45yaw年龄、46/47 Kp/Kd；ch12为实际融合yaw。任务接收/错误看ch21～23，完成看flags64+128或ch42=2。

航向11、参数12、蜂鸣13都需要动态session/deadline和CRC；不要做固定运动HEX按钮。用Python/网页控制、VOFA调试口观察；原静态HELLO/GET_STATUS/STOP依旧可用。全部命令字段和可执行组帧向量见[完整协议](鲁班猫4上位机交接/鲁班猫4通信协议与AI接入指南.md)。

# 串口协议入口：二进制 v2 下行 / JustFloat v3 上行

更新：2026-09-30。**完整且当前有效的协议、全部13条命令、48通道表、鲁班猫SDK用法和黄金向量，统一维护在 [鲁班猫4通信协议与AI接入指南](鲁班猫4通信协议与AI接入指南.md)**。请将该文件连同 `tools/c03d_host.py`、`tools/c03d_kinematics.py`、`tools/lubancat_example.py` 交给队友。

## 本版变化

- 下行帧格式保持v2：`A5 5A | version=2 | cmd | len | flags=0 | seq:u16 | payload | CRC16:u16`，多字节小端。
- 新增cmd11原地航向任务、cmd12航向PD调参、cmd13非阻塞蜂鸣器；已有cmd1..10字段和含义保留。
- 上行保持JustFloat，扩为48个float32+尾标，共196B、50Hz；ch29=3，前40字段保留，追加目标航向、误差、到位状态、任务号低16位、蜂鸣状态、yaw年龄、Kp/Kd。
- 新上位机接受32/40/48通道；旧上位机应升级，否则无法接受v3。VOFA+仍选择JustFloat，读取48路。
- USART2 PA2/PA3 115200调试；USART3 PD8/PD9 921600鲁班猫。两口共用控制权，来源口返回ACK。

## 使用原则

1. 读取遥测→HELLO→OPEN_SESSION→RUN→每20ms发送新seq、新deadline的目标→STOP。
2. 舵机/蜂鸣器/参数无需RUN；这些命令不会续电机有效期。停止后舵机继续保持，已启动蜂鸣器到自身期限关闭，立即静音用cmd13 duration=0。
3. SET_DISTANCE/SET_HEADING使用固定task与固定参数周期续期，不重新记录起点。完成先确认匹配任务的接受ACK，再读取完成标志。
4. deadline是板端HAL毫秒绝对时间，必须在未来400ms内；SDK默认TTL250ms。不要硬编码运动HEX循环发送，也不要在通信异常后自动RUN。
5. 下行CRC保护数据；上行JustFloat仍无CRC，不能宣称整条链路具有完整性保证。yaw以开机为零点，并非地图绝对方位。

主机SDK只依赖标准库和实际串口使用的pyserial。无参数运行 `tools/lubancat_example.py` 仅离线监看；无参数运行根目录 `启动上位机.py` 打开完整网页调试界面。

历史：JustFloat下行留档为Git标签 `backup/justfloat-v1-20260923`；此前40通道v2文档可在Git历史查看。本文替代旧版通道表，避免队友继续按40通道固定长度解帧。

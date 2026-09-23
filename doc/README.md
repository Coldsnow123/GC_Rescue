# C30D 智能救援底盘调试工程

工程位于 `D:\桌面\gongchuang\tiaoshi\demo`，基于平衡车仓库提交 `8013643`、分支 `speed-only-c03d`。保留 TIM2/TIM3 编码器、TIM4 每 5 ms 速度 PI、TIM9/10/11 电机驱动；ICM20948 与惯导接口用于数据观察。当前是底盘调试工程，自主救援任务、视觉、避障与一键比赛启动尚未实现。

## 从这里开始

- [VOFA+调试指令手册：全部7条指令、19组Hex、PWM滑块与排错](vofa_debug_commands.md)
- [交互式协议讲解：组帧、接收、定向 ACK 和超时](protocol_demo.html)
- [JustFloat 协议、通道表、VOFA+ 操作和 Python 示例](protocol.md)
- [CubeCMake 构建和构建分析器修复](build_environment.md)
- [构建分析器自动跟随当前工作区：使用、原理与恢复](build_analyzer.md)
- [惯性导航误差分析](inertial_nav.md)
- [智能救援规则与未实现范围](rescue_requirements.md)
- [硬件资源](硬件资源表.md)
- [本轮验证记录](validation.md)

项目说明 Markdown 统一保存在本 `doc` 文件夹。`交接文档.md` 是原平衡车历史资料；以当前代码和上述文档为准。供应商库自带文档保留在供应商目录。

## 双串口

| 端口 | 引脚 | 波特率（8N1） | 用途 |
|---|---|---:|---|
| USART2 | PA2 TX / PA3 RX | 115200 | 原调试串口，VOFA+ 或电脑 Python |
| USART3 | PD8 TX / PD9 RX | 921600 | 鲁班猫 4 RK3588S 上下位机链路 |

两口使用相同的 JustFloat 编解码，接收使用 DMA + 空闲事件。遥测发往两口，命令确认只在来源口的遥测通道中返回。两口都能控制，当前没有控制权仲裁，因此同一时刻只让一个客户端下发控制，另一个只观察。

C30D-V2.2 原理图中的 USART3 接独立 CH9102F/USB-C，可由鲁班猫 USB 主机连接该 USB-C 串口。直接接 UART TTL 时必须核对 3.3 V、电平与板上连接，TX/RX 交叉、共地，并避免与已有桥接芯片争用。

## 构建入口

继续使用 STM32Cube 插件自带的 `cube-cmake`。VS Code 使用 `STM32（链接cubemx）` 配置，打开工程根目录的 `C30D-rescue.code-workspace`。用户已将实际目录改名为 `D:\桌面\gongchuang`，当前不是目录联接，工作区使用相对目录 `.`。源码和构建产物都保存在该 D 盘工程中。

```powershell
& 'D:\桌面\gongchuang\tiaoshi\demo\tools\build.ps1' -Preset Debug
& 'D:\桌面\gongchuang\tiaoshi\demo\tools\build.ps1' -Preset Release
```

产物统一为 `build\Debug\c03d-rescue-demo.elf/.map/.hex/.bin`（Release 同理）。链接时自动生成同名 MAP，VS Code 构建也会生成 HEX/BIN。已安装分析器自动发现补丁：执行一次 `Developer: Reload Window` 后，分析目标随当前活动工程及预设变化。使用与升级限制见 [build_analyzer.md](build_analyzer.md)。

## 上位机快速使用

在工程根目录的新终端执行。`COM7` 为示例，替换成设备实际端口：

```powershell
python -m pip install pyserial
python tools\c03d_host.py ports
python tools\c03d_host.py --port COM7 --baud 921600 hello
python tools\c03d_host.py --port COM7 --baud 921600 stream
# 两轮悬空核对方向后，运行 5 秒并停止
python tools\c03d_host.py --port COM7 --baud 921600 --duration 5 speed 20 20
# 原 USART2 调试口
python tools\c03d_host.py --port COM8 --baud 115200 stream
# 无需串口，生成 VOFA 的 Hex 发送内容
python tools\c03d_host.py --hex stop
```

Ubuntu 22.04 使用 `python3`、`tools/c03d_host.py` 和 `/dev/ttyUSB0` 等实际设备名。代码兼容 Python 3.10+，串口依赖 pyserial；本轮在 Windows 完成测试，未在 Ubuntu 实机或 C30D 硬件上联调。

上电默认未使能；先RUN，再周期SET_SPEED或SET_PWM。Python的`speed`/`pwm`会自动RUN、每100 ms刷新目标，结束发送STOP。直接PWM为0.0～1000.0浮点千分比，两轮PWM当前配置10kHz。500 ms未收到有效运动目标刷新会锁止，必须重新RUN。JustFloat本身没有CRC，适合当前波形观察与调试；有限值、命令范围和超时检查不能检出所有位错误。

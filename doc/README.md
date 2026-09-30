# C30D 智能救援底盘调试工程

> 2026-09-30：新增航向角度环、蜂鸣器和网页控制。当前上行48通道JustFloat v3（ch29=3），下行二进制v2；完整13条命令及鲁班猫SDK见[鲁班猫4通信协议与AI接入指南](鲁班猫4上位机交接/鲁班猫4通信协议与AI接入指南.md)。

工程位于 `D:\桌面\gongchuang\tiaoshi\demo`，基于平衡车仓库提交 `8013643`、分支 `speed-only-c03d`。当前使用 TIM2/TIM5 编码器、TIM4 每 5 ms 速度 PI、TIM1/10/11 电机驱动；逻辑 A 轮接 MOTORA，逻辑 B 轮接 MOTORD；ICM20948 与惯导接口用于数据观察。当前是底盘调试工程，自主救援任务、视觉、避障与一键比赛启动尚未实现。

当前电机已换为MG370霍尔13PPR、32:1，轮径65mm；细节和PI调试步骤见下方说明。

## 从这里开始

- [鲁班猫4完整通信协议、13条命令、航向环与调用示例](鲁班猫4上位机交接/鲁班猫4通信协议与AI接入指南.md)
- [m/s与ROS速度换算、独立距离环、任务协议和调用示例](position_control.md)
- [AT8236驱动异常实测：反馈方向、快慢衰减、修复结果](at8236_motor_debug.md)
- [MG370电机适配与简化速度环阅读指南](mg370_motor_control.md)
- [图形化上位机：安装、连接、控制、曲线和CSV](host_gui.md)
- [VOFA+调试指令手册：基础调试指令、固定查询/STOP按钮、动态控制边界与排错](vofa_debug_commands.md)
- [历史交互式讲解：通道布局请以当前协议为准](protocol_demo.html)
- [二进制v2下行 / JustFloat上行、通道表和Python示例](protocol.md)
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

两口使用相同的二进制v2下行解析（CRC16、会话、序号、deadline）；上行保留原32通道JustFloat。仅一个口拥有运动控制权，ACK仍在来源口遥测中返回；任一口STOP都可锁止。

C30D-V2.2 原理图中的 USART3 接独立 CH9102F/USB-C，可由鲁班猫 USB 主机连接该 USB-C 串口。直接接 UART TTL 时必须核对 3.3 V、电平与板上连接，TX/RX 交叉、共地，并避免与已有桥接芯片争用。

## 构建入口

继续使用 STM32Cube 插件自带的 `cube-cmake`。VS Code 使用 `STM32（链接cubemx）` 配置，打开工程根目录的 `C30D-rescue.code-workspace`。用户已将实际目录改名为 `D:\桌面\gongchuang`，当前不是目录联接，工作区使用相对目录 `.`。源码和构建产物都保存在该 D 盘工程中。

```powershell
& 'D:\桌面\gongchuang\tiaoshi\demo\tools\build.ps1' -Preset Debug
& 'D:\桌面\gongchuang\tiaoshi\demo\tools\build.ps1' -Preset Release
```

产物统一为 `build\Debug\c03d-rescue-demo.elf/.map/.hex/.bin`（Release 同理）。链接时自动生成同名 MAP，VS Code 构建也会生成 HEX/BIN。已安装分析器自动发现补丁：执行一次 `Developer: Reload Window` 后，分析目标随当前活动工程及预设变化。使用与升级限制见 [build_analyzer.md](build_analyzer.md)。

## 上位机快速使用

**推荐直接运行根目录 `启动上位机.py`，无需参数，自动打开 C03D Studio 网页界面。** 串口选择、速度/PWM、PI、曲线和CSV记录都在页面内完成；无设备时点击“离线体验”。详见[网页上位机使用说明](host_gui.md)。

以下为需要脚本调用时的原CLI用法：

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

上电默认未使能；Python自动HELLO/OPEN_SESSION/RUN，再周期发送目标，退出STOP。PWM为float0..1000、两轮10kHz；速度目标为两轮rpm。默认250ms目标deadline与500ms后备命令超时由TIM4检查。旧28B JustFloat下行和旧VOFA动态模板已失效，上行曲线不变。详见协议文档的时效精度、Normal DMA、无校验上行和跨重启限制。

## Git留档与GitHub

修改前快照：`35aa39f`；标签`backup/justfloat-v1-20260923`；开发分支`feat/compact-downlink-v2`。GitGraph报错并非仓库未初始化，而是当前HOME指向Cadence目录，未读取原用户配置。已沿用C:\Users\15K\.gitconfig中的原身份，并通过用户变量GIT_CONFIG_GLOBAL显式指向它；未改Cadence的HOME。当前仓库也写入同一local身份，VS Code重启前仍能提交。其他新终端/工程须重启VS Code以继承变量。

GitHub现有账户登录已验证；远程仓库和推送以本轮最终交付记录为准，不在项目内保存认证凭据。

MOTOR B → D 接口迁移、引脚和 PWM 电平说明：[motor_d_migration.md](motor_d_migration.md)。

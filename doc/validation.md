# JustFloat 验证记录

日期：2026-09-22；trace_id=c03d-justfloat-20260922。使用本工程真实 `APP/protocol.c`、`APP/justfloat.c`、`BSP/speed_pi.c` 做原生逻辑测试；HAL、编码器、电机和传感器由 `tests/stubs` 与测试桩替代。中断调度、DMA、电气接线和实际电机行为不在该测试覆盖范围内。

## 自动化与构建结果

| 检查 | 结果 | 证据 |
|---|---|---|
| ARM Debug，CubeCMake | 通过 | `build/logs/Debug-*.log`、ELF/MAP/HEX/BIN |
| ARM Release，CubeCMake | 通过 | `build/logs/Release-*.log`、ELF/MAP/HEX/BIN |
| 插件 ELF reader | 退出码 0，30 段、890 符号 | `build/logs/Debug-analyzer-elf.json` |
| 固件逻辑测试 | 通过 | `tests/test_firmware.c`，`build/logs/native-tests.log` |
| Python 7 项测试 | 全部通过 | `tests/test_host.py`，`build/logs/host-tests.log` |

固件逻辑覆盖：未 RUN 拒绝速度；定向 ACK；参数越界；无参数命令保留字段；非法序号/魔数；未知命令；STOP 后下一个 PI tick 仍停止；500 ms 超时在不调用协议主循环时锁止；HAL tick 回绕；环形缓冲溢出恢复；UART 接收错误重置；TX 忙后 ACK 可在后续帧看到；异常传感器值置零并标记。

Python 覆盖：官方帧格式参考向量、300 帧随机分片和前导杂字节、丢字节/插字节/坏尾/Inf 后恢复、NaN/Inf/参数和序号拒绝、序号回绕与 ACK 对应、板端拒绝、ACK 超时不重发、无初始遥测仍发送 STOP。

复现（工程根目录，Python 3.10+）：

```powershell
python -m unittest discover -s tests -p test_host.py -v
# PC 原生 gcc；不是 arm-none-eabi-gcc，不用于 STM32 构建
$env:TEMP='C:\Temp\c03d-build'
$env:TMP=$env:TEMP
gcc -std=c11 -Wall -Wextra -Werror -Itests/stubs -IAPP -IBSP tests/test_firmware.c APP/protocol.c APP/justfloat.c BSP/speed_pi.c -lm -o build/tests/test_firmware.exe
& '.\build\tests\test_firmware.exe'
```

## 尚需实物验证

- USART2/USART3 各接对应端口，确认引脚、电平和 115200/921600 实际稳定性；连续观察至少 5 分钟，记录通道 24/25/26 和遥测序号。JustFloat 无 CRC，不能用“CRC 错帧为零”作为验收。
- 两轮悬空：确认 A/B 顺序、正负方向、rpm 换算和 STOP 后 PWM 不再输出；断开速度刷新测量实际停车时延。500 ms 是软件锁止阈值，机械惯性不保证轮子在 500 ms 内完全停稳。
- 双口同时收遥测、单口控制，验证 ACK 定向与调度时延；连续高速下行测试 normal DMA 重装窗口是否丢字节。
- VOFA+ 界面及控制组件操作、Ubuntu 22.04 实机串口、USB 驱动延迟均未实测。
- IMU 安装方向、静置偏置、重力扣除、越障振动、惯导漂移未标定；详见 `inertial_nav.md`。
- 智能救援自主任务、物理一键启动、控制权仲裁、完整执行层保护均未实现。

迁移前部分文件备份在工程上级 `analysis_tmp\pre-justfloat-20260922-125325.zip`。本工程导出目录没有 `.git`；原平衡车仓库本轮未提交或改写历史。


## 交互 HTML 与最终 D 盘构建入口

`tests/test_demo.cjs` 使用本机 Playwright 与 Edge 检查 doc/protocol_demo.html：Hex 参考向量、9+19 字节接收、ACK 仅更新来源口、RUN/STOP/500ms、20→21 bit 错误示范、通道筛选、越界提示均通过；1440px 桌面和 390px 手机宽度无横向溢出、无 JS 异常。截图在 build/tests/demo-*.png，日志在 build/logs/demo-tests.log。页面是离线教学模型。

按用户建议以 D:\桌面\gongchuang\tiaoshi\demo 为入口，cube-cmake 配置/完整构建成功。真实目录重命名受 Windows Access denied 阻止，暂保留 D 盘联接；源码实际未搬家。Debug/Release 重新用 -Fresh 配置生成，避免旧 C 盘缓存。当前工作区/脚本不依赖 C 盘工程入口。

## 2026-09-22 自动发现构建产物（当前状态优先）

trace_id=workspace-artifacts-20260922

用户已正式将实际目录改名为 D:\桌面\gongchuang，本次检查不是 Junction，旧联接状态仅是历史记录。工作区 folders.path 为相对路径 .，无需 C 盘工程入口。

已安装 Build Analyzer 1.4.0 本地补丁：从当前活动 CMake 工程/配置的 File API target artifacts 读取真实 ELF，解析显式 MAP，保留原分析器解析与监听机制；不再按目录名猜 demo.elf。构建仍使用插件 cube-cmake。

验证：13 项产物发现测试通过；直接加载已安装分析器选择函数，Debug→Release→Debug 选到真实 c03d-rescue-demo.elf/MAP；6 项安装/完整性/恢复测试通过。独立只读复核确认组合 -Wl 参数、源码子目录、实际双配置和安装 SHA256 一致。日志见 build\logs\artifact-discovery-tests.log、installed-analyzer-tests.log、analyzer-installer-tests.log。

当前仍需在 VS Code 执行一次 Developer: Reload Window。未直接验收重载后的 UI。官方扩展升级可能覆盖补丁，未知新版本需重新适配；使用与恢复详见 doc\build_analyzer.md。本目录无 .git，本轮未在其他仓库提交或推送。

## 2026-09-22 用户重新生成后的验收
trace_id=uart-cubemx-20260922；round=2；结果=配置与构建通过，实物未验证。
用户20:18生成的.ioc和源码已一致：USART3 PD8/PD9 921600、Stream1 Channel4；USART2 PA2/PA3 115200、Stream5 Channel4；两路Normal DMA绑定正确；4个IRQ=4/0，唯一入口；TIM4=5ms，TIM6单次HAL_IncTick；初始化与调度链完整。
[已完成] 用插件cube-cmake编译Debug/Release，退出码均0，本轮输出无warning/error。Flash分别40,696/25,828 B，静态RAM均5,872 B。ELF/MAP/HEX/BIN均存在，最终ELF强符号检查通过。本轮不修改固件源码、不再运行CubeMX、不修改用户.ioc、不烧录。
证据：build/logs/Debug-build.log、Release-build.log、uart-cubemx-structure-check.log、uart-cubemx-linked-symbols.log。配置说明已更新为当前状态：doc/cubemx_uart_setup.md。串口及电机实机验证仍未完成。

## 浮点PWM同步验收（2026-09-22，当前状态优先）
trace_id=dual-pwm-float-20260922；result=pass-software；hardware=未烧录/未测量。
用户已生成的TIM9/10/11为PSC=0、ARR=16799，168MHz定时器时钟对应两轮10kHz；SHA256前后对比确认本轮未改.ioc/Core/Src/tim.c。
[已完成] SET_PWM=7与SpeedPI_TrySetPwm(float,float)、Python set_pwm及CLI/HTML统一为有限float[0,1000]。小数完整传递到BSP，最终CCR才转整数；500.5/250.25对应CCR8408/4204，1000对应16800。直接PWM正向，速度闭环仍支持反向。
[已完成] 本地重编译真实控制/协议代码与真实bsp_motor驱动测试（gcc -std=c11 -Wall -Wextra -Werror），两套均PASS；主机11项测试PASS。覆盖小数/满量程/负数/NaN/Inf/越界、模式互斥、ACK定向、停止、500ms和计数回绕。独立只读复核运行同样两套原生产物及主机测试通过，无新增阻断缺陷。
[已完成] Edge/Playwright HTML测试PASS：小数Hex、分片、ACK、0/1000/越界、模式切换/超时/停止、桌面/手机无横向溢出、零JS异常；日志build/logs/pwm-float-demo-tests.log。
[已完成] 插件CubeCMake Debug/Release编译链接均退出0，本轮输出无warning/error。Debug Flash41508 B，Release Flash26384 B，静态RAM均5880 B；同名c03d-rescue-demo.elf/.map/.hex/.bin均已生成。当前产物为c03d-rescue-demo，不使用旧demo.elf。
证据：build/logs/Debug-build.log、Release-build.log、pwm-float-firmware-tests.log、pwm-float-motor-tests.log、pwm-float-demo-tests.log；协议及用法见doc/protocol.md，HTML见doc/protocol_demo.html。
未验证：实际串口/DMA时序、波形实测、带载电机、100%输出实测及停车时延。PWM预装载/机械惯性不由原生测试模拟。本导出目录没有.git，使用build/backups/pwm-float-20260922-211140保留改前文件；未在其他仓库提交或推送。


## 2026-09-26 MG370及GUI交付（当前结果优先）
trace_id=mg370-hall-20260926 / host-gui-20260924；result=pass-software；hardware=未烧录/未联调。
- 用户确认MG370霍尔13PPR、32:1、轮径65mm；当前TIM2/TIM3 TI1=x2，因此832CPR。新增motor_config.h集中参数，实际SMCR决定x2/x4；bsp_encoder有符号差分、20ms窗、计数饱和、65mm里程接口，ARR模数不兼容时拒绝初始化。
- speed_pi.c只保留增量PI公式（默认Kp2/Ki0.05每5ms，未整定）；motor_control.c保存控制状态、模式、原子目标和到期锁止。零rpm目标清PI并撤销驱动，不是主动驻车。编码器重新初始化先HAL Stop，测试替身模拟BUSY行为。
- 4套真实C原生测试PASS：编码器、PI/控制、电机驱动、102条协议命令；-Wall -Wextra -Werror。日志build/logs/mg370-native-tests.log，复现tests/run_native_tests.ps1。另只读Verifier独立跑4套、19项协议Python及真实HAL头ARM语法检查PASS；其ARR防呆建议已实现并加回归。
- Python 36项PASS（19协议、13后台、4Qt GUI）。覆盖CSV关闭失败仍释放串口、STOP优先、UI冻结/遥测丢失停车、关闭线程、配置及六页Qt渲染。日志build/logs/mg370-host-tests.log。独立GUI审查发现CSV清理异常，已用finally修复并加故障注入测试。
- HTML协议演示已更新二进制v2；与Python黄金帧一致，CRC翻转、deadline、参数范围、长度、32通道及390px移动布局测试PASS，零JS异常。日志build/logs/compact-demo-tests.log。
- 使用本机STM32Cube插件cube-cmake构建Debug/Release，均退出0，本次编译无warning/error。Debug Flash44888B，Release Flash28428B，静态RAM均6040B；同名ELF/MAP/HEX/BIN已生成。CMake仅增加CONFIGURE_DEPENDS发现新源文件，无外部CMake路径替换。
- git diff ec51fdf -- Core f407demo.ioc .vscode tools/build.ps1 cmake为空：未改用户CubeMX生成配置、外设参数、UART和构建入口。上行SendSnapshot与35aa39f基线逐字符相同，仍132B JustFloat。
- 修改前留档ec51fdf，标签backup/pre-mg370-20260926；原JustFloat下行基线35aa39f与backup/justfloat-v1-20260923保留。远端尚未指定，不推送其他仓库。
未验证：实际MG370线序/方向、电机电流与驱动热能力、带载PI响应、PWM波形、UART干扰与停车时延、Ubuntu/RK3588实机GUI。当前软件限速100rpm，不代表MG370能力；位置/转向/LED/蜂鸣器任务尚未实现。

## 2026-09-26 网页上位机（当前界面入口）

新增根目录“启动上位机.py”：无需参数，自动打开本机网页。离线体验仅标准库，实物连接只依赖pyserial。五页控制台、Canvas曲线、PI、CSV下载、JSON配置与32路诊断复用既有二进制v2/JustFloat后台。

新增操作完成序号和错误反馈；新增release_control撤销本工具会话及排队操作，只读监视释放不发送STOP。网页后台心跳租约600ms，操作权800ms；单页所有权、令牌/Host/Origin校验，本机环回地址监听。

测试：43项Python测试PASS（原36项及7项真实HTTP+模拟串口测试）。Edge端到端PASS：速度/PWM、修改/归零/STOP、CSV记录及下载、PI ACK、32通道及筛选、页面所有权、隐藏释放停车、无自动恢复、退出；无JS异常。对Canvas像素加有效数据绘图断言，避免只收到数据但不画线。1440px与390px响应式截图在build/tests/studio-*.png。

本轮只改上位机/文档/测试，未改固件、CubeMX、CMake或串口协议。未连接硬件；Ubuntu22.04/RK3588尚未实机验收。

## 2026-09-26 串口扫描完善

修复原input+datalist按已输入COM号过滤候选项造成“看不到其他端口”的交互问题。新增独立全部串口select和设备信息展开区，显示描述/硬件ID/序列号/来源；手动端口输入保留。页面可见时每3秒自动刷新，连接后仍可刷新，扫描失败保留上次结果；不自动切换连接。

新增c03d_ports.py：每次两轮采样、去重、自然排序；Windows组合pyserial、QueryDosDeviceW和HARDWARE/DEVICEMAP/SERIALCOMM，Linux使用pyserial。只做枚举，不打开设备探测。短缓存500ms合并并发请求，新扫描不积累历史拔出设备。

本机枚举实测8口：COM3/4/5/6/8/11/16/19，其中COM8为CH340、COM19为USB串行设备，其余为系统报告的蓝牙串口。未打开任何实物端口；枚举到蓝牙条目不代表远端蓝牙设备在线。

50项Python测试通过，包含6项扫描逻辑和HTTP枚举测试。Edge端到端验证候选列表不被输入过滤、选择回填、失败保留、自动热插拔列表更新、手工输入保留，以及原控制/CSV/PI/停车全流程。热插拔场景用HTTP测试数据模拟，未做实物插拔。页面关闭取消扫描请求的Windows ConnectionAbortedError已处理，重跑8项HTTP与浏览器流程通过。证据：build/logs/ports-*-tests.log，build/tests/studio-ports.png。

## 实机启动与COM19定位（2026-09-26）
trace_id=dap-startup-20260926；result=pass-live-telemetry；用户授权DAP/串口调试。

当前Debug ELF路径正确，但首次OpenOCD verify_image发现板内Flash与该ELF大量不一致，复位向量起即有差异。此证据只证明当时芯片内容不是当前文件，不能证明用户具体选择了哪个旧文件或哪一步下载操作失败。旧PC=0x0800375e，不用新ELF映射解释旧固件。

先通过DAP备份512KiB Flash到build/backups/dap-20260926/flash-before.bin，之后用program build/Debug/c03d-rescue-demo.elf verify reset exit烧录，返回Verified OK。未修改本轮用户新增LED/buzzer源码、CubeMX配置或电机目标。

烧录后PC=0x08005dde，用当前ELF解析为main.c:142主循环；GPIOE ODR bit8=0、GPIOA ODR bit8=1，对应当前LED/蜂鸣器开启输出。寄存器不等于光/声音实测，物理效果由用户观察。

COM19 115200只读采集2秒100帧32通道JustFloat，921600错误字节无有效帧；最终恢复115200再次采集1秒49帧并发送HELLO，ACK=[64873,1,0]，armed=false，port=0(USART2)，magic3030，flags0。IMU三轴加速度约[0.306,-0.055,0.945]g，确认这次启动已通过IMU_Init，未卡Error_Handler。未发送RUN/速度/PWM命令。DAP已恢复运行，串口已关闭释放。

ELF SHA256=57CBDBD645A059733B4A0407933003CF833300B4FAD29492C379D9F3A4E7F546。证据：build/logs/dap-initial-state.log、dap-flash-verify.log、dap-backup.log、dap-program-current.log、dap-after-program.log、dap-serial-confirm.log。


## AT8236实机修复（2026-09-27）
trace_id=at8236-mg370-20260927 | 当前ELF已烧录Verified OK；A唯一电机12V悬空。前快衰减30/50%=0、70%=-131.07、90%=-268.45rpm。改A反馈-1和AT8236慢衰减后，同档为96.27/165.69/234.01/302.34rpm，仍10kHz。20/50/80/-30rpm各4秒，末1秒均值20.16/50.04/79.98/-30.17rpm。四套native含102命令PASS，独立Verifier再编译PASS；用户要求后每次转动前SAPI语音播报。收尾STOP armed=false。详见at8236_motor_debug.md与build/logs/at8236-*。


## 取消速度目标业务限幅（2026-09-27）
trace_id=speed-limit-20260927：4套原生测试PASS，协议109命令；Python unittest discover共52项PASS；tests/test_web.cjs PASS，覆盖±100以外目标及配置导入、PWM动态百分比、原STOP/失联UI保护。截图build/tests/studio-pwm-percent.png经查看确认90=9%、900=90%。cube-cmake Debug构建PASS，Flash45320 B/RAM6040 B，无实物操作。

## 速度单位与位置环最终验收（2026-09-27）
trace_id=position-mps-20260927 | 最终零距离语义修复和界面布局修复后，5套原生C测试再次PASS（122条协议命令）；此前57项Python全套PASS，Qt5项和Web E2E在最终布局调整后再次PASS。独立审查补充task_id最大值/切模式取消/30秒计时跨uint32回绕/TTL停车，均PASS。
最终插件cube-cmake Debug构建通过：Flash48076 B / 静态RAM6088 B，目标build/Debug/c03d-rescue-demo.elf。本轮无编译警告；无需CubeMX外设改动。无实物串口、烧录或电机操作。截图build/tests/studio-desktop.png、studio-mobile.png、gui-overview.png均已查看；m/s显示位置和窄屏布局已复核。
详细API和位置环参数/界限见position_control.md，软件容差3mm不代表实物定位精度。


## 2026-09-27 位置环图形调试补齐

网页/Qt新增位置模式、距离和速度上限、状态卡；后台先等待cmd9接受ACK，再固定任务号续期，到位STOP并保留结果。运行期间禁止切换模式或应用新位置。离线位置模拟明确标注。62项Python测试、Edge网页端到端测试通过，含正负距离、零轮、续期不重置、到位停车、不重启、STOP/失联/超时/旧固件拒绝、Qt配置和桌面/390px布局。仅改上位机；无串口运动、无烧录、无固件更改。


## 2026-09-27 位置误差取证与上位机可读性

未找到用户最近实物位置测试的落盘证据，最新CSV及自动事件为模拟测试；等待目标/实测/状态/速度。保持65mm/832CPR及固件不变。ConsoleEngine提取校验、首次下发、位置任务创建、周期服务；新增独立异步JSONL事件留档，网页/Qt诊断显示路径或保存错误。事件记录目标、上限、模拟标记、起止原因、时间和遥测。65项Python及Edge端到端测试通过；git diff --check通过。无串口连接、无运动、无烧录。


## 2026-09-27 上位机位置速度上限

按用户要求取消上位机300 rpm业务上限，网页/Qt/配置导入/Python编码统一支持正有限float32；未新增宏。68项Python及Edge网页测试通过，包括600 rpm传输。默认60 rpm、任务速度限幅含义及保护不变。此次固件300 rpm校验未改，超出会被实物拒绝；无需烧录即可更新上位机，但不能宣称已解除实物限制。


## 宏清理完成（2026-09-27）

trace_id=macro-cleanup-20260927 | round=1..3完成 | 主代理Builder、macro_review只读Scout/Verifier。
APP/BSP参数宏从61个减少到44个（不含头文件保护），共17个删除或改为文件内常量，无新增宏；保留宏全部有行尾用途/单位说明。移除3项未使用铭牌宏、2项未使用PI别名、重复PWM标度、TTL别名、2项无效DLPF宏；位置环6项局部宏与惯导2项宏收敛。IMU旧DLPF说明改为指向真实0x19寄存器写入，驱动未改。

5组原生C测试通过，协议覆盖122条命令；STM32Cube插件cube-cmake Debug构建通过，无告警，Flash48096B、静态RAM6088B；独立审查通过，git diff --check通过。位置环增益/3mm容差/5rpm到位/100ms稳定/30s总超时、现有300rpm固件校验、65mm轮径/832CPR及PWM与失联保护均不变。不改Core/CubeMX配置，不烧录、不驱动电机。备份：build/backups/macro-cleanup-before-20260927-225340.zip。

## 2026-09-30 航向环、蜂鸣器与鲁班猫协议交接

trace_id=heading-buzzer-20260930。仅软件验证，无实物车辆；未访问真实串口、未烧录、未驱动电机或舵机。

- Cube插件工具链：`tools/build.ps1 -Preset Debug` 返回0，Flash 54,928B、静态RAM 6,808B。产物 `build/Debug/c03d-rescue-demo.elf`，未刷写。
- `tests/run_native_tests.ps1` 返回0：IMU、调度器yaw发布/连续性丢失/245dps饱和/非有限、惯导、防回绕舵机、距离、编码器、速度PI、航向PD、AT8236、真实C协议路径。固件业务断言回放154条命令；CRC标准向量/位翻转/分片噪声/帧超时均通过。
- 航向控制测试含最短角跨界、左右方向、相对目标首次锁定、同任务续期、完成锁存、旧任务拒绝、模式切换、yaw陈旧停车、HAL tick绕回、30s任务超时及简化惯性模型收敛。
- `E:\Anaconda\python.exe -X utf8 -m unittest discover -s tests -p 'test_*.py'`：80项通过。包含32/40/48混合流、黄金向量、新命令范围、旧固件拒绝、辅助设置不RUN、角度任务+舵机/蜂鸣器共存、GUI/HTTP/事件日志/串口枚举回归。
- `node tests/test_web.cjs`：真实浏览器→本地HTTP→DemoSerial→二进制命令→遥测→UI链路通过；新增角度任务到位、蜂鸣器开关、参数ACK，原速度/PWM/距离/舵机/CSV/移动端/操作权测试继续通过，无JavaScript异常。
- `node tests/test_waveform.cjs`：游标、差值、缩放/平移、量程、单位、PNG、无效样本、移动端通过。航向波形额外跳过无效yaw和空闲目标，±180°跨界断线。
- `tools/lubancat_example.py --action heading --a 12 --seconds 5` 离线转向完成并STOP；`--action buzzer --ms 100` 离线ACK成功、不RUN。
- 截图（构建目录，不入Git）：`build/tests/studio-heading.png`、`studio-desktop.png`、`studio-mobile.png`等；已查看航向页面截图。
- 独立只读Verifier问题已修正：RUN清掉有效yaw、48通道新增字段遗漏、gyro量程限制、长间隔恢复后的参考有效性、Qt通道列表越界。主代理执行所有修改和最终测试。

未验证：真实转角误差、参数整定、减速带倾斜/振动影响、轮胎打滑、无线桥接串口压力、50ms/30s保护在真实中断负载下的时间误差。上行保持JustFloat无CRC，模拟器只验证流程，不替代真实C协议/电机测试。

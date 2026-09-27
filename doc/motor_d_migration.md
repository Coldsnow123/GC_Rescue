# MOTOR D 接口迁移与 PWM 电平说明

2026-09-27，trace_id=motor-d-20260927。

逻辑 A 轮仍接 MOTORA，逻辑 B 轮改接 MOTORD。上位机的 B 轮字段、串口协议、PWM 千分比接口不变。本轮已完成源码迁移、软件测试和 Debug 构建，未烧录、未启动电机。

## 当前映射

| 功能 | 外设与引脚 | 说明 |
|---|---|---|
| B 轮正方向通道 | TIM1_CH4 / PE14 | D 驱动 U12 的 IN1 |
| B 轮反方向通道 | TIM1_CH3 / PE13 | D 驱动 U12 的 IN2 |
| B 轮编码器通道 1 | TIM5_CH1 / PA0 | MOTORD 插座第 3 脚 |
| B 轮编码器通道 2 | TIM5_CH2 / PA1 | MOTORD 插座第 4 脚 |

原 B 驱动 IN1 对应 TIM9_CH1，IN2 对应 TIM9_CH2。D 驱动的通道编号顺序相反，按 IN1/IN2 迁移，保持原 B 接口端子极性。不要机械替换为 CH1→CH3、CH2→CH4。

TIM1 PWM1、高有效、PSC=0、ARR=16799，APB2 定时器时钟 168 MHz，PWM 为 10 kHz。CH1/CH2 不使用。HAL_TIM_PWM_Start 会自动打开高级定时器 TIM1 的 MOE，无需额外手动设置或新增 NVIC。

TIM5 为 TI1 两倍频，PSC=0、ARR=0xFFFFFFFF，因此 MG370 霍尔 13 PPR、32:1 对应 832 计数/输出轴圈。轮径 65 mm 不变。TIM4 继续每 5 ms 调度速度环，20 ms 测速窗不变。

旧 PE5/PE6 保持用户 CubeMX 配置的复位状态；没有声称已主动输出低电平。AT8236 原厂手册第 2/4 页说明 IN1/IN2 内置典型 100 kΩ 下拉，因此驱动端有默认低电平偏置。

## IN1=1/0 与 PWM 的关系

IN1、IN2 是数字逻辑输入。1 表示逻辑高电平，在当前 STM32 板上约为 3.3 V；0 表示逻辑低电平，约为 0 V。数字 1 不是 1 V，也不是给电机输入 1 V。电机功率由 AT8236 的 OUT1/OUT2 输出，电源来自 12 V 电机供电。

PWM 是随时间在 1 和 0 之间切换的信号。30% 高电平 PWM 在每个 100 μs 周期内高 30 μs、低 70 μs；100% PWM 恒高，0% PWM 恒低。AT8236 根据两个输入当时的组合工作：

| IN1 | IN2 | 功能 |
|---|---|---|
| 0 | 0 | 高阻滑行，持续后进入休眠 |
| 1 | 0 | 一个方向驱动 |
| 0 | 1 | 另一个方向驱动 |
| 1 | 1 | 两个低侧功率管导通，刹车/续流 |

以 D 接口的正方向、30% 有效驱动为例：

- 快衰减：IN1 为 30% PWM，IN2 恒低，状态在驱动 10 和续流 00 之间切换。
- 当前慢衰减：IN1 恒高，IN2 为 70% PWM，状态在驱动 10 和续流 11 之间切换。IN2 低的 30% 时间才是驱动时间。

因此当前正向 duty=300 时，TIM1_CH4/IN1 的 CCR 为 16800（恒高），TIM1_CH3/IN2 的 CCR 为 11760（70% 高电平）。引脚始终保持定时器复用，不需要切换 GPIO 模式。

快慢衰减描述绕组电流在续流阶段的下降速度，不直接表示轮子转速下降快慢。慢衰减时绕组电流在电机和两个低侧管之间继续流动；持续保持 11 时，旋转的电机也可通过该回路形成动态制动。11 不是同一桥臂上下管直通。

零输出有单独分支：duty=0 或 STOP 时两通道 CCR 均为 0，输出 00 滑行。不是将上面的慢衰减公式直接用于零目标后持续刹车。

## 修改与验证

- BSP/bsp_motor.c：B 轮启动、正反向 PWM 和停止迁移至 TIM1 CH4/CH3。
- BSP/bsp_encoder.c：B 轮初始化、启动/停止、ARR 检查和采样全部迁移至 TIM5，保留低 16 位模差分。
- tests/stubs/tim.h、test_motor.c、test_encoder.c：替身支持四个通道与两路 32 位计数；验证 D 接口映射，CH1/2 不输出，双向和停止状态、计数回绕、错误 ARR。
- f407demo.ioc：清理 ProjectManager.functionlistsort 中遗留的 TIM9/TIM3，改为 TIM1/TIM5。用户生成的 tim.c/main.c 未被本轮手工改写。

tests/run_native_tests.ps1 四套测试通过，包含 102 条协议命令和原保护机制。独立 Verifier 另行编译运行四套测试全部通过。

tools/build.ps1 -Preset Debug 使用 STM32Cube 插件 cube-cmake 构建通过，本次无新增编译警告：Flash 45312 B，静态 RAM 6040 B。ELF 位于 `D:\桌面\gongchuang\tiaoshi\demo\build\Debug\c03d-rescue-demo.elf`。

本次 ELF SHA256：`BAA0F27D23BEFC292275D50169A6D218B32E136EBA5DA32B027F3F1A0319054C`。

修改前关键源文件与用户生成的配置已保存在 build/backups/motor-d-before-*.zip。此前 A 轮实测结果不能当作 D 接口的实机验证。B 轮方向常量仍为 +1；D 接口实际转向、反馈符号和负载表现尚未验证。

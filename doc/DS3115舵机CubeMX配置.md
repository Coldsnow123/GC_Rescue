> 2026-09-28更新：用户已完成下述CubeMX配置，两只均确认180°。驱动、协议及网页控制已实现，使用与测试见[舵机控制与串口协议](舵机控制与串口协议.md)。下文保留配置阶段记录。

# DS3115 双舵机 CubeMX 配置（代码接入前）

依据用户提供的 `DS3115 datasheet.pdf` 第 2 页：脉宽 500～2500 μs，中位 1500 μs，频率 50～330 Hz；同一手册涵盖 180° / 270°。第 1 页工作电压 4.8～6.8 V。两种角度版本尚待用户确认，不能仅凭型号把 500～2500 μs 一律解释为 0～180°。

## 引脚与通道

| 软件编号 | 用途 | 信号脚 | 定时器通道 |
|---|---|---|---|
| 1 | 摄像头俯仰 | PB15 | TIM12_CH2 |
| 2 | 套圈起降 | PB14 | TIM12_CH1 |

主板资源说明表将 PB14/PB15 分配给 TIM12 舵机接口。不要选择同引脚上 TIM1 的互补输出，当前 TIM1 CH3/CH4 在驱动 MOTORD，需要保留电机 10 kHz。

## CubeMX 操作

1. 打开工程现有 `f407demo.ioc`，在引脚图把 PB15 选为 `TIM12_CH2`，PB14 选为 `TIM12_CH1`。
2. `Timers → TIM12`：Channel 1、Channel 2 均选 `PWM Generation CH1/CH2`。采用内部时钟；若界面没有单独的 Internal Clock 下拉框，保留内部计数设置即可。
3. Counter Settings：Prescaler=`83`，Counter Mode=`Up`，Counter Period=`19999`，Clock Division=`DIV1`，Auto-reload preload=`Enable`。
4. 两路 PWM 设置均为 PWM mode 1，Pulse=`1500`，Polarity=`High`；若界面有 Output compare preload 项，启用。
5. GPIO 使用复用推挽、No pull。TIM12 无需 DMA，无需 NVIC 更新/比较中断，不要额外勾选与 TIM8 共用的 `TIM8 Break interrupt and TIM12 global interrupt`。
6. 保持当前电机、编码器、TIM4 控制周期、TIM6 时基、USART2/USART3 及其 DMA/IDLE 配置。保持原 STM32Cube for VS Code / CMake 工程生成方式，生成代码。

当前 .ioc：APB1 外设时钟 42 MHz，APB1 定时器时钟 84 MHz。

```text
计数频率 = 84 MHz / (83 + 1) = 1 MHz → 每格 1 μs
PWM频率 = 1 MHz / (19999 + 1) = 50 Hz → 周期 20 ms
中位脉宽 = CCR 1500 × 1 μs = 1500 μs
```

50 Hz 是舵机信号重复频率；角度由高电平持续时间决定，不是用电机的 0～1000 千分比接口控制。正常运行时 500/1500/2500 μs 分别占本周期的 2.5%/7.5%/12.5%。

## 生成后的代码工作

本轮先提交配置说明，尚未增加 `duoji.c/.h`、串口命令或舵机遥测。待 CubeMX 生成后核对 `htim12`、`MX_TIM12_Init()`、GPIO AF9 与两路初始化，再接入驱动和协议。

计划由 `duoji` 初始化将两路比较值置 1500，再启动 PWM。舵机 1 映射 CH2，舵机 2 映射 CH1；角度范围根据实际 180°/270° 型号设定。归中是发送中位目标，并不代表读取了真实轴角，普通三线 DS3115 没有轴角回传线；遥测应标明“目标角度/输出脉宽”。

供电须处于手册 4.8～6.8 V 范围，信号与控制板共地，不能接电机 12 V。上电归中会发生机构运动；首次接入前应确认机械行程允许中位。

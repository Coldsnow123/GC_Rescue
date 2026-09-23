# USART3 与 CubeMX 配置步骤

日期：2026-09-22；trace_id=uart-cubemx-20260922。

## 当前验收状态：配置和双配置编译已通过

用户于 2026-09-22 20:18 保存并生成了正式工程，本轮直接核对该版本，未再运行 CubeMX、未重写用户 .ioc 或生成源码。

- USART2：PA2/PA3，115200，DMA1 Stream5 Channel4。
- USART3：PD8/PD9，921600，DMA1 Stream1 Channel4。
- 两路 RX DMA 均为 Normal、Byte、Memory Increment、High、FIFO Disabled；hdmarx 已正确绑定。
- 两个 USART 和两个 DMA IRQ 均启用、优先级4/0；各IRQ入口唯一并调用正确 HAL handler。
- MX_DMA_Init 位于 UART 初始化之前；UartApp_Init 位于 UART 初始化之后；调度器每1ms调度 UartApp_Process。
- TIM4速度环周期仍为5ms；TIM6每次中断仅调用一次 HAL_IncTick，用户区重复IRQ和重复时基逻辑未再出现。
- 使用已安装 STM32Cube 插件的 cube-cmake 编译：Debug、Release均退出0，本轮编译输出无warning/error。
- 最终两份ELF中4个UART/DMA入口和HAL_TIM_PeriodElapsedCallback均为实际强符号T；ELF/MAP/HEX/BIN齐全。

Debug Flash=40,696 B，静态RAM=5,872 B；Release Flash=25,828 B，静态RAM=5,872 B。未烧录硬件，尚未验证实物IDLE/DMA触发、串口持续通信和电机响应。

证据：build/logs/Debug-build.log、Release-build.log、Debug-environment.txt、uart-cubemx-structure-check.log、uart-cubemx-linked-symbols.log。以下配置步骤保留供后续修改参考。

## 1. 打开正确工程

使用 D:\桌面\gongchuang\tiaoshi\demo\f407demo.ioc。当前还打开着旧内存配置的 CubeMX 窗口可以重新打开该文件；不要打开 build/tests 下的试验工程。

## 2. USART3

Connectivity → USART3：
- Mode：Asynchronous。
- TX/RX：双向。
- TX=PD8、RX=PD9；保持 I2C2 的 PB10/PB11 用途。
- Baud Rate=921600，Word Length=8 Bits，Parity=None，Stop Bits=1，Hardware Flow Control=None，Over Sampling=16。

这是本项目继续使用的设计配置；不是所有工程的通用固定值。

## 3. DMA Settings

USART3 → DMA Settings → Add：
- DMA Request：USART3_RX。
- Stream：DMA1 Stream1，Channel4。
- Direction：Peripheral to Memory。
- Mode：Normal。
- Priority：High。
- Peripheral Increment：Disabled；Memory Increment：Enabled。
- Peripheral/Data Width：Byte；Memory/Data Width：Byte。
- FIFO：Disabled。

保留 USART2_RX 的 DMA1 Stream5 Channel4；其余 DMA 参数同上。当前发送使用 HAL_UART_Transmit_IT，不要求添加 TX DMA。

不要仅把 Mode 改为 Circular：当前 uart_app.c 的接收回调每次从缓冲区起点取 size 个字节，再重启 DMA，属于 Normal 模式的处理方式。

## 4. NVIC

在串口的 NVIC Settings 或 System Core → NVIC 的 NVIC 表中启用下列四项。注意 IRQ 的抢占优先级与 DMA Settings 中的 High 是不同参数。

| 中断 | Enabled | Preemption Priority | Sub Priority |
|---|---|---:|---:|
| USART2 global interrupt | 勾选 | 4 | 0 |
| USART3 global interrupt | 勾选 | 4 | 0 |
| DMA1 Stream5 global interrupt | 勾选 | 4 | 0 |
| DMA1 Stream1 global interrupt | 勾选 | 4 | 0 |

保持 Priority Group=4；TIM4 优先级0、周期5ms；TIM6 用作1ms HAL时基，现有配置保持。

NVIC 的 Code generation 页面中，USART2/USART3 及两个 DMA IRQ 保留 Generate IRQ handler / Call HAL handler（如果当前版本显示这些列）。完整 IRQ 函数由 CubeMX 生成，不能在 USER CODE 区再定义一套。

使用 DMA 不代表可以关闭 USART global interrupt：本项目 IDLE 接收事件经 HAL_UART_IRQHandler 处理，中断发送也靠同一个 UART IRQ 推进。DMA Stream IRQ 处理 DMA 满缓冲与错误，不能替代 USART IRQ。依据工程内 Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_uart.c。

没有看到灰色复选框的实际页面，尚不能判断是已经被依赖锁定启用、查看了 Code generation 列，还是其他 UI 状态。先确认 USART3 处于 Asynchronous，并查看 System Core → NVIC 中 USART3 一行的 Enabled 状态；不要为躲编译错误而关闭它。

## 5. 生成代码

Project Manager → Code Generator：
- Keep User Code when re-generating：启用。
- Generate peripheral initialization as a pair of .c/.h files per peripheral：启用，保留当前 usart.c/dma.c 分文件结构。
- Project/Toolchain 使用当前 CMake 工程，工程输出保持本 demo 目录。

保存 .ioc，执行 Generate Code。

之后应生成：
- usart.c：huart3=921600、hdma_usart3_rx 初始化、DMA1_Stream1/Channel4、__HAL_LINKDMA、USART3 NVIC。
- dma.c：两个 RX DMA Stream 的 NVIC。
- stm32f4xx_it.c：USART2、USART3、DMA1_Stream5、DMA1_Stream1 各一个 IRQHandler，并分别调用对应 HAL handler。
- main.c：MX_DMA_Init 在两路 MX_USARTx_UART_Init 之前。

由代理在生成后复核上述项目，再使用插件 cube-cmake 编译 Debug/Release。未做硬件烧录或串口验证。

## 备份

本轮修改前的 Core/APP/BSP/cmake/.ioc 等已保存在 build/backups/uart-cubemx-20260922-184326。不要整体覆盖恢复此备份，否则会恢复此次发现的重复函数和重复计时。

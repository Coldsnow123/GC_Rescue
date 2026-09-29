# 任务：复现这份 STM32 VS Code 环境

请先阅读同目录 `README.md`、`observed-environment.json`、插件清单和 `snapshot` 中的配置。这是原电脑于2026-09-28采集的实物配置证据，不是通用教程。

目标是在我的电脑上配置等效的STM32 CMake开发环境，使用独立VS Code配置档 **STM32（链接cubemx）**，补全、诊断、构建分析器和Cube构建工具与样本保持一致。先检查当前系统和工程实际目录；若是Windows x64，使用提供的PowerShell脚本生成待审核配置。若不是Windows，不要套用Windows路径或声称已复现。

具体工作：

1. 检查VS Code、PowerShell、现有Profile、插件目录、Cube Bundle目录；备份将修改的用户/工程配置。不要复制样本的用户名、D盘桌面路径、E盘工具目录或旧CMake缓存。
2. 建立独立STM32配置档。以 `extensions-stm32.txt` 的 `id@version` 为核心安装清单；`extensions-profile-all.txt` 是原配置档全量清单，含可选AI、主题、远程开发工具。若某指定版本不可获得，记录差异，不静默替换成新版后说“一模一样”。无需复制原电脑账号、登录态、API密钥或Git身份。
3. 用ST插件的Bundle Manager安装清单指定的CMake、Ninja、GCC、GDB、st-arm-clangd。使用 `cube-cmake` 启动构建，不能替换成系统CMake或其他GCC。需要CubeMX生成工程时，原`.ioc`记录版本6.18.1、数据库DB.6.0.181；不要仅为测试环境重新生成并覆盖源码。
4. 运行 `生成本机配置.ps1 -ProjectRoot '<我的真实工程根目录>'`，必要时传入实际ExtensionsRoot、BundleRoot。脚本只生成配置，不自动修改工程。检查生成文件，然后合并到我的项目并用这个配置档打开workspace。保留我的其他设置，不整份覆盖用户settings.json。提供的项目配置用于同一C30D项目；其他芯片保留它自己的CMake/链接脚本/启动文件。
5. 补全使用ST的 `cube starm-clangd`，关闭微软IntelliSense；从真实Debug `compile_commands.json`取宏、包含路径、CPU和语言标准。不要同时开启多个C/C++语言服务，不复制样本中无插件承接的`clangd.*`遗留项。保留300ms建议延迟、代码内建议开启、注释/字符串建议关闭、Error Lens等说明中的设置。内联建议开关不等于安装了AI补全提供者。
6. 先Configure再Build，检查实际工具链版本、ELF/MAP同名、compile_commands、File API输出。只保留工程自己的构建目录，源码不搬C盘；可以使用ASCII临时目录避免工具临时路径问题。对旧缓存做备份后重新配置，不复用样本build目录。
7. 构建分析器包含自定义补丁。先核对 `snapshot/project/tools/build-analyzer/install.ps1` 和辅助模块，仅在原始1.4.0版本及签名校验通过时安装，并Reload Window。若版本不同，先检查新版行为；不要移除版本/哈希校验强装。验证当前工程真正的ELF/MAP而不是按文件夹名猜测。
8. 样本 `launch.json` 是待核实的旧配置，不能当作Windows ARM调试模板直接复制。它用了`gdb-multiarch`、绝对ELF路径和x86反汇编选项。根据我的实际探针，使用Arm GDB和对应OpenOCD/ST-LINK/J-Link调试入口重新配置；没有连接探针时只报告配置检查，不能声称烧录/断点已验证。此任务不自动烧录、不驱动电机。
9. 验收：列出最终Profile插件版本和差异；证明构建成功且用Cube GCC；打开C源文件确认补全、跳转和诊断；确认编译数据库路径；验证Build Analyzer；记录硬件调试的已验证/未验证边界。将结果写入项目doc目录。

执行shell只用PowerShell（Windows）。不要用大量无关插件或额外宏来解决配置问题；本任务不改电机控制业务代码。

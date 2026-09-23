# CubeCMake 与构建分析器

更新：2026-09-22。当前统一使用 **STM32Cube 插件自带 `cube-cmake`**。未另外安装 CMake，也不把系统上的其他 CMake 用作本工程启动器。

## 1. `spawn cube-cmake ENOENT` 的原因和修复

本机确有 CubeCMake。之前项目级 `cmake.environment.PATH` 覆盖了配置环境，却漏掉插件的 `cube-cmake.exe` 和它调用的 `cube.exe` 所在目录，导致 CMake Tools 找不到启动器。ENOENT 发生在执行 CMake 之前，与 C 源码或 MSVC `cl.exe` 无关。

已保留 `cmake.cmakePath = cube-cmake`，在工程 CMake/终端环境补齐两个插件启动器目录，并追加到用户 PATH。`tools/build.ps1` 同样直接调用插件的 cube-cmake；它从已安装的 STM32 插件目录寻找启动器，不会调用另一套系统 CMake。真实路径写入 `build\logs\Debug-environment.txt` 与 Release 对应文件，便于核对。

当前插件调用的配套 bundle 为 CMake 4.0.1、Ninja 1.13.1、ARM GCC 14.3.1，来自 `%LOCALAPPDATA%\stm32cube\bundles`。该目录就是 STM32Cube 插件管理的工具目录。STM32 工程使用 ARM GCC，不需要安装 Visual Studio cl.exe。Ninja 也使用该插件的 bundle，并通过工程 `CMAKE_MAKE_PROGRAM` 明确指定。

## 2. 当前工程位置：D 盘真实目录

用户已把“工创赛”实际改名为 `gongchuang`，本次检查 `D:\桌面\gongchuang` 的 LinkType/Target 为空，确认当前不是目录联接。当前工程是 `D:\桌面\gongchuang\tiaoshi\demo`，源码和产物都在这里。

打开该目录中的 `C30D-rescue.code-workspace`，其中 folders.path 使用相对路径 `.`，不再依赖 `C:\stm32-workspaces` 或先前的临时英文入口。`tools/build.ps1` 也从自己的工程目录确定源路径。

历史上对旧“工创赛”路径曾观测到插件配置进程退出 0xC0000409，并临时用联接作路径对照；这不是当前目录状态，也不能据此认定所有中文路径不可用。当前路径仍含“桌面”，已用同一 CubeCMake 完成 Debug/Release 构建。

重命名后如果遇到 CMakeCache 中源码/构建绝对路径失效，重新配置即可；本工程可执行 `tools\build.ps1 -Preset Debug -Fresh`（Release 同理）。请不要继续打开已经删除的临时入口工作区。

工具程序仍位于 ST 插件目录与 STM32Cube bundles；它们位于 C 盘不代表项目被搬到 C 盘。构建进程 TEMP/TMP 使用 `C:\Temp\c03d-build`，没有在本轮修改系统 TEMP。

## 3. 构建分析器自动发现产物

已复现分析器 1.4.0 的定位问题：当存在多个 CMake 目标时，它的某个分支根据项目/目录名猜 ELF，当前会选 `demo.elf`，实际固件为 `c03d-rescue-demo.elf`。目录中的旧文件会进一步干扰判断；改名或反复打开 workspace 不能解决这条定位逻辑。

已安装本机扩展补丁，改为读取活动 CMake 工程构建目录的 File API codemodel，按当前配置取得真实 ELF 和链接选项指定的 MAP。切换项目、预设和产物变化沿用分析器原来的刷新事件。配置的路径即使在首次链接前不存在，也会返回给文件监听器。

执行一次 **Developer: Reload Window** 以加载已安装代码。以后换工程正常 Configure/Build 即可；多文件夹工作区需选对活动工程。当前工程仍显式生成同目录同名 MAP；自定义 MAP 文件名也有解析测试。

详细原理、使用条件、安装/恢复命令、版本限制和测试记录见 [build_analyzer.md](build_analyzer.md)。该补丁已验证 Build Analyzer 1.4.0；扩展升级可能覆盖补丁，未知版本需要重新适配。真实 VS Code UI 重载后的显示尚未直接验收，文件选择测试不等于面板已经刷新。

## 4. 使用与结果

PowerShell 7，从任意目录执行：

```powershell
& 'D:\桌面\gongchuang\tiaoshi\demo\tools\build.ps1' -Preset Debug
& 'D:\桌面\gongchuang\tiaoshi\demo\tools\build.ps1' -Preset Release
```

在上述 D 盘 gongchuang 入口的、已加载工程环境的新终端中，也可以直接：

```powershell
cube-cmake --preset Debug
cube-cmake --build --preset Debug
```

| JustFloat 当前版本 | Flash：text+data | 静态 RAM：data+bss | 退出码 |
|---|---:|---:|---:|
| Debug | 40,572 B | 5,856 B | 0 |
| Release | 25,736 B | 5,864 B | 0 |

产物在 `build\Debug` 与 `build\Release`；环境、配置、构建和 size 日志在 `build\logs`。构建成功不等于上板验证通过。原生 PC gcc 只用于 `tests\test_firmware.c` 的逻辑测试，不参与 STM32 固件构建，不替换 CubeCMake。

插件升级后若启动器目录改变，`tools/build.ps1` 会重新发现；工程 settings 中固定的插件路径也需要同步。本轮为自动发现产物修改了 Build Analyzer 扩展入口并保留可恢复备份，未修改 CMake 启动器。

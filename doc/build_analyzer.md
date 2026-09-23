# 构建分析器：跟随当前工作区自动发现产物

更新：2026-09-22。适用范围：本机 VS Code 的 STM32Cube Build Analyzer **1.4.0**，由 STM32Cube/CMake Tools 管理的 CMake 工程。继续使用 STM32Cube 插件的 `cube-cmake`。

## 现在怎样使用

补丁已经安装到本机分析器扩展。首次使用执行一次 **Developer: Reload Window（开发人员：重新加载窗口）**，让扩展加载修改后的代码。

以后打开另一个 STM32 CMake 工程，选择其活动工程和 Debug/Release 预设，正常执行 **CMake: Configure** 和 **CMake: Build**。分析器从该工程本次配置的构建目录读取产物清单。无需复制本 demo 的文件名、改工程名或创建英文路径联接。

多文件夹工作区跟随 CMake Tools 的**活动工程**；同一工程存在多个可执行目标时，收集这些目标的 ELF。它不把整个磁盘上最近修改的 ELF 当成当前固件。

用户已将目录真正改名为 `D:\桌面\gongchuang`，本次检查该目录不是 Junction。工作区文件夹使用相对路径 `.`；当前源码、文档和产物都在 `D:\桌面\gongchuang\tiaoshi\demo`。

## 原先为何反复报“映射文件数据不可用”

已用本机扩展的原始代码复现：当工程包含多个 CMake 目标时，分析器某个分支以工程目录/项目名称拼接 ELF 路径。当前目录是 `demo`，实际可执行目标是 `c03d-rescue-demo`，原逻辑返回 `build\Debug\demo.elf`。旧的 `demo.elf/.map` 又留在构建目录中，单纯判断文件存在也不能确保选对。

新逻辑从 CMake File API 的 `codemodel` 中读取可执行目标的 `artifacts[].path`，返回 `build\Debug\c03d-rescue-demo.elf`。文件夹名、CMake 项目名、逻辑目标名、OUTPUT_NAME 不必相同。

## 自动定位的流程

1. 从 Cube 构建 API 取得当前活动工程、构建目录、构建配置。
2. 读取 `<build>\.cmake\api\v1\reply` 中最新的 `index-*.json`，严格跟随其 codemodel 和 target 引用。
3. 只接受当前配置下的 `EXECUTABLE` ELF 产物；忽略对象库、旧索引和目录里遗留的文件。
4. 从目标链接参数解析显式 `-Map` 选项；支持引号、空格、`-Wl,` 合并参数和 `-Xlinker` 写法。未指定时，使用同目录同名 MAP。
5. 同名 MAP 沿用原分析器 ELF 读取流程；显式异名 MAP 交给原分析器的 MAP 解析流程。MAP 本身仍须由链接器生成。
6. 沿用分析器的活动工程、配置、代码模型和产物文件变化监听。每次重新取得当前路径，不把上一个工程的路径缓存下来。

CMake File API 在配置/生成阶段提供构建系统与产物元数据。实现依据：CMake 4.0 官方手册 `https://cmake.org/cmake/help/v4.0/manual/cmake-file-api.7.html`，codemodel v2 与 target artifacts 章节。

首次链接前也返回已配置的预期路径，保留原分析器安装文件监听器的机会。构建目录迁移或源码路径不匹配时，返回空结果并提示重新配置，避免误选旧工程。

项目的 `cmake.sourceDirectory` 可以是工作区下的子目录。源码路径从 `CMakeCache.txt` 的 `CMAKE_HOME_DIRECTORY` 校验，不要求等于工作区根目录。

## 新工程需要满足什么条件

- 工程能成功配置和构建，并生成 ELF/MAP。
- 用 CMake Tools 配置，使构建目录生成 File API 回复。本项目的 `tools\build.ps1` 也会预先创建 codemodel 查询文件，兼容只用脚本构建的方式。
- 多配置生成器需要选择一个明确配置；多文件夹工作区需要选对活动工程。
- 外部工程只从当前 Cube 工程 API 报告的子工程中发现，不递归扫描无关目录。

如果新工程根本未输出 MAP，可在已有可执行目标上加链接选项，例如下列 CMake 代码中的 `my_firmware` 替换为它自己的目标名：

```cmake
target_link_options(my_firmware PRIVATE
    "-Wl,-Map=$<TARGET_FILE_DIR:my_firmware>/$<TARGET_FILE_BASE_NAME:my_firmware>.map"
)
```

这不是“自动生成 MAP”的补丁。配置失败、链接失败、缺 MAP、不是 ELF 目标、非 CMake/Keil 工程，不在自动发现能够修复的范围内。使用未配置的工程时保留扩展原有回退；已有 CMakeCache 但缺 File API 回复时要求重新 Configure，不猜文件名。

## 安装、升级与恢复

这是**本机扩展补丁**，不是 ST 官方已经提供的配置开关。作用于同一 VS Code 安装使用的多个工程；无需给每个工程再安装一次。新电脑、远程扩展宿主、其他 VS Code 扩展目录需单独安装和验证。

源码和安装入口在 `tools\build-analyzer`。安装脚本仅接受已核对结构的 1.4.0，保留原始文件和 SHA256；重新安装或恢复前检查原件、扩展入口与辅助模块是否被其他操作改动。

```powershell
# 重装当前已支持版本的补丁
& 'D:\桌面\gongchuang\tiaoshi\demo\tools\build-analyzer\install.ps1'
# 恢复官方原文件，然后重载 VS Code 窗口
& 'D:\桌面\gongchuang\tiaoshi\demo\tools\build-analyzer\install.ps1' -Restore
```

备份位置：`%LOCALAPPDATA%\C30DTools\BuildAnalyzer\stmicroelectronics.stm32cube-ide-build-analyzer-1.4.0`。其中 `patch.json` 记录版本、时间和哈希。安装脚本未改变 CMake 启动器、用户 PATH、固件逻辑或文件夹位置。

扩展升级/重新安装可能覆盖此补丁。对于未知新版本，脚本会停止并要求先核对新版代码；不会把旧版替换规则强套到新版。

## 验证结果与边界

- `tests\test_artifact_discovery.cjs`：13 项测试通过，涵盖实际输出名、遗留产物、多目标、多配置、自定义 MAP、跨工程切换、源码子目录、失效缓存和外部工程。
- `tests\test_installed_analyzer.cjs`：直接加载已安装扩展中的产物选择函数，复现原版选中 `demo.elf`；验证新选择器在 Debug → Release → Debug 均选中真实 `c03d-rescue-demo.elf`，对应 MAP 存在。活动工程 API 使用测试桩，未冒充真实 UI 测试。
- `tests\test_analyzer_installer.ps1`：6 项安装/恢复测试通过，检查首次安装、重复安装、外部修改保护、损坏备份保护、逐字节恢复及未知版本拒绝。测试只操作 `build\tests` 中的模拟安装目录。
- Debug/Release 已由插件 CubeCMake 构建成功，环境与构建日志见 `build\logs`。
- 对自动选中的 Debug/Release ELF 再次调用插件 `cube starm-readobj`，两者退出码均为 0、返回 JSON 可解析；对应 MAP 均含 Memory Configuration。原始输出保存于 `build\logs\Debug-artifact-reader.json` 和 `Release-artifact-reader.json`。这一步未直接调用 MAP 的完整 UI 解析器。
- 真实 VS Code 窗口重载后的面板显示尚未直接验收；不能把选择器测试等同于 UI 已刷新。

测试日志：`build\logs\artifact-discovery-tests.log`、`installed-analyzer-tests.log`、`analyzer-installer-tests.log`。

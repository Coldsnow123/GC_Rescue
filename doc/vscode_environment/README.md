# STM32 VS Code 环境复现包

采集日期：2026-09-28。原工程：`D:\桌面\gongchuang\tiaoshi\demo`。目标是让队友的Codex基于实测配置复现环境，而不是照抄另一台电脑的绝对路径。采集和生成包没有修改当前VS Code配置或固件，也没有安装插件。

## 给队友发什么

发送整个 `vscode_environment` 文件夹或同级 `vscode_environment.zip`，另行提供工程源码。让队友Codex从 [给队友Codex的任务.md](给队友Codex的任务.md) 开始。包内不含整个固件源码、工具二进制、插件安装包、账号或登录态。

| 文件 | 用途 |
|---|---|
| `给队友Codex的任务.md` | 可直接交给队友Codex执行的要求和验收标准 |
| `生成本机配置.ps1` | 按队友本机用户名和工具根目录生成待审核配置；不自动覆盖工程 |
| `extensions-stm32.txt` | 25项STM32开发相关插件，含版本 |
| `extensions-profile-all.txt` | 原STM32配置档完整41项插件清单，含主题、AI、SSH等可选项 |
| `extensions-manifest.json` | 插件版本及本机package.json中声明的依赖 |
| `observed-environment.json` | 已确认版本、编译参数、Profile和补丁哈希 |
| `bundles-inventory.json` | 本机所有Cube Bundle目录版本；多版本不代表同时使用 |
| `snapshot/profile-*.json` | STM32配置档的原始settings和快捷键快照 |
| `snapshot/default-settings-relevant.json` | 默认配置中与本任务相关的条目，仅供定位历史差异 |
| `snapshot/project` | 原工程VS Code、CMake、clangd、OpenOCD及构建/分析器脚本快照 |

## 确认使用的配置档

实际workspace关联的是 **STM32（链接cubemx）**，本机内部目录名 `-4bd8e789`。内部目录由VS Code生成，队友不需要也不应该强行使用同样的目录名。

- VS Code：**1.139.1 / x64**，提交号见manifest；本机安装在 `E:\Microsoft VS Code`。
- 当前工程workspace：`C30D-rescue.code-workspace`，里面的工程路径为 `.`。
- 配置档settings：`%APPDATA%\Code\User\profiles\-4bd8e789\settings.json`。
- 工程settings：`.vscode\settings.json`。
- 补全索引：工程根 `.clangd` → `build/Debug`。

以下两条命令结果不同。默认列表只有10项，STM32配置档列表有41项；不要导出错Profile：

```powershell
code --list-extensions --show-versions
code --profile 'STM32（链接cubemx）' --list-extensions --show-versions
```

Profile清单说明“安装/关联”，不保证每个插件正在运行。进程证据确认当前有ST `cube.exe`启动`starm-clangd.exe`。其他插件运行状态未逐一检查。

## 实际构建工具链

| 组件 | 本机版本 / 来源 |
|---|---|
| STM32 VS Code扩展包 | `stmicroelectronics.stm32-vscode-extension@3.10.0` |
| ST Core、Bundle Manager、Analyzer、Project Manager、调试子插件 | 1.4.0 |
| ST CMake构建插件 | 1.46.0，入口`cube-cmake.exe` |
| Microsoft CMake Tools | 1.24.42 |
| CMake Bundle | 4.0.1+st.3 |
| Ninja Bundle | 1.13.1+st.1 |
| GNU Tools for STM32 | 14.3.1+st.2 |
| GNU GDB for STM32 | 14.3.1+st.2（已安装，未在本轮连接探针验证） |
| ST clangd插件 | 1.0.6 |
| st-arm-clangd Bundle | 19.1.2+st.3 |
| CubeMX | `.ioc`记录6.18.1、DB.6.0.181；未核验当前可执行程序安装版本 |

Cube Bundle默认根目录：`%LOCALAPPDATA%\stm32cube\bundles`。插件默认根目录：`%USERPROFILE%\.vscode\extensions`。两者都允许在生成脚本中显式指定。

实际链路：VS Code/CMake Tools → ST的cube-cmake启动器 → Cube CMake + Ninja → Cube GCC。Debug编译数据库中确认的编译器是Bundle的14.3.1；参数包括`-mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard -std=gnu11 -O0 -g3`，芯片宏`STM32F407xx`、`USE_HAL_DRIVER`。

普通终端的`arm-none-eabi-gcc`先命中另一个`E:\DevEnv`安装，CMake Tools的kits里也有它与MSVC。它们不是本工程已验证构建所用工具。复制kits或让CMake自动选cl.exe会偏离这个环境。本工程使用`CMakePresets.json`的Debug/Release和Arm toolchain file。

`C:\Temp\c03d-build`只存工具临时文件；源码、ELF、MAP和compile_commands都在原项目目录。没有要求把项目搬到C盘，也不需要创建目录联接。

## 自动补全与诊断

本机实际运行命令为`cube starm-clangd`，带GCC/G++的query-driver通配路径。ST插件负责这个服务；`C_Cpp.intelliSenseEngine=disabled`，微软IntelliSense不提供C补全。

| 设置 | 配置事实及作用 |
|---|---|
| `stm32cube-ide-clangd.path` | 原配置为`cube`；生成模板使用探测到的cube.exe绝对路径，避免进程PATH缺失 |
| `stm32cube-ide-clangd.arguments` | `starm-clangd`及Arm编译器query-driver；用于获知目标系统头文件和编译器信息 |
| `stm32cube-ide-clangd.enableLinting` | true，启用ST插件诊断 |
| `.clangd` | `CompilationDatabase: build/Debug`，包含路径/宏来自真实编译命令 |
| `editor.quickSuggestions` | other=on、comments=off、strings=off |
| `editor.quickSuggestionsDelay` | 300 ms |
| `editor.inlineSuggest.enabled` | 工程为true，允许内联建议，但不等于已经配置AI服务 |
| `editor.renderValidationDecorations` | on，显示诊断装饰 |
| `errorLens.enabled` | Profile=false、工程=true；以当前工程资源设置为准 |
| `errorLens.enabledDiagnosticLevels` | Profile为error、info，故警告不会默认以内联Error Lens显示；不等于编译器不报warning |

ST clangd已安装版本的默认值：补全、hover启用；格式化默认关闭。不要为了“补全”额外打开另一套clangd服务。

快捷键：`Ctrl+Alt+Shift+W`切换Error Lens警告；`Ctrl+Alt+Shift+L`切换Error Lens。仅C/C++编辑器聚焦时生效。快照中保留原快捷键，队友应合并到新Profile而非覆盖全部快捷键。

有两处历史遗留项需要识别：

1. `.vscode/settings.json`的普通`clangd.path/arguments`没有对应的通用clangd插件承接；当前Profile使用的是ST插件。`--function-arg-placeholders=false`只出现在这组遗留项，当前实际starm-clangd命令没有该参数。复现包不把它误写成已经生效的设置。
2. `c_cpp_properties.json`写c17，而实际CMake使用gnu11。由于微软IntelliSense关闭，真正语义分析遵循编译数据库。生成模板统一写gnu11，避免日后启用备用服务产生歧义。

Profile还含Copilot相关设置，但安装清单中没有GitHub Copilot插件；不能据此声称已有Copilot补全。Codex/Claude等AI工具应在队友账户下自行登录，无需拷贝原账户配置。

## 在队友电脑上生成等效配置

先安装VS Code和PowerShell 7，建立独立同名Profile。安装指定版本的STM32插件；以下为需在队友电脑执行的示例，本次采集未执行安装：

```powershell
$profileName = 'STM32（链接cubemx）'
Get-Content -LiteralPath '.\extensions-stm32.txt' | ForEach-Object {
    & code --profile $profileName --install-extension $_
    if ($LASTEXITCODE -ne 0) { throw "插件安装失败：$_" }
}
```

先读清单再执行，确认实际使用的探针相关插件。更完整的同档体验可使用全量清单；主题/AI/SSH等不影响STM32编译。插件市场指定版本是否仍可下载尚未在新机器验证，失败必须报告差异。避免自动更新后仍假定版本与快照一致。

在ST Bundle Manager安装上表版本，再运行：

```powershell
.\生成本机配置.ps1 -ProjectRoot 'D:\projects\demo'
```

脚本严格检查指定版本路径，缺少就报错；不擅自使用更新版替代。输出`generated-时间`，其中包含workspace、`.vscode`、`.clangd`、快捷键和实际解析路径。它不安装插件、不修改PATH、不覆盖工程。审核后，备份并将生成配置合并到队友工程根目录，快捷键单独合并到Profile。构建前创建指定临时目录（已存在目录保留）。

生成模板把关键设置同时放在workspace和folder中，避免原workspace覆盖补全路径。它采用本机解析路径和`${env:PATH}`；原用户/Profile中存在`${env.PATH}`及旧插件1.43.0/1.1.0路径，不能原样搬过去。

不要把`snapshot/project/.vscode/settings.json`直接覆盖到队友电脑，它是原始证据，仍带15K和本机版本路径。不要复制整个build目录或原CMakeCache，它们含原电脑绝对路径。完整项目应单独传递；包内CMake文件仅供对照，不能拿F407链接脚本覆盖队友其他芯片工程。

工程实际打开方式：

```powershell
code --profile 'STM32（链接cubemx）' 'D:\projects\demo\C30D-rescue.code-workspace'
```

在窗口中选Debug预设，先Configure再Build。也可在同一项目中运行原有`tools\build.ps1 -Preset Debug`，该脚本会在本机查找ST工具并只修改本次构建环境。

## 构建分析器必须包含本地补丁

本机Analyzer 1.4.0不是纯原版：已安装“当前工作区产物自动发现”补丁。本轮读取入口和辅助模块的SHA256，均与原安装记录一致，数值见manifest。

补丁从CMake File API读取当前活动工程真正的ELF/MAP，解决目录名demo与产物名c03d-rescue-demo不同导致的错误选择。只拷贝VS Code设置无法复现这个功能。

代码已包含在`snapshot/project/tools/build-analyzer`。队友检查后可以运行其中的`install.ps1`；脚本只接受已验证的1.4.0结构，自动保留原件及哈希。安装后执行Developer: Reload Window。升级后不能强套旧补丁；恢复用`-Restore`。

原项目CMake确保ELF/MAP同目录同名，脚本构建也发出codemodel查询。补丁不解决本身编译失败、缺MAP或未Configure的问题。详细机制见原工程`doc/build_analyzer.md`；本次没有重新进行面板UI验收。

## 调试配置的真实边界

本机安装了Cortex-Debug、ST generic/ST-LINK/J-Link后端和OpenOCD Tools；用户曾用CMSIS-DAP/DAPLink。原`openocd.cfg`使用`interface/cmsis-dap.cfg`、`target/stm32f4x.cfg`、`reset_config none`。

当前`.vscode/launch.json`却是旧cppdbg模板：绝对ELF路径、`miDebuggerPath=gdb-multiarch`、Intel反汇编设置、连接3333端口但未在其中启动OpenOCD。不能将它标为已经可用的Windows STM32调试模板。生成脚本故意不复制launch.json，队友Codex应按实际探针改用Arm GDB，确认GDB Server启动方式；未连接硬件不能宣称断点/烧录验证成功。

默认用户配置里的OpenOCD路径是`E:\openocd-20260302\OpenOCD-20260302-0.12.0\bin\openocd.exe`，但并不能只凭这个条目证明STM32 Profile继承或当前会话已使用它。对方必须安装自己的OpenOCD并在STM32 Profile设置正确路径。

## 最后验收

1. 确认workspace打开在正确Profile，记录`--profile ... --list-extensions --show-versions`。
2. 配置/构建成功，编译数据库中的gcc来自Cube Bundle14.3.1，目标是Cortex-M4而不是宿主x64。
3. `build/Debug`产生ELF、同名MAP、compile_commands与File API reply；不读取其他项目旧产物。
4. 打开C文件验证HAL/项目符号补全、F12跳转、错误诊断；检查语言服务进程为starm-clangd，且没有重复服务。
5. Build Analyzer选择真正产物。若报不可用，先查构建、MAP、File API和补丁版本。
6. 硬件调试按探针另验收；部署前不自动启动电机。

已验证范围：本机配置/版本/进程与构建数据库读取；配置生成脚本在原电脑的独立临时输出目录试运行。未在队友电脑安装或验证，不保证不同OS或不同版本逐字相同。提供的是原始快照与去除本机路径依赖后的等效模板，两者区别已逐项注明。

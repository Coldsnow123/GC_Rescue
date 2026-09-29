#Requires -Version 7.0
<#
只生成待审核配置，不安装插件，不改当前工程或用户设置。
示例：.\生成本机配置.ps1 -ProjectRoot 'D:\projects\demo'
支持Windows x64；依赖版本严格对应本次快照，缺失时明确报错。
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ProjectRoot,
    [string]$ExtensionsRoot = (Join-Path $env:USERPROFILE '.vscode\extensions'),
    [string]$BundleRoot = (Join-Path $env:LOCALAPPDATA 'stm32cube\bundles'),
    [string]$OutputDirectory = (Join-Path $PSScriptRoot ('generated-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))),
    [string]$BuildTemp = 'C:\Temp\c03d-build'
)
$ErrorActionPreference = 'Stop'
$projectPath = (Resolve-Path -LiteralPath $ProjectRoot).Path
$outputPath = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $outputPath) { throw '输出目录已存在，请指定新的OutputDirectory，防止覆盖。' }
if (-not (Test-Path -LiteralPath (Join-Path $projectPath 'CMakePresets.json'))) {
    throw 'ProjectRoot应指向包含CMakePresets.json的工程根目录。'
}
function Require-File([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "缺少工具：$Path。请安装清单指定版本。" }
    return (Resolve-Path -LiteralPath $Path).Path
}
$wrapper = Require-File (Join-Path $ExtensionsRoot 'stmicroelectronics.stm32cube-ide-build-cmake-1.46.0-win32-x64\resources\cube-cmake\win32\x86_64\cube-cmake.exe')
$cube = Require-File (Join-Path $ExtensionsRoot 'stmicroelectronics.stm32cube-ide-core-1.4.0-win32-x64\resources\binaries\win32\x86_64\cube.exe')
$cmake = Require-File (Join-Path $BundleRoot 'cmake\4.0.1+st.3\bin\cmake.exe')
$ninja = Require-File (Join-Path $BundleRoot 'ninja\1.13.1+st.1\bin\ninja.exe')
$gcc = Require-File (Join-Path $BundleRoot 'gnu-tools-for-stm32\14.3.1+st.2\bin\arm-none-eabi-gcc.exe')
$null = Require-File (Join-Path $BundleRoot 'st-arm-clangd\19.1.2+st.3\bin\starm-clangd.exe')
$toolPath = (@($wrapper,$cube,$cmake,$ninja,$gcc) | ForEach-Object { Split-Path -Parent $_ }) -join ';'
$toolPath += ';${env:PATH}'  # 留给VS Code展开，不能写成${env.PATH}。
$queryDriver = ((Split-Path -Parent $gcc).Replace('\','/')) + '/arm-none-eabi-*'
$settings = [ordered]@{
    'C_Cpp.intelliSenseEngine' = 'disabled'
    'cmake.cmakePath' = 'cube-cmake'
    'cmake.configureArgs' = @('-DCMAKE_COMMAND=cube-cmake')
    'cmake.environment' = @{PATH=$toolPath; TEMP=$BuildTemp; TMP=$BuildTemp}
    'terminal.integrated.env.windows' = @{PATH=$toolPath; TEMP=$BuildTemp; TMP=$BuildTemp}
    'cmake.preferredGenerators' = @('Ninja')
    'cmake.configureSettings' = @{CMAKE_MAKE_PROGRAM=$ninja}
    'stm32cube-ide-clangd.path' = $cube
    'stm32cube-ide-clangd.arguments' = @('starm-clangd', ('--query-driver=' + $queryDriver))
    'stm32cube-ide-clangd.enableLinting' = $true
    'editor.quickSuggestions' = @{other='on'; comments='off'; strings='off'}
    'editor.quickSuggestionsDelay' = 300
    'editor.inlineSuggest.enabled' = $true
    'editor.renderValidationDecorations' = 'on'
    'problems.visibility' = $true
    'errorLens.enabled' = $true
    'errorLens.enabledDiagnosticLevels' = @('error','info')
    'errorLens.problemRangeDecorationEnabled' = $true
    'errorLens.gutterIconsEnabled' = $true
}
# 将关键补全设置同时放在workspace层，避免scope或旧workspace覆盖folder设置。
$workspace = [ordered]@{
    folders = @(@{name='C30D 智能救援底盘'; path='.'})
    settings = $settings
}
$cpp = @{
    configurations = @(@{
        name='STM32'; compileCommands='${workspaceFolder}/build/Debug/compile_commands.json'
        compilerPath=$gcc; intelliSenseMode='gcc-arm'; cStandard='gnu11'; cppStandard='gnu++17'
    })
    version=4
}
New-Item -ItemType Directory -Path (Join-Path $outputPath '.vscode') | Out-Null
$settings | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $outputPath '.vscode\settings.json')
$workspace | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $outputPath 'C30D-rescue.code-workspace')
$cpp | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $outputPath '.vscode\c_cpp_properties.json')
$recommendations = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'extensions-stm32.txt') |
    ForEach-Object { ($_ -split '@')[0] }
@{recommendations=@($recommendations)} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath '.vscode\extensions.json')
"CompileFlags:`n  CompilationDatabase: build/Debug" | Set-Content -LiteralPath (Join-Path $outputPath '.clangd')
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'snapshot\profile-keybindings.json') -Destination (Join-Path $outputPath 'profile-keybindings.json')
[ordered]@{project=$projectPath; output=$outputPath; cubeCmake=$wrapper; cube=$cube; cmake=$cmake; ninja=$ninja; gcc=$gcc; buildTemp=$BuildTemp} |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'resolved-paths.json')
Write-Output "待审核配置已生成：$outputPath"
Write-Output '没有修改工程、用户设置、PATH，也没有安装插件或连接硬件。'
Write-Output '备份队友工程配置后，再将生成的workspace、.vscode和.clangd合并到ProjectRoot；快捷键单独合并到STM32配置档。'
Write-Output "构建前需创建临时目录：$BuildTemp（仅临时文件，不是源码搬家）。"

#Requires -Version 7.0
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')]
    [string] $Preset = 'Debug',
    [ValidateRange(1, 32)]
    [int] $Jobs = 8,
    [switch] $Fresh
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

# 从调用脚本的工程目录构建，不创建 C 盘工作区或目录联接。
$projectRoot = Split-Path -Parent $PSScriptRoot
$projectRoot = (Resolve-Path -LiteralPath $projectRoot).Path

function Find-CubeTool([string] $Bundle, [string] $Executable) {
    $bundleRoot = Join-Path $env:LOCALAPPDATA "stm32cube\bundles\$Bundle"
    if (Test-Path -LiteralPath $bundleRoot) {
        $versions = Get-ChildItem -LiteralPath $bundleRoot -Directory |
            Sort-Object { [version]($_.Name.Split('+')[0]) } -Descending
        foreach ($version in $versions) {
            $candidate = Join-Path $version.FullName "bin\$Executable.exe"
            if (Test-Path -LiteralPath $candidate) { return $candidate }
        }
    }
    throw "找不到 $Executable。请在 STM32Cube Bundle Manager 安装 $Bundle。"
}

function Find-CubeWrapper([string] $Prefix, [string] $RelativeExe) {
    $extensionRoot = Join-Path $env:USERPROFILE '.vscode\extensions'
    $installed = Get-ChildItem -LiteralPath $extensionRoot -Directory -Filter "$Prefix*" |
        Sort-Object LastWriteTime -Descending
    foreach ($extension in $installed) {
        $candidate = Join-Path $extension.FullName $RelativeExe
        if (Test-Path -LiteralPath $candidate) { return $candidate }
    }
    throw "找不到 STM32 扩展工具 $RelativeExe，请检查 Cube 扩展安装。"
}

$realCmake = Find-CubeTool 'cmake' 'cmake'
$cmake = Find-CubeWrapper 'stmicroelectronics.stm32cube-ide-build-cmake-' 'resources\cube-cmake\win32\x86_64\cube-cmake.exe'
$cube = Find-CubeWrapper 'stmicroelectronics.stm32cube-ide-core-' 'resources\binaries\win32\x86_64\cube.exe'
$ninja = Find-CubeTool 'ninja' 'ninja'
$gcc = Find-CubeTool 'gnu-tools-for-stm32' 'arm-none-eabi-gcc'
$gccBin = Split-Path $gcc
$tempRoot = 'C:\Temp\c03d-build'
$logRoot = Join-Path $projectRoot 'build\logs'
foreach ($dir in @($tempRoot, $logRoot)) {
    if (-not (Test-Path -LiteralPath $dir)) {
        New-Item -ItemType Directory -Path $dir | Out-Null
    }
}
$savedPath = $env:PATH
$savedTemp = $env:TEMP
$savedTmp = $env:TMP
Push-Location -LiteralPath $projectRoot
try {
    # 只改变本次构建进程；不改系统 TEMP，也不替换其他工程的编译器。
    $env:PATH = "$(Split-Path $cmake);$(Split-Path $cube);$(Split-Path $realCmake);$(Split-Path $ninja);$gccBin;$savedPath"
    $env:TEMP = $tempRoot
    $env:TMP = $tempRoot
    @("CMake launcher: $cmake", "Cube: $cube", "CMake bundle: $realCmake", "Ninja: $ninja", "GCC: $gcc", "Source: $projectRoot", "Preset: $Preset") |
        Set-Content -LiteralPath (Join-Path $logRoot "$Preset-environment.txt")
    $configureArguments = @('--preset', $Preset)
    # 命令行构建也生成真实产物清单，供构建分析器读取；不改变编译参数。
    $queryDir = Join-Path $projectRoot "build\$Preset\.cmake\api\v1\query\client-stm32-artifact-discovery"
    if (-not (Test-Path -LiteralPath $queryDir)) { New-Item -ItemType Directory -Path $queryDir | Out-Null }
    $queryFile = Join-Path $queryDir 'codemodel-v2'
    if (-not (Test-Path -LiteralPath $queryFile)) { [IO.File]::WriteAllText($queryFile, '') }
    if ($Fresh) { $configureArguments += '--fresh' }
    & $cmake @configureArguments 2>&1 | Tee-Object -FilePath (Join-Path $logRoot "$Preset-configure.log")
    if ($LASTEXITCODE -ne 0) { throw "CMake 配置失败，退出码 $LASTEXITCODE。" }
    & $cmake --build --preset $Preset --parallel $Jobs 2>&1 |
        Tee-Object -FilePath (Join-Path $logRoot "$Preset-build.log")
    if ($LASTEXITCODE -ne 0) { throw "构建失败，退出码 $LASTEXITCODE。" }
    # 读取本次 CMake 配置的名称，避免脚本再次写死旧工程名。
    $cachePath = Join-Path $projectRoot "build\$Preset\CMakeCache.txt"
    $projectNameLine = Select-String -LiteralPath $cachePath -Pattern '^CMAKE_PROJECT_NAME:STATIC=(.+)$'
    if (-not $projectNameLine) { throw 'CMakeCache 缺少项目名，无法确认固件产物。' }
    $projectName = $projectNameLine.Matches[0].Groups[1].Value
    $elf = Join-Path $projectRoot "build\$Preset\$projectName.elf"
    & (Join-Path $gccBin 'arm-none-eabi-objcopy.exe') -O ihex $elf ([IO.Path]::ChangeExtension($elf, '.hex'))
    if ($LASTEXITCODE -ne 0) { throw 'HEX 导出失败。' }
    & (Join-Path $gccBin 'arm-none-eabi-objcopy.exe') -O binary $elf ([IO.Path]::ChangeExtension($elf, '.bin'))
    if ($LASTEXITCODE -ne 0) { throw 'BIN 导出失败。' }
    & (Join-Path $gccBin 'arm-none-eabi-size.exe') $elf |
        Tee-Object -FilePath (Join-Path $logRoot "$Preset-size.txt")
    if ($LASTEXITCODE -ne 0) { throw '固件大小检查失败。' }
    Write-Host "构建通过：$elf"
} finally {
    Pop-Location
    $env:PATH = $savedPath
    $env:TEMP = $savedTemp
    $env:TMP = $savedTmp
}

#Requires -Version 7.0
[CmdletBinding()]
param(
    [switch] $Restore,
    [string] $ExtensionsRoot = (Join-Path $env:USERPROFILE '.vscode\extensions')
)
$ErrorActionPreference = 'Stop'
$extension = Get-ChildItem -LiteralPath $ExtensionsRoot -Directory -Filter 'stmicroelectronics.stm32cube-ide-build-analyzer-*' |
    Sort-Object { [version]((Get-Content -LiteralPath (Join-Path $_.FullName 'package.json') -Raw | ConvertFrom-Json).version) } -Descending |
    Select-Object -First 1
if (-not $extension) { throw '未找到已安装的 STM32Cube Build Analyzer。' }
$version = (Get-Content -LiteralPath (Join-Path $extension.FullName 'package.json') -Raw | ConvertFrom-Json).version
$entry = Join-Path $extension.FullName 'lib\extension.js'
$helper = Join-Path $extension.FullName 'lib\workspace-artifact-discovery.cjs'
$backupDir = Join-Path $env:LOCALAPPDATA "C30DTools\BuildAnalyzer\$($extension.Name)"
$original = Join-Path $backupDir 'extension.original.js'
$manifestPath = Join-Path $backupDir 'patch.json'
$marker = '/* workspace-artifact-discovery-v1 */'
$utf8 = [Text.UTF8Encoding]::new($false)
function Assert-InstalledFiles($record) {
    if ((Get-FileHash -LiteralPath $original -Algorithm SHA256).Hash -ne $record.originalHash) { throw '备份校验失败，拒绝覆盖。' }
    if ((Get-FileHash -LiteralPath $entry -Algorithm SHA256).Hash -ne $record.patchedHash) { throw '扩展文件在补丁后发生变化，拒绝覆盖。' }
    if ((Test-Path -LiteralPath $helper) -and (Get-FileHash -LiteralPath $helper -Algorithm SHA256).Hash -ne $record.helperHash) { throw '自动发现模块在安装后发生变化，拒绝覆盖。' }
}
if ($Restore) {
    if (-not (Test-Path -LiteralPath $manifestPath)) { throw '没有此版本的补丁记录，未改动。' }
    $manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    Assert-InstalledFiles $manifest
    Copy-Item -LiteralPath $original -Destination $entry
    if (Test-Path -LiteralPath $helper) { Remove-Item -LiteralPath $helper }
    Write-Output "已恢复 Build Analyzer $version。请在 VS Code 执行 Developer: Reload Window。"
    return
}
if ($version -ne '1.4.0') { throw "补丁仅验证 Build Analyzer 1.4.0，当前为 $version；请先复核新版代码，未改动。" }
$content = [IO.File]::ReadAllText($entry)
$anchor = 't.getAllBuildFilePathsFound=async function(){const e=[];'
$replacement = @'
t.getAllBuildFilePathsFound=async function(){/* workspace-artifact-discovery-v1 */if(o.ACTIVE_CUBE_PRJ_BUILD_FILE){try{const discovered=await require("./workspace-artifact-discovery.cjs").discoverFromBuildApi(c.cubeBuildApi);if(discovered!==null)return discovered;}catch(error){console.warn("[artifact-discovery] "+error.message);}}const e=[];
'@
if (-not $content.Contains($marker)) {
    if ([regex]::Matches($content,[regex]::Escape($anchor)).Count -ne 1 -or
        -not $content.Contains('a=A(2466),c=A(8690),l=A(2010),u=A(81092)')) {
        throw '扩展内容与已验证签名不符，拒绝打补丁。'
    }
    if (-not (Test-Path -LiteralPath $backupDir)) { New-Item -ItemType Directory -Path $backupDir | Out-Null }
    if (Test-Path -LiteralPath $original) {
        if ((Get-FileHash -LiteralPath $original).Hash -ne (Get-FileHash -LiteralPath $entry).Hash) { throw '已有不同原件备份，拒绝覆盖。' }
    } else { Copy-Item -LiteralPath $entry -Destination $original }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'workspace-artifact-discovery.cjs') -Destination $helper
    [IO.File]::WriteAllText($entry,$content.Replace($anchor,$replacement),$utf8)
} else {
    if (-not (Test-Path -LiteralPath $manifestPath)) { throw '检测到补丁但缺少备份记录，拒绝覆盖。' }
    $previous = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    Assert-InstalledFiles $previous
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'workspace-artifact-discovery.cjs') -Destination $helper
}
$manifest = [ordered]@{
    extension=$extension.FullName; version=$version; patchedAt=(Get-Date -Format o)
    originalHash=(Get-FileHash -LiteralPath $original -Algorithm SHA256).Hash
    patchedHash=(Get-FileHash -LiteralPath $entry -Algorithm SHA256).Hash
    helperHash=(Get-FileHash -LiteralPath $helper -Algorithm SHA256).Hash
}
$manifest | ConvertTo-Json | Set-Content -LiteralPath $manifestPath
Write-Output "已安装工作区产物自动发现补丁：Build Analyzer $version"
Write-Output "备份：$backupDir"
Write-Output '在 VS Code 执行一次 Developer: Reload Window 后生效；切换工程/预设沿用原分析器刷新事件。'

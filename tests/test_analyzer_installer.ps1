#Requires -Version 7.0
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$install = Join-Path $project 'tools\build-analyzer\install.ps1'
$extensionName = 'stmicroelectronics.stm32cube-ide-build-analyzer-1.4.0'
$realOriginal = Join-Path $env:LOCALAPPDATA "C30DTools\BuildAnalyzer\$extensionName\extension.original.js"
# 所有写操作限制在独立测试目录；不恢复或篡改用户真正安装的扩展。
$fixture = Join-Path $project ('build\tests\analyzer-installer-' + [guid]::NewGuid().ToString('N'))
$extensions = Join-Path $fixture 'extensions'
$mockExtension = Join-Path $extensions $extensionName
$lib = Join-Path $mockExtension 'lib'
$entry = Join-Path $lib 'extension.js'
$helper = Join-Path $lib 'workspace-artifact-discovery.cjs'
$localData = Join-Path $fixture 'local-data'
New-Item -ItemType Directory -Path $lib,$localData | Out-Null
Copy-Item -LiteralPath $realOriginal -Destination $entry
Set-Content -LiteralPath (Join-Path $mockExtension 'package.json') -Value '{"version":"1.4.0"}'
$originalHash = (Get-FileHash -LiteralPath $entry).Hash
$savedLocalData = $env:LOCALAPPDATA
function Assert-True([bool] $condition, [string] $message) { if (-not $condition) { throw $message } }
function Assert-Rejected([scriptblock] $action) {
    $rejected = $false
    try { & $action | Out-Null } catch { $rejected = $true }
    Assert-True $rejected '预期拒绝覆盖，但操作没有报错。'
}
try {
    $env:LOCALAPPDATA = $localData
    & $install -ExtensionsRoot $extensions | Out-Null
    $patchedHash = (Get-FileHash -LiteralPath $entry).Hash
    Assert-True ($patchedHash -ne $originalHash) '首次安装未改变分析器入口。'
    Assert-True ((Get-FileHash -LiteralPath $helper).Hash -eq (Get-FileHash -LiteralPath (Join-Path $project 'tools\build-analyzer\workspace-artifact-discovery.cjs')).Hash) '自动发现模块未正确安装。'
    Write-Output 'PASS install with original backup'
    & $install -ExtensionsRoot $extensions | Out-Null
    Assert-True ((Get-FileHash -LiteralPath $entry).Hash -eq $patchedHash) '重复安装改变了入口。'
    Write-Output 'PASS idempotent reinstall'
    $patchedText = [IO.File]::ReadAllText($entry)
    [IO.File]::AppendAllText($entry, "`n// simulated external change")
    Assert-Rejected { & $install -ExtensionsRoot $extensions -Restore }
    [IO.File]::WriteAllText($entry, $patchedText)
    $helperText = [IO.File]::ReadAllText($helper)
    [IO.File]::AppendAllText($helper, "`n// simulated external change")
    Assert-Rejected { & $install -ExtensionsRoot $extensions }
    Assert-Rejected { & $install -ExtensionsRoot $extensions -Restore }
    [IO.File]::WriteAllText($helper, $helperText)
    Write-Output 'PASS external entry/helper edits protected'
    $backup = Join-Path $localData "C30DTools\BuildAnalyzer\$extensionName\extension.original.js"
    $backupText = [IO.File]::ReadAllText($backup)
    [IO.File]::AppendAllText($backup, "`n// simulated backup corruption")
    Assert-Rejected { & $install -ExtensionsRoot $extensions }
    [IO.File]::WriteAllText($backup, $backupText)
    Write-Output 'PASS corrupt backup protected'
    & $install -ExtensionsRoot $extensions -Restore | Out-Null
    Assert-True ((Get-FileHash -LiteralPath $entry).Hash -eq $originalHash) '恢复后文件与原件不同。'
    Assert-True (-not (Test-Path -LiteralPath $helper)) '恢复后残留自动发现模块。'
    Write-Output 'PASS byte-for-byte restore'
    Set-Content -LiteralPath (Join-Path $mockExtension 'package.json') -Value '{"version":"99.0.0"}'
    Assert-Rejected { & $install -ExtensionsRoot $extensions }
    Assert-True ((Get-FileHash -LiteralPath $entry).Hash -eq $originalHash) '未知版本被修改。'
    Write-Output 'PASS unsupported extension version rejected'
    Write-Output 'RESULT 6 installer tests passed'
} finally { $env:LOCALAPPDATA = $savedLocalData }

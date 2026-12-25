param([switch] $Apply)

$ErrorActionPreference = 'Stop'
$workspace = [IO.Path]::GetFullPath($PSScriptRoot).TrimEnd('\')
$programs = [IO.Path]::GetFullPath((Join-Path $env:LOCALAPPDATA 'Programs')).TrimEnd('\')
$current = 'Zipsy-DotNet-Windows-x64-Test-2026-12-10-r90'
$packagePattern = '^(?:Zipsy-DotNet|Zipsy|Originium-DotNet|Originium|Originum|Pawzip)-Windows-x64-Test-\d{4}-\d{2}-\d{2}(?:-r\d+)?$'
$archivePattern = '^(?:Zipsy|Originium)-Windows-x64-Test-\d{4}-\d{2}-\d{2}(?:-r\d+)?\.zip$'
$running = @(Get-CimInstance Win32_Process -Filter "name='Zipsy.exe'" |
    ForEach-Object ExecutablePath | Where-Object { $_ })

$packages = @(Get-ChildItem -LiteralPath $workspace -Directory | Where-Object {
    $packagePath = [IO.Path]::GetFullPath($_.FullName)
    $_.Name -match $packagePattern -and $_.Name -ne $current -and
    [IO.Path]::GetDirectoryName($packagePath) -eq $workspace -and
    @($running | Where-Object { $_.StartsWith($packagePath + '\', [StringComparison]::OrdinalIgnoreCase) }).Count -eq 0
})
$backups = @(Get-ChildItem -LiteralPath $programs -Directory -Filter 'Zipsy.backup-*' -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -match '^Zipsy\.backup-[0-9a-f]{32}$' -and
        [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($_.FullName)) -eq $programs })
$oldFiles = @(Get-ChildItem -LiteralPath $workspace -File | Where-Object {
    ($_.Name -match $archivePattern -or $_.Name -eq 'Pawzip-26.06-x64-Setup.exe') -and
    [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($_.FullName)) -eq $workspace
})

Write-Output "旧发布目录：$($packages.Count)；安装备份：$($backups.Count)；旧压缩包/安装包：$($oldFiles.Count)"
if (!$Apply) {
    Write-Output '预览模式：未删除文件。确认后使用 -Apply。正在运行的版本会自动跳过。'
    return
}

foreach ($item in $packages) { Remove-Item -LiteralPath $item.FullName -Recurse -Force }
foreach ($item in $backups) { Remove-Item -LiteralPath $item.FullName -Recurse -Force }
foreach ($item in $oldFiles) { Remove-Item -LiteralPath $item.FullName -Force }
Write-Output '历史版本清理完成。'

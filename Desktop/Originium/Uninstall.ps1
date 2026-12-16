param([switch] $Plan)

$ErrorActionPreference = 'Stop'
$destination = [IO.Path]::GetFullPath($PSScriptRoot)
$statePath = Join-Path $destination 'install-state.json'
if (!(Test-Path -LiteralPath $statePath -PathType Leaf)) { throw '找不到 Originium 安装记录。' }
$state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
if (![string]::Equals($destination.TrimEnd('\'), ([IO.Path]::GetFullPath($state.Destination)).TrimEnd('\'),
        [StringComparison]::OrdinalIgnoreCase)) { throw '安装记录的目标位置不匹配。' }
if ($state.RegistryPrefix -notmatch '\ASoftware(?:\\[A-Za-z0-9_\-]+)*\z') { throw '安装记录的注册表位置无效。' }
if ($destination -eq [IO.Path]::GetPathRoot($destination) -or
    !(Test-Path -LiteralPath (Join-Path $destination 'Originium.exe') -PathType Leaf)) {
    throw '拒绝清理不完整或不安全的安装目录。'
}
if ($Plan) {
    [pscustomobject]@{ Destination = $destination; RegistryValues = @($state.Original).Count;
        RegistryPrefix = $state.RegistryPrefix } | ConvertTo-Json
    return
}

$root = [Microsoft.Win32.Registry]::CurrentUser
foreach ($original in @($state.Original)) {
    $installed = @($state.Installed | Where-Object { $_.Key -ceq $original.Key -and $_.Name -ceq $original.Name }) | Select-Object -First 1
    if (!$installed) { continue }
    $opened = $root.OpenSubKey($original.Key, $true)
    if ($null -eq $opened) { continue }
    try {
        if ($opened.GetValueNames() -cnotcontains $original.Name -or
            $opened.GetValue($original.Name) -cne $installed.Value) { continue }
        if ($original.Exists) {
            $opened.SetValue($original.Name, $original.Value,
                [Enum]::Parse([Microsoft.Win32.RegistryValueKind], [string]$original.Kind))
        } else { $opened.DeleteValue($original.Name, $false) }
    } finally { $opened.Dispose() }
}
foreach ($key in @($state.CreatedKeys | Sort-Object Length -Descending)) {
    $opened = $root.OpenSubKey($key, $true)
    if ($null -eq $opened) { continue }
    try { $empty = $opened.GetValueNames().Length -eq 0 -and $opened.GetSubKeyNames().Length -eq 0 }
    finally { $opened.Dispose() }
    if ($empty) { $root.DeleteSubKey($key, $false) }
}
Remove-Item -LiteralPath $destination -Recurse -Force
Write-Output '已卸载当前用户的 Originium .NET 版，并恢复此前的注册表值。'

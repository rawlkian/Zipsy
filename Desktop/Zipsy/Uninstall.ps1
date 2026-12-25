param([switch] $Plan)

$ErrorActionPreference = 'Stop'
$destination = [IO.Path]::GetFullPath($PSScriptRoot)
$statePath = Join-Path $destination 'install-state.json'
if (!(Test-Path -LiteralPath $statePath -PathType Leaf)) { throw '找不到 Zipsy 安装记录。' }
$state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
if (![string]::Equals($destination.TrimEnd('\'), ([IO.Path]::GetFullPath($state.Destination)).TrimEnd('\'),
        [StringComparison]::OrdinalIgnoreCase)) { throw '安装记录的目标位置不匹配。' }
if ($state.RegistryPrefix -notmatch '\ASoftware(?:\\[A-Za-z0-9_\-]+)*\z') { throw '安装记录的注册表位置无效。' }
if ($destination -eq [IO.Path]::GetPathRoot($destination) -or
    !(Test-Path -LiteralPath (Join-Path $destination 'Zipsy.exe') -PathType Leaf)) {
    throw '拒绝清理不完整或不安全的安装目录。'
}
if ($Plan) {
    [pscustomobject]@{ Destination = $destination; RegistryValues = @($state.Original).Count;
        RegistryPrefix = $state.RegistryPrefix; StartMenuShortcut = (Join-Path ([Environment]::GetFolderPath('Programs')) 'Zipsy.lnk');
        Windows11MenuPackage = 'Zipsy.ArchiveManager' } | ConvertTo-Json
    return
}

$identityName = if ($state.IdentityName) { [string]$state.IdentityName } else { 'Zipsy.ArchiveManager' }
try {
    $packages = @(Get-AppxPackage -Name $identityName -ErrorAction SilentlyContinue)
    foreach ($package in $packages) { $package | Remove-AppxPackage -ErrorAction Stop }
} catch {
    Write-Warning ('无法移除 Windows 11 右键菜单身份包：' + $_.Exception.Message)
}
$identityThumbprint = if ($state.IdentityThumbprint) { [string]$state.IdentityThumbprint } else { $null }
if ($identityThumbprint) {
    $trustedPath = 'Cert:\LocalMachine\TrustedPeople\' + $identityThumbprint
    if (Test-Path -LiteralPath $trustedPath) {
        try {
            $elevated = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
                [Security.Principal.WindowsBuiltInRole]::Administrator)
            if ($elevated) {
                & certutil.exe -delstore TrustedPeople $identityThumbprint | Out-Null
                if ($LASTEXITCODE -ne 0) { throw "certutil 退出码 $LASTEXITCODE" }
            } else {
                $windowsPowerShell = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
                $removalArgument = "& certutil.exe -delstore TrustedPeople $identityThumbprint"
                $removal = Start-Process -FilePath $windowsPowerShell -Verb RunAs -WindowStyle Hidden -PassThru -Wait `
                    -ArgumentList @('-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-Command', $removalArgument)
                if ($removal.ExitCode -ne 0) { throw "certutil 退出码 $($removal.ExitCode)" }
            }
        } catch {
            Write-Warning ('无法移除 Windows 11 右键菜单签名证书：' + $_.Exception.Message)
        }
    }
}
$shortcutPath = Join-Path ([Environment]::GetFolderPath('Programs')) 'Zipsy.lnk'
if (Test-Path -LiteralPath $shortcutPath -PathType Leaf) {
    try {
        $shell = New-Object -ComObject WScript.Shell
        try { $target = $shell.CreateShortcut($shortcutPath).TargetPath }
        finally { [Runtime.InteropServices.Marshal]::ReleaseComObject($shell) | Out-Null }
        if ($target -and [string]::Equals([IO.Path]::GetFullPath($target),
                [IO.Path]::GetFullPath((Join-Path $destination 'Zipsy.exe')), [StringComparison]::OrdinalIgnoreCase)) {
            Remove-Item -LiteralPath $shortcutPath -Force
        }
    } catch { }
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
Write-Output '已卸载当前用户的 Zipsy .NET 版，并恢复此前的注册表值。'

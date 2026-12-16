param(
    [string] $Destination = (Join-Path $env:LOCALAPPDATA 'Programs\Originium'),
    [string] $RegistryPrefix = 'Software',
    [switch] $Plan
)

$ErrorActionPreference = 'Stop'
$source = [IO.Path]::GetFullPath($PSScriptRoot)
$destination = [IO.Path]::GetFullPath($Destination)
if ($destination.TrimEnd('\') -eq $source.TrimEnd('\') -or
    $destination.StartsWith($source.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw '安装位置不能是发布包目录或其子目录。'
}
if ($destination.TrimEnd('\') -eq [IO.Path]::GetPathRoot($destination).TrimEnd('\')) {
    throw '安装位置不能是磁盘根目录。'
}
if ((Test-Path -LiteralPath $destination) -and
    !(Test-Path -LiteralPath (Join-Path $destination 'Originium.exe') -PathType Leaf)) {
    throw '目标目录已存在其他文件，拒绝覆盖。'
}
if ($RegistryPrefix -notmatch '\ASoftware(?:\\[A-Za-z0-9_\-]+)*\z') {
    throw '注册表前缀必须是 HKCU 下的 Software 子目录。'
}
foreach ($file in 'Originium.exe', 'Originium.dll', 'Originium.CLI.exe', 'Originium.Shell.dll', '7z.dll', 'Uninstall.ps1') {
    if (!(Test-Path -LiteralPath (Join-Path $source $file) -PathType Leaf)) { throw "发布包缺少 $file" }
}

$clsid = '{B5BA339B-4C3C-4A36-B46A-829F5BC30986}'
$classes = "$RegistryPrefix\Classes"
$appPath = "$RegistryPrefix\Microsoft\Windows\CurrentVersion\App Paths\Originium.exe"
$appExe = Join-Path $destination 'Originium.exe'
$shellDll = Join-Path $destination 'Originium.Shell.dll'
$command = '"' + $appExe + '" "%1"'
$entries = [Collections.Generic.List[object]]::new()
function Add-Entry([string]$key, [string]$name, [string]$value) {
    $entries.Add([pscustomobject]@{ Key = $key; Name = $name; Value = $value })
}
Add-Entry "$classes\CLSID\$clsid" '' 'Originium Shell Extension'
Add-Entry "$classes\CLSID\$clsid\InprocServer32" '' $shellDll
Add-Entry "$classes\CLSID\$clsid\InprocServer32" 'ThreadingModel' 'Apartment'
foreach ($key in '*\shellex\ContextMenuHandlers', 'Directory\shellex\ContextMenuHandlers',
    'Folder\shellex\ContextMenuHandlers', 'Directory\shellex\DragDropHandlers', 'Drive\shellex\DragDropHandlers') {
    Add-Entry "$classes\$key\Originium" '' $clsid
}
Add-Entry $appPath '' $appExe
Add-Entry $appPath 'Path' ($destination.TrimEnd('\') + '\')
Add-Entry "$classes\Applications\Originium.exe\shell\open\command" '' $command
Add-Entry "$classes\Originium.Archive" '' 'Originium 压缩包'
Add-Entry "$classes\Originium.Archive\DefaultIcon" '' ('"' + $appExe + '",0')
Add-Entry "$classes\Originium.Archive\shell\open\command" '' $command
# Windows keeps a user's chosen ProgId in UserChoice. Older Originium builds used
# Originium.zip, so registering only Originium.Archive leaves ZIP double-clicks
# pointing at the removed classic executable. Preserve that user choice and
# migrate its command to this installation when the old target is gone.
$zipChoice = Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\.zip\UserChoice' -ErrorAction SilentlyContinue
if ($zipChoice.ProgId -ceq 'Originium.zip') {
    $legacyCommandKey = 'HKCU:\Software\Classes\Originium.zip\shell\open\command'
    $legacyKey = Get-Item -LiteralPath $legacyCommandKey -ErrorAction SilentlyContinue
    $legacyCommand = if ($legacyKey) { $legacyKey.GetValue('') } else { $null }
    $legacyExe = if ($legacyCommand -match '^"([^"]+\.exe)"') { $Matches[1] } else { $null }
    if (!$legacyExe -or !(Test-Path -LiteralPath $legacyExe -PathType Leaf) -or
        [string]::Equals($legacyExe, $appExe, [StringComparison]::OrdinalIgnoreCase)) {
        Add-Entry "$classes\Originium.zip\shell\open\command" '' $command
    }
}
Add-Entry "$RegistryPrefix\Originium\Capabilities" 'ApplicationName' 'Originium'
Add-Entry "$RegistryPrefix\Originium\Capabilities" 'ApplicationDescription' 'Originium archive manager'
$extensions = '.7z', '.zip', '.rar', '.tar', '.gz', '.tgz', '.bz2', '.xz', '.zst', '.cab', '.iso', '.wim', '.vhd'
foreach ($extension in $extensions) {
    Add-Entry "$classes\$extension\OpenWithProgids" 'Originium.Archive' ''
    Add-Entry "$RegistryPrefix\Originium\Capabilities\FileAssociations" $extension 'Originium.Archive'
}
Add-Entry "$RegistryPrefix\RegisteredApplications" 'Originium' "$RegistryPrefix\Originium\Capabilities"
$uninstallKey = "$RegistryPrefix\Microsoft\Windows\CurrentVersion\Uninstall\Originium.Net"
$uninstallScript = Join-Path $destination 'Uninstall.ps1'
$windowsPowerShell = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
$uninstallCommand = '"' + $windowsPowerShell + '" -NoProfile -ExecutionPolicy Bypass -File "' + $uninstallScript + '"'
Add-Entry $uninstallKey 'DisplayName' 'Originium (.NET)'
Add-Entry $uninstallKey 'DisplayVersion' '26.06'
Add-Entry $uninstallKey 'Publisher' 'Originium'
Add-Entry $uninstallKey 'DisplayIcon' $appExe
Add-Entry $uninstallKey 'InstallLocation' $destination
Add-Entry $uninstallKey 'UninstallString' $uninstallCommand
Add-Entry $uninstallKey 'QuietUninstallString' $uninstallCommand

if ($Plan) {
    [pscustomobject]@{ Source = $source; Destination = $destination; RegistryValues = $entries.Count;
        Associations = $extensions; ExplorerHandler = $shellDll } | ConvertTo-Json -Depth 4
    return
}

$root = [Microsoft.Win32.Registry]::CurrentUser
function Read-Entry([string]$key, [string]$name) {
    $opened = $root.OpenSubKey($key, $false)
    if ($null -eq $opened) { return [pscustomobject]@{ Exists = $false; Value = $null; Kind = 'String' } }
    try {
        if ($opened.GetValueNames() -cnotcontains $name) {
            return [pscustomobject]@{ Exists = $false; Value = $null; Kind = 'String' }
        }
        return [pscustomobject]@{ Exists = $true;
            Value = $opened.GetValue($name, $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames);
            Kind = $opened.GetValueKind($name).ToString() }
    } finally { $opened.Dispose() }
}
function Write-Entry([string]$key, [string]$name, $value, [string]$kind) {
    $opened = $root.CreateSubKey($key, $true)
    try { $opened.SetValue($name, $value, [Enum]::Parse([Microsoft.Win32.RegistryValueKind], $kind)) }
    finally { $opened.Dispose() }
}
function Restore-Entries($snapshots) {
    foreach ($item in $snapshots) {
        if ($item.Exists) { Write-Entry $item.Key $item.Name $item.Value $item.Kind }
        else {
            $opened = $root.OpenSubKey($item.Key, $true)
            if ($null -ne $opened) {
                try { $opened.DeleteValue($item.Name, $false) }
                finally { $opened.Dispose() }
            }
        }
    }
}

$previousState = Join-Path $destination 'install-state.json'
$saved = if (Test-Path -LiteralPath $previousState) { Get-Content -LiteralPath $previousState -Raw | ConvertFrom-Json } else { $null }
if ($saved -and ($saved.Destination -ne $destination -or $saved.RegistryPrefix -ne $RegistryPrefix)) {
    throw '已有安装记录与目标位置或注册表前缀不一致。'
}
$rollback = @($entries | ForEach-Object {
    $before = Read-Entry $_.Key $_.Name
    [pscustomobject]@{ Key = $_.Key; Name = $_.Name; Exists = $before.Exists; Value = $before.Value; Kind = $before.Kind }
})
$original = if ($saved) { @($saved.Original) } else { $rollback }
$createdKeys = if ($saved) { @($saved.CreatedKeys) } else {
    @($entries.Key | Select-Object -Unique | Where-Object { $null -eq $root.OpenSubKey($_, $false) })
}
$state = [pscustomobject]@{ Destination = $destination; RegistryPrefix = $RegistryPrefix;
    Original = $original; CreatedKeys = $createdKeys;
    Installed = @($entries | ForEach-Object { [pscustomobject]@{ Key = $_.Key; Name = $_.Name; Value = $_.Value } }) }

$parent = Split-Path -Parent $destination
New-Item -ItemType Directory -Path $parent -Force | Out-Null
$stage = $destination + '.staging-' + [Guid]::NewGuid().ToString('N')
$backup = $destination + '.backup-' + [Guid]::NewGuid().ToString('N')
New-Item -ItemType Directory -Path $stage | Out-Null
$movedPrevious = $false
$movedNew = $false
try {
    Get-ChildItem -LiteralPath $source -Force | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination $stage -Recurse -Force
    }
    $state | ConvertTo-Json -Depth 7 | Set-Content -LiteralPath (Join-Path $stage 'install-state.json') -Encoding UTF8
    if (Test-Path -LiteralPath $destination) {
        Move-Item -LiteralPath $destination -Destination $backup
        $movedPrevious = $true
    }
    Move-Item -LiteralPath $stage -Destination $destination
    $movedNew = $true
    try {
        foreach ($item in $entries) { Write-Entry $item.Key $item.Name $item.Value 'String' }
    } catch {
        Restore-Entries $rollback
        throw
    }
    if ($movedPrevious) {
        Write-Output "安装完成。旧文件备份：$backup"
    } else { Write-Output "安装完成：$destination" }
    Write-Output '文件类型已加入“打开方式”和默认应用列表；系统默认应用仍由 Windows 设置选择。'
} catch {
    if ($movedNew -and (Test-Path -LiteralPath $destination)) {
        Remove-Item -LiteralPath $destination -Recurse -Force
    }
    if ($movedPrevious -and (Test-Path -LiteralPath $backup)) {
        Move-Item -LiteralPath $backup -Destination $destination
    }
    throw
} finally {
    if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
}

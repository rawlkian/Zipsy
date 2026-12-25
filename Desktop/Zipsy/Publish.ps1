param(
    [Parameter(Mandatory)] [string] $NativeDirectory,
    [Parameter(Mandatory)] [string] $OutputDirectory,
    [switch] $SelfContained
)

$ErrorActionPreference = 'Stop'
$native = (Resolve-Path -LiteralPath $NativeDirectory).Path
$required = 'Zipsy.CLI.exe', 'Zipsy.GUI.exe', 'Zipsy.Shell.dll', '7z.dll'
foreach ($name in $required) {
    if (!(Test-Path -LiteralPath (Join-Path $native $name) -PathType Leaf)) {
        throw "Missing native build file: $name"
    }
}
$output = (New-Item -ItemType Directory -Path $OutputDirectory -Force).FullName
if ($output -eq $native) { throw 'The .NET package and native build need different directories.' }

$publishOptions = @()
if ($SelfContained) { $publishOptions = @('-r', 'win-x64', '--self-contained') }
dotnet publish (Join-Path $PSScriptRoot 'Zipsy.csproj') -c Release -o $output --nologo @publishOptions
if ($LASTEXITCODE) { throw 'WPF publish failed.' }

foreach ($name in 'Zipsy.CLI.exe','Zipsy.GUI.exe','Zipsy.Shell.dll','7z.dll','libwinpthread-1.dll','7z.sfx','7zCon.sfx','7-zip.chm','License.txt','Licenses','Lang') {
    $source = Join-Path $native $name
    if (Test-Path -LiteralPath $source) { Copy-Item -LiteralPath $source -Destination $output -Recurse -Force }
}
foreach ($name in 'Install.ps1', 'Uninstall.ps1', 'AppxManifest.xml', 'PackageAssets') {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $output -Recurse -Force
}
$obsolete = Join-Path $output 'Zipsy.Classic.exe'
if (Test-Path -LiteralPath $obsolete -PathType Leaf) {
    Remove-Item -LiteralPath $obsolete
}

[CmdletBinding()]
param(
    [ValidateSet("default", "edge")]
    [string]$BrowserMode = "default",
    [switch]$DisableGroupClicks,
    [string]$FallbackUrlTemplate = "",
    [int]$Priority = -1,
    [switch]$NoRuntimeConfig
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$SrcDir = Join-Path $Root "src"
$DistDir = Join-Path $Root "dist"

function Resolve-ZigPath {
    $cmd = Get-Command zig -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $wingetLink = Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Links\zig.exe"
    if (Test-Path $wingetLink) { return $wingetLink }

    $pkg = Get-ChildItem (Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Packages") -Filter "zig.exe" -Recurse -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($pkg) { return $pkg.FullName }

    Write-Host "Zig compiler not found. Installing zig.zig via winget..."
    & winget install -e --id zig.zig --accept-source-agreements --accept-package-agreements
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to install zig via winget. Install Zig manually and re-run build.ps1."
    }

    if (Test-Path $wingetLink) { return $wingetLink }
    $pkg = Get-ChildItem (Join-Path $env:LOCALAPPDATA "Microsoft\WinGet\Packages") -Filter "zig.exe" -Recurse -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($pkg) { return $pkg.FullName }
    throw "Zig installed but zig.exe was not found."
}

$zig = Resolve-ZigPath
New-Item -ItemType Directory -Path $DistDir -Force | Out-Null

$defines = @()
if ($BrowserMode -eq "edge")    { $defines += "-DDEFAULT_BROWSER_MODE=1" }
if ($DisableGroupClicks)        { $defines += "-DDEFAULT_INTERCEPT_GROUP_CLICKS=0" }
if ($FallbackUrlTemplate)       { $defines += "-DDEFAULT_FALLBACK_URL_TEMPLATE=L`"$FallbackUrlTemplate`"" }
if ($Priority -gt 1)            { $defines += "-DDEFAULT_PLUGIN_PRIORITY=$($Priority)U" }
if ($NoRuntimeConfig)           { $defines += "-DALLOW_RUNTIME_CONFIG=0" }

$commonFlags = @(
    "-target", "x86_64-windows-gnu",
    "-std=c11",
    "-O2",
    "-s",
    "-Wall",
    "-Wextra",
    "-Werror",
    "-I$SrcDir"
) + $defines

$dllOut = Join-Path $DistDir "phonelink_toast_activator.dll"
$ctlOut = Join-Path $DistDir "phonelink_browser_ctl.exe"

Write-Host "Building $dllOut ..."
$dllArgs = @("cc") + $commonFlags + @(
    "-shared",
    (Join-Path $SrcDir "config.c"),
    (Join-Path $SrcDir "resolver.c"),
    (Join-Path $SrcDir "toast_activator.c"),
    (Join-Path $SrcDir "phonelink_toast_activator.def"),
    "-o", $dllOut,
    "-lkernel32", "-ladvapi32", "-lshell32", "-lole32"
)
& $zig @dllArgs
if ($LASTEXITCODE -ne 0) { throw "Failed to compile phonelink_toast_activator.dll" }

Write-Host "Building $ctlOut ..."
$ctlArgs = @("cc") + $commonFlags + @(
    (Join-Path $SrcDir "config.c"),
    (Join-Path $SrcDir "resolver.c"),
    (Join-Path $SrcDir "phonelink_browser_ctl.c"),
    "-o", $ctlOut,
    "-lkernel32", "-ladvapi32", "-lshell32", "-lole32"
)
& $zig @ctlArgs
if ($LASTEXITCODE -ne 0) { throw "Failed to compile phonelink_browser_ctl.exe" }

$defaultMapSrc = Join-Path $Root "default_mappings.json"
$defaultMapOut = Join-Path $DistDir "default_mappings.json"
if (Test-Path $defaultMapSrc) {
    Copy-Item -Path $defaultMapSrc -Destination $defaultMapOut -Force
}

Get-Item $dllOut, $ctlOut, $defaultMapOut | Select-Object Name, Length, LastWriteTime | Format-Table -AutoSize
Write-Host "Build succeeded cleanly."

[CmdletBinding()]
param(
    [switch]$Rebuild,
    [string]$InstallDir = (Join-Path $env:ProgramFiles "Win11PhoneLinkBrowser")
)

$ErrorActionPreference = "Stop"

$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw "install.ps1 must run in an Administrator PowerShell prompt."
}

$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$DistDir = Join-Path $Root "dist"
$SrcDll = Join-Path $DistDir "phonelink_toast_activator.dll"
$SrcCtl = Join-Path $DistDir "phonelink_browser_ctl.exe"
$SrcDefaultMap = Join-Path $Root "default_mappings.json"
if (-not (Test-Path $SrcDefaultMap)) {
    $SrcDefaultMap = Join-Path $DistDir "default_mappings.json"
}

if ($Rebuild -or -not (Test-Path $SrcDll) -or -not (Test-Path $SrcCtl)) {
    & (Join-Path $Root "build.ps1")
}

# Step 1: Stop WpnUserService_<LUID> so an existing loaded plugin DLL can be replaced cleanly
$svcs = @(Get-Service "WpnUserService_*" -ErrorAction SilentlyContinue)
$wasRunningNames = @()
foreach ($s in $svcs) {
    if ($s.Status -ne "Stopped") {
        $wasRunningNames += $s.Name
        Write-Host "Stopping $($s.Name)..."
        Stop-Service -Name $s.Name -Force
        $s.WaitForStatus("Stopped", [TimeSpan]::FromSeconds(15))
    }
}

# Step 2: Install binaries and default_mappings.json to Program Files
New-Item -ItemType Directory -Path $InstallDir -Force | Out-Null
$DstDll = Join-Path $InstallDir "phonelink_toast_activator.dll"
$DstCtl = Join-Path $InstallDir "phonelink_browser_ctl.exe"
$DstDefaultMap = Join-Path $InstallDir "default_mappings.json"
Copy-Item -Path $SrcDll -Destination $DstDll -Force
Copy-Item -Path $SrcCtl -Destination $DstCtl -Force
if (Test-Path $SrcDefaultMap) {
    Copy-Item -Path $SrcDefaultMap -Destination $DstDefaultMap -Force
}
Write-Host "Installed binaries and default_mappings.json to $InstallDir"

# Step 3: Initialize starter %LOCALAPPDATA%\Win11PhoneLinkBrowser\mappings.json (if absent)
& $DstCtl init-config

# Step 4: Register WinRT ActivatableClassId and PushNotifications\ActivationPlugins via self-heal
Write-Host "Registering Win11PhoneLinkBrowser.ToastActivator in Windows PushNotifications\ActivationPlugins..."
& $DstCtl self-heal
if ($LASTEXITCODE -ne 0) {
    throw "Failed to register Win11PhoneLinkBrowser.ToastActivator (exit=$LASTEXITCODE)."
}

# Step 5: Register one-shot Self-Heal Scheduled Task (exits immediately unless Windows Feature Update reset registration)
$TaskName = "Win11PhoneLinkBrowser-SelfHeal"
$Action = New-ScheduledTaskAction -Execute $DstCtl -Argument "self-heal"
$Triggers = @(
    (New-ScheduledTaskTrigger -AtLogOn),
    (New-ScheduledTaskTrigger -AtStartup)
)
$TaskPrincipal = New-ScheduledTaskPrincipal -UserId "NT AUTHORITY\SYSTEM" -LogonType ServiceAccount -RunLevel Highest
$Settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Minutes 1) -MultipleInstances IgnoreNew

Register-ScheduledTask `
    -TaskName $TaskName `
    -Action $Action `
    -Trigger $Triggers `
    -Principal $TaskPrincipal `
    -Settings $Settings `
    -Description "Verifies Win11PhoneLinkBrowser PushNotifications ActivationPlugin registration after Windows Feature Updates." `
    -Force | Out-Null
Write-Host "Registered scheduled task '$TaskName'."

# Step 6: Start WpnUserService_<LUID> cleanly so ToastActivatorSwitch picks up the new plugin
if ($wasRunningNames.Count -gt 0) {
    foreach ($name in $wasRunningNames) {
        Write-Host "Starting $name..."
        Start-Service -Name $name
        (Get-Service -Name $name).WaitForStatus("Running", [TimeSpan]::FromSeconds(15))
    }
} else {
    $svc = Get-Service "WpnUserService_*" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($svc) {
        Write-Host "Starting $($svc.Name)..."
        Start-Service -Name $svc.Name
        (Get-Service -Name $svc.Name).WaitForStatus("Running", [TimeSpan]::FromSeconds(15))
    }
}

Write-Host ""
& $DstCtl status

[CmdletBinding()]
param(
    [switch]$PurgeConfig,
    [string]$InstallDir = (Join-Path $env:ProgramFiles "Win11PhoneLinkBrowser")
)

$ErrorActionPreference = "Stop"

$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw "uninstall.ps1 must run in an Administrator PowerShell prompt."
}

$PluginSubKey = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\PushNotifications\ActivationPlugins\Win11PhoneLinkBrowser.ToastActivator"
$ClassSubKey  = "HKLM:\SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId\Win11PhoneLinkBrowser.ToastActivator"
$ParentKeys   = @(
    "SOFTWARE\Microsoft\Windows\CurrentVersion\PushNotifications\ActivationPlugins",
    "SOFTWARE\Microsoft\WindowsRuntime\ActivatableClassId"
)

# Step 1: Stop WpnUserService_<LUID> so phonelink_toast_activator.dll can be unloaded and deleted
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

# Step 2: Remove custom WinRT ActivationPlugin & ActivatableClassId subkeys cleanly via CLI (if present)
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$CtlExe = Join-Path $InstallDir "phonelink_browser_ctl.exe"
if (-not (Test-Path $CtlExe)) {
    $CtlExe = Join-Path (Join-Path $Root "dist") "phonelink_browser_ctl.exe"
}
if (Test-Path $CtlExe) {
    & $CtlExe unregister
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to unregister Win11PhoneLinkBrowser.ToastActivator (exit=$LASTEXITCODE)."
    }
} else {
    foreach ($k in @($PluginSubKey, $ClassSubKey)) {
        if (Test-Path $k) {
            Remove-Item -LiteralPath $k -Recurse -Force
            Write-Host "Removed $k"
        }
    }
}

# Restore stock read-only DACL on parent Microsoft keys for Administrators/SYSTEM (keeping TrustedInstaller owner)
$adminSid = New-Object System.Security.Principal.SecurityIdentifier("S-1-5-32-544")
$sysSid   = New-Object System.Security.Principal.SecurityIdentifier("S-1-5-18")
foreach ($p in $ParentKeys) {
    $psPath = "HKLM:\$p"
    if (Test-Path $psPath) {
        try {
            $acl = Get-Acl -Path $psPath
            $changed = $false
            foreach ($rule in @($acl.Access)) {
                if (($rule.IdentityReference.Translate([System.Security.Principal.SecurityIdentifier]) -eq $adminSid -or
                     $rule.IdentityReference.Translate([System.Security.Principal.SecurityIdentifier]) -eq $sysSid) -and
                    ($rule.RegistryRights -band [System.Security.AccessControl.RegistryRights]::FullControl) -eq [System.Security.AccessControl.RegistryRights]::FullControl -and
                    -not $rule.IsInherited) {
                    $acl.RemoveAccessRuleSpecific($rule) | Out-Null
                    $changed = $true
                }
            }
            if ($changed) {
                Set-Acl -Path $psPath -AclObject $acl
            }
        } catch {
            # Non-fatal if parent already restored
        }
    }
}

# Step 3: Remove scheduled task
$TaskName = "Win11PhoneLinkBrowser-SelfHeal"
if (Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue) {
    Unregister-ScheduledTask -TaskName $TaskName -Confirm:$false
    Write-Host "Removed scheduled task '$TaskName'."
}

# Step 4: Remove installed binaries
if (Test-Path $InstallDir) {
    Remove-Item -Path $InstallDir -Recurse -Force
    Write-Host "Removed $InstallDir"
}

# Step 5: Optionally remove user config/logs and HKCU overrides
$DataDir = Join-Path $env:LOCALAPPDATA "Win11PhoneLinkBrowser"
if ($PurgeConfig) {
    if (Test-Path $DataDir) {
        Remove-Item -Path $DataDir -Recurse -Force
        Write-Host "Removed user config directory $DataDir"
    }
    if (Test-Path "HKCU:\Software\Win11PhoneLinkBrowser") {
        Remove-Item -Path "HKCU:\Software\Win11PhoneLinkBrowser" -Recurse -Force
        Write-Host "Removed HKCU:\Software\Win11PhoneLinkBrowser"
    }
} elseif (Test-Path $DataDir) {
    Write-Host "NOTE: User config preserved at $DataDir (pass -PurgeConfig to remove)."
}

# Step 6: Restart WpnUserService_<LUID>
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

Write-Host "Uninstall complete."

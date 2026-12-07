# unseal-psk.ps1 -- unseal the Goodix GM168SEC pre-shared key on Windows.
#
# Step 2 of the one-time key recovery described in the README. Run it on the
# Windows installation that set the fingerprint reader up, from an
# ADMINISTRATOR PowerShell, next to the sealed.bin read on Linux:
#
#   powershell -ExecutionPolicy Bypass -File .\unseal-psk.ps1 .\sealed.bin
#
# Result: psk.bin (32 bytes) next to sealed.bin.
#
# The blob is protected with the Windows Data Protection API under the account
# the fingerprint driver runs as (SYSTEM). The script therefore re-runs itself
# once as SYSTEM through a one-shot scheduled task, which it removes again. It
# changes nothing else on the system and does not talk to the sensor.
#
# psk.bin is a device credential. Move it to Linux
# (/etc/goodix-gm168/psk.bin, mode 0600), keep a private backup, and delete
# the copy on the Windows disk.

param(
    [Parameter(Position = 0)][string]$Sealed = '.\sealed.bin',
    [string]$Out,
    [switch]$AsSystem
)

$ErrorActionPreference = 'Stop'

if ($AsSystem) {
    # Second stage, running as SYSTEM.
    $log = "$Out.log"
    try {
        Add-Type -AssemblyName System.Security
        $blob = [System.IO.File]::ReadAllBytes($Sealed)
        $key = $null
        foreach ($scope in 'CurrentUser', 'LocalMachine') {
            try {
                $s = [System.Security.Cryptography.DataProtectionScope]::$scope
                $key = [System.Security.Cryptography.ProtectedData]::Unprotect($blob, $null, $s)
                break
            } catch {
                Add-Content -Path $log -Value ("{0} scope: {1}" -f $scope, $_.Exception.Message)
            }
        }
        if ($null -eq $key) {
            Add-Content -Path $log -Value 'FAILED: this Windows installation cannot unseal the blob.'
            exit 2
        }
        [System.IO.File]::WriteAllBytes($Out, $key)
        Add-Content -Path $log -Value ("OK: {0} bytes" -f $key.Length)
    } catch {
        Add-Content -Path $log -Value ("ERROR: {0}" -f $_.Exception.Message)
        exit 1
    }
    exit 0
}

# First stage, running as the administrator who started the script.
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Write-Host 'Run this from an administrator PowerShell.' -ForegroundColor Red
    exit 1
}
if (-not (Test-Path -LiteralPath $Sealed)) {
    Write-Host "File not found: $Sealed" -ForegroundColor Red
    exit 1
}

$sealedPath = (Resolve-Path -LiteralPath $Sealed).Path
$size = (Get-Item -LiteralPath $sealedPath).Length
if ($size -ne 324) {
    Write-Host "Warning: $sealedPath is $size bytes, expected 324." -ForegroundColor Yellow
}
if (-not $Out) { $Out = Join-Path (Split-Path -Parent $sealedPath) 'psk.bin' }
$log = "$Out.log"
Remove-Item -LiteralPath $Out, $log -Force -ErrorAction SilentlyContinue

$task = 'gm168-unseal-psk'
$arguments = '-NoProfile -ExecutionPolicy Bypass -File "{0}" -Sealed "{1}" -Out "{2}" -AsSystem' -f `
    $PSCommandPath, $sealedPath, $Out
$action = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument $arguments
Register-ScheduledTask -TaskName $task -Action $action -User 'NT AUTHORITY\SYSTEM' `
    -RunLevel Highest -Force | Out-Null
try {
    Start-ScheduledTask -TaskName $task
    for ($i = 0; $i -lt 40; $i++) {
        Start-Sleep -Milliseconds 500
        if (Test-Path -LiteralPath $log) { Start-Sleep -Milliseconds 500; break }
    }
} finally {
    Unregister-ScheduledTask -TaskName $task -Confirm:$false
}

if (Test-Path -LiteralPath $log) {
    Get-Content -LiteralPath $log
    Remove-Item -LiteralPath $log -Force
} else {
    Write-Host 'The SYSTEM task produced no result.' -ForegroundColor Red
}

if ((Test-Path -LiteralPath $Out) -and ((Get-Item -LiteralPath $Out).Length -eq 32)) {
    Write-Host "Key written: $Out (32 bytes)" -ForegroundColor Green
    Write-Host 'Copy it to Linux, keep a private backup, then delete it from this disk.'
    exit 0
}
Write-Host 'No key was produced.' -ForegroundColor Red
exit 1

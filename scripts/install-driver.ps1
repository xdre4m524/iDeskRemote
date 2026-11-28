# Installs (or removes) the libusb-win32 capture filter for ONE connected iPhone.
#
# iDeskRemote reads the screen from a hidden USB interface of the iPhone. Windows
# only lets a program reach it through a filter driver attached to that device.
# Apple's own driver stays in place; this adds "libusb0" as an upper filter on the
# selected iPhone only (the same steps the iPhoneMirror driver manager performs).
#
# Run from an elevated PowerShell (Run as administrator):
#   .\scripts\install-driver.ps1             install for the connected iPhone
#   .\scripts\install-driver.ps1 -Uninstall  remove the filter from it again
param([switch]$Uninstall)

$ErrorActionPreference = 'Stop'
# The driver files sit beside this script when it is shipped with the app
# (dist\setup); in the source tree they are in the vendored upstream folder.
$payload = if (Test-Path "$PSScriptRoot\amd64\libusb0.sys") { $PSScriptRoot }
    else { "$(Split-Path -Parent $PSScriptRoot)\upstream\src\DriverInstaller\Assets\libusb-win32-1.2.6.0" }

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
    ).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { throw 'Run this script from an elevated PowerShell (Run as administrator).' }

# libusb-win32 1.2.6.0 binaries, pinned to the hashes the upstream driver manager trusts.
$files = @(
    @{ Source = "$payload\amd64\install-filter.exe"; Target = $null
       Hash = 'DF2ABF387893332F28C4DF68B10A6B176DC9706142055DCCCCF447F5A9CEDE2D' }
    @{ Source = "$payload\amd64\libusb0.sys"; Target = "$env:SystemRoot\System32\drivers\libusb0.sys"
       Hash = '8058F2AFE6EF96A7D2DED432997FD8655970C9EA75A938EE4557D6A2CB4CC989' }
    @{ Source = "$payload\amd64\libusb0.dll"; Target = "$env:SystemRoot\System32\libusb0.dll"
       Hash = '4F18B5D2C28AA66B648C8683C6D09B52B92CBBEE85984BBEFAD5F38A64BC2A14' }
    @{ Source = "$payload\x86\libusb0_x86.dll"; Target = "$env:SystemRoot\SysWOW64\libusb0.dll"
       Hash = '00CACA07869B19D10B370552AC7CC2F6F2EE246FC15DB11650F6CD3F4EF9B666' }
)
foreach ($file in $files) {
    $actual = (Get-FileHash -Algorithm SHA256 $file.Source).Hash
    if ($actual -ne $file.Hash) { throw "Unexpected contents: $($file.Source)" }
}
$signature = Get-AuthenticodeSignature "$payload\amd64\libusb0.sys"
if ($signature.Status -ne 'Valid') { throw "libusb0.sys is not validly signed ($($signature.Status))." }

# The iPhone's parent USB node: USB\VID_05AC&PID_xxxx\<serial>, not one of its interfaces.
$devices = @(Get-PnpDevice -PresentOnly | Where-Object {
    $_.InstanceId -match '^USB\\VID_05AC&PID_[0-9A-F]{4}\\[A-Z0-9-]{7,40}$' })
if ($devices.Count -eq 0) { throw 'No iPhone found. Connect it by cable, unlock it and trust this computer.' }
if ($devices.Count -gt 1) {
    throw "More than one Apple device is connected ($($devices.Count)). Leave only the one to set up."
}
$device = $devices[0]
if (-not $Uninstall -and $device.Status -ne 'OK') {
    throw "The iPhone's USB device is not healthy (status $($device.Status)). Reconnect it and retry."
}
Write-Host "Device: $($device.FriendlyName)  [$($device.InstanceId -replace '\\[^\\]+$', '\<serial>')]"

if ($Uninstall) {
    & "$payload\amd64\install-filter.exe" u "-di=$($device.InstanceId)"
    if ($LASTEXITCODE -ne 0) { throw "install-filter failed (exit $LASTEXITCODE)." }
    Write-Host 'Filter removed. Unplug and reconnect the iPhone.'
    return
}

foreach ($file in $files | Where-Object Target) {
    if ((Test-Path $file.Target) -and (Get-FileHash -Algorithm SHA256 $file.Target).Hash -eq $file.Hash) {
        continue
    }
    if (Test-Path $file.Target) { Copy-Item $file.Target "$($file.Target).idesk-backup" -Force }
    Copy-Item $file.Source $file.Target -Force
    Write-Host "Installed $($file.Target)"
}
& "$payload\amd64\install-filter.exe" i "-di=$($device.InstanceId)"
if ($LASTEXITCODE -ne 0) { throw "install-filter failed (exit $LASTEXITCODE)." }

$key = "HKLM:\SYSTEM\CurrentControlSet\Enum\$($device.InstanceId)"
$filters = (Get-ItemProperty $key -Name UpperFilters -ErrorAction SilentlyContinue).UpperFilters
if ($filters -notcontains 'libusb0') { throw 'The filter was not registered on the device.' }
Write-Host 'Capture filter installed. Unplug and reconnect the iPhone, then start iDeskRemote.'

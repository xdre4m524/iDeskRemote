# Builds the video core (from .\upstream) and iDeskRemote, then lays out .\dist.
# Usage:  .\scripts\build.ps1            (Release)
#         .\scripts\build.ps1 -SkipCore  (rebuild only the app)
param([switch]$SkipCore)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$generator = 'Visual Studio 17 2022'

function Invoke-Checked([string]$what, [scriptblock]$command) {
    & $command
    if ($LASTEXITCODE -ne 0) { throw "$what failed (exit $LASTEXITCODE)" }
}

if (-not $SkipCore) {
    Invoke-Checked 'core configure' {
        cmake -S "$root\upstream" -B "$root\build\upstream" -G $generator -A x64 -DIPHONEMIRROR_BUILD_TESTS=OFF | Out-Null
    }
    Invoke-Checked 'core build' {
        cmake --build "$root\build\upstream" --config Release --target iPhoneMirror.Core -- /m /nologo /v:m
    }
    # The core switches the iPhone's USB configuration through this helper process.
    Invoke-Checked 'usb helper build' {
        cmake --build "$root\build\upstream" --config Release --target iPhoneMirror.UsbConfigurationSwitch -- /m /nologo /v:m
    }
}

Invoke-Checked 'app configure' { cmake -S $root -B "$root\build\app" -G $generator -A x64 | Out-Null }
Invoke-Checked 'app build' { cmake --build "$root\build\app" --config Release -- /m /nologo /v:m }
Invoke-Checked 'input tests' { & "$root\build\app\Release\idesk_input_tests.exe" "$root\profiles" }
Invoke-Checked 'h264 tests' { & "$root\build\app\Release\h264_tests.exe" }
$python = "$root\bridge\.venv\Scripts\python.exe"
if (Test-Path $python) {
    Invoke-Checked 'touch rotation tests' { & $python "$root\tests\touch_rotation_tests.py" }
    Invoke-Checked 'bridge smoke test' {
        & "$root\build\app\Release\bridge_smoke.exe" $python "$root\tests\fake_bridge.py" "$root\upstream\tools"
    }
} else {
    Write-Warning "Bridge virtualenv missing ($python): skipped the bridge smoke test."
}

$dist = "$root\dist"
New-Item -ItemType Directory -Force $dist | Out-Null
Copy-Item "$root\build\app\Release\iDeskRemote.exe", "$root\build\app\Release\*.dll" $dist -Force
Copy-Item "$root\build\upstream\src\Core\Release\iPhoneMirror.UsbConfigurationSwitch.exe" $dist -Force

# What the app's start-up check runs to repair a missing driver or bridge.
$setup = "$dist\setup"
$driver = "$root\upstream\src\DriverInstaller\Assets\libusb-win32-1.2.6.0"
New-Item -ItemType Directory -Force "$setup\amd64", "$setup\x86" | Out-Null
Copy-Item "$root\scripts\install-driver.ps1", "$root\scripts\setup-bridge.ps1" $setup -Force
Copy-Item "$driver\amd64\install-filter.exe", "$driver\amd64\libusb0.sys", "$driver\amd64\libusb0.dll" "$setup\amd64" -Force
Copy-Item "$driver\x86\libusb0_x86.dll" "$setup\x86" -Force
Copy-Item "$driver\COPYING_GPL.txt", "$driver\COPYING_LGPL.txt" $setup -Force
Copy-Item "$root\build\app\Release\Wireless" $dist -Recurse -Force

# Ready-made key map profiles, offered by the app's "Import a profile" dialog.
New-Item -ItemType Directory -Force "$dist\profiles" | Out-Null
Copy-Item "$root\profiles\*.txt" "$dist\profiles" -Force

# Settings and the key map belong to the user: create them once, never overwrite.
if (-not (Test-Path "$dist\idesk.cfg")) {
    @"
# iDeskRemote settings. Lines are "key = value"; '#' starts a comment.

# The HID bridge that sends touches and keys to the iPhone.
bridge_python = $root\bridge\.venv\Scripts\python.exe
bridge_script = $root\bridge\idesk_bridge.py

# Ceiling for touch-move reports per second (30-500). Presses are never delayed.
rate_hz = 240

# Play the phone's sound on the PC (1) or leave it on the phone (0).
audio = 1

# Video decoder: 0 = automatic, 1 = prefer GPU, 2 = software.
decoder = 0

# Quarter turns applied to touch positions. Change only if touches land rotated.
portrait_turns = 0
landscape_turns = 0

# keymap = keymap.txt
# udid =
"@ | Set-Content -Encoding utf8 "$dist\idesk.cfg"
}
# Key map profiles live in dist\keymaps (an older dist\keymap.txt is carried over by the app).
if (-not (Test-Path "$dist\keymaps") -and -not (Test-Path "$dist\keymap.txt")) {
    New-Item -ItemType Directory -Force "$dist\keymaps" | Out-Null
    Copy-Item "$root\app\keymap.example.txt" "$dist\keymaps\default.txt"
}
Write-Host "Built: $dist\iDeskRemote.exe"

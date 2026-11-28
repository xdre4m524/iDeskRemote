# Creates the Python environment of the control bridge (touch and keys).
# iDeskRemote's start-up check offers this when the environment is missing.
#   -Venv          folder of the virtual environment to create
#   -Requirements  requirements.txt listing the bridge's packages
# Needs Python 3.11+ and an internet connection (packages come from PyPI).
param([Parameter(Mandatory)][string]$Venv, [Parameter(Mandatory)][string]$Requirements)

$ErrorActionPreference = 'Stop'
if (-not (Test-Path $Requirements)) { throw "Not found: $Requirements" }

# Prefer the py launcher (picks a 3.x install), fall back to python on PATH.
$python = $null
foreach ($candidate in @(@('py', '-3'), @('python'))) {
    $command = Get-Command $candidate[0] -ErrorAction SilentlyContinue
    if (-not $command) { continue }
    $version = & $candidate[0] @($candidate | Select-Object -Skip 1) -c "import sys; print('%d.%d' % sys.version_info[:2])" 2>$null
    if ($LASTEXITCODE -eq 0 -and [version]$version -ge [version]'3.11') { $python = $candidate; break }
}
if (-not $python) { throw 'Python 3.11 or newer was not found. Install it from python.org, then try again.' }

Write-Host "Creating $Venv ..."
& $python[0] @($python | Select-Object -Skip 1) -m venv $Venv
if ($LASTEXITCODE -ne 0) { throw "Could not create the virtual environment (exit $LASTEXITCODE)." }

Write-Host 'Installing the bridge packages (this takes a few minutes) ...'
& "$Venv\Scripts\python.exe" -m pip install --disable-pip-version-check -r $Requirements
if ($LASTEXITCODE -ne 0) { throw "pip install failed (exit $LASTEXITCODE)." }
Write-Host 'The control bridge is ready.'

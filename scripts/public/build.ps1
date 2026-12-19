# SPDX-License-Identifier: GPL-3.0-only
<#
.SYNOPSIS
  Offline public build and test wrapper for RAGE DYNAMICS (Windows x64, MSVC).

.DESCRIPTION
  Configures, builds and runs the offline CTest suite for one or more CMake presets
  (debug, release, asan). Each preset is built in a fresh directory out/<Label>-<preset>
  and logged to out/<Label>-<preset>.log. Nothing outside this checkout is modified:
  environment changes from the Visual Studio developer environment apply to this
  PowerShell process only.

  Toolchain discovery:
    1. If this shell is already an x64 Visual Studio developer environment (cl.exe on
       PATH and VSCMD_ARG_TGT_ARCH = x64), it is used as is.
    2. Otherwise vswhere.exe (installed with Visual Studio 2017 or later) locates an
       installation with the MSVC x64 tools and VsDevCmd.bat is imported for x64.
  No path to a particular machine is embedded. Missing tools stop with an explicit error.

  The tests are offline. They use mock devices, synthetic fixtures and memory-only
  transports. They do not enumerate or open controllers and never send output.

.EXAMPLE
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/public/build.ps1 -Label local1
.EXAMPLE
  pwsh -NoProfile -File scripts/public/build.ps1 -Label ci -Presets release -ExpectedTests 89
.EXAMPLE
  pwsh -NoProfile -File scripts/public/build.ps1 -Label pub -PrivateBenchJournal Off -ExpectedTests 89
  A public projection has no private diagnostic journal header and must select Off explicitly.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_-]{1,40}$')][string]$Label,
    [ValidateSet('debug', 'release', 'asan')][string[]]$Presets = @('debug', 'release', 'asan'),
    [ValidateRange(1, 64)][int]$Jobs = 4,
    [ValidateRange(0, 1000)][int]$ExpectedTests = 89,
    # Timeout for tests that do not set their own TIMEOUT property. Those groups historically finish in
    # under 15 s; a bounded default turns a stalled test into a recorded failure instead of a long wait.
    [ValidateRange(60, 3600)][int]$DefaultTestTimeout = 600,
    # After all three presets pass, run scripts/ffb03_images.py (dumpbin import and symbol audit).
    [switch]$ImageAudit,
    # UQ-01: RD_PRIVATE_BENCH_JOURNAL. On (default) is the private tree. A public projection must pass Off;
    # On without apps/ffb_bench/journal.hpp stops at configure. The value is recorded in each preset log.
    [ValidateSet('On', 'Off')][string]$PrivateBenchJournal = 'On'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Set-Location -LiteralPath $root
$utf8 = New-Object System.Text.UTF8Encoding($false)

function Write-Log([string]$Path, [string]$Line) {
    [IO.File]::AppendAllText($Path, $Line + [Environment]::NewLine, $utf8)
    # Host output only, so that functions returning exit codes keep a clean output stream.
    Write-Host $Line
}

function Invoke-Logged([string]$Log, [string]$Program, [string[]]$Arguments) {
    Write-Log $Log ("[{0}] {1} {2}" -f (Get-Date -Format o), $Program, ($Arguments -join ' '))
    $previous = $ErrorActionPreference
    # Windows PowerShell 5.1 wraps native stderr lines in ErrorRecords. Keep them as text and
    # decide on the real exit code.
    $ErrorActionPreference = 'Continue'
    & $Program @Arguments 2>&1 | ForEach-Object {
        if ($_ -is [System.Management.Automation.ErrorRecord]) { Write-Log $Log $_.Exception.Message }
        else { Write-Log $Log $_.ToString() }
    }
    $code = $LASTEXITCODE
    $ErrorActionPreference = $previous
    Write-Log $Log ("[{0}] exit={1}" -f (Get-Date -Format o), $code)
    return $code
}

function Import-VsDeveloperEnvironment {
    $hasCl = $null -ne (Get-Command cl.exe -ErrorAction SilentlyContinue)
    if ($hasCl -and $env:VSCMD_ARG_TGT_ARCH -eq 'x64') {
        Write-Output 'Using the current x64 Visual Studio developer environment.'
        return
    }
    $programFilesX86 = [Environment]::GetEnvironmentVariable('ProgramFiles(x86)')
    if (-not $programFilesX86) { throw 'ProgramFiles(x86) is not defined. Run on Windows x64.' }
    $vswhere = Join-Path $programFilesX86 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vswhere)) {
        throw 'vswhere.exe not found. Install Visual Studio 2022 or Build Tools 2022 with the "Desktop development with C++" workload, or run from an x64 Developer PowerShell.'
    }
    $install = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($LASTEXITCODE -ne 0 -or -not $install) {
        throw 'No Visual Studio installation with the MSVC x64 tools (Microsoft.VisualStudio.Component.VC.Tools.x86.x64) was found.'
    }
    $install = @($install)[0]
    $devCmd = Join-Path $install 'Common7\Tools\VsDevCmd.bat'
    if (-not (Test-Path -LiteralPath $devCmd)) { throw "VsDevCmd.bat missing under the selected installation." }
    $line = 'call "' + $devCmd + '" -no_logo -arch=x64 -host_arch=x64 && set'
    $vars = & cmd.exe /d /c $line
    if ($LASTEXITCODE -ne 0) { throw 'VsDevCmd.bat failed for x64.' }
    foreach ($entry in $vars) {
        if ($entry -match '^([^=]+)=(.*)$') {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
        }
    }
    if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64' -or -not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
        throw 'The imported developer environment does not target x64.'
    }
    Write-Output 'Imported the x64 Visual Studio developer environment for this process only.'
}

function Assert-Tool([string]$Name, [string]$Hint) {
    if (-not (Get-Command $Name -ErrorAction SilentlyContinue)) { throw "$Name not found on PATH. $Hint" }
}

Import-VsDeveloperEnvironment
Assert-Tool 'cmake' 'Install CMake 3.25 or newer, or the Visual Studio "C++ CMake tools for Windows" component.'
Assert-Tool 'ninja' 'Install Ninja, or the Visual Studio "C++ CMake tools for Windows" component, which bundles it.'
Assert-Tool 'ctest' 'CTest ships with CMake.'
$cmakeVersion = [string]((& cmake --version) | Select-Object -First 1)
if ($cmakeVersion -match '(\d+)\.(\d+)') {
    if ([int]$Matches[1] -lt 3 -or ([int]$Matches[1] -eq 3 -and [int]$Matches[2] -lt 25)) {
        throw "CMake 3.25 or newer is required ($cmakeVersion)."
    }
}
New-Item -ItemType Directory -Force -Path 'out' | Out-Null
$tmp = (New-Item -ItemType Directory -Force -Path 'out/tmp').FullName
$env:TMP = $tmp
$env:TEMP = $tmp
$env:PYTHONUTF8 = '1'
$env:PYTHONDONTWRITEBYTECODE = '1'

$failures = 0
foreach ($preset in $Presets) {
    $tree = "out/$Label-$preset"
    $log = (Join-Path $root "out/$Label-$preset.log")
    if ((Test-Path -LiteralPath $tree) -or (Test-Path -LiteralPath $log)) {
        throw "Label already used for $preset. Choose a new -Label so earlier results are preserved."
    }
    Write-Log $log ("RAGE DYNAMICS {0} preset={1} MSVC={2} SDK={3}" -f ((Get-Content -LiteralPath VERSION -TotalCount 1)), $preset, $env:VCToolsVersion, $env:WindowsSDKVersion)
    Write-Log $log ("PowerShell {0}" -f $PSVersionTable.PSVersion)
    Write-Log $log ("RD_PRIVATE_BENCH_JOURNAL={0}" -f $PrivateBenchJournal.ToUpperInvariant())
    $ok = $true
    foreach ($step in @(
            @('cmake', @('--version')),
            @('ninja', @('--version')),
            @('cmake', @('--preset', $preset, '-B', $tree, "-DRD_PRIVATE_BENCH_JOURNAL=$($PrivateBenchJournal.ToUpperInvariant())")),
            @('cmake', @('--build', $tree, '-j', "$Jobs")),
            # Verbose output keeps each group's check counts in the log for regression comparison.
            @('ctest', @('--test-dir', $tree, '-V', '--no-tests=error', '--timeout', "$DefaultTestTimeout", '-j', "$Jobs")))) {
        if ((Invoke-Logged $log $step[0] $step[1]) -ne 0) { $ok = $false; break }
    }
    if ($ok -and $ExpectedTests -gt 0) {
        $summary = Select-String -LiteralPath $log -Pattern 'tests passed, (\d+) tests failed out of (\d+)' | Select-Object -Last 1
        if (-not $summary -or [int]$summary.Matches[0].Groups[1].Value -ne 0 -or [int]$summary.Matches[0].Groups[2].Value -ne $ExpectedTests) {
            Write-Log $log "Expected $ExpectedTests registered tests with zero failures."
            $ok = $false
        }
    }
    Write-Log $log ("RESULT preset={0} {1}" -f $preset, $(if ($ok) { 'PASS' } else { 'FAIL' }))
    if (-not $ok) { $failures++ }
}
if ($ImageAudit) {
    $log = (Join-Path $root "out/$Label-images.log")
    if ($failures -ne 0 -or @('debug', 'release', 'asan' | Where-Object { $Presets -notcontains $_ }).Count -ne 0) {
        Write-Log $log 'Image audit needs passing debug, release and asan presets in the same run.'
        $failures++
    } else {
        Assert-Tool 'dumpbin' 'dumpbin ships with the MSVC tools.'
        $python = (Get-Command python -ErrorAction Stop).Source
        $code = Invoke-Logged $log $python @('-B', 'scripts/ffb03_images.py', "out/$Label-debug", "out/$Label-release", "out/$Label-asan")
        Write-Log $log ("RESULT image-audit {0}" -f $(if ($code -eq 0) { 'PASS' } else { 'FAIL' }))
        if ($code -ne 0) { $failures++ }
    }
}
exit $failures

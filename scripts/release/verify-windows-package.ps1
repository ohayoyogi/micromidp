#requires -Version 5.1
<#
Run a Windows package the way a user would get it: extracted somewhere else, with nothing
but its own files.

  powershell.exe -NoProfile -File scripts\release\verify-windows-package.ps1 -Zip <package.zip>

Checks, each separately:
  - every zip entry uses '/' (a '\' unpacks as one flat file name outside Windows)
  - SHA256SUMS matches every file
  - no DLL is shipped, and the launcher finds the Visual C++ runtime it requires
  - the suites installed at packaging time are listed from the relocated storage
  - every application in bin\apps.txt starts, draws a frame, saves it, and shuts down,
    through the test interface (docs/WINDOWS-TEST-INTERFACE.md)
  - micromidp.cmd, run from the package root as a double-click runs it, starts PlanetJump

Each application runs against its own copy of the package's storage, so the package that
was checked is not the one that was changed. Frames and logs go to -Evidence.

Exit code 0 when everything passed, 1 otherwise.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Zip,
    [string]$Evidence = '',
    [ValidateRange(5, 120)][int]$TimeoutSec = 30
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.IO.Compression.FileSystem

$failures = @()
function Fail([string]$Message) {
    Write-Host "FAIL: $Message"
    $script:failures += $Message
}

$Zip = [IO.Path]::GetFullPath($Zip)
# Short: the test interface uses Win32 ANSI paths under 220 bytes.
$scratch = Join-Path ([IO.Path]::GetTempPath()) ('mmv' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
if (-not $Evidence) { $Evidence = Join-Path $scratch 'evidence' }
New-Item -ItemType Directory -Path $scratch, $Evidence -Force | Out-Null

$archive = [IO.Compression.ZipFile]::OpenRead($Zip)
try {
    $bad = @($archive.Entries | Where-Object { $_.FullName.Contains('\') })
} finally {
    $archive.Dispose()
}
if ($bad.Count) { Fail "$($bad.Count) zip entries use '\' as a separator, e.g. $($bad[0].FullName)" }

[IO.Compression.ZipFile]::ExtractToDirectory($Zip, (Join-Path $scratch 'x'))
$pkg = Get-ChildItem -LiteralPath (Join-Path $scratch 'x') -Directory | Select-Object -First 1
$root = $pkg.FullName
$exe = Join-Path $root 'bin\runMidlet.exe'
Write-Host "extracted to $root"

# Checksums.
foreach ($line in Get-Content -LiteralPath (Join-Path $root 'SHA256SUMS')) {
    if ($line -notmatch '^([0-9a-f]{64})  (.+)$') { continue }
    $path = Join-Path $root ($Matches[2].Replace('/', '\'))
    $want = $Matches[1]
    if (-not (Test-Path -LiteralPath $path)) { Fail "missing $($Matches[2])"; continue }
    $got = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($got -ne $want) { Fail "checksum of $($Matches[2])" }
}

# Nothing that is not ours to put under the GPL, and the launcher's own prerequisite check.
$dlls = @(Get-ChildItem -LiteralPath $root -Recurse -File -Filter '*.dll')
if ($dlls.Count) { Fail "the package ships $($dlls.Name -join ', ')" }
$ErrorActionPreference = 'Continue'
$check = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'bin\micromidp.ps1') -CheckOnly 2>&1 |
    ForEach-Object { "$_" }
$checkCode = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
if ($checkCode -ne 0) { Fail "micromidp.ps1 -CheckOnly: $($check -join ' ')" } else { Write-Host "launcher: $check" }

$apps = @()
foreach ($line in Get-Content -LiteralPath (Join-Path $root 'bin\apps.txt')) {
    $f = $line -split "`t"
    if ($f.Count -eq 3) { $apps += , @($f[0], $f[1], $f[2]) }
}

function New-Storage([string]$Name) {
    $dir = Join-Path $scratch $Name
    Copy-Item -LiteralPath (Join-Path $root 'runtime') -Destination $dir -Recurse
    return $dir
}

function Start-RunMidlet([string]$Storage, [string[]]$Arguments, [string]$Log, [string]$TestDir) {
    $info = New-Object Diagnostics.ProcessStartInfo
    $info.FileName = $exe
    $info.WorkingDirectory = Split-Path -Parent $exe
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.EnvironmentVariables['MIDP_HOME'] = $Storage.TrimEnd('\') + '\'
    [void]$info.EnvironmentVariables.Remove('MICROMIDP_TEST_DIR')
    if ($TestDir) { $info.EnvironmentVariables['MICROMIDP_TEST_DIR'] = $TestDir }
    $info.Arguments = ($Arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
    $p = New-Object Diagnostics.Process
    $p.StartInfo = $info
    [void]$p.Start()
    return @{ proc = $p; out = $p.StandardOutput.ReadToEndAsync(); err = $p.StandardError.ReadToEndAsync(); log = $Log }
}

function Stop-RunMidlet($Run, [int]$WaitMs) {
    if (-not $Run.proc.WaitForExit($WaitMs)) {
        $Run.proc.Kill()
        [void]$Run.proc.WaitForExit(5000)
        $exited = $false
    } else {
        $exited = $true
    }
    $text = $Run.out.Result + "`n--- stderr ---`n" + $Run.err.Result
    [IO.File]::WriteAllText($Run.log, $text)
    return @{ exited = $exited; code = $Run.proc.ExitCode; text = $text }
}

# The installed suites, from storage that has moved since they were installed.
$storage = New-Storage 'list'
$r = Stop-RunMidlet (Start-RunMidlet $storage @('-1', 'com.sun.midp.scriptutil.SuiteLister') `
        (Join-Path $Evidence 'list.log') '') ($TimeoutSec * 1000)
if (-not $r.exited -or $r.code -ne 0) { Fail "SuiteLister (exit $($r.code), exited=$($r.exited))" }
foreach ($a in $apps) {
    if ($r.text -notmatch "(?m)^Suite: $([regex]::Escape($a[1]))\s*$") { Fail "suite $($a[1]) ($($a[0])) is not listed" }
}
Write-Host "listed $($apps.Count) suites"

function Read-Json([string]$Path) {
    try { return Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json } catch { return $null }
}

function Wait-Until([scriptblock]$Condition, [int]$Ms) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    while ($clock.ElapsedMilliseconds -lt $Ms) {
        $v = & $Condition
        if ($v) { return $v }
        Start-Sleep -Milliseconds 50
    }
    return $null
}

# Each application: start, first frame, snapshot, shutdown.
$n = 0
foreach ($a in $apps) {
    $n++
    $name = $a[0]
    $test = Join-Path $scratch "t$n"
    New-Item -ItemType Directory -Path $test | Out-Null
    $storage = New-Storage "s$n"
    # -int, as micromidp.cmd starts it.
    $run = Start-RunMidlet $storage @('-int', $a[1], $a[2]) (Join-Path $Evidence "$name.log") $test
    $state = Join-Path $test 'state.json'
    $drawn = Wait-Until { $s = Read-Json $state; if ($s -and $s.ready -and $s.frame -ge 1) { $s } } ($TimeoutSec * 1000)
    if (-not $drawn) {
        [void](Stop-RunMidlet $run 0)
        Fail "$name did not draw a frame within $TimeoutSec s"
        continue
    }
    [IO.File]::WriteAllText((Join-Path $test 'command-00000001.tmp'), "snapshot`n")
    Rename-Item -LiteralPath (Join-Path $test 'command-00000001.tmp') -NewName 'command-00000001.cmd'
    $resp = Wait-Until { Read-Json (Join-Path $test 'response-00000001.json') } 5000
    if (-not $resp -or -not $resp.ok) { Fail "$name snapshot: $(if ($resp) { $resp.detail } else { 'no response' })" }
    Get-ChildItem -LiteralPath $test -Filter 'frame-*.ppm' |
        ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $Evidence "$name-$($_.Name)") }
    [IO.File]::WriteAllText((Join-Path $test 'command-00000002.tmp'), "shutdown`n")
    Rename-Item -LiteralPath (Join-Path $test 'command-00000002.tmp') -NewName 'command-00000002.cmd'
    $r = Stop-RunMidlet $run 10000
    if (-not $r.exited) { Fail "$name did not exit after shutdown" }
    elseif ($r.code -ne 0) { Fail "$name exited with $($r.code)" }
    else { Write-Host "ok: $name drew $($drawn.width)x$($drawn.height) and shut down" }
}

#
# The way a user starts it: micromidp.cmd, from the package root, which is where a
# double-click leaves the working directory. Everything above starts runMidlet.exe directly
# with bin\ as its working directory, and so passed while the launcher itself could not find
# jwc_properties.ini. This runs last because the launcher uses the package's own runtime\.
#
$test = Join-Path $scratch 'tl'
New-Item -ItemType Directory -Path $test | Out-Null
$info = New-Object Diagnostics.ProcessStartInfo
$info.FileName = $env:ComSpec
$info.Arguments = '/d /c "' + (Join-Path $root 'micromidp.cmd') + '" planetjump'
$info.WorkingDirectory = $root
$info.UseShellExecute = $false
$info.CreateNoWindow = $true
$info.RedirectStandardInput = $true     # so that the .cmd's "pause" on failure returns
$info.RedirectStandardOutput = $true
$info.RedirectStandardError = $true
[void]$info.EnvironmentVariables.Remove('MIDP_HOME')
$info.EnvironmentVariables['MICROMIDP_TEST_DIR'] = $test
$p = New-Object Diagnostics.Process
$p.StartInfo = $info
[void]$p.Start()
$p.StandardInput.Close()
$launch = @{ proc = $p; out = $p.StandardOutput.ReadToEndAsync(); err = $p.StandardError.ReadToEndAsync();
             log = (Join-Path $Evidence 'launcher.log') }
$state = Join-Path $test 'state.json'
$drawn = Wait-Until { $s = Read-Json $state; if ($s -and $s.ready -and $s.frame -ge 1) { $s } } ($TimeoutSec * 1000)
if (-not $drawn) {
    $null = & $env:ComSpec /d /c "taskkill /T /F /PID $($p.Id) >nul 2>&1"
    $r = Stop-RunMidlet $launch 5000
    Fail "micromidp.cmd did not draw a frame within $TimeoutSec s: $($r.text -replace '\s+', ' ')"
} else {
    [IO.File]::WriteAllText((Join-Path $test 'command-00000001.tmp'), "shutdown`n")
    Rename-Item -LiteralPath (Join-Path $test 'command-00000001.tmp') -NewName 'command-00000001.cmd'
    $r = Stop-RunMidlet $launch 15000
    if (-not $r.exited) { $null = & $env:ComSpec /d /c "taskkill /T /F /PID $($p.Id) >nul 2>&1"; Fail 'micromidp.cmd did not exit after shutdown' }
    elseif ($r.code -ne 0) { Fail "micromidp.cmd exited with $($r.code)" }
    else { Write-Host "ok: micromidp.cmd from the package root drew $($drawn.width)x$($drawn.height) and shut down" }
}

Write-Host "evidence: $Evidence"
if ($failures.Count) {
    Write-Host "$($failures.Count) check(s) failed"
    exit 1
}
Write-Host 'package verified'
exit 0

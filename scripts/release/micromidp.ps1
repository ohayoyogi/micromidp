#requires -Version 5.1
# Start a bundled MIDlet from the Windows package. Copied into the package's bin\ by
# scripts\package-release-windows.ps1; micromidp.cmd beside it calls this.
#
#   micromidp.cmd              PlanetJump if bundled, otherwise Hello
#   micromidp.cmd <name>       one of the names in bin\apps.txt
#   micromidp.cmd list         what is installed
#   micromidp.cmd manager      phoneME's application manager
param([string]$App = '')

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$bin = $PSScriptRoot
$root = Split-Path -Parent $bin
$runtime = Join-Path $root 'runtime'
$exe = Join-Path $bin 'runMidlet.exe'

$apps = [ordered]@{}
foreach ($line in Get-Content -LiteralPath (Join-Path $bin 'apps.txt')) {
    $f = $line -split "`t"
    if ($f.Count -eq 3) { $apps[$f[0]] = @($f[1], $f[2]) }
}
if (-not $App) { $App = if ($apps.Contains('planetjump')) { 'planetjump' } else { 'hello' } }

# Saves and installed suites live under runtime\, so the folder has to be writable.
$probe = Join-Path $runtime ".write-test-$PID"
try {
    [IO.File]::WriteAllText($probe, '')
    Remove-Item -LiteralPath $probe -Force
} catch {
    Write-Host "Cannot write to $runtime."
    Write-Host 'Extract the package to a folder you can write to (for example Documents) and try again.'
    exit 1
}

switch ($App) {
    'list'    { $arguments = @('-1', 'com.sun.midp.scriptutil.SuiteLister') }
    'manager' { $arguments = @('manager') }
    default {
        if (-not $apps.Contains($App)) {
            Write-Host "Unknown application '$App'. Available: $($apps.Keys -join ', '), list, manager"
            exit 1
        }
        # -int: the interpreter. The default i386 VM compiles, and has crashed natively with
        # 0xC0000029 on diagnostics that pass under -int (#97); #37 leaves the JIT out of the
        # first release in any case.
        $arguments = @('-int', $apps[$App][0], $apps[$App][1])
    }
}

# getMidpHome appends appdb and lib directly, so MIDP_HOME must end in a separator.
$env:MIDP_HOME = $runtime.TrimEnd('\') + '\'
# The process's current directory, which Push-Location would not change.
[Environment]::CurrentDirectory = $bin
& $exe @arguments
exit $LASTEXITCODE

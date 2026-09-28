#requires -Version 5.1
# Start a bundled MIDlet from the Windows package. Copied into the package's bin\ by
# scripts\package-release-windows.ps1; micromidp.cmd beside it calls this.
#
#   micromidp.cmd              PlanetJump if bundled, otherwise Hello
#   micromidp.cmd <name>       one of the names in bin\apps.txt
#   micromidp.cmd list         what is installed
#   micromidp.cmd manager      phoneME's application manager
#   micromidp.ps1 -CheckOnly   only check the prerequisites (used by the package verification)
param([string]$App = '', [switch]$CheckOnly)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$bin = $PSScriptRoot
$root = Split-Path -Parent $bin
$runtime = Join-Path $root 'runtime'
$exe = Join-Path $bin 'runMidlet.exe'

#
# The Visual C++ runtime, which the package does not carry (GPLv2 section 3 does not exempt a
# system library that accompanies the executable; scripts/package-release-windows.ps1).
# runMidlet.exe is x86, so on 64-bit Windows the loader looks in SysWOW64, not System32.
# Without this check a missing DLL is a system error dialog that names the DLL but not what
# to install.
#
$systemDir = if ([Environment]::Is64BitOperatingSystem) {
    Join-Path $env:WINDIR 'SysWOW64'
} else {
    Join-Path $env:WINDIR 'System32'
}
$missing = @()
foreach ($dll in Get-Content -LiteralPath (Join-Path $bin 'requires.txt')) {
    $dll = $dll.Trim()
    if (-not $dll) { continue }
    if (-not (Test-Path -LiteralPath (Join-Path $bin $dll)) -and
        -not (Test-Path -LiteralPath (Join-Path $systemDir $dll))) { $missing += $dll }
}
if ($missing.Count) {
    Write-Host "Missing: $($missing -join ', ') (looked in $systemDir)"
    Write-Host ''
    Write-Host 'Install the Microsoft Visual C++ Redistributable for Visual Studio 2015-2022, x86:'
    Write-Host '  https://aka.ms/vs/17/release/vc_redist.x86.exe'
    Write-Host 'The x86 version is needed even on 64-bit Windows. See README.txt.'
    exit 1
}
if ($CheckOnly) {
    Write-Host 'prerequisites present'
    exit 0
}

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
    'manager' { $arguments = @('-int', 'manager') }
    default {
        if (-not $apps.Contains($App)) {
            Write-Host "Unknown application '$App'. Available: $($apps.Keys -join ', '), list, manager"
            exit 1
        }
        # -int: the interpreter. The i386 VM is built with the dynamic compiler, and has crashed
        # natively with 0xC0000029 on diagnostics that pass under -int (#99). The compiler stays
        # in the binary; #37 keeps the first release from using it, and -int is how.
        $arguments = @('-int', $apps[$App][0], $apps[$App][1])
    }
}

# getMidpHome appends appdb and lib directly, so MIDP_HOME must end in a separator.
$env:MIDP_HOME = $runtime.TrimEnd('\') + '\'
# javacall opens jwc_properties.ini by a RELATIVE name, so runMidlet.exe has to start with
# bin\ as its working directory. PowerShell gives a native command its own location ($PWD),
# not [Environment]::CurrentDirectory -- setting only the latter left a double-clicked
# micromidp.cmd running in the package root, where the file is not.
Set-Location -LiteralPath $bin
& $exe @arguments
exit $LASTEXITCODE

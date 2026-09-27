#requires -Version 5.1
<#
Build the Windows standalone package from this checkout's commit.

  powershell.exe -NoProfile -File scripts\package-release-windows.ps1 `
      -JdkDir C:\path\to\jdk8 -CygwinRoot C:\cygwin64 -ExtraJar out\planetjump.jar

Output, under out\release\:
  micromidp-<version>-windows-x86.zip          what a user downloads
  micromidp-<version>-windows-x86.zip.sha256   its checksum

The archive runs without a JDK, a compiler or Cygwin: runMidlet.exe, MIDP's data with the
bundled MIDlets already installed, and micromidp.cmd to start them. It needs the Visual C++
Redistributable (x86), which it does not carry; see below. docs/RELEASE.md describes it.

WHY THE CHECKOUT MUST BE CLEAN

The package names a commit. An image built from edited sources is one nobody can rebuild,
so a modified tracked file stops the script instead of producing it. The build itself runs
with -Clean for the same reason scripts/package-release.sh uses a fresh worktree.

WHY IT RUNS WHAT IT PACKAGED

The zip is extracted somewhere else and started from there, with nothing but its own files:
the suites it installed must be listed from the relocated storage, and each bundled
application must start, draw a frame and shut down. The Windows test interface
(docs/WINDOWS-TEST-INTERFACE.md) is what makes that possible without a screen.
#>
[CmdletBinding()]
param(
    [string]$JdkDir = 'C:\Apps\Java\jdk8u504-b01',
    [string]$CygwinRoot = '',
    [string]$UvExe = 'uv',
    # Preverified MIDlet jars built elsewhere (scripts/build-content.sh), e.g. out\planetjump.jar.
    [string[]]$ExtraJar = @(),
    [string]$Version = '',
    [string]$RepoUrl = 'https://github.com/ohayoyogi/micromidp',
    [switch]$SkipVerify
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$repoRoot = Split-Path -Parent $PSScriptRoot
$utf8 = New-Object Text.UTF8Encoding($false)

function Invoke-Git {
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $out = & git -C $repoRoot @args 2>&1 | ForEach-Object { "$_" }
        if ($LASTEXITCODE -ne 0) { throw "git $args failed: $out" }
        return $out
    } finally {
        $ErrorActionPreference = $old
    }
}

function Write-Text([string]$Path, [string[]]$Lines) {
    [IO.File]::WriteAllText($Path, (($Lines -join "`r`n") + "`r`n"), $utf8)
}

# Checksum files are sha256sum's format, LF included: with CRLF, `sha256sum -c` elsewhere
# looks for a file whose name ends in a carriage return.
function Write-Lf([string]$Path, [string[]]$Lines) {
    [IO.File]::WriteAllText($Path, (($Lines -join "`n") + "`n"), $utf8)
}

function Get-Sha256([string]$Path) {
    (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

#
# Which source.
#
$dirty = Invoke-Git status --porcelain --untracked-files=no
if ($dirty) {
    throw "tracked files are modified; commit or stash them first:`n$($dirty -join "`n")"
}
$sha = (Invoke-Git rev-parse HEAD | Select-Object -First 1).Trim()
if (-not $Version) {
    $Version = (Invoke-Git describe --tags --always --abbrev=9 HEAD | Select-Object -First 1).Trim()
}
$commitDate = (Invoke-Git show -s --format=%cI HEAD | Select-Object -First 1).Trim()
$pkg = "micromidp-$Version-windows-x86"
Write-Host "== $pkg  (commit $sha)"

$extra = @()
foreach ($jar in $ExtraJar) {
    $full = [IO.Path]::GetFullPath($jar)
    if (-not (Test-Path -LiteralPath $full -PathType Leaf)) { throw "missing extra jar: $full" }
    $extra += $full
}

#
# Build. build-phoneme-windows.ps1 loads the x86 developer environment into this process,
# which is also what finds dumpbin and the C runtime below.
#
& (Join-Path $PSScriptRoot 'build-phoneme-windows.ps1') -Action Build -Clean `
    -JdkDir $JdkDir -CygwinRoot $CygwinRoot -UvExe $UvExe

$windowsOut = Join-Path $repoRoot 'build\windows\i386'
$midp = Join-Path $windowsOut 'midp'
$runMidlet = Join-Path $midp 'bin\i386\runMidlet.exe'
$sampleDir = Join-Path $windowsOut 'sample'
$dumpbin = Join-Path $env:VCToolsInstallDir 'bin\HostX86\x86\dumpbin.exe'
foreach ($f in @($runMidlet, $dumpbin, (Join-Path $midp 'appdb\_main.ks'))) {
    if (-not (Test-Path -LiteralPath $f -PathType Leaf)) { throw "missing build output: $f" }
}

#
# Stage.
#
$work = Join-Path $repoRoot "build\release\$pkg"
if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
$stage = Join-Path $work $pkg
$bin = Join-Path $stage 'bin'
$runtime = Join-Path $stage 'runtime'
$apps = Join-Path $stage 'apps'
$licenses = Join-Path $stage 'LICENSES'
New-Item -ItemType Directory -Path $bin, $runtime, $apps, $licenses -Force | Out-Null

Copy-Item -LiteralPath $runMidlet -Destination $bin
# javacall reads its configuration from the executable's own directory. Without it
# runMidlet.exe exits 0 having done nothing, and says why only through javacall_print,
# which is not stdout -- the first CI run installed nothing and reported success.
Copy-Item -LiteralPath (Join-Path (Split-Path -Parent $runMidlet) 'jwc_properties.ini') -Destination $bin
#
# The Visual C++ runtime is required, not shipped.
#
# MIDP builds with -MD, so runMidlet.exe imports VCRUNTIME140.dll. Microsoft's terms would
# let it sit beside the executable, but GPLv2 section 3 exempts system libraries from the
# source requirement only "unless that component itself accompanies the executable", and
# phoneME and micromidp are plain GPLv2 with no linking exception. So the package names what
# it needs (bin\requires.txt, MANIFEST.txt), micromidp.cmd checks for it before starting, and
# the user installs the Visual C++ Redistributable (x86). The api-ms-win-crt-* imports are
# the UCRT, which is part of Windows 10 and later.
#
$deps = & $dumpbin /nologo /dependents $runMidlet |
    ForEach-Object { $_.Trim() } | Where-Object { $_ -match '(?i)^[\w.-]+\.dll$' }
$crtDir = Get-ChildItem -LiteralPath (Join-Path $env:VCToolsRedistDir 'x86') -Directory |
    Where-Object { $_.Name -match '^Microsoft\.VC\d+\.CRT$' } | Select-Object -First 1
if (-not $crtDir) { throw "no x86 CRT under $env:VCToolsRedistDir" }
$requires = @($deps | Where-Object { Test-Path -LiteralPath (Join-Path $crtDir.FullName $_) -PathType Leaf })
Write-Text (Join-Path $bin 'requires.txt') $requires
Write-Host "imports: $($deps -join ', ')"
Write-Host "requires the Visual C++ Redistributable for: $($requires -join ', ') (not bundled)"

# Runtime storage, as run-phoneme-windows.ps1 initialises it.
Copy-Item -LiteralPath (Join-Path $midp 'appdb') -Destination $runtime -Recurse
Copy-Item -LiteralPath (Join-Path $midp 'lib') -Destination $runtime -Recurse
Copy-Item -LiteralPath (Join-Path $runtime 'lib\_policy.txt.FULL') -Destination (Join-Path $runtime 'lib\_policy.txt')
Copy-Item -LiteralPath (Join-Path $runtime 'lib\_function_groups.txt.FULL') `
    -Destination (Join-Path $runtime 'lib\_function_groups.txt')

#
# The applications. Samples from the Windows build, then the extra jars, for which a .jad is
# written from the jar's own manifest. Not AudioTest: the Windows build has USE_JSR_135=false,
# so every line it shows is a failure, which says nothing useful to somebody trying it out.
#
function Read-JarManifest([string]$Jar) {
    $zip = [IO.Compression.ZipFile]::OpenRead($Jar)
    try {
        $entry = $zip.GetEntry('META-INF/MANIFEST.MF')
        if (-not $entry) { throw "no manifest in $Jar" }
        $reader = New-Object IO.StreamReader($entry.Open())
        try { $text = $reader.ReadToEnd() } finally { $reader.Dispose() }
    } finally {
        $zip.Dispose()
    }
    $map = @{}
    foreach ($line in ($text -replace "`r", '' -replace "`n ", '') -split "`n") {
        $i = $line.IndexOf(':')
        if ($i -gt 0) { $map[$line.Substring(0, $i).Trim()] = $line.Substring($i + 1).Trim() }
    }
    return $map
}

$appList = @()
foreach ($s in @(
        @{ key = 'hello'; file = 'hello-midlet' },
        @{ key = 'text'; file = 'text' },
        @{ key = 'size'; file = 'size' },
        @{ key = 'rms'; file = 'rms' })) {
    foreach ($ext in @('jad', 'jar')) {
        Copy-Item -LiteralPath (Join-Path $sampleDir "$($s.file).$ext") -Destination $apps
    }
    $appList += @{ key = $s.key; jad = Join-Path $apps "$($s.file).jad"; jar = Join-Path $apps "$($s.file).jar" }
}
foreach ($jar in $extra) {
    $name = [IO.Path]::GetFileNameWithoutExtension($jar)
    $dest = Join-Path $apps "$name.jar"
    Copy-Item -LiteralPath $jar -Destination $dest
    $m = Read-JarManifest $dest
    foreach ($k in @('MIDlet-Name', 'MIDlet-Version', 'MIDlet-Vendor', 'MIDlet-1')) {
        if (-not $m.ContainsKey($k)) { throw "$jar has no $k in its manifest" }
    }
    $jad = Join-Path $apps "$name.jad"
    Write-Text $jad @(
        "MIDlet-Name: $($m['MIDlet-Name'])",
        "MIDlet-Version: $($m['MIDlet-Version'])",
        "MIDlet-Vendor: $($m['MIDlet-Vendor'])",
        "MIDlet-1: $($m['MIDlet-1'])",
        "MIDlet-Jar-URL: $name.jar",
        "MIDlet-Jar-Size: $((Get-Item -LiteralPath $dest).Length)",
        'MicroEdition-Profile: MIDP-2.0',
        'MicroEdition-Configuration: CLDC-1.1')
    $appList += @{ key = $name.ToLowerInvariant(); jad = $jad; jar = $dest }
}

# The way scripts/test-windows-interface.ps1 starts it: an explicit working directory, and
# stdout and stderr read separately. Push-Location would not do -- it moves PowerShell's
# location, not the process's current directory.
function Invoke-RunMidlet([string]$Exe, [string]$MidpHome, [string[]]$Arguments) {
    $info = New-Object Diagnostics.ProcessStartInfo
    $info.FileName = $Exe
    $info.WorkingDirectory = Split-Path -Parent $Exe
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.EnvironmentVariables['MIDP_HOME'] = $MidpHome.TrimEnd('\') + '\'
    [void]$info.EnvironmentVariables.Remove('MICROMIDP_TEST_DIR')
    $info.Arguments = ($Arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
    $p = New-Object Diagnostics.Process
    $p.StartInfo = $info
    [void]$p.Start()
    $out = $p.StandardOutput.ReadToEndAsync()
    $err = $p.StandardError.ReadToEndAsync()
    if (-not $p.WaitForExit(60000)) {
        $p.Kill()
        throw "runMidlet $($Arguments -join ' ') did not finish in 60 s"
    }
    return @{ out = $out.Result; err = $err.Result; code = $p.ExitCode }
}

# The build's own check first, so that a failure below is about packaging and not the build.
& (Join-Path $PSScriptRoot 'test-windows-interface.ps1')
if ($LASTEXITCODE -ne 0) { throw 'the Windows test interface smoke test failed on the build' }

$index = @()
foreach ($a in $appList) {
    $url = ([Uri]$a.jad).AbsoluteUri
    $r = Invoke-RunMidlet (Join-Path $bin 'runMidlet.exe') $runtime `
        @('-1', 'com.sun.midp.scriptutil.CommandLineInstaller', 'I', $url)
    $text = $r.out
    if ($r.code -ne 0 -or $text -notmatch 'installed, ID:\s*(\S+)') {
        Write-Host "--- stdout ---`n$($r.out)`n--- stderr ---`n$($r.err)"
        Write-Host "--- $bin"
        Get-ChildItem -LiteralPath $bin | ForEach-Object { Write-Host "  $($_.Name) $($_.Length)" }
        Write-Host "--- $(Split-Path -Parent $runMidlet)"
        Get-ChildItem -LiteralPath (Split-Path -Parent $runMidlet) | ForEach-Object { Write-Host "  $($_.Name) $($_.Length)" }
        throw "installing $($a.key) from $url failed (exit $($r.code))"
    }
    $id = $Matches[1]
    $class = ((Read-JarManifest $a.jar)['MIDlet-1'] -split ',')[2].Trim()
    $index += "$($a.key)`t$id`t$class"
    Write-Host "installed $($a.key) as suite $id ($class)"
}
Write-Text (Join-Path $bin 'apps.txt') $index

#
# Launcher.
#
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'release\micromidp.ps1') -Destination $bin
Write-Text (Join-Path $stage 'micromidp.cmd') @(
    '@echo off',
    'powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0bin\micromidp.ps1" %*',
    'if errorlevel 1 pause')

#
# Licences, source, manifest, checksums.
#
Copy-Item -LiteralPath (Join-Path $repoRoot 'LICENSE') -Destination (Join-Path $licenses 'micromidp-GPL-2.0.txt')
$pmLegal = Join-Path $licenses 'phoneME'
New-Item -ItemType Directory -Path $pmLegal -Force | Out-Null
Copy-Item -Path (Join-Path $repoRoot 'legal\*') -Destination $pmLegal
$planetLicense = Join-Path $repoRoot 'samples\planet-jump\LICENSE'
$starLicense = Join-Path $repoRoot 'samples\starraid\LICENSE'
if (-not (Test-Path -LiteralPath $planetLicense -PathType Leaf)) { $planetLicense = Join-Path $repoRoot 'games\planet-jump\LICENSE' }
if (-not (Test-Path -LiteralPath $starLicense -PathType Leaf)) { $starLicense = Join-Path $repoRoot 'content\StarRaidMIDlet.LICENSE' }
if (Test-Path -LiteralPath $planetLicense -PathType Leaf) {
    Copy-Item -LiteralPath $planetLicense -Destination (Join-Path $licenses 'PlanetJump-MIT.txt')
}
if (Test-Path -LiteralPath $starLicense -PathType Leaf) {
    Copy-Item -LiteralPath $starLicense -Destination (Join-Path $licenses 'StarRaid-MIT.txt')
}

$envLog = Join-Path $windowsOut 'logs\clean\environment.log'
$toolLines = @()
if (Test-Path -LiteralPath $envLog) {
    foreach ($line in Get-Content -LiteralPath $envLog) {
        if ($line -match '^(Visual Studio|MSVC tools|Windows SDK|Cygwin|GNU make|Java|javac): (.*)$') {
            $toolLines += "toolchain.$(($Matches[1] -replace ' ', '-').ToLowerInvariant())=$($Matches[2])"
        }
    }
}
$manifest = @(
    '# micromidp release manifest. key=value.',
    "package=$pkg",
    "version=$Version",
    'config=windows-x86',
    "source.commit=$sha",
    "source.date=$commitDate",
    "source.url=$RepoUrl/tree/$sha",
    "built.at=$([DateTime]::UtcNow.ToString('yyyy-MM-ddTHH:mm:ssZ'))",
    "built.host=$([Environment]::OSVersion.VersionString)",
    'effective.screen=240x320 (F3 rotates to 320x240)',
    'effective.vm=CLDC HI i386, x86 PE, started with -int (interpreter)',
    "runtime.imports=$($deps -join ' ')",
    "runtime.requires=$($requires -join ' ') (Visual C++ Redistributable x86; not bundled)"
) + $toolLines
foreach ($line in $index) {
    $f = $line -split "`t"
    $manifest += "app.$($f[0])=suite $($f[1]), $($f[2])"
}
Write-Text (Join-Path $stage 'MANIFEST.txt') $manifest

Write-Text (Join-Path $stage 'SOURCE.txt') @(
    'runMidlet.exe and the MIDP data in this package are built from micromidp, which includes',
    'phoneME, under the GNU General Public License version 2 (LICENSES\micromidp-GPL-2.0.txt).',
    'PlanetJump and StarRaid game sources and their notices are separately under the MIT License',
    '(LICENSES\PlanetJump-MIT.txt and LICENSES\StarRaid-MIT.txt), Copyright (c) 2026 ohayoyogi.',
    '',
    'The complete corresponding source is the commit this package names:',
    '',
    "  $RepoUrl/tree/$sha",
    '',
    'and is rebuilt with scripts\package-release-windows.ps1 (see docs\WINDOWS.md for the tools).')

$readme = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'release\README-windows.txt'), $utf8)
$readme = $readme.Replace('@PKG@', $pkg).Replace('@SHA@', $sha).Replace("`r`n", "`n").Replace("`n", "`r`n")
[IO.File]::WriteAllText((Join-Path $stage 'README.txt'), $readme, $utf8)

$sums = Get-ChildItem -LiteralPath $stage -Recurse -File |
    Sort-Object FullName |
    ForEach-Object {
        $rel = $_.FullName.Substring($stage.Length + 1).Replace('\', '/')
        "$(Get-Sha256 $_.FullName)  $rel"
    }
Write-Lf (Join-Path $stage 'SHA256SUMS') $sums

# Nothing that is not ours to put under the GPL goes in -- see "required, not shipped" above.
$dlls = @(Get-ChildItem -LiteralPath $stage -Recurse -File -Filter '*.dll')
if ($dlls.Count) { throw "the package would ship $($dlls.Name -join ', ')" }

$outDir = Join-Path $repoRoot 'out\release'
New-Item -ItemType Directory -Path $outDir -Force | Out-Null
$zip = Join-Path $outDir "$pkg.zip"
if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
# Entry by entry, not ZipFile.CreateFromDirectory: on .NET Framework (Windows PowerShell 5.1)
# that writes backslashes into entry names, which the zip format does not allow and which
# unzip elsewhere turns into files named "pkg\bin\runMidlet.exe".
$stream = [IO.File]::Open($zip, [IO.FileMode]::CreateNew)
$archive = New-Object IO.Compression.ZipArchive($stream, [IO.Compression.ZipArchiveMode]::Create)
try {
    Get-ChildItem -LiteralPath $stage -Recurse -File | Sort-Object FullName | ForEach-Object {
        $entry = "$pkg/" + $_.FullName.Substring($stage.Length + 1).Replace('\', '/')
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
            $archive, $_.FullName, $entry, [IO.Compression.CompressionLevel]::Optimal)
    }
} finally {
    $archive.Dispose()
    $stream.Dispose()
}
Write-Lf "$zip.sha256" @("$(Get-Sha256 $zip)  $pkg.zip")

#
# Run what was packaged, from somewhere else.
#
if (-not $SkipVerify) {
    & (Join-Path $PSScriptRoot 'release\verify-windows-package.ps1') -Zip $zip `
        -Evidence (Join-Path $work 'verify')
    if ($LASTEXITCODE -ne 0) { throw "the package did not pass verification" }
}

Write-Host ''
Get-Content -LiteralPath (Join-Path $stage 'MANIFEST.txt') | Where-Object { $_ -notmatch '^#' }
Write-Host ''
Write-Host "package: $zip"
Get-Content -LiteralPath "$zip.sha256"

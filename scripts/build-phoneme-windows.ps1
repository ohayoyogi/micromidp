[CmdletBinding()]
param(
    [ValidateSet('Build', 'CheckEnv')]
    [string]$Action = 'Build',

    [string]$JdkDir = 'C:\Apps\Java\jdk8u504-b01',

    [string]$CygwinRoot = '',

    # uv supplies Python 3 for generating the AudioTest MIDI resource.
    [string]$UvExe = 'uv',

    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repoRoot = Split-Path -Parent $PSScriptRoot
$windowsOutput = [IO.Path]::GetFullPath((Join-Path $repoRoot 'build\windows\i386'))
if ($Clean) {
    if ($Action -ne 'Build') {
        throw '-Clean is valid only with -Action Build.'
    }
    $expectedOutput = [IO.Path]::GetFullPath((Join-Path $repoRoot 'build\windows\i386'))
    if ($windowsOutput -cne $expectedOutput) {
        throw "Refusing to clean unexpected path: $windowsOutput"
    }
    if (Test-Path -LiteralPath $windowsOutput) {
        Remove-Item -LiteralPath $windowsOutput -Recurse -Force
        Write-Host "Removed rebuildable output: $windowsOutput"
    }
}
$vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path -LiteralPath $vswhere -PathType Leaf)) {
    throw "vswhere.exe was not found at $vswhere"
}

$vsInstall = (& $vswhere -latest -products '*' `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
    -property installationPath | Select-Object -First 1)
if (-not $vsInstall) {
    throw 'Visual Studio with the MSVC x86/x64 tools was not found.'
}
$vsInstall = $vsInstall.Trim()
$vcvars = Join-Path $vsInstall 'VC\Auxiliary\Build\vcvars32.bat'
if (-not (Test-Path -LiteralPath $vcvars -PathType Leaf)) {
    throw "vcvars32.bat was not found at $vcvars"
}

if (-not $CygwinRoot) {
    foreach ($key in @(
        'HKLM:\SOFTWARE\WOW6432Node\Cygwin\setup',
        'HKLM:\SOFTWARE\Cygwin\setup'
    )) {
        $item = Get-ItemProperty -LiteralPath $key -ErrorAction SilentlyContinue
        $property = if ($item) { $item.PSObject.Properties['rootdir'] } else { $null }
        $candidate = if ($property) { $property.Value } else { $null }
        if ($candidate) {
            $CygwinRoot = $candidate
            break
        }
    }
}
if (-not $CygwinRoot) {
    $CygwinRoot = 'C:\cygwin64'
}

$bash = Join-Path $CygwinRoot 'bin\bash.exe'
$cygpath = Join-Path $CygwinRoot 'bin\cygpath.exe'
foreach ($file in @($bash, $cygpath, (Join-Path $JdkDir 'bin\javac.exe'))) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Required file was not found: $file"
    }
}

# Capture the x86 developer environment without changing the user's persistent
# environment.  The Codex host can contain both Path and PATH entries, so select the
# uppercase PATH emitted by vcvars32 explicitly and pass one normalized POSIX PATH to
# Cygwin.
$environmentLines = & $env:ComSpec /d /c "call `"$vcvars`" >nul && set"
if ($LASTEXITCODE -ne 0) {
    throw "vcvars32.bat failed with exit code $LASTEXITCODE"
}

$vcPath = $null
foreach ($line in $environmentLines) {
    $separator = $line.IndexOf('=')
    if ($separator -le 0) {
        continue
    }
    $name = $line.Substring(0, $separator)
    $value = $line.Substring($separator + 1)
    if ($name -match '^(?i:path)$') {
        if ($value -match '(?i)\\VC\\Tools\\MSVC\\.*\\bin\\') {
            $vcPath = $value
        }
    } else {
        [Environment]::SetEnvironmentVariable($name, $value, 'Process')
    }
}
if (-not $vcPath) {
    throw 'vcvars32.bat did not emit PATH.'
}

$vcBin = Join-Path $env:VCToolsInstallDir 'bin\HostX86\x86'
$sdkBin = Join-Path $env:WindowsSdkVerBinPath 'x86'
$windowsPathEntries = @(
    (Join-Path $JdkDir 'bin'),
    $vcBin,
    $sdkBin,
    (Join-Path $CygwinRoot 'bin')
) + @($vcPath -split ';' | Where-Object { $_ })
$seen = @{}
$posixPathEntries = foreach ($entry in $windowsPathEntries) {
    $key = $entry.TrimEnd('\').ToLowerInvariant()
    if ($seen.ContainsKey($key)) {
        continue
    }
    $seen[$key] = $true
    $converted = & $cygpath -u $entry
    if ($LASTEXITCODE -ne 0) {
        throw "cygpath failed for $entry"
    }
    $converted
}

$env:MICROMIDP_WINDOWS_PATH = $posixPathEntries -join ':'
$uvCommand = Get-Command -Name $UvExe -CommandType Application -ErrorAction Stop
$env:MICROMIDP_UV = & $cygpath -u $uvCommand.Source
if ($LASTEXITCODE -ne 0) {
    throw "cygpath failed for uv: $($uvCommand.Source)"
}
$env:JDK8 = & $cygpath -u $JdkDir
$env:MICROMIDP_JDK8_WINDOWS = [IO.Path]::GetFullPath($JdkDir)
$env:MICROMIDP_MSVC_VERSION = $env:VCToolsVersion
$env:MICROMIDP_WINDOWS_SDK_VERSION = $env:WindowsSDKVersion.TrimEnd('\')
$env:MICROMIDP_VS_VERSION = $env:VSCMD_VER
$env:MICROMIDP_BUILD_KIND = if ($Clean) {
    'clean'
} elseif ($Action -eq 'Build') {
    'incremental'
} else {
    $Action.ToLowerInvariant()
}

$buildScript = & $cygpath -u (Join-Path $PSScriptRoot 'build-phoneme-windows.sh')
$arguments = @('--noprofile', '--norc', $buildScript)
if ($Action -eq 'CheckEnv') {
    $arguments += '--check-env'
}

Push-Location $repoRoot
try {
    & $bash @arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Windows phoneME build failed with exit code $LASTEXITCODE"
    }
} finally {
    Pop-Location
}

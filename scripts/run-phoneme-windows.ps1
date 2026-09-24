[CmdletBinding()]
param(
    [ValidateSet('Prepare', 'Install', 'List', 'Run', 'Manager')]
    [string]$Action = 'Run',

    [string]$RuntimeDir = '',

    [string]$SuiteId = '',

    [ValidateSet('hello', 'text', 'size', 'rms', 'audiotest')]
    [string]$Sample = 'hello',

    [switch]$Fresh
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $RuntimeDir) {
    $RuntimeDir = Join-Path $repoRoot 'build\windows\i386\runtime'
}
$runtimePath = [IO.Path]::GetFullPath($RuntimeDir)
$defaultRuntimePath = [IO.Path]::GetFullPath(
    (Join-Path $repoRoot 'build\windows\i386\runtime'))
$midpOutput = Join-Path $repoRoot 'build\windows\i386\midp'
$runMidlet = Join-Path $midpOutput 'bin\i386\runMidlet.exe'
$sampleDir = Join-Path $repoRoot 'build\windows\i386\sample'
$sampleJad = Join-Path $sampleDir ($(if ($Sample -eq 'hello') { 'hello-midlet.jad' } else { "$Sample.jad" }))
$sampleClass = @{ hello = 'HelloMIDlet'; text = 'TextMIDlet'; size = 'SizeMIDlet'; rms = 'RMSMIDlet'; audiotest = 'AudioTest' }[$Sample]
$logDir = Join-Path $repoRoot 'build\windows\i386\logs'

if ($Action -eq 'Run' -and $Sample -ne 'hello' -and -not $SuiteId) {
    throw 'Diagnostic Run requires -SuiteId from -Action List.'
}

foreach ($file in @(
    $runMidlet,
    (Join-Path $midpOutput 'appdb\_main.ks'),
    (Join-Path $midpOutput 'lib\_policy.txt.FULL')
)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Required build output was not found: $file"
    }
}

function Initialize-Runtime {
    param([switch]$Reset)

    if ($Reset -and (Test-Path -LiteralPath $runtimePath)) {
        if ($runtimePath -cne $defaultRuntimePath) {
            throw "-Fresh only removes the default generated runtime: $defaultRuntimePath"
        }
        Remove-Item -LiteralPath $runtimePath -Recurse -Force
        Write-Host "Removed generated runtime: $runtimePath"
    }

    $mainKeyStore = Join-Path $runtimePath 'appdb\_main.ks'
    if (-not (Test-Path -LiteralPath $mainKeyStore -PathType Leaf)) {
        New-Item -ItemType Directory -Path $runtimePath -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $midpOutput 'appdb') `
            -Destination $runtimePath -Recurse
        Copy-Item -LiteralPath (Join-Path $midpOutput 'lib') `
            -Destination $runtimePath -Recurse
        # The build installs every policy variant but does not select one. The Win32
        # runtime looks for the unsuffixed names; use the configuration that was built.
        Copy-Item -LiteralPath (Join-Path $runtimePath 'lib\_policy.txt.FULL') `
            -Destination (Join-Path $runtimePath 'lib\_policy.txt')
        Copy-Item -LiteralPath (Join-Path $runtimePath 'lib\_function_groups.txt.FULL') `
            -Destination (Join-Path $runtimePath 'lib\_function_groups.txt')
        Write-Host "Initialized runtime storage: $runtimePath"
    }
}

function Invoke-RunMidlet {
    param(
        [string[]]$Arguments,
        [string]$LogName
    )

    New-Item -ItemType Directory -Path $logDir -Force | Out-Null
    # getMidpHome appends appdb/lib directly, so MIDP_HOME must end in a separator.
    $env:MIDP_HOME = $runtimePath.TrimEnd('\') + '\'
    Push-Location (Split-Path -Parent $runMidlet)
    try {
        & $runMidlet @Arguments 2>&1 |
            Tee-Object -FilePath (Join-Path $logDir $LogName)
        $exitCode = $LASTEXITCODE
    } finally {
        Pop-Location
    }
    if ($exitCode -ne 0) {
        throw "runMidlet.exe exited with code $exitCode"
    }
}

Initialize-Runtime -Reset:$Fresh

switch ($Action) {
    'Prepare' {
        Write-Host 'Runtime is ready.'
    }
    'Install' {
        if (-not (Test-Path -LiteralPath $sampleJad -PathType Leaf)) {
            throw "Sample JAD was not found: $sampleJad"
        }
        $jadUrl = ([Uri]([IO.Path]::GetFullPath($sampleJad))).AbsoluteUri
        Invoke-RunMidlet `
            -Arguments @('-1', 'com.sun.midp.scriptutil.CommandLineInstaller',
                         'I', $jadUrl) `
            -LogName 'runtime-install.log'
        $installLog = Get-Content -LiteralPath (Join-Path $logDir 'runtime-install.log') -Raw
        if ($installLog -notmatch 'successfully installed|succesfully installed') {
            throw 'The installer did not report a successful installation.'
        }
    }
    'List' {
        Invoke-RunMidlet `
            -Arguments @('-1', 'com.sun.midp.scriptutil.SuiteLister') `
            -LogName 'runtime-list.log'
    }
    'Run' {
        Write-Host "Running $Sample; use the sample's Exit command or 0 where documented."
        $arguments = if ($SuiteId) {
            @($SuiteId, $sampleClass)
        } else {
            @('-ordinal', '1', $sampleClass)
        }
        Invoke-RunMidlet -Arguments $arguments -LogName 'runtime-run.log'
    }
    'Manager' {
        Write-Host 'The application manager is open; use the window controls to exit.'
        Invoke-RunMidlet -Arguments @('manager') -LogName 'runtime-manager.log'
    }
}

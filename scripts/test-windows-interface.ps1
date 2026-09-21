#requires -Version 5.1
[CmdletBinding()]
param(
    [string]$RunMidlet = '',
    [string]$OutputRoot = '',
    [ValidateRange(1, 60)][int]$TimeoutSec = 10,
    [switch]$Interpret,
    [ValidateSet('Smoke', 'EarlyExit', 'StartupTimeout', 'ResponseTimeout')]
    [string]$Scenario = 'Smoke'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not $RunMidlet) { $RunMidlet = Join-Path $repoRoot 'build/windows/i386/midp/bin/i386/runMidlet.exe' }
if (-not $OutputRoot) { $OutputRoot = Join-Path $repoRoot 'build/windows/i386/test-interface' }
$exe = [IO.Path]::GetFullPath($RunMidlet)
$runDir = Join-Path ([IO.Path]::GetFullPath($OutputRoot)) ([Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $runDir -Force | Out-Null
$runtimePath = Join-Path $runDir 'runtime'
$clock = [Diagnostics.Stopwatch]::StartNew()
$proc = $null
$streams = @()
$copies = @()
$started = $false
$phase = 'prepare'
$sequence = 0
$result = [ordered]@{
    ok = $false; failure = $null; reason = ''; scenario = $Scenario
    vm = $(if ($Interpret) { 'interpreter' } else { 'default' })
    runDir = $runDir; pid = $null; exitCode = $null
    timingsMs = [ordered]@{}; commands = @(); checks = @()
}

function Assert-True([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw [InvalidOperationException]::new($Message) }
}
function ConvertTo-NativeArgument([string]$Value) {
    # .NET Framework has Arguments, not ArgumentList. Quote using Windows CRT
    # rules: double backslashes before quotes and before the closing quote.
    '"' + (($Value -replace '(\\*)"', '$1$1\"') -replace '(\\+)$', '$1$1') + '"'
}
function Start-Child([string[]]$ChildArguments, [string]$Name, [bool]$Control) {
    $info = [Diagnostics.ProcessStartInfo]::new()
    $info.FileName = $exe
    $info.WorkingDirectory = Split-Path -Parent $exe
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.EnvironmentVariables['MIDP_HOME'] = $runtimePath.TrimEnd('\') + '\'
    [void]$info.EnvironmentVariables.Remove('MICROMIDP_TEST_DIR')
    if ($Control) { $info.EnvironmentVariables['MICROMIDP_TEST_DIR'] = $runDir }
    $info.Arguments = ($ChildArguments | ForEach-Object { ConvertTo-NativeArgument $_ }) -join ' '
    $script:proc = [Diagnostics.Process]::new()
    $script:proc.StartInfo = $info
    $script:started = $proc.Start()
    Assert-True $started 'process did not start'
    # Raw asynchronous copies need no PowerShell callback/runspace. A one-byte
    # FileStream buffer makes each received log chunk immediately readable.
    $script:streams = @()
    foreach ($suffix in @('stdout', 'stderr')) {
        $script:streams += [IO.FileStream]::new((Join-Path $runDir "$Name.$suffix.log"),
            [IO.FileMode]::Create, [IO.FileAccess]::Write, [IO.FileShare]::ReadWrite,
            1, [IO.FileOptions]::Asynchronous)
    }
    $script:copies = @($proc.StandardOutput.BaseStream.CopyToAsync($streams[0]),
                      $proc.StandardError.BaseStream.CopyToAsync($streams[1]))
}
function Close-Child {
    if ($started -and -not $proc.HasExited) {
        # Kill only the exact process object created by this invocation.
        $proc.Kill()
        if (-not $proc.WaitForExit(2000)) { throw 'owned process did not exit after termination' }
    }
    foreach ($copy in $copies) {
        if (-not $copy.Wait(2000)) { throw 'log drain deadline exceeded' }
    }
    foreach ($stream in $streams) { $stream.Dispose() }
    if ($null -ne $proc) { $proc.Dispose() }
    $script:proc = $null; $script:started = $false
    $script:streams = @(); $script:copies = @()
}
function Wait-For([scriptblock]$Predicate, [string]$Description, [int]$Milliseconds = 3000) {
    $deadline = $clock.ElapsedMilliseconds + $Milliseconds
    do {
        if (& $Predicate) { return }
        if ($proc.HasExited) {
            throw [InvalidOperationException]::new("process exited ($($proc.ExitCode)) while waiting for $Description")
        }
        if ($clock.ElapsedMilliseconds -ge $deadline) {
            throw [TimeoutException]::new("deadline exceeded: $Description")
        }
        Start-Sleep -Milliseconds 20
    } while ($true)
}
function Read-SharedText([string]$Path) {
    $file = [IO.FileStream]::new($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read,
        ([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
    $reader = [IO.StreamReader]::new($file)
    try { $reader.ReadToEnd() } finally { $reader.Dispose() }
}
function Get-State {
    $path = Join-Path $runDir 'state.json'
    if (Test-Path -LiteralPath $path) { Read-SharedText $path | ConvertFrom-Json }
}
function Read-AppLog {
    $path = Join-Path $runDir 'app.stdout.log'
    if (Test-Path -LiteralPath $path) { Read-SharedText $path } else { '' }
}
function Send-Command([string]$Body, [switch]$AllowRejection, [switch]$InvalidFilename) {
    $script:sequence++
    $id = '{0:d8}' -f $sequence
    $name = if ($InvalidFilename) { 'invalid' } else { $id }
    $tmp = Join-Path $runDir "command-$name.tmp"
    [IO.File]::WriteAllText($tmp, $Body + "`n", [Text.Encoding]::ASCII)
    [IO.File]::Move($tmp, (Join-Path $runDir "command-$name.cmd"))
    $path = Join-Path $runDir "response-$id.json"
    $begin = $clock.ElapsedMilliseconds
    Wait-For { Test-Path -LiteralPath $path } "response to $Body"
    $reply = Read-SharedText $path | ConvertFrom-Json
    $result.commands += [ordered]@{ id = $id; body = $Body; elapsedMs = $clock.ElapsedMilliseconds - $begin; ok = $reply.ok }
    if (-not $AllowRejection) { Assert-True $reply.ok "command rejected: $($reply.detail)" }
    $reply | Add-Member -NotePropertyName id -NotePropertyValue $id
    return $reply
}
function Verify-Snapshot($Reply, [int]$Width, [int]$Height) {
    $path = Join-Path $runDir "frame-$($Reply.id).ppm"
    $bytes = [IO.File]::ReadAllBytes($path)
    $header = [Text.Encoding]::ASCII.GetBytes("P6`n$Width $Height`n255`n")
    Assert-True ($bytes.Length -eq $header.Length + $Width * $Height * 3) 'snapshot size mismatch'
    for ($i = 0; $i -lt $header.Length; $i++) { Assert-True ($bytes[$i] -eq $header[$i]) 'snapshot dimensions mismatch' }
}

try {
    Assert-True (Test-Path -LiteralPath $exe -PathType Leaf) "missing executable: $exe"
    $midp = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $exe))
    New-Item -ItemType Directory -Path $runtimePath -Force | Out-Null
    foreach ($name in @('appdb', 'lib')) {
        Copy-Item -LiteralPath (Join-Path $midp $name) -Destination $runtimePath -Recurse
    }
    foreach ($name in @('_policy.txt', '_function_groups.txt')) {
        Copy-Item -LiteralPath (Join-Path $runtimePath "lib/$name.FULL") -Destination (Join-Path $runtimePath "lib/$name")
    }
    $jad = Join-Path (Split-Path -Parent $midp) 'sample/hello-midlet.jad'
    Assert-True (Test-Path -LiteralPath $jad) 'build the Windows Hello sample first'
    $phase = 'install'
    Start-Child @('-1', 'com.sun.midp.scriptutil.CommandLineInstaller', 'I', ([Uri]$jad).AbsoluteUri) 'install' $false
    if (-not $proc.WaitForExit($TimeoutSec * 1000)) { throw [TimeoutException]::new('installer deadline exceeded') }
    Assert-True ($proc.ExitCode -eq 0) "installer exited $($proc.ExitCode)"
    Close-Child
    Assert-True (([IO.File]::ReadAllText((Join-Path $runDir 'install.stdout.log'))) -match 'succes[s]?fully installed') 'installer did not report success'
    $result.timingsMs.install = $clock.ElapsedMilliseconds

    $phase = 'startup'
    $arguments = @('-ordinal', '1', 'HelloMIDlet')
    if ($Interpret) { $arguments = @('-int') + $arguments }
    if ($Scenario -eq 'EarlyExit') { $arguments = @('help') }
    $begin = $clock.ElapsedMilliseconds
    Start-Child $arguments 'app' ($Scenario -ne 'StartupTimeout')
    $result.pid = $proc.Id
    Wait-For { $s = Get-State; $null -ne $s -and $s.ready } 'interface ready' ($TimeoutSec * 1000)
    Wait-For { (Read-AppLog) -match 'MIDLET_STARTED status is JAVACALL_OK' } 'MIDlet started' ($TimeoutSec * 1000)
    Wait-For { $s = Get-State; $null -ne $s -and $s.frame -gt 0 } 'first frame' ($TimeoutSec * 1000)
    $result.timingsMs.startup = $clock.ElapsedMilliseconds - $begin
    $result.checks += 'interface-ready', 'midlet-started', 'first-frame'
    $phase = 'commands'
    if ($Scenario -eq 'ResponseTimeout') { $null = Send-Command 'status' -InvalidFilename }
    $null = Send-Command 'status'
    $before = Get-State
    $snap = Send-Command 'snapshot'
    Verify-Snapshot $snap $before.width $before.height
    $result.checks += 'portrait-snapshot'
    foreach ($code in @(49, -1)) {
        foreach ($event in @('pressed', 'repeated', 'released')) {
            $null = Send-Command "key $code $event"
            $pattern = 'KEY_' + $event.ToUpperInvariant() + ' code=' + $code + '(?:\s|$)'
            Wait-For { (Read-AppLog) -match $pattern } "Java $event $code"
        }
    }
    $result.checks += 'java-press-repeat-release'
    $null = Send-Command 'rotate'
    Wait-For { $s = Get-State; $s.width -eq $before.height -and $s.height -eq $before.width } 'landscape frame'
    $snap = Send-Command 'snapshot'
    Verify-Snapshot $snap $before.height $before.width
    $result.checks += 'rotation', 'landscape-snapshot'
    foreach ($body in @('not-a-command', "status`nshutdown", 'key 49 pressed extra', 'key 999 pressed')) {
        $bad = Send-Command $body -AllowRejection
        Assert-True (-not $bad.ok -and $bad.detail -eq 'malformed-command') 'invalid command accepted'
    }
    $result.checks += 'malformed-command-rejection'
    $phase = 'shutdown'
    $null = Send-Command 'shutdown'
    if (-not $proc.WaitForExit(5000)) { throw [TimeoutException]::new('shutdown deadline exceeded') }
    $result.exitCode = $proc.ExitCode
    Assert-True ($proc.ExitCode -eq 0) "nonzero exit: $($proc.ExitCode)"
    # Drain before checking final lifecycle output.
    Close-Child
    Assert-True ((Read-AppLog) -match 'MIDLET_SHUTDOWN status is JAVACALL_OK') 'missing MIDlet shutdown notification'
    $result.checks += 'normal-exit'
    $result.ok = $true; $result.reason = 'completed'
} catch {
    $result.reason = $_.Exception.Message
    $result.failure = if ($_.Exception -is [TimeoutException]) { 'timeout' } else { 'assertion-or-setup' }
    if ($started -and $proc.HasExited) {
        $result.exitCode = $proc.ExitCode
        $result.failure = 'crash-or-early-exit'
    }
} finally {
    try { Close-Child } catch { $result.ok = $false; $result.cleanupError = $_.Exception.Message }
    $result.phase = $phase
    $result.timingsMs.total = $clock.ElapsedMilliseconds
    $result | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $runDir 'summary.json') -Encoding UTF8
}
Write-Output ($result | ConvertTo-Json -Depth 6)
if (-not $result.ok) { exit 1 }

# 移行候補をWindows/MSVCで検証する

phoneMEソース直接管理への移行候補を、ネイティブWindows上でクリーンビルドし、
Win32フロントエンドの起動・描画・入力・終了を確認する手順です。通常の利用方法と必要な
ソフトウェアは [Windowsで試す](WINDOWS.md) を、既知の警告と構成は
[Windowsビルドの詳細](WINDOWS-REFERENCE.md) を参照してください。

検証は既存checkoutやWSL上の作業木を使わず、Windowsのローカルファイルシステムへ作った
新規cloneで行います。検証責任者から指定された候補SHAを使い、ブランチ名だけで合否を記録
しないでください。

## 1. 候補を独立checkoutする

PowerShell 7を開き、書き込み可能な短いパスへcloneします。

```powershell
cd C:\src
git clone --branch migration/phoneme-direct --single-branch `
  https://github.com/ohayoyogi/micromidp.git micromidp-phoneme-direct
cd micromidp-phoneme-direct

$expected = '<検証責任者から指定された40桁のcandidate SHA>'
$actual = (git rev-parse HEAD).Trim()
if ($actual -ne $expected) {
    throw "candidate mismatch: expected $expected, checked out $actual"
}
if (git status --porcelain) {
    throw 'fresh checkout is not clean'
}
```

検証中にremoteブランチが更新されても、checkout済みの `$actual` は変わりません。

## 2. 証跡フォルダと環境を用意する

JDK 8とCygwinのパスを実際のインストール先へ変更します。Visual StudioにはMSVC x86/x64
C++ toolsとWindows SDKが必要です。

```powershell
$jdkDir = 'C:\Apps\Java\jdk8u504-b01'
$cygwinDir = 'C:\cygwin64'
$runId = (Get-Date).ToUniversalTime().ToString('yyyyMMddTHHmmssZ')
$evidence = Join-Path $PWD "build\validation\windows-$runId"
New-Item -ItemType Directory -Path $evidence -Force | Out-Null

$actual | Set-Content (Join-Path $evidence 'candidate-sha.txt')
git status --short --branch | Set-Content (Join-Path $evidence 'git-status-before.txt')
Start-Transcript -Path (Join-Path $evidence 'session.txt')
```

## 3. 環境検査とクリーンビルドを行う

```powershell
pwsh -File .\scripts\build-phoneme-windows.ps1 `
  -Action CheckEnv -JdkDir $jdkDir -CygwinRoot $cygwinDir

pwsh -File .\scripts\build-phoneme-windows.ps1 `
  -Action Build -Clean -JdkDir $jdkDir -CygwinRoot $cygwinDir
```

`-Clean`が削除するのは、この新規clone内の再生成可能な `build\windows\i386` だけです。
最後までエラーなく終了し、少なくとも次が生成されることを確認します。

```powershell
$required = @(
    'build\windows\i386\midp\bin\i386\runMidlet.exe',
    'build\windows\i386\sample\hello-midlet.jad'
)
foreach ($file in $required) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "missing build output: $file"
    }
}
```

## 4. 空の保存領域へインストールして実行する

```powershell
pwsh -File .\scripts\run-phoneme-windows.ps1 -Action Install -Fresh
pwsh -File .\scripts\run-phoneme-windows.ps1 -Action List
```

一覧に出たHello MIDletのsuite IDを指定します。次はIDが2だった場合です。

```powershell
pwsh -File .\scripts\run-phoneme-windows.ps1 -Action Run -SuiteId 2
```

実画面で次を一つずつ確認します。

- `Hello, MIDP!` と `Key: none` が表示される
- `5`で `Key: 5` に変わる
- カーソルキーとEnterが反応する
- 縦画面は240x320で、F3後は320x240になる
- `0`で終了し、PowerShellへエラーなく戻る

Windows版はGDIフォントと専用スキンを使うため、176x220向けの配置や実機フォントの合否には
使いません。F1/F2はWin32側でSOFT1/SOFT2へ割り当てられていますが、Commandを登録していない
このHello MIDletではイベントがUIコマンド層に処理され、`Key:` 表示へ届きません。F1/F2の
合否にはCommandを登録した別の入力テストを使う必要があります。
現在の診断セットでは、[診断MIDletの手順](DIAGNOSTICS.md)に従ってTextを起動し、
F1/F2それぞれのCommand表示を確認できます。Size、RMS、AudioTestのJARと期待結果も
同手順にあります。候補SHAに診断セットが含まれる場合はこの手順を追加し、
古いHelloの結果と新たに確認した診断結果を分けて記録してください。

## 5. 証跡を確定する

```powershell
Copy-Item build\windows\i386\logs (Join-Path $evidence 'logs') -Recurse
git status --short --branch | Set-Content (Join-Path $evidence 'git-status-after.txt')
Stop-Transcript
Write-Host "evidence: $evidence"
```

表示を確認できるスクリーンショットも同じ証跡フォルダへ保存してください。報告には候補SHA、
検証日時、Windows・Visual Studio・MSVC・SDK・JDK・Cygwinの各バージョン、確認項目の結果、
`session.txt`、`logs/`、スクリーンショットを含めます。警告だけで終了した場合と、ビルドまたは
実行が失敗した場合を分けて記録してください。実行環境の情報を含む生ログはローカルに保管し、
公開PRには承認者、候補SHA、環境の概要、確認範囲、結果だけを記載します。

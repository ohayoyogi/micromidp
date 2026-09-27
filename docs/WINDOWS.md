# Windowsでサンプルを動かす

phoneMEのWin32フロントエンドをビルドし、Hello MIDletを表示してキー入力を試します。
追加のマイコンは不要です。以下はリポジトリのルートでWindows標準のPowerShell 5.1から実行できます。
入力・画面・音声・RMSの詳細な診断は[診断手順](DIAGNOSTICS.md)を参照してください。

## ビルドせずに試す（配布パッケージ）

現在、公開済みの Release はありません。今すぐ試す場合は下のソースビルド手順を使います。
以下はパッケージ公開後の手順です。

Windows版は、部品を買う前に中身を見るための**補助**です。フロントエンドは上流phoneMEのエミュレータで、
マイコン版とは文字の見た目などが異なります（[PCと実機の違い](DESKTOP.md)）。

1. **Microsoft Visual C++ 再頒布可能パッケージ（Visual Studio 2015-2022、x86版）** を入れます。
   64bitのWindowsでもx86版が必要です（https://aka.ms/vs/17/release/vc_redist.x86.exe ）。
   GPLv2の都合でパッケージには同梱していません（[配布パッケージの作り方](RELEASE.md)）。
2. [Releases](https://github.com/ohayoyogi/micromidp/releases) の `micromidp-<版>-windows-x86.zip` を、
   **書き込みができるフォルダ**（例: ドキュメント）に展開します。セーブデータは展開したフォルダの `runtime\` に保存されます。
3. `micromidp.cmd` をダブルクリックすると PlanetJump が起動します。

ほかの同梱アプリは、コマンドプロンプトで名前を付けて起動します。

```bat
micromidp.cmd hello
micromidp.cmd text
micromidp.cmd size
micromidp.cmd rms
micromidp.cmd list
```

キーは下の「[画面サイズとキー](#画面サイズとキー)」と同じです。VMはインタプリタ（`-int`）で動きます。

| 表示されること | 対処 |
|---|---|
| `Missing: VCRUNTIME140.dll` と入手先 | 手順 1 の x86 版を入れる（x64 版だけでは足りない） |
| `Cannot write to ...\runtime.` | 書き込みができるフォルダ（Program Files の下以外）へ展開し直す |
| `Unknown application` | `micromidp.cmd list` で名前を確かめる |

以下は、ソースからビルドして動かす手順です。

## 必要なもの

- Git、Windows PowerShell 5.1（標準搭載）。PowerShell 7も使用可能です。
- Visual StudioのMSVC x86/x64 C++ツールとWindows SDK
- Cygwin：Bash、GNU Make、find、sed、awk、grep、diff、tarなどのPOSIXツール
- JDK 8（64-bit版も使用可能）
- uv（PATHに追加）

確認済みのバージョンと構成の詳細は [Windowsビルドの記録](WINDOWS-REFERENCE.md) にあります。
VMと補助ツールは32-bit x86としてビルドします。
AudioTestのMIDIは `uv run --no-project --managed-python --python 3 python` で生成します。
Pythonはuvが管理するため、個別のPython実行ファイルの指定は不要です。初回はPythonの取得に
ネットワーク接続が必要になることがあります。uvがPATHにない場合は、ビルドコマンドへ
`-UvExe 'C:\tools\uv.exe'` のように実在するパスを指定します。

PowerShell 7を使う場合は、以下の`powershell.exe`を`pwsh`に置き換えられます。
実行ポリシーがRestrictedでローカルのスクリプトも拒否される場合は、環境の管理方針で
許可される範囲で、起動引数に`-ExecutionPolicy RemoteSigned`を追加してください。
これはそのプロセスだけの指定で、端末全体の設定は変更しません。

## 1. ソースを取得する

```powershell
git clone https://github.com/ohayoyogi/micromidp.git
cd micromidp
```

既に取得している場合は、そのリポジトリのルートへ移動します。

## 2. 環境を確認し、ビルドする

JDKとCygwinのパスを、自分のインストール先に合わせて変更してください。

```powershell
$jdkDir = 'C:\Apps\Java\jdk8u504-b01'
$cygwinDir = 'C:\cygwin64'
powershell.exe -NoProfile -File .\scripts\build-phoneme-windows.ps1 -Action CheckEnv -JdkDir $jdkDir -CygwinRoot $cygwinDir
powershell.exe -NoProfile -File .\scripts\build-phoneme-windows.ps1 -Action Build -JdkDir $jdkDir -CygwinRoot $cygwinDir
```

各コマンドが成功してから次へ進んでください。phoneME ソースと microMIDP の変更は
このリポジトリに含まれます。ビルドするとランタイムとサンプルが
`build/windows/i386/` に生成されます。

## 3. サンプルをインストールして起動する

```powershell
powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action Install
powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action List
```

一覧のHello MIDletのsuite IDを指定して起動します。次はIDが2の場合です。

```powershell
powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action Run -SuiteId 2
```

サンプルだけを初めてインストールした環境では、`-Action Run` だけでも起動できます。
`Install`と`Run`は既定ではHelloを使います。`-Sample text|size|rms|audiotest`で診断MIDletを選べます。

## 成功時の画面と操作

電話機型のウィンドウに `Hello, MIDP!` と `Key: none` が表示されます。
画面上の電話機の **5** を押すと `Key: 5` に変わり、**0** を押すと終了します。
起動・描画・入力・終了の確認記録は [対応状況](STATUS.md) を参照してください。

## 画面サイズとキー

画面は縦240×320、F3で横320×240になります。176×220向けのレイアウトはlibretro検証フロントエンドと実機で確認してください。矢印キーは方向、Enterは決定、F1/F2はソフトキーです。数字キーも利用できます。完全な割り当てとマルチタップの確認範囲は [入力仕様](WINDOWS-REFERENCE.md#主要-7-キーと-12-キー) を参照してください。

## うまくいかない場合

| 症状 | 確認すること |
|---|---|
| `Required file was not found` | JDK/Cygwinのパスとインストール内容。CheckEnvから再確認 |
| Visual Studioが見つからない | MSVC x86/x64 C++ツールとWindows SDKの追加 |
| `Required build output was not found` | Buildが正常終了したか |
| 起動するsuiteが違う・起動しない | ListのHello MIDletのIDをRunに指定 |
| 実機と文字の配置が違う | WindowsはGDIフォントを使用。[PCと実機の違い](DESKTOP.md) を確認 |

ログは `build/windows/i386/logs/` にあります。
再ビルドは同じBuildコマンドで行えます。`-Clean` はビルド出力、
`Install -Fresh` は既定の実行用保存領域を削除して作り直すため、通常の手順では不要です。
# Windows test interface

See [WINDOWS-TEST-INTERFACE.md](WINDOWS-TEST-INTERFACE.md) for the opt-in
bounded native controller and protocol.

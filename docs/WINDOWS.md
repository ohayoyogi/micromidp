# Windows でサンプルを動かす

Windows 上で phoneME の Win32 フロントエンドを使い、マイコンなしで MIDlet の表示とキー入力を試す手順です。
配布パッケージからそのまま試す方法と、ソースからビルドする方法の 2 通りがあります。
入力・画面・音声・RMS の詳細な診断は [診断手順](DIAGNOSTICS.md) を参照してください。

## ビルドせずに試す（配布パッケージ）

配布物の公開状況は [配布構成](DISTRIBUTION.md) を参照してください。
Windows 版は部品を買う前に動作範囲を確認するための補助構成です。上流 phoneME のエミュレータを使うため、フォントの見た目などはマイコン版と異なります（[PC と実機の違い](DESKTOP.md)）。

1. **Microsoft Visual C++ 再頒布可能パッケージ（Visual Studio 2015-2022、x86 版）** をインストールします。
   64-bit の Windows でも x86 版が必要です（https://aka.ms/vs/17/release/vc_redist.x86.exe ）。
   GPLv2 の都合によりパッケージには同梱していません（[配布パッケージの作り方](RELEASE.md)）。
2. [Releases](https://github.com/ohayoyogi/micromidp/releases) の `micromidp-<版>-windows-x86.zip` を、**書き込み可能なフォルダ**（例: ドキュメント）に展開します。セーブデータは展開先の `runtime\` に保存されます。
3. `micromidp.cmd` をダブルクリックすると PlanetJump が起動します。

ほかの同梱アプリは、コマンドプロンプトで名前を指定して起動します。

```bat
micromidp.cmd hello
micromidp.cmd text
micromidp.cmd size
micromidp.cmd rms
micromidp.cmd list
```

キー割り当ては下の「[画面サイズとキー](#画面サイズとキー)」と同じです。VM はインタプリタ（`-int`）で動作します。

| 表示されるメッセージ | 対処 |
|---|---|
| `Missing: VCRUNTIME140.dll` と入手先 | 手順 1 の x86 版ランタイムを入れる（x64 版のみでは不可） |
| `Cannot write to ...\runtime.` | 書き込み可能なフォルダ（`Program Files` 以外）へ展開し直す |
| `Unknown application` | `micromidp.cmd list` で指定できるアプリ名を確認する |

## ソースからビルドして試す

以下のコマンドはリポジトリのルートで Windows 標準の PowerShell 5.1 から実行できます（PowerShell 7 では `powershell.exe` を `pwsh` に置き換えられます）。

実行ポリシーが `Restricted` でローカルスクリプトが拒否される場合は、環境の管理方針で許可される範囲で引数に `-ExecutionPolicy RemoteSigned` を追加してください（そのプロセスにのみ適用され、端末全体の設定は変わりません）。

### 必要なもの

- Git、Windows PowerShell 5.1（または PowerShell 7）
- Visual Studio の MSVC x86/x64 C++ ツールと Windows SDK
- Cygwin（Bash、GNU Make、`find`、`sed`、`awk`、`grep`、`diff`、`tar` などの POSIX ツール）
- JDK 8（64-bit 版も使用可能）
- uv（`PATH` に追加。未追加の場合はビルド時に `-UvExe 'C:\tools\uv.exe'` のように実パスを指定）

確認済みのバージョンと構成の詳細は [Windows ビルドの記録](WINDOWS-REFERENCE.md) を参照してください。
VM と補助ツールは 32-bit x86 としてビルドします。AudioTest の MIDI 生成には uv 管理の Python 3（`uv run --no-project --managed-python --python 3 python`）を使うため、初回は Python 取得のためネットワーク接続が必要になることがあります。

### 1. ソースを取得する

```powershell
git clone https://github.com/ohayoyogi/micromidp.git
cd micromidp
```

既に取得済みの場合はリポジトリのルートへ移動します。

### 2. 環境を確認し、ビルドする

JDK と Cygwin のパスを実際のインストール先に合わせて実行してください。

```powershell
$jdkDir = 'C:\Apps\Java\jdk8u504-b01'
$cygwinDir = 'C:\cygwin64'
powershell.exe -NoProfile -File .\scripts\build-phoneme-windows.ps1 -Action CheckEnv -JdkDir $jdkDir -CygwinRoot $cygwinDir
powershell.exe -NoProfile -File .\scripts\build-phoneme-windows.ps1 -Action Build -JdkDir $jdkDir -CygwinRoot $cygwinDir
```

各コマンドが成功してから次へ進んでください。phoneME ソースと microMIDP の変更はこのリポジトリに含まれており、ビルドするとランタイムとサンプルが `build/windows/i386/` に生成されます。

### 3. サンプルをインストールして起動する

```powershell
powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action Install
powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action List
```

一覧に表示された Hello MIDlet の suite ID を指定して起動します（以下は ID が 2 の例）。

```powershell
powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action Run -SuiteId 2
```

サンプルだけを初めてインストールした環境では `-Action Run` のみでも起動できます。
`Install` と `Run` の既定サンプルは Hello で、`-Sample text|size|rms|audiotest` を指定すると診断 MIDlet を選べます。

### 成功時の画面と操作

電話機型のウィンドウに `Hello, MIDP!` と `Key: none` が表示されます。
画面上の電話機の **5** を押すと `Key: 5` に変わり、**0** を押すと終了します。確認済みの範囲は [対応状況](STATUS.md) を参照してください。

## 画面サイズとキー

- **画面サイズ**: 縦 240×320、`F3` で横 320×240 に切り替わります（176×220 向けのレイアウトは libretro 検証フロントエンドや実機で確認してください）。
- **キー**: 矢印キー＝方向、`Enter`＝決定、`F1` / `F2`＝左右ソフトキー、数字キーも利用できます。完全な割り当てとマルチタップの確認範囲は [入力仕様](WINDOWS-REFERENCE.md#主要-7-キーと-12-キー) を参照してください。

## うまくいかない場合

| 症状 | 確認すること |
|---|---|
| `Required file was not found` | JDK / Cygwin のパスと導入ツールを確認し、`CheckEnv` から再実行する |
| Visual Studio が見つからない | MSVC x86/x64 C++ ツールと Windows SDK を追加する |
| `Required build output was not found` | `Build` が正常終了しているか確認する |
| 起動する suite が違う・起動しない | `List` に出た Hello MIDlet の suite ID を `Run` に指定する |
| 実機と文字の配置が違う | Windows は GDI フォントを使用（[PC と実機の違い](DESKTOP.md) を参照） |

ログは `build/windows/i386/logs/` に出力されます。
再ビルドは同じ `Build` コマンドで行えます。`-Clean` はビルド出力を削除し、`Install -Fresh` は実行用保存領域を作り直すため、通常の手順では不要です。

## 自動テスト（Windows test interface）

入力・回転・描画・終了を自動検証するオプトインのテスト用インターフェースについては [Windows 自動テスト](WINDOWS-TEST-INTERFACE.md) を参照してください。

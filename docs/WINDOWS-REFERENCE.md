# Windows ビルドの詳細と検証記録

利用手順は [Windowsで試す](WINDOWS.md)。以下はビルド構成、入力仕様、および検証環境の詳細です。

## 構成

phoneME 既存の Win32 構成は、最小限の互換修正を加えることで現在の MSVC でも使用できます。
2026-09-04 に、x86 `runMidlet.exe` のビルド、空の appdb への MIDlet インストール、
既存 Win32/GDI ウィンドウでの描画とキー入力、正常終了まで確認しました。2026-09-08 に
画面サイズとキーマップを MCU 側と照合し、開発用プロファイルの扱いを決めました。

これは開発用フロントエンドです。このリポジトリの `rp2350`、`esp32s3`、`libretro`
ターゲットとは別に扱います。

## 検証したソースとツール

- microMIDP 起点: `a3307b0f2f8922f1ca584b43d70908a01933430b`
  (`origin/refactor/linux-build-naming`)
- phoneME: `5a13f65cff07b2211b7b867c51ada4bb9c7d4f32`
  (`https://github.com/magicus/phoneME.git`)
- Visual Studio Community 2026 18.9.0
- MSVC tools 14.51.36231、compiler/linker 19.51.36256
- Windows SDK 10.0.26100.0
- Cygwin 3.6.10-1.x86_64、Bash 5.2.21、GNU Make 4.4.1
- Eclipse Temurin/OpenJDK 8u504-b01、Windows x64 版、
  `C:\Apps\Java\jdk8u504-b01`

JDK はビルドツールを動かすだけなので、64-bit ホスト JDK と 32-bit phoneME VM の
ビット数を合わせる必要はありません。preverifier、loopgen、romgen、VM はすべて x86
プログラムとしてビルドします。

Visual Studio には MSVC x86/x64 C++ tools と Windows 10/11 SDK が必要です。
MFC/ATL は不要です。Cygwin には Bash、GNU Make、および makefile が使う通常の POSIX
ツール（`find`、`sed`、`awk`、`grep`、`diff`、`tar`）が必要です。Git も必要です。
検証した Cygwin の配置は `C:\cygwin64` です。

スクリプトは Windows 全体の `PATH` や `JAVA_HOME` を変更しません。PowerShell
ランチャーが `vcvars32.bat` を呼び、`INCLUDE`、`LIB`、SDK 設定をそのプロセス内だけに
取り込みます。Cygwin に渡す PATH は次の順序です。

1. JDK 8
2. MSVC HostX86/x86 tools
3. Windows SDK x86 tools
4. Cygwin `/usr/bin`
5. `vcvars32.bat` が設定した残りの PATH

この順序により、Cygwin の `link` ではなく MSVC `link.exe` を使いつつ、Windows
`find.exe` ではなく Cygwin `find` を使います。Microsoft のツールへ渡すパスは、空白を
含む場合も mixed Windows 形式へ変換します。

## 使用する上流構成

phoneME Feature に含まれる実画面付き Win32 フロントエンドと対応する VC port を使います。

- `javacall/configuration/phoneMEFeature/win32_x86/`
- `pcsl/makefiles/platforms/javacall_i386_vc.gmk`
- `cldc/build/javacall_i386_vc/`
- `midp/build/javacall/win32_i386_vc.gmk`
- `javacall/implementation/win32/midp/main.c`、`lcd.c`、`res/`

`javacall/configuration/stubs/win32_x86/` は使いません。POSIX 前提の
`javacall/configuration/hosted/` への統合も行いません。CLDC は上流の i386 生成
アセンブラ VM のままであり、`win32_c` インタープリターへ切り替えていません。

## 画面サイズと入力の扱い

### Windows は 240x320 の開発用プロファイルとする

**176x220 のスキンは追加しません。** Win32 フロントエンドの縦画面は 240x320、F3 で
回転した横画面は 320x240 です。これは `skins.h` の `displayRect` から VRAM と MIDP へ
渡る固定値で、実際の画面証跡でも縦向きの 240x320 描画領域を確認しました。

`displayRect` は電話機のビットマップとクリック領域の座標系でもあります。176x220 に数値だけ
変えると、表示とキーの絵がずれます。新しいスキン一式を維持する費用に対して得られるものが
小さいため、次のように使い分けます。

| MIDlet の対象 | 確認方法 |
|---|---|
| 240x320 | Windows `runMidlet.exe` で対話確認。240x320 に設定した RP2350B / ESP32-S3 と一致 |
| 176x220 | libretro 検証フロントエンドで `VITAKVM_OPT_micromidp_pme_screen=176x220` を指定し、最後に実機で確認 |

したがって、座標やレイアウトを 176x220 向けに作る場合、Windows で収まったことだけを合格条件に
してはいけません。これはフォント差とは別の制約です。

### 主要 7 キーと 12 キー

主要 7 キーは MCU と同じ `JAVACALL_KEY_*` を送ります。Windows キーボードの割り当ては
次のとおりで、スキン上の同名ボタンをマウスで押しても同じコードになります。

| MIDP / 実機 | Windows キーボード |
|---|---|
| SOFT1 / SOFT2 | F1 / F2 |
| 上 / 下 / 左 / 右 | カーソルキー |
| 決定（SELECT） | Enter |
| 0-9 | 文字としての `0`-`9` |
| `*` / `#` | 文字としての `*` / `#`。キーボード配列に依存するため、スキンのボタンが確実 |

Backspace は `JAVACALL_KEY_BACKSPACE` です。F3 は画面回転、F4 は foreground app の選択、
F5 は pause/resume、Home または F7 は AMS、End または F8 は shutdown、F9-F12 は
GAME A-D であり、MCU の主要 7 キーには含めません。

`0-9`・`*`・`#` は Win32 でも MCU でも同じ文字コードとして MIDP に届きます。
その先のマルチタップは共有の `AlphaNumericInputMode` が処理し、
`midp/src/highlevelui/nim_port/stubs/nim_impl.c` の microMIDP 変更が Windows
を含む全構成でこの入力方式を先頭にします。したがって処理経路は共通ですが、今回保存できた
Windows の実入力証跡は 5 の再描画と 0 の正常終了までです。マルチタップのキー間隔や
Windows のキーリピートを含む操作感は、実画面での追加確認項目として残します。

## 互換変更と残る警告

phoneME に必要な Windows 固有変更は該当するソースへ直接反映しています。

- 現在の `ml.exe` が受け付けない古い MASM `/Sc` を削除
- MFC 専用 `afxres.h` を Windows SDK の `winres.h` に変更
- Win32 フロントエンドの正常終了を process exit code 0 に変更

共有ファイルへの変更も同じGit履歴で管理し、全ターゲットが同じ phoneME
共有コードを使います。非負の MIDP status を `JAVACALL_OK` に正規化する修正もここに
含みます。また `romgen.exe` の実行直後に同じファイルを link し直す規則は共有されていますが、
増分時に実測した self-relink の `LNK1104` を避ける 1 秒の待機は `host_os=win32` の場合だけ
実行します。

古い native preverifier は method の name/signature hash 衝突だけで同一 method と判定し、
`com.sun.midp.appmanager.Manager` で `VerifyError` になりました。共有ソースの修正が実際の name と
signature を確認するため、Windows ビルドでも必要です。

共有 phoneME 変更の Windows への影響も確認しました。`MIDP_HOME`、policy build
dependency、suite lifecycle、端末の input mode 修正はこの構成にも入ります。一方、64-bit
host、ARM/AArch64、GNU assembler、Linux slave mode の各修正箇所は VC/i386 Win32 の
ビルド規則からは選択されません。Windows 用として Linux preverifier を
使い回すことはせず、同じ修正済みソースから MSVC x86 verifier を別出力へ作っています。

古いソースと生成 ROM に対する MSVC C4838 narrowing、deprecated CRT、enum mismatch、
および古い PCSL make target 重複の警告は残りますが、今回のビルド・実行検証は通ります。
ソース直接管理への移行時に、旧パッチ由来の末尾空白3行は正規化しました。

正確な検証結果と証跡の境界は [STATUS.md](STATUS.md) を参照してください。

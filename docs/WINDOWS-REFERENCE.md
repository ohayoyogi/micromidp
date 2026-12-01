# Windows ビルドの詳細

利用手順は [Windows で試す](WINDOWS.md) を参照してください。この文書では、Windows 版のビルド構成、入力仕様、互換修正の詳細をまとめています。

## 構成

phoneME の既存 Win32 構成に最小限の互換修正を加え、現行の MSVC でビルドできるようにしています。Windows x86 の `runMidlet.exe` をビルドし、MIDlet のインストール、Win32 / GDI ウィンドウでの描画、キー入力、正常終了を確認する開発用フロントエンドであり、`rp2350`・`esp32s3`・`libretro` の各ターゲットとは別に扱います。

## 検証したソースとツール

- microMIDP 起点: `a3307b0f2f8922f1ca584b43d70908a01933430b`（`origin/refactor/linux-build-naming`）
- phoneME: `5a13f65cff07b2211b7b867c51ada4bb9c7d4f32`（`https://github.com/magicus/phoneME.git`）
- Visual Studio Community 2026 18.9.0（MSVC tools 14.51.36231、compiler/linker 19.51.36256）
- Windows SDK 10.0.26100.0
- Cygwin 3.6.10-1.x86_64（`C:\cygwin64`、Bash 5.2.21、GNU Make 4.4.1）
- Eclipse Temurin / OpenJDK 8u504-b01（Windows x64 版、`C:\Apps\Java\jdk8u504-b01`）

JDK はビルドツール実行用のため 64-bit ホスト JDK を使えますが、`preverifier`・`loopgen`・`romgen`・VM 本体はすべて 32-bit x86 としてビルドします。Visual Studio は MSVC x86/x64 C++ ツールと Windows 10/11 SDK が必要です（MFC / ATL は不要）。Cygwin には Bash、GNU Make、通常の POSIX ツール（`find`、`sed`、`awk`、`grep`、`diff`、`tar`）が必要です。

ビルドスクリプトは Windows 全体の `PATH` や `JAVA_HOME` を書き換えず、PowerShell プロセス内のみで `vcvars32.bat` を読み込み、次の順で Cygwin へ `PATH` を渡します（Cygwin の `link` ではなく MSVC `link.exe` を、Windows `find.exe` ではなく Cygwin `find` を使うため）。

1. JDK 8
2. MSVC HostX86 / x86 tools
3. Windows SDK x86 tools
4. Cygwin `/usr/bin`
5. `vcvars32.bat` が設定した残りの `PATH`

Microsoft ツールへ渡すパスは、空白を含む場合も mixed Windows 形式へ変換します。

## 使用する上流構成

phoneME Feature の実画面付き Win32 フロントエンドと対応する VC port を使用します。

- `javacall/configuration/phoneMEFeature/win32_x86/`
- `pcsl/makefiles/platforms/javacall_i386_vc.gmk`
- `cldc/build/javacall_i386_vc/`
- `midp/build/javacall/win32_i386_vc.gmk`
- `javacall/implementation/win32/midp/main.c`、`lcd.c`、`res/`

`javacall/configuration/stubs/win32_x86/` は使用せず、POSIX 前提の `javacall/configuration/linux/` への統合も行いません。CLDC は上流の i386 生成アセンブラ VM のまま（`win32_c` インタプリタへは切り替えていません）です。

## 画面サイズと入力の扱い

### Windows は 240x320 の開発用プロファイルとする

176×220 のスキンは追加しません。Win32 フロントエンドの画面は縦 240×320・横 320×240（`F3` で回転）の固定値です（`skins.h` の `displayRect` が電話機ビットマップとクリック領域の座標系を兼ねるため）。画面サイズごとに次のとおり使い分けます。

| MIDlet の対象サイズ | 確認方法 |
|---|---|
| 240×320 | Windows `runMidlet.exe` で対話確認（240×320 設定の RP2350B / ESP32-S3 と一致） |
| 176×220 | libretro 検証フロントエンド（`VITAKVM_OPT_micromidp_pme_screen=176x220`）および実機で確認 |

176×220 向けにレイアウトを作る場合、Windows で収まったことだけを合格条件にしないでください（フォント差とは別の制約です）。

### 主要 7 キーと 12 キー

主要 7 キーは MCU と同じ `JAVACALL_KEY_*` を送出します。スキン上の同名ボタンをマウスクリックしても同じコードになります。

| MIDP / 実機 | Windows キーボード |
|---|---|
| SOFT1 / SOFT2 | `F1` / `F2` |
| 上 / 下 / 左 / 右 | カーソルキー |
| 決定（SELECT） | `Enter` |
| `0`〜`9` | 文字としての `0`〜`9` |
| `*` / `#` | 文字としての `*` / `#`（キーボード配列に依存するため、スキンのボタンが確実） |

`Backspace` は `JAVACALL_KEY_BACKSPACE` です。`F3`（画面回転）、`F4`（フォアグラウンドアプリ選択）、`F5`（pause/resume）、`Home` / `F7`（AMS）、`End` / `F8`（shutdown）、`F9`〜`F12`（GAME A〜D）は MCU の主要 7 キーには含めません。

`0`〜`9`・`*`・`#` は Win32 でも MCU でも同じ文字コードとして MIDP へ届き、`midp/src/highlevelui/nim_port/stubs/nim_impl.c` の変更により共有の `AlphaNumericInputMode` が先頭になります。ただし Windows の実入力証跡は `5` の再描画と `0` の正常終了までであり、マルチタップのキー間隔やキーリピートを含む操作感は追加確認項目として残しています。

## 互換変更と残る警告

Windows 固有の互換変更は対象ソースへ直接反映しています。

- 現行 `ml.exe` が受け付けない古い MASM `/Sc` オプションを削除
- MFC 専用 `afxres.h` を Windows SDK の `winres.h` へ変更
- Win32 フロントエンドの正常終了を終了コード 0 に変更

共有ソース側の修正（非負の MIDP status の `JAVACALL_OK` 正規化、増分ビルド時の `romgen.exe` self-relink による `LNK1104` を避ける `host_os=win32` 限定の 1 秒待機、native preverifier の method name/signature ハッシュ衝突による `VerifyError` 修正など）も同じ履歴で管理し、MSVC x86 の verifier を別出力へ生成しています。64-bit ホスト、ARM / AArch64、GNU assembler、Linux slave mode の修正箇所は VC / i386 Win32 構成では選択されません。

古いソースおよび生成 ROM に対する MSVC `C4838` narrowing、deprecated CRT、enum mismatch、古い PCSL make target 重複の警告は残りますが、警告として扱います。最新の確認範囲と証跡の境界は [STATUS.md](STATUS.md) を参照してください。

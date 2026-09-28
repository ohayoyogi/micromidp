@PKG@
======================================================================

Windows で、ケータイ Java（CLDC 1.1 / MIDP 2.0 のサブセット）のアプリを動かすための
パッケージです。Java、コンパイラ、Cygwin のインストールは不要です。

  source  @SHA@

動作環境
--------
  Windows 10 / 11（x86 または x64）。32bit の x86 プログラムとして動作します。

  Microsoft Visual C++ 再頒布可能パッケージ（Visual Studio 2015-2022、x86 版）が必要です。
  64bit の Windows でも x86 版が必要です。入っていない場合は、次からインストールしてください:
    https://aka.ms/vs/17/release/vc_redist.x86.exe
  入っていないまま起動すると、micromidp.cmd が不足している DLL 名とこの URL を表示して止まります。

  このパッケージにランタイムを同梱していないのは、micromidp が GPLv2 で配布されており、
  実行ファイルと一緒にランタイムを配ると GPLv2 第 3 条の例外が適用されなくなるためです。

使いかた
--------
  1. zip を、書き込みができるフォルダ（例: ドキュメント）に展開します。
     セーブデータとインストール済みアプリは、展開したフォルダの runtime\ に保存されます。
  2. micromidp.cmd をダブルクリックすると、PlanetJump が起動します。

  別のアプリを起動するときは、コマンドプロンプトで名前を指定します:
    micromidp.cmd hello        画面とキー入力の確認
    micromidp.cmd text         キー入力の診断
    micromidp.cmd size         画面サイズと色の診断
    micromidp.cmd rms          保存（RecordStore）の診断
    micromidp.cmd list         インストール済みのアプリの一覧
    micromidp.cmd manager      アプリ管理画面（試験的）

キー
----
  矢印キー      方向
  Enter         決定
  F1 / F2       ソフトキー
  0-9 * #       数字キー
  F3            画面の回転（縦 240x320 / 横 320x240）
  画面上の電話機のボタンもクリックできます。

制限
----
  - 音は出ません（Windows 版は音声 API を含めていません）。
  - VM には動的コンパイラ（JIT）が含まれますが、起動スクリプトが -int を指定するため
    使いません。VM はインタプリタで動きます。
  - 画面は 240x320（回転時 320x240）です。176x220 などほかのサイズは選べません。
  - 文字は Windows のフォントで描画されるため、マイコン版とは見た目が異なります。
  - ネットワーク、日本語の追加フォント、KDDI / DoJa のアプリには対応していません。

中身
----
  micromidp.cmd   起動用
  bin\            runMidlet.exe、設定ファイル、起動スクリプト
  runtime\        MIDP のデータ（インストール済みアプリとセーブデータ）
  apps\           同梱アプリの jar / jad
  MANIFEST.txt    ビルド元のコミット、ツールの版、同梱アプリ
  SHA256SUMS      各ファイルのチェックサム
  SOURCE.txt      ソースの入手先
  LICENSES\       ライセンス

----------------------------------------------------------------------
English

Runs MIDP 2.0 (subset) applications on Windows 10/11 without Java or a compiler.
Requires the Microsoft Visual C++ Redistributable 2015-2022, x86 (also on 64-bit Windows):
https://aka.ms/vs/17/release/vc_redist.x86.exe -- it is not bundled, to keep the GPLv2
system-library exception applicable. Extract to a writable folder and double-click micromidp.cmd to start PlanetJump;
"micromidp.cmd list" shows the other bundled applications, which start by name.
Arrows move, Enter selects, F1/F2 are the soft keys, F3 rotates the 240x320 screen.

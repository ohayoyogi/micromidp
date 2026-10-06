@PKG@
======================================================================

Raspberry Pi 4 / Pi 2 の 32-bit RetroArch で、ケータイ Java（CLDC 1.1 / MIDP 2.0 の
サブセット）のアプリを動かす libretro コアです。Java やコンパイラは要りません。

  source  @SHA@

必要なもの
----------
  - 32-bit ARM（armhf）のユーザーランドで、glibc 2.36 以上
    （32-bit Raspberry Pi OS の trixie（現行）か bookworm（Legacy）。bullseye 以前は不可）
  - 32-bit ARM 版の RetroArch（64-bit の RetroArch にはこのコアを読み込めません）
  確認:
    dpkg --print-architecture          -> armhf
    file "$(command -v retroarch)"     -> ELF 32-bit ... ARM

使いかた
--------
  ./run.sh samples/planetjump.jar

  run.sh は、このフォルダのコアと system データを RetroArch に指定し、保存を save/ に置きます。
  JAR を省略するとアプリ管理画面を起動します。
  RetroArch の設定に組み込む方法、キー割り当て、確認手順は次の文書にあります:
  @SETUP@

中身
----
  cores/micromidp_libretro.so     コア（ARMv7 hard-float）
  info/micromidp_libretro.info    RetroArch 用のコア情報
  system/micromidp/               MIDP のデータ（RetroArch の System ディレクトリの下に置く）
  samples/                        同梱アプリ（PlanetJump、StarRaid、ManyBalls、診断用、Bench）
  tools/test_frontend_dynamic     RetroArch を使わずにコアを動かす確認用プログラム
  run.sh                          起動スクリプト
  MANIFEST.txt、SHA256SUMS、SOURCE.txt、LICENSES/

制限
----
  - Pi 4 / Pi 2 の実機での確認はまだです（表示、USB 入力、音、性能）。
  - 初代 Pi と Pi Zero（ARMv6）では動きません。
  - セーブステートには対応していません。アプリの保存（RMS）は使えます。
    RetroArch の Restart では、アプリを終了して起動し直します。

----------------------------------------------------------------------
English

A libretro core for 32-bit RetroArch on Raspberry Pi 4 / Pi 2 (ARMv7 hard-float) that runs
MIDP 2.0 (subset) applications. Needs an armhf userland with glibc >= 2.36 (Raspberry Pi OS
trixie or bookworm, 32-bit; not bullseye) and a 32-bit RetroArch.
Run: ./run.sh samples/planetjump.jar   Details: @SETUP@
Not yet verified on Pi hardware. Not for ARMv6 (Pi 1, Pi Zero).

@PKG@
======================================================================

Raspberry Pi Pico 2 で、ケータイ Java（CLDC 1.1 / MIDP 2.0 のサブセット）の
ゲーム PlanetJump を動かす書き込み用イメージです。ビルド環境は要りません。

  source  @SHA@

自分のJARを試す
--------------
  image-kit/ が含まれる場合は、uvだけでJARを差し替えたUF2を作れます。
  uv run --python 3.12 --no-build image-kit/tools/make-image.py --base image-kit --jar MyGame.jar --output custom.uf2
  詳細は image-kit/README.md。書き込むとアプリとセーブデータは初期化されます。

中身
----
  @IMAGE@
      書き込むファイル（プログラムとファイルシステムと PlanetJump）
  @JAR@
      同梱の MIDlet 単体（参考。書き込みには不要）
  MANIFEST.txt
      この構成の実効値（画面、ヒープ、音声など）とビルド元
  SHA256SUMS
      各ファイルのチェックサム
  SOURCE.txt
      ソースの入手先と再生成の方法
  LICENSES/
      同梱物のライセンス

用意するもの
------------
  - Raspberry Pi Pico 2（RP2350A、フラッシュ 4MB）
  - ILI9341 の SPI 液晶（176x220 の範囲に表示します）
  - タクトスイッチ 7 個（上下左右・決定・ソフトキー 2 個）
  配線は次の文書のとおりです:
  @SETUP@

書き込み
--------
  1. Pico 2 の BOOTSEL ボタンを押しながら USB で PC に接続します。
  2. 現れたドライブ（RP2350）に @IMAGE@ をコピーします。
  3. コピーが終わると自動で再起動し、PlanetJump が始まります。

  書き込むたびにフラッシュ全体が消えます。セーブデータも消えます。

操作（PlanetJump）
------------------
  決定 / 左ソフトキー   開始、ジャンプ、リトライ
  右ソフトキー          プレイ中はタイトルへ

この構成の制限
--------------
  - 音声は入っていません（音声ありの構成はソースからビルドできます）。
  - アプリ一覧（AMS）は入っていません。起動するのは PlanetJump だけです。
  - ネットワーク、日本語表示、JIT、KDDI / DoJa のアプリには対応していません。

動いているかの確認
------------------
  Pico 2 は USB シリアルとして見えます。そこに "[vkvm] build:" で始まる行が出ます。
  MANIFEST.txt の effective.* と同じ値であれば、このイメージが動いています。
  オンボード LED の明滅は、状態表示の処理が動いている目安です。
  VM が停止しても明滅が続く場合があります。
  MIDlet の動作は、PlanetJump の画面が更新され、決定キーでジャンプできることで確認します。

----------------------------------------------------------------------
English

A ready-to-flash image for the Raspberry Pi Pico 2 that runs PlanetJump, a MIDP 2.0
game, on an ILI9341 SPI display. Hold BOOTSEL, plug the board in, and copy
@IMAGE@ to the drive that appears. Wiring: @SETUP@
No audio and no application manager in this configuration. See MANIFEST.txt for the
effective settings and SOURCE.txt for the corresponding source.

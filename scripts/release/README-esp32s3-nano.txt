@PKG@
======================================================================

*** 検証用のビルドです。再配布しないでください。 ***

このファームウェアには ESP-IDF（Apache License 2.0）がリンクされています。
micromidp と phoneME は GPL version 2 で、Apache License 2.0 はこれと両立しないため、
ESP32-S3 版はバイナリを配布せず、ソースからビルドして使う構成にしています。
このパッケージは、リリース候補のコミットで最大構成がビルドできることと、
その実効値を確かめるためのものです。

  source  @SHA@

自分のJARを試す
--------------
  image-kit/ が含まれる場合、最初のビルド後はuvだけでJARを差し替えられます。
  uv run --python 3.12 --no-build image-kit/tools/make-image.py --base image-kit --jar MyGame.jar --output custom.bin
  詳細は image-kit/README.md。書き込むとアプリとセーブデータは初期化されます。

中身
----
  @IMAGE@
      書き込むファイル（アドレス 0x0 に 1 つ書くだけ）
  *.jar
      同梱の MIDlet（参考。書き込みには不要）
  MANIFEST.txt
      この構成の実効値（画面、ヒープ、音声、キーパッドなど）とビルド元
  SHA256SUMS
      各ファイルのチェックサム
  SOURCE.txt
      ソースの入手先と再生成の方法
  LICENSES/
      micromidp、phoneME、ESP-IDF のライセンス

構成
----
  Waveshare ESP32-S3-Nano、ILI9341 240x320、7 キー＋MCP23017 の 12 キー、
  MAX98357A の音声、アプリ一覧（AMS）から起動
  配線: @SETUP@

書き込み
--------
  esptool.py --chip esp32s3 write_flash 0x0 @IMAGE@

  BOOT ボタンは要りません（内蔵の USB Serial/JTAG が自動で書き込みモードに入ります）。
  書き込むたびに、インストール済みアプリとセーブデータも初期化されます。

----------------------------------------------------------------------
English

A verification build of the maximum configuration (ESP32-S3-Nano, 240x320, sound, AMS).
NOT FOR REDISTRIBUTION: it links ESP-IDF (Apache-2.0), which is not compatible with the
GPL version 2 that micromidp and phoneME are under. Build it from source instead.
Flash: esptool.py --chip esp32s3 write_flash 0x0 @IMAGE@

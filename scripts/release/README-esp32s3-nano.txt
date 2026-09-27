@PKG@
======================================================================

*** 検証用のビルドです。再配布しないでください。 ***

ESP32-S3 のバイナリは、本プロジェクトの GPLv2 と ESP-IDF の Apache License 2.0 が
非互換のため再配布しません。成果物は `out/verify/` に置き、GitHub Release には添付しません。
このパッケージは、指定したソースで最大構成がビルドできることと、その実効値を確かめるためのものです。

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
VERIFICATION ARTIFACT ONLY: this image validates the build and effective configuration.
Do not redistribute the combined binary: this project's GPLv2 is incompatible with
ESP-IDF's Apache License 2.0. It is not a release package.
Flash: esptool.py --chip esp32s3 write_flash 0x0 @IMAGE@

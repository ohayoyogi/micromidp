# Waveshare RP2350-USB-A を組む

Waveshare RP2350-USB-A に SPI 液晶と 5 ボタンを接続して MIDlet を動かすための配線と制約をまとめています。
確認済みの動作範囲は [STATUS.md](STATUS.md)、全基板共通のパネル設定や動作確認方法は [SETUP.md](SETUP.md) を参照してください。

## この基板について

- **仕様**: RP2350A / フラッシュ 2 MB / SRAM 520 KB / PSRAM なし / GPIO 15 本
- **オンボード信号**: WS2812 LED が GP16、USB-A ホスト機能が GP12 / GP13 を占有します（[Waveshare Wiki](https://www.waveshare.com/wiki/RP2350-USB-A)）。
- **制約**: フラッシュが 2 MB のため、AMS（アプリ一覧）・音声・日本語フォントは入りません（[FEATURES.md](FEATURES.md)）。

## 配線

以下の割り当ては USB-A ホスト機能（GP12 / GP13）と衝突しません。

| 用途 | GPIO | 備考 |
|---|---|---|
| LCD SCK | GP2 | SPI0 SCK は GP2 または GP6 のみ |
| LCD MOSI | GP3 | SPI0 TX は GP3 または GP7 のみ |
| LCD DC | GP4 | |
| LCD CS | GP5 | |
| LCD RST | GP6 | |
| LCD バックライト | GP7 | PWM 制御。駆動するまで画面は真っ黒 |
| 上 / 下 / 左 | GP8 / GP9 / GP10 | 片側 GND のタクトスイッチ（内部プルアップ） |
| 右 / 決定（FIRE） | GP26 / GP27 | 同上 |
| （空き） | GP0 / GP1 | UART0（USB ログが出ない場合の出力用） |
| （オンボード） | GP16 | WS2812 ステータス LED |
| （未使用） | GP12 / GP13 | USB-A ホスト機能のため使用しない |

液晶は ILI9341（240×320）が既定で、176×220 の MIDP キャンバスが中央に表示されます。ST7789 も同じドライバ（`targets/rp2350/src/panel.c`）で扱え、ビルド時の `VKVM_PANEL` で切り替えられます。ILI9341 はオフセット調整が不要なため扱いやすい構成です。

## ビルドと書き込み

ツールチェーンの準備と共通手順は [BUILDING.md](BUILDING.md) を参照してください。ファームウェアビルドとイメージ生成で `VKVM_BOARD=rp2350-usb-a` を指定します。

```sh
VKVM_BOARD=rp2350-usb-a scripts/build-rp2350.sh
JDK8=/path/to/jdk8 scripts/build-content.sh
VKVM_BOARD=rp2350-usb-a scripts/make-rp2350-image.sh out/starraid.jar
```

生成された `out/micromidp-rp2350-usb-a.uf2` を、BOOTSEL モードで接続したドライブにコピーして書き込みます。

## 状態表示 LED

画面が表示されるまでは、オンボードの WS2812（GP16）が動作段階を示します。

| 色・パターン | 段階 |
|---|---|
| 青 | 通電 |
| シアン | ファイルシステムのマウント |
| 黄（明滅） | インストール中 |
| 緑（明滅） | MIDlet 実行中 |
| 赤（点灯） | 停止・エラー（明滅しない） |

## メモリとフラッシュの制約

SRAM 520 KB に対する実測内訳は次のとおりです。

| 内訳 | 容量 |
|---|---|
| VM ヒープ ＋ プール | 288 KB |
| 静的領域 ＋ スタック | 113 KB |
| 画面バッファ（176×220） | 77 KB |
| 合計 | 約 478 KB / 520 KB（残り約 43 KB） |

240×320 では画面バッファが 150 KB となり、このヒープ設定では SRAM 520 KB を超えます。

フラッシュ（2 MB）はプログラムが約 1.29 MB を占め、ファイルシステム開始位置までの余裕は約 24 KB です。プログラムが境界を超えた場合、起動時に `vkvm_fs_mount()` が `THE PROGRAM OVERLAPS THE FILESYSTEM` を出力して停止します（ファイルシステムを壊したまま動作することはありません）。

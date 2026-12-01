# Spotpear RP2350B-MINI-A を組む

Spotpear RP2350B-MINI-A（16 MB フラッシュ / 8 MB PSRAM 版）に SPI 液晶・7 キー・MCP23017 の 12 キーパッドを接続して MIDlet を動かす手順です。
確認済みの動作範囲は [STATUS.md](STATUS.md)、全基板共通の部品・MCP23017 キー配置・動作確認方法は [SETUP.md](SETUP.md) を参照してください。

## この基板について

- **前提**: 16 MB フラッシュ / 8 MB PSRAM 搭載版を使用します。PSRAM なしの版ではヒープが 256 KB に制限され、フラッシュ 2 MB 構成では AMS も収まりません（[FEATURES.md](FEATURES.md)）。
- **確認済みの範囲**: MIDlet、AMS、12 キーパッド、テキスト入力を実機で確認しています。
- **ヘッダピンの制約**: 2.54 mm ピッチに出ているのはヘッダの奇数位置のみで、48 GPIO のうち通常ヘッダから配線できるのは 23 本です。この制約により、一部のピン配置が変則的になっています。また、偶数 GPIO のみ露出する箇所があるため、標準配線では I2S 音声を接続できません（詳細は [FEATURES.md](FEATURES.md)）。

## 配線

### 液晶（SPI0）

| 液晶 | GPIO | ヘッダ位置 |
|---|---|---|
| SCK | GP18 | P1-19 |
| MOSI / SDI | GP23 | P1-23 |
| CS | GP30 | P2-23 |
| DC | GP21 | P1-21 |
| RST | GP16 | P1-17 |
| BL | GP14 | P1-15 |
| VCC / GND | 3V3 / GND | |

- **7 ピン品（GMT020-02-7P など）**: BL がないため GP14 は接続せず、`-DVKVM_PANEL=ST7789 -DVKVM_BL_LEVEL=-1` でビルドします（`-1` を指定しないと GP14 が Low に駆動されます。詳細は [SETUP.md](SETUP.md) の「GMT020-02-7P」）。
- **CS を P2 側（GP30）に置いている理由**: RP2350 の I²C SCL は `n % 4` が 1 または 3 の奇数 GPIO に限られます。この基板で配線できる奇数ピンは GP21 / GP23 / GP25 の 3 本のみのため、SPI0 TX（GP23）と DC（GP21）を残し、転送ごとに 1 回しか切り替わらない CS を GP30 へ移して GP25 を I²C SCL に空けています。

### キー（7 個、片側 GND）

| キー | GPIO | ヘッダ位置 | | キー | GPIO | ヘッダ位置 |
|---|---|---|---|---|---|---|
| 上 | GP2 | P1-3 | | 決定 | GP10 | P1-11 |
| 下 | GP4 | P1-5 | | ソフト 1 | GP46 | P2-7 |
| 左 | GP6 | P1-7 | | ソフト 2 | GP44 | P2-9 |
| 右 | GP8 | P1-9 | | | | |

すべて 1 ピン 1 キーで接続します。ソフトキー 2 個は AMS のメニュー操作に必要です。

### MCP23017（12 キー、任意）

| MCP23017 | GPIO | ヘッダ位置 |
|---|---|---|
| SCL | GP25 | P1-25 |
| SDA | GP28 | P2-25 |

電源・RESET・アドレスピンは [SETUP.md](SETUP.md) の共通表に従います（VDD 3V3 / VSS GND / RESET 3V3 / A0〜A2 は GND で `0x20`）。

### 状態表示 LED

基板上の GP20（WS2812）を使用するため配線は不要です。色の順序は GRB です（実機確認済み）。もし正常動作時に赤が明滅する場合は、失敗状態ではなく色順（GRB / RGB）の不一致を意味します（失敗時の赤は点灯のまま明滅しません）。

## ビルドと書き込み

[BUILDING.md](BUILDING.md) に従ってツールチェーンを用意し、リポジトリのルートで実行します。

```sh
JDK8=/path/to/jdk8 scripts/build-phoneme-rp2350.sh
git clone https://github.com/littlefs-project/littlefs vendor/littlefs

export PICO_SDK_PATH=/path/to/pico-sdk
export MIDP_BUILD=/tmp/build-midp-rp2350
export JAVACALL_OUT=$PWD/build-javacall-rp2350
export CLDC_DIST_DIR=/tmp/build-cldc-rp2350/javacall_rp2350/dist

VKVM_BOARD=rp2350b-mini-a VKVM_BOOT_MODE=ams \
VKVM_HEAP_IN_PSRAM=1 VKVM_HEAP_KB=1024 VKVM_POOL_KB=1088 VKVM_PSRAM_DIV=4 \
  scripts/build-rp2350.sh

# GMT020-02-7P（2.0" ST7789、BLK なし）を使う場合は次を追加:
#   VKVM_PANEL=ST7789 VKVM_BL_LEVEL=-1

JDK8=/path/to/jdk8 scripts/build-content.sh
VKVM_BOARD=rp2350b-mini-a VKVM_BOOT_MODE=ams scripts/make-rp2350-image.sh
```

- `VKVM_HEAP_IN_PSRAM=1` を外すとヒープが SRAM 側の 256 KB に戻ります（MIDlet ごとのヒープ下限は [MEMORY.md](MEMORY.md) を参照。最も重い確認対象は 384 KB を要します）。
- 書き込みは BOOTSEL を押しながら USB 接続し、現れたドライブへ `out/micromidp-rp2350b-mini-a.uf2` をコピーします。
- プログラムとファイルシステムは 1 つの `.uf2` に含まれており、書き込むたびにフラッシュ全体（インストール済み suite とセーブデータ）が初期化されます。
- `.uf2` 自体には対象基板の情報がないため、別基板向けの `.uf2` を書き込まないようファイル名の基板名を確認してください。

## この基板に固有の注意（PSRAM）

- PSRAM の初期化は `targets/rp2350/src/psram.c` で独自に実装しており、75 MHz（sys/2）で動作します（Pico SDK は QMI の 2 つ目のチップセレクトと PSRAM リセットを扱いません）。
- PSRAM への書き込みには `XIP_CTRL_WRITABLE_M1` の有効化が必要です。リセット時の値（0）のままだと書き込みがエラーなしで無視され、タイミングや QPI 切り替えの不備と見た目の症状が区別できなくなります。
- XIP キャッシュは 16 KB のみでフラッシュの命令フェッチと共有しているため、PSRAM は Java ヒープに使い、毎フレーム全体を読み書きするフレームバッファは内部 SRAM に置いています。

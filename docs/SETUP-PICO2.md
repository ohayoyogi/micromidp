# Raspberry Pi Pico 2 を組む

Raspberry Pi Pico 2 に SPI 液晶・タクトスイッチ（および任意の I2S アンプ・12 キーパッド）を接続して MIDlet を動かす手順です。
確認済みの動作範囲は [STATUS.md](STATUS.md)、全基板共通のパネル設定や動作確認方法は [SETUP.md](SETUP.md) を参照してください。

## この基板について

- **仕様**: RP2350A / フラッシュ 4 MB / SRAM 520 KB / PSRAM なし
- **既定構成（配布候補）**: 176×220、単体 MIDlet（PlanetJump）、音声なし
- **音声オプション**: `VKVM_AUDIO=ON` でビルドし MAX98357A を接続すると音声出力が有効になります（2026-09-14 に PlanetJump で 176×220 表示・操作・音声出力・24.2 fps を実機確認済み）

## ビルドせずに試す

配布物の公開状況は [配布構成](DISTRIBUTION.md) を参照してください。

1. [Releases](https://github.com/ohayoyogi/micromidp/releases) から `micromidp-<版>-pico2.zip` をダウンロードして展開します。
2. 下の「配線」のとおりに液晶と 7 キーを接続します。
3. Pico 2 の BOOTSEL ボタンを押しながら USB 接続し、表示されたドライブに `micromidp-pico2.uf2` をコピーすると PlanetJump が起動します。

zip 内の `MANIFEST.txt` に、画面サイズ・ヒープ・音声などの実効設定とビルド元コミットが記録されています。
また、配布物の `image-kit/` を使って自分の JAR に差し替える場合は [JAR の差し替え手順](CUSTOM-IMAGE.md) を参照してください（ファームウェアの再コンパイルは不要です）。

## メモリとアプリの制約

| 構成 | Java ヒープ | VM プール |
|---|---|---|
| 音声なし（既定） | 256 KB | 288 KB |
| 音声あり（`VKVM_AUDIO=ON`） | 208 KB | 240 KB |

- 音声あり構成では PlanetJump が SPI 62.5 MHz で 24.2 fps で動作します。
- 同じ 176×220・音声あり構成では StarRaid に必要なプール（288 KB）を満たせないため、最初の確認には PlanetJump を使用してください。
- 240×320 表示や音声・AMS との組み合わせ制約は [機能対応表](FEATURES.md) を参照してください（AMS はビルド可能ですが、Pico 2 での音声との同時利用は未確認です）。
- ファイルシステムは 1,536 KB 地点から始まります。音声対応後のプログラム実測は 1,489 KB、ファイルシステムは 2,556 KB です（測定条件は [AUDIO.md](AUDIO.md) を参照）。

## 配線

ジャンパ線で組みやすいよう、信号を片側のヘッダに連続して配置しています（液晶が GP2〜GP7、キーが GP8〜GP14）。

### 液晶（SPI0）

| 液晶 | GPIO | 物理ピン |
|---|---|---|
| SCK | GP2 | 4 |
| MOSI / SDI | GP3 | 5 |
| DC | GP4 | 6 |
| CS | GP5 | 7 |
| RST | GP6 | 9 |
| BL | GP7 | 10 |
| VCC / GND | 3V3（物理 36）/ GND | |

RP2350A の SPI0 SCK は GP2 / GP6 / GP18、TX は GP3 / GP7 / GP19 に限られます。GP2 / GP3 は他の RP2350 基板と共通の選択です。

**秋月電子 MSP2807（ILI9341、2.8 インチ、14 ピン）** を使う場合、タッチパネル（`T_` で始まる 5 本）と `SDO(MISO)` は接続せず、次の対応で配線します。

| MSP2807 | 上表の信号名 |
|---|---|
| SDI(MOSI) | MOSI / SDI |
| RESET | RST |
| DC/RS | DC |
| LED | BL |
| VCC / GND / CS / SCK | 同名 |

7 ピン品（GMT020-02-7P など）には BL がないため、GP7 は接続せず `-DVKVM_PANEL=ST7789 -DVKVM_BL_LEVEL=-1` でビルドします。

### キー（7 個、片側 GND）

| キー | GPIO | 物理ピン | | キー | GPIO | 物理ピン |
|---|---|---|---|---|---|---|
| 上 | GP8 | 11 | | 決定 | GP12 | 16 |
| 下 | GP9 | 12 | | ソフト 1 | GP13 | 17 |
| 左 | GP10 | 14 | | ソフト 2 | GP14 | 19 |
| 右 | GP11 | 15 | | | | |

物理 13 番・18 番が GND のため、各スイッチのもう片側をここへ接続します。ソフトキー 2 個も含まれるため、追加配線なしで AMS の入力要件を満たせます。

### MCP23017（12 キー、任意）

| MCP23017 | GPIO | 物理ピン |
|---|---|---|
| SDA | GP18 | 24 |
| SCL | GP19 | 25 |

電源・RESET・アドレスピンは [SETUP.md](SETUP.md) の共通表に従います。RP2350 の I²C SCL は `n % 4` が 1 または 3 の奇数 GPIO に限られますが、Pico 2 では GP19 が空いているため液晶ピンを動かさずに配線できます。

### 音声（MAX98357A、任意・既定は無効）

音声アンプの配線は任意です。アンプがない場合は無音になるだけで、エラーや停止は起きません。

#### 配線

| MAX98357A | GPIO | 物理ピン |
|---|---|---|
| BCLK | GP20 | 26 |
| LRC | GP21 | 27 |
| DIN | GP22 | 29 |
| GAIN | GND | 28 |
| VIN | VSYS（5V）または 3V3 | 39 / 36 |
| GND | GND | 28 |
| SD | 未接続 | ─ |

- **BCLK / LRC**: RP2350 には I2S ペリフェラルがなく PIO の side-set ペアを使うため、隣接する GPIO にこの順番で割り当てる必要があります（条件を満たさない場合は `targets/rp2350/src/audio.c` がビルドエラーで止めます）。DIN は任意のピンに置けます。
- **GAIN**: GND に接続します（12 dB）。開放（9 dB）では小型スピーカーからほとんど聞こえません。
- **SD**: モジュール品は内部でプルアップされており左チャンネルが選ばれるため、未接続のままにします。

#### 音声を有効にしてビルドする

音声を有効にするには、phoneME スタックとファームウェアの両方を音声あり構成でビルドします（出力先が分かれるため、音声あり・なしの両方を併存できます）。

```sh
VKVM_JSR135=1 JDK8=/path/to/jdk8 scripts/build-phoneme-rp2350.sh
export MIDP_BUILD=/tmp/build-midp-rp2350-audio
export JAVACALL_OUT="$PWD/build-javacall-rp2350-audio"
export CLDC_DIST_DIR=/tmp/build-cldc-rp2350-audio/javacall_rp2350/dist
VKVM_BOARD=pico2 VKVM_AUDIO=ON scripts/build-rp2350.sh
```

音声なしファームウェアと JSR-135 入りライブラリのような不一致な組み合わせは、ビルド時に拒否されます。

> **既定で音声を無効にしている理由**: 音声自体は実機で動作し MMAPI の受け入れ項目も通っていますが、PSRAM のない Pico 2 で音声を有効にすると VM プールが 288 KB → 240 KB に減り、同梱サンプルの StarRaid に必要なメモリを下回ります（[MEMORY.md](MEMORY.md)）。最小構成として部品が少なく同梱サンプルがすべて動く構成を既定とし、音声込みの標準構成は PSRAM 付きの `esp32s3-nano` としています。

#### アンプの単体確認とトラブルシュート

音が出ない場合は、テスタの電圧ではなく導通で配線を確かめてください（未接続ピンも中間電圧を示すため）。確認手順は [ESP32-S3-Nano の「音が出ないときは、配線を導通で確かめる」](SETUP-ESP32S3-NANO.md#音が出ないときは配線を導通で確かめる) と同じです。

アンプ単体の動作を確認する場合は、合成器を通さず 440 Hz の正弦波を鳴らすビルドを使えます（このビルドでは MIDlet の音声は止まります）。

```sh
VKVM_BOARD=pico2 VKVM_AUDIO_TONE_HZ=440 scripts/build-rp2350.sh
```

### 状態表示 LED

基板上の GP25 の LED を使用するため配線は不要です。単色 LED のため、点滅パターンで起動段階を示します。明滅は通常 VM とは別コアで更新されるため、VM が停止しても続く場合があります。MIDlet の進行は画面の更新とキー応答で確認してください。

## ソースからビルドと書き込み

Linux の Bash を使用します。JDK 8、Pico SDK、ARM ツールチェーン、uv などを [ビルド環境](BUILDING.md) に従って用意し、リポジトリのルートで実行してください。

```sh
JDK8=/path/to/jdk8 scripts/build-phoneme-rp2350.sh
git clone https://github.com/littlefs-project/littlefs vendor/littlefs

export PICO_SDK_PATH=/path/to/pico-sdk
export MIDP_BUILD=/tmp/build-midp-rp2350
export JAVACALL_OUT=$PWD/build-javacall-rp2350
export CLDC_DIST_DIR=/tmp/build-cldc-rp2350/javacall_rp2350/dist

VKVM_BOARD=pico2 scripts/build-rp2350.sh
JDK8=/path/to/jdk8 scripts/build-content.sh
VKVM_BOARD=pico2 scripts/make-rp2350-image.sh out/planetjump.jar

# AMS を試す場合（フラッシュには収まるが、音あり AMS は未確認）:
#   VKVM_BOARD=pico2 VKVM_BOOT_MODE=ams ... を build-rp2350.sh と make-rp2350-image.sh の両方に付ける
```

書き込みは `out/micromidp-pico2.uf2` を BOOTSEL モードで現れたドライブにコピーするだけです。

- プログラムとファイルシステムは 1 つの `.uf2` にまとめられています（RP2350 のブート ROM は UF2 を書き込むたびにフラッシュ全体を消去するため、分割書き込みはできません）。
- 書き直すたびにファイルシステム（インストール済み suite とセーブデータ）も初期化されます。

## 動作確認

画面が出る前のログ確認は [SETUP.md](SETUP.md) の「動作の確認」を参照してください。Pico 2 固有の確認点は次の 2 つです。

- USB シリアルに `[vkvm] panel ILI9341 176x220 ...` が出れば液晶の初期化まで到達しています。
- PlanetJump が表示されたら、画面が更新され決定キーでジャンプできることを確認してください（LED の明滅だけでは MIDlet の動作は判定できません）。

## 開発者向けの補足

Pico 2 のボード定義では `PICO_BOARD=pico2` を指定しています（SDK が `PICO_RP2350A` を定義し、GPIO を 30 本に制限します）。RP2350B を使う基板（`rp2350b-mini-a` など）ではこの設定が使えないため `none` を指定しています。新しい `.cmake` 定義を追加する際は注意してください。

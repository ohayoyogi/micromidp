# Raspberry Pi Pico 2 を組む

Pico 2 に液晶・ボタン・任意の I2S アンプを接続して MIDlet を動かします。
2026-09-14 に PlanetJump の 176×220 表示・操作・音声出力を実機確認しています。
確認範囲は [STATUS.md](STATUS.md)、共通部品と動作確認は [SETUP.md](SETUP.md) を参照してください。

## この基板について

自分の JAR を動かすには[ビルド不要の差し替え手順](CUSTOM-IMAGE.md)を参照してください。

RP2350A / フラッシュ 4MB / SRAM 520KB / PSRAM なし。
既定の構成（配布する構成）は 176×220、単体 MIDlet（PlanetJump）、音声なしです。
音声は `VKVM_AUDIO=ON` でビルドすると有効になり、そのときはアンプを配線します。

## ビルドせずに試す

配布物の公開状況は [配布構成](DISTRIBUTION.md) にあります。

[Releases](https://github.com/ohayoyogi/micromidp/releases) の `micromidp-<版>-pico2.zip` に、
既定の構成で作った書き込み用ファイル `micromidp-pico2.uf2` が入っています。
下の「配線」のとおりに液晶とキーをつなぎ、「ビルドと書き込み」の書き込み手順だけを行えば、PlanetJump が起動します。
zip の `MANIFEST.txt` に、そのイメージの画面サイズ・ヒープ・音声などの設定と、元になったコミットが書かれています。

## メモリとアプリの制約

| 構成 | Java ヒープ | VM プール |
|---|---|---|
| 音声なし（既定） | 256KB | 288KB |
| 音声あり（`VKVM_AUDIO=ON`） | 208KB | 240KB |

音声ありでは、PlanetJump が SPI 62.5MHz で 24.2 fps で動作しています。
同じ 176×220・音声ありの構成では、StarRaid に必要なメモリが足りません。
最初に動かすサンプルは、下記の PlanetJump です。
240×320 表示や音声・AMS との組み合わせは [機能対応表](FEATURES.md) を確認してください。
AMS はビルド可能ですが、Pico 2 での音声との同時利用は未確認です。

ファイルシステムは 1536KB 地点から始まります。
音声対応後のプログラム実測は 1489KB、ファイルシステムは 2556KB です。
機能を追加するときは、プログラムと RAM の両方の余裕を確認します。
値の根拠と測定条件は [音声の検証記録](AUDIO.md) にあります。

## 配線

ジャンパ線で配線することを想定し、信号を片側のヘッダに順番どおりに並べています。
液晶が GP2〜GP7（物理 4〜10 番）、キーが GP8〜GP14（物理 11〜19 番）で、どちらも連続しています。

### 液晶（SPI0）

| 液晶 | GPIO | 物理ピン |
|---|---|---|
| SCK | GP2 | 4 |
| MOSI / SDI | GP3 | 5 |
| DC | GP4 | 6 |
| CS | GP5 | 7 |
| RST | GP6 | 9 |
| BL | GP7 | 10 |
| VCC / GND | 3V3 (物理 36) / GND | |

RP2350A の SPI0 SCK は GP2 / GP6 / GP18 にしかありません（TX は GP3 / GP7 / GP19）。
GP2/GP3 は他のボードと同じ選択なので、液晶が映らない場合は、基板の違いではなく配線を疑えます。

秋月電子の MSP2807（ILI9341、2.8 インチ、14 ピン）は、ピン名が次のように対応します。
タッチパネル（`T_` で始まる 5 本）と `SDO(MISO)` はつなぎません。

| MSP2807 | 上の表 |
|---|---|
| SDI(MOSI) | MOSI / SDI |
| RESET | RST |
| DC/RS | DC |
| LED | BL |
| VCC / GND / CS / SCK | 同名 |

7 ピンのモジュール（GMT020-02-7P など）には BL がありません。
GP7 はつながず、`-DVKVM_PANEL=ST7789 -DVKVM_BL_LEVEL=-1` でビルドします。

### キー（片側 GND）

| キー | GPIO | 物理ピン | | キー | GPIO | 物理ピン |
|---|---|---|---|---|---|---|
| 上 | GP8 | 11 | | 決定 | GP12 | 16 |
| 下 | GP9 | 12 | | ソフト 1 | GP13 | 17 |
| 左 | GP10 | 14 | | ソフト 2 | GP14 | 19 |
| 右 | GP11 | 15 | | | | |

キーの並びの間に GND が 2 本（物理 13 番と 18 番）あります。
スイッチのもう片側はここにつなぎます。

ソフトキーは 2 個とも配線できます（2MB の Waveshare 版ではピンが足りません）。
そのため、AMS を追加の配線なしで使えます。

### MCP23017（12 キー、任意）

| MCP23017 | GPIO | 物理ピン |
|---|---|---|
| SDA | GP18 | 24 |
| SCL | GP19 | 25 |

電源、RESET、アドレスピンは [SETUP.md](SETUP.md) の共通表のとおりです。

RP2350 の I²C の SCL は、`n%4` が 1 か 3 の奇数 GPIO にしか出せません。
RP2350B-MINI-A ではこの条件を満たすために液晶のピンを 1 本移しましたが、Pico 2 では GP19 が空いているので変更はありません。

### 音声（MAX98357A、任意、既定では無効）

この基板の既定は音声なし・176x220 です（理由は下記）。
音声を有効にするには、ファームウェアと phoneME の両方をビルドし直します（片方だけでは有効になりません）。

```sh
VKVM_JSR135=1 JDK8=/path/to/jdk8 scripts/build-phoneme-rp2350.sh
export MIDP_BUILD=/tmp/build-midp-rp2350-audio
export JAVACALL_OUT="$PWD/build-javacall-rp2350-audio"
export CLDC_DIST_DIR=/tmp/build-cldc-rp2350-audio/javacall_rp2350/dist
VKVM_BOARD=pico2 VKVM_AUDIO=ON scripts/build-rp2350.sh
```

出力先が別なので、音声あり・音声なしの両方のビルドを残しておけます。
両者の組み合わせが食い違うとビルドが拒否します。
音声なしのファームウェアを JSR-135 入りのライブラリとリンクすると、リンクは通りますが、メモリが 11KB 足りず起動時に停止するためです。

#### 既定が音声なしである理由

音声機能自体は動作し、実機で音が出て、MMAPI の受け入れ項目もすべて通っています。
問題は Java ヒープです。
PSRAM の無いこの基板で音声を有効にするとプールが 288KB から 240KB に減り、同梱サンプルの StarRaid について [MEMORY.md](MEMORY.md) で測定した必要量を下回ります。

表示性能は音声の有無で変わりません。
176x220 ではステージングバッファに 1 フレームが収まらないので、音声の有無にかかわらずパネルは同期転送です。
したがって、選択は「音声」と「同梱コンテンツがすべて動くこと」のどちらを取るかです。

入手しやすい基板の最小構成なので、部品が少なく同梱コンテンツがすべて動く、音声なしを既定にしています。
音声を主に使う構成は、PSRAM を持つ `esp32s3-nano` です。

### 音声の配線（MAX98357A）

| MAX98357A | GPIO | 物理ピン |
|---|---|---|
| BCLK | GP20 | 26 |
| LRC | GP21 | 27 |
| DIN | GP22 | 29 |
| GAIN | GND | 28 |
| VIN | VSYS(5V) か 3V3 | 39 / 36 |
| GND | GND | 28 |
| SD | 何もつながない | ─ |

BCLK と LRC は、隣り合った GPIO に、この順番で割り当てる必要があります。
RP2350 には I2S ペリフェラルが無く、クロックを PIO の side-set ペアから出しており、side-set のピンは連続している必要があるためです。
条件を満たさない場合はビルドが停止します（`targets/rp2350/src/audio.c` の `#error`）。
無音として現れるより原因が分かりやすいためです。
DIN は任意のピンに置けます。

GAIN は GND に接続します（12dB）。
開放では 9dB になり、小型スピーカーからはほとんど聞こえません。
SD は、モジュールでは何もつなぎません。
モジュール上でプルアップされており、その電圧で左チャンネルが選ばれます。

音声の配線は任意です。
アンプが無い基板では起動時にその旨をログに出し、MIDlet の音声がすべて無音になるだけで、停止はしません。

音が出ない場合は、テスタの電圧ではなく導通で配線を確かめます。
未接続のピンもテスタでは中間電圧を示すので、電圧からは接続の有無を判断できません。
手順は [ESP32-S3-Nano の「音が出ないときは、配線を導通で確かめる」](SETUP-ESP32S3-NANO.md#音が出ないときは配線を導通で確かめる) と同じです。

アンプだけを先に確認する場合は、合成器を通さずに正弦波を鳴らすビルドを使います。

```sh
VKVM_BOARD=pico2 VKVM_AUDIO_TONE_HZ=440 scripts/build-rp2350.sh
```

このビルドでは MIDlet の音声はすべて止まります。
MIDlet や合成器を介さずに、アンプが鳴るかどうかだけを確認するためのビルドです。

### 状態表示 LED

基板上の GP25 の LED を使うので、配線は不要です。
単色なので、色ではなく点滅パターンで段階を示します。
明滅は状態表示の処理が動いている目安です。通常は VM と別のコアで更新されるため、
VM が停止しても続く場合があります。MIDlet の進行は、画面の更新やキー操作への応答で確認してください。

## ビルドと書き込み

Linux の Bash を使用します。
JDK 8、Pico SDK、ARM ツールチェーンなどを [ビルド環境](BUILDING.md) に従って用意し、リポジトリのルートで実行してください。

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

# AMS を試すなら（未検証。フラッシュには入る）:
#   VKVM_BOARD=pico2 VKVM_BOOT_MODE=ams ...  を両方に付ける
```

書き込みは `out/micromidp-pico2.uf2` を 1 つコピーするだけです。
BOOTSEL を押しながら USB に接続し、表示されたドライブにファイルを置きます。

プログラムとファイルシステムは 1 つの .uf2 に入っています。
RP2350 のブート ROM は UF2 を書くたびにフラッシュ全体を消すので、2 回に分けて書くと後から書いたほうしか残りません。

書き込むと、ファイルシステム（インストール済みの suite とセーブデータ）も初期化されます。

## この基板で最初に確認すること

画面が出る前に確認できることは、[SETUP.md](SETUP.md) の「動作の確認」にまとめています。
この基板に固有のものは次の 2 つです。

- `[vkvm] panel ILI9341 176x220 ...` が出れば、液晶の初期化まで到達しています。
- PlanetJump を開始し、画面が更新され、決定キーでジャンプできることを確認します。
  LED の明滅だけでは、MIDlet が動作しているかは判断できません。

Pico 2 のボード定義は `PICO_BOARD=pico2` です（SDK が `PICO_RP2350A` を定義し、GPIO を 30 本に制限します）。
RP2350B-MINI-A は RP2350B なのでこの設定は使えず、`none` を使います。
同じディレクトリの `.cmake` を参考に新しいボードを追加するときは、この設定を確認してください。

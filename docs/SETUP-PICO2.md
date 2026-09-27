# Raspberry Pi Pico 2 を組む

Pico 2 に液晶・ボタン・任意の I2S アンプを接続して MIDlet を動かします。
2026-09-14 に PlanetJump の 176×220 表示・操作・音声出力を実機確認しています。
確認範囲は [STATUS.md](STATUS.md)、共通部品と動作確認は [SETUP.md](SETUP.md) を参照してください。

## この基板について

自分の JAR を動かすには[ビルド不要の差し替え手順](CUSTOM-IMAGE.md)を参照してください。

RP2350A / フラッシュ 4MB / SRAM 520KB / PSRAM なし。
既定の構成（配布する構成）は 176×220、単体 MIDlet（PlanetJump）、**音声なし**です。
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

音声ありでは、PlanetJump が SPI 62.5MHz で 24.2 fps 動作しています。
**同じ 176×220・音声あり構成では StarRaid に必要なメモリが足りません。**
最初のサンプルには下記の PlanetJump を使ってください。
240×320 表示や音声・AMS との組み合わせは [機能対応表](FEATURES.md) を確認してください。
AMS はビルド可能ですが、Pico 2 での音声との同時利用は未確認です。

ファイルシステムは 1536KB 地点から始まります。音声対応後のプログラム実測は 1489KB、
ファイルシステムは 2556KB です。機能を追加するときはプログラムと RAM 両方の余裕を確認します。
値の根拠と測定条件は [音声の検証記録](AUDIO.md) にあります。

## 配線

**信号を片側のヘッダに、順番どおりに並べてあります** ── 回路図ではなくジャンパ線で
組む人が対象だからです。**液晶が GP2〜GP7（物理 4〜10 番）、キーが GP8〜GP14（物理 11〜19 番）**
で、どちらも連続しています。

### 液晶（SPI0）

| 液晶 | GPIO | 物理ピン |
|---|---|---|
| SCK | **GP2** | 4 |
| MOSI / SDI | **GP3** | 5 |
| DC | **GP4** | 6 |
| CS | **GP5** | 7 |
| RST | **GP6** | 9 |
| BL | **GP7** | 10 |
| VCC / GND | 3V3 (物理 36) / GND | |

**RP2350A の SPI0 SCK は GP2 / GP6 / GP18 にしかありません**（TX は GP3 / GP7 / GP19）。
**GP2/GP3 は他のボードと同じ選択**なので、液晶が映らなければ
**「配線の問題」であって「どの基板か」の問題ではない**と切り分けられます。

**秋月電子の MSP2807**（ILI9341、2.8 インチ、14 ピン）は、ピン名が次のように対応します。
タッチパネル（`T_` で始まる 5 本）と `SDO(MISO)` はつなぎません。

| MSP2807 | 上の表 |
|---|---|
| SDI(MOSI) | MOSI / SDI |
| RESET | RST |
| DC/RS | DC |
| LED | BL |
| VCC / GND / CS / SCK | 同名 |

**7 ピンのモジュール（GMT020-02-7P など）には BL がありません。**
GP7 は繋がず、`-DVKVM_PANEL=ST7789 -DVKVM_BL_LEVEL=-1` で建ててください。

### キー（片側 GND）

| キー | GPIO | 物理ピン | | キー | GPIO | 物理ピン |
|---|---|---|---|---|---|---|
| 上 | GP8 | 11 | | 決定 | GP12 | 16 |
| 下 | GP9 | 12 | | ソフト 1 | GP13 | 17 |
| 左 | GP10 | 14 | | ソフト 2 | GP14 | 19 |
| 右 | GP11 | 15 | | | | |

**キーの並びの真ん中に GND が 2 本あります**（物理 13 番と 18 番）。
**スイッチのもう片側はそこへ。**

**ソフトキー 2 個が両方載っています** ── 2MB の Waveshare 版では
ピンが足りませんでした。AMS を試すのが**配線ではなくソフトの問題**になります。

### MCP23017（12 キー、任意）

| MCP23017 | GPIO | 物理ピン |
|---|---|---|
| **SDA** | **GP18** | 24 |
| **SCL** | **GP19** | 25 |

**電源・RESET・アドレスピンは [SETUP.md](SETUP.md) の共通表**のとおり。

**RP2350 の I²C クロックは奇数 GPIO にしか出ません**（SCL は `n%4` が 1 か 3）。
**MINI-A ではこれを満たすために液晶を 1 本動かしました**が、
**この基板では GP19 が奇数で空いているので何も動かしません。**

### 音（MAX98357A、任意。**既定では無効**）

**この基板の既定は「音なし・176x220」です。** 理由は下記。
鳴らすには**ファームウェアと phoneME の両方**を建て直します（片方だけでは入りません）:

```sh
VKVM_JSR135=1 JDK8=/path/to/jdk8 scripts/build-phoneme-rp2350.sh
export MIDP_BUILD=/tmp/build-midp-rp2350-audio
export JAVACALL_OUT=$PWD/vendor/phoneME/build-javacall-rp2350-audio
export CLDC_DIST_DIR=/tmp/build-cldc-rp2350-audio/javacall_rp2350/dist
VKVM_BOARD=pico2 VKVM_AUDIO=ON scripts/build-rp2350.sh
```

**出力先が別なので、音あり・音なしの両方を持っておけます。** 食い違いはビルドが拒否します
（音なしのファームを JSR-135 入りのライブラリに繋ぐと**リンクは通って起動時に落ちます**。
11KB 足りません）。

#### なぜ既定が音なしなのか

**音は動きます** ── 実機で鳴り、MMAPI の受け入れ項目も全部通っています。
問題は**ヒープ**で、PSRAM の無いこの基板ではプールが 288KB → 240KB に落ち、
**[MEMORY.md](MEMORY.md) が StarRaid に測った床を割ります**（同梱しているサンプルです）。

**そして絵は変わりません。** 176x220 ではステージングに 1 フレームが載らないので、
**音の有無にかかわらずパネルは同期転送**です。つまり取引は
**「音」対「同梱コンテンツが全部動く」**で、それ以外は動きません。

**いちばん入手しやすい基板の最小構成としては、部品が少ないほうを既定にしています。**
音の旗艦は PSRAM を持つ `esp32s3-nano` です。

### 音の配線（MAX98357A）

| MAX98357A | GPIO | 物理ピン |
|---|---|---|
| **BCLK** | **GP20** | 26 |
| **LRC** | **GP21** | 27 |
| **DIN** | **GP22** | 29 |
| **GAIN** | **GND** | 28 |
| VIN | VSYS(5V) か 3V3 | 39 / 36 |
| GND | GND | 28 |
| SD | **何も繋がない** | ─ |

**BCLK と LRC は隣り合った GPIO でなければならず、順番も固定です。**
RP2350 に I2S ペリフェラルは無く、クロックは PIO の side-set ペアから出しているためで、
side-set のピンは連続と決まっています。**間違えるとビルドが止まります**
（`targets/rp2350/src/audio.c` の `#error`）── 無音として現れるよりましだからです。
**DIN は任意のピンで構いません。**

**GAIN は GND に落とすこと（12dB）。** 開放だと 9dB で、小さいスピーカーでは
ほとんど聞こえません。**SD はモジュールなら何も繋がないのが正解**
── 基板上でプルアップされていて、それが左チャンネルを選びます。

**配線は任意です。** アンプの無い基板は起動時にそう言い、MIDlet の音が全部無音になるだけで、
落ちも止まりもしません。

**鳴らないときは電圧ではなく導通を見ること。**
**DIN が 1 本ずれていた**ことで、**未接続のピンもテスタでは中間電圧に見えます。**
その間に立てたソフト側の仮説は 2 つとも誤りでした。

**アンプだけ先に確かめる**なら、合成器を通さず正弦波を鳴らすビルドがあります:

```sh
VKVM_BOARD=pico2 VKVM_AUDIO_TONE_HZ=440 scripts/build-rp2350.sh
```

**これは MIDlet の音を全部止めます。** それが目的で、
「アンプが鳴るか」を上に何も挟まずに答えるためのものです。

### 状態表示 LED

**オンボードの GP25。配線不要**です。単色なので、色ではなく点滅パターンで段階を出します。

## ビルドと書き込み

Linux の Bash を使用します。JDK 8、Pico SDK、ARM ツールチェーンなどを [ビルド環境](BUILDING.md) に従って用意し、リポジトリのルートで実行してください。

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

**書き込みは `out/micromidp-pico2.uf2` を 1 つコピーするだけ** ──
BOOTSEL を押しながら挿し、出てきたドライブに置く。

**プログラムとファイルシステムが 1 つの .uf2 に入っています。**
RP2350 のブート ROM は UF2 を書くたびにフラッシュ全体を消すので、
**2 回に分けると後から書いたほうしか残りません。**

**書き直すとファイルシステムも初期化されます** ── インストール済みの suite もセーブデータも。

## この基板で最初に見るもの

**画面が出る前に分かること**は [SETUP.md](SETUP.md) の「動いているかの確認」に
まとめてあります。この基板固有では:

- **`[vkvm] panel ILI9341 176x220 ...`** ── 液晶の初期化まで到達した
- **LED が呼吸し始める** ── MIDlet が走っている。**止まったか終わったかを区別するため**に呼吸します

**Pico 2 は `PICO_BOARD=pico2` が正しい設定**です（SDK が `PICO_RP2350A` を立て、GPIO を 30 に制限する）。
**MINI-A は RP2350B なのでこれが誤り**になり、そちらは `none` を使います ──
同じディレクトリの `.cmake` を真似るときは、そこを見てください。

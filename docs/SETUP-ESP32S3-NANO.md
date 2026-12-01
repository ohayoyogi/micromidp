# Waveshare ESP32-S3-Nano を組む

Waveshare ESP32-S3-Nano に SPI 液晶・タクトスイッチ・MAX98357A アンプ（および任意の MCP23017 12 キーパッド）を接続して MIDlet を動かす手順です。
確認済みの動作範囲は [STATUS.md](STATUS.md)、全基板共通の部品・MCP23017 キー配置・動作確認方法は [SETUP.md](SETUP.md) を参照してください。

## この基板について

- **仕様**: ESP32-S3R8（8 MB オクタル PSRAM 内蔵、16 MB フラッシュ）。電気的には Arduino Nano ESP32 のクローンで、ヘッダピン配列も一致します。
- **確認済みの範囲**: 240×320 表示、AMS、転送の非同期化、MAX98357A からの音声出力を実機で確認済みです（12 キーパッドはビルド確認のみで、配線した動作は未確認）。
- **BOOT ボタンがない点への注意**: 内蔵 USB Serial/JTAG が自動でダウンロードモードに入るため通常の書き込みには不要ですが、自動ダウンロードモードが無効になった場合の復旧手段がありません。Espressif の仕様上、無効化する 4 操作（GPIO19/20 の再設定、ディープスリープ、ライトスリープ、USB コントローラの無効化）からの復旧には「GPIO0 を Low にしてリセット」が必要ですが、この基板では GPIO0 がヘッダに出ていません（RGB LED 緑の 499 Ω パッドのみ）。現在のファームウェアはこの 4 操作をすべて避けています。スリープや USB に関わる変更を行う場合は、復旧にはんだ付けが必要になる可能性に注意してください。

## 配線

シルク表記の `A4` / `A5` は I²C ではなく SPI 液晶に使います。この基板では `A4` / `A5` が GPIO11 / GPIO12（FSPID / FSPICLK）であり、液晶を 80 MHz で駆動するための IO_MUX ピンだからです（GPIO マトリクス経由になると 40 MHz 上限になりフレームレートが半減します）。

そのため、液晶はアナログ側ヘッダ（JP1）、キーはデジタル側ヘッダ（JP2）に配線します。

### 液晶（SPI2 / FSPI、アナログ側ヘッダ JP1）

| 液晶 | GPIO | シルク |
|---|---|---|
| SCK | GPIO12 | A5 |
| MOSI / SDI | GPIO11 | A4 |
| CS | GPIO14 | A7 |
| DC | GPIO1 | A0 |
| RST | GPIO2 | A1 |
| BL | GPIO4 | A3 |
| VCC / GND | 3V3 / GND | |

- **7 ピン品（GMT020-02-7P など）**: BL がないため GPIO4 は接続せず、`VKVM_PANEL=ST7789` でビルドします（バックライトの追加指定は不要。詳細は [SETUP.md](SETUP.md) の「GMT020-02-7P」）。
- **A2（GPIO3）**: JTAG 選択のストラッピングピンのため未使用です。
- **CS の配置**: FSPICS0（GPIO10）は反対側ヘッダの D7 にあるため、配線の横断を避けて A7（GPIO14）に置いています。ESP-IDF の IO_MUX 判定（`spi_common.c` の `check_iomux_pins_quad`）は CS を見ないため速度低下はありません（一方、SCK / MOSI を IO_MUX 以外に置くと警告なしでフレームレートが半減します）。

#### 液晶が正しく表示されないとき

パネル共通の切り分け手順は [SETUP.md](SETUP.md) にまとめています。この基板で発生していた「一部の行しか更新されない」症状は DMA 転送バッファの配置が原因であり対策済みです（詳細は [SETUP.md の「ESP32-S3 の DMA 転送バッファ」](SETUP.md#esp32-s3-の-dma-転送バッファ) を参照）。

### キー（7 個、デジタル側ヘッダ JP2、片側 GND）

| キー | GPIO | シルク | | キー | GPIO | シルク |
|---|---|---|---|---|---|---|
| 上 | GPIO5 | D2 | | 決定 | GPIO9 | D6 |
| 下 | GPIO6 | D3 | | ソフト 1 | GPIO10 | D7 |
| 左 | GPIO7 | D4 | | ソフト 2 | GPIO17 | D8 |
| 右 | GPIO8 | D5 | | | | |

操作用の 5 キーを D2〜D6 に連続配置しています。ソフトキー 2 個は AMS のメニュー操作に必要です。

### MCP23017（12 キー、任意）

| MCP23017 | GPIO | シルク |
|---|---|---|
| SDA | GPIO18 | D9 |
| SCL | GPIO21 | D10 |

電源・RESET・アドレスピンは [SETUP.md](SETUP.md) の共通表に従います（VDD 3V3 / VSS GND / RESET 3V3 / A0〜A2 は GND で `0x20`）。
ESP32-S3 は GPIO マトリクス経由で任意のピンに I²C を割り当てられます。I2S 音声用の連続 3 ピン（D11〜D13）を分断しないよう D9 / D10 に割り当てています（いずれもストラッピングピンではありません）。

### 音声（MAX98357A、任意）

MAX98357A は I2S 入力のアンプで、スピーカーを直接駆動できます。

| MAX98357A | GPIO | シルク |
|---|---|---|
| BCLK | GPIO38 | D11 |
| LRC（LRCLK / WS） | GPIO47 | D12 |
| DIN | GPIO48 | D13 |
| VIN | 5V（VUSB）または 3V3 | |
| GND | GND | |

GPIO48 は基板上のオレンジ色 SCK LED も駆動するため、音声出力中は LED がちらつきます（正常動作です）。

#### SD と GAIN

| ピン | 設定・挙動 |
|---|---|
| SD | 電圧でチャンネルを選択（0.16V 未満で停止、それ以上は分圧で (L+R)/2・R・L）。市販モジュール品の多くは内部プルアップ済みで左チャンネルが選ばれ、未接続のまま鳴ります。チップ単体では 100 kΩ で 3V3 へプルアップします |
| GAIN | GND に接続（12 dB）。開放（9 dB）では小型スピーカーからほとんど聞こえません（実測: 8 Ω 1 W、フルスケール 40%）。歪む場合のみ開放または 3V3（6 dB）にします |

#### 音が出ないときは、配線を導通で確かめる

キーパッド（D9 / D10）と音声（D11 / D12 / D13）が隣接しているため、DIN（D13）が 1 本ずれていても見た目で気づきにくい配置です。

確認にはテスタの電圧測定ではなく**導通モード**を使ってください。未接続のピンも中間電圧を示すため、電圧からは配線の有無を判断できません。次の項目も、信号線が 1 本ずれたまま正常な値を示します。

| 確認する値 | 信号線がずれていても示す値 |
|---|---|
| VIN / SD | 3.25V / 1.65V |
| スピーカー ± と GND の間 | ともに約 1.75V（BTL 中点バイアス） |
| `[vkvm] audio: ... frames out, 0 underruns` | 増え続ける（ドライバは正常に出力） |

I2S 設定（ステレオ・32-bit スロット）は MAX98357A でそのまま動作するため、無音時は設定変更の前にヘッダピンとアンプ端子間の導通を確認してください。

#### 440 Hz トーンでの単体確認とトラブルシュート

合成器や MIDlet を介さず、起動後にリセットするまで 440 Hz を鳴らし続けるビルドでアンプを確認できます（既定ビルドでは鳴りません）。

```sh
VKVM_AUDIO_TONE=440 JDK8=/path/to/jdk8 scripts/build-phoneme-esp32s3.sh esp32s3-nano
```

起動ログの例:

```text
[vkvm] audio: I2S 22050 Hz, BCLK 38 / LRC 47 / DIN 48
[vkvm] audio: playing 440 Hz until reset (VKVM_AUDIO_TONE_HZ)
```

| 症状 | 確認する箇所 |
|---|---|
| 完全に無音 | DIN の導通（上記）→ GAIN の GND 接続 → VIN / GND / SD |
| かすかにしか聞こえない | GAIN が開放のまま。GND へ接続する |
| ログに `I2S init failed` | 液晶やキーとのピン衝突 |
| ログに `no I2S channel` | I2S チャネルが他で使用中 |
| 音は出るが途切れる | `vkvm_audio_stats()` の underrun を確認 |
| 音が歪む | GAIN を開放（9 dB）または 3V3（6 dB）へ変更、またはスピーカーのインピーダンスを確認 |

### 状態表示 LED

GPIO46 / GPIO0 / GPIO45 に接続された基板上の RGB LED を使用します（配線不要）。Waveshare Wiki の資料欄に WS2812B のデータシートが載っていることがありますが、この基板に載っているのは通常の RGB LED（SMLP34RGB2W と 499 Ω 抵抗 3 本）です。

3 本ともストラッピングピンのため、リセット後に起動しなくなった場合はまず `VKVM_LED_KIND` を `VKVM_LED_NONE` に変更して切り分けてください。

## ビルドと書き込み

### 配布構成（最大構成）と同じイメージを作る

ESP32-S3 版は、GPLv2 の本プロジェクトと Apache License 2.0 の ESP-IDF がライセンス非互換のため、ビルド済みバイナリを再配布しません（方針は [RELEASE.md](RELEASE.md) を参照）。同じ最大構成のイメージは Docker を使ってソースから生成できます。

```sh
JDK8=/path/to/jdk8 scripts/package-release.sh esp32s3-nano
```

- **必要なもの**: Docker（ESP-IDF はコンテナ内で使用）、JDK 8、uv（x86-64 ホストでは `gcc-multilib` も必要）。uv は JAR 差し替え用素材の作成とイメージ再生成検査に使います（前提は [RELEASE.md](RELEASE.md) を参照）。
- **生成物**: `out/verify/micromidp-<版>-esp32s3-nano.zip`。中の `micromidp-esp32s3-nano.bin` をアドレス `0x0` に書き込みます（`esptool.py --chip esp32s3 write_flash 0x0 micromidp-esp32s3-nano.bin`）。
- **構成**: 240×320、AMS、音声あり、12 キーあり（PlanetJump・StarRaid・ManyBalls と診断 MIDlet を同梱）。実効値は `MANIFEST.txt` に記録されます。
- **扱い**: 生成した zip は手元の検証用です。再配布しないでください。

一度生成したパッケージで別の JAR だけを試したい場合は、ファームウェアを再コンパイルせず差し替えられる [JAR の差し替え手順](CUSTOM-IMAGE.md) を使えます。

### 設定を変えてビルドする

画面は既定 240×320（`VKVM_SCREEN=176x220` 等で変更）、起動は既定で単体 MIDlet（アプリ一覧にする場合は `VKVM_BOOT_MODE=ams`）です。設定は 3 コマンドすべてに同じ値を指定します。

クリーンなツリーでは、クラスライブラリ生成 → MIDlet ビルド → アプリ結合の 3 段階になります（2 回目以降は最後の 1 コマンドのみで済みます）。

```sh
VKVM_STOP_AFTER_STACK=1 JDK8=/path/to/jdk8 scripts/build-phoneme-esp32s3.sh esp32s3-nano
CLDC_BUILD=/tmp/build-cldc-esp32s3 MIDP_BUILD=/tmp/build-midp-esp32s3 JDK8=/path/to/jdk8 scripts/build-content.sh
JDK8=/path/to/jdk8 scripts/build-phoneme-esp32s3.sh esp32s3-nano

# GMT020-02-7P（2.0" ST7789）を使う場合は 3 つとも VKVM_PANEL=ST7789 を付ける
```

書き込みとシリアルモニタ:

```sh
cd targets/esp32s3 && idf.py -p /dev/ttyACM0 flash monitor
```

- BOOT ボタン操作は不要です（内蔵 USB Serial/JTAG が自動でダウンロードモードに入ります）。
- Windows で `PermissionError` が出る場合は、シリアルポートを開いている別ウィンドウ（`idf.py monitor`、シリアルターミナル、Arduino IDE など）を閉じてください。
- `javacall/` 以下を変更した場合はアプリ単体の再ビルドでは反映されないため、上のスクリプトを再実行してください。

## 未確認事項（12 キーパッド）

12 キーパッドはビルドが通っている状態で、実機配線での動作確認は行っていません。
ドライバ・キー対応表・デバウンス処理は RP2350B-MINI-A と共通（`javacall/implementation/common/keypad.c`）で、固有部分は `targets/esp32s3/main/i2c.c` のみです。

実機で確認する際は、起動ログに `nothing answers at 0x20` が出るかを確認してください。ESP32-S3 版はレジスタアクセス前にバスを probe するため、「デバイスが応答しない」と「応答するがアドレスが異なる」を切り分けられます。

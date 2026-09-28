# ESP32-S3 ターゲット

MIDP スタック一式を ESP32-S3 向けにビルドします。

この文書はターゲットのビルド構造、設定、基板ごとの条件を説明します。
基板の配線と書き込みは [ESP32-S3-Nano のセットアップ](../../docs/SETUP-ESP32S3-NANO.md)、
実行・実機検証の範囲は [対応状況](../../docs/STATUS.md) を参照してください。

## 過去の記録（2026-08-21 時点、当時のビルドのみ）

```
アプリ本体          1,542,800 バイト
  Flash .rodata       982,480   ← ROM イメージ（romize 済みクラス）はここ
  Flash .text         479,824
内蔵 SRAM (DIRAM)     130,223 / 341,760 (38%)   残り 211,537
  .bss                 66,472
  .data                18,156
IRAM                   16,383 / 16,384 (100%)
```

Java ヒープは PSRAM から取ります。
`CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=16384` により 16KB 以上の確保は PSRAM に回り、VM はヒープを 1 回で確保します。
内蔵 SRAM が 211KB 残るので、インタプリタの作業セットは内蔵に置けます。

実行時のメモリ使用量は未測定です。
armhf デスクトップでは「ヒープ 1MB で RSS 5.7MB」でしたが、この値を ESP32-S3 に外挿した数字はありません。

この数値は当時の構成の記録であり、現在の Zero ビルドのフットプリントや空き容量を示しません。

## 必要なもの

| | |
|---|---|
| ボード構成 | N16R8/Nano は 16MB フラッシュ・8MB オクタル PSRAM。Zero は 4MB フラッシュ・2MB クアッド PSRAM |
| ESP-IDF v5.3 | `espressif/idf:release-v5.3` の docker イメージを使う |

N8R2 を含む構成は、選択したボード定義と PSRAM 容量に合わせて設定してください。Zero の構成は 2MB クアッド PSRAM を使用します。

## ビルドと書き込み

```sh
scripts/build-phoneme-esp32s3.sh <board>  # javacall → pcsl → CLDC → MIDP → アプリ
cd targets/esp32s3 && idf.py -p /dev/ttyACM0 flash monitor
scripts/make-esp32s3-image.py            # 別の機械で書き込むなら（1 本の .bin にまとめる）
```

USB ポートが 2 つある基板では、2 つの役割が異なります。
UART 側（`ESP-PROG` 表記の隣）は `/dev/ttyUSB*`、ネイティブ USB 側は `/dev/ttyACM*` に出ます。
書き込みはどちらからでもできますが、printf の出力が出るのは UART 側です。
このターゲットはその出力を画面の代わりに使います。

`--pack` が出す `out/esp32s3-flash.tar.gz` には 4 つの `.bin` と `flash.sh` が入っています。
書き込む側に必要なのは `pip install esptool` だけで、ESP-IDF もこのリポジトリも要りません。

```
0x0      bootloader.bin
0x8000   partition-table.bin
0x10000  micromidp_esp32s3.bin
0x610000 storage.bin          ← lib/ と app.jar
```

## 起動時の出力

```
[vkvm] phoneME on ESP32-S3
[vkvm] PSRAM 8386... free, internal 3...  free
[vkvm] spiffs .../4194304 bytes used
[vkvm] pool 3 MB, heap 1 MB
[vkvm] booted in ...ms; entering the slice loop
MARK-START
MARK-PAINT 128x128
--- frame 1  t=...ms  free=.../... ---
|                                |
```

`[vkvm] no PSRAM.` が出る場合は、選択したボード定義と sdkconfig の PSRAM 設定を確認します。
`MARK-START` まで出て `MARK-PAINT` が出ないなら、VM は動いていて描画で止まっています。
フレーム番号と経過時間が進んでいて絵が変わらない場合は、MIDlet が静止しているだけで正常です。

MIDlet を差し替えるときは `storage/app.jar` を置き換えて再ビルドします。
jar は preverify 済みのもの（`scripts/build-content.sh` が作るもの）に限ります。
preverify していない jar は、インストールには成功し、起動時に理由を出さずに失敗します。

## 出力

ディスプレイが無くても動きます。
フレームは UART に 32x16 のテキストとして 0.5 秒に 1 回出ます。

```
--- frame 214  t=8123ms  free=7340032/211537 ---
|            .:-=+*#         |
```

シリアル 1 本しか無い機械では、「動いていて描いていない」と「止まっている」をフレームの内容だけでは区別できません。
そのため各フレームにフレーム数と経過時間を付けています。
SPI パネルを付ける場合に差し替えるのは `present_uart()` 1 つだけです。

## 別の機械からシリアルを読む

基板をつないだ機械と、ログを読む機械を分けられます。
ボードのある機械でシリアルを TCP に出し（`socat` か `ser2net` のどちらか）、読む側から接続します。

ボードのある機械で:

```sh
# 読むだけなら、生の TCP で足りる
socat TCP-LISTEN:5555,reuseaddr,fork /dev/ttyUSB0,raw,echo=0,b115200

# 書き込みまで行うなら RFC2217。DTR/RTS を運ぶので esptool がリセットできる
ser2net -d -C "5555:raw:0:/dev/ttyUSB0:115200 remctl"
```

多くの場合どちらの機械も NAT の内側にあるので、SSH でポートを転送します。
待ち受けるのはボード側、接続するのは読む側です。

```sh
ssh -R 5555:localhost:5555 <読む側のホスト>
```

読む側で:

```sh
python3 -m serial.tools.miniterm socket://127.0.0.1:5555 115200
```

接続前に出た行は残らないので、接続してからリセットを押します。
ログの時刻は壁時計ではなく捕捉開始からの秒です（行と行の間隔を読むため）。

書き込みも遠隔で行う場合は `rfc2217://` を使います。

```sh
python3 -m esptool --port rfc2217://127.0.0.1:5555 --chip esp32s3 write_flash ...
```

生の TCP（`socket://`）では DTR/RTS を送れず、ブートローダに入れられないので書き込めません。
手で BOOT を押しながら RESET すれば `--before no_reset` で書き込めますが、手元で `flash.sh` を実行するほうが手順は少なくなります。

## ESP32-S3 固有のビルド条件

1. `sys/statvfs.h` がありません。空き容量は「大きな値を返す」実装で足ります（`dir.c`）。
2. `-mlongcalls` が javacall、pcsl、CLDC の 3 つすべてに必要です。
   ESP32-S3 の直接 call は 1MB しか届かず、イメージはそれより大きいためです。
   指定が無いと、リンカは `dangerous relocation: call target out of range: memset` のように、無関係な libc 関数の名前でエラーを報告します。
3. `GlobalDefinitions_gcc.hpp` のフォールバックは x86 向けです。
   `int $03` を出力し、Xtensa のアセンブラが `unknown opcode or format name 'int'` を報告します。
   Xtensa では `__XTENSA__` の分岐を使います。
4. `-lpthread` がありません。
   ESP-IDF がアプリのリンク時に供給するので、VM 単体の実行ファイルはリンクできません。
   ライブラリはビルドできます。
5. `ftruncate` / `nanosleep` は ESP-IDF の通常のリンク設定だけでは解決できません。
   CMake のアーカイブ順に依存するため、必要な IDF アーカイブを同じリンクグループへ含めます。
   IDF に無い `nanosleep` は `main.c` の実装を使用します。
6. SPIFFS のファイル名長は既定で 32 文字です。
   MIDP の skin（`/lib/datefield.image_icon_time.png` は 34 文字）が入らないため、`CONFIG_SPIFFS_OBJ_NAME_LEN=64` にしています。

---

## ESP32-S3-Zero

4MB フラッシュ / 2MB クアッド PSRAM 向けの基板定義です。

### ボード構成

パーティション、PSRAM モード、VM プールは、ボード定義と sdkconfig で一致させます。

| | ESP32-S3-Nano | ESP32-S3-Zero |
|---|---|---|
| フラッシュ | 16MB | 4MB |
| パーティション合計 | 10MB 超 | 4MB に収める必要 |
| PSRAM | Octal | Quad |
| VM プール | 3MB | 576KB |

オクタル設定でクアッド品にアクセスすると、PSRAM は 0 バイトと報告されます。
`app_main` はそれを検知して停止し、モジュール名を表示します。

Zero ではボード定義が VM ヒープを 512KB、プールを 576KB に設定します。プールはヒープを含む値であり、
3MB の設定を別の基板から流用しないでください。現行コミットでこの値が実機上のアプリに十分かどうかは確認していません。

### ピンアサイン

GPIO1〜13 だけを使います。
この基板は GPIO を 2.54mm ヘッダ（配線用）と 2.00mm パッド（他基板へのリフロー用）の 2 群に出しています。
GPIO14/15/16 は後者なので使いません。

GPIO3 は JTAG 選択用の strapping ピンで、現行定義ではキーに使いません。残る GPIO1〜13 の割り当てで、
表示、バックライト、MISO 予約、5 キーを構成します。

画面の高速 3 本は SPI2 の IO_MUX ピンに固定しています。ESP32-S3 は GPIO マトリクス経由でも任意ピンに出せます。
ESP-IDF v5.3 の仕様では 80MHz 以下なら GPIO マトリクス使用時も同じ扱いになるため、IO_MUX でないことだけを理由に
40MHz を上限とはしません。実際に使える周波数は、パネル、配線、信号品質を含めて測定します。

| 用途 | ピン | |
|---|---|---|
| LCD SCK | GPIO12 | FSPICLK（IO_MUX） |
| LCD MOSI | GPIO11 | FSPID（IO_MUX） |
| LCD CS | GPIO10 | FSPICS0（IO_MUX） |
| LCD DC | GPIO9 | |
| LCD RST | GPIO8 | |
| LCD バックライト | GPIO7 | 初期化が終わるまで消しておくために GPIO を割いている |
| ↑ / ↓ | GPIO1 / GPIO2 | GND へ落とすスイッチ。内部プルアップ |
| ← / → / FIRE | GPIO4 / GPIO5 / GPIO6 | |
| （予約・未接続） | GPIO13 | FSPIQ = MISO。SD カード用 |
| （オンボード） | GPIO21 | WS2812 |

ソフトキーは配線していません。
現状ソフトキーを使う MIDlet が無く、最後の 2 本を AMS 用に使うとバックライト制御が無くなるためです。
2.00mm パッドを使える場合は、最初にソフトキーを足します。

現行定義で使っていないピン：GPIO0（BOOT）、GPIO3（JTAG 選択・strapping）、GPIO19/20（USB）、GPIO26〜32（内蔵フラッシュ・PSRAM）、GPIO43/44（UART0）、GPIO45（電圧選択）。
GPIO33〜37 は外に出ていません。

### 書き込み

```sh
esptool.py --chip esp32s3 write_flash 0x0 out/micromidp-esp32s3-zero-4MB.bin
```

イメージは 1 ファイル・1 アドレスにまとめてあります（`scripts/make-esp32s3-image.py`）。
ESP-IDF の 4 分割で書き込む場合は `idf.py -p /dev/ttyUSB0 flash monitor` でも構いません。

### 過去の容量記録（対象コミット・日付未特定のビルド成果物）

| | |
|---|---|
| アプリ | 1,556KB / 2,432KB のパーティション（36% 空き） |
| storage | 1,600KB（MIDP の lib/ 636KB ＋ StarRaid 8.5KB） |
| フラッシュ合計 | 4,096KB ちょうど |

この表は当時の成果物の記録です。現在のビルドが同じサイズに収まること、実機で起動すること、
パネルや入力が動作することは確認していません。構成を増やす場合の容量計算と検証手順は
[ESP32-S3-Zero 構成案](../../docs/ESP32S3-ZERO-PROPOSAL.md)を参照してください。


---

## ESP32-S3-Nano（Waveshare、ESP32-S3R8）

16MB フラッシュ / 8MB オクタル PSRAM で、メモリ構成は YD-ESP32-23 と同じです。
電気的には Arduino Nano ESP32 のクローンで、ヘッダのピン番号は Arduino 版と一致します（回路図のネット名で確認済み）。

```sh
VKVM_BOARD=esp32s3-nano VKVM_BOOT_MODE=ams \
    scripts/build-phoneme-esp32s3.sh
python3 scripts/make-esp32s3-image.py targets/esp32s3/build out/micromidp-nano.bin
esptool.py --chip esp32s3 write_flash 0x0 out/micromidp-nano.bin
```

### BOOT ボタンが無い

この基板には RESET ボタンしかありません。
USB は ESP32-S3 のネイティブ USB 1 系統だけで、回路図にブリッジ IC はありません（`USB_D_P` / `USB_D_N` が ESD 保護を経て直結）。

書き込みは内蔵 USB Serial/JTAG 経由で行い、ボタン操作も esptool の特別なオプションも要りません。
Espressif の文書は "The USB Serial/JTAG Controller is able to put the ESP32-S3 into download mode automatically" と記載しています。

ただし、自動 download mode が使えなくなった場合の復旧経路がありません。
同じ文書は自動 download mode を無効にする操作を 4 つ挙げており、復旧手段は「GPIO0 を GND に落として reset」だけです。

| 無効にする操作 | この移植では |
|---|---|
| GPIO19/20（USB）を再設定する | ヘッダに出ていないので割り当てられない |
| deep sleep に入る | 入らない |
| light sleep に入る | 入らない |
| USB Serial/JTAG を無効化する | していない（コンソールは既定のまま） |

この基板の GPIO0 はどのヘッダにも出ていません。
RGB LED の緑チャンネルにつながっており、触れられるのは 499R の抵抗のパッドだけです。
したがって、上の 4 つは起きたときに復旧するものではなく、起こさないように避けるものです。
スリープと USB に関わる変更を入れると、復旧に半田付けが必要になる可能性があります。

コンソールは設定を変えていません。
ESP-IDF の既定で USB Serial/JTAG がセカンダリコンソールになり、UART0 と両方に printf が出ます。
USB Serial/JTAG をプライマリにすると、ホストが読んでいないときに printf がブロックする可能性があるため、変えていません。
書き込みも同じペリフェラル経由なので、ホストの接続の有無で挙動が変わらない構成を選んでいます。

### ピンアサイン

表示はアナログ側、キーはデジタル側のヘッダに置きます。
シルクの印象とは逆ですが、この配置で合っています。
性能を優先して使う 3 本（SPI2 の IO_MUX）が、この基板では A4 / A5 / A6 に出ているためです。
ラベルに従うと表示の高速線が GPIO マトリクス経由になります。ESP-IDF v5.3 では 80MHz 以下の設定で
GPIO マトリクス使用時も同じ扱いになるため、40MHz 上限とは断定しません。パネルと配線を含む実効周波数は測定が必要です。

JP1（アナログ側）= 表示 7 本

| ラベル | GPIO | 用途 |
|---|---|---|
| A0 | 1 | LCD DC |
| A1 | 2 | LCD RST |
| A2 | 3 | 未使用（JTAG select ストラップ） |
| A3 | 4 | LCD バックライト |
| A4 | 11 | LCD MOSI（FSPID） |
| A5 | 12 | LCD SCK（FSPICLK） |
| A6 | 13 | 予約: SD MISO（FSPIQ） |
| A7 | 14 | LCD CS |

JP2（デジタル側）= キー

| ラベル | GPIO | 用途 |
|---|---|---|
| D2〜D6 | 5 / 6 / 7 / 8 / 9 | ↑ / ↓ / ← / → / FIRE |
| D7 / D8 | 10 / 17 | ソフトキー 1 / 2 |
| D9〜D13 | 18 / 21 / 38 / 47 / 48 | 空き（D13 はオンボードの SCK LED も駆動） |
| D0 / D1 | 44 / 43 | 空き（UART0） |

空きは 7 本です。
音声（A-01）の I2S 3 本はここに入ります。
I2S の線は表示やキーの隣に置く必要がありません。

### CS を FSPICS0 に置いていない理由

FSPICS0 は GPIO10 で、反対側のヘッダ（D7）にあります。
そこに置くと表示の線が 1 本だけ基板を横断しますが、横断しても速度は上がりません。
ESP-IDF の IO_MUX 判定（`esp_driver_spi/src/gpspi/spi_common.c` の `check_iomux_pins_quad`）は `sclk` / `mosi` / `miso` / `quadwp` / `quadhd` だけを見て、CS を見ないためです。
CS はどちらにしてもマトリクス経由で、転送ごとに 1 回動くだけです。

この判定は ESP-IDF のソースで確認しました。
CS のピン変更は、SCK や MOSI の変更と異なり、IO_MUX の判定対象ではありません。実効フレームレートは設定と配線を測定して確認します。

### RGB LED は WS2812 ではない

wiki の資料一覧には WS2812B のデータシートが載っていますが、ESP32-S3-Zero の資料の流用で、この基板のものではありません。
回路図の DL1 は SMLP34RGB2W で、499R の抵抗 3 本（R10/R11/R12）を経て GPIO46 / GPIO0 / GPIO45 につながっています。
WS2812 はデータ線 1 本で、電流制限抵抗を持ちません。
この基板の LED は通常の RGB LED です。

したがって `led.c`（RMT で WS2812 を駆動）はこの基板では使えず、LED は消灯のままです。
PWM 3 本のバックエンドを書けば点灯でき、YD-ESP32-23 と違って半田ジャンパは不要です。
書いていない理由の一つは、3 本のうち 2 本が上記の GPIO0 / GPIO46 ストラップであることです。

## YD-ESP32-23（VCC-GND Studio、ESP32-S3-WROOM-1 N16R8）

16MB フラッシュ / 8MB オクタル PSRAM の DevKitC-1 クローンです。
USB は 2 系統（CH343P の USB-UART と、ESP32-S3 のネイティブ USB）あります。

```sh
VKVM_BOARD=yd-esp32-23 scripts/build-phoneme-esp32s3.sh
esptool.py --chip esp32s3 write_flash 0x0 out/micromidp-yd-esp32-23.bin
```

### ピンアサイン

14 本すべてが J1 ヘッダ側にあります。
J1 は両端に 3V3 / 5V / GND も持っているので、液晶もキーパッドも J1 の 1 列だけで配線でき、基板をまたぎません。

J1 の物理的な並び（上から）:

| ピン | 用途 |
|---|---|
| 3V3 / 3V3 / RST | （電源と基板のリセット） |
| GPIO4 | キー ↑ |
| GPIO5 | キー ↓ |
| GPIO6 | キー ← |
| GPIO7 | キー → |
| GPIO15 | キー FIRE |
| GPIO16 | ソフトキー 1 |
| GPIO17 | ソフトキー 2 |
| GPIO18 | LCD バックライト |
| GPIO8 | LCD RST |
| GPIO3 | strapping。未使用 |
| GPIO46 | strapping。未使用 |
| GPIO9 | 空き（FSPIHD。SD の CS 候補） |
| GPIO10 | LCD CS |
| GPIO11 | LCD MOSI |
| GPIO12 | LCD SCK |
| GPIO13 | 空き（FSPIQ＝MISO。SD 用に予約） |
| GPIO14 | LCD DC |
| 5V / GND | （電源） |
| （オンボード GPIO48） | WS2812。基板側のジャンパを半田で短絡しないと点灯しない（下記） |

キー 7 本が連続し、液晶が下側にまとまり、未使用の strapping 2 本がその境目に来ます。
これはヘッダの並びによるもので、この順を保つと配線が簡単になります。

### RGB LED は出荷状態では接続されていない

この基板の WS2812 は、GPIO48 との間にある未実装の 0603 パッドを半田で短絡するまで配線されていません。
シルクの「RGB」の下にある小さな隙間が、そのパッドです。

ソフトウェア側の設定では点灯しません。
GPIO48 には 800kHz の信号が出ていますが、その先がつながっていません。

点灯させるには 2 つのパッドを半田でブリッジします（抵抗でも可。値は問わず、導通すればよい）。
この点はデータシートにもピンアウト図にも記載が無く、根拠は[ベンダの issue](https://github.com/vcc-gnd/YD-ESP32-S3/issues/1) です。
短絡していない基板では、GPIO48 を別の用途に使えます。

J3 側（GPIO1, 2, 38〜42, 21, 47 など）はすべて空いています。
液晶やキーの隣に置く必要がない信号は、そちらへ配線します。

液晶の高速 3 本（SCK/MOSI/CS）は、現行定義では SPI2 の IO_MUX ピンへ割り当てています。
GPIO マトリクス経由でも任意ピンに出せます。ESP-IDF v5.3 では 80MHz 以下の設定で GPIO マトリクス使用時も同じ扱いになるため、
IO_MUX でないことだけから 40MHz 上限とは断定しません。パネルと配線を含む実効周波数は測定が必要です。

使えないピン：GPIO0（BOOT）、GPIO3 / GPIO45 / GPIO46（strapping）、GPIO19/20（USB）、GPIO35/36/37（オクタル PSRAM のデータ線。この基板では使用中）、GPIO43/44（UART0）。

### S3-Zero との違いはピン数

Zero は現行定義で、配線しやすい GPIO1〜13 を使い、バックライト制御を残してソフトキーを省いています。
この基板は両側のヘッダに十分なピンがあるので、ソフトキーを含めてすべて配線できます。
ソフトキー 2 本が配線してあるので、MIDP の AMS を追加の配線なしで使えます。

### メモリ

ヒープとプールはボードごとに設定します（`VKVM_HEAP_KB` / `VKVM_POOL_KB`）。
2 枚の ESP32-S3 基板で PSRAM 容量が 4 倍違うので、片方で適切な値がもう片方では PSRAM の大半を占めます。

| | ヒープ | プール | PSRAM |
|---|---|---|---|
| ESP32-S3-Zero | 512KB | 576KB | 2MB |
| YD-ESP32-23 | 1MB | 1088KB | 8MB |
| ESP32-S3-Nano | 1MB | 1088KB | 8MB |

1MB は、実測で最も重い MIDlet（384KB）を大きく上回ります。
phoneME はヒープを起動時にまとめて確保するので、1MB を超えて増やすと、使わない分もそのまま常駐します。

### フラッシュは 16MB のうち約 4MB だけ使う

残りは意図的に未割り当てです。
パーティションをフラッシュ全体に合わせると、空の SPIFFS が 12MB でき、配布する結合イメージが 16MB になります（中身は 1.6MB）。
storage 2MB は、MIDP の skin 636KB と手で入れる程度の MIDlet に十分な容量です。

### 起動モード（ビルド時に選択）

```sh
# 1 本だけ書き込んで直接起動する（既定）
VKVM_BOARD=yd-esp32-23 VKVM_MIDLET=bench.jar scripts/build-phoneme-esp32s3.sh

# 全部インストールして AMS（アプリ一覧）を起動する
VKVM_BOARD=yd-esp32-23 VKVM_BOOT_MODE=ams scripts/build-phoneme-esp32s3.sh
```

| モード | 動作 |
|---|---|
| `midlet`（既定） | `VKVM_MIDLET` の 1 本を入れて直接起動。メニューが無く、電源投入からアプリまでが最短 |
| `ams` | `samples/` の全 MIDlet を入れ、MIDP 内蔵のアプリ管理画面を起動。一覧・起動・情報・削除ができる |

AMS はメニューをソフトキーに割り当てるので、ソフトキーが必要です。
この基板は GPIO16/17 に配線してあるので使えます。
ソフトキーの無い基板では AMS を操作できないため、`midlet` を使います。

AMS 用に追加で必要なファイルが 2 つあり、ビルドが自動で入れます。

- `appdb/` のアイコン 12 個（25KB）。
  AMS はこれを suite ストアから読みます。
  無いと画面を持つ前の static 初期化子で NullPointerException を投げ、アイコンと無関係なクラスのスタックトレースが出ます。
- `lib/manager.jad`。
  `logo-displayed` を 1 にするための 6 行です。
  無いと AMS は起動時にスプラッシュを出し、それを消すタイマが発火しないため先に進みません（Vita で確認）。

### 画面サイズ（ビルド時に選択）

```sh
VKVM_SCREEN=176x220 VKVM_BOOT_MODE=ams scripts/build-phoneme-esp32s3.sh
```

既定は 240x320 です。
上は 176x220 を選ぶ例です。

PSRAM がある基板では、フレームバッファ（最大 150KB）を 8MB から取るので、容量の制約にはなりません。
RP2350 のように内蔵 SRAM を VM と取り合う構成とは異なり、どちらを選ぶかは用途で決めます。

| | フレームバッファ | 性格 |
|---|---|---|
| 240x320（既定） | 150KB | ILI9341 の実解像度。余白なく画面いっぱいになる。画素数は 176x220 の約 2 倍 |
| 176x220 | 77KB | 小さいキャンバス。座標を直接書いた MIDlet でも収まりやすい |

画素数が増えた分は SPI の転送量として効きます。
描画系のベンチ（CLR / IMG）は下がり、CPU 項目はインタプリタ単体の測定なので変わらない見込みです（未測定）。

### 同梱される MIDlet

`samples/BUILD` の MIDlet はすべてビルドされ、`out/apps.txt` に一覧が書かれます。
基板はこのファイルを読んでインストールします。
ディレクトリ走査でも同じことはできますが、SPIFFS には実ディレクトリが無く、一覧ファイルのほうが入れた MIDlet を明示できます。

| jar | 内容 |
|---|---|
| `bench.jar` | 6 項目のベンチマーク（塗り / 矩形 / 線 / 画像 / 文字 / 純計算）を fps で報告。全ターゲットで同じ MIDlet なので横並びで比較できる |
| `starraid.jar` | 動作確認用のゲーム |

ベンチは各行と最後のまとめに解像度を付けます。

```
[BENCH] 240x320 CLR frames=93 ms=3011 fps=30.8
...
[BENCH] RESULT 240x320 CLR=30.8 RECT=28.1 LINE=12.4 IMG=19.7 TEXT=25.0 CPU=3.1
```

比較には `RESULT` の 1 行を使います。
CLR と IMG は面積に比例し、CPU は比例しないので、解像度の無い測定値どうしは比較できません。

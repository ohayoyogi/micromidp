# ESP32-S3 ターゲット

**MIDP スタック一式を ESP32-S3 向けにビルドする。**

**実機で MIDlet が動いています** ── YD-ESP32-23 で 2026-08-27、ESP32-S3-Nano で 08-31。
**AMS・ベンチマーク・240x320・転送の非同期化まで確認済み。**

| | |
|---|---|
| **基板の組みかた・配線・書き込み** | **[../../docs/SETUP-ESP32S3-NANO.md](../../docs/SETUP-ESP32S3-NANO.md)** |
| 検証状況の一覧 | [../../docs/STATUS.md](../../docs/STATUS.md) |

**このファイルはターゲットの内部の話**（ビルドの構造、移植で踏んだこと、基板ごとの事情）
です。**検証状況を書かないこと** ── STATUS.md が持ちます。2 か所に書くと必ず片方が古くなり、
実際このファイルは「実機での実行は未確認」と 5 日間書いていました。

## 実測（2026-08-21 時点、ビルドのみの数字）

```
アプリ本体          1,542,800 バイト
  Flash .rodata       982,480   ← ROM イメージ（romize 済みクラス）はここ
  Flash .text         479,824
内蔵 SRAM (DIRAM)     130,223 / 341,760 (38%)   残り 211,537
  .bss                 66,472
  .data                18,156
IRAM                   16,383 / 16,384 (100%)
```

**Java ヒープは PSRAM から取る**（`CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=16384` により、
16KB 以上の確保は PSRAM に回る。VM はヒープを 1 回で確保する）。
**内蔵 SRAM を 211KB 残せている**ので、インタプリタの作業セットは内蔵に置ける。

**armhf デスクトップでの実測は「ヒープ 1MB で RSS 5.7MB」。この外挿はまだ数字ではない。**

## 必要なもの

| | |
|---|---|
| **ESP32-S3-DevKitC-1-N16R8** | **R8 必須**（8MB オクタル PSRAM）。16MB フラッシュ |
| ESP-IDF v5.3 | `espressif/idf:release-v5.3` の docker イメージを使う |

**N8R2 を買わないこと。** 2MB のクアッド PSRAM ではヒープが取れない。

## ビルドと書き込み

```sh
scripts/build-phoneme-esp32s3.sh <board>  # javacall → pcsl → CLDC → MIDP → アプリ
cd targets/esp32s3 && idf.py -p /dev/ttyACM0 flash monitor
scripts/make-esp32s3-image.py            # 別の機械で焼くなら（1 本の .bin にまとめる）
```

**USB ポートは 2 つあり、同じではない。** UART 側（`ESP-PROG` 表記の隣）は
`/dev/ttyUSB*`、ネイティブ USB 側は `/dev/ttyACM*` に出る。
**どちらでも焼けるが、printf の出力が出るのは UART 側**で、
このプロジェクトはそれを唯一の画面として使う。

`--pack` が出す `out/esp32s3-flash.tar.gz` には 4 つの `.bin` と `flash.sh` が入っている。
**焼く側に必要なのは `pip install esptool` だけ**（IDF もこのリポジトリも要らない）。

```
0x0      bootloader.bin
0x8000   partition-table.bin
0x10000  micromidp_esp32s3.bin
0x610000 storage.bin          ← lib/ と app.jar
```

## 最初に見るべき出力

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

**`[vkvm] no PSRAM.` で止まったらボードが違う**（`N8R2` などは 2MB のクアッド PSRAM）。
`MARK-START` まで出て `MARK-PAINT` が出ないなら VM は動いていて描画で止まっている。
**フレーム番号と経過時間が進んでいるのに絵が変わらないのは正常**（MIDlet が静止しているだけ）。

MIDlet を差し替えるときは `storage/app.jar` を置き換えて再ビルドする。
**preverify 済みの jar でなければならない**（`scripts/build-content.sh` が作るもの）。
未 preverify の jar はインストールに成功してから、理由を言わずに起動に失敗する。

## 出力

ディスプレイは要らない。フレームは UART に 32x16 のテキストとして 0.5 秒に 1 回出る。

```
--- frame 214  t=8123ms  free=7340032/211537 ---
|            .:-=+*#         |
```

**これは飾りではない。** シリアル 1 本しか無い機械では
「動いていて描いていない」と「止まっている」が区別できないので、
フレーム数と経過時間を必ず一緒に出す。SPI パネルを付けるなら
差し替えるのは `present_uart()` 1 つだけ。

## 別の機械から見る（この環境からデバッグする場合）

**ボードは手元に、解析はこちらに**、という分け方ができる。**シリアルが唯一の証拠**
なので、貼り付けではなく直接読めるようにしておく価値がある。

**ボードのある機械で**（`socat` か `ser2net` のどちらか）:

```sh
# 読むだけでよいなら、生の TCP で足りる
socat TCP-LISTEN:5555,reuseaddr,fork /dev/ttyUSB0,raw,echo=0,b115200

# 焼くところまでやるなら RFC2217。DTR/RTS を運ぶので esptool が自分でリセットできる
ser2net -d -C "5555:raw:0:/dev/ttyUSB0:115200 remctl"
```

**SSH で入るときにポートを送る**（多くの場合どちらも NAT の内側なので、
待ち受けるのはボード側、繋ぎに行くのはこちら側にする）:

```sh
ssh -R 5555:localhost:5555 <このホスト>
```

**こちら側で:**

```sh
python3 -m serial.tools.miniterm socket://127.0.0.1:5555 115200
```

**先に捕まえてからリセットを押すこと。** 接続前に出た行は残らない
（自己テストで実際に 1 行目を落とした）。ログの時刻は**捕捉開始からの秒**で、
壁時計ではない — 読むときに知りたいのは「次の行まで何秒かかったか」だから。

**焼くのも遠隔からやるなら `rfc2217://`**:

```sh
python3 -m esptool --port rfc2217://127.0.0.1:5555 --chip esp32s3 write_flash ...
```

**生の TCP（`socket://`）では焼けない。** DTR/RTS を送れず、
ブートローダに入れられないため。**手で BOOT を押しながら RESET** すれば
`--before no_reset` で焼けるが、素直に手元で `flash.sh` を実行するほうが速い。

## Vita 版と違ったところ（全部この移植で踏んだ）

1. **`sys/statvfs.h` が無い。** 空き容量は「大きな値を返す」で足りる（`dir.c`）。
2. **`-mlongcalls` が要る。** ESP32-S3 の直接 call は 1MB しか届かず、
   イメージはそれより大きい。**無いとリンカが
   `dangerous relocation: call target out of range: memset` と言う** —
   何も悪くない libc 関数の名前で報告される。**javacall・pcsl・CLDC の 3 つ全部に要る。**
3. **`GlobalDefinitions_gcc.hpp` のフォールバックが x86。** `int $03` を吐き、
   Xtensa のアセンブラが `unknown opcode or format name 'int'` と言う。
   **これは ARM ホストで踏んだのと同じ罠**（`__XTENSA__` の分岐を足した）。
4. **`-lpthread` が無い。** ESP-IDF がアプリのリンク時に供給するので、
   VM 単体の実行ファイルはリンクできない。**ライブラリは問題なくできる。**
5. **`ftruncate` / `nanosleep` が届かない。** これはリンク順の問題だった —
   **CMake は我々のアーカイブを IDF の全ライブラリの後ろ（1276 個中 1270 番目）に置く**ので、
   そこから外向きの参照は 1 パスのリンカでは解決できない。
   `REQUIRES` を足しても直らない。**呼び先の IDF アーカイブを絶対パスで
   自分のグループに入れる**のが解。`nanosleep` は IDF に無いので `main.c` で実装した。
6. **SPIFFS のファイル名長は既定 32 文字。** MIDP の skin
   （`/lib/datefield.image_icon_time.png` は 34 文字）が入らない。
   `CONFIG_SPIFFS_OBJ_NAME_LEN=64`。

## 未確認（実機が要る）

- **起動するか。** ここまでは「リンクが通った」だけ。
- 起動時間とヒープの実測。**PSRAM は内蔵 SRAM より遅いので、
  インタプリタの速度は Vita からの外挿では出ない。**
- SPIFFS 上での RMS の往復。
- 入力（今は何も繋がっていない）。

---

## ESP32-S3-Zero 対応（2026-08-27）

**実機未確認。ビルドが通り、4MB に収まるところまで。**

### 元の設定はこの基板と合っていなかった

このターゲットは **-N16R8 モジュール**（フラッシュ 16MB・オクタル PSRAM 8MB）向けに
書かれていました。ESP32-S3-Zero は **ESP32-S3FH4R2**（フラッシュ 4MB・**クアッド** PSRAM 2MB）で、
**どちらの差も「遅くなる」ではなく「起動しない」に出ます。**

| | 旧 | ESP32-S3-Zero |
|---|---|---|
| フラッシュ | 16MB | **4MB** |
| パーティション合計 | **10MB 超** | 4MB に収める必要 |
| PSRAM | Octal | **Quad** |
| VM プール | 3MB | **576KB** |

**オクタル設定でクアッド品を叩くと PSRAM は 0 バイトと報告されます。**
`app_main` はそれを検知して停止し、モジュール名を挙げるようにしてあります。

**プールを 3MB のままにしても、エラーにはなりません** ── javacall のアロケータは
要求を半分にしながら成功するまで再試行するので、**誰も選んでおらず誰も表示しない
サイズで VM が起動します。** 実測（16 本の MIDlet）では MIDP が要るのは
「Java ヒープ + 32KB」なので、512K + 64K は余裕のある値です。

### ピンアサイン

**GPIO1〜13 だけを使います。** この基板は GPIO を 2 つの群に出しており、
**2.54mm ヘッダ（配線できる）**と **2.00mm パッド（他基板へリフローする用）**があります。
GPIO14/15/16 は後者なので使いません。

GPIO3 は strapping ピン（JTAG 選択）なので、**キーには使いません** ──
リセット中に押されていると選択が変わります。残る 12 本がちょうど過不足なく埋まります。

**画面の高速 3 本は SPI2 の IO_MUX ピンに固定です。** ESP32-S3 は GPIO マトリクス経由でも
任意ピンに出せますが、**IO_MUX でないとクロックが 40MHz 程度で頭打ちになりスキューも乗ります。**
画面ではそれがそのままフレームレートです。

| 用途 | ピン | |
|---|---|---|
| LCD SCK | **GPIO12** | FSPICLK（IO_MUX） |
| LCD MOSI | **GPIO11** | FSPID（IO_MUX） |
| LCD CS | **GPIO10** | FSPICS0（IO_MUX） |
| LCD DC | GPIO9 | |
| LCD RST | GPIO8 | |
| LCD バックライト | GPIO7 | 初期化が終わるまで消しておくために GPIO を割いている |
| ↑ / ↓ | GPIO1 / GPIO2 | GND へ落とすスイッチ。内部プルアップ |
| ← / → / FIRE | GPIO4 / GPIO5 / GPIO6 | |
| （予約・未接続） | GPIO13 | FSPIQ = MISO。SD カード用 |
| （オンボード） | GPIO21 | WS2812 |

**ソフトキーは配線していません。** 現状使う MIDlet が無く、**最後の 2 本を
AMS のために使うとバックライト制御を落とすことになる**ためです。バックライトは毎回の起動で効きます。
2.00mm パッドが使えるなら、最初に足すのはソフトキーです。

**触ってはいけないピン**: GPIO0（BOOT）、GPIO3（JTAG 選択・strapping）、
GPIO19/20（USB）、GPIO26〜32（内蔵フラッシュ・PSRAM）、GPIO43/44（UART0）、
GPIO45（電圧選択）。GPIO33〜37 はそもそも外に出ていません。

### 焼きかた

```sh
esptool.py --chip esp32s3 write_flash 0x0 out/micromidp-esp32s3-zero-4MB.bin
```

**1 ファイル・1 アドレス**にまとめてあります（`scripts/make-esp32s3-image.py`）。
ESP-IDF の 4 分割で焼く場合は `idf.py -p /dev/ttyUSB0 flash monitor` でも構いません。

### 実測（ビルド成果物）

| | |
|---|---|
| アプリ | 1,556KB / 2,432KB のパーティション（**36% 空き**） |
| storage | 1,600KB（MIDP の lib/ 636KB ＋ StarRaid 8.5KB） |
| **フラッシュ合計** | **4,096KB ちょうど** |


---

## ESP32-S3-Nano（Waveshare、ESP32-S3R8）

**未検証（ビルドのみ、2026-08-29）。** 16MB フラッシュ / **8MB オクタル PSRAM** で、
**メモリは YD-ESP32-23 と同一**。電気的には **Arduino Nano ESP32 のクローン**で、
ヘッダのピン番号は Arduino 版と完全に一致します（回路図のネット名で確認済み）。

```sh
VKVM_BOARD=esp32s3-nano VKVM_BOOT_MODE=ams \
    scripts/build-phoneme-esp32s3.sh
python3 scripts/make-esp32s3-image.py targets/esp32s3/build out/micromidp-nano.bin
esptool.py --chip esp32s3 write_flash 0x0 out/micromidp-nano.bin
```

### BOOT ボタンが無い ── それでよく、ただし条件付き

**RESET ボタンしかありません。** USB は **ESP32-S3 のネイティブ USB 1 系統だけ**で、
回路図に**ブリッジ IC がありません**（`USB_D_P` / `USB_D_N` が ESD 保護を経て直結）。

**書き込みは内蔵 USB Serial/JTAG 経由で、ボタン操作は要りません。**
Espressif の文書がそのまま
"The USB Serial/JTAG Controller is able to put the ESP32-S3 into download mode
automatically" と書いています。**esptool にも特別なオプションは不要です。**

**問題は復旧経路のほうです。** 同じ文書が自動 download mode を壊す 4 つを挙げていて、
復旧手段は **「GPIO0 を GND に落として reset」** の 1 つだけ:

| 壊す操作 | この移植では |
|---|---|
| GPIO19/20（USB）を再設定する | **ヘッダに出ていないので割り当て不能** |
| deep sleep に入る | 入らない |
| light sleep に入る | 入らない |
| USB Serial/JTAG を無効化する | していない（コンソールは既定のまま） |

**そして GPIO0 はこの基板のどのヘッダにも出ていません。** RGB LED の緑チャンネルで、
**499R のパッドにしか触れません。** つまり 4 つとも「復旧する」ものではなく
**「起こさない」もの**です。**スリープと USB に触る変更は、
やり直すのに半田ごてが要ることと天秤にかけてください。**

なお**コンソールは何も設定していません。** ESP-IDF の既定で
USB Serial/JTAG が**セカンダリコンソール**になり、UART0 と両方に printf が出ます。
プライマリにする掃除は魅力的ですが、**ホストが読んでいないと printf がブロックしうる**ので
していません ── **書き込みも同じペリフェラル経由**である以上、
繋がっていてもいなくても同じ挙動のほうが価値があります。

### ピンアサイン

**表示がアナログ側、キーがデジタル側**です。シルクの見た目とは逆で、これが正解です。
**ピンを選べない 3 本（SPI2 の IO_MUX）がこの基板では A4 / A5 / A6 に出ている**ため。
ラベルに従うと表示の高速線が GPIO マトリクス経由になり、**クロックが 80MHz から
40MHz 付近に落ちます** ── 表示ではそれがフレームレートそのものです。

**JP1（アナログ側）= 表示 7 本**

| ラベル | GPIO | 用途 |
|---|---|---|
| A0 | 1 | LCD DC |
| A1 | 2 | LCD RST |
| A2 | 3 | **未使用**（JTAG select ストラップ） |
| A3 | 4 | LCD バックライト |
| **A4** | **11** | **LCD MOSI**（FSPID） |
| **A5** | **12** | **LCD SCK**（FSPICLK） |
| A6 | 13 | 予約: SD MISO（FSPIQ） |
| A7 | 14 | LCD CS |

**JP2（デジタル側）= キー**

| ラベル | GPIO | 用途 |
|---|---|---|
| D2〜D6 | 5 / 6 / 7 / 8 / 9 | ↑ / ↓ / ← / → / FIRE |
| D7 / D8 | 10 / 17 | ソフトキー 1 / 2 |
| D9〜D13 | 18 / 21 / 38 / 47 / 48 | **空き**（D13 はオンボードの SCK LED も駆動） |
| D0 / D1 | 44 / 43 | **空き**（UART0） |

**空きが 7 本**残ります。**A-01（音）の I2S 3 本はここに入ります** ──
表示やキーの隣にある必要がないので。

### CS を FSPICS0 に置いていない理由

FSPICS0 は GPIO10 で、**反対側のヘッダ（D7）**です。そこに置くと表示の線が 1 本だけ
基板を横断します。**そして横断する利益がありません** ── ESP-IDF の IO_MUX 判定
（`esp_driver_spi/src/gpspi/spi_common.c` の `check_iomux_pins_quad`）は
`sclk` / `mosi` / `miso` / `quadwp` / `quadhd` を見るだけで、**CS を見ません。**
CS はどちらにせよマトリクス経由で、しかもビットごとではなく転送ごとに 1 回動くだけです。

**ESP-IDF のソースで確認しました**（推測ではなく）。ここを間違えるとフレームレートが
半分になり、しかも理由を何も言いません。

### RGB LED は WS2812 ではありません

**wiki の資料一覧に WS2812B のデータシートが載っていますが、この基板のものではありません**
（ESP32-S3-Zero からの流用）。回路図の DL1 は **SMLP34RGB2W** で、
**499R の抵抗が 3 本（R10/R11/R12）**、GPIO46 / GPIO0 / GPIO45 の 3 本に繋がっています。
WS2812 はデータ線 1 本で電流制限抵抗を持ちません。**普通の RGB LED です。**

したがって `led.c`（RMT の WS2812）は当たらず、**現状は消灯**です。
PWM 3 本の小さなバックエンドを書けば**この基板では実際に光ります**
（YD-ESP32-23 と違って半田ジャンパが不要）。書いていないのは、
**3 本のうち 2 本が上記の GPIO0 / GPIO46 ストラップだから**でもあります。

## YD-ESP32-23（VCC-GND Studio、ESP32-S3-WROOM-1 N16R8）

**実機で動作確認済み（2026-08-27）** ── suite のインストール、ILI9341 への描画、
StarRaid が 176x220 で **21.5fps**。16MB フラッシュ / **8MB オクタル PSRAM**。DevKitC-1 クローンで、
USB が 2 系統（CH343P の USB-UART と、ESP32-S3 のネイティブ USB）。

```sh
VKVM_BOARD=yd-esp32-23 scripts/build-phoneme-esp32s3.sh
esptool.py --chip esp32s3 write_flash 0x0 out/micromidp-yd-esp32-23.bin
```

### ピンアサイン

**14 本すべてが J1 ヘッダ側にあります。** J1 は両端に 3V3 / 5V / GND も持っているので、
**液晶もキーパッドも 1 列だけで配線でき、基板をまたぎません。**

J1 の物理的な並び（上から）:

| ピン | 用途 |
|---|---|
| 3V3 / 3V3 / RST | （電源と基板のリセット） |
| **GPIO4** | キー ↑ |
| **GPIO5** | キー ↓ |
| **GPIO6** | キー ← |
| **GPIO7** | キー → |
| **GPIO15** | キー FIRE |
| **GPIO16** | ソフトキー 1 |
| **GPIO17** | ソフトキー 2 |
| **GPIO18** | LCD バックライト |
| **GPIO8** | LCD RST |
| GPIO3 | — strapping。未使用 |
| GPIO46 | — strapping。未使用 |
| GPIO9 | — 空き（FSPIHD。SD の CS 候補） |
| **GPIO10** | LCD CS |
| **GPIO11** | LCD MOSI |
| **GPIO12** | LCD SCK |
| GPIO13 | — 空き（FSPIQ＝MISO。SD 用に予約） |
| **GPIO14** | LCD DC |
| 5V / GND | （電源） |
| （オンボード GPIO48） | WS2812。**基板側のジャンパを半田で短絡しないと光りません（下記）** |

**キーが 7 本連続、液晶が下側にまとまり、未使用の strapping 2 本がちょうど境目**になります。
これは基板のヘッダ順の偶然で設計ではありませんが、崩さないほうが配線が楽です。

### ⚠ RGB LED は出荷状態では繋がっていません

**この基板の WS2812 は、GPIO48 との間にある未実装の 0603 パッドを半田で短絡するまで
配線されていません。** シルクの「RGB」の下に小さな隙間があり、それが開いたままです。

**ソフトを正しく書いても絶対に光りません。** オシロを当てると GPIO48 には
正しい 800kHz の信号が出ていて、その先が繋がっていないだけです。

対処は**2 つのパッドを半田でブリッジする**こと（10kΩ の抵抗でも可。値は関係なく、
ただの導通）。**データシートにもピンアウト図にも書かれていません。**
根拠は[ベンダ自身の issue](https://github.com/vcc-gnd/YD-ESP32-S3/issues/1) で、
3 人が同じ所で詰まっています。

**知ってしまえば利点もあります** ── 短絡していない基板では GPIO48 を自由に使えます。

**J3 側は丸ごと空いています**（GPIO1, 2, 38〜42, 21, 47 など）。
液晶やキーの隣にある必要がないものは、そちらへ。

**液晶の高速 3 本（SCK/MOSI/CS）は選べません** ── SPI2 の IO_MUX ピンです。
GPIO マトリクス経由でも任意ピンに出せますが、**IO_MUX でないとクロックが 40MHz 程度で
頭打ちになりスキューも乗ります。** 画面ではそれがそのままフレームレートです。

**触れないピン**: GPIO0（BOOT）、GPIO3 / GPIO45 / GPIO46（strapping）、
GPIO19/20（USB）、**GPIO35/36/37（オクタル PSRAM のデータ線。この基板では実際に塞がっています）**、
GPIO43/44（UART0）。

### S3-Zero との違いはピン数

Zero は配線できる GPIO が 15 本しかなく、**バックライト制御を残すためにソフトキーを諦めました。**
この基板は両側のヘッダが埋まっているので**全部載ります。**
**ソフトキー 2 本が配線してあるので、MIDP の AMS を試すのは配線ではなくソフトの問題**になります。

### メモリ

**ヒープとプールはボードごと**（`VKVM_HEAP_KB` / `VKVM_POOL_KB`）です。
2 枚の ESP32-S3 基板で PSRAM が 4 倍違うので、片方で快適な値がもう片方では大半を占めます。

| | ヒープ | プール | PSRAM |
|---|---|---|---|
| ESP32-S3-Zero | 512KB | 576KB | 2MB |
| **YD-ESP32-23** | **1MB** | **1088KB** | **8MB** |
| **ESP32-S3-Nano** | **1MB** | **1088KB** | **8MB** |

1MB は実測で最も重い MIDlet（384KB）を大きく上回ります。**これ以上増やす利点はありません** ──
phoneME はヒープを起動時に丸ごとコミットするので、使わない 1MB は常駐する 1MB です。

### フラッシュは 16MB のうち約 4MB だけ使っています

**残りは意図的に未割り当てです。** パーティションをフラッシュ全体に合わせると
**空の SPIFFS が 12MB でき、配布する結合イメージが 16MB になります**（中身は 1.6MB）。
storage 2MB は MIDP の skin 636KB と、手で入れる範囲の MIDlet には十分です。

### 起動モード（ビルド時に選択）

```sh
# 1 本だけ焼いて直接起動する（既定）
VKVM_BOARD=yd-esp32-23 VKVM_MIDLET=bench.jar scripts/build-phoneme-esp32s3.sh

# 全部インストールして AMS（アプリ一覧）を起動する
VKVM_BOARD=yd-esp32-23 VKVM_BOOT_MODE=ams scripts/build-phoneme-esp32s3.sh
```

| モード | 動作 |
|---|---|
| `midlet`（既定） | `VKVM_MIDLET` の 1 本を入れて直接起動。**メニュー無し、電源投入からアプリまで最短** |
| `ams` | `content/` の全 MIDlet を入れ、**MIDP 内蔵のアプリ管理画面**を起動。一覧・起動・情報・削除ができる |

**AMS にはソフトキーが要ります**（メニューがそこに乗る）。この基板は GPIO16/17 に
配線してあるので使えますが、**ソフトキーの無い基板は `midlet` のままにしてください。**
これは好みではなく配線の問題です。

**AMS 用に 2 つ余計に要るもの**があり、ビルドが自動で入れます:

- **`appdb/` のアイコン 12 個（25KB）** ── AMS はこれを suite ストアから読み、
  **無いと画面を持つ前の static 初期化子で NullPointerException を投げます。**
  症状はアイコンと無関係なクラスのスタックトレースです。
- **`lib/manager.jad`** ── `logo-displayed` を 1 にするためだけの 6 行。
  無いと AMS は起動時のスプラッシュを出し、**それを消すタイマが発火しないので先に進みません**
  （Vita で 26 秒待って確認済み）。

### 画面サイズ（ビルド時に選択）

```sh
VKVM_SCREEN=176x220 VKVM_BOOT_MODE=ams scripts/build-phoneme-esp32s3.sh
```

**既定は 240x320 です**（2026-09-23 に 176x220 から変更）。上は 176x220 を選ぶ例です。

**PSRAM がある基板ではフレームバッファは制約になりません**（150KB を 8MB から取るだけ）。
RP2350 のように内蔵 SRAM を VM と奪い合う関係ではないので、**選択の問題**です。

| | フレームバッファ | 性格 |
|---|---|---|
| **240x320**（既定） | 150KB | **ILI9341 の実解像度そのもの。** 余白なく画面いっぱいになる。画素は 2.5 倍 |
| **176x220** | 77KB | **当時の実機のサイズ。** MIDlet が座標直書きでもそこに収まる |

**画素が 2.5 倍になる分は SPI が払います。** 描画系のベンチ（CLR / IMG）は落ちますが、
**CPU 項目は変わらないはず**です ── そこがインタプリタ単体を見ている項目なので。

### 同梱される MIDlet

`content/*.java` は全部ビルドされ、`out/apps.txt` に一覧が書かれます。
**基板はそのファイルを読んでインストールします** ── ディレクトリ走査でも同じことができますが、
SPIFFS に実ディレクトリが無く、また**「何を積んだつもりか」が明示される**ほうが安全です。

| jar | 内容 |
|---|---|
| `bench.jar` | **6 項目のベンチマーク**（塗り / 矩形 / 線 / 画像 / 文字 / 純計算）を fps で報告。**全ターゲットで同じ計測器**なので横並びで比較できる |

ベンチは各行と最後のまとめに**解像度を必ず付けます:**

```
[BENCH] 240x320 CLR frames=93 ms=3011 fps=30.8
...
[BENCH] RESULT 240x320 CLR=30.8 RECT=28.1 LINE=12.4 IMG=19.7 TEXT=25.0 CPU=3.1
```

**`RESULT` の 1 行だけ貼れば比較できます。** 解像度の無い測定値は比較できません ──
CLR と IMG は面積に比例し、CPU は比例しないからです。
| `starraid.jar` | 動作確認用のゲーム |

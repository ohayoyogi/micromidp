# ESP32-S3 ターゲット

MIDP スタック一式を ESP32-S3（ESP-IDF v5.3）向けにビルドするためのターゲット構成、ビルド条件、各ボード定義の仕様をまとめています。

- 基板の配線・書き込み手順: [ESP32-S3-Nano のセットアップ](../../docs/SETUP-ESP32S3-NANO.md)
- 実機確認済みの範囲: [対応状況](../../docs/STATUS.md)
- 基板ごとの機能可否: [機能対応表](../../docs/FEATURES.md)

## 必要なもの

| 項目 | 内容 |
|---|---|
| ボード構成 | `esp32s3-nano` / `yd-esp32-23`（N16R8）は 16 MB フラッシュ・8 MB オクタル PSRAM。`esp32s3-zero` は 4 MB フラッシュ・2 MB クアッド PSRAM |
| ESP-IDF v5.3 | Docker イメージ `espressif/idf:release-v5.3` を使用 |

N8R2 など別 SKU を使う場合は、ボード定義と sdkconfig の PSRAM 設定を実機に合わせてください。

## ビルドと書き込み

```sh
scripts/build-phoneme-esp32s3.sh <board>  # javacall → pcsl → CLDC → MIDP → アプリ
cd targets/esp32s3 && idf.py -p /dev/ttyACM0 flash monitor
scripts/make-esp32s3-image.py            # 別マシンで書き込む場合（1 本の .bin に結合）
```

- **USB ポートが 2 つある基板（YD-ESP32-23 等）**: UART 側（`ESP-PROG` 付近）は `/dev/ttyUSB*`、ネイティブ USB 側は `/dev/ttyACM*` として認識されます。書き込みはどちらでも可能ですが、`printf` ログの出力は UART 側です。
- **別マシンでの書き込み**: `--pack` が生成する `out/esp32s3-flash.tar.gz` には 4 つの `.bin` と `flash.sh` が含まれ、書き込み側は `pip install esptool` のみで書き込めます（ESP-IDF やリポジトリは不要）。

```text
0x0      bootloader.bin
0x8000   partition-table.bin
0x10000  micromidp_esp32s3.bin
0x610000 storage.bin          ← lib/ と app.jar
```

### 起動時の出力とデバッグ出力

```text
[vkvm] phoneME on ESP32-S3
[vkvm] PSRAM 8386... free, internal 3...  free
[vkvm] spiffs .../4194304 bytes used
[vkvm] pool 3 MB, heap 1 MB
[vkvm] booted in ...ms; entering the slice loop
MARK-START
MARK-PAINT 128x128
--- frame 1  t=...ms  free=.../... ---
```

- `[vkvm] no PSRAM.` が出る場合は、選択したボード定義と sdkconfig の PSRAM 設定（Octal / Quad）を確認してください。
- `MARK-START` のあとに `MARK-PAINT` が出ない場合は描画処理で止まっています。フレーム番号と経過時間が進んでいれば静止画面でも正常動作です。
- MIDlet を差し替える場合は preverify 済みの JAR（`scripts/build-content.sh` で生成したもの）を使用します。未 preverify の JAR はインストール後に理由を出さず起動失敗します。
- 液晶なしのデバッグ構成では、UART へ 32×16 の ASCII 描画とフレーム数・経過時間を 0.5 秒ごとに出力します（SPI パネル接続時は `present_uart()` の代わりにパネル出力を使用）。

### 別のマシンからシリアルを読む・書き込む

ボード接続側で `socat`（閲覧のみ）または `ser2net`（RFC2217 で書き込みにも対応）を起動し、SSH ポートフォワード経由で接続できます。

```sh
# ボード接続側（閲覧のみ）
socat TCP-LISTEN:5555,reuseaddr,fork /dev/ttyUSB0,raw,echo=0,b115200

# ボード接続側（書き込み対応・RFC2217）
ser2net -d -C "5555:raw:0:/dev/ttyUSB0:115200 remctl"

# SSH リバースフォワード
ssh -R 5555:localhost:5555 <閲覧側ホスト>

# 閲覧側
python3 -m serial.tools.miniterm socket://127.0.0.1:5555 115200
# RFC2217 で書き込む場合
python3 -m esptool --port rfc2217://127.0.0.1:5555 --chip esp32s3 write_flash ...
```

接続前の出力は残らないため、接続後にリセットを押してください。生の TCP（`socket://`）では DTR/RTS を運べないため自動リセット書き込みはできません。

## ESP32-S3 固有のビルド条件

1. **`sys/statvfs.h` がない**: 空き容量は大きな固定値を返す実装（`dir.c`）で対応しています。
2. **`-mlongcalls` が必須**: 直接 call の到達範囲（1 MB）を超えるため、javacall・pcsl・CLDC のすべてに指定します（欠けると `dangerous relocation: call target out of range: memset` 等が発生）。
3. **`GlobalDefinitions_gcc.hpp` の分岐**: x86 フォールバック（`int $03`）を避けるため `__XTENSA__` 分岐を使用します。
4. **`-lpthread` がない**: 単体 `runMidlet` はリンクできませんが、`libjvm.a` 等のライブラリは正常にビルドできます。
5. **`ftruncate` / `nanosleep` の解決**: CMake のリンク順制約を回避するため必要な IDF アーカイブを同じリンクグループへ含め、IDF にない `nanosleep` は `main.c` で実装しています。
6. **SPIFFS ファイル名長**: MIDP スキン（`/lib/datefield.image_icon_time.png` 等、34 文字）を格納するため `CONFIG_SPIFFS_OBJ_NAME_LEN=64`（既定 32）に設定しています。

## 共通のビルドオプション

### メモリ設定（`VKVM_HEAP_KB` / `VKVM_POOL_KB`）

ボードごとの PSRAM 容量に応じてヒープとプールを設定しています。phoneME は起動時にヒープを一括確保するため、実測で最も重い MIDlet（384 KB）を大きく上回る 1 MB を上限目安としています。

| ボード | ヒープ | プール | PSRAM |
|---|---|---|---|
| `esp32s3-zero` | 512 KB | 576 KB | 2 MB（Quad） |
| `yd-esp32-23` | 1 MB | 1,088 KB | 8 MB（Octal） |
| `esp32s3-nano` | 1 MB | 1,088 KB | 8 MB（Octal） |

16 MB フラッシュ機でもパーティションは約 4 MB のみ使用しています（残りは未割り当て）。空の SPIFFS で結合イメージが肥大化するのを防ぐためで、`storage` 2 MB に MIDP スキン（約 636 KB）と MIDlet を収めています。

### 起動モード（`VKVM_BOOT_MODE`）

```sh
# 単体 MIDlet を直接起動（既定）
VKVM_BOARD=yd-esp32-23 VKVM_MIDLET=bench.jar scripts/build-phoneme-esp32s3.sh

# 全 MIDlet を入れて AMS（アプリ一覧）を起動
VKVM_BOARD=yd-esp32-23 VKVM_BOOT_MODE=ams scripts/build-phoneme-esp32s3.sh
```

| モード | 動作 |
|---|---|
| `midlet`（既定） | `VKVM_MIDLET` の 1 本を入れて直接起動。メニューなしで最短起動 |
| `ams` | `samples/` のビルド対象を入れ、MIDP のアプリ管理画面を起動（ソフトキー 2 個が必須） |

AMS モードでは、ビルドが `appdb/` のアイコン 12 個（25 KB、欠けると static 初期化で `NullPointerException`）と `lib/manager.jad`（`logo-displayed=1`、欠けるとスプラッシュ画面で停止）を自動配置します。

### 画面サイズ（`VKVM_SCREEN`）

```sh
VKVM_SCREEN=176x220 VKVM_BOOT_MODE=ams scripts/build-phoneme-esp32s3.sh
```

| サイズ | フレームバッファ | 特徴 |
|---|---|---|
| 240×320（既定） | 150 KB | ILI9341 の実解像度そのまま。画素数は 176×220 の約 2 倍 |
| 176×220 | 77 KB | 小さいキャンバス。固定座標の MIDlet が収まりやすい |

PSRAM 搭載機ではフレームバッファ容量は制約にならないため、用途と SPI 転送負荷（描画系ベンチ CLR / IMG）のバランスで選びます。

### 同梱 MIDlet とベンチマーク

`samples/BUILD` の対象をビルドして `out/apps.txt` に出力し、基板側はこの一覧ファイルを読んでインストールします（SPIFFS に実ディレクトリがないため一覧ファイルで明示）。

| JAR | 内容 |
|---|---|
| `bench.jar` | 6 項目ベンチマーク（塗り / 矩形 / 線 / 画像 / 文字 / 純計算）を解像度付きで計測 |
| `starraid.jar` | 動作確認用ゲーム |

```text
[BENCH] 240x320 CLR frames=93 ms=3011 fps=30.8
...
[BENCH] RESULT 240x320 CLR=30.8 RECT=28.1 LINE=12.4 IMG=19.7 TEXT=25.0 CPU=3.1
```

描画項目（CLR / IMG）は画面面積に比例するため、比較時は解像度を含む `RESULT` 行を用います。

## 基板別の仕様

### Waveshare ESP32-S3-Nano（ESP32-S3R8）

16 MB フラッシュ / 8 MB オクタル PSRAM。電気的には Arduino Nano ESP32 のクローンです。詳細な配線と手順は [SETUP-ESP32S3-NANO.md](../../docs/SETUP-ESP32S3-NANO.md) を参照してください。

```sh
VKVM_BOARD=esp32s3-nano VKVM_BOOT_MODE=ams scripts/build-phoneme-esp32s3.sh
python3 scripts/make-esp32s3-image.py targets/esp32s3/build out/micromidp-nano.bin
esptool.py --chip esp32s3 write_flash 0x0 out/micromidp-nano.bin
```

- **BOOT ボタンなし**: 内蔵 USB Serial/JTAG が自動でダウンロードモードに入りますが、GPIO0 がヘッダに出ていないため復旧手段がありません。USB（GPIO19/20）の再設定、スリープ、USB Serial/JTAG 無効化を避けています。コンソールも既定（UART0 ＋ セカンダリ USB Serial/JTAG）のままにし、ホスト未接続時の `printf` ブロックを防いでいます。
- **ピン構成の概要（`targets/esp32s3/boards/esp32s3-nano.h`）**:
  - JP1（アナログ側）: 液晶 6 本（A0=DC/GPIO1, A1=RST/GPIO2, A3=BL/GPIO4, A4=MOSI/GPIO11, A5=SCK/GPIO12, A7=CS/GPIO14）、A2（GPIO3）は JTAG ストラップのため未使用、A6（GPIO13）は SD MISO 予約。CS は ESP-IDF の IO_MUX 判定対象外のため基板横断を避けて A7 に配置しています。
  - JP2（デジタル側）: 7 キー（D2〜D6=方向・決定、D7〜D8=ソフトキー）、MCP23017 I²C（D9=SDA/GPIO18, D10=SCL/GPIO21）、MAX98357A I²S（D11=BCLK/GPIO38, D12=LRC/GPIO47, D13=DIN/GPIO48）。
- **RGB LED**: WS2812 ではなく 3 ピン駆動の通常 RGB LED（SMLP34RGB2W、GPIO46 / GPIO0 / GPIO45、499 Ω 抵抗付き）です。ボード定義では `VKVM_LED_RGB_GPIO`（active-low）で制御します。3 本ともストラッピングピンのため、リセット復帰に問題が出た場合は `VKVM_LED_KIND` を `VKVM_LED_NONE` にして切り分けます。

### YD-ESP32-23（VCC-GND Studio、ESP32-S3-WROOM-1 N16R8）

16 MB フラッシュ / 8 MB オクタル PSRAM の DevKitC-1 クローン（CH343P の USB-UART とネイティブ USB の 2 系統）。

```sh
VKVM_BOARD=yd-esp32-23 scripts/build-phoneme-esp32s3.sh
esptool.py --chip esp32s3 write_flash 0x0 out/micromidp-yd-esp32-23.bin
```

液晶と 7 キーの計 14 本をすべて J1 ヘッダ側にまとめています（J3 側は空き）。

| ピン | 用途 |
|---|---|
| GPIO4 / 5 / 6 / 7 / 15 | キー ↑ / ↓ / ← / → / FIRE |
| GPIO16 / 17 | ソフトキー 1 / 2 |
| GPIO18 / 8 | LCD BL / RST |
| GPIO3 / 46 | strapping（未使用） |
| GPIO9 / 13 | 空き（SD CS / MISO 予約） |
| GPIO10 / 11 / 12 / 14 | LCD CS / MOSI / SCK / DC |
| （オンボード GPIO48） | WS2812（出荷時は未接続。シルク「RGB」下の 0603 パッドをはんだ短絡すると点灯。[ベンダ issue](https://github.com/vcc-gnd/YD-ESP32-S3/issues/1)） |

使用できないピン: GPIO0（BOOT）、GPIO3 / 45 / 46（strapping）、GPIO19 / 20（USB）、GPIO35〜37（オクタル PSRAM データ線）、GPIO43 / 44（UART0）。

### ESP32-S3-Zero（4 MB フラッシュ / 2 MB クアッド PSRAM）

2.54 mm ヘッダに出ている GPIO1〜13 のみを使用する最小構成の定義です（2.00 mm パッドの GPIO14〜16 は現行定義では未使用）。拡張案と容量見積もりは [ESP32-S3-Zero 構成案](../../docs/ESP32S3-ZERO-PROPOSAL.md) を参照してください。

| 項目 | ESP32-S3-Nano | ESP32-S3-Zero |
|---|---|---|
| フラッシュ | 16 MB | 4 MB |
| PSRAM | Octal 8 MB | Quad 2 MB |
| VM ヒープ / プール | 1 MB / 1,088 KB | 512 KB / 576 KB |

| 用途 | ピン | 備考 |
|---|---|---|
| LCD SCK / MOSI / CS | GPIO12 / 11 / 10 | SPI2 IO_MUX |
| LCD DC / RST / BL | GPIO9 / 8 / 7 | |
| キー ↑ / ↓ / ← / → / FIRE | GPIO1 / 2 / 4 / 5 / 6 | 片側 GND、内部プルアップ |
| （予約・未接続） | GPIO13 | MISO（SD 用） |
| （オンボード） | GPIO21 | WS2812 |

現行定義ではソフトキーを割り当てていないため AMS には非対応です（GPIO3 は JTAG ストラップのため未使用）。オクタル設定でクアッド品を動かすと PSRAM が 0 バイトと報告されるため、`app_main` で検知して停止します。

書き込み:

```sh
esptool.py --chip esp32s3 write_flash 0x0 out/micromidp-esp32s3-zero-4MB.bin
```

## 参考：過去のビルドサイズ記録

以下は初期ビルド時点（2026-08-21 ほか）の参考値であり、現行コミットのフットプリントや実機動作を保証するものではありません。

- **初期ビルド（2026-08-21）**: アプリ本体 1,542,800 B（`.rodata` 982,480 B / `.text` 479,824 B）、内蔵 SRAM（DIRAM）130,223 / 341,760 B（38%、残り 211,537 B）、IRAM 16,383 / 16,384 B。Java ヒープは `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=16384` により PSRAM から確保。
- **ESP32-S3-Zero 初期ビルド（コミット未特定）**: アプリ 1,556 KB / 2,432 KB、storage 1,600 KB（`lib/` 636 KB ＋ StarRaid 8.5 KB）、合計 4,096 KB。

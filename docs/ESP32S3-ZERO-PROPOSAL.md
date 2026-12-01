# Waveshare ESP32-S3-Zero の構成案

Waveshare ESP32-S3-Zero（ESP32-S3FH4R2、4 MB Quad フラッシュ、2 MB Quad PSRAM）で microMIDP を使う構成案を比較した検討文書です。
現行のボード定義は変更せず、実機で確認する順序と、将来のキャリア基板で必要になる変更を切り分けて記録しています。

- 現在の対応範囲: [対応状況](STATUS.md)
- 現行のピン定義と書き込み手順: [ESP32-S3 ターゲット](../targets/esp32s3/README.md)
- 調査日・基準コミット: 2026-09-28、`origin/main` `59a1205c2`

## 現行構成を基準にする理由

現行の `esp32s3-zero` 定義は、2.54 mm ヘッダに出ている GPIO1〜13 の範囲で、液晶 6 本（SCK=12、MOSI=11、CS=10、DC=9、RST=8、BL=7）、MISO 予約 1 本（GPIO13）、ゲーム用 5 キー（UP=1、DOWN=2、LEFT=4、RIGHT=5、FIRE=6）を割り当てています。音声・SD・ソフトキーは定義していません（[Waveshare 回路図](https://files.waveshare.com/wiki/ESP32-S3-Zero/ESP32-S3-Zero-Sch.pdf) および [ボード資料](https://docs.waveshare.com/ESP32-S3-Zero) に基づく）。この構成を「5 キー単体（案 A）」として比較の基準にします。

GPIO14〜18・38〜42・45 は基板資料上で別のパッドやヘッダに現れますが、実配線しやすいかどうかは実物での確認が必要です。GPIO19 / 20（USB、復旧経路として維持）、GPIO43 / 44（UART）、GPIO26〜32（内蔵フラッシュ・PSRAM）、GPIO0・3・45・46（起動ストラップ。GPIO3 は JTAG 選択）はキャリア案でも候補から除外します。

## 構成案の比較

| 案 | 構成 | 必要な変更 | 位置づけ |
|---|---|---|---|
| A | 現行の 5 キー、単体 MIDlet、音声なし | なし | 最初に検証する基準構成（ソフトキーがないため AMS は対象外） |
| B | A にソフトキー 2 個を追加した 7 キー | 追加ピンを使うボード定義、配線、AMS 向け設定 | GPIO14 / 15 などの実配線を確認できる場合の次段階（現行プリセット外） |
| C | B に MAX98357A（3 線 I²S）と MCP23017（I²C）を加えたキャリア | `VKVM_HAS_AUDIO=1`、I²S 3 ピン、`VKVM_HAS_KEYPAD=1`、I²C ピンと `VKVM_KEYPAD_ADDR` を持つボード定義、音声確認 | 一般的な MIDP 利用に近い構成（パッド配線と信号品質を確認できるキャリアが前提） |
| D | MCP23017 だけでキーを増設し、既存 LCD 配線を維持 | 入力割り当て決定後、必要なら対応表と AMS の入力判定を変更 | 既存の 12 キー対応表は数字・`*`・`#` 専用のため方向キー・ソフトキーには流用不可。C とは独立した将来案 |
| E | N8R8 など別 SKU を使う | SKU 別のフラッシュ・PSRAM・ピン・書き込み条件の調査と別定義 | Zero（FH4R2）用プリセットとは互換とみなさず別ハードウェアとして扱う |

- **B の代替案（ヘッダのみで 7 キー化）**: キャリア配線で GPIO14 / 15 を SOFT1 / SOFT2 にする案に加え、GPIO7（バックライト制御）を SOFT1、GPIO13（MISO 予約）を SOFT2 に置き換える方法もあります。この場合、液晶側の常時点灯と SD 接続断念が前提となり、新ボード定義から `VKVM_PIN_LCD_BL` と `VKVM_PIN_SPI_MISO` を除きます（`targets/common/keys_gpio.c` のソフトキー定義ガードを満たす必要あり）。
- **パッド引き回しの注意**: B / C で使う GPIO14〜18・38 / 39 は公式ピン資料と実物リビジョンで安全に引き出せるかを確認してから採用します。GPIO39 を I²C に使う案は、既定の USB Serial/JTAG デバッグを維持する前提です。

## 推奨する配線案

最初に A で表示・5 キー・保存・復旧経路を確認し、7 キーが必要な場合は現行 LCD 配線を変えずに GPIO14 / 15 を SOFT1 / SOFT2 へ割り当てる B を試します。

C（キャリア拡張）の配線候補は次のとおりです（将来のボード定義候補であり、現行定義では選択できません）。

| 用途 | 候補 GPIO | 備考 |
|---|---:|---|
| LCD SCK / MOSI / CS / DC / RST / BL | 12 / 11 / 10 / 9 / 8 / 7 | A・B と同じ |
| UP / DOWN / LEFT / RIGHT / FIRE | 1 / 2 / 4 / 5 / 6 | A・B と同じ |
| SOFT1 / SOFT2 | 14 / 15 | 2.00 mm パッドまたはキャリア側の配線確認が必要 |
| I²S BCLK / LRCLK / DIN | 16 / 17 / 18 | MAX98357A の電源・GND・ゲイン設定も別途確認 |
| I²C SDA / SCL | 38 / 39 | MCP23017 のアドレス・プルアップ・電圧を確認 |
| MCP23017 の数字キー | GPIO38 / 39 経由 | 既存ドライバの数字・`*`・`#` 対応を利用可能 |

MCP23017 は 16 入力のため、5 キー＋ソフトキー 2 個＋数字 12 キー（計 19 入力）を単一チップには収められません。方向キーとソフトキーを ESP32-S3 の GPIO に残し、数字キーのみを MCP23017 へ置く構成なら入力数は収まります（全ボタンを MCP23017 へ移す場合は入力マップと AMS ガード条件の変更が必要）。

## フラッシュとメモリの見積もり

- **フラッシュ（4 MiB）**: `factory` がオフセット `0x10000`・サイズ `0x260000`（2,432 KiB）、`storage` がオフセット `0x270000`・サイズ `0x190000`（1,600 KiB）で OTA スロットは定義していません。過去ビルドの記録（アプリ 1.5 MiB、`lib/` 約 636 KiB）は現行サイズを保証するものではありません。
- **SPIFFS の実効容量**: Espressif の [SPIFFS 仕様](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32s3/api-reference/storage/spiffs.html) にある「おおむね 75%」の目安を適用すると、1,600 KiB に対して約 1,200 KiB が計画目安です（メタデータ・JAR・`lib/`・AMS DB・アイコン・RMS・差し替え一時ファイルを含む）。
- **PSRAM（2 MiB）と内部 DMA メモリ**: 現行定義の VM ヒープは 512 KiB、プールは 576 KiB です（プールはヒープを含むため合算しません）。液晶転送バッファは内部 DMA 対応メモリから確保するため、C で音声を追加する場合は内部 DMA メモリ・VM・表示転送の同時使用量を実機測定するまで 240×320＋音声の同時成立は保証しません。

## 検証を進める順序

1. **A のビルド確認**: 指定環境（ESP-IDF v5.3、JDK 8、ホスト生成器）で現行の `esp32s3-zero` をビルドし、ビルド成功のみを他の確認と分けて記録します。
2. **A の実機確認**: USB / UART ログ、パネル型と解像度、5 キー、RMS 保存、リセット後の再起動を個別に確認します（実機確認前に `STATUS.md` を更新しません）。
3. **B の電気確認**: GPIO14 / 15 の引き出し可否、起動レベル、USB 復旧経路の維持を確認したうえでボード定義と AMS 設定を追加します。
4. **C の周辺回路確認**: I²S 3 線、MCP23017 I²C、電源、プルアップ、スピーカー出力を個別に確認し、音声・AMS・数字キー同時有効時のフラッシュ・内部 DMA メモリ・PSRAM・RMS の余裕を測定します。
5. **D のソフトウェア変更**: D を選ぶ場合は、MCP23017 入力の方向・決定・ソフトキー割り当てと AMS 条件を変更します。

### 画面・USB 復旧・ビルド時の前提

- **画面サイズ**: 基準は ILI9341 240×320（`VKVM_SCREEN=240x320`、フレームバッファ約 150 KiB）。小型化候補として ST7789 240×240（約 113 KiB）や ST7735S 128×160（約 40 KiB）がありますが、オフセット・SPI 周波数・fps は実物確認が必要です。
- **USB 復旧経路**: GPIO19 / 20（ネイティブ USB）と GPIO43 / 44（UART）は別用途に割り当てません。復旧時は基板上の BOOT を押しながら RESET を押して離し、その後 BOOT を離します（[ESP-IDF USB Serial/JTAG 仕様](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32s3/api-guides/usb-serial-jtag-console.html)）。
- **現行プリセットのビルドコマンド**:

```sh
JDK8=/path/to/jdk8 VKVM_BOARD=esp32s3-zero \
  scripts/build-phoneme-esp32s3.sh
```

このコマンドはファームウェアのビルドのみを行い、実機動作は検証しません。ESP32-S3 向けの MIDP ネットワーク層は現在スタブであり、SD ドライバも未実装です。日本語フォントも 4 MiB フラッシュの空き容量を確認するまで対応を保証しません。

実機検証では、目的別の診断サンプル（Size、Text、RMS、`audiotest`、`PlanetJump`）を使い分け、対象コミット・ESP-IDF・JAR・画面型・`VKVM_SCREEN`・音声設定・メモリ設定を揃えて記録します。

## 参照資料と未確認事項

- [Waveshare ESP32-S3-Zero](https://docs.waveshare.com/ESP32-S3-Zero): SKU、電源、USB、引き出しピンの一次資料
- [ESP32-S3 datasheet](https://documentation.espressif.com/esp32_s3_datasheet_en.pdf): FH4R2 のフラッシュと PSRAM の型式
- [ESP-IDF v5.3 SPI master](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32s3/api-reference/peripherals/spi_master.html): SPI 周波数と GPIO マトリクスの条件
- [ESP-IDF v5.3 external RAM](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32s3/api-guides/external-ram.html): 内部メモリと PSRAM の割り当て条件
- [ESP-IDF v5.3 SPIFFS](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32s3/api-reference/storage/spiffs.html): 容量とガベージコレクションの制約

物理ボードのリビジョン、パネル型、現行コミットのファームウェアサイズ、PSRAM・内部 DMA メモリの高水位、音声と RMS の同時動作、GPIO14〜18 / 38 / 39 の配線性はいずれも未確認です。したがってこの文書は案 B〜E を対応済み構成とは宣言せず、検証順序と追加実装の境界を示すものです。

# 配布構成（初回リリース）

初回リリースで配る構成と、それぞれで確認すること、既知の制限をまとめた表です。
範囲の決定は [#63](https://github.com/ohayoyogi/micromidp/issues/63) で行い、変更するときはこの文書を更新します。
実機で何が動いたかは [STATUS.md](STATUS.md) が正です。この文書は、そのうちどれを配布物として保証するかを決めます。

## 方針

| 位置づけ | 構成 | 選んだ理由 |
|---|---|---|
| **最小構成** | Raspberry Pi Pico 2 | 入手しやすい。まず最低限動くものを試したい人向け |
| **最大構成** | Waveshare ESP32-S3-Nano | PSRAM 付きの RP2350 は入手しにくい。ESP32-S3-Nano はピンに余裕があり、画面・AMS・音声・12 キーをまとめて試しやすい |
| PC | Windows x86 単体版 | 部品を買わずに試せる（[#65](https://github.com/ohayoyogi/micromidp/issues/65)、[#20](https://github.com/ohayoyogi/micromidp/issues/20)） |

## 配布構成

| | **pico2**（最小） | **esp32s3-nano**（最大） | **windows-x86** |
|---|---|---|---|
| ボード | Raspberry Pi Pico 2（RP2350A、フラッシュ 4MB、PSRAM 無し） | Waveshare ESP32-S3-Nano（フラッシュ 16MB、PSRAM 8MB） | Windows 10 / 11 |
| 液晶 | **未決**（下記「Pico 2 の液晶」）。候補は ILI9341 240×320 | ILI9341 240×320 | ─ |
| キャンバス | 176×220（240×320 のパネルでは一部を使う） | **240×320** | 240×320（F3 で 320×240） |
| 入力 | タクトスイッチ 7 個 | タクトスイッチ 7 個＋MCP23017 の 12 キー | キーボード |
| 音声 | なし | **あり**（MAX98357A） | なし |
| 起動 | PlanetJump を直接起動 | **AMS**（アプリの一覧から選ぶ） | `micromidp.cmd` から起動（`-int`） |
| 同梱 MIDlet | PlanetJump | **未決**（下記） | PlanetJump、Hello、Text、Size、RMS |
| 配布物 | `micromidp-<version>-pico2.zip`（uf2） | **未作成**（[#65](https://github.com/ohayoyogi/micromidp/issues/65) の残り） | `micromidp-<version>-windows-x86.zip` |
| 作りかた | [RELEASE.md](RELEASE.md) | ─ | [RELEASE.md](RELEASE.md) |

ヒープやプールなどの値は、構成ごとの定義が正です（pico2 は `scripts/package-release.sh`、
esp32s3-nano は `targets/esp32s3/boards/esp32s3-nano.h`）。ここには書き写しません。

## 必須の検証（[#67](https://github.com/ohayoyogi/micromidp/issues/67)）

配布するそのファイルで確認します。項目ごとに別々に判定します。

| 項目 | pico2 | esp32s3-nano | windows-x86 |
|---|---|---|---|
| 書き込み・展開してから起動するまで | 必須 | 必須 | 必須（CI で自動確認済み。実環境でも確認） |
| 描画 | 必須 | 必須（240×320） | 必須 |
| 7 キーの入力 | 必須 | 必須 | 必須（矢印・Enter・F1/F2） |
| 12 キーの入力 | ─ | **必須。この基板では一度も配線して確認していない**（[FEATURES.md](FEATURES.md) では ✕） | 数字キー |
| 音声 | ─ | 必須（AMS・240×320 と同時に有効な状態で） | ─ |
| AMS の一覧・起動・終了 | ─ | 必須 | ─ |
| 保存（RMS）が再起動後も残る | 必須 | 必須 | 必須 |
| 一定時間の連続プレイと、起動・終了の繰り返し | 必須 | 必須 | 必須 |
| ランタイムの無い PC で案内が出る | ─ | ─ | 必須 |

## 既知の制限

| 構成 | 制限 | 関連 |
|---|---|---|
| 全体 | MIDP 2.0 のサブセット。ネットワーク（Linux の HTTP 以外）、JIT、KDDI / DoJa、日本語の追加フォントは含まない | [#37](https://github.com/ohayoyogi/micromidp/issues/37) |
| pico2 | 音声なし。PSRAM が無いため、ヒープの大きいアプリは動かない | [MEMORY.md](MEMORY.md) |
| pico2 | 書き込むたびにセーブデータも消える | [SETUP-PICO2.md](SETUP-PICO2.md) |
| esp32s3-nano | BOOT ボタンが無く、壊し方によっては復旧にはんだ付けが要る | [SETUP-ESP32S3-NANO.md](SETUP-ESP32S3-NANO.md) |
| windows-x86 | インタプリタで動く（既定の VM は異常終了することがある） | [#99](https://github.com/ohayoyogi/micromidp/issues/99) |
| windows-x86 | Visual C++ 再頒布可能パッケージ（x86）が必要。GPLv2 の都合で同梱しない | [RELEASE.md](RELEASE.md) |
| windows-x86 | 文字は Windows のフォント。マイコン版と見た目が違う | [DESKTOP.md](DESKTOP.md) |

## 初回リリースに含めない構成

| 構成 | 扱い | 理由 |
|---|---|---|
| Spotpear RP2350B-MINI-A | 後続 | 実機確認済みだが、PSRAM 付き RP2350 は入手しにくい |
| Waveshare RP2350-USB-A | 後続 | フラッシュ 2MB で AMS 不可 |
| YD-ESP32-23 | 後続 | 実機確認済み。最大構成は ESP32-S3-Nano に一本化 |
| Pico Plus 2、ESP32-S3-Zero | 後続 | 実機未確認 |
| Pico 2 の音声あり・AMS | 後続 | [#50](https://github.com/ohayoyogi/micromidp/issues/50)（underrun）、[#51](https://github.com/ohayoyogi/micromidp/issues/51) / [#52](https://github.com/ohayoyogi/micromidp/issues/52)（AMS）が未解決 |
| PS Vita / libretro | **未決** | Vita は 2026-08-21 以降、実機で確認していない |
| Linux SBC | **未決** | [#62](https://github.com/ohayoyogi/micromidp/issues/62) |

## 未決事項

- **Pico 2 の液晶**: 入手しやすさで決める。
- **esp32s3-nano の同梱 MIDlet**: 現在のコンテンツの既定（`content/EXCLUDE` で除外されないもの）は、Bench・Heap・StarRaid・ManyBalls・PlanetJump。Bench と Heap は開発用なので、配布には PlanetJump・StarRaid・ManyBalls と、診断用の Text・Size・RMS・AudioTest を入れる案。
- **PS Vita、Linux SBC の扱い**
- **版の名前と位置づけ**（[#69](https://github.com/ohayoyogi/micromidp/issues/69)）

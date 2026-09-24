# 配布構成（初回リリース）

初回リリースで配る構成と、それぞれで確認すること、既知の制限をまとめた表です。
範囲の決定は [#63](https://github.com/ohayoyogi/micromidp/issues/63) で行い、変更するときはこの文書を更新します。
実機で何が動いたかは [STATUS.md](STATUS.md) が正です。この文書は、そのうちどれを配布物として保証するかを決めます。

## 方針

| 位置づけ | 構成 | 選んだ理由 |
|---|---|---|
| **最小構成** | Raspberry Pi Pico 2 | 入手しやすい。まず最低限動くものを試したい人向け |
| **最大構成** | Waveshare ESP32-S3-Nano | PSRAM 付きの RP2350 は入手しにくい。ESP32-S3-Nano はピンに余裕があり、画面・AMS・音声・12 キーをまとめて試しやすい |
| **Linux SBC** | Raspberry Pi 4（32bit Raspberry Pi OS、32bit RetroArch） | 手持ちの SBC・HDMI 画面・USB 入力で試せる。基準は Pi 4（[#62](https://github.com/ohayoyogi/micromidp/issues/62)） |
| 補助 | Windows x86 単体版 | **主たる成果物ではない。** 部品を買う前に中身を見るための手段で、フロントエンドは上流 phoneME のエミュレータ（[#65](https://github.com/ohayoyogi/micromidp/issues/65)、[#20](https://github.com/ohayoyogi/micromidp/issues/20)） |

## 配布構成

| | **pico2**（最小） | **esp32s3-nano**（最大） | **linux-sbc**（Pi 4） | windows-x86（補助） |
|---|---|---|---|---|
| ボード | Raspberry Pi Pico 2（RP2350A、フラッシュ 4MB、PSRAM 無し） | Waveshare ESP32-S3-Nano（フラッシュ 16MB、PSRAM 8MB） | Raspberry Pi 4、32bit Raspberry Pi OS | Windows 10 / 11 |
| 液晶・画面 | **ILI9341** 240×320（例: 秋月電子 MSP2807）。ST7735S・ST7789V はオプション（下記） | ILI9341 240×320 | HDMI（RetroArch） | ウィンドウ |
| キャンバス | 176×220（パネルの一部を使う） | **240×320**（ESP32-S3 の既定、PR [#102](https://github.com/ohayoyogi/micromidp/pull/102)） | 176×210（コアオプションで 240×320 などに変更できる） | 240×320（F3 で 320×240） |
| 入力 | タクトスイッチ 7 個 | タクトスイッチ 7 個＋MCP23017 の 12 キー | USB ゲームパッド / キーボード（RetroArch） | キーボード |
| 音声 | なし | **あり**（MAX98357A） | あり（RetroArch 経由、未確認） | なし |
| 起動 | PlanetJump を直接起動 | **AMS**（アプリの一覧から選ぶ） | RetroArch で jar を読み込む。省略すると AMS | `micromidp.cmd` から起動（`-int`） |
| 同梱 MIDlet | PlanetJump | PlanetJump、StarRaid、ManyBalls、診断用の Text・Size・RMS・AudioTest | PlanetJump、StarRaid、ManyBalls、診断用の Text・Size・RMS・AudioTest、Bench | PlanetJump、Hello、Text、Size、RMS |
| 配布物 | `micromidp-<version>-pico2.zip`（uf2） | **バイナリは配布しない。ソースからビルド**（下記）。CI は検証用にビルドして照合する | `micromidp-<version>-linux-sbc.tar.gz`（コア `.so`、system データ、`run.sh`） | `micromidp-<version>-windows-x86.zip` |
| 作りかた | [RELEASE.md](RELEASE.md) | [SETUP-ESP32S3-NANO.md](SETUP-ESP32S3-NANO.md)（検証用パッケージは [RELEASE.md](RELEASE.md)） | [RELEASE.md](RELEASE.md)、[#62](https://github.com/ohayoyogi/micromidp/issues/62) | [RELEASE.md](RELEASE.md) |

ヒープやプールなどの値は、構成ごとの定義が正です（pico2 は `scripts/package-release.sh`、
esp32s3-nano は `targets/esp32s3/boards/esp32s3-nano.h`）。ここには書き写しません。

## 必須の検証（[#67](https://github.com/ohayoyogi/micromidp/issues/67)）

配布するそのファイルで確認します。項目ごとに別々に判定します。

| 項目 | pico2 | esp32s3-nano | linux-sbc | windows-x86 |
|---|---|---|---|---|
| 書き込み・展開してから起動するまで | 必須 | 必須 | 必須 | 必須（CI で自動確認済み。実環境でも確認） |
| 描画 | 必須 | 必須（240×320） | 必須（HDMI） | 必須 |
| 7 キー相当の入力 | 必須 | 必須 | 必須（ゲームパッド・キーボード） | 必須（矢印・Enter・F1/F2） |
| 12 キーの入力 | ─ | **必須。この基板では一度も配線して確認していない**（[FEATURES.md](FEATURES.md) では ✕） | 数字キーの割り当て | 数字キー |
| 音声 | ─ | 必須（AMS・240×320 と同時に有効な状態で） | 必須 | ─ |
| AMS の一覧・起動・終了 | ─ | 必須 | 対象なら必須 | ─ |
| 保存（RMS）が再起動後も残る | 必須 | 必須 | 必須 | 必須 |
| 一定時間の連続プレイと、起動・終了の繰り返し | 必須 | 必須 | 必須 | 必須 |
| ランタイムの無い PC で案内が出る | ─ | ─ | ─ | 必須 |

## 既知の制限

| 構成 | 制限 | 関連 |
|---|---|---|
| 全体 | MIDP 2.0 のサブセット。ネットワーク（Linux の HTTP 以外）、JIT、KDDI / DoJa、日本語の追加フォントは含まない | [#37](https://github.com/ohayoyogi/micromidp/issues/37) |
| pico2 | 音声なし。PSRAM が無いため、ヒープの大きいアプリは動かない | [MEMORY.md](MEMORY.md) |
| pico2 | 書き込むたびにセーブデータも消える | [SETUP-PICO2.md](SETUP-PICO2.md) |
| esp32s3-nano | **ビルド済みのバイナリを配布しない。** ファームウェアに ESP-IDF（Apache License 2.0）がリンクされ、GPLv2 と両立しないため。利用者がソースからビルドする（Docker で ESP-IDF を使う） | [RELEASE.md](RELEASE.md) |
| esp32s3-nano | BOOT ボタンが無く、壊し方によっては復旧にはんだ付けが要る | [SETUP-ESP32S3-NANO.md](SETUP-ESP32S3-NANO.md) |
| linux-sbc | VM が 32bit なので、RetroArch も 32bit が必要（64bit の RetroArch には読み込めない） | [#62](https://github.com/ohayoyogi/micromidp/issues/62)、[#20](https://github.com/ohayoyogi/micromidp/issues/20) |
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
| PS Vita | 含めない | 2026-08-21 以降、実機で確認していない |
| Pi 2・Tinker Board（初代） | 後続 | Pi 4 の手順を横展開する（[#62](https://github.com/ohayoyogi/micromidp/issues/62) P2） |
| 初代 Pi・Pi Zero（ARMv6） | 後続 | ビルドは PR [#93](https://github.com/ohayoyogi/micromidp/pull/93)。実機は未確認（#62 P3） |

## Pico 2 の液晶

**既定は ILI9341 の 240×320 モジュール**です。国内の大手店で在庫があり
（秋月電子 MSP2807、2026-09-23 時点）、最大構成の ESP32-S3-Nano と同じ液晶を使い回せます。
キャンバスは 176×220 のまま、パネルの一部に表示します。
過去の実機確認に使った ILI9341 モジュールの型番は記録が無いため、MSP2807 での確認は #67 で行います。

**代替として ST7735S（1.8 インチ 128×160）も使えます**が、既定にはしません。

- キャンバスを `VKVM_SCREEN=128x160` に変える必要があり、176×220 前提で座標を直書きした MIDlet は画面からはみ出す
- 液晶の表示位置のずれ（オフセット）と色順がモジュールごとに違い、ビルド時の調整が要ることがある（[SETUP.md](SETUP.md)）
- この組み合わせは [STATUS.md](STATUS.md) に実機確認の記録が無い

一方で、小さいキャンバスはヒープの消費が減る利点があります（[MEMORY.md](MEMORY.md) の 128×160 の実測）。

**ST7789V（2.0 インチ IPS 240×320）もオプションとして使えます**が、配布物には含めません。
使う場合は、ソースから `VKVM_PANEL=ST7789` でビルドします（7 ピン品は `VKVM_BL_LEVEL=-1` も付ける。[SETUP-PICO2.md](SETUP-PICO2.md)）。

- 初期化とバックライトの扱いが違うので、ILI9341 用の uf2 はそのまま使えない
- 同じチップで 240×320・240×240・170×320 の品が売られている
- この組み合わせは [STATUS.md](STATUS.md) に実機確認の記録が無い

## 未決事項

- **版の名前と位置づけ**（[#69](https://github.com/ohayoyogi/micromidp/issues/69)）

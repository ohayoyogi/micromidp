# 配布構成

公開前の配布候補と、各構成の検証項目・既知の制限をまとめた文書です。
現在はリリース未公開のため、利用者はソースからビルドします。
配布対象を変更するときは、この文書と各パッケージの README 雛形をあわせて更新します。

実機で何が動作したかの確認記録は [STATUS.md](STATUS.md) が基準です。この文書では、そのうちどれを配布パッケージとして提供するかを定義します。

## 選定方針

| 位置づけ | 構成 | 選んだ理由 |
|---|---|---|
| 最小構成 | Raspberry Pi Pico 2 | 入手しやすく、最低限動く構成を試したい人向け |
| 最大構成 | Waveshare ESP32-S3-Nano | PSRAM 付きの RP2350 は入手しにくい。ESP32-S3-Nano はピンに余裕があり、画面・AMS・音声・12 キーをまとめて試しやすい |
| Linux SBC | Raspberry Pi 4（32-bit Raspberry Pi OS、32-bit RetroArch） | 手持ちの SBC・HDMI 画面・USB 入力で試すための構成 |
| 補助 | Windows x86 単体版 | 部品を買う前に動作範囲を確認するための構成 |

## 構成一覧

| 項目 | pico2（最小） | esp32s3-nano（最大） | linux-sbc（Pi 4） | windows-x86（補助） |
|---|---|---|---|---|
| ボード / OS | Raspberry Pi Pico 2（RP2350A、フラッシュ 4 MB、PSRAM なし） | Waveshare ESP32-S3-Nano（フラッシュ 16 MB、PSRAM 8 MB） | Raspberry Pi 4、32-bit Raspberry Pi OS | Windows 10 / 11 |
| 液晶・画面 | ILI9341 240×320（例: 秋月電子 MSP2807）。ST7735S・ST7789V はオプション（下記） | ILI9341 240×320 | HDMI（RetroArch） | ウィンドウ |
| キャンバス | 176×220（パネルの一部を使用） | 240×320（ESP32-S3 の既定） | 176×210（コアオプションで 240×320 等に変更可） | 240×320（F3 で 320×240） |
| 入力 | タクトスイッチ 7 個 | タクトスイッチ 7 個 ＋ MCP23017 の 12 キー | USB ゲームパッド / キーボード（RetroArch） | キーボード |
| 音声 | なし | あり（MAX98357A） | あり（RetroArch 経由、実機未確認） | なし |
| 起動方法 | PlanetJump を直接起動 | AMS（アプリ一覧から選択） | RetroArch で JAR を読み込む（省略時は AMS） | `micromidp.cmd` から起動（`-int`） |
| 同梱 MIDlet | PlanetJump | PlanetJump、StarRaid、ManyBalls、診断用（Text・Size・RMS・AudioTest） | PlanetJump、StarRaid、ManyBalls、診断用（Text・Size・RMS・AudioTest）、Bench | PlanetJump、Hello、Text、Size、RMS |
| 配布物 | `micromidp-<version>-pico2.zip`（UF2） | バイナリは配布せずソースからビルド（下記）。CI は検証用にビルドして照合 | `micromidp-<version>-linux-sbc.tar.gz`（コア `.so`、system データ、`run.sh`） | `micromidp-<version>-windows-x86.zip` |
| 作り方 | [RELEASE.md](RELEASE.md) | [SETUP-ESP32S3-NANO.md](SETUP-ESP32S3-NANO.md)（検証用パッケージは [RELEASE.md](RELEASE.md)） | [RELEASE.md](RELEASE.md) | [RELEASE.md](RELEASE.md) |

各構成のヒープやプールなどの詳細値は、それぞれの定義ファイル（pico2 は `scripts/package-release.sh`、esp32s3-nano は `targets/esp32s3/boards/esp32s3-nano.h`）を参照してください。

## 必須の検証項目

配布物そのものを使って、項目ごとに個別に判定します。

| 項目 | pico2 | esp32s3-nano | linux-sbc | windows-x86 |
|---|---|---|---|---|
| 書き込み・展開してから起動するまで | 必須 | 必須 | 必須 | 必須（CI で自動確認済み。実環境でも確認） |
| 描画 | 必須 | 必須（240×320） | 必須（HDMI） | 必須 |
| 7 キー相当の入力 | 必須 | 必須 | 必須（ゲームパッド・キーボード） | 必須（矢印・Enter・F1 / F2） |
| 12 キーの入力 | ─ | 必須（実機での配線・動作は未確認。ピン割り当て上は成立、[FEATURES.md](FEATURES.md) を参照） | 数字キーの割り当て | 数字キー |
| 音声 | ─ | 必須（AMS・240×320 と同時に有効な状態で） | 必須 | ─ |
| AMS の一覧・起動・終了 | ─ | 必須 | 対象なら必須 | ─ |
| 保存（RMS）が再起動後も残ること | 必須 | 必須 | 必須 | 必須 |
| 一定時間の連続プレイと起動・終了の繰り返し | 必須 | 必須 | 必須 | 必須 |
| ランタイムのない PC で案内が出ること | ─ | ─ | ─ | 必須 |

## 既知の制限

| 構成 | 制限 | 関連 |
|---|---|---|
| 全体 | MIDP 2.0 のサブセット。JIT は使わない（Windows 版の VM は動的コンパイラを含むが、起動スクリプトが `-int` を指定する。[JIT.md](JIT.md)）。KDDI の機能（KDDIP）と日本語フォントは、ソースからのビルドで有効にできる。配布から外す方針ではないが、現在の配布パッケージのビルド設定では有効にしておらず、入っていない（[プロファイル](../profiles/README.md)、[フォント](FONT.md)）。DoJa は未対応。通信は Linux HTTP を検証済み、Windows は実装あり・未検証、RP2350・ESP32-S3・PS Vita はスタブ | [STATUS.md](STATUS.md) |
| pico2 | 音声なし。PSRAM がないため、ヒープの大きいアプリは動かない | [MEMORY.md](MEMORY.md) |
| pico2 | 書き込むたびにセーブデータも初期化される | [SETUP-PICO2.md](SETUP-PICO2.md) |
| esp32s3-nano | バイナリは再配布しない。GPLv2 と ESP-IDF の Apache License 2.0 が非互換のため。ソースから Docker でビルドし、成果物は `out/verify/` に出力する | [RELEASE.md](RELEASE.md) |
| esp32s3-nano | BOOT ボタンがなく、復旧が必要になった場合ははんだ付けが必要になることがある | [SETUP-ESP32S3-NANO.md](SETUP-ESP32S3-NANO.md) |
| linux-sbc | VM が 32-bit のため、RetroArch も 32-bit 版が必要（64-bit 版では読み込めない） | [LINUX-SBC.md](LINUX-SBC.md) |
| windows-x86 | インタプリタ（`-int`）で動作する（既定の VM は異常終了することがある） | [RELEASE.md](RELEASE.md) |
| windows-x86 | Visual C++ 再頒布可能パッケージ（x86）が必要。GPLv2 の都合により同梱しない | [RELEASE.md](RELEASE.md) |
| windows-x86 | 文字は Windows のフォントで描画されるため、マイコン版と見た目が異なる | [DESKTOP.md](DESKTOP.md) |

## 初回配布の対象外とする構成

| 構成 | 扱い | 理由 |
|---|---|---|
| Spotpear RP2350B-MINI-A | 後続 | 実機確認済みだが、PSRAM 付き RP2350 は入手しにくい |
| Waveshare RP2350-USB-A | 後続 | フラッシュ 2 MB のため AMS 不可 |
| YD-ESP32-23 | 後続 | 実機確認済み。最大構成は ESP32-S3-Nano に一本化 |
| Pico Plus 2、ESP32-S3-Zero | 後続 | 実機未確認 |
| Pico 2 の音声あり・AMS | 後続 | 確認範囲は [STATUS.md](STATUS.md) を参照 |
| PS Vita | 対象外 | [STATUS.md](STATUS.md) の実機確認範囲外 |
| Pi 2・Tinker Board（初代） | 後続 | Pi 4 の手順をそのまま保証できない |
| 初代 Pi・Pi Zero（ARMv6） | 後続 | ARMv6 の実機確認をしていない |

## Pico 2 の液晶パネル選択

配布パッケージの既定は **ILI9341（240×320）** です。国内で入手しやすく（秋月電子 MSP2807 など）、最大構成の ESP32-S3-Nano と同じモジュールを使い回せます。キャンバスは 176×220 のまま、パネルの一部領域に表示します。

代替として次の 2 種類のパネルもソースビルドで利用できますが、配布物には含めません（いずれも [STATUS.md](STATUS.md) に実機確認の記録なし）。

| コントローラ | 画面サイズ例 | ビルド時の指定 | 注意点 |
|---|---|---|---|
| ST7735S | 1.8 インチ 128×160 | `VKVM_PANEL=ST7735S`、`VKVM_SCREEN=128x160` | 176×220 前提で座標を固定した MIDlet は画面からはみ出す。表示オフセットや色順がモジュールごとに異なり調整が必要な場合がある（[SETUP.md](SETUP.md)）。一方で、キャンバス縮小によりヒープ消費が減る利点がある（[MEMORY.md](MEMORY.md)）。 |
| ST7789V | 2.0 インチ IPS 240×320 | `VKVM_PANEL=ST7789`（7 ピン品は `VKVM_BL_LEVEL=-1` も指定。[SETUP-PICO2.md](SETUP-PICO2.md)） | 初期化手順とバックライト制御が異なるため、ILI9341 用の UF2 は流用できない。同じチップで 240×320・240×240・170×320 のモジュールが流通している。 |

実機で使用した液晶の型番と確認範囲は [STATUS.md](STATUS.md) に記録します。

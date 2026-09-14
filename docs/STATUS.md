# 対応状況

最新main（e5c451b、2026-09-14取得）の機能対応表・音声検証記録・対応状況を照合して整理しています。
文書整理日：2026-09-14。この整理に伴う全機種の再ビルド・再実行は行っていません。
「実行確認」は記載したサンプル・機能の確認を意味し、すべてのMIDletへの対応を意味しません。

## 環境ごとの確認範囲

| 環境 | 確認したこと | 制約・未確認事項 | 手順 |
|---|---|---|---|
| Windows / MSVC x86 | Hello MIDletのビルド・実行（2026-09-04）、画面サイズとキーコードの照合（2026-09-08） | 240×320 / 320×240。176×220は対象外。マルチタップの操作感は未確認 | [Windows](WINDOWS.md) |
| Linux / x86_64上のi386 | ヘッドレスでJARのインストール・起動・300フレーム実行と描画（2026-09-04） | Docker内での実行・対話操作はこの確認に含まない | [Linux](LINUX.md) |
| Linux / ARM64上のarmhf | 旧構成でヘッドレス実行の記録あり | RetroArchでの共有コア実行は下行を参照。各ビルド構成の確認は個別に扱う | [libretro](../targets/libretro/README.md) |
| デスクトップRetroArch / armhf | RetroArch 1.14.0でheap.jarのインストール・起動・ヒープ検証（2026-09-08） | armhf共有コアを使用。他のホスト構成まで確認した意味ではない | [libretro](../targets/libretro/README.md) |
| PS Vita / RetroArch | render-testの表示・キー入力（2026-08-21） | アプリ一覧（AMS）・ベンチマークは未確認 | [libretro](../targets/libretro/README.md) |
| RP2350-USB-A | StarRaid、5ボタン入力（2026-08-26） | 2MBフラッシュ構成でAMSは起動せず | [配線](SETUP-RP2350-USB-A.md) |
| RP2350B-MINI-A | MIDlet・AMS（2026-08-30）、数字キー・テキスト入力（2026-09-01まで） | PSRAM付き構成 | [セットアップ](SETUP-RP2350B-MINI-A.md) |
| Pico 2 | PlanetJumpの176×220表示・操作・音声出力、24.2 fps（2026-09-14） | 音ありAMSは未確認。既定の音あり176×220構成ではStarRaidに必要なメモリが不足 | [セットアップ](SETUP-PICO2.md) |
| Pico Plus 2 | ボード定義 | 実機動作は未確認 | [ボード定義](../targets/rp2350/boards/README.md) |
| YD-ESP32-23 | StarRaidの実行・描画（2026-08-27） | N16R8・ILI9341構成で確認 | [ESP32-S3](../targets/esp32s3/README.md) |
| ESP32-S3-Nano | MIDlet・AMS・240×320表示、PlanetJumpの音声、audiotest（2026-09-11まで） | 数字キーパッドはピンの制約あり。機能対応表を参照 | [セットアップ](SETUP-ESP32S3-NANO.md) |
| ESP32-S3-Zero | 4MB/2MB quad構成のビルド | 実機動作は未確認 | [ESP32-S3](../targets/esp32s3/README.md) |

## アプリ・APIの対応

| 項目 | 状態 |
|---|---|
| CLDC / MIDP 2.0 | phoneMEを使用。個々のアプリは必要なAPIとメモリ条件を確認 |
| KDDI / EZplus（.kjx） | 未対応。調査記録あり |
| DoJa（i-appli） | 未対応 |
| 音声（playTone・トーン列・MIDI） | Pico 2、ESP32-S3-Nanoで実音声確認。libretroは録音による検証あり。RP2350-USB-AとRP2350B-MINI-Aの既定構成は非対応 |
| 組み込み向け移植層のネットワーク | 未対応 |
| 日本語表示 | VitaはScePvf経由。他機種のUnifont利用は未検証 |
| フォント | Windowsと実機で異なる。[フォント仕様](FONT.md) |
| 保存・アプリ一覧 | 機種の容量と入力構成に依存。AMSの確認範囲は上表を参照 |

MIDletにはpreverifyが必要です。[開発環境](MIDLET-DEVELOPMENT.md) は
コンパイルとpreverifyをまとめて行います。
Javaクラスが含まれていることだけで、その下の機器依存機能まで使えるとは限りません。

音源は矩形波・三角波・ノイズを使い、General MIDIの音色は再現しません。Pico 2では音声のunderrunが記録されており、RMS保存との併用にも注意が必要です。機能の組み合わせとメモリ・ピンの制約は [FEATURES.md](FEATURES.md) を参照してください。

## 検証条件・測定データ

- [Windowsのビルド構成と検証記録](WINDOWS-REFERENCE.md)
- 旧Git履歴の対象コミット・PR：性能、PSRAM、入力、プロファイル調査の条件と判断理由
- [メモリ条件](MEMORY.md)、[入力仕様](KEYPAD.md)

過去の記録には後から解決した未完了項目も残っています。現在の対応範囲はこのページ、
具体的な操作は環境別の利用手順を参照してください。

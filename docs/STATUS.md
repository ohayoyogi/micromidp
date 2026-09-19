# 対応状況

移行元main（e5c451b、2026-09-14取得）の機能対応表・音声検証記録・対応状況を照合して整理し、
phoneMEソース直接管理の候補6cb83865を2026-09-14〜15にホスト3構成で追加検証しました。
組み込み機器とVitaの記録は移行元mainでの結果であり、この候補での再検証ではありません。
「実行確認」は記載したサンプル・機能の確認を意味し、すべてのMIDletへの対応を意味しません。

## 環境ごとの確認範囲

| 環境 | 確認したこと | 制約・未確認事項 | 手順 |
|---|---|---|---|
| Windows / MSVC x86 | 候補6cb83865のクリーンビルド、Helloのインストール・描画・数字/方向/Enter入力・正常終了（2026-09-15） | 240×320 / 320×240。F1/F2はHelloでは判定不能。176×220、マルチタップは対象外 | [Windows検証](VALIDATE-MIGRATION-WINDOWS.md) |
| Linux / x86_64上のi386 | 候補7d106e43でPlanetJumpのインストール・起動・300フレーム実行と描画（2026-09-14） | ヘッドレス検証。対話操作は含まない | [Linux](LINUX.md) |
| Linux / ARM64上のarmhf | 候補6cb83865のクリーンビルド、PlanetJumpのインストール・起動・300フレーム実行、161 distinct frames（2026-09-15） | ヘッドレス検証。入力と実音声は対象外 | [ARM64検証](VALIDATE-MIGRATION-ARM64.md) |
| デスクトップRetroArch / armhf | RetroArch 1.14.0でheap.jarのインストール・起動・ヒープ検証（2026-09-08） | armhf共有コアを使用。他のホスト構成まで確認した意味ではない | [libretro](../targets/libretro/README.md) |
| PS Vita / RetroArch | render-testの表示・キー入力（2026-08-21） | アプリ一覧（AMS）・ベンチマークは未確認 | [libretro](../targets/libretro/README.md) |
| RP2350-USB-A | StarRaid、5ボタン入力（2026-08-26） | 2MBフラッシュ構成でAMSは起動せず | [配線](SETUP-RP2350-USB-A.md) |
| RP2350B-MINI-A | MIDlet・AMS（2026-08-30）、数字キー・テキスト入力（2026-09-01まで） | PSRAM付き構成 | [セットアップ](SETUP-RP2350B-MINI-A.md) |
| Pico 2 | PlanetJumpの176×220表示・操作・音声出力、24.2 fps（2026-09-14）。**ILI9225パネルでのPlanetJump実行（2026-09-15）**。**VMを意図的に停止させた状態で心拍が継続（2026-09-16、`hang.jar`）** | 音ありAMSは未確認。既定の音あり176×220構成ではStarRaidに必要なメモリが不足。ILI9225は32MHz・1フレーム27.2msで確認反転はILI9225で確認、他コントローラは未確認 | [セットアップ](SETUP-PICO2.md) |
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
| ネットワーク | LinuxのHTTP対応を計画中。その他のターゲットは今回の実装対象外（スタブ方針）。下記「ネットワークの対応方針」 |
| 日本語表示 | VitaはScePvf経由。他機種のUnifont利用は未検証 |
| フォント | Windowsと実機で異なる。[フォント仕様](FONT.md) |
| 保存・アプリ一覧 | 機種の容量と入力構成に依存。AMSの確認範囲は上表を参照 |

## ネットワークの対応方針

本プロジェクトはMIDP 2.0のサブセットです。ネットワークAPIの対応はターゲットごとに扱います。
JavaのAPIクラスが含まれていても、その下の通信処理が使えるとは限りません。

[LinuxのHTTP対応（#78）](https://github.com/ohayoyogi/micromidp/issues/78)を先行して進めます。
これは実装計画であり、この文書変更でネットワークが利用可能になるわけではありません。

| 対象 | 今回の方針 |
|---|---|
| Linux | HTTPのGET・HEAD・POSTと応答の読み取りを実装・検証する |
| Windows、RP2350、ESP32-S3、PS Vitaなど | スタブとし、通信対応は後続の作業とする |
| HTTPS、OTA、PushRegistryなど | 今回の最小対応には含めない |

過去のMIDletが利用する外部サービスの稼働状況は、アプリごとに異なります。
検証はローカルのテストサーバーとMIDletで行い、外部サービスの存続に依存させません。
自作アプリや代替サーバーとの通信も用途に含めますが、既存サービスの復元は対象外です。

HTTP対応だけで完全なMIDP 2.0準拠を宣言せず、実装後も検証したAPIとターゲットを明記します。
初回リリースへの採否は[配布構成（#63）](https://github.com/ohayoyogi/micromidp/issues/63)で判断し、
マイコン版の公開をLinuxネットワーク対応の完了待ちにはしません。
全体の計画は[ネットワーク対応（#16）](https://github.com/ohayoyogi/micromidp/issues/16)で管理します。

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

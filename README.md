# micromidp

[English](README.en.md)

**ブレッドボードで動く、ケータイ Java。**

microMIDP は、JVM が提供されない組み込み機器で J2ME（CLDC 1.1 / MIDP 2.0）アプリを動かすための実行環境です。
Sun の phoneME（CLDC HI + MIDP）をベースに、各機器の画面・入力・音声・保存をつなぐ移植層を提供します。

## 何ができるか

- 対応するマイコンや機器で MIDlet（J2ME アプリ）を実行する。
- Java ソースから MIDlet をビルドし、実機向けにアプリを開発する。

標準構成は MIDP 2.0 のサブセットを対象にしています。i アプリ（DoJa）の独自 API には対応していません。
KDDIP を有効にすると、一部の EZ アプリ（KDDI）を実行できます。[KJX の実行手順](docs/KJX.md)
また、動作する範囲は機種とアプリが使う API によって異なります。

## 配布

リリース公開時にパッケージを [Releases](https://github.com/ohayoyogi/micromidp/releases) で配布します。
現在の配布候補、対象外の構成、確認基準は [配布構成](docs/DISTRIBUTION.md) にまとめています。

ESP32-S3 のファームウェアは GPLv2 の本プロジェクトと Apache License 2.0 の ESP-IDF を組み合わせるため、
ライセンスの非互換性によりバイナリを再配布しません。ソースからのビルドと配布対象の境界は
[配布パッケージの作り方](docs/RELEASE.md) を参照してください。

## 利用環境

### RP2350・ESP32-S3（主な対象）

主な対象は RP2350 と ESP32-S3 を搭載した基板です。配線、ビルド、書き込みは基板ごとの手順を参照してください。

- [Pico 2 のセットアップ](docs/SETUP-PICO2.md)（最小構成）
- [ESP32-S3-Nano のセットアップ](docs/SETUP-ESP32S3-NANO.md)（最大構成）
- [その他の対応基板と共通の配線](docs/SETUP.md)

基板や周辺部品を選ぶ際は [部品表](docs/PARTS.md) を参照してください。

### PS Vita（試験的）

PS Vita は、JVM がない機器への移植先として試験的に対応しています。
動作するアプリや機能は限られます。手順は [PS Vita 向けのビルド手順](targets/libretro/README.md) を参照してください。

### Android を使わない Linux 端末（試験的）

Linux の fbdev・evdev、または Wayland のウィンドウとキーボードで動くフロントエンドがあります。
最初の対象は、独自の Linux ユーザーランドで動かしているフィーチャーフォン（京セラ KYF31）です。
手順は [Linux 端末向けフロントエンド](docs/LINUX-DEVICE.md)、ランチャーからの起動は [ランチャーからの起動](docs/LINUX-DEVICE-LAUNCHER.md) を参照してください。

### 開発・検証用のホスト環境

Linux と Win32 は、移植層や MIDlet の開発・検証に使うホスト環境です。

- [Linux スタックのビルドと検証](docs/LINUX.md)
- [Linux SBC での RetroArch の利用](docs/LINUX-SBC.md)
- [Win32 での実行と入力確認](docs/WINDOWS.md)

## MIDlet 開発

ゲーム・診断・最小構成のソースは [サンプル一覧](samples/README.md) にまとまっています。
コンパイル、preverify、JAR 生成の手順は [MIDlet 開発環境](docs/MIDLET-DEVELOPMENT.md) を参照してください。

マイコンで自作の JAR を試す場合は、[JAR を差し替える手順](docs/CUSTOM-IMAGE.md) を参照してください。
対応パッケージの `image-kit/` と `uv` があれば、ファームウェアの再コンパイルは不要です。

## 対応状況

実行、描画、入力、音声、保存の確認範囲は環境ごとに異なります。

- 環境ごとの確認結果・API 対応範囲: [対応状況](docs/STATUS.md)
- 基板ごとの機能と組み合わせの制約: [基板ごとの機能対応表](docs/FEATURES.md)

## 開発資料

- [ドキュメント一覧](docs/README.md)：利用手順、仕様、開発者向け資料
- [ファームウェアのビルド](docs/BUILDING.md)
- [移植層とターゲットの追加](docs/PORTING.md)
- [配布パッケージの作り方](docs/RELEASE.md)
- [変更時の確認方法](CONTRIBUTING.md)

## ライセンス・謝辞

[GNU GPL version 2](LICENSE)。この Git 履歴は
[magicus/phoneME](https://github.com/magicus/phoneME) の固定コミットを起点とし、
phoneME 本体と microMIDP の変更を同じソースツリーで直接管理しています。
phoneME を公開した Sun Microsystems、および littlefs、Pico SDK、ESP-IDF、libretro の開発者に感謝します。
依存コンポーネントのライセンスは各配布元の表記を参照してください。

PlanetJump（`samples/planet-jump`）と StarRaid（`samples/starraid/src/StarRaidMIDlet.java`）のゲーム部分は、
Copyright (c) 2026 ohayoyogi の [MIT License](samples/planet-jump/LICENSE)（StarRaid の notice は
[こちら](samples/starraid/LICENSE)）です。ゲームを動かすランタイムとその他のソースは、上記の GPLv2 または各コンポーネントのライセンスに従います。

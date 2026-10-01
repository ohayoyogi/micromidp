# micromidp

[English](README.en.md)

ブレッドボードで動く、ケータイ Java。

microMIDP は、JVM が提供されない組み込み機器で MIDP アプリを動かす実行環境です。
Sun の phoneME（CLDC HI + MIDP）をベースに、各機器の画面、入力、音声、保存に対応します。

## 何ができるか

- 対応する実機で MIDlet（J2ME アプリ）を実行する。
- Windows でサンプルを操作し、Linux のヘッドレス環境で起動・描画を検証する。
- Java ソースから MIDlet を作り、実機向けのアプリを開発する。

動作する範囲は機種とアプリが使う API によって異なります。
API の対応範囲と機器ごとの確認結果は [対応状況](docs/STATUS.md) を参照してください。

## 配布

公開されたパッケージがある場合は [Releases](https://github.com/ohayoyogi/micromidp/releases) から取得します。
現在の配布構成、対象外の構成、確認済みの範囲は [配布構成](docs/DISTRIBUTION.md) にまとめています。
ESP32-S3 のファームウェアは GPLv2 の本プロジェクトと Apache License 2.0 の ESP-IDF を組み合わせるため、
ライセンスの非互換性によりバイナリを再配布しません。理由と配布対象の境界は
[配布パッケージ](docs/RELEASE.md) を参照してください。

## 利用環境

- [Pico 2 を組む](docs/SETUP-PICO2.md)：最小構成の配線、ビルド、書き込み
- [ESP32-S3-Nano を組む](docs/SETUP-ESP32S3-NANO.md)：最大構成のソースビルドと書き込み
- [その他のマイコンを組む](docs/SETUP.md)：基板ごとの選択とセットアップ
- [Linux SBC](docs/LINUX-SBC.md)：32-bit RetroArch の導入
- [Windows で試す](docs/WINDOWS.md)：部品を使わない動作確認
- [Linux で検証する](docs/LINUX.md)：共通スタックと検証フロントエンド
- [PS Vita で動かす](targets/libretro/README.md)：libretro コアのビルド
- [部品表](docs/PARTS.md)：基板と周辺部品の選択

## MIDlet 開発

ゲーム・診断・Hello などのソースは [サンプル一覧](samples/README.md) から選べます。
[MIDlet 開発環境](docs/MIDLET-DEVELOPMENT.md) でコンパイル、preverify、JAR 生成を行います。

マイコンで自分の JAR を試す場合は、[JAR を差し替える手順](docs/CUSTOM-IMAGE.md)を参照してください。
対応するパッケージの `image-kit/` と uv があれば、ファームウェアの再コンパイルは不要です。

## 対応状況

実行、描画、入力、音声、保存の確認範囲は環境ごとに異なります。
確認済みの範囲と未確認の項目は [対応表](docs/STATUS.md) にあります。

画面サイズ・音声・アプリ一覧を組み合わせたときの制約は [機能対応表](docs/FEATURES.md) を参照してください。

## 開発資料

- [ドキュメント一覧](docs/README.md)：利用手順、仕様、開発者向け資料
- [ファームウェアのビルド](docs/BUILDING.md)
- [移植層とターゲットの追加](docs/PORTING.md)
- [変更時の確認方法](CONTRIBUTING.md)
- [配布パッケージの作り方](docs/RELEASE.md)

## ライセンス・謝辞

[GNU GPL version 2](LICENSE)。この Git 履歴は
[magicus/phoneME](https://github.com/magicus/phoneME) の固定コミットを起点とし、
phoneME 本体と micromidp の変更を同じソースツリーで直接管理します。
phoneME を公開した Sun Microsystems、および littlefs、Pico SDK、ESP-IDF、libretro の開発者に感謝します。
依存コンポーネントのライセンスは各配布元の表記を参照してください。

PlanetJump（`samples/planet-jump`）と StarRaid（`samples/starraid/src/StarRaidMIDlet.java`）のゲーム部分は、
Copyright (c) 2026 ohayoyogi の [MIT License](samples/planet-jump/LICENSE)（StarRaid の notice は
[こちら](samples/starraid/LICENSE)）です。ゲームを動かす
ランタイムとその他のソースは上記の GPLv2 または各コンポーネントのライセンスに従います。

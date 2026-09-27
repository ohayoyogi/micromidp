# micromidp

[English](README.en.md)

**ブレッドボードで動く、ケータイ Java。**

Raspberry Pi Pico 2 や ESP32-S3 などのマイコンと、Raspberry Pi で、J2ME（CLDC 1.1 / MIDP 2.0）のアプリを動かします。
Sun の phoneME（CLDC HI + MIDP）をベースに、画面・入力・音声・保存を各環境につなぐ移植層を提供します。
対象は標準の MIDP 2.0（のサブセット）です。i アプリ（DoJa）や EZ アプリ（KDDI）の独自 API には対応していません。

## 何ができるか

- 対応する実機で MIDlet（J2ME アプリ）を実行する。
- Windows でサンプルを操作し、Linux のヘッドレス環境で起動・描画を検証する。
- Java ソースから MIDlet を作り、実機向けのアプリを開発する。

動作する範囲は機種とアプリが使う API によって異なります。
**任意の携帯電話アプリがそのまま動くわけではありません。**
**本プロジェクトは MIDP 2.0 のサブセットです。** ネットワークは Linux の HTTP を実装・検証済みです。Windows には未検証の Winsock 実装があり、RP2350・ESP32-S3・PS Vita はスタブです。確認した範囲と未確認の項目は[対応状況](docs/STATUS.md)を参照してください。
KDDI/EZplus（`.kjx`）と DoJa は未対応です。音声の対応範囲・ネットワーク、
日本語表示などの制約は [対応状況](docs/STATUS.md) を参照してください。

## 配布予定の構成

配布物は [Releases](https://github.com/ohayoyogi/micromidp/releases) から取得します。
公開の状況と、配布する構成・制限は [配布構成](docs/DISTRIBUTION.md) にまとめています。

| 試したいもの | 配布物 | 最短手順 | 詳しい手順 |
|---|---|---|---|
| **Raspberry Pi Pico 2**（最小構成） | `micromidp-<版>-pico2.zip` | 液晶（ILI9341）とボタン 7 個を配線 → BOOTSEL を押しながら USB 接続 → 出てきたドライブに `micromidp-pico2.uf2` をコピー → PlanetJump が起動 | [Pico 2 を組む](docs/SETUP-PICO2.md) |
| **Raspberry Pi 4 / Pi 2**（32-bit RetroArch） | `micromidp-<版>-linux-sbc.tar.gz` | 展開 → `./run.sh samples/planetjump.jar` | [Linux SBC](docs/LINUX-SBC.md) |
| **Windows**（部品を買う前に中身を見る） | `micromidp-<版>-windows-x86.zip` | Visual C++再頒布可能パッケージ（x86）を入れる → 書き込みできるフォルダに展開 → `micromidp.cmd` をダブルクリック | [Windows で試す](docs/WINDOWS.md) |
| **ESP32-S3-Nano**（最大構成） | 配布しません（ソースからビルド） | ビルド環境（Docker）で `scripts/package-release.sh esp32s3-nano` → 出来た `.bin` を esptool で 0x0 に書き込む | [ESP32-S3-Nano を組む](docs/SETUP-ESP32S3-NANO.md) |

ESP32-S3 のファームウェアは GPLv2 の本プロジェクトと Apache License 2.0 の ESP-IDF を組み合わせるため、
ライセンスの非互換性によりバイナリを再配布しません。`scripts/package-release.sh esp32s3-nano` でソースからビルドし、
最大構成のビルドと設定を確認できます。成果物は `out/verify/` に置かれ、GitHub Release には添付されません。
理由と配布対象の境界は [配布パッケージ](docs/RELEASE.md) を参照してください。

## ソースから動かす・作る

ゲーム・診断・Hello などのソースは [サンプル一覧](samples/README.md) から選べます。

マイコンで自分の JAR を試す場合は、[JAR を差し替える手順](docs/CUSTOM-IMAGE.md)を参照してください。
対応するパッケージの `image-kit/` と uv があれば、ファームウェアの再コンパイルは不要です。

| やりたいこと | 入口 | 得られる結果 |
|---|---|---|
| PC で画面を見て操作する | **[Windows で試す](docs/WINDOWS.md)** | Hello MIDlet の表示とキー入力 |
| Raspberry Pi 4 / Pi 2 で試す | **[Linux SBC](docs/LINUX-SBC.md)** | 32-bit RetroArch 用のコアと導入手順。確認範囲は [対応状況](docs/STATUS.md) を参照 |
| Linux で起動・描画を検証する | [Linux スタック](docs/LINUX.md) → [検証フロントエンド](targets/libretro/README.md) | ヘッドレス実行。対話操作とは別 |
| 何を買えばいいか知る | **[部品表](docs/PARTS.md)** | 段ごとの部品、代替できるモジュール、買ってはいけないもの |
| マイコンで動かす | **[基板を選んでセットアップ](docs/SETUP.md)** | 配線・ビルド・書き込み |
| PS Vita で動かす | [libretro コアのビルド](targets/libretro/README.md) | RetroArch に組み込む VPK |
| MIDlet を作る | [MIDlet 開発環境](docs/MIDLET-DEVELOPMENT.md) | コンパイル・preverify・JAR 生成 |

配布物の作り方は [配布パッケージの作り方](docs/RELEASE.md) にあります。
コンテナの作成にも phoneME のビルド成果物が必要です。必要なツールや CPU 条件は、それぞれの手順に記載しています。

## 対応環境

実行、描画、入力、音声、保存の確認範囲は環境ごとに異なります。
**確認済みの範囲と未確認の項目は [対応表](docs/STATUS.md) で確認してください。**

画面サイズ・音声・アプリ一覧を組み合わせたときの制約は [機能対応表](docs/FEATURES.md) を参照してください。

## 詳しく知る・開発に参加する

- [ドキュメント一覧](docs/README.md)：利用手順、仕様、開発者向け資料
- [ファームウェアのビルド](docs/BUILDING.md)
- [移植層とターゲットの追加](docs/PORTING.md)
- [変更時の確認方法](CONTRIBUTING.md)

## ライセンス・謝辞

[GNU GPL version 2](LICENSE)。この Git 履歴は
[magicus/phoneME](https://github.com/magicus/phoneME) の固定コミットを起点とし、
phoneME 本体と microMIDP の変更を同じソースツリーで直接管理します。
phoneME を公開した Sun Microsystems、および littlefs、Pico SDK、ESP-IDF、libretro の開発者に感謝します。
依存コンポーネントのライセンスは各配布元の表記を参照してください。

PlanetJump（`samples/planet-jump`）と StarRaid（`samples/starraid/src/StarRaidMIDlet.java`）のゲーム部分は、
Copyright (c) 2026 ohayoyogi の [MIT License](samples/planet-jump/LICENSE)（StarRaid の notice は
[こちら](samples/starraid/LICENSE)）です。ゲームを動かす
ランタイムとその他のソースは上記の GPLv2 または各コンポーネントのライセンスに従います。

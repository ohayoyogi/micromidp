# micromidp

[English](README.en.md)

**ブレッドボードで動く、ケータイJava。**

Raspberry Pi Pico 2やESP32-S3などのマイコンと、Raspberry Piで、J2ME（CLDC 1.1 / MIDP 2.0）のアプリを動かします。
SunのphoneME（CLDC HI + MIDP）をベースに、画面・入力・音声・保存を各環境につなぐ移植層を提供します。
対象は標準のMIDP 2.0（のサブセット）です。iアプリ（DoJa）やEZアプリ（KDDI）の独自APIには対応していません。

## 何ができるか

- 対応する実機でMIDlet（J2MEアプリ）を実行する。
- Windowsでサンプルを操作し、Linuxのヘッドレス環境で起動・描画を検証する。
- JavaソースからMIDletを作り、実機向けのアプリを開発する。

動作する範囲は機種とアプリが使うAPIによって異なります。
**任意の携帯電話アプリがそのまま動くわけではありません。**
**本プロジェクトはMIDP 2.0のサブセットです。** ネットワークは**LinuxのHTTPのみ実装済み**で、その他のターゲットはスタブです。確認した範囲と未確認の項目は[対応状況](docs/STATUS.md)を参照してください。
KDDI/EZplus（`.kjx`）とDoJaは未対応です。音声の対応範囲・ネットワーク、
日本語表示などの制約は [対応状況](docs/STATUS.md) を参照してください。

## ビルドせずに試す

[Releases](https://github.com/ohayoyogi/micromidp/releases) から配布物をダウンロードします。
配布する構成と、それぞれの制限は [配布構成](docs/DISTRIBUTION.md) にまとめています。

| 試したいもの | 配布物 | 最短手順 | 詳しい手順 |
|---|---|---|---|
| **Raspberry Pi Pico 2**（最小構成） | `micromidp-<版>-pico2.zip` | 液晶（ILI9341）とボタン7個を配線 → BOOTSELを押しながらUSB接続 → 出てきたドライブに `micromidp-pico2.uf2` をコピー → PlanetJumpが起動 | [Pico 2を組む](docs/SETUP-PICO2.md) |
| **Raspberry Pi 4 / Pi 2**（32-bit RetroArch） | `micromidp-<版>-linux-sbc.tar.gz` | 展開 → `./run.sh samples/planetjump.jar` | [Linux SBC](docs/LINUX-SBC.md) |
| **Windows**（部品を買う前に中身を見る） | `micromidp-<版>-windows-x86.zip` | Visual C++再頒布可能パッケージ（x86）を入れる → 書き込みできるフォルダに展開 → `micromidp.cmd` をダブルクリック | [Windowsで試す](docs/WINDOWS.md) |
| **ESP32-S3-Nano**（最大構成） | 配布しません（ソースからビルド） | ビルド環境（Docker）で `scripts/package-release.sh esp32s3-nano` → 出来た `.bin` をesptoolで0x0に書き込む | [ESP32-S3-Nanoを組む](docs/SETUP-ESP32S3-NANO.md) |

ESP32-S3版は、ファームウェアにESP-IDF（Apache License 2.0）が入り、本プロジェクトのGPLv2と両立しないため、
ビルド済みのバイナリを配布しません。

## ソースから動かす・作る

マイコンで自分のJARを試す場合は、[JARを差し替える手順](docs/CUSTOM-IMAGE.md)を参照してください。
対応するパッケージの `image-kit/` とuvがあれば、ファームウェアの再コンパイルは不要です。

| やりたいこと | 入口 | 得られる結果 |
|---|---|---|
| PCで画面を見て操作する | **[Windowsで試す](docs/WINDOWS.md)** | Hello MIDletの表示とキー入力 |
| Raspberry Pi 4 / Pi 2で試す | **[Linux SBC](docs/LINUX-SBC.md)** | 32-bit RetroArch用のコアと導入手順（実機は未確認） |
| Linuxで起動・描画を検証する | [Linuxスタック](docs/LINUX.md) → [検証フロントエンド](targets/libretro/README.md) | ヘッドレス実行。対話操作とは別 |
| 何を買えばいいか知る | **[部品表](docs/PARTS.md)** | 段ごとの部品、代替できるモジュール、買ってはいけないもの |
| マイコンで動かす | **[基板を選んでセットアップ](docs/SETUP.md)** | 配線・ビルド・書き込み |
| PS Vitaで動かす | [libretroコアのビルド](targets/libretro/README.md) | RetroArchに組み込むVPK |
| MIDletを作る | [MIDlet開発環境](docs/MIDLET-DEVELOPMENT.md) | コンパイル・preverify・JAR生成 |

配布物の作り方は [配布パッケージの作り方](docs/RELEASE.md) にあります。
コンテナの作成にもphoneMEのビルド成果物が必要です。必要なツールやCPU条件は、それぞれの手順に記載しています。

## 対応環境

Pico 2、RP2350-USB-A、RP2350B-MINI-A、YD-ESP32-23、ESP32-S3-Nano、PS Vitaには実機動作の記録があります。
Pico 2ではPlanetJumpの176×220表示・操作・音声出力を確認しています。Pico Plus 2など、実機未確認の構成もあります。
**実行・入力・アプリ一覧などの確認範囲は [対応表](docs/STATUS.md) で確認してください。**

画面サイズ・音声・アプリ一覧を組み合わせたときの制約は [機能対応表](docs/FEATURES.md) を参照してください。

## 詳しく知る・開発に参加する

- [ドキュメント一覧](docs/README.md)：利用手順、仕様、開発者向け資料
- [ファームウェアのビルド](docs/BUILDING.md)
- [移植層とターゲットの追加](docs/PORTING.md)
- [変更時の確認方法](CONTRIBUTING.md)

## ライセンス・謝辞

[GNU GPL version 2](LICENSE)。このGit履歴は
[magicus/phoneME](https://github.com/magicus/phoneME) の固定コミットを起点とし、
phoneME本体とmicroMIDPの変更を同じソースツリーで直接管理します。
phoneMEを公開したSun Microsystems、およびlittlefs、Pico SDK、ESP-IDF、libretroの開発者に感謝します。
依存コンポーネントのライセンスは各配布元の表記を参照してください。

PlanetJump（`games/planet-jump`）と StarRaid（`content/StarRaidMIDlet.java`）のゲーム部分は、
Copyright (c) 2026 ohayoyogi の [MIT License](games/planet-jump/LICENSE)（StarRaid の notice は
[こちら](content/StarRaidMIDlet.LICENSE)）です。ゲームを動かす
ランタイムとその他のソースは上記の GPLv2 または各コンポーネントのライセンスに従います。

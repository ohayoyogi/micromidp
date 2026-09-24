# micromidp

[English](README.en.md)

**RP2350・ESP32-S3などのマイコンやPS Vitaで、J2ME（MIDP 2.0）アプリを動かすプロジェクトです。**
SunのphoneME（CLDC HI + MIDP）をベースに、画面・入力・保存を各環境につなぐ移植層を提供します。
Windowsには、サンプルを画面表示して操作できる開発用フロントエンドがあります。

## 何ができるか

- 対応する実機でMIDlet（J2MEアプリ）を実行する。
- Windowsでサンプルを操作し、Linuxのヘッドレス環境で起動・描画を検証する。
- JavaソースからMIDletを作り、実機向けのアプリを開発する。

動作する範囲は機種とアプリが使うAPIによって異なります。
**任意の携帯電話アプリがそのまま動くわけではありません。**
**本プロジェクトはMIDP 2.0のサブセットです。** ネットワークは**LinuxのHTTPのみ実装済み**で、その他のターゲットはスタブです。確認した範囲と未確認の項目は[対応状況](docs/STATUS.md)を参照してください。
KDDI/EZplus（`.kjx`）とDoJaは未対応です。音声の対応範囲・ネットワーク、
日本語表示などの制約は [対応状況](docs/STATUS.md) を参照してください。

## 試す

| やりたいこと | 入口 | 得られる結果 |
|---|---|---|
| PCで画面を見て操作する | **[Windowsで試す](docs/WINDOWS.md)** | Hello MIDletの表示とキー入力 |
| Raspberry Pi 4 / Pi 2で試す | **[Linux SBC](docs/LINUX-SBC.md)** | 32-bit RetroArch用のコアと導入手順（実機は未確認） |
| Linuxで起動・描画を検証する | [Linuxスタック](docs/LINUX.md) → [検証フロントエンド](targets/libretro/README.md) | ヘッドレス実行。対話操作とは別 |
| 何を買えばいいか知る | **[部品表](docs/PARTS.md)** | 段ごとの部品、代替できるモジュール、買ってはいけないもの |
| マイコンで動かす | **[基板を選んでセットアップ](docs/SETUP.md)** | 配線・ビルド・書き込み |
| PS Vitaで動かす | [libretroコアのビルド](targets/libretro/README.md) | RetroArchに組み込むVPK |
| MIDletを作る | [MIDlet開発環境](docs/MIDLET-DEVELOPMENT.md) | コンパイル・preverify・JAR生成 |

Windowsの手順はソースからのビルドを含みます。コンテナの作成にもphoneMEのビルド成果物が必要です。
必要なツールやCPU条件は、それぞれの手順に記載しています。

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

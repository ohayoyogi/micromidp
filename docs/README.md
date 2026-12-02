# ドキュメント

初めての方は [プロジェクト概要](../README.md) と [対応状況](STATUS.md) から確認してください。

## 試す・作る

| 目的 | 手順 |
|---|---|
| 必要な基板・部品を選ぶ | [部品表](PARTS.md) |
| マイコンを組んで動かす | [基板の選択・配線](SETUP.md)、[ファームウェアビルド](BUILDING.md) |
| 用意した JAR でマイコン用イメージを作る | [カスタムイメージ](CUSTOM-IMAGE.md) |
| Raspberry Pi 2 / Pi 4 で使う | [Linux SBC 向け配布・実機確認](LINUX-SBC.md) |
| Windows でサンプルを操作する | [Windows で試す](WINDOWS.md) |
| Linux でビルド・検証する | [Linux スタック](LINUX.md)、[libretro 検証フロントエンド](../targets/libretro/README.md) |
| Android を使わない Linux 端末（fbdev・evdev・Wayland）で動かす | [Linux 端末向けフロントエンド](LINUX-DEVICE.md) |
| 待受画面などのネイティブプログラムから起動する | [ランチャーからの起動](LINUX-DEVICE-LAUNCHER.md) |
| PS Vita 向けにビルドする | [libretro コア](../targets/libretro/README.md) |
| ゲーム・診断サンプルのソースを探す | [サンプル一覧](../samples/README.md) |
| Java アプリ（MIDlet）を開発する | [MIDlet 開発環境](MIDLET-DEVELOPMENT.md)、[ゲーム開発ガイド](MIDLET-GAME-DEVELOPMENT.md) |
| MIDlet コンテナを作る・使う | [MIDlet コンテナ](../docker/midlet/README.md) |
| 診断 MIDlet で入力・画面・音声・保存を確認する | [診断手順](DIAGNOSTICS.md) |
| KJX を RetroArch で開く、JAD と JAR を取り出す | [KJX コンテナ](KJX.md) |

## 仕様・開発者向け資料

### ハードウェア・システム仕様

- [基板ごとの機能対応表](FEATURES.md)
- [メモリ設計と SoC 選定基準](MEMORY.md)
- [フォント仕様とテキスト描画アーキテクチャ](FONT.md)
- [数字キーパッドの仕様と設計](KEYPAD.md)
- [音声の仕様と実機検証](AUDIO.md)
- [3D 描画の共通層（ソフトウェアラスタライザ）](SOFT3D.md)
- [JIT の調査](JIT.md)
- [Waveshare ESP32-S3-Zero 構成案](ESP32S3-ZERO-PROPOSAL.md)

### 移植・ビルド・テスト

- [移植層とターゲットの追加](PORTING.md)
- [phoneME ソースへの変更](PHONEME-CHANGES.md)
- [PC と実機の検証範囲](DESKTOP.md)
- [Windows ビルドの詳細](WINDOWS-REFERENCE.md)
- [Windows 自動テスト](WINDOWS-TEST-INTERFACE.md)
- [ビルド成果物の比較](BUILD-COMPARISON.md)
- [VitaSDK の版と設定](VITASDK.md)

### 配布・運用

- [配布構成](DISTRIBUTION.md)
- [配布パッケージの作り方](RELEASE.md)
- [貢献・文書更新のルール](../CONTRIBUTING.md)

## 文書の使い分け

ひとつの事実はひとつの文書で管理し、ほかの文書からはリンクで参照します。

| 情報 | 基準となる文書 |
|---|---|
| 実機・ホストの確認状況と制約 | [STATUS.md](STATUS.md) |
| 基板ごとの機能可否と組み合わせ制約 | [FEATURES.md](FEATURES.md) |
| 配線・部品・書き込み手順 | [PARTS.md](PARTS.md)、[SETUP.md](SETUP.md)、各 `SETUP-*.md` |
| メモリ要件とヒープ下限 | [MEMORY.md](MEMORY.md) |
| フォント寸法とテキスト描画 | [FONT.md](FONT.md) |

実装を変更したときは、対応するビルドスクリプトと下表の「変更時の入口」もあわせて確認してください。

## 保守者向けのリポジトリ構成

| パス | 責務 | 変更時の入口 |
|---|---|---|
| `cldc/`, `midp/`, `pcsl/`, `preverifier/` | phoneME の VM、クラスライブラリ、preverifier | [phoneME の変更](PHONEME-CHANGES.md)、[移植層](PORTING.md) |
| `javacall/configuration/` | ターゲットごとの port 設定・ビルド定義 | [移植層](PORTING.md) |
| `javacall/implementation/` | 複数ターゲットで共有するネイティブ機能 | [移植層](PORTING.md) |
| `targets/common/` | AMS、入力などのターゲット共通実装 | [移植層](PORTING.md)、[対応状況](STATUS.md) |
| `targets/rp2350/`, `targets/esp32s3/`, `targets/libretro/` | ボード固有のイベントループ、表示、入力、音声、保存 | [RP2350 の保存領域](RP2350-STORAGE.md)、各ターゲット README、`SETUP*.md` |
| `targets/linuxdev/` | Linux の fbdev・evdev、Wayland で動くフロントエンドと、PC 用の仮想パネル | [Linux 端末](LINUX-DEVICE.md) |
| `scripts/` | ビルド、コンテンツ生成、イメージ生成、配布検証 | [ビルド](BUILDING.md)、[配布パッケージ](RELEASE.md) |
| `tools/make-image.py`、`tests/test_make_image.py` | 配布済み image-kit の JAR 差し替えと検証 | [カスタムイメージ](CUSTOM-IMAGE.md) |
| `tools/kjx.py`、`tests/test_kjx.py` | KJX コンテナの検証と JAD/JAR の取り出し | [KJX コンテナ](KJX.md) |
| `samples/` | ゲーム・診断・最小サンプルと外部 JAR の入力先 | [サンプル一覧](../samples/README.md)、[MIDlet 開発](MIDLET-DEVELOPMENT.md) |
| `profiles/` | MIDP 以外の Java API プロファイル用の案内（サンプルではない） | [プロファイル](../profiles/README.md) |
| `.github/workflows/` | consistency、image-tools、release CI | 変更後に `scripts/check.sh` と対象 workflow を確認 |

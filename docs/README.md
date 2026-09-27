# ドキュメント

初めての方は [プロジェクト概要](../README.md) と [対応状況](STATUS.md) から確認してください。

## 試す・作る

| 目的 | 手順 |
|---|---|
| ゲーム・診断サンプルのソースを探す | [サンプル一覧](../samples/README.md) |
| Windowsでサンプルを操作する | [Windowsで試す](WINDOWS.md) |
| Windowsのboundedネイティブテストを実行する | [Windows test interface](WINDOWS-TEST-INTERFACE.md) |
| Linuxでビルドする | [Linuxスタック](LINUX.md)、[libretro検証フロントエンド](../targets/libretro/README.md) |
| Raspberry Pi 2 / Pi 4で使う | [Linux SBC向け配布・実機確認](LINUX-SBC.md) |
| Windows/MSVC で確認する | [Windowsで試す](WINDOWS.md)、[Windowsビルド詳細](WINDOWS-REFERENCE.md) |
| マイコンを組んで動かす | [基板の選択・配線](SETUP.md)、[ファームウェアビルド](BUILDING.md) |
| PS Vita向けにビルドする | [libretroコア](../targets/libretro/README.md) |
| Javaアプリを開発する | [MIDlet開発環境](MIDLET-DEVELOPMENT.md)、[ゲーム開発](MIDLET-GAME-DEVELOPMENT.md) |
| 診断MIDletで入力・画面・音声・保存を確認する | [診断手順](DIAGNOSTICS.md) |
| コンテナを作る・使う | [MIDletコンテナ](../docker/midlet/README.md) |
| 用意したJARでマイコン用イメージを作る | [カスタムイメージ](CUSTOM-IMAGE.md) |

## 仕様・開発者向け資料

- [基板ごとの機能と組み合わせの制約](FEATURES.md)

- [PCと実機の検証範囲](DESKTOP.md)
- [メモリ](MEMORY.md)、[フォント](FONT.md)、[入力・キーパッド](KEYPAD.md)
- [移植層](PORTING.md)、[phoneMEソースへの変更](PHONEME-CHANGES.md)
- [Windowsビルドの詳細](WINDOWS-REFERENCE.md)
- [音声の仕様・実機検証](AUDIO.md)、[JITの調査](JIT.md)
- [ビルド成果物の比較](BUILD-COMPARISON.md)、[配布パッケージの作り方](RELEASE.md)、[配布構成](DISTRIBUTION.md)
- [VitaSDK の版と設定](VITASDK.md)
- [貢献・文書更新のルール](../CONTRIBUTING.md)

## 文書の使い分け

対応状況は `STATUS.md`、配線と書き込みは `SETUP*.md`、メモリ条件は `MEMORY.md`、
フォント寸法は `FONT.md` がそれぞれの基準です。ほかの文書はこれらを繰り返さずリンクします。

## 保守者向けリポジトリ map

| パス | 責務 | 変更時の入口 |
|---|---|---|
| `cldc/`, `midp/`, `pcsl/`, `preverifier/` | phoneME の VM、クラスライブラリ、preverifier | [phoneME の変更](PHONEME-CHANGES.md)、[移植層](PORTING.md) |
| `javacall/configuration/` | ターゲットごとの port 設定・ビルド定義 | [移植層](PORTING.md) |
| `javacall/implementation/` | 複数ターゲットで共有する native capability | [移植層](PORTING.md) |
| `targets/common/` | AMS、入力などの共通 frontend 実装 | [移植層](PORTING.md)、[対応状況](STATUS.md) |
| `targets/rp2350/`, `targets/esp32s3/`, `targets/libretro/` | ボード固有の event loop、表示、入力、音声、保存 | 各ターゲット README、`SETUP*.md` |
| `scripts/` | ビルド、コンテンツ生成、イメージ生成、配布検証 | [ビルド](BUILDING.md)、[配布パッケージ](RELEASE.md) |
| `tools/make-image.py`、`tests/test_make_image.py` | 配布済み image-kit の JAR 差し替えと検証 | [カスタムイメージ](CUSTOM-IMAGE.md) |
| `samples/` | ゲーム・診断・最小サンプルと外部JARの入力先 | [サンプル一覧](../samples/README.md)、[MIDlet 開発](MIDLET-DEVELOPMENT.md) |
| `profiles/` | MIDP以外のJava APIプロファイル用の案内。サンプルではない | [プロファイル](../profiles/README.md) |
| `.github/workflows/` | consistency、image-tools、release CI | 変更後に `scripts/check.sh` と対象 workflow を確認 |

実機の確認値は `docs/STATUS.md`、配線と書き込みは `docs/SETUP-PICO2.md` などのセットアップ文書、機能の組み合わせは
`docs/FEATURES.md` を更新します。実装を変更したら、対応するビルドスクリプトとこの map の入口を
同時に確認してください。

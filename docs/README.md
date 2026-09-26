# ドキュメント

初めての方は [プロジェクト概要](../README.md) と [対応状況](STATUS.md) から確認してください。

## 試す・作る

| 目的 | 手順 |
|---|---|
| Windowsでサンプルを操作する | [Windowsで試す](WINDOWS.md) |
| Windowsのboundedネイティブテストを実行する | [Windows test interface](WINDOWS-TEST-INTERFACE.md) |
| Linuxでビルドする | [Linuxスタック](LINUX.md)、[libretro検証フロントエンド](../targets/libretro/README.md) |
| Raspberry Pi 2 / Pi 4で使う | [Linux SBC向け配布・実機確認](LINUX-SBC.md) |
| ソース移行候補を別環境で検証する | [Windows/MSVC](VALIDATE-MIGRATION-WINDOWS.md)、[ARM64 Linux/armhf](VALIDATE-MIGRATION-ARM64.md) |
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
- [移植層](PORTING.md)、[phoneMEソースへの変更](PHONEME-CHANGES.md)、[履歴移行](SOURCE-MIGRATION.md)
- [Windowsビルドの詳細](WINDOWS-REFERENCE.md)
- [音声の仕様・実機検証](AUDIO.md)、[JITの調査](JIT.md)
- [ビルド成果物の比較](BUILD-COMPARISON.md)、[配布パッケージの作り方](RELEASE.md)、[配布構成（初回リリース）](DISTRIBUTION.md)
- [VitaSDK の版と迂回箇所](VITASDK.md)
- [貢献・文書更新のルール](../CONTRIBUTING.md)

## 過去の記録

[公開前の確認記録](PUBLICATION-NOTES.md) は過去時点の調査です。現在のセットアップ手順や
作業優先順位には使用せず、必要な変更理由は旧Git履歴と関連PRから確認してください。

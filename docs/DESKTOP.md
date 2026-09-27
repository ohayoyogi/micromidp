# PC での検証と実機での検証

PC では MIDlet の反復開発を行い、実機では機器固有の表示・入力・性能を確認します。

| 環境 | 用途 | 手順 |
|---|---|---|
| Windows Win32 フロントエンド | ウィンドウでサンプルを操作する | [Windows で試す](WINDOWS.md) |
| Linux ヘッドレスフロントエンド | 起動・描画・スクリプト入力を検証する | [Linux スタック](LINUX.md)、[libretro](../targets/libretro/README.md) |
| MIDlet コンテナ | コンパイル・preverify。実行器を含む対応構成では描画画像も生成 | [コンテナ](../docker/midlet/README.md) |
| 実機 | 配線・ボタン・画面・保存・性能の確認 | [基板セットアップ](SETUP.md) |

Linux のヘッドレス実行とデスクトップ RetroArch での対話操作は別の確認項目です。
armhf 版 RetroArch 1.14.0 では実行確認済みです。確認範囲は [STATUS.md](STATUS.md) を参照してください。

## Windows と実機の違い

phoneME の Java API やソフトウェア描画処理には共通部分がありますが、
Windows は上流の Win32 移植層を使い、マイコンはこのプロジェクトの移植層を使います。
PC での成功だけでは実機互換性を保証できません。

- フォント：Windows は GDI を使用します。実機側の寸法と対応文字は [FONT.md](FONT.md) を参照。
- 入力：PC のキー割り当てと、実機のボタン・数字キー構成をそれぞれ確認します。
- 画面：Windows は 240×320（横向き 320×240）です。176×220 は libretro 検証フロントエンドと実機で確認します。
- メモリ・速度・周辺機器：最終的に対象の実機で確認します。

ゲーム開発の手順は [MIDlet 開発環境](MIDLET-DEVELOPMENT.md) と
[ゲーム開発ガイド](MIDLET-GAME-DEVELOPMENT.md) を参照してください。

# 公開前に確認したい点

2026-09-03 に MIDlet 開発環境を作るためリポジトリを読んだ際の記録。
直ちに不具合という意味ではなく、一般公開前に意図を確認したい項目である。

## リポジトリに含まれている生成画像

`targets/libretro/frame.ppm` は 370×210 のテスト実行による生成画像に見え、約 225KB ある。
ソースや固定テスト fixture なら説明を添え、単なる実行結果なら削除して `.gitignore` の対象に
するのが自然である。現時点では用途を断定できないため変更していない。

## コンテナ公開手順が個人アカウントを既定にする

`scripts/publish-midlet-image.sh` と OCI label は `ohayoyogi` の GitHub/GHCR を既定値にしている。
個人リポジトリとして公開するなら自然だが、organization へ移す可能性があるなら、リポジトリ
URL とイメージ名をリリース時に一括で検査・置換できるようにしたい。

また、2026-09-03 の匿名 pull は `403 Forbidden` になった。README の最短手順は公開 package を
前提にしているため、GitHub Packages の package settings で visibility を public にしてから
外部環境で再確認する必要がある。devcontainer は、この問題が解消するまではローカルで作る
`micromidp/midlet:latest` を既定にしている。

## 公開イメージの再現性

devcontainer は用途が明示された `compile-amd64` / `full-arm64` タグを選ぶが、タグ自体は
更新可能である。安定した共同開発を始める時点で、検証済みイメージの digest を記録するか、
バージョン付きタグを発行するのが望ましい。

## 公開プロジェクトの入口

ライセンスと英語 README はある一方、`CONTRIBUTING.md`、`SECURITY.md`、issue/PR template は
まだない。外部コントリビューションを受けるなら、対応ターゲット、必須の `scripts/check.sh`、
実機確認とビルド確認を区別する規則を `CONTRIBUTING.md` にまとめると参加者が迷いにくい。

## 生成物と取得物の境界

`.gitignore` は `vendor/`、`build/`、`out/`、第三者 MIDlet を適切に除外している。ただし
ローカルの作業ツリーには多数の firmware、jar、SDK clone が存在するため、公開前には必ず
クリーン clone でドキュメント検査とコンテナ作成を試すべきである。これにより、無視された
ローカル資材へ偶然依存していないことも確認できる。

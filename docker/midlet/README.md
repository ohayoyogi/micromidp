# MIDlet コンテナ

Java ソースをコンパイルし、preverify 済みの MIDlet JAR を生成します。
実行器を含む対応構成では、ヘッドレス実行で起動と描画を検査し PNG を出力できます。
PC 上で画面を操作したい場合は [Windows の手順](../../docs/WINDOWS.md) を使用してください。

## 前提条件

以下は Linux の Bash で、リポジトリのルートから実行します。

- Docker、Git、GNU Make
- phoneME のソースと CLDC/MIDP クラスライブラリのビルド成果物
- ヘッドレス実行には、対応 CPU のフロントエンドとランタイム

コンテナ作成前に [Linux スタック](../../docs/LINUX.md) をビルドしてください。
クラスライブラリだけであれば、既存の RP2350 ビルド成果物も利用できます。
公開イメージの取得可否に依存しないよう、以下はローカルでイメージを作る手順です。

## 1. イメージを作る

```sh
scripts/build-midlet-image.sh
```

`micromidp/midlet:latest` がローカルに作られます。
`missing ...classes.zip` で止まる場合は、先に phoneME のビルドが完了しているか確認してください。

## 2. サンプルをコンパイルする

```sh
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/work" \
  micromidp/midlet Hello samples/hello-midlet/src
```

成功すると `out/Hello.jar` が生成されます。
自分のソースを使う場合は、`Hello` を出力名、`samples/hello-midlet/src` を
リポジトリ内のソースディレクトリに置き換えます。
**このコマンドは Java ソース用です。既存 JAR のパスは渡せません。**

MIDlet クラスが複数ある場合は `-e MIDLET_CLASS=com.example.MainMIDlet` を
イメージ名の前に追加してください。`--user` はホスト上の出力ファイルの所有者を合わせる指定です。

## 3. ヘッドレス実行する場合

実行器の同梱と CPU 条件が別途必要です。

| 構成 | 利用範囲 |
|---|---|
| compile-amd64 | コンパイル・preverify。ヘッドレス実行は含まない |
| full-arm64 | armhf を実行できる ARM64 Linux 向け。対応する実行器・ランタイムが必要 |
| x86_64 上の i386 スタック | ホスト側の実行確認あり。コンテナ内の実行対応とは別 |

対応する ARM 環境では、Linux スタックに加えてフロントエンドを作り、
その後にコンテナイメージを再作成します。

```sh
make -C targets/libretro frontend
scripts/build-midlet-image.sh
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/work" \
  micromidp/midlet Hello samples/hello-midlet/src --run
```

成功の目安は終了コード 0、`install OK`、`start OK`、1 以上の描画フレーム数です。
`out/Hello-frame150.png` も開き、期待する画面であることを確認してください。
失敗画面も描画されるため、フレーム数だけでは成功と判断できません。

実行器が同梱されていない、または CPU が対応していない場合は `--run` を利用できません。
Linux ホスト側の検証方法は [libretro の手順](../../targets/libretro/README.md) を参照してください。

## 開発と実機への持ち込み

- [Dev Containers での開発](../../docs/MIDLET-DEVELOPMENT.md)
- [基板のセットアップ](../../docs/SETUP.md)
- [対応 API と制約](../../docs/STATUS.md)

配布イメージのタグと CI での作成手順は [MIDlet 開発環境](../../docs/MIDLET-DEVELOPMENT.md) にあります。

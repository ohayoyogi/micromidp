# MIDletコンテナ

Javaソースをコンパイルし、preverify済みのMIDlet JARを生成します。
実行器を含む対応構成では、ヘッドレス実行で起動と描画を検査しPNGを出力できます。
PC上で画面を操作したい場合は [Windowsの手順](../../docs/WINDOWS.md) を使用してください。

## 前提条件

以下はLinuxのBashで、リポジトリのルートから実行します。

- Docker、Git、GNU Make
- phoneMEのソースとCLDC/MIDPクラスライブラリのビルド成果物
- ヘッドレス実行には、対応CPUのフロントエンドとランタイム

コンテナ作成前に [Linuxスタック](../../docs/LINUX.md) をビルドしてください。
クラスライブラリだけであれば、既存のRP2350ビルド成果物も利用できます。
公開イメージの取得可否に依存しないよう、以下はローカルでイメージを作る手順です。

## 1. イメージを作る

```sh
scripts/build-midlet-image.sh
```

`micromidp/midlet:latest` がローカルに作られます。
`missing ...classes.zip` で止まる場合は、先にphoneMEのビルドが完了しているか確認してください。

## 2. サンプルをコンパイルする

```sh
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/work" \
  micromidp/midlet Hello examples/hello-midlet/src
```

成功すると `out/Hello.jar` が生成されます。
自分のソースを使う場合は、`Hello` を出力名、`examples/hello-midlet/src` を
リポジトリ内のソースディレクトリに置き換えます。
**このコマンドはJavaソース用です。既存JARのパスは渡せません。**

MIDletクラスが複数ある場合は `-e MIDLET_CLASS=com.example.MainMIDlet` を
イメージ名の前に追加してください。`--user` はホスト上の出力ファイルの所有者を合わせる指定です。

## 3. ヘッドレス実行する場合

実行器の同梱とCPU条件が別途必要です。

| 構成 | 利用範囲 |
|---|---|
| compile-amd64 | コンパイル・preverify。ヘッドレス実行は含まない |
| full-arm64 | armhfを実行できるARM64 Linux向け。対応する実行器・ランタイムが必要 |
| x86_64上のi386スタック | ホスト側の実行確認あり。コンテナ内の実行対応とは別 |

対応するARM環境では、Linuxスタックに加えてフロントエンドを作り、
その後にコンテナイメージを再作成します。

```sh
make -C targets/libretro frontend
scripts/build-midlet-image.sh
docker run --rm --user "$(id -u):$(id -g)" -v "$PWD:/work" \
  micromidp/midlet Hello examples/hello-midlet/src --run
```

成功の目安は終了コード0、`install OK`、`start OK`、1以上の描画フレーム数です。
`out/Hello-frame150.png` も開き、期待する画面であることを確認してください。
失敗画面も描画されるため、フレーム数だけでは成功と判断できません。

実行器が同梱されていない、またはCPUが対応していない場合は `--run` を利用できません。
Linuxホスト側の検証方法は [libretroの手順](../../targets/libretro/README.md) を参照してください。

## 開発と実機への持ち込み

- [Dev Containersでの開発](../../docs/MIDLET-DEVELOPMENT.md)
- [基板のセットアップ](../../docs/SETUP.md)
- [対応APIと制約](../../docs/STATUS.md)

配布イメージのタグとCIでの作成手順は [MIDlet開発環境](../../docs/MIDLET-DEVELOPMENT.md) にあります。

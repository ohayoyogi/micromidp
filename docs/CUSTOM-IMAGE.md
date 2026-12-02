# マイコンで自分の JAR を動かす

対応するファームウェアの配布物にある `image-kit/` を使うと、ファームウェアを
再コンパイルせず、自分の JAR を入れた UF2／BIN を作れます。PC 側で必要なのは
[uv](https://docs.astral.sh/uv/getting-started/installation/) だけです。
Java、C コンパイラ、Pico SDK、ESP-IDF は JAR の差し替えには不要です。

## 用意するもの

- 接続するボード・液晶・入力構成に合うパッケージと、その中の `image-kit/`
- CLDC 1.0／1.1・MIDP 2.0 向けの preverify 済み JAR
- uv。初回は Python 3.12 と `littlefs-python==0.19.0` を取得するためネット接続が必要

Python のビルド済みパッケージを使います。対象は Windows x64／ARM64、macOS Intel／Apple Silicon、
Linux glibc x64／ARM64 です。その他の環境で対応 wheel がなければエラーで止まり、
コンパイラの導入やソースビルドは行いません。取得済みの依存は uv のキャッシュを利用できます。

`--jar` には KDDI の `.kjx` も渡せます。`USE_KDDIP=true` で作成したキットでは元の `.kjx` を格納し、基板で初回インストールします。KDDIP を含まない標準キットでは、PC 側で抽出した JAR を検査・格納します。KDDIP 対応ファームウェアの作り方は [KJX コンテナ](KJX.md) を参照してください。

通常の Java SE 用 JAR や DoJa のアプリには対応しません。KDDI 独自 API を使うアプリには KDDIP 対応キットが必要です。
JAR のマニフェストと CLDC StackMap の有無を簡易検査しますが、API・メモリの互換性や
ゲームの動作を保証する検査ではありません。対応範囲はリポジトリの `docs/STATUS.md` を参照してください。

`image-kit/image.json` がない古い配布物はこの手順では利用できません。
対応する新しいパッケージを使用してください。既存 UF2 だけから素材を推測することはしません。
ESP32-S3 は GPLv2 と ESP-IDF の Apache License 2.0 が非互換のため、バイナリ再配布の対象外です。
最初の一度はソースから
作った検証用パッケージを使い、その後の JAR 差し替えには開発環境を必要としません。

## イメージを作る

パッケージを展開し、そのフォルダで端末を開きます。以下は Windows の PowerShell、
macOS、Linux で同じコマンドです。JAR のパスに空白があれば引用符で囲んでください。
`image-kit/` 内は変更せず、出力はその外に置きます。

Pico 2 など RP2350 の場合:

```text
uv run --python 3.12 --no-build image-kit/tools/make-image.py --base image-kit --jar MyGame.jar --output custom.uf2
```

ESP32-S3 の場合:

```text
uv run --python 3.12 --no-build image-kit/tools/make-image.py --base image-kit --jar MyGame.jar --output custom.bin
```

既存の出力ファイルは上書きしません。再実行時は別の出力名を指定するか、以前の出力を移動してください。
チェックサムが一致しない、JAR が不適切、格納容量が足りない場合はエラーで止まります。
`image-kit` は元のパッケージから一式を使い、ほかのボードのファイルを混ぜないでください。

生成されるイメージには指定した JAR だけを入れます。AMS 構成では管理画面にそのアプリが登録されます。
画面・音声・ヒープなどのファームウェア設定は元の構成のままです。

## 書き込む

**書き込みにより、インストール済みアプリとセーブデータ（RMS）は初期化されます。**
生成コマンド自体は接続した機器へ書き込みません。

- RP2350: BOOTSEL を押しながら USB 接続し、表示されたドライブへ `custom.uf2` をコピーします。
- ESP32-S3: 元のパッケージの書き込み手順でファイル名を `custom.bin` に置き換え、アドレス `0x0` に書き込みます。
  ボードやポートの指定も元の手順に従ってください。イメージ生成と USB 書き込みの環境要件は別です。

## 開発者向けの補足

開発時も同じ Python 処理で littlefs を生成します。従来のホスト用 `mklfs.c` のコンパイルは不要です。
ファームウェア本体のビルドには従来のクロスコンパイラ等が引き続き必要です。

`scripts/package-release.sh` は新しいソースから作る Pico 2／ESP32-S3 検証用パッケージに
`image-kit/` を同梱します。RP2350 の通常開発時は、未使用の出力先を指定して素材を保存できます:

```sh
VKVM_IMAGE_KIT="$PWD/out/my-image-kit" VKVM_BOARD=pico2 scripts/make-rp2350-image.sh out/planetjump.jar
```

littlefs は公開 wheel の C 実装を Python から利用し、形式 2.1・ブロック 4096 バイトなどの設定を
ファームウェアと揃えています。ESP32-S3 のキットは、そのビルドで使った Espressif 公式
`spiffsgen.py`、ライセンス、SPIFFS 設定を保持し、利用時に別の版をダウンロードしません。
ESP-IDF 一式を配布ツールの依存にする必要はありません。

Python 側のテストは `tests/test_make_image.py`、OS 別の CI は `.github/workflows/image-tools.yml` です。
PC 上のイメージ検証と実機での起動確認は別です。

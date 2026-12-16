# MIDlet 開発環境

Java ソースをコンパイルし、preverify して、microMIDP 上での起動・描画まで同じ条件で確認するための開発コンテナ環境です。
既存のゲームや診断サンプルを参考にする場合は [サンプル一覧](../samples/README.md) を参照してください。

## 含まれるもの

| 資材 | 用途 |
|---|---|
| Eclipse Temurin JDK 8 | CLDC が要求する `-source 1.3 -target 1.1` でのコンパイル |
| phoneME の CLDC 1.1 / MIDP 2.0 クラスライブラリ | 実機と同じ API に対する `bootclasspath` |
| phoneME `preverify` | CLDC 用 `StackMap` 属性の付加 |
| `midletc` | コンパイル・preverify・manifest・JAR 生成の一括実行 |
| `midletrun` | インストール・起動・描画フレームのヘッドレス検査と PNG 出力 |
| Git、curl、ripgrep、jq、tree | 調査・開発用の基本ツール |
| ShellCheck | アプリごとのビルドスクリプト検査 |

Pico SDK、ESP-IDF、VitaSDK や組み込み向け C/C++ クロスコンパイラは含みません。ファームウェアをビルドする場合は [ファームウェアのビルド](BUILDING.md) を参照してください。

## VS Code / Dev Containers で使う

Docker と VS Code の Dev Containers 拡張を用意し、最初にローカルでベースイメージを作成します。

```sh
scripts/build-midlet-image.sh
```

このスクリプトは、ビルド済みの phoneME から CLDC / MIDP のクラス zip とヘッドレス実行器を集め、preverifier のソースおよび `midletc` / `midletrun` を Docker build context へ配置します。前提となる phoneME のビルド手順は [MIDlet コンテナ](../docker/midlet/README.md) を参照してください。

続いて VS Code でリポジトリを開き、`Dev Containers: Reopen in Container` を実行します。初回作成の最後に `samples/hello-midlet` のコンパイルと preverify が通れば準備完了です（スモークテスト用の JAR は `/tmp` で削除するため作業ツリーを汚しません。コンテナ内は非 root の `ubuntu` ユーザーで動作します）。

`postCreateCommand` は開発環境自体の健全性のみを検査し、個別ゲームのテストは実行しません。各ゲームのテストは作業時や CI から明示的に実行します。

既定ではローカル作成した `micromidp/midlet:latest` を使います。GHCR の公開パッケージを匿名 pull できる状態であれば、ホスト構成に合う公開イメージも選択できます。

```sh
# x86-64: コンパイルと preverify
export MICROMIDP_MIDLET_IMAGE=ghcr.io/ohayoyogi/micromidp-midlet:compile-amd64

# arm64 Linux: コンパイル、preverify、ヘッドレス実行
export MICROMIDP_MIDLET_IMAGE=ghcr.io/ohayoyogi/micromidp-midlet:full-arm64
```

`compile-amd64` イメージには armhf 実行器を含まないため `--run` は使えません。タグと制約の詳細は [MIDlet コンテナ](../docker/midlet/README.md) を参照してください。

## Dockerfile を直接使う

VS Code を使用しない場合は、同じ Dockerfile を直接ビルド・実行できます。

```sh
scripts/build-midlet-image.sh
docker build -t micromidp-dev -f .devcontainer/Dockerfile .
docker run --rm -it --user "$(id -u):$(id -g)" \
  -v "$PWD:/workspaces/micromidp" micromidp-dev
```

arm64 Linux で公開イメージをベースにする場合:

```sh
docker build -t micromidp-dev -f .devcontainer/Dockerfile \
  --build-arg MIDLET_IMAGE=ghcr.io/ohayoyogi/micromidp-midlet:full-arm64 .
```

## GitHub Actions でのイメージ作成

`.github/workflows/devcontainer.yml` は 1 つのジョブ内で次を順に実行します。

1. 追跡済み phoneME ソースから RP2350 経路で CLDC / MIDP クラスライブラリを生成
2. `micromidp-midlet` の amd64 compile-only イメージを作成
3. そのローカルイメージを `FROM` にして devcontainer イメージを作成
4. サンプル MIDlet による環境スモークテストを実行
5. 対象ファイルが変わった `main` への push のときだけ、両イメージを GHCR へ push

同じジョブにまとめることで、2 で作成したローカルイメージを 3 から直接参照できます。
Docker・SDK の構成や Hello MIDlet などの検証対象を変える PR と、Actions 画面からの手動実行は、ビルドと検証だけを行い、GHCR のタグは更新しません。

公開タグ:

```text
ghcr.io/<owner>/micromidp-midlet:compile-amd64
ghcr.io/<owner>/micromidp-midlet:sha-<commit>
ghcr.io/<owner>/micromidp-devcontainer:amd64
ghcr.io/<owner>/micromidp-devcontainer:sha-<commit>
```

- 単一アーキテクチャ構成のため、別 CPU でも動くと誤解させないよう `latest` タグは発行しません。
- 一般利用者が匿名 pull できるようにするには、初回 push 後に GitHub の package settings で visibility を public に設定します。
- 標準ランナー（x86-64）では armhf 実行器を含めないため、CI が検証するのはコンパイルと preverify まで（`--run` は対象外）です。ヘッドレス実行を含む `full-arm64` は arm64 / self-hosted ランナー用ジョブを追加した段階で統合します。

## MIDlet をビルド・確認する

ソースを 1 つのディレクトリに置き、出力名とソースディレクトリを指定します。

```sh
midletc Hello samples/hello-midlet/src
# → out/Hello.jar
```

ヘッドレス実行器を含むイメージでは、`--run` を付けるとインストール・起動・描画まで一括検査できます。

```sh
midletc Hello samples/hello-midlet/src --run
# → out/Hello.jar と out/Hello-frame150.png
```

パッケージ階層がある場合も再帰的に収集します。複数の MIDlet クラスを含む場合は環境変数で明示します。

```sh
MIDLET_CLASS=com.example.MainMIDlet MIDLET_VENDOR=Example \
  midletc MyGame path/to/src --run
```

生成物は `out/` に出力され Git からは無視されます。実機ファームウェアへ同梱する場合は、完成した JAR を `samples/prebuilt/` に配置し、`scripts/build-content.sh` と各ターゲットのイメージ作成手順を実行してください（ビルド不要の差し替え手順は [カスタムイメージ](CUSTOM-IMAGE.md) を参照）。

## 完了時の確認項目

MIDlet を更新した際は、コマンドの終了コードと次の 3 項目をすべて確認してください。

```text
install  OK
start    OK
frames   1以上
```

出力された PNG も目視し、ランタイムのエラー画面や画面外描画になっていないことを確認します。実機制約・未実装 API・画面・入力・フォント・音声の仕様は、[対応状況](STATUS.md)、[フォント仕様](FONT.md)、[キーパッド仕様](KEYPAD.md)、[音声仕様](AUDIO.md) を参照してください。

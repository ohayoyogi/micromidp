# MIDlet 開発環境

既存のゲームや診断を参考にする場合は、[サンプル一覧](../samples/README.md)からソースを選びます。

このリポジトリには、複数の人やコーディングエージェントが同じ条件で MIDlet を作るための
devcontainer がある。ファームウェアを作る環境ではなく、**Java アプリをコンパイルし、
preverify し、この移植上で起動・描画まで確認する環境**である。

## 含まれるもの

| 資材 | 用途 |
|---|---|
| Eclipse Temurin JDK 8 | CLDC が要求する `-source 1.3 -target 1.1` でコンパイル |
| phoneME の CLDC 1.1 / MIDP 2.0 クラスライブラリ | 実機と同じ API に対する `bootclasspath` |
| phoneME `preverify` | CLDC 用 `StackMap` をクラスへ付加 |
| `midletc` | コンパイル、preverify、manifest、jar 作成を一括実行 |
| `midletrun` | install/start/描画フレームをヘッドレス検査し PNG を出力 |
| Git、curl、ripgrep、jq、tree | エージェントが通常使う最小限の調査ツール |
| ShellCheck | ゲームごとのビルドスクリプト検査 |

Pico SDK、ESP-IDF、VitaSDK と組み込み C/C++ のクロスコンパイラは含めない。それらは
ファームウェアの開発用で、MIDlet の反復開発には不要である。ファームウェアを作る場合は
[ファームウェアビルド](BUILDING.md) のターゲット別手順を使う。

## VS Code / Dev Containers で使う

Docker と VS Code の Dev Containers 拡張を用意する。最初に、このリポジトリが持つ資材を
集めたベースイメージを一度作る。

```sh
scripts/build-midlet-image.sh
```

このスクリプトは、既にビルドした phoneME から CLDC/MIDP クラス zip とヘッドレス実行器を
集め、preverifier のソースとこのリポジトリの `midletc` / `midletrun` を Docker build context
へ配置する。前提となる phoneME の作成方法は
[docker/midlet/README.md](../docker/midlet/README.md) にある。

続いてリポジトリを開き、`Dev Containers: Reopen in Container` を実行する。初回作成の最後に
`samples/hello-midlet` のコンパイルと preverify が成功すれば環境の準備完了。smoke test の
jar は `/tmp` で削除するため、checkout を汚さない。コンテナ内では非 root の `ubuntu`
ユーザーを使い、複数エージェントがホスト側に root 所有ファイルを残すことを防ぐ。

`postCreateCommand` は開発環境だけを検査し、特定ゲームのテストは実行しない。各ゲームの
ロジックテストと実行テストは、そのゲームの作業時またはCIから明示的に呼び出す。

既定では上のスクリプトが作る `micromidp/midlet:latest` を使う。GHCR パッケージが匿名で
pull できる設定になった後は、ホストに合う公開イメージを選ぶこともできる。

```sh
# x86-64: コンパイルと preverify
export MICROMIDP_MIDLET_IMAGE=ghcr.io/ohayoyogi/micromidp-midlet:compile-amd64

# arm64 Linux: コンパイル、preverify、ヘッドレス実行
export MICROMIDP_MIDLET_IMAGE=ghcr.io/ohayoyogi/micromidp-midlet:full-arm64
```

`compile-amd64` は MIDlet の作成と preverify ができるが、CPU の異なる armhf 実行器を
動かせないため `--run` は使えない。タグと制約の詳細は
[docker/midlet/README.md](../docker/midlet/README.md) にある。

## Dockerfile を直接使う

devcontainer を使わないエージェントにも同じ Dockerfile を渡せる。

```sh
scripts/build-midlet-image.sh
docker build -t micromidp-dev -f .devcontainer/Dockerfile .
docker run --rm -it --user "$(id -u):$(id -g)" \
  -v "$PWD:/workspaces/micromidp" micromidp-dev
```

arm64 Linux では次のようにベースを選ぶ。

```sh
docker build -t micromidp-dev -f .devcontainer/Dockerfile \
  --build-arg MIDLET_IMAGE=ghcr.io/ohayoyogi/micromidp-midlet:full-arm64 .
```

## GitHub Actions で両方のイメージを作る

`.github/workflows/devcontainer.yml` は、一つのjob内で次を順に行う。

1. 追跡済みphoneMEソースから、RP2350経路でCLDC/MIDPクラスライブラリを生成
2. `micromidp-midlet` のamd64 compile-onlyイメージを作成
3. そのローカルイメージをFROMにしてdevcontainerを作成
4. サンプルMIDletによる環境smoke testを実行
5. PR以外では両イメージをGHCRへpush

同じjobに置く理由は、2で作った未公開イメージを3がDocker daemonから直接参照できるため。
先にGHCR packageを用意する必要はない。PRでは外部から渡されたコードへpackage書き込み権限を
与えず、ビルドと検証だけを行う。

公開タグは次のとおり。

```text
ghcr.io/<owner>/micromidp-midlet:compile-amd64
ghcr.io/<owner>/micromidp-midlet:sha-<commit>
ghcr.io/<owner>/micromidp-devcontainer:amd64
ghcr.io/<owner>/micromidp-devcontainer:sha-<commit>
```

まだ単一アーキテクチャなので、別CPUでも使えると誤解させる`latest`は発行しない。

workflowが初めて作ったpackageはリポジトリと関連付けられ、`GITHUB_TOKEN` と
`packages: write` でpushする。一般の利用者が匿名pullするには、作成後にGitHubのpackage
settingsでvisibilityをpublicにする必要がある。

標準runnerはx86-64なので、このworkflowのベースにはarmhfヘッドレス実行器を含めない。
したがってCIで確認するのはサンプルのコンパイルとpreverifyまでで、`--run` は行わない。
個々のMIDletのロジックテストとJAR/JAD生成はアプリ側のworkflowが担当する。ヘッドレス実行を
含む`full-arm64`は、arm64/self-hosted runner用の別jobを追加してから同じmanifestへ統合する。

## MIDlet を作る

ソースを一つのディレクトリに置き、出力名とそのディレクトリを渡す。

```sh
midletc Hello samples/hello-midlet/src
# out/Hello.jar
```

実行器を含むイメージなら、install、start、描画まで検査できる。

```sh
midletc Hello samples/hello-midlet/src --run
# out/Hello.jar と out/Hello-frame150.png
```

パッケージ名があっても再帰的にソースを収集する。MIDlet クラスを複数含む場合は明示する。

```sh
MIDLET_CLASS=com.example.MainMIDlet MIDLET_VENDOR=Example \
  midletc MyGame path/to/src --run
```

生成物は `out/` に置かれ、Git からは無視される。実機のファームウェアへ同梱するときだけ、
完成した jar を `samples/prebuilt/` に置き、既存の `scripts/build-content.sh` と各ターゲットの
イメージ作成手順を使う。

## エージェントへの完了条件

ゲームの見た目だけでなく、コマンドの終了コードと次の三項目を確認する。

```text
install  OK
start    OK
frames   1以上
```

出力 PNG も開いて、失敗画面や画面外描画でないことを確認する。実機制約、未実装 API、
画面・入力・フォントの現状は [docs/STATUS.md](STATUS.md)、[docs/FONT.md](FONT.md)、
[docs/KEYPAD.md](KEYPAD.md)、[docs/AUDIO.md](AUDIO.md) を参照する。

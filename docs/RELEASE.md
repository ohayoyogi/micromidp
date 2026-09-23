# 配布パッケージの作り方

ビルド環境の無い人が試せる配布物を、1 つのコミットから作ります。

```sh
JDK8=/path/to/jdk8 PICO_SDK_PATH=/path/to/pico-sdk scripts/package-release.sh pico2
# 特定のコミットやタグから作る場合
JDK8=... PICO_SDK_PATH=... scripts/package-release.sh --rev <commit> pico2
```

出力は `out/release/` に置かれます。

| ファイル | 内容 |
|---|---|
| `micromidp-<version>-<config>.zip` | 配布物 |
| `micromidp-<version>-<config>.zip.sha256` | 配布物のチェックサム |

`<version>` の既定値は、そのコミットに対する `git describe --tags --always` の結果です。
`MICROMIDP_VERSION` で上書きできます。

## 構成

| 構成 | 内容 |
|---|---|
| `pico2` | Raspberry Pi Pico 2、ILI9341、音声なし、単体 MIDlet（PlanetJump） |

各構成の値（ビルドに渡す設定と、ファームウェアが持つべき実効値）は
`scripts/package-release.sh` の冒頭の定義が正です。
どの構成を配布対象にするかは [配布構成（#63）](https://github.com/ohayoyogi/micromidp/issues/63) で決めます。

## このスクリプトが保証すること

- **ビルド元は指定したコミットだけです。** `git worktree` でそのコミットを取り出し、
  CLDC と MIDP のビルドディレクトリも専用のものを使います。
  コミットしていない編集も、以前のビルドの古い生成物も入りません。
- **実効値を配布構成と照合します。** ファームウェアのソース（`main.c`、`panel.c`）を
  ビルド自身のフラグでプリプロセスし、起動バナーと同じ値を読み取ります。
  1 つでも構成と違えば、パッケージを作らずに停止します。
- **ファームウェアが名乗るソースと、コミットが一致すること**を確かめます（`-dirty` があれば停止）。
- ビルド中に追跡対象のファイルが書き換えられた場合も停止します。

## 配布物の中身

| ファイル | 内容 |
|---|---|
| `micromidp-pico2.uf2` | 書き込み用イメージ |
| `planetjump.jar` | 同梱の MIDlet |
| `MANIFEST.txt` | コミット、実効値（`effective.*`）、MIDlet、ツールチェーンと依存物の版 |
| `SHA256SUMS` | 同梱ファイルのチェックサム |
| `README.txt` | 書き込み手順、操作、この構成の制限（雛形は `scripts/release/README-<config>.txt`） |
| `SOURCE.txt` | 対応するソースの入手先と再生成の方法（GPLv2） |
| `LICENSES/` | micromidp（GPLv2）、phoneME（`legal/`）、littlefs、pico-sdk、TinyUSB のライセンス |

## 依存物の版

littlefs は `v2.11.3` に固定し、毎回 clone します（`LITTLEFS_TAG` と `LITTLEFS_URL` で変更可能）。
pico-sdk は `PICO_SDK_PATH` のものを使い、その版を `MANIFEST.txt` に記録します。

**同じコミットから同じ構成を作り直せます。ただし、バイト単位で一致することまでは保証しません。**
zip の中身の並びとタイムスタンプはコミット時刻に固定してあるので、
差が出るとすればファイルそのものです。

同じコミットで 2 回作って比べた結果（2026-09-23、`pico2`、aarch64 ホスト）:

| 部分 | 結果 |
|---|---|
| uf2 のプログラム部分 | **一致** |
| `planetjump.jar` | 不一致。jar のエントリに作成時刻が入るため |
| uf2 のファイルシステム部分 | jar の違いの分だけ不一致（256 バイトのブロックで 12 個） |

## まだ無いもの

- Windows 単体版のパッケージ。Windows/MSVC 環境でのビルドが前提のため、この手順には含めていません
- CI からの自動生成
- 配布物そのものの動作確認。これは [#67](https://github.com/ohayoyogi/micromidp/issues/67) で行います

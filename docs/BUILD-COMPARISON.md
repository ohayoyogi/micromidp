# ビルド成果物を比較する

変更が出力を変えていないことを確かめる手順です。
設定の分割、ディレクトリの改名、コメントの追加のように、出力を変えないことが目的の変更で使います。
こうした変更では、成果物の比較が最も手間が少なく、確実な検査になります。

```sh
scripts/compare-builds.sh <before> <after>
```

ELF の実行形式と静的アーカイブを受け取り、`IDENTICAL` / `EQUIVALENT` / `DIFFERENT` のいずれかを返します。
終了コードが 1 になるのは `DIFFERENT` のときだけです。

## 基準の取りかた

`build/` に残っている成果物は基準にせず、比較する両方のソースから再生成した成果物を比べます。

```sh
git stash -u && git checkout main
scripts/build-phoneme-linux.sh
cp build/linux/armhf/midp/bin/arm/runMidlet /tmp/before
git checkout - && git stash pop
scripts/build-phoneme-linux.sh
scripts/compare-builds.sh /tmp/before build/linux/armhf/midp/bin/arm/runMidlet
```

シンボル名も比較すると、設定の変更とソースの変更を区別できます。
`compare-builds.sh` は、この場合にその旨を表示します。

## 判定の意味

| 判定 | 意味 | 対応 |
|---|---|---|
| `IDENTICAL` | バイト単位で同一 | そのまま |
| `EQUIVALENT` | サイズ・シンボル・セクション（アーカイブはメンバー）が一致し、残差が既知の範囲 | そのまま |
| `DIFFERENT` | 上記のどれかが異なる | 意図した変更か確認する |

`EQUIVALENT` になるのは次の 2 つの場合だけです。

1. アーカイブのヘッダだけが異なる（`ar` と `ranlib` が書く時刻・uid・gid）
2. 残差が 25 バイト以内（romizer の 5 バイトと、それを含めて計算される GNU build-id の 20 バイト）

どちらも下の「既知の非決定要因」に当たります。
これを超える差は `DIFFERENT` と判定します。

## 既知の非決定要因

通常のビルドでは、下の 3 つはビルドスクリプトが対処しているので、`IDENTICAL` になるのが正常です。
`EQUIVALENT` になった場合は、その環境で対処が効いていません。

### 1. `ar` / `ranlib` が時刻を書く

アーカイブのメンバーヘッダには mtime・uid・gid が入ります。
これは ar の仕様どおりの動作です。

ホストの `ar` は deterministic モードが既定なので、この差は現れません。
`arm-vita-eabi-ar` は既定が異なり、サイズとメンバーがすべて一致しても md5 が異なるアーカイブを作ります。

対処は `D` 修飾子（`ar -rcsD` / `ranlib -D`）で、次の 3 か所に入れています。

| 場所 | 対象 |
|---|---|
| `midp/build/common/makefiles/gcc.gmk` の `AR_FLAGS` / `CREATE_LIB` / `RANLIB` | スタック全体 |
| `scripts/mergelib` | Vita の 1 本化アーカイブ |
| `targets/libretro/Makefile` の `$(AR) rcsD` | コア自身のオブジェクト |

`D` は GNU binutils の拡張です。
`D` を持たない `ar` を使う環境では、`VKVM_AR_DETERMINISTIC=` を空にすると外せます（その場合、アーカイブは再現しなくなります）。

### 2. romizer がホストのアドレス由来のバイトを書く

romizer が生成する `build/<target>/midp/ROMImage.cpp`（リポジトリには含まない生成物）は、247,293 行のうち 5 行がビルドのたびに変わります。
いずれも `_rom_data_block_src` の `ROM_BL(...,BBBB)` で、次の性質があります。

- 5 か所の相対値は毎回同じ（`base+0, +8, +9, +9, +9`）
- base だけが変わる（3 回の測定で 191 → 128 → 98）

つまり乱数ではなく、ランダム化された 1 つのアドレスに由来します。
`setarch -R` の下で全消しビルドを 2 回行うと、`ROMImage.cpp`、`libjvm.a`、`runMidlet` がすべて一致することで確認しました。

対処は `scripts/lib/build-guard.sh` の `vkvm_reexec_deterministic` で、各ビルドスクリプトが自分自身を `setarch -R` の下で再実行します。

コンテナでは別の対処が必要です。
コンテナはホストの personality を継承せず、docker の既定の seccomp プロファイルは `personality` システムコールを拒否します（`setarch` はあっても `Operation not permitted` になります）。
`vkvm_docker_deterministic_init` が `--security-opt seccomp=unconfined` を付け、コンテナ内のコマンドにも `setarch -R` を前置します。

これは回避策で、原因の修正ではありません。
成果物はホストのアドレスに依存したままで、`setarch` の無いホストでは再現しません。
詳細は `vkvm_docker_deterministic_init` の実装を参照してください。

### 3. ESP-IDF がアプリ記述子にビルド日時を書く

これは esp32s3 のファームウェアだけに当てはまります。
`targets/esp32s3/sdkconfig.defaults` で `CONFIG_APP_REPRODUCIBLE_BUILD=y` を指定しています。

指定しないと、2 回のビルドで 67 バイトが異なります。
そのうち時刻そのものは 3 バイトで、残りの 64 バイトはそこから計算されるハッシュ（記述子の `app_elf_sha256` の 32 バイトと、`.bin` の末尾に付くイメージの SHA256 の 32 バイト）です。

この差は、`libjvm.a` を含むスタック全体がバイト一致している状態で現れました。
スタックが一致していてもファームウェアが一致するとは限らないので、両方を比較します。

## 確認済みの範囲

4 ターゲットとも、全消しビルドを 2 回行ってバイト単位で一致することを確認しています。

| ターゲット | 確認した成果物 |
|---|---|
| Linux | `libjvm.a`、`runMidlet` |
| Vita | `libjvm.a`、`micromidp_libretro_vita.a` |
| rp2350 | `libjvm.a`、`micromidp.uf2`（ファームウェアまで） |
| esp32s3 | `libjvm.a`、`micromidp_esp32s3.bin`（ファームウェアまで） |

## この検査で分からないこと

この検査は、変更が正しいことを示しません。
出力が同一であることが示すのは、その変更が出力に何も影響しなかったことだけです。
そのため、出力を変えないはずの変更にだけ意味があります。

差のある部分を除外して比較できるかどうかは、原因によって異なります。

| 原因 | 位置 | 除外 |
|---|---|---|
| GNU build-id | `.note.gnu.build-id` | できる（`objcopy --remove-section`） |
| `ar` / `ranlib` の時刻 | アーカイブのヘッダ | できる（メンバーを展開して比較。`compare-builds.sh` がこれを行う） |
| romizer の 5 バイト | `.data.rel.ro`（ROM イメージ本体） | できない |

romizer のバイトは実データの中にあります。
除外すると ROM イメージそのものが比較対象から外れ、検査の意味が無くなります。
そのため、ビルド環境を固定する側で対処しています。

# ビルド成果物を比較する

「この変更は出力を変えていないはず」を確かめるための手順です。
設定の分割、ディレクトリの改名、コメントの追加のように**何も変えないことが価値**である変更で、
いちばん安く、いちばん強い検査になります。

```sh
scripts/compare-builds.sh <before> <after>
```

ELF の実行形と静的アーカイブを受け取り、**IDENTICAL / EQUIVALENT / DIFFERENT** を返します。
DIFFERENT のときだけ終了コードが 1 です。

## 基準の取りかた

**`build/` に残っているものを基準にしないでください。** それは以前のコミットのビルドです。

```sh
git stash -u && git checkout main
scripts/build-phoneme-linux.sh
cp build/linux/armhf/midp/bin/arm/runMidlet /tmp/before
git checkout - && git stash pop
scripts/build-phoneme-linux.sh
scripts/compare-builds.sh /tmp/before build/linux/armhf/midp/bin/arm/runMidlet
```

この省略で 1 セッションを溶かした実例があります。`build/` に残っていたバイナリと比べて
`.text` が 432 バイト増えているのを追い、原因は自分の変更ではなく
**基準が 2 つ前のコミットのものだった**というものでした。
**シンボル名を比べれば一目で分かります** — 設定を変えただけで新しい関数は増えません。
`compare-builds.sh` はこの場合に、その旨を表示します。

## 判定の意味

| 判定 | 意味 | どうする |
|---|---|---|
| `IDENTICAL` | バイト単位で同一 | そのまま |
| `EQUIVALENT` | サイズ・シンボル・セクション（アーカイブはメンバー）が一致し、残差が既知の範囲 | そのまま |
| `DIFFERENT` | 上記のどれかがちがう | 意図した変更か確認する |

**`EQUIVALENT` が出るのは 2 つの場合だけです。**

1. **アーカイブのヘッダだけがちがう** — `ar` と `ranlib` が書く時刻・uid・gid
2. **25 バイト以内の残差** — romizer の 5 バイトと、それを含めて計算される GNU build-id の 20 バイト

どちらも下の「既知の非決定要因」です。**これを超える差は素通ししません。**

## 既知の非決定要因

**通常のビルドでは両方とも解消済みです。** ビルドスクリプトが対処しているので、
`IDENTICAL` が出るのが正常です。`EQUIVALENT` が出たら、対処が効いていない環境だということです。

### 1. `ar` / `ranlib` が時刻を書く

アーカイブのメンバーヘッダには mtime・uid・gid が入ります。ar の仕様どおりの動作です。

**ホストの `ar` は deterministic が既定なので、これを完全に隠します。**
`arm-vita-eabi-ar` はそうではありません。症状は
**「サイズが同じ・メンバーが全て一致・md5 がちがう」**でした。

対処は `D` 修飾子（`ar -rcsD` / `ranlib -D`）で、3 箇所に入っています。

| 場所 | 対象 |
|---|---|
| `midp/build/common/makefiles/gcc.gmk` の `AR_FLAGS` / `CREATE_LIB` / `RANLIB` | スタック全体 |
| `scripts/mergelib` | Vita の 1 本化アーカイブ |
| `targets/libretro/Makefile` の `$(AR) rcsD` | コア自身のオブジェクト |

`D` は GNU binutils の拡張です。持たない `ar` を使う環境では
`VKVM_AR_DETERMINISTIC=` を空にすると外れます（そのぶん再現しなくなります）。

### 3. ESP-IDF がアプリ記述子にビルド日時を書く

**esp32s3 のファームウェアだけの話です。** `CONFIG_APP_REPRODUCIBLE_BUILD=y` を
`targets/esp32s3/sdkconfig.defaults` に入れてあります。

無いと 2 回のビルドで **67 バイト**ちがいます。**そのうち時刻そのものは 3 バイトだけ**で、
残り 64 はそこから計算されるハッシュです — 記述子の `app_elf_sha256`（32）と、
`.bin` の末尾に付く イメージの SHA256（32）。

**`libjvm.a` を含むスタック全体が既にバイト一致していた状態で出た差**なので、
「スタックが一致していればファームも一致する」とは言えません。**両方見てください。**

## 確認済みの範囲

**4 ターゲットとも、全消しビルド 2 回でバイト一致することを確認しています。**

| ターゲット | 確認した成果物 |
|---|---|
| Linux | `libjvm.a`、`runMidlet` |
| Vita | `libjvm.a`、`micromidp_libretro_vita.a` |
| rp2350 | `libjvm.a`、`micromidp.uf2`（ファームウェアまで） |
| esp32s3 | `libjvm.a`、`micromidp_esp32s3.bin`（ファームウェアまで） |

### 2. romizer がホストのアドレス由来のバイトを書く

romizer が生成する `build/<target>/midp/ROMImage.cpp` の **247,293 行のうち 5 行**が、
ビルドのたびに変わります（リポジトリには無い生成物です）。
いずれも `_rom_data_block_src` の `ROM_BL(...,BBBB)` で、

- 5 箇所の**相対値は毎回同じ**（`base+0, +8, +9, +9, +9`）
- **base だけが動く**（3 回の測定で 191 → 128 → 98）

つまり乱数ではなく、**ランダム化された 1 つのアドレス**です。
`setarch -R` で全消しビルドを 2 回すると `ROMImage.cpp` も `libjvm.a` も `runMidlet` も
完全に一致することで確認しました。

対処は `scripts/lib/build-guard.sh` の `vkvm_reexec_deterministic` で、
各ビルドスクリプトが自分自身を `setarch -R` の下で再実行します。

**コンテナには別の対処が要ります。** コンテナはホストの personality を継承せず、
さらに docker の既定 seccomp プロファイルが `personality` システムコールを拒否します
（`setarch` は在るのに `Operation not permitted` になります）。
`vkvm_docker_deterministic_init` が `--security-opt seccomp=unconfined` を付け、
コンテナ内のコマンドにも `setarch -R` を前置します。

**これは回避であって修正ではありません。** 成果物にはホストのアドレスの残骸が残り、
`setarch` の無いホストでは非再現のままです。
詳細と、修正が難しいと判断した理由は
[Issue #89](https://github.com/ohayoyogi/micromidp/issues/89) にあります。

## 比較できないもの

**この検査は「変更が正しい」ことを言いません。** 出力が同一であることが示すのは
「その変更が何もしなかった」ことだけで、**何もしないはずだった変更にだけ意味があります。**

**一部を切り落とせば回避できるか** という問いには、原因によって答えが分かれます。

| 原因 | 位置 | 切り落とし |
|---|---|---|
| GNU build-id | `.note.gnu.build-id` | **できる**（`objcopy --remove-section`） |
| `ar` / `ranlib` の時刻 | アーカイブのヘッダ | **できる**（メンバーを展開して比較。`compare-builds.sh` がこれを行います） |
| romizer の 5 バイト | **`.data.rel.ro` = ROM イメージ本体** | **できない** |

romizer のバイトは実データの中にあります。切り落とすと ROM イメージそのものが
比較対象から外れ、検査の意味が消えます。**だから環境を固定する側で対処しています。**

# ビルド成果物を比較する

設定の分割、ディレクトリ改名、コメント追加のように「ビルド出力を変えないこと」が目的の変更を検証するための手順です。

```sh
scripts/compare-builds.sh <before> <after>
```

ELF 実行ファイルまたは静的アーカイブを比較し、`IDENTICAL` / `EQUIVALENT` / `DIFFERENT` のいずれかを返します。終了コードが 1 になるのは `DIFFERENT` の場合のみです。

## 基準の取り方

`build/` に残っている過去の成果物は基準にせず、比較する両方のリビジョンから再ビルドした成果物同士を比べます。

```sh
git stash -u && git checkout main
scripts/build-phoneme-linux.sh
cp build/linux/armhf/midp/bin/arm/runMidlet /tmp/before
git checkout - && git stash pop
scripts/build-phoneme-linux.sh
scripts/compare-builds.sh /tmp/before build/linux/armhf/midp/bin/arm/runMidlet
```

シンボル名も併せて比較することで、設定変更とソース変更を区別できます（`compare-builds.sh` が差分時に通知します）。

## 判定の意味

| 判定 | 意味 | 対応 |
|---|---|---|
| `IDENTICAL` | バイト単位で完全一致 | 問題なし |
| `EQUIVALENT` | サイズ・シンボル・セクション（アーカイブはメンバー）が一致し、残差が既知の範囲内 | 環境側の再現性対処が効いているか確認 |
| `DIFFERENT` | 上記のいずれかが異なる | 意図した変更か調査する |

`EQUIVALENT` になるのは次の 2 パターンのみで、これを超える差は `DIFFERENT` となります。

1. アーカイブヘッダのみが異なる（`ar` / `ranlib` が記録する時刻・uid・gid）
2. 残差が 25 バイト以内（romizer の 5 バイトと、それを含む GNU build-id の 20 バイト）

## 既知の非決定要因とビルドスクリプトの対処

通常のビルドでは次の 3 つすべてにビルドスクリプト側で対処済みのため、`IDENTICAL` になるのが正常です。`EQUIVALENT` が出た場合は、その環境で対処が効いていません。

### 1. `ar` / `ranlib` によるタイムスタンプ記録

アーカイブのメンバーヘッダには mtime・uid・gid が入ります。ホストの `ar` は deterministic モードが既定ですが、`arm-vita-eabi-ar` は既定が異なり md5 が変わります。

対処として `D` 修飾子（`ar -rcsD` / `ranlib -D`）を次の 3 か所に入れています。

| 場所 | 対象 |
|---|---|
| `midp/build/common/makefiles/gcc.gmk` の `AR_FLAGS` / `CREATE_LIB` / `RANLIB` | スタック全体 |
| `scripts/mergelib` | Vita の統合アーカイブ |
| `targets/libretro/Makefile` の `$(AR) rcsD` | コア自身のオブジェクト |

`D` は GNU binutils 拡張のため、非対応の `ar` を使う環境では `VKVM_AR_DETERMINISTIC=` を空にして無効化できます（その場合、再現性は失われます）。

### 2. romizer が出力するホストアドレス由来の 5 バイト

romizer が生成する `build/<target>/midp/ROMImage.cpp`（247,293 行）のうち 5 行（`_rom_data_block_src` の `ROM_BL(...,BBBB)`）が、ビルドごとに ASLR 由来のベース値だけ変化します（5 か所の相対差 `base+0, +8, +9, +9, +9` は固定）。

対処として `scripts/lib/build-guard.sh` の `vkvm_reexec_deterministic` が各ビルドスクリプトを `setarch -R` 下で再実行します。コンテナ内では Docker の既定 seccomp が `personality` システムコールを拒否するため、`vkvm_docker_deterministic_init` が `--security-opt seccomp=unconfined` とコンテナ内での `setarch -R` を付与します。

> これは環境側の回避策であり、原因の修正ではありません。`setarch` のないホストでは非再現のままになります。

### 3. ESP-IDF のアプリ記述子に入るビルド日時

`esp32s3` ファームウェア固有の要因で、`targets/esp32s3/sdkconfig.defaults` に `CONFIG_APP_REPRODUCIBLE_BUILD=y` を設定して対処しています。

未設定の場合は 2 回のビルドで 67 バイト（時刻 3 バイト ＋ `app_elf_sha256` 32 バイト ＋ `.bin` 末尾の SHA-256 32 バイト）が変化します。`libjvm.a` 等のスタック全体が一致していてもファームウェア側で差が出るため、両方を比較対象にします。

## 再現性の確認済み範囲

4 ターゲットすべてで、クリーンビルド 2 回のバイト完全一致を確認しています。

| ターゲット | 確認した成果物 |
|---|---|
| Linux | `libjvm.a`、`runMidlet` |
| Vita | `libjvm.a`、`micromidp_libretro_vita.a` |
| rp2350 | `libjvm.a`、`micromidp.uf2`（ファームウェア含む） |
| esp32s3 | `libjvm.a`、`micromidp_esp32s3.bin`（ファームウェア含む） |

## この検査の限界

この検査が保証するのは「その変更が出力に影響しなかったこと」だけであり、機能変更の正しさは証明しません。

また、差分を除外して比較できるかどうかは要因によって異なります。

| 原因 | 位置 | 除外の可否 |
|---|---|---|
| GNU build-id | `.note.gnu.build-id` | 可（`objcopy --remove-section`） |
| `ar` / `ranlib` の時刻 | アーカイブヘッダ | 可（メンバー展開して比較、`compare-builds.sh` が実施） |
| romizer の 5 バイト | `.data.rel.ro`（ROM イメージ本体） | 不可（除外すると ROM イメージ本体の検査意味が失われるため、環境固定で対処） |

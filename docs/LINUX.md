# Linux 用 phoneME スタック

Linux 上で javacall → PCSL → CLDC C インタプリタ → MIDP をビルドします。
この層は libretro API に依存せず、`runMidlet` と組み込み用ライブラリを生成します。
libretro コアを作る場合は、その後に [接続層の手順](../targets/libretro/README.md) を実行します。
確認範囲は [STATUS.md](STATUS.md) を参照してください。

## 必要なものとビルド

共通で **JDK 8** が必要です。`JDK8`、`JAVA_HOME`、従来の ARM64 インストール先、
PATH 上の javac の順で探します。

| ホスト | 生成する ABI | C/C++ ツールチェーン |
|---|---|---|
| x86_64 / i386 | i386 | GCC/G++。x86_64 は `gcc-multilib`・`g++-multilib` |
| ARM64 Linux | armhf | `gcc-arm-linux-gnueabihf`・`g++-arm-linux-gnueabihf` |
| 32-bit ARM Linux（Pi 2 / Pi 4） | armhf | ネイティブのGCC/G++ |

VM は 32-bit 固定です。ARM64 では armhf ローダー・ライブラリと、32-bit バイナリを
実行できるカーネル/CPU が必要です。生成器も実行するため、ビルド前に実行プローブで検査します。
ホストを跨ぐクロスビルドはこのスクリプトの対象外です。

```sh
JDK8=/path/to/jdk8 scripts/build-phoneme-linux.sh
scripts/build-phoneme-linux.sh --print-config
```

`RUNNER_ARCH=auto`（既定）/ `i386` / `armhf` で選択します。
`CROSS_PREFIX` の明示指定は空文字も尊重します。
phoneME 本体と `javacall_c_linux` 設定はこのリポジトリで直接追跡しています。
Pi 2 / Pi 4向けの共有コアとJDK不要の実行パッケージは[Linux SBC手順](LINUX-SBC.md)を
使用してください。

## 名前と責務

| 場所 | 役割 |
|---|---|
| `cldc/build/javacall_c_linux/` | Linux 用 phoneME 設定。ARM・x86 共通 |
| `scripts/build-phoneme-linux.sh` / `scripts/lib/linux-config.mk` | Linux スタックのビルド・ABI・パス選択 |
| `javacall/configuration/linux/` | Linux 用 javacall 設定。libretro API には依存せず、**runMidlet と libretro コアが同じ移植層を使う**（frontend は javacall より上で決まる） |
| `targets/libretro/` | スタックを libretro API に接続するコアと検証用フロントエンド |

Vita 固有の phoneME 設定は `cldc/build/javacall_vita/` にあります。
今回の整理は名前・配置の整理で、C インタプリタ・slave mode・パーミッション設定は変えません。

## 生成物

共通スタックは `build/linux/i386/` または `build/linux/armhf/` に生成します。
中には `javacall/`・`pcsl/`・`cldc/`・`midp/`・`preverifier/` が入ります。
単体実行ファイルは `midp/bin/i386/runMidlet`（armhf では `midp/bin/arm/runMidlet`）です。
実行時には MIDP のプロパティ・クラスライブラリ・アプリ管理データも必要です。

`LINUX_BUILD_ROOT` で共通スタックの出力先を変更できます。相対パスはリポジトリのルート基準です。
libretro コアをビルドする場合も、同じ `LINUX_BUILD_ROOT` を make に渡してください。
接続層の `.a`・フロントエンド・オブジェクトは別の `build/libretro/<arch>/` に置きます。

## ARMv6（初代 Raspberry Pi・Pi Zero）

```sh
scripts/build-phoneme-armv6.sh
# → build/armv6/armhf/  （Tag_CPU_arch: v6）
```

**コンテナの中で `build-phoneme-linux.sh` を走らせるだけ**で、設定に armv6 の分岐はありません。
Raspberry Pi OS の userland では `arm-linux-gnueabihf-gcc` という**同じ名前のコンパイラが
ARMv6 を既定にしている**ためです。イメージの定義は `docker/armv6.Dockerfile`。

**`armhf` は ABI の名前であって CPU の下限ではありません。**
Debian の armhf は libc が `Tag_CPU_arch: v7` なので、**自分のコードだけ v6 で建てても
初代 Pi では動きません**（実測: `libjvm.a` の 203 オブジェクトが v6KZ、リンク後は v7）。
Raspberry Pi OS は名前を共有したまま下限が v6 で、libc も v6 です。

出力先を `build/armv6/` に分けているのは意図的です。**どちらも ABI 上は armhf で、
オブジェクトは互換ではない**ため、同じツリーに置くと v6 と v7 が混ざったライブラリができます。
リンクは通り、原因とは似ても似つかない形で壊れます。

**これは「ARMv6 対応済み」ではありません。** 全てのオブジェクトが ARMv6 であることは
確認済みですが、**700MHz シングルコア・RAM 256MB で実用になるかは実機でしか分かりません**
（[#62](https://github.com/ohayoyogi/micromidp/issues/62)）。

## 従来の手順との互換性

- `scripts/build-phoneme-libretro.sh` は新スクリプトへ委譲します。
  `--print-config` の旧キー名は維持しますが、出力パスは新しい構成を示します。
- `scripts/lib/libretro-config.mk` と `print-libretro-config` も互換用に残します。
- `LIBRETRO_HOST_ARCH` は `LINUX_HOST_ARCH` の旧名として受け付けます。
- 旧手順の `LIBRETRO_BUILD_ROOT` のみを指定した場合は、従来どおりスタックと接続層の
  両方のルートとして扱います。別々にする場合は `LINUX_BUILD_ROOT` と
  `LIBRETRO_BUILD_ROOT` を両方指定してください。共通スタックでは新名が優先されます。

旧ビルド生成物は移動・削除しません。旧コマンドを使う場合も、初回は新しい配置で再ビルドしてください。
`targets/libretro/test_frontend_pme` と `.a` の互換リンクは引き続き make 時に更新します。

設定・互換名・ABI 検査・出力分離のテストは `scripts/test-linux-build.sh`。
従来の `scripts/test-libretro-build.sh` からも実行できます。JDK や phoneME の再ビルドは不要です。
Docker へのランナー同梱対応と CI の変更は、この整理には含めません。

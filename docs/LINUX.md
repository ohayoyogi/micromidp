# Linux 用 phoneME スタック

Linux 上で `javacall` → `pcsl` → CLDC C インタプリタ → MIDP をビルドする手順です。
この層は libretro API に依存せず、`runMidlet` と組み込み用ライブラリを生成します。libretro コアを作成する場合は、続けて [libretro コアの手順](../targets/libretro/README.md) を実行してください。確認済みの範囲は [STATUS.md](STATUS.md) を参照してください。

## 必要なものとビルド

共通で JDK 8 が必要です（`JDK8`、`JAVA_HOME`、従来の ARM64 インストール先、`PATH` 上の `javac` の順で探索）。

| ホスト | 生成する ABI | C/C++ ツールチェーン |
|---|---|---|
| x86_64 / i386 | i386 | GCC / G++（x86_64 は `gcc-multilib`・`g++-multilib`） |
| ARM64 Linux | armhf | `gcc-arm-linux-gnueabihf`・`g++-arm-linux-gnueabihf` |
| 32-bit ARM Linux（Pi 2 / Pi 4） | armhf | ネイティブの GCC / G++ |

VM は 32-bit 固定です。ARM64 ホストでは armhf ローダー・ランタイムと AArch32 実行可能なカーネル / CPU が必要であり、ビルド前に実行プローブで検査します（ホストを跨ぐクロスビルドはこのスクリプトの対象外）。

```sh
JDK8=/path/to/jdk8 scripts/build-phoneme-linux.sh
scripts/build-phoneme-linux.sh --print-config
```

- `RUNNER_ARCH=auto`（既定）/ `i386` / `armhf` で対象 ABI を指定できます。`CROSS_PREFIX` の明示指定（空文字を含む）も尊重されます。
- Raspberry Pi 2 / Pi 4 向けの共有コアや JDK 不要の配布パッケージについては [Linux SBC 手順](LINUX-SBC.md) を参照してください。

## 構成と責務

| 場所 | 役割 |
|---|---|
| `cldc/build/javacall_c_linux/` | Linux 用 phoneME 設定（ARM / x86 共通） |
| `scripts/build-phoneme-linux.sh` / `scripts/lib/linux-config.mk` | Linux スタックのビルド・ABI・パス選択 |
| `javacall/configuration/linux/` | Linux 用 javacall 設定（libretro 非依存。`runMidlet` と libretro コアで共通利用） |
| `targets/libretro/` | スタックを libretro API へ接続するコアと検証フロントエンド |

PS Vita 固有の phoneME 設定は `cldc/build/javacall_vita/` に分かれています。

## 生成物

- 共通スタックは `build/linux/i386/` または `build/linux/armhf/` に出力され、`javacall/`・`pcsl/`・`cldc/`・`midp/`・`preverifier/` を含みます。
- 単体実行ファイルは `midp/bin/i386/runMidlet`（armhf では `midp/bin/arm/runMidlet`）です。実行時には MIDP のプロパティ・クラスライブラリ・アプリ管理データも必要です。
- 出力先は `LINUX_BUILD_ROOT`（リポジトリルート基準の相対パス可）で変更できます。libretro コア側へも同じ値を渡してください（接続層は別の `build/libretro/<arch>/` へ出力されます）。

## ARMv6（初代 Raspberry Pi・Pi Zero）

```sh
scripts/build-phoneme-armv6.sh
# → build/armv6/armhf/  （Tag_CPU_arch: v6）
```

`docker/armv6.Dockerfile` の Raspberry Pi OS ユーザーランド内で `build-phoneme-linux.sh` を実行することで、ARMv6 既定のツールチェーンと libc を用いてビルドします。

- `armhf` は ABI 名であり CPU 下限ではありません。Debian の armhf は libc が ARMv7 のため、自前コードのみ v6 でビルドしても初代 Pi では動作しません。
- 同じ armhf でも v6 と v7 のオブジェクトは非互換のため、混在を避ける目的で出力先を `build/armv6/` に分離しています。
- **ARMv6 への対応は完了していません。** 全オブジェクトが ARMv6 であることは確認していますが、700 MHz シングルコア・RAM 256 MB での実用性は実機未確認です（対象 ABI 条件は [LINUX-SBC.md](LINUX-SBC.md) を参照）。

## 従来のスクリプト・変数との互換性

- `scripts/build-phoneme-libretro.sh` は `build-phoneme-linux.sh` へ委譲します（`--print-config` の旧キー名は維持しつつ新しい出力パスを返します）。
- `scripts/lib/libretro-config.mk`、`print-libretro-config`、`LIBRETRO_HOST_ARCH`（`LINUX_HOST_ARCH` の旧名）は互換用に残しています。
- `LIBRETRO_BUILD_ROOT` のみ指定した場合は従来どおりスタックと接続層の両方のルートとして扱います（分離する場合は `LINUX_BUILD_ROOT` と両方指定）。
- `targets/libretro/test_frontend_pme` と `.a` の互換リンクは make 時に更新されます。

設定・互換名・ABI 検査・出力分離のテストは `scripts/test-linux-build.sh`（または旧名の `scripts/test-libretro-build.sh`）で実行できます（JDK や phoneME の再ビルド不要）。

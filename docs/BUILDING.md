# ファームウェアをビルドする

各ターゲット向けに phoneME スタックとファームウェアをソースからビルドするための共通前提と基本手順です。
配布ゲーム・診断用 JAR の選び方や確認方法は [診断 MIDlet の手順](DIAGNOSTICS.md)、環境ごとの確認範囲は [対応状況](STATUS.md) を参照してください。

## 必要なもの

- **JDK 8**: MIDP ソースが `-source 1.3 -target 1.1` を要求するため、javac 8 が必要です。
- **uv**: RP2350 の littlefs イメージ生成や、マイコン向け JAR 差し替え用素材の作成に使用します。
- **ターゲット別のツールチェーン**: 下表を参照。
- **32-bit コード生成器を実行できるホスト**: ビルド中に CLDC の生成器（`romgen` / `loopgen`）が 32-bit バイナリとしてビルドされ、ホスト上で実行されます。CLDC HI のオブジェクトモデルが 32-bit 固定（参照を `int` に格納し、VM ソースに `_LP64` 分岐がない）のためです。

### ホスト別の生成器設定（ファームウェア向け）

| ホスト | 設定 | 追加で必要なもの |
|---|---|---|
| x86-64 | `HOST_GCC_PREFIX=`（空） | `gcc-multilib`（`-m32` はビルド側が自動付与） |
| aarch64（AArch32 実行可） | 既定のまま | `gcc-arm-linux-gnueabihf`（主な検証環境） |
| その他 | 既定のまま | `qemu-user-static` ＋ `binfmt-support` |

Linux スタックのビルドではホストを自動判定します。詳細は [Linux スタック](LINUX.md) および [libretro コア](../targets/libretro/README.md) を参照してください。

### ターゲットごとのツールチェーン

| ターゲット | 必要なもの |
|---|---|
| RP2350 | `arm-none-eabi-gcc`、CMake 3.17+、[Pico SDK](https://github.com/raspberrypi/pico-sdk) |
| Linux スタック（libretro からも利用） | ARM64: armhf 用 GCC/G++、x86_64: `gcc-multilib`・`g++-multilib` |
| PS Vita | VitaSDK（Docker イメージ `vitasdk/vitasdk:2026.08-20260919`、公式・日付固定） |
| ESP32-S3 | ESP-IDF v5.3（Docker イメージ `espressif/idf:release-v5.3`） |

## ソースツリーを移動した後の再ビルド

リポジトリのディレクトリを移動または改名した場合は、対象の `scripts/build-phoneme-<ターゲット>.sh` を再実行してください。移動前の生成物は再ビルド時に自動で作り直されます。

> **注意**: `midp/build/` は生成物ディレクトリではなく phoneME のビルド設定を含むソースです。ビルド生成物を掃除するときも削除しないでください。

## ビルド手順（RP2350 の例）

```sh
git clone https://github.com/ohayoyogi/micromidp.git
cd micromidp

# 1. 追跡済みの phoneME ソースから CLDC + MIDP をビルド（libjvm.a / libjavacall.a を生成）
JDK8=/path/to/jdk8 scripts/build-phoneme-rp2350.sh

# 2. littlefs を取得（RP2350 のみ）
git clone https://github.com/littlefs-project/littlefs vendor/littlefs

# 3. ファームウェア本体をビルド（既定は Pico 2。他の基板は VKVM_BOARD=<基板名> を指定）
export PICO_SDK_PATH=/path/to/pico-sdk
scripts/build-rp2350.sh

# 4. デモ MIDlet をビルド（out/planetjump.jar ほか）
JDK8=/path/to/jdk8 scripts/build-content.sh

# 5. ファームウェアと MIDlet を 1 つの .uf2 にまとめる（out/micromidp-pico2.uf2）
scripts/make-rp2350-image.sh

# 6. BOOTSEL を押しながら USB 接続し、現れたドライブにコピー
```

他のターゲットも `scripts/build-phoneme-<ターゲット>.sh` → `scripts/build-<ターゲット>.sh`（PS Vita は `scripts/build-vita-vpk.sh`）の同じ構成です。新しいターゲットを追加する方法は [移植ガイド](PORTING.md) を参照してください。

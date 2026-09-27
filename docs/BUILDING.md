# ファームウェアをビルドする

配布ゲームと診断用 JAR の選択、入力・画面・音声・RMS の期待結果は
[診断 MIDlet の手順](DIAGNOSTICS.md)を参照してください。

### 必要なもの

- JDK 8（MIDP のソースは `-source 1.3 -target 1.1` を要求し、これをコンパイルできるのは javac 8 まで）
- uv（RP2350 の littlefs 生成と、マイコンの JAR 差し替え用素材の作成に使用）
- ターゲットのツールチェーン（下表）
- 32bit のコード生成器をビルドして実行できるホスト

最後の項目は環境によって準備が異なるので、説明を加えます。
ビルド中に CLDC の生成器（`romgen` / `loopgen`）が 32bit バイナリとしてビルドされ、ビルドマシン上で実行されます。
32bit である必要があるのは、CLDC HI のオブジェクトモデルが 32bit 固定で（参照を `int` に格納し、VM ソースに `_LP64` の分岐は無い）、romgen がそのモデルのままヒープイメージを組み立てるためです。

| ホスト | 設定 | 追加で要るもの |
|---|---|---|
| x86-64 | `HOST_GCC_PREFIX=` (空) | `gcc-multilib`。`-m32` はビルド側が自動で付ける |
| aarch64（AArch32 実行可） | 既定のまま | `gcc-arm-linux-gnueabihf`。このリポジトリの主な検証環境 |
| その他 | 既定のまま | `qemu-user-static` + `binfmt-support` |

上表は主にファームウェア用の生成器の設定です。Linux スタックのビルドはホストを自動判定します。
共通スタックの手順は [docs/LINUX.md](LINUX.md)、libretro 接続層は
[targets/libretro/README.md](../targets/libretro/README.md)、確認範囲は [docs/STATUS.md](STATUS.md)。

### ターゲットごとのツールチェーン

| ターゲット | 要るもの |
|---|---|
| RP2350 | `arm-none-eabi-gcc`、CMake 3.17+、[Pico SDK](https://github.com/raspberrypi/pico-sdk) |
| Linux スタック（libretro からも利用） | ARM64: armhf 用 GCC/G++、x86_64: `gcc-multilib`・`g++-multilib` |
| PS Vita | VitaSDK（docker イメージ `vitasdk/vitasdk:2026.08-20260919`。公式・日付で固定） |
| ESP32-S3 | ESP-IDF v5.3（docker イメージ `espressif/idf:release-v5.3`） |

### ツリーを移動しても、手で消す必要はありません

phoneME が生成する makefile には絶対パスが埋め込まれます。
`root.make:332` が `$(JVMWorkSpace)` をそのまま書き出し、そのルールには前提条件が無いので、一度できたファイルは中身が無効になっても作り直されません。

移動・改名したあと古いビルドディレクトリを使うと、`tools.make: No such file or directory`
で停止し、エラーは移動先ではなく移動元のパスを示します。
そのため、ツリーを移動したことが原因だと分かりにくくなります。

`scripts/lib/build-guard.sh` がビルドの署名にツリーのパスを含めるので、移動後の最初のビルドで自動的に作り直されます。
手で消す必要はありません。

`midp/build/` は消さないでください。
名前に build と入っていますが、phoneME のソースです（生成物はその下の `output/` に出ます）。

### 手順（RP2350 の例）

```sh
git clone https://github.com/ohayoyogi/micromidp.git
cd micromidp

# 1. 追跡済みの phoneME ソースから CLDC + MIDP をビルドする
#    -> libjvm.a と libjavacall.a
JDK8=/path/to/jdk8 scripts/build-phoneme-rp2350.sh

# 2. littlefs を取得（RP2350 のみ）
git clone https://github.com/littlefs-project/littlefs vendor/littlefs

# 3. ファームウェア本体（既定は Pico 2。他の基板は VKVM_BOARD=<名前>）
export PICO_SDK_PATH=/path/to/pico-sdk
scripts/build-rp2350.sh

# 4. デモ MIDlet -> out/planetjump.jar ほか
JDK8=/path/to/jdk8 scripts/build-content.sh

# 5. ファームウェアと MIDlet を 1 つの .uf2 に -> out/micromidp-pico2.uf2
scripts/make-rp2350-image.sh

# 6. BOOTSEL を押しながら USB 接続、現れるドライブにコピー
```

他のターゲットは `scripts/build-phoneme-<ターゲット>.sh` → `scripts/build-<ターゲット>.sh`（または
`build-vita-vpk.sh`）という同じ形です。新しいターゲットの足しかたは `docs/PORTING.md` にあります。

# 新しいターゲットを足す

**まず、足したいものがターゲットなのかボードなのかを決めてください。**

| | 足すもの | 例 |
|---|---|---|
| **ボード / プラットフォーム** | `targets/<ターゲット>/boards/*.h` **1 ファイル** | RP2350B-MINI-A、ESP32-S3-Nano |
| **ターゲット** | 以下の全部 | `rp2350` / `esp32s3` / `libretro` |

**同じ SDK の上に載るなら、それはボードです。** RP2350 のボードが 3 枚あっても
ターゲットは 1 つで、`javacall/configuration/` と phoneME のビルド設定も共有します。
**新しいターゲットが要るのは、移植層が載る土台そのものが変わるとき**
（Pico SDK → ESP-IDF → libretro API）だけです。

以下はターゲットを足す場合の話です。

## 書かなくてよいもの: MIDP の起こしかた

**`targets/common/vkvm_ams.c` が持っています。** 新しいターゲットが自分で書く必要はありません。

| | |
|---|---|
| `vkvm_ams_load_properties()` | プロパティ DB の読み込みとプール指定。**毎セッション呼ぶこと** |
| `vkvm_ams_seed_manager()` | AMS のアイコン 12 個を suite ストアへ |
| `vkvm_ams_argv_install()` / `_manager()` / `_suite()` | runMidlet に渡す引数 |

**逆に、共有していないのはループです。** マイコンは `main()` を握って
セッション終了までブロックし、libretro コアは 1 フレームに 1 回呼ばれて戻ります。
**片方に合わせると、もう片方にスケジューラを書くことになる** ── 消える重複より多いので、
ループは各ターゲットが持ちます（40 行ほど）。

**移植作業ではなく設定作業です。** 理由は実測で言えます: 移植層 5,152 行のうち、
ターゲットで分岐しているのは **22 行**です（`javacall/implementation/` 全体を grep した結果）。

CLDC の VM 本体を `arch = c`（C インタプリタ）構成で建てているため、
**生成アセンブリもコンパイラも無く、VM 側にターゲット依存がありません。**

## ★ 3 つのディレクトリは、それぞれ違う軸で分かれています

**同じ名前が並んでいると期待しないでください。** 実際はこうです（2026-09-08）:

```
javacall/configuration   esp32s3  hosted          rp2350
cldc/build               javacall_esp32s3  javacall_c_linux  javacall_vita  javacall_rp2350
targets                  esp32s3  libretro                                  rp2350  (+common)
```

**どれも個別には正しく、軸が違うだけ**です:

| ディレクトリ | 何で分かれるか | だから |
|---|---|---|
| `javacall/configuration/` | **OS があるか** | Linux・Vita・libretro は同じ `hosted` を共有します |
| `cldc/build/javacall_*` | **phoneME 側の機種** | Windows は上流の `javacall_i386_vc` を使います |
| `targets/` | **移植層が何の上に載るか** | Pico SDK / ESP-IDF / libretro API |

**探しているものが見つからないときは、軸を間違えています。**
`libretro` の javacall 設定は専用ディレクトリではなく `hosted` にあり、
`windows` の `targets/` はありません ── 上流のエミュレータをそのまま使うためです。

## 何を書くことになるか

| 場所 | 中身 | 目安 |
|---|---|---|
| `javacall/configuration/<名前>/` | **javacall の port**。ターゲット 1 つにつき 1 つ作る | 約 160 行 |
| `cldc/build/javacall_<名前>/`、`pcsl/` | phoneME 側の設定 | 約 200 行 |
| `targets/<名前>/` | 「入れ物」（画面・入力・保存を実際の周辺機器に繋ぐ） | **ここが本体** |
| `targets/common/` | **全ターゲット共有。**`vkvm_ams.c` が MIDP の起こしかたを持つ | 書かない |
| `scripts/build-phoneme-<ターゲット>.sh` | 4 段のビルド | 既存をコピーして値を変える |

**`javacall/implementation/` は基本的に触りません。** 触るとしたら、
そのターゲットに無いもの（スレッド、`dirent`、フレームバッファ）を条件で外すときだけで、
既存の例が `VKVM_NO_THREADS` / `VKVM_NO_DIRENT` / `VKVM_NO_FRAMEBUFFER` です。

### ★ 2 つのディレクトリは別の軸で分かれている

**`javacall/configuration/<名前>/` が表すのは「javacall の port」です。**
「その OS 向けの製品」ではありません。**この区別がこのレイヤーの全てです。**

port とは **OS とツールチェーンが何を提供するか**で決まるものです。だから
port は **frontend を知りません** — 同じ port から runMidlet も libretro コアも出ます。

**port は、OS とツールチェーンが提供するものだけで自分を正当化できます。**
実行時に frontend が何をするかを根拠に何かを決めた時点で、その port は
別の frontend から使えなくなります。実例が `configuration/vita` の
`-DVKVM_NO_FRAMEBUFFER` で、一度「libretro コアが自前の sink を入れるから安全」と
書かれていました。正しい理由は **VitaSDK に `linux/fb.h` も `sys/mman.h` も無いから
コンパイルできない**という、ツールチェーンの事実だけです。
Linux はその区別が効く側で、**`/dev/fb0` を持つので `present_fb.c` を普通に建て、
libretro コアは実行時に sink を差し替えます。同じ port・2 つの frontend・フラグ不要。**
実行時の理由を許していたら、Linux はどちらかを選ばされていました。

| | 単位 | 誰が増やすか |
|---|---|---|
| `javacall/configuration/` | **port 1 つ**（= ターゲット 1 つ） | 新しい機種を足すとき |
| `javacall/implementation/` | **能力 1 つ** | 新しい機能を書くとき |

`implementation/common/` と `implementation/midp/` は、linux・vita・rp2350・esp32s3 が
**そのまま共有しています**。機種名でディレクトリを増やす場所ではありません。

**この 2 つを取り違えると、定義したフラグが読まれないまま静かに無視されます。**
`VKVM_NO_FRAMEBUFFER` を `targets/libretro/Makefile` に書いた例があります（#77）。
libretro の関心事に見えますが、`implementation/common/` を建てているのは
**各ターゲットの javacall ビルド**であって frontend の Makefile ではないので、
定義はフラグが読まれる場所に届きませんでした。**フラグは何も言わずに無効になり**、
Vita のビルドは `<linux/fb.h>` で失敗し続けました。

**`implementation/` の下のファイルを条件で外すフラグは、必ず
`configuration/<ターゲット>/environment.gmk` に書きます。**

### frontend が軸にならないのは、slave mode を選んでいるから

**libretro・runMidlet・Windows フロントエンドは `configuration/` に現れません。**
Linux では libretro コアと runMidlet が**同じ `build/linux/<arch>/` を消費します**。

**ただしこれは自動的に成り立っているのではありません。**
メインループを誰が所有するかは、れっきとした javacall の設定です:

```sh
SUBSYSTEM_EVENTS_MODULES=slave_mode    # 5 ターゲット全部がこれ
```

`javacall/build/common.gmk:102` がこれを見て、`implementation/share/events/events_slave_mode.c`
を**各ターゲット自身の `events.c` と差し替えます**（`FILTER_OBJECTS+=events.obj`）。
つまり **master mode を選んだターゲットがあれば、frontend の違いは javacall まで届きます。**

**slave mode は「VM がループを所有しない」形です。** `javanotify_vm_timeslice()` が
1 スライス実行して戻り、次にいつ呼べばよいかを返します。だから

- libretro コアは `retro_run` から 1 回呼ぶ（`targets/libretro/src/libretro_core.c` 冒頭）
- runMidlet は自分のループから呼ぶ

というだけの違いになり、**ループは `targets/` の中に閉じます。**
**ループの持ちかたが frontend ごとに違うことと、それが javacall に届くかどうかは別の話で、
届かないようにしているのが slave mode です。**

**したがって新しい frontend を足すときに確認すべきは「slave mode で回せるか」です。**
回せるなら `configuration/` に足すものはありません。回せないなら、それは
`configuration/` の新項目ではなく**まず設計の再検討**です（master mode は
このツリーでどのターゲットも使っておらず、実績がありません）。

いま `configuration/` にあるものが全てではありません。たとえば **win32 で libretro
コアを出す**なら、足すのは `configuration/libretro/` ではなく
**`configuration/win32/`** です（そしてそれは Windows の単体フロントエンドとも共有されます）。
その際に書くことになるのは `implementation/common/` の POSIX 依存を外す条件で、
現状の依存は `file.c` 4 箇所・`present_fb.c` 5 箇所・`dir.c` 2 箇所・`events.c` 1 箇所、
残る 8 ファイルは依存なしです。**仕組みは上の `VKVM_NO_*` と同じで、新しい軸は要りません。**

## phoneME 側に足すファイル

phoneME 自身がターゲット軸を持っているので、置き場所は決まっています。
upstream にも `javacall_arm_ads`、`javacall_i386_vc` などが最初から並んでいます。

```
cldc/build/javacall_<名前>/
│   ├── Makefile                     （upstream のコピーでよい）
│   └── javacall_<名前>.cfg          ★ここにターゲットのフラグを書く
pcsl/types/javacall_<cpu>_gcc/
│   └── java_types_md.h              （型定義。ILP32 なら既存のコピーでよい）
pcsl/makefiles/platforms/javacall_<cpu>_gcc.gmk
```

これらは通常のソースとして直接編集し、同じPRでビルドスクリプトと文書も更新します。

## ビルドの 4 段

どのターゲットも同じ順序です。`scripts/build-phoneme-rp2350.sh` が一番読みやすい実例です。

```
1. javacall   この移植の C をターゲットのツールチェーンでコンパイル
2. pcsl       phoneME の下回り
3. CLDC       ★生成器はホストで、VM はターゲットで建てる（下記）
4. MIDP       libjvm.a ができる。ここまでが「VM」
```

## 踏むと必ず詰まるところ

### 生成器はホストで動く。しかも 32bit でなければならない

**CLDC のビルドは途中で `romgen` を実行します。** クラスをビルド時に解析して
ROM イメージ（`.rodata` に焼かれる定数イメージ）を作るためで、
これは**ビルドマシンの上で動くプログラム**です。ターゲットのバイナリでは動きません。

**しかも 32bit である必要があります。** CLDC HI のオブジェクトモデルが 32bit 固定で
（参照を `int` に格納。VM ソースに `_LP64` の分岐は 1 件も無い）、
romgen はそのモデルごとイメージを組み立てるからです。
詳細と対処は README の「必要なもの」を参照してください。

だから各スクリプトは **CLDC を 2 回呼びます** ── `romgen` をホスト用に、
`_product` をターゲット用に。`GCC_PREFIX` が両者で違うのはそのためです。

### ★ ビルドオプションを足したら、届いたことを確かめる

**オプションが効かないとき、何も失敗しません。** ビルドは成功し、基板の既定値で動き、
**誰も頼んでいない構成について報告します。** 警告も出ません ──
ビルドから見れば**何も要求されていない**ので。

**この 1 週間で 4 件、届かないまま気づかれずにいました。**
そのうち 6 個は `docs/SETUP.md` が**パネルが映らないときに使えと案内していたもの**です。
**映らなくて困っている人が、書いてあるとおりにやって、1 つも効かない。**

#### 足すときは 2 か所

| | |
|---|---|
| `targets/<機種>/CMakeLists.txt` | `option()` か `set(... CACHE ...)` で宣言し、`target_compile_definitions` で渡す |
| `scripts/build-<機種>.sh` | **転送リストに足す。**ここを忘れるのが 4 件中 2 件でした |

**`scripts/check-options.sh` が 2 つを突き合わせます**（`scripts/check.sh` から呼ばれます）。
意図的に渡さないものは、そのスクリプトの `KNOWN_UNFORWARDED` に**理由つきで**書くこと。

#### 効いたかどうかは、実機に焼かなくても分かります

**コンパイラに訊きます。** ビルド自身の定義でプリプロセスすれば、
**マクロが最終的にいくつに解決されたか**が出ます:

```sh
# リポジトリのルートで。F はそのボードの flags.make
F=build/rp2350-pico2/CMakeFiles/micromidp.dir/flags.make
eval "C=( $(sed -n 's/^C_FLAGS = //p'    $F) )"
eval "D=( $(sed -n 's/^C_DEFINES = //p'  $F) )"
eval "I=( $(sed -n 's/^C_INCLUDES = //p' $F) )"
arm-none-eabi-gcc -E -dM "${C[@]}" "${D[@]}" "${I[@]}" targets/rp2350/src/main.c |
    grep -E '^#define (VKVM_HEAP_KB|VKVM_POOL_KB|VKVM_HAS_AUDIO) '
```

**行ごと `eval` すること。`-D` を自分で拾い直さないこと。**
`VKVM_BOARD_HEADER` は引用符を含むので、`grep -o '\-D[^ ]*'` のように拾うと
**基板ヘッダが読まれないまま**通り、**「そのマクロは未定義」という嘘の答え**が返ります。
これは実際にやって、存在する設定を「消えている」と誤診しかけました。

**`C_FLAGS` も渡すこと。** 無くても答えは出ますが、SDK のヘッダが
`#error no SW_SPIN_TRY_LOCK ...` を並べるので、**失敗したように見えます。**

（include パスは CMake が絶対パスで書くので、ビルドディレクトリへ `cd` する必要はありません。
最初はここで `cd -` を使う版を書いて、**書いたとおりに実行したら壊れました。**）

#### 故障の型は 3 つあり、捕まる場所が違います

| 型 | どこで分かるか |
|---|---|
| **ヘッダが上書きする** | コンパイラの再定義警告。上のプリプロセスでも見える |
| **スクリプトが渡さない** | **`check-options.sh` だけ。** CMake から見ると整合して見えます |
| **CMake が自分の既定を消す** | 同名のキャッシュエントリを作ると通常変数が消えます。基板ファイルが既定を持つものに `set(... CACHE ...)` を書かないこと |

**そして最後の保険が起動時のバナー**です（`targets/rp2350/src/main.c` の `build_banner`）。
**出しているのは CMake が渡した値ではなくマクロの実効値**なので、上の 3 つ全部に効きます。
ただし**焼かないと読めない**ので、保険であって一次手段ではありません。

### `make` はコンパイルフラグの変化を追わない

別のフラグで建て直すと、**古いフラグのオブジェクトが混ざったライブラリ**ができます。
リンクも実行も通り、実行ごとに違う答えを出します。
`scripts/lib/build-guard.sh` の `vkvm_flag_guard` が署名の変化で出力先を消します。
**新しいスクリプトでも必ず呼んでください。**

### MIDP は CLDC のフラグを継承しない

放置すると `conflicting CPU architectures 17/2`（数字だけでファイル名が出ない）。
`vkvm_check_arch` がアーカイブ内のアーキテクチャが 1 種類であることを検査します。

### `EXTRA_CFLAGS` をコマンドラインで渡してはいけない

MIDP のビルドファイル内の `EXTRA_CFLAGS +=`（インクルードパス指定を含む）が
**丸ごと消えます。症状はヘッダが無いというエラー**で、フラグの問題に見えません。
`MICROMIDP_TARGET_CFLAGS` を使ってください（受け口は
`midp/build/common/makefiles/javacall.gmk` にあります）。

### `TARGET_CPU` を安易に変えない

`gcc.gmk` が知らない値だと**ツールチェーンの位置を 2004 年のパスに固定**します。
さらに `TARGET_CPU` は**どの AMS 実装を建てるかも決めている**ので、
変えると画面も AMS も入っていないバイナリが**リンクは成功したまま**でき、
VM が 1 タイムスライスで終わります。ツールチェーンは `GNU_TOOLS_DIR` で指定してください
（`gcc.gmk` は `TARGET_CPU` より先にこちらを見ます）。

### 標準ライブラリが足りないターゲット

`libjvm.a` ができれば十分です。**`runMidlet`（単体実行ファイル）のリンクは
失敗して構いません** ── `-lpthread` や `-lnsl` が無いためで、
組み込みでは使いません。各スクリプトが `-k` や `|| true` を付けているのはこのためです。
**判定はアーカイブの有無で行ってください。**

## 最後に

**新しいターゲットの「入れ物」を書くときは、診断を画面で読める形にしてください。**
ログを見られない相手に実機確認を頼むことになるからです。
とくに**「静止＝正常」と「静止＝ハング」を区別できる動く要素**は必須です。
RP2350 では LED の呼吸がそれで、これが無かったときに
「動いているのか固まっているのか分からない」という報告が実際に起きています。

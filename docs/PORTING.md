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
| `javacall/configuration/<名前>/` | ビルド設定 3 ファイル。**OS があるなら `hosted` を再利用** | 約 160 行 |
| `cldc/build/javacall_<名前>/`、`pcsl/` | phoneME 側の設定 | 約 200 行 |
| `targets/<名前>/` | 「入れ物」（画面・入力・保存を実際の周辺機器に繋ぐ） | **ここが本体** |
| `targets/common/` | **全ターゲット共有。**`vkvm_ams.c` が MIDP の起こしかたを持つ | 書かない |
| `scripts/build-phoneme-<ターゲット>.sh` | 4 段のビルド | 既存をコピーして値を変える |

**`javacall/implementation/` は基本的に触りません。** 触るとしたら、
そのターゲットに無いもの（スレッド、`dirent`、フレームバッファ）を条件で外すときだけで、
既存の例が `VKVM_NO_THREADS` / `VKVM_NO_DIRENT` / `VKVM_NO_FRAMEBUFFER` です。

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

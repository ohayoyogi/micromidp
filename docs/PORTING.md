# 移植層とターゲットの追加

新しい基板やプラットフォームを microMIDP へ追加するための設計ガイドです。

最初に、追加する対象が「ボード」か「ターゲット」かを切り分けます。

| 区分 | 追加する範囲 | 例 |
|---|---|---|
| ボード（既存 SDK 上の新基板） | `targets/<ターゲット>/boards/*.h`（および必要に応じ `.cmake` 等） | RP2350B-MINI-A、ESP32-S3-Nano |
| ターゲット（新しい SDK / OS 土台） | 下表の構成一式 | `rp2350` / `esp32s3` / `libretro` |

同じ SDK の上に載る場合はボードの追加で済みます。`javacall/configuration/` と phoneME のビルド設定はターゲット単位で共有されます。新しいターゲットが必要になるのは、移植層が載る土台（Pico SDK、ESP-IDF、libretro API など）が変わるときだけです。

以下では、新しいターゲットを追加する場合の構造と注意点を説明します。

## 共通コードとターゲット固有コードの境界

MIDP の起動手順は `targets/common/vkvm_ams.c` に集約されており、各ターゲットで再実装する必要はありません。

| 関数 | 役割 |
|---|---|
| `vkvm_ams_load_properties()` | プロパティ DB の読み込みとプール指定（セッションごとに呼ぶ） |
| `vkvm_ams_seed_manager()` | AMS のアイコン 12 個を suite ストアへ配置 |
| `vkvm_ams_argv_install()` / `_manager()` / `_suite()` | `runMidlet` に渡す引数配列の組み立て |

一方、メインループは共有していません。マイコンは `main()` を所有してセッション終了までブロックするのに対し、libretro コアは 1 フレームごとに呼ばれて戻るため、各ターゲットが固有のループ（約 40 行）を持ちます。

共通の javacall 実装は `javacall/implementation/` に置き、ターゲット固有の機能やツールチェーンの差は `javacall/configuration/` で選択します。

RP2350、ESP32-S3、Linux、PS Vita は CLDC の VM 本体を `arch = c`（C インタプリタ）構成でビルドするため、VM 側にターゲット依存のアセンブリは入りません。例外は Windows MSVC 版（`javacall_i386_vc`、`arch = i386`）で、VM に動的コンパイラを含みます（[JIT.md](JIT.md)）。

## ディレクトリ構成の 3 つの軸

次の 3 つのディレクトリはそれぞれ異なる軸で分割されており、ディレクトリ名が一致するとは限りません。

```text
javacall/configuration   linux  vita  windows-mingw  esp32s3  rp2350
cldc/build               javacall_esp32s3  javacall_c_linux  javacall_vita  javacall_rp2350
targets                  esp32s3  libretro                                  rp2350  (+common)
```

| ディレクトリ | 分割の軸 | 例 |
|---|---|---|
| `javacall/configuration/` | OS とツールチェーン（javacall の port） | Linux・Vita・MinGW・MCU の port を分ける |
| `cldc/build/javacall_*` | phoneME 側の機種構成 | Windows MSVC は上流の `javacall_i386_vc` を使用 |
| `targets/` | 移植層が載る実行基盤 | Pico SDK / ESP-IDF / libretro API |

たとえば libretro は Linux または Vita の javacall port の上で動くフロントエンドです。Windows は MSVC の設定が `javacall/configuration/phoneMEFeature/win32_x86/`、MinGW の設定が `javacall/configuration/windows-mingw/` に分かれています。

## 新しいターゲットで追加するファイル

| 場所 | 役割 | 目安 |
|---|---|---|
| `javacall/configuration/<名前>/` | javacall の port（ターゲットにつき 1 つ） | 約 160 行 |
| `cldc/build/javacall_<名前>/`、`pcsl/` | phoneME 側のビルド設定 | 約 200 行 |
| `targets/<名前>/` | 画面・入力・保存・ループを周辺機器へつなぐ本体 | 作業の大半 |
| `targets/common/` | 全ターゲット共有（`vkvm_ams.c` 等） | 原則変更しない |
| `scripts/build-phoneme-<ターゲット>.sh` | 4 段階ビルドスクリプト | 既存スクリプトを複製して調整 |

`javacall/implementation/` は原則変更しません。変更するのはターゲットに存在しない機能（スレッド、`dirent`、フレームバッファ等）を条件付きで除外するときのみで、既存の例が `VKVM_NO_THREADS` / `VKVM_NO_DIRENT` / `VKVM_NO_FRAMEBUFFER` です。

### `configuration/` と `implementation/` の使い分け

| ディレクトリ | 単位 | 追加するタイミング |
|---|---|---|
| `javacall/configuration/` | port 1 つ（= ターゲット 1 つ） | 新しい機種・ツールチェーンを追加するとき |
| `javacall/implementation/` | 機能 1 つ | 新しい共有機能を実装するとき |

- `javacall/configuration/<名前>/` は「OS とツールチェーンが何を提供するか」で決まる port であり、フロントエンドには依存しません。同じ Linux port から `runMidlet` と libretro コアの両方をビルドできます。
- たとえば `configuration/vita` で `-DVKVM_NO_FRAMEBUFFER` を指定する根拠は「VitaSDK に `linux/fb.h` も `sys/mman.h` もない」というツールチェーンの事実です。Linux は `/dev/fb0` を持つため `present_fb.c` を通常通りビルドし、libretro コアは実行時に出力先を差し替えます。
- `implementation/` 配下の条件フラグは、フロントエンド側の Makefile ではなく、必ず `configuration/<ターゲット>/environment.gmk` に記述します（フロントエンドの Makefile に書いても `implementation/common/` のビルドに届きません）。

### フロントエンドが `configuration/` の軸にならない理由（slave mode）

すべての主要ターゲットは `SUBSYSTEM_EVENTS_MODULES=slave_mode` を採用しています。`javacall/build/common.gmk:102` がこの指定を見て、`implementation/share/events/events_slave_mode.c` を差し込みます。

slave mode では VM がメインループを所有せず、`javanotify_vm_timeslice()` が 1 スライス実行して次の待機時間を返します。これにより、`libretro` は `retro_run` から、`runMidlet` は自前ループから呼ぶだけの違いに収まり、ループの差が javacall へ漏れません。

新しいフロントエンドを追加する際は、まず slave mode で動かせるかを確認してください（master mode はこのリポジトリで実績がありません）。

## phoneME 側に追加するファイル

phoneME 本体がターゲット軸を持っているため、所定のディレクトリに配置します。

```text
cldc/build/javacall_<名前>/
├── Makefile                          (上流のコピーで可)
└── javacall_<名前>.cfg               (ターゲット固有フラグを記述)
pcsl/types/javacall_<cpu>_gcc/
└── java_types_md.h                   (型定義。ILP32 なら既存のコピーで可)
pcsl/makefiles/platforms/javacall_<cpu>_gcc.gmk
```

これらは通常のソースとして直接編集し、同じ PR でビルドスクリプトと文書も更新します。

## ビルドの 4 段階

どのターゲットも同じ順序でビルドします（`scripts/build-phoneme-rp2350.sh` が参考になります）。

```text
1. javacall   移植層の C ソースをターゲットのツールチェーンでコンパイル
2. pcsl       phoneME の下層ライブラリ
3. CLDC       ホスト用生成器（romgen / loopgen）とターゲット用 VM を別々にビルド
4. MIDP       libjvm.a を生成
```

## つまずきやすい箇所

### 生成器はホスト上で 32-bit として実行する必要がある

CLDC のビルド中に実行される `romgen` は、クラスを解析して ROM イメージ（`.rodata` 定数）を生成するホスト側プログラムです。CLDC HI のオブジェクトモデルが 32-bit 固定（参照を `int` に格納し、VM ソースに `_LP64` 分岐がない）のため、`romgen` も 32-bit でビルドしてホスト上で実行する必要があります（ホスト別の設定は [BUILDING.md](BUILDING.md) を参照）。

そのため、各ビルドスクリプトは CLDC を 2 回呼び出します（1 回目がホスト用 `romgen`、2 回目がターゲット用 `_product`）。

### ビルドオプションを追加したらターゲットへの到達を検証する

CMake オプションがビルドスクリプトから転送されていなくてもビルド自体は警告なしで成功し、既定値のまま動作してしまいます。オプションを追加する際は次の 2 か所を揃え、`scripts/check-options.sh`（`scripts/check.sh` から自動実行）で検査します。

| 変更箇所 | 内容 |
|---|---|
| `targets/<機種>/CMakeLists.txt` | `option()` または `set(... CACHE ...)` で宣言し、`target_compile_definitions` で渡す |
| `scripts/build-<機種>.sh` | 転送リストへ追加（意図的に渡さない場合は `scripts/check-options.sh` の `KNOWN_UNFORWARDED` に理由付きで登録） |

実機に書き込まずにマクロの実効値を確認するには、ビルドが生成した `flags.make` を使ってプリプロセスします。

```sh
# リポジトリのルートで実行（F は対象ボードの flags.make）
F=build/rp2350-pico2/CMakeFiles/micromidp.dir/flags.make
eval "C=( $(sed -n 's/^C_FLAGS = //p'    $F) )"
eval "D=( $(sed -n 's/^C_DEFINES = //p'  $F) )"
eval "I=( $(sed -n 's/^C_INCLUDES = //p' $F) )"
arm-none-eabi-gcc -E -dM "${C[@]}" "${D[@]}" "${I[@]}" targets/rp2350/src/main.c |
    grep -E '^#define (VKVM_HEAP_KB|VKVM_POOL_KB|VKVM_HAS_AUDIO) '
```

- `VKVM_BOARD_HEADER` の引用符を崩さないため、`-D` を個別抽出せず行ごと `eval` します。
- SDK ヘッダがエラーを出さないよう `C_FLAGS` も一緒に渡します。include パスは絶対パスのため `cd` は不要です。

| 失敗パターン | 検出できる場所 |
|---|---|
| ヘッダが値を上書きする | コンパイラの再定義警告、または上のプリプロセス出力 |
| スクリプトが値を渡さない | `scripts/check-options.sh` |
| CMake が既定値を消す | 基板ファイルが既定を持つ変数に `set(... CACHE ...)` を書かない |

実機起動時のバナー（`targets/rp2350/src/main.c` の `build_banner`）もマクロの実効値を出力するため、最終確認として利用できます。

### `make` のフラグ変更と `vkvm_flag_guard`

`make` はコンパイルフラグの変化を追跡しないため、異なるフラグで再ビルドすると古いオブジェクトが混在したライブラリが作られる恐れがあります。新しいビルドスクリプトでも `scripts/lib/build-guard.sh` の `vkvm_flag_guard` を必ず呼び出してください。

### MIDP のフラグ継承とアーキテクチャ検査

MIDP は CLDC のフラグを自動継承しません。欠落するとリンク時に `conflicting CPU architectures 17/2` のようなエラーが出るため、`vkvm_check_arch` でアーカイブ内のアーキテクチャ一致を検査します。

### `EXTRA_CFLAGS` をコマンドラインで渡さない

コマンドライン引数で `EXTRA_CFLAGS` を渡すと、MIDP ビルドファイル内の `EXTRA_CFLAGS +=`（インクルードパスを含む）が上書きされてヘッダ欠損エラーになります。代わりに `MICROMIDP_TARGET_CFLAGS` を使用してください（受け口は `midp/build/common/makefiles/javacall.gmk`）。

### `TARGET_CPU` を安易に変えない

`gcc.gmk` が認識しない `TARGET_CPU` を指定するとツールチェーンパスが古い既定値に固定され、さらに AMS 実装の選択もずれて画面も AMS もないバイナリがリンク成功してしまいます。ツールチェーンの指定には `GNU_TOOLS_DIR` を使用してください。

### 標準ライブラリが足りない組み込みターゲット

組み込みターゲットで必要なのは `libjvm.a` のみです。単体実行ファイル `runMidlet` のリンクは `-lpthread` や `-lnsl` 不足で失敗しますが想定内のため、各スクリプトは `-k` や `|| true` を付け、成否はアーカイブの生成有無で判定します。

## 診断出力の設計方針

新しいターゲットでは、シリアルログを見られない環境でも状態を判別できるよう、画面または LED による診断手段を用意してください。特に「静止しているが正常」と「ハング」を区別できる動く要素（RP2350 の LED 明滅やローディング画面のアニメーションなど）を入れることを推奨します。

## オプションの文字入力ダイアログ

`targets/common/include/vkvm_dialog.h` は、文字入力ダイアログのための省略可能な port です。
バックエンドを登録しないターゲットは、要求を受け付けず、従来の入力モードを使います。
対応するターゲットは、`vkvm_dialog_init()` で `request`、`cancel`、任意で `available` を登録します。
`request` が受け取る値（UTF-8 のラベルと現在の文字列、MIDP の制約、UTF-16 単位の最大長、要求 ID）は借用です。
結果は、同じ ID と文字列（取り消しは NULL）を `vkvm_dialog_complete()` に渡します。
文字列はコピーされ、MIDP のイベントキューに入り、VM が起こされます。
I/O のコールバックから Java を呼ばないでください。画面を離れたあとに届いた古い ID は受け付けません。
Linux の実装例は、イベントキューへの受け渡しが `targets/common/vkvm_dialog_queue.c`、Wayland に依存しない非同期の Unix ソケットが `targets/linuxdev/src/ldev_dialog.c` です。
長い文字列を渡すターゲットは、JavaCall のイベントキューと受信バッファの大きさも確かめます（`JAVACALL_IME_TEXT_MAX`）。

## オプションの OS ソフトキーバー

`targets/common/include/vkvm_softkeys.h` は、OS のソフトキーバーが使えるかどうかと、左右のラベルを渡す省略可能な port です。
バックエンドを登録しないターゲットでは常に使えない扱いになり、MIDP が画面内にソフトキーを描きます。
ラベルの文字列は借用の UTF-8 です。
Linux では、ソケットの読み書きを VM の外のループで非同期に行い、切断と再接続を MIDP のイベントで Java に知らせます。
既定（`auto`）ではスキンの高さは変えず、OS のバーが使える間は画面内のソフトキーの行を空白にします。
常にバーを表示する環境は `vkvm_softkeys_give_row(1)` で行をバーに譲れます。このとき行の高さは 0 になり、通常の Canvas が画面の高さをすべて使います（linuxdev の `--softkeys bar`）。
MIDlet が背面に回るとラベルを消し、前面に戻ると今のコマンドを送り直します。

# 新しいターゲットを足す

最初に、足したいものがターゲットなのかボードなのかを決めます。

| | 足すもの | 例 |
|---|---|---|
| ボード / プラットフォーム | `targets/<ターゲット>/boards/*.h` 1 ファイル | RP2350B-MINI-A、ESP32-S3-Nano |
| ターゲット | 以下のすべて | `rp2350` / `esp32s3` / `libretro` |

同じ SDK の上に載るものはボードです。
RP2350 のボードが 3 枚あってもターゲットは 1 つで、`javacall/configuration/` と phoneME のビルド設定も共有します。
新しいターゲットが必要になるのは、移植層が載る土台（Pico SDK、ESP-IDF、libretro API）が変わるときだけです。

以下はターゲットを足す場合の説明です。

## 共通コードが持つもの：MIDP の起動手順

MIDP の起動手順は `targets/common/vkvm_ams.c` が持っており、新しいターゲットで書く必要はありません。

| | |
|---|---|
| `vkvm_ams_load_properties()` | プロパティ DB の読み込みとプール指定。セッションごとに呼ぶ |
| `vkvm_ams_seed_manager()` | AMS のアイコン 12 個を suite ストアへ |
| `vkvm_ams_argv_install()` / `_manager()` / `_suite()` | runMidlet に渡す引数 |

一方、メインループは共有していません。
マイコンは `main()` を持ってセッション終了までブロックし、libretro コアは 1 フレームに 1 回呼ばれて戻ります。
どちらかの形に合わせると、もう一方にスケジューラを書く必要があり、共有で減る重複よりもコードが増えます。
そのため、ループは各ターゲットが持ちます（40 行ほど）。

共有する javacall 実装は `javacall/implementation/` に置き、ターゲット固有の機能とツールチェーンの差は `javacall/configuration/` で選択します。

RP2350、ESP32-S3、Linux、PS Vita は、CLDC の VM 本体を `arch = c`（C インタプリタ）構成でビルドします。
これらの構成には生成アセンブリもコンパイラも無く、VM 側にターゲット依存がありません。
例外は Windows MSVC 版（`javacall_i386_vc`、`arch = i386`）で、VM は動的コンパイラを含みます（[JIT.md](JIT.md)）。

## 3 つのディレクトリは、それぞれ別の軸で分かれている

3 つのディレクトリで、同じ名前が並ぶとは限りません。
配置の例を示します。

```
javacall/configuration   linux  vita  windows-mingw  esp32s3  rp2350
cldc/build               javacall_esp32s3  javacall_c_linux  javacall_vita  javacall_rp2350
targets                  esp32s3  libretro                                  rp2350  (+common)
```

どれも個別には正しく、分ける軸が異なります。

| ディレクトリ | 分ける軸 | 例 |
|---|---|---|
| `javacall/configuration/` | OS とツールチェーン | Linux・Vita・MinGW・MCU の port を分ける |
| `cldc/build/javacall_*` | phoneME 側の機種 | Windows は上流の `javacall_i386_vc` を使う |
| `targets/` | 移植層が何の上に載るか | Pico SDK / ESP-IDF / libretro API |

探しているものが見つからないときは、別の軸のディレクトリを見ている可能性があります。
たとえば libretro は、Linux または Vita の javacall port の上で動くフロントエンドです。
MSVC の設定は `javacall/configuration/phoneMEFeature/win32_x86/`、MinGW の設定は `javacall/configuration/windows-mingw/` にあります。

## 書くもの

| 場所 | 中身 | 目安 |
|---|---|---|
| `javacall/configuration/<名前>/` | javacall の port。ターゲット 1 つにつき 1 つ作る | 約 160 行 |
| `cldc/build/javacall_<名前>/`、`pcsl/` | phoneME 側の設定 | 約 200 行 |
| `targets/<名前>/` | 画面・入力・保存を実際の周辺機器につなぐコード | 作業の大半 |
| `targets/common/` | 全ターゲットで共有。`vkvm_ams.c` が MIDP の起動手順を持つ | 書かない |
| `scripts/build-phoneme-<ターゲット>.sh` | 4 段のビルド | 既存をコピーして値を変える |

`javacall/implementation/` は原則として変更しません。
変更するのは、そのターゲットに無いもの（スレッド、`dirent`、フレームバッファ）を条件付きで外すときだけで、既存の例が `VKVM_NO_THREADS` / `VKVM_NO_DIRENT` / `VKVM_NO_FRAMEBUFFER` です。

### configuration と implementation の違い

`javacall/configuration/<名前>/` が表すのは javacall の port で、特定の OS 向けの製品ではありません。

port は、OS とツールチェーンが何を提供するかで決まります。
そのため port はフロントエンドに依存せず、同じ port から runMidlet も libretro コアもビルドできます。

port の設定を決める根拠は、OS とツールチェーンが提供するものに限ります。
実行時にフロントエンドが何をするかを根拠にすると、その port は別のフロントエンドから使えなくなります。
例として、`configuration/vita` の `-DVKVM_NO_FRAMEBUFFER` の根拠は「VitaSDK に `linux/fb.h` も `sys/mman.h` も無いのでコンパイルできない」というツールチェーンの事実です。
Linux は `/dev/fb0` を持つので `present_fb.c` をビルドし、libretro コアは実行時に出力先を差し替えます。
同じ port で 2 つのフロントエンドが動き、フラグは不要です。
実行時の事情を根拠に `-DVKVM_NO_FRAMEBUFFER` を入れていた場合、Linux ではどちらか一方しかビルドできなくなります。

| | 単位 | 増やすとき |
|---|---|---|
| `javacall/configuration/` | port 1 つ（= ターゲット 1 つ） | 新しい機種を足すとき |
| `javacall/implementation/` | 機能 1 つ | 新しい機能を書くとき |

`implementation/common/` と `implementation/midp/` は、linux・vita・rp2350・esp32s3 がそのまま共有しています。
機種名でディレクトリを増やす場所ではありません。

この 2 つを取り違えると、定義したフラグが読まれないまま無視されます。
`VKVM_NO_FRAMEBUFFER` のような javacall の条件は、libretro の Makefile ではなく `configuration/<ターゲット>/environment.gmk` から渡します。
フロントエンドの Makefile にだけ書いた定義は `implementation/common/` のビルドに届きません。
`implementation/` の下のファイルを条件で外すフラグは、`configuration/<ターゲット>/environment.gmk` に書きます。

### フロントエンドが configuration の軸にならない理由

libretro、runMidlet、Windows のフロントエンドは `configuration/` に現れません。
Linux では libretro コアと runMidlet が同じ `build/linux/<arch>/` を使います。

これは slave mode を選んでいるために成り立っています。
メインループをどちらが持つかは javacall の設定です。

```sh
SUBSYSTEM_EVENTS_MODULES=slave_mode    # 5 ターゲットすべてがこれ
```

`javacall/build/common.gmk:102` がこの値を見て、`implementation/share/events/events_slave_mode.c` を各ターゲットの `events.c` と差し替えます（`FILTER_OBJECTS+=events.obj`）。
master mode を選んだターゲットがあれば、フロントエンドの違いが javacall まで届きます。

slave mode では VM がループを持ちません。
`javanotify_vm_timeslice()` が 1 スライス実行して戻り、次に呼ぶまでの時間を返します。
そのため違いは次の点だけになり、ループは `targets/` の中に収まります。

- libretro コアは `retro_run` から 1 回呼ぶ（`targets/libretro/src/libretro_core.c` 冒頭）
- runMidlet は自分のループから呼ぶ

ループの持ちかたはフロントエンドごとに異なりますが、slave mode によってその違いが javacall に届きません。

新しいフロントエンドを足すときは、slave mode で動かせるかを確認します。
動かせるなら `configuration/` に足すものはありません。
動かせない場合は、`configuration/` に項目を足す前に設計を見直します（master mode はこのツリーのどのターゲットも使っておらず、動作実績がありません）。

Windows の MinGW ビルドは `javacall/configuration/windows-mingw/` を使い、`scripts/build-phoneme-windows-mingw.sh` がスタックと libretro コアをビルドします。
MSVC の単体フロントエンドは `javacall/configuration/phoneMEFeature/win32_x86/` を使います。
port はフロントエンドの名前ではなく、OS とツールチェーンが提供する機能で選びます。

## phoneME 側に足すファイル

phoneME 自身がターゲットの軸を持っているので、置き場所は決まっています。
上流にも `javacall_arm_ads`、`javacall_i386_vc` などが最初から並んでいます。

```
cldc/build/javacall_<名前>/
│   ├── Makefile                     （上流のコピーでよい）
│   └── javacall_<名前>.cfg          ★ここにターゲットのフラグを書く
pcsl/types/javacall_<cpu>_gcc/
│   └── java_types_md.h              （型定義。ILP32 なら既存のコピーでよい）
pcsl/makefiles/platforms/javacall_<cpu>_gcc.gmk
```

これらは通常のソースとして直接編集し、同じ PR でビルドスクリプトと文書も更新します。

## ビルドの 4 段

どのターゲットも同じ順序です。
`scripts/build-phoneme-rp2350.sh` が最も読みやすい例です。

```
1. javacall   この移植の C をターゲットのツールチェーンでコンパイル
2. pcsl       phoneME の下回り
3. CLDC       ★生成器はホストで、VM はターゲットでビルドする（下記）
4. MIDP       libjvm.a ができる。ここまでが「VM」
```

## つまずきやすい箇所

### 生成器はホストで動き、32bit である必要がある

CLDC のビルドは途中で `romgen` を実行します。
`romgen` はクラスをビルド時に解析して ROM イメージ（`.rodata` に置く定数イメージ）を作るプログラムで、ターゲットではなくビルドマシンの上で動きます。

`romgen` は 32bit でビルドする必要があります。
CLDC HI のオブジェクトモデルは 32bit 固定で（参照を `int` に格納し、VM ソースに `_LP64` の分岐は無い）、`romgen` はそのモデルのままイメージを組み立てるためです。
詳細と対処は README の「必要なもの」を参照してください。

そのため、各スクリプトは CLDC のビルドを 2 回呼びます。
1 回目は `romgen` をホスト用に、2 回目は `_product` をターゲット用にビルドし、`GCC_PREFIX` は両者で異なります。

### ビルドオプションを足したら、ターゲットに届いたことを確かめる

オプションがターゲットに届かなくても、ビルドは失敗しません。
ビルドは成功し、基板の既定値で動き、指定していない構成の結果を報告します。
ビルドから見るとオプションは何も要求されていないので、警告も出ません。

したがって、オプションを足したら受け渡しを検証します。
設定の受け渡しは `scripts/check-options.sh` とプリプロセス結果で確認します。

#### 変更する 2 か所

| | |
|---|---|
| `targets/<機種>/CMakeLists.txt` | `option()` か `set(... CACHE ...)` で宣言し、`target_compile_definitions` で渡す |
| `scripts/build-<機種>.sh` | 転送リストに追加し、`scripts/check-options.sh` で CMake の宣言との対応を検査する |

`scripts/check-options.sh` がこの 2 つを突き合わせます（`scripts/check.sh` から呼ばれます）。
意図的に渡さないものは、そのスクリプトの `KNOWN_UNFORWARDED` に理由を付けて書きます。

#### 実機に書き込まずに確認する

ビルド自身の定義でプリプロセスすると、マクロが最終的にどの値に解決されたかが分かります。

```sh
# リポジトリのルートで。F はそのボードの flags.make
F=build/rp2350-pico2/CMakeFiles/micromidp.dir/flags.make
eval "C=( $(sed -n 's/^C_FLAGS = //p'    $F) )"
eval "D=( $(sed -n 's/^C_DEFINES = //p'  $F) )"
eval "I=( $(sed -n 's/^C_INCLUDES = //p' $F) )"
arm-none-eabi-gcc -E -dM "${C[@]}" "${D[@]}" "${I[@]}" targets/rp2350/src/main.c |
    grep -E '^#define (VKVM_HEAP_KB|VKVM_POOL_KB|VKVM_HAS_AUDIO) '
```

各行は上のように `eval` で読み込み、`-D` を個別に拾い直すことはしません。
`VKVM_BOARD_HEADER` は引用符を含むので、`grep -o '\-D[^ ]*'` のように拾うと基板ヘッダが読まれず、実際には定義されているマクロが未定義と表示されます。

`C_FLAGS` も渡します。
省略しても結果は出ますが、SDK のヘッダが `#error no SW_SPIN_TRY_LOCK ...` を出力するので、失敗したように見えます。

include パスは CMake が絶対パスで書くため、ビルドディレクトリへ移動する必要はありません。

#### 失敗の型と検出できる場所

| 型 | 検出できる場所 |
|---|---|
| ヘッダが値を上書きする | コンパイラの再定義警告。上のプリプロセスでも見える |
| スクリプトが値を渡さない | `check-options.sh` だけ。CMake の側では整合して見える |
| CMake が自身の既定値を消す | 同名のキャッシュエントリを作ると通常変数が消える。基板ファイルが既定値を持つものに `set(... CACHE ...)` を書かない |

最後の確認手段は起動時のバナーです（`targets/rp2350/src/main.c` の `build_banner`）。
バナーは CMake が渡した値ではなくマクロの実効値を表示するので、上の 3 つすべてを検出できます。
ただし実機に書き込まないと読めないので、最初に使う手段ではありません。

### `make` はコンパイルフラグの変化を追わない

別のフラグでビルドし直すと、古いフラグのオブジェクトが混ざったライブラリができます。
このライブラリはリンクも実行も通り、実行ごとに異なる結果を出します。
`scripts/lib/build-guard.sh` の `vkvm_flag_guard` が、フラグの署名が変わったときに出力先を消します。
新しいスクリプトでも `vkvm_flag_guard` を呼びます。

### MIDP は CLDC のフラグを継承しない

MIDP にフラグを渡さないと、リンク時に `conflicting CPU architectures 17/2` が出ます（数字だけで、ファイル名は出ません）。
`vkvm_check_arch` が、アーカイブ内のアーキテクチャが 1 種類であることを検査します。

### `EXTRA_CFLAGS` をコマンドラインで渡さない

コマンドラインで `EXTRA_CFLAGS` を渡すと、MIDP のビルドファイル内の `EXTRA_CFLAGS +=`（インクルードパスの指定を含む）がすべて上書きされます。
症状はヘッダが見つからないというエラーで、フラグの問題には見えません。
代わりに `MICROMIDP_TARGET_CFLAGS` を使います（受け口は `midp/build/common/makefiles/javacall.gmk` にあります）。

### `TARGET_CPU` は変えない

`gcc.gmk` が知らない `TARGET_CPU` の値を渡すと、ツールチェーンの位置が 2004 年当時のパスに固定されます。
また `TARGET_CPU` はどの AMS 実装をビルドするかも決めているので、変えると画面も AMS も含まないバイナリがリンクに成功したままでき、VM は 1 タイムスライスで終了します。
ツールチェーンは `GNU_TOOLS_DIR` で指定します（`gcc.gmk` は `TARGET_CPU` より先にこちらを見ます）。

### 標準ライブラリが足りないターゲット

組み込みターゲットで必要なのは `libjvm.a` だけです。
`runMidlet`（単体実行ファイル）のリンクは `-lpthread` や `-lnsl` が無いため失敗しますが、組み込みでは使いません。
各スクリプトが `-k` や `|| true` を付けているのはこのためで、成否はアーカイブの有無で判定します。

## 診断の出力

新しいターゲットのコードを書くときは、診断を画面で読める形にします。
実機確認を、ログを見られない利用者に依頼することがあるためです。
特に、静止している画面が正常なのかハングなのかを区別できる、動く要素を用意します。
RP2350 では LED の明滅がこの役割を持ちます。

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
スキンの高さは変えず、OS のバーが使える間は画面内のソフトキーの行を空白にします。
MIDlet が背面に回るとラベルを消し、前面に戻ると今のコマンドを送り直します。

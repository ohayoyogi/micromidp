# micromidp — libretro コア

phoneME Feature（CLDC HI + Sun の MIDP）を、`../../javacall` の移植層を経由して埋め込むコアです。
VM はコアの中にあり、実行する機械に JVM は要りません。

## このコアを変更する前に

`targets/libretro/src/` と `targets/libretro/vita/` の対応する層を先に読んでください。
実機固有の事実（ScePvf のグリフ寸法、RetroArch のビューポート再計算の条件、`app0:` の読み取り専用）は、対応する Vita 層のソースコメントに記載しています。
ScePvf のグリフ寸法、ビューポート、レターボックスは、これらの実装とコメントを確認してから変更します。

## 動作確認（2026-08-20、armhf）

```
$ ./test_frontend_pme static ../out/core-pme-system /tmp/bootmark.jar 800
[core INFO ] [micromidp] installing file:////tmp/bootmark.jar
[core INFO ] [micromidp] installed
[core INFO ] [micromidp] started
MARK-PAINT 176x192
[FE] distinct frames  : 54
```

インストール、起動、描画、入力が通ります。

## 入力

libretro コアは RetroPad の論理ボタンを次の MIDP キーへ変換します。

| RetroPad | MIDP キー | 用途 |
|---|---|---|
| 上下左右 | 上下左右 | 方向入力 |
| B | SELECT | 決定・Fire |
| A | `9` | 数字入力 |
| Y | `1` | 数字入力 |
| X | `3` | 数字入力 |
| L | SOFT1 | 左ソフトキー |
| R | SOFT2 | 右ソフトキー |
| L2 | `7` | 数字入力 |
| R2 | `0` | 数字入力 |

キーボードは RetroPad への変換を介さず、直接読み取ります。

| キーボード | MIDP の操作 | 割当の理由 |
|---|---|---|
| 矢印キー | 上下左右 | キーの方向と操作を一致させる |
| Enter / テンキー Enter | 決定（SELECT） | 通常の決定操作に合わせる |
| F1 / F2 | 左 / 右ソフトキー | 隣り合うキーの左から右の順序に合わせる |
| 数字列 / テンキーの `0`〜`9` | 同じ数字 | キーに書かれた数字を入力する |
| `*` / `#` の文字入力 | 同じ記号 | 使用中のキーボード配列に従う |
| `.` / `/`（Shift 不要） | `*` / `#` | テンキーがないキーボードでも、隣り合うキーで入力する |
| テンキー `*` / `/` | `*` / `#` | 記号文字を報告しないフロントエンドでも入力できる代替 |
| Backspace | 削除 | 通常の削除操作に合わせる |

数字の `5` と決定は別の MIDP キーです。AMS での決定には Enter を使います。`.` / `/` は電話の `*` / `#` を入力する代替であり、表記どおりの入力ではありません。日本語キーボードで Shift を使った記号入力が届かない場合にも、この 2 キーを使えます。文字イベントでは配列で生成された `*` / `#` も受け取ります。キーボードコールバックに対応しないフロントエンドでは、キー状態を読み取る方式に切り替え、`.` / `/` またはテンキーの代替を使います。

RetroArch では[Game Focus](https://docs.libretro.com/guides/input-and-controls/#cores-with-direct-keyboard-input)を有効にします。既定の切替キーは Scroll Lock です。これにより、キーボードから RetroPad への割当による二重入力と、F1 のメニューなどのホットキーとの競合を避けます。メニューを開くときは Game Focus を解除してください。以前のコア別リマップを保存している場合は、変更後の対応に合わせて再設定してください。

ゲームパッドでは左右の肩ボタン L/R を左右ソフトキーにします。通常層では、phoneME で GAME_A〜D にも対応する `1/3/7/9` と `0` を A/Y/X/L2/R2 へ割り当てます。数字全体が必要な場合は START を押しながら入力します。START＋方向キーは電話の配置に合わせて、上/左/下/右を `8/4/2/6`、START＋B を `5`、START＋L/R を `*`/`#` として扱います。START 単体は入力を生成しません。SELECT は未割当です。

Vita の `L+R+START+SELECT` がすべて押されたフレームでは L/R を抑制します。これは RetroArch のメニュー操作と左右ソフトキーを分離するためです。組合せが揃う前の個別押下は通常層または数字層の入力になります。

キーボードは物理キーごとに押下・解放を追跡し、フロントエンドが報告するリピートを渡します。ゲームパッドとキーボードのポーリング方式では状態変化だけを渡し、自動リピートは生成しません。

## コアが小さい理由

コアは javacall の slave mode を使います。
`javanotify_vm_timeslice()` は 1 スライス実行して戻り、戻り値で次に呼ぶまでの時間を返します。
これは `retro_run` の呼び出し規約と同じ形なので、VM を動かす処理は 1 行で済みます。
native 呼び出しもこの規約を保つので、libretro のフレーム処理は止まりません。

## 静的コアと共有コア

Vita には dlopen が無いため、RetroArch 本体へ `.a` を静的リンクします。
Linux の RetroArch は `.so` を dlopen するため、phoneME、MIDP、CLDC、PCSL を含む全スタックを `-fPIC` 付きで別の出力先へビルドします。
Pi 2 / Pi 4 向けの配布物はこの共有コアです。

`frontend` は Vita 相当の静的リンクを、`dynamic-frontend` は Linux RetroArch 相当の dlopen を検証します。

## ビルド

Linux では、まず libretro に依存しない [Linux 用 phoneME スタック](../../docs/LINUX.md) をビルドし、次にこの接続層をビルドします。
JDK、ツールチェーン、ABI の選択、互換名はそちらを参照してください。

```sh
JDK8=/path/to/jdk8 scripts/build-phoneme-linux.sh
make -C targets/libretro frontend

# Linux RetroArch用
JDK8=/path/to/jdk8 LINUX_PIC=1 scripts/build-phoneme-linux.sh
LINUX_PIC=1 SHARED=1 make -C targets/libretro dynamic-frontend
```

共通スタックは `build/linux/<arch>/`、PIC 版は `build/linux/<arch>-pic/` に生成します。
接続層の `micromidp_libretro.a`・`test_frontend_pme`・`obj/` は `build/libretro/<arch>/`、共有コアと dlopen フロントエンドは `build/libretro/<arch>-pic/` に生成します。
`<arch>` は `i386` または `armhf` で、スクリプトと make は同じ設定表を読みます。
出力先を変更する場合は、両方に同じ `LINUX_BUILD_ROOT` を渡し、make には接続層の `LIBRETRO_BUILD_ROOT` も指定します。
旧変数だけを指定した場合も互換動作します。

音声の標本化周波数（`AUDIO_RATE`）とシンセの実装（`VKVM_SYNTH`）は make の変数で選びます。
値と出力先の選び方は [AUDIO.md](../../docs/AUDIO.md) の「libretro」の節にあります。

従来の `targets/libretro/test_frontend_pme` と `.a` は、最後に make で選んだ構成への互換リンクで、実体は共有しません。
`make clean RUNNER_ARCH=i386` は接続層の i386 生成物だけを消し、armhf や共通スタックは消しません。

システムディレクトリにコピーするのは、選択した共通スタックの `midp/lib/`・`midp/appdb/` と `midp/bin/i386/jwc_properties.ini`（armhf では `bin/arm`）です。
確認範囲は [STATUS.md](../../docs/STATUS.md) にあります。


Vita:

```sh
./scripts/build-phoneme-vita.sh             # スタック一式 + コア（vitasdk）
./scripts/build-vita-vpk.sh                 # RetroArch に組み込んで vpk
# → out/vita/micromidp_vita.vpk （TITLEID VKVM00003）
```

Vita 版は 1 つの `.a` にすべてをまとめます。
RetroArch の Vita ビルドは `libretro_vita.a` を 1 つだけリンクし、コアが依存ライブラリを持ち込む仕組みがありません。
`scripts/mergelib` で、コアのオブジェクト、`libjvm.a`、`libjavacall.a` を 1 つに統合します。

ビルドはホスト側とターゲット側に分けます。
CLDC は romgen / loopgen を実行して ROM を作り、MIDP は preverify を実行しますが、Vita のバイナリはホストで実行できません。
そこでホスト側は armhf（ビルドホストでネイティブ実行できる）でビルドし、ターゲット側だけを vitasdk コンテナでビルドします。
コンテナにはホストの armhf ランタイムをマウントします。
マウントしないと romgen が「No such file or directory」で失敗し、このメッセージはローダではなくプログラムの名前を示すので、原因が分かりにくくなります。

MIDP の `runMidlet`（単体実行ファイル）は Vita ではリンクに失敗します（`-lnsl` を要求するため）。
コアは `libjvm.a` を直接リンクし、実行ファイルは使わないので、この失敗は影響しません。

実行:

```sh
VITAKVM_SAVE_DIR=/tmp/pmesave \
  ./test_frontend_pme static ../out/core-pme-system <content.jar> 800
```

`VITAKVM_DUMP=<frame>` と `VITAKVM_DUMP_FILE=x.ppm` でフレームを書き出せます。


Windows（`.dll`、Linux からクロスビルド）:

```sh
JDK8=/path/to/jdk8 ./scripts/build-phoneme-windows-mingw.sh   # スタック一式
make -C targets/libretro platform=win                         # → micromidp_libretro.dll
```

これは MSVC の `build-phoneme-windows.sh` とは別のビルドで、両者の成果物は用途が異なります。
MSVC のビルドは Windows 上で動き、上流の `phoneMEFeature/win32_x86` javacall をビルドします（`runMidlet.exe` はこちら）。
MinGW のビルドは本プロジェクトの `javacall/implementation/`、つまり MCU ターゲットと同じ移植層を Windows 向けにビルドし、コアの共通コードとターゲット固有のフロントエンドを分けます。

必要なのは `gcc-mingw-w64-i686-posix` と `g++-mingw-w64-i686-posix` です。
win32 スレッド版ではビルドできません。
`net_posix` は名前解決を pthread で行い、win32 版には pthread が無いためです。
この失敗はスタックをすべてビルドした後の最後のリンクで、`libjavacall.a` 内の未解決シンボルとして現れます。

リンクの形はプラットフォームごとに 3 通りあります。
Vita は 1 つの `.a` にまとめ、Unix はフロントエンド側がライブラリを並べてリンクします。
Windows は `.dll` で、スタックを `--start-group` で解決してから `-shared` に渡します。
`-static` で libgcc・libstdc++・winpthread を取り込むので、完成した DLL の依存は KERNEL32 / WS2_32 / msvcrt だけです。
RetroArch のコアは 1 ファイルで完結する必要があり、`libwinpthread-1.dll` に依存する DLL は、依存先が無いことを示すメッセージだけを出して読み込みに失敗します。

### RetroArch で JAR を読み込む

JAR は「コアをロード」では選びません。この画面では `cores/micromidp_libretro.dll` を選び、コアを読み込んだ後に「コンテンツをロード」から `*.jar` または `*.jad` を選びます。JAR を省略して起動すると、コンテンツを持たないアプリケーションマネージャを起動します。

`*.jar` がコンテンツ一覧に出ない場合は、`info/micromidp_libretro.info` を RetroArch の Core Info ディレクトリへ置き、RetroArch を終了してから `info/core_info.cache` を削除してください。次回起動時にキャッシュが再生成されます。配布パッケージにはこの更新を自動で行う `info/core_info.refresh` を含めています。

ホスト側とターゲット側を分ける点は Vita と同じです。
CLDC は romgen を実行して ROM を作るので、Windows 向けにクロスコンパイルした romgen は Linux で動きません。
生成器はホストの gcc で、VM だけを MinGW でビルドします。
スクリプトはこれを 2 回の make 呼び出しで行います。

## 検証用の MIDlet

```sh
./scripts/build-content.sh          # → out/*.jar
```

| | 確認する内容 |
|---|---|
| `size.jar` | 画面の枠、RGB、正方形と円、Canvas 寸法を確認する診断 |
| `text.jar` | キー押下・解放・リピート、Command、文字・数字入力を確認する診断 |
| `rms.jar` | RecordStore の保存、close/reopen、次回起動時の読み戻しを確認する診断 |
| `hello-midlet.jar` | 最小の起動・描画確認。Windows と開発用の standalone sample |

各アプリのソースと用途は [samples/README.md](../../samples/README.md)、操作手順は [診断手順](../../docs/DIAGNOSTICS.md) を参照してください。

このツリーの phoneME 用に preverify した JAR を使います。
miniJVM 用の JAR は preverify されていません。
CLDC HI は preverify 済みのクラスしか受け付けないので、そうした JAR はインストールに成功し、起動時に理由の無いアラートを出します（`Logging.report` がアラートの後にあるので、ログにも出ません）。
判別は `StackMap` 属性の有無で行い、`scripts/build-content.sh` は最後にこれを検査します。

## インストールの流れ（RetroArch のライフサイクルに合わせる）

`retro_load_game` ではインストールしません。
`retro_load_game` は同期呼び出しで、その間はフレームも入力も返らないので、20 秒かかるインストールはフロントエンドのハングと区別できません。
実機ではクラッシュとも区別できません。

slave mode なので、インストーラも MIDlet と同じく `retro_run` から 1 スライスずつ動かせます。
その間のフレームはフロントエンドが表示できます。

```
retro_load_game    保存先を決め、_suites.dat の有無を見て次の状態を決めるだけ。即座に返る
  ├─ 未インストール → STATE_INSTALL
  └─ インストール済 → STATE_START

retro_run
  STATE_INSTALL    1 フレーム目でインストーラのセッションを開始（画面が出てから始まる）
                   以降 1 スライス/フレーム。ローディング画面を描く
                   完了（-2）→ STATE_START / 60 秒で打ち切り → STATE_FAILED
  STATE_START      MIDlet のセッションを開始 → STATE_RUNNING
  STATE_RUNNING    入力を送り、1 スライス/フレーム。MIDP のフレームを渡す
                   終了（-2）→ SHUTDOWN を要求
  STATE_FAILED     理由を画面に出し続ける
```

## リセットとコンテンツ切り替え

`retro_reset` は現在ロード中のコンテンツを同じ保存先から再起動します。VM を終了してから新しいセッションを開始するため、MIDlet のヒープや入力状態を引き継ぎません。インストール済みスイートの索引と RMS は保持するので、通常は再インストールされません。コンテンツ無しで起動した AMS も同じ方法で再起動できます。

`retro_unload_game` は実行中の VM へ終了イベントを送り、終了処理が完了してから `STATE_IDLE` に戻ります。続けて `retro_load_game` が別の JAR を受け取ると、保存先は共有のスイートストアのまま、コンテンツ名から索引を引き直して起動します。フロントエンドがアンロードを省略して次のコンテンツをロードした場合も、ロード側で前の VM を終了させます。

デスクトップの検証フロントエンドでは、`frames` の後にロード回数を指定でき、その次の引数を 2 回目以降に使うコンテンツとして指定できます。環境変数 `VITAKVM_RESET_AT` にフレーム番号を指定すると、各ロードのそのフレームで `retro_reset` を呼びます。

```sh
# 同じJARを2回ロードして終了・再起動を確認する
VITAKVM_SAVE_DIR=/tmp/save ./test_frontend_pme x <system-dir> <first.jar> 400 2

# 1回目のJARから2回目のJARへ切り替える
VITAKVM_SAVE_DIR=/tmp/save ./test_frontend_pme x <system-dir> <first.jar> 400 2 <second.jar>

# 実行中のセッションを120フレーム目でリセットする
VITAKVM_RESET_AT=120 VITAKVM_SAVE_DIR=/tmp/save \
  ./test_frontend_pme x <system-dir> <first.jar> 400
```

ローディング画面は次の 2 つを満たします。

1. 何をしているかを文字で表示します。
   表示が無いと「インストール中」と「失敗」が同じに見え、端末を操作している利用者はログを読めません。
2. 画面の一部が動き続けます。
   静止画面は「作業中」と「ハング」のどちらでもありうるので、写真だけでは区別できません。
   判定にはログと入力イベントも併せて使います。

進捗率は表示しません。
MIDP のインストーラは進捗を報告しないので、進捗バーを出しても実際の進み具合を反映しません。

文字は `vkvm_font_draw_ascii()`（Vita は本体フォント、デスクトップは Unifont）で描きます。
グリフの供給が無くても動くバーは描けるので、その場合も画面は何も出ない状態にはならず、処理が進んでいることは分かります。

## vpk の中身

```
eboot.bin                        コア入り RetroArch
micromidp_libretro.self        同じバイナリ。core_info に発見させるためだけに置く
info/micromidp_libretro.info   supported_extensions（無いとコンテンツが 1 つも出ない）
micromidp-pme/lib/                 MIDP の lib 一式 + jwc_properties.ini（150 ファイル）
```

`micromidp-pme/lib/` を vpk に入れているのは、コアが `app0:` にフォールバックするためです。
コアはまずフロントエンドのシステムディレクトリ（`ux0:data/retroarch/system`）を見ますが、インストール直後の環境にはこのディレクトリがありません。
`app0:` は動作中のアプリの読み取り専用マウントなので、vpk をインストールすればデータも配置されます。
データが無い場合、利用者が手でファイルを置くまで起動せず、そのときのエラーは `Missing MAIN_MEMORY_CHUNK_SIZE property` で、ディレクトリが無いことは示されません。

## 失敗時の表示

通常のデータ不足では `retro_load_game` は false を返しません。
false を返すと RetroArch は `Failed to load content` とだけ表示し、コアはフレームを 1 枚も出せないので、失敗の理由を画面に出せません。前の VM を終了できず安全に切り替えられない場合だけ、古いセッションを重ねて起動しないため false を返します。

そのため、ロードは成功させて、失敗は画面に表示します。

```
micromidp / phoneME
NO DATA                    ← 何が無いか
not found:                 ← 探したパス（画面幅で折り返す。末尾が重要なので切り詰めない）
ux0:/data/retroarch/system/micromidp-pme/lib/jwc_properties.ini
```

コア自身の文字は内蔵フォント（`javacall/implementation/common/font_ascii_data.h`。Unifont の ASCII 範囲 95 グリフ・1,520 バイトから生成）で描きます。
ファイルから読み込むフォントは使えません。
理由を最も表示したい失敗は「データディレクトリが無い」で、そのときはフォントのファイルも無いためです。
データディレクトリが無い場合は、動くバーだけが表示され、文字は出ません。

内蔵フォントは MIDP には渡しません。
`javacall_font_set_font` はグリフの供給が無ければ失敗を返し続けるので、MIDP は自前のフォントを使います（ASCII だけのフォントを渡すと、日本語の部分が空白になります）。

## 設計上の決め事

保存先はコンテンツごとに分けます（`<save_dir>/micromidp-pme/<ファイル名>/`）。
MIDP はスイートをインストールしてからでないと実行できず、コンテンツごとに分けることで、そのコンテンツがインストール済みかどうかを判定できます。
RMS（セーブデータ）もゲームごとに残ります。

読み取り専用の媒体でも動作を確認します。
`app0:` は読み取り専用マウントで、読むだけのファイルを読み書きモードで開くと失敗します。
上流の `javacall_configdb_load` はこのモード（`JAVACALL_FILE_O_RDWR`）で開いていたので、実機では `jwc_properties.ini` があるのに見つからないと報告されました。
デスクトップでは書き込めるので、この問題は再現しません。

デスクトップで再現するには、ファイルを書き込み禁止にします（デバイス接頭辞と読み取り専用は別の条件なので、`chmod -w` が必要です）。

```sh
chmod -w out/core-pme-system/micromidp-pme/lib/*
./test_frontend_pme static <system-dir> <jar> 600
```

プロパティはセッションごとに読み直します。
`javacall_initialize_configurations()` はカレントディレクトリの `jwc_properties.ini` を見るのでコアからは使えず、`_from_file` 版を使います。
さらに VM の終了時に `javacall_finalize_configurations()` が DB を破棄するので、読み直さないと、インストールのセッションが終わった後の次のセッションが `Missing MAIN_MEMORY_CHUNK_SIZE property` で停止します。
このエラーはプロパティが 1 つ足りないように見えますが、実際はプロパティが何も読まれていません。

インストールのループは、VM が返す待ち時間を守ります。
VM は「N ミリ秒は何も実行しない」と返すので、待たずに呼び直しても同じ答えが返るだけで、インストールは速くなりません。

ボタン対応表はコアのソースに置きます。
対応表は `SET_INPUT_DESCRIPTORS` と一致させ、フロントエンドが予約しているボタンの組み合わせとも突き合わせる必要があります（Vita の RetroArch は `L+R+START+SELECT` でメニューを開き、そのボタンはコアにも届きます）。
START と SELECT は意図的に割り当てていません。

## コアオプション

| | 既定 | |
|---|---|---|
| `micromidp_pme_screen` | 176x210 | ロード時に確定する。`retro_get_system_av_info` は `retro_load_game` より前に呼ばれるので、コンテンツからは決められない |
| `micromidp_pme_heap` | 2 MB | Java ヒープ |
| `micromidp_pme_pool` | 4 MB | MIDP のプール。ヒープはここから取るので、ヒープより大きくする |
| `micromidp_keypad` | disabled | オンスクリーンキーパッド。ロード時に確定する。下記「オンスクリーンキーパッド」 |

MIDP は報告した画面サイズに追従します（240x320 で `Canvas.getWidth()` が追従することを確認済み）。
J2ME のコンテンツは 128x128〜240x320 と幅があるので、画面サイズを固定すると表示が切れるか余白が出ます。

## オンスクリーンキーパッド

`micromidp_keypad` を `enabled` にすると、タッチ（`RETRO_DEVICE_POINTER`）で操作する 12 キー＋ナビゲーションのキーパッドをキャンバスの右に描く。実装は `src/keypad.c` にあり、`targets/libretro` の外には手を入れない。キーは物理ボタンと同じ `vkvm_send_key` で MIDP に届く。

```
 SK1   SK2
      UP
 LEFT FIRE RIGHT
 CLR  DOWN
  1    2    3
  4    5    6
  7    8    9
  *    0    #
```

- キャンバスの下ではなく横に置く。 J2ME のキャンバスはほぼ正方形で、画面（960x544）は横長なので、表示の大きさは高さで決まり、余るのは横幅。横に置けば、キャンバスとキーパッドの合計が画面のアスペクトを超えるまでアプリの拡大率は下がらない。
- フレームは「キャンバス＋キーパッド」で、画面のアスペクト（16:9）以上の幅になる。`Dot by dot` のときはフレームが画面と同じ大きさで、キャンバスはキーパッドの左側の中央に置く。
- 一度に押せるのは 1 キー。指を動かすと、押していたキーを離して新しいキーを押す。指がキーパッドの外や隙間に出ても離す。
- ソフトキーは SK1 / SK2 の 2 つ（phoneME の MIDP が扱う数）。物理ボタンの L / R とキーボードの F1 / F2 にもソフトキーが割り当てられているので、キーパッドはタッチ操作の補助になる。
- ラベルはコア内蔵の 5x7 フォントで描く。システムフォントや Unifont の有無に依存しない。
- 変更するのは、このオプションと、`retro_run` での再描画（押したキーが変わったとき、およびロード画面・終了画面の表示中）だけ。

確認済みの範囲: キーパッドの配置・描画・当たり判定・キー送出を、コアと切り離して確認した。RetroArch 上でのタッチ座標の対応と実機（PS Vita）での操作は未確認。

## 自己計測

コアは起動時間とメモリを自分で測り、ログと画面に出します。
判断に必要なのは実機の数字で、実機にはテストハーネスが無いためです。

```
[micromidp] BOOT 124 ms to the first MIDlet frame (4 retro_run calls)
[micromidp] MEM heap 6750 KB (was 2576 KB before the VM started), pool 4 MB, java heap 2 MB, screen 176x210
[micromidp] MEM settled heap 6750 KB
```

フレーム数は起動時間の指標になりません。
slave mode の MIDP は実行できる処理が無くなるまで動いてから戻るので、最初の 1 回で起動がすべて終わることがあります。
そのため、単調増加するミリ秒で測ります。

メモリは `mallinfo()` の `uordblks + hblkhd` です。
`uordblks` だけでは brk アリーナしか数えず、プールとヒープは mmap 上にあるので、6MB 使っているプロセスが 86KB と報告されます。
静的データと romize 済みイメージは含みません（バイナリに含まれ、組み込みではフラッシュに置かれます）。

## 未対応の機能

| | |
|---|---|
| セーブステート | VM のスナップショットは無い |

音声は JSR-135 のトーン／MIDI を内蔵合成器で 44.1kHz stereo の libretro コールバックへ渡します。
General MIDI 音源の再現ではなく、矩形波・三角波・ノイズによる簡易合成です。

## デスクトップでの再現（armhf / i386）

実機を使わずに同じスタックを動かせます。
libretro コアはデスクトップでも slave mode で動くので、マイコンで起きる問題の多くをデスクトップで再現できます。

```sh
JDK8=/path/to/jdk8 scripts/build-phoneme-linux.sh
cd targets/libretro && make frontend

# 1 本の jar を起動する
VITAKVM_SAVE_DIR=/tmp/save ./test_frontend_pme x <system-dir> ../../out/bench.jar 400

# コンテンツ無し = AMS（アプリ管理画面）を起動する
VITAKVM_SAVE_DIR=/tmp/save ./test_frontend_pme x <system-dir> - 400
```

上の「ビルド」で示した構成別の出力を使います。
`<system-dir>/micromidp/lib` に MIDP の `lib/` と `jwc_properties.ini` と `manager.jad` を、`<system-dir>/micromidp/appdb` に AMS のアイコンを置きます。

画面は `VITAKVM_DUMP=<frame> VITAKVM_DUMP_FILE=x.ppm` で PPM に書き出せ、文字まで読めます。
表示内容を推測せずに確認できます。

キーは `SCRIPT[]` に書いたフレーム番号で自動的に押されます。

### AMS から MIDlet を起動する

AMS の次回起動 suite は `midpCommandState` の保存値から取得します。
slave mode ではネイティブ側の巡回ループが常駐しないため、`midpGetNextSuiteToRun()` が保存直後の suite ID を返す経路を使います。
`VKVM_TRACE_COMMAND_STATE` を定義すると、ライフサイクル通知ごとの状態を確認できます。

起動時の `The MIDlet suite could not be run.` は、slave mode の巡回ループの終了時に表示されることがあります。
AMS の画面と suite ID のログを併せて判定します。

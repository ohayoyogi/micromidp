# micromidp — libretro コア

**phoneME Feature**
（CLDC HI + Sun の MIDP）を `../../javacall` の移植層経由で埋め込む。
**どちらも機械に JVM を要求しない。** VM はコアの中にある。

## このコアを触る前に

**`targets/libretro/src/` と `targets/libretro/vita/` の対応する層を先に読むこと。** 実機固有の事実
（ScePvf のグリフ寸法、RetroArch のビューポート再計算の条件、`app0:` の読み取り専用）は
対応する Vita 層のソースコメントに記載しています。

ScePvf のグリフ寸法、ビューポート、レターボックスは、`targets/libretro/src/` と
`targets/libretro/vita/` の実装・コメントを確認して変更します。

## 動いていること（2026-08-20、armhf）

```
$ ./test_frontend_pme static ../out/core-pme-system /tmp/bootmark.jar 800
[core INFO ] [micromidp] installing file:////tmp/bootmark.jar
[core INFO ] [micromidp] installed
[core INFO ] [micromidp] started
MARK-PAINT 176x192
[FE] distinct frames  : 54
```

**インストール → 起動 → 描画 → 入力**が通る。フロントエンドが押した B ボタンが
MIDlet に `KEYS 4 LAST 53` として届く（53 = `JAVACALL_KEY_5`）。

## なぜこちらのコアは小さいのか

**slave mode。** `javanotify_vm_timeslice()` は 1 スライス実行して戻り、
戻り値が「次までどれだけ放っておいてよいか」を言う。**`retro_run` の契約そのもの**なので、
「VM を回す」仕事は 1 行になる。

VM は slave mode の契約に従って 1 スライスで戻ります。native 呼び出しもこの契約を保ち、libretro のフレーム処理を継続できます。

## 静的コアと共有コア

Vita は dlopen が無いため、RetroArch 本体へ `.a` を静的リンクします。Linux の RetroArch は
`.so` を dlopen するため、phoneME、MIDP、CLDC、PCSL を含む全スタックを `-fPIC` 付きで別出力へ
ビルドします。Pi 2 / Pi 4 向けはこの共有コアが本番の形です。

`frontend` は Vita 相当の静的リンクを、`dynamic-frontend` は Linux RetroArch 相当の dlopen を
検証します。

## 建てかた

Linux では、まず libretro に依存しない [Linux 用 phoneME スタック](../../docs/LINUX.md) を
ビルドし、次にこの接続層をビルドします。JDK・ツールチェーン・ABI 選択・互換名はそちらを参照してください。

```sh
JDK8=/path/to/jdk8 scripts/build-phoneme-linux.sh
make -C targets/libretro frontend

# Linux RetroArch用
JDK8=/path/to/jdk8 LINUX_PIC=1 scripts/build-phoneme-linux.sh
LINUX_PIC=1 SHARED=1 make -C targets/libretro dynamic-frontend
```

共通スタックは **`build/linux/<arch>/`**、PIC 版は **`build/linux/<arch>-pic/`**、接続層の
`micromidp_libretro.a`・`test_frontend_pme`・`obj/` は **`build/libretro/<arch>/`** に生成します。
共有コアと dlopen フロントエンドは **`build/libretro/<arch>-pic/`** に生成します。
`<arch>` は `i386` または `armhf`。スクリプトと make は同じ設定表を読みます。
出力先を分けて変更する場合は、両方に同じ `LINUX_BUILD_ROOT` を渡し、
make には接続層の `LIBRETRO_BUILD_ROOT` も指定してください。旧変数だけの指定も互換対応しています。

従来の `targets/libretro/test_frontend_pme` と `.a` は、最後に make で選んだ構成への
互換リンクです。実体は共有しません。`make clean RUNNER_ARCH=i386` は
接続層の i386 生成物だけを消し、armhf や共通スタックは消しません。

システムディレクトリにコピーするのは、選択した共通スタックの `midp/lib/`・`midp/appdb/` と
`midp/bin/i386/jwc_properties.ini`（armhf では `bin/arm`）です。
確認範囲は [STATUS.md](../../docs/STATUS.md)。Docker イメージへの同梱・CI は別作業です。


Vita:

```sh
./scripts/build-phoneme-vita.sh             # スタック一式 + コア（vitasdk）
./scripts/build-vita-vpk.sh                 # RetroArch に組み込んで vpk
# → out/vita/micromidp_vita.vpk （TITLEID VKVM00003）
```

**Vita 版は 1 つの `.a` に全部畳む。** RetroArch の Vita ビルドは
`libretro_vita.a` を 1 つだけリンクし、「ライブラリを連れてくるコア」という概念が無い。
`scripts/mergelib` でコアのオブジェクト + `libjvm.a` + `libjavacall.a` を統合する。

**ビルドのホスト側とターゲット側を分けること。** CLDC は romgen / loopgen を
**実行して** ROM を作り、MIDP は preverify を走らせる。**Vita のバイナリは実行できない**ので、
ホスト側は armhf（このホストがネイティブ実行できる）で建て、
**ターゲット側だけを vitasdk コンテナで建てる。** コンテナには**ホストの armhf ランタイムを
マウントする** — 無いと romgen が「No such file or directory」で落ち、
**プログラムの名前を出すのでローダが無いとは言ってくれない。**

**MIDP の `runMidlet`（単体実行ファイル）は Vita ではリンクに失敗する**（`-lnsl` を要求）。
**これは想定内で無害** — コアは `libjvm.a` を直接リンクし、実行ファイルは作らない。

走らせる:

```sh
VITAKVM_SAVE_DIR=/tmp/pmesave \
  ./test_frontend_pme static ../out/core-pme-system <content.jar> 800
```

`VITAKVM_DUMP=<frame>` と `VITAKVM_DUMP_FILE=x.ppm` でフレームを書き出せる。


Windows（`.dll`、Linux からクロスビルド）:

```sh
JDK8=/path/to/jdk8 ./scripts/build-phoneme-windows-mingw.sh   # スタック一式
make -C targets/libretro platform=win                         # → micromidp_libretro.dll
```

**MSVC の `build-phoneme-windows.sh` とは別物で、両方必要。** あちらは Windows 上で動き、
上流の `phoneMEFeature/win32_x86` javacall を建てる ── `runMidlet.exe` が乗っているのは
そちら。こちらは**本プロジェクト自身の `javacall/implementation/`**、つまり MCU ターゲットと
同じ移植層を Windows 向けに建てます。コアの共通コードとターゲット固有の frontend を分けます。

必要なのは `gcc-mingw-w64-i686-posix` と `g++-mingw-w64-i686-posix`。**win32 スレッド版では
建たない** — `net_posix` は名前解決を pthread で回しており、win32 版にはそれが無い。
**失敗するのは一番最後のリンク**で、スタックを全部建てた後に `libjavacall.a` の中の
未解決シンボルとして出る。

**3 つ目のリンク形。** Vita は 1 つの `.a` に全部畳み、unix はフロントエンド側が並べる。
Windows は `.dll` で、スタックを `--start-group` で解決してから `-shared` に渡す。
`-static` で libgcc・libstdc++・winpthread を畳み込むので、**出来上がりの依存は
KERNEL32 / WS2_32 / msvcrt だけ**。RetroArch のコアは 1 ファイルで完結すべきで、
`libwinpthread-1.dll` が要る DLL は「その DLL が無い」としか言わずに読み込みに失敗する。

**ホスト側とターゲット側を分ける点は Vita と同じ。** CLDC は romgen を**実行して** ROM を
作るので、Windows 向けにクロスコンパイルした romgen は Linux で動かない。生成器はホストの
gcc で、VM だけ MinGW で建てる。スクリプトはこれを 2 回の make 呼び出しで行う。

## 検証用の MIDlet

```sh
./scripts/build-content.sh          # → out/*.jar
```

| | 何を見るためのものか |
|---|---|
| `size.jar` | 画面の枠、RGB、正方形と円、Canvas 寸法を確認する診断 |
| `text.jar` | キー押下・解放・リピート、Command、文字・数字入力を確認する診断 |
| `rms.jar` | RecordStore の保存、close/reopen、次回起動時の読み戻しを確認する診断 |
| `hello-midlet.jar` | 最小の起動・描画確認。Windows と開発用の standalone sample |

各アプリのソースと用途は [samples/README.md](../../samples/README.md)、操作手順は
[診断手順](../../docs/DIAGNOSTICS.md)を参照してください。

**このツリーの phoneME 用に preverify した JAR を使用します。** miniJVM 用の JAR は
**preverify されていない**。CLDC HI は preverify 済みクラスしか受け付けないので、
**インストールは成功したうえで起動時に理由を何も言わないアラート**になる
（`Logging.report` がアラートの後ろなので**ログにも出ない**）。
判別は `StackMap` 属性の有無で、`scripts/build-content.sh` は最後にそれを検査する。

## インストールのフロー（RetroArch のライフサイクルに合わせる）

**`retro_load_game` ではインストールしない。** そこは同期呼び出しで、フレームも入力も
返らないので、20 秒かかるインストールは**フロントエンドが固まったのと区別がつかない**。
実機では**クラッシュとも区別がつかない。**

**slave mode なので、インストーラも MIDlet と同じく `retro_run` から 1 スライスずつ
回せる** — その間のフレームはフロントエンドが表示できる。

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

**ローディング画面の要件は 2 つ**（どちらも実機で学んだもの）:

1. **何をしているか書く。** そうでないと「インストール中」と「失敗」が同じに見え、
   端末を持っている側はログを読めない。
2. **動くこと。** 静止画面は「作業中」と「ハング」の両方の見た目。
   **写真だけでは区別できません。** ログと入力イベントを併せて確認します。

進捗率は出さない。**MIDP のインストーラは進捗を報告しない**ので、
分かっているふりのバーは**いちばん知りたいときに止まる嘘**になる。

文字は `vkvm_font_draw_ascii()`（Vita は本体フォント、デスクトップは Unifont）。
**グリフ供給が無くてもバーは動く**ので、画面は「何も出ない」ではなく
「何か起きている」まで劣化する。

## vpk の中身

```
eboot.bin                        コア入り RetroArch
micromidp_libretro.self        同じバイナリ。core_info に発見させるためだけに置く
info/micromidp_libretro.info   supported_extensions（無いとコンテンツが 1 つも出ない）
micromidp-pme/lib/                 MIDP の lib 一式 + jwc_properties.ini（150 ファイル）
```

**`micromidp-pme/lib/` を vpk に入れているのは、コアが `app0:` にフォールバックするから。**
コアはまずフロントエンドのシステムディレクトリ（`ux0:data/retroarch/system`）を見るが、
**入れたばかりの環境にそれは無い。** app0: は動作中のアプリの読み取り専用マウントなので、
**vpk がそのまま設置になる。** 無ければ利用者が手でファイルを置くまで起動せず、
そのときのエラーは `Missing MAIN_MEMORY_CHUNK_SIZE property` で、
**ディレクトリが無いとは一言も言わない。**

## 失敗したときに何が出るか

**`retro_load_game` は false を返さない。** 返すと RetroArch は
`Failed to load content` とだけ言い、**コアからフレームが 1 枚も出ないので
コアが言いたかったことは画面に届かない。** 実機ではそこで調査が終わる。

そこで**必ずロードは成功させ、失敗は画面に出す**:

```
micromidp / phoneME
NO DATA                    ← 何が無いか
not found:                 ← 探したパス（画面幅で折り返す。末尾が大事なので切らない）
ux0:/data/retroarch/system/micromidp-pme/lib/jwc_properties.ini
```

**コア自身の文字は内蔵フォント**（`javacall/implementation/common/font_ascii_data.h`（Unifont の
ASCII 範囲 95 グリフ・1,520 バイトを生成）。**読み込むフォントではいけない** —
**いちばん理由を知りたい失敗は「データディレクトリが無い」で、そのときフォントも無い。**
データディレクトリが無い場合は、動くバーだけで文字が出ない状態になります。

なお**内蔵フォントは MIDP には渡らない。** `javacall_font_set_font` は
グリフ供給が無ければ失敗を返し続けるので、MIDP は自前のフォントを使う
（ASCII だけのフォントを渡すと、英語で読める画面が空白だらけになる）。

## 設計上の決め事

**保存先はコンテンツごとに分ける**（`<save_dir>/micromidp-pme/<ファイル名>/`）。
MIDP はスイートをインストールしてからでないと実行できず、
**「これは入っているか」はコンテンツごとに分けて初めて答えられる。**
RMS（セーブデータ）もゲームごとに残る。

**読み取り専用の媒体で試すこと。** `app0:` は読み取り専用マウントで、
**読むだけのファイルを読み書きモードで開くと開けない。**
上流の `javacall_configdb_load` がまさにそれをしており（`JAVACALL_FILE_O_RDWR`）、
実機では `jwc_properties.ini` が**そこにあるのに「無い」と言われた**。
デスクトップでは書き込めてしまうので**絶対に再現しない。**

再現のしかた（`chmod -w` を忘れないこと。デバイス接頭辞と読み取り専用は別の軸）:

```sh
chmod -w out/core-pme-system/micromidp-pme/lib/*
./test_frontend_pme static <system-dir> <jar> 600
```

**プロパティは毎セッション読み直す。**
`javacall_initialize_configurations()` は **カレントディレクトリ**の
`jwc_properties.ini` を見るのでコアからは使えず、`_from_file` 版が要る。
さらに **VM の終了が `javacall_finalize_configurations()` を呼んで DB を捨てる**ので、
インストールのセッションが終わると次のセッションは
`Missing MAIN_MEMORY_CHUNK_SIZE property` で死ぬ。
**「プロパティが 1 つ足りない」ように見えて、実際は何も読まれていない。**

**インストールのループは待ち時間を守ること。**
無視して空回りしても速くならない — VM は「N ミリ秒は何も走らない」と答えるだけで、
すぐ呼び直しても同じ答えが返ります。インストールの待ち時間を守ってください。

**ボタン対応表はこのファイルに置く。** `SET_INPUT_DESCRIPTORS` と一致させる必要があり、
かつ**フロントエンドが自分用に予約している組み合わせ**とも突き合わせる必要がある
（Vita の RetroArch は `L+R+START+SELECT` でメニューを開き、**そのボタンはコアにも届く**）。
**START と SELECT は意図的に未割り当て。**

## コアオプション

| | 既定 | |
|---|---|---|
| `micromidp_pme_screen` | 176x210 | **ロード時に確定する。** `retro_get_system_av_info` は `retro_load_game` より前に呼ばれるので、コンテンツからは決められない |
| `micromidp_pme_heap` | 2 MB | Java ヒープ |
| `micromidp_pme_pool` | 4 MB | MIDP のプール。**ヒープはここから取るので、ヒープより大きいこと** |

**MIDP は報告した画面サイズに追従する**（240x320 で `Canvas.getWidth()` が追従することを確認）。
J2ME のコンテンツは 128x128〜240x320 と幅があるので、固定だと切れるか余る。

## 自己計測

コアが自分で測ってログと画面に出す。**判断に要る数字は実機のもので、実機にハーネスは無い。**

```
[micromidp] BOOT 124 ms to the first MIDlet frame (4 retro_run calls)
[micromidp] MEM heap 6750 KB (was 2576 KB before the VM started), pool 4 MB, java heap 2 MB, screen 176x210
[micromidp] MEM settled heap 6750 KB
```

**フレーム数は起動時間の指標にならない。** slave mode の MIDP は
「走れるものが無くなるまで」走って戻るので、**最初の 1 回で起動が全部終わることがある。**
だから単調増加のミリ秒で測る。

**メモリは `mallinfo()` の `uordblks + hblkhd`。** `uordblks` だけだと
brk アリーナしか数えず、**プールとヒープは mmap に載るので 6MB 使っている
プロセスが 86KB と報告された。** 静的データと romize 済みイメージは含まない
（バイナリの中で、組み込みでは Flash）。

## まだ無いもの

| | |
|---|---|
| セーブステート | VM のスナップショットは無い |
| `retro_reset` | MIDP は同じ VM でスイートを再起動できない |

音声は JSR-135 のトーン／MIDI を内蔵合成器で 44.1kHz stereo の libretro コールバックへ渡します。
General MIDI 音源の再現ではなく、矩形波・三角波・ノイズによる簡易合成です。

## デスクトップでの再現（armhf / i386）

**実機を往復せずに同じスタックを動かせます。** libretro コアはデスクトップでも slave モードなので、
**マイコンで起きることのほとんどがここで再現します。**

```sh
JDK8=/path/to/jdk8 scripts/build-phoneme-linux.sh
cd targets/libretro && make frontend

# 1 本の jar を起動する
VITAKVM_SAVE_DIR=/tmp/save ./test_frontend_pme x <system-dir> ../../out/bench.jar 400

# コンテンツ無し = AMS（アプリ管理画面）を起動する
VITAKVM_SAVE_DIR=/tmp/save ./test_frontend_pme x <system-dir> - 400
```

上の「建てかた」で示した構成別出力を使います。
`<system-dir>/micromidp/lib` に MIDP の `lib/` と `jwc_properties.ini` と `manager.jad` を、
`<system-dir>/micromidp/appdb` に AMS のアイコンを置きます。

**画面は見られます** ── `VITAKVM_DUMP=<frame> VITAKVM_DUMP_FILE=x.ppm` で PPM に落ちるので、
文字まで読めます。**「何が表示されているか」を推測しないで済むのが一番効きます。**

キーは `SCRIPT[]` に書いてあるフレーム番号で自動的に押されます。

### AMS から MIDlet を起動する

AMS の次回起動 suite は `midpCommandState` の保存値から取得します。slave mode では
ネイティブ側の巡回ループが常駐しないため、`midpGetNextSuiteToRun()` が保存直後の suite ID を返す
経路を使います。`VKVM_TRACE_COMMAND_STATE` を定義するとライフサイクル通知ごとの状態を確認できます。

起動時の `The MIDlet suite could not be run.` は、slave mode の巡回ループ終了時に表示されることがあるため、
AMS の画面と suite ID のログを合わせて判定してください。

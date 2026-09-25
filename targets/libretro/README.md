# micromidp — libretro コア

**phoneME Feature**
（CLDC HI + Sun の MIDP）を `../javacall` の移植層経由で埋め込む。
**どちらも機械に JVM を要求しない。** VM はコアの中にある。

## このコアを触る前に

**`../core` の対応する層を先に読むこと。** こちらは 2 つめの libretro コアであり、
**前身のプロジェクトが同じ機種で同じ層を一度書き終えている**。実機でしか出ない事実
（ScePvf のグリフ寸法、RetroArch のビューポート再計算の条件、`app0:` の読み取り専用）は
向こうのソースにコメントとして残っている。

対応表:

| こちら | 向こう | そこにしか無い実機の事実 |
|---|---|---|
| `src/libretro_core.c` の映像 | 前身の `core_video.c` | フレームを画面の縦横比に合わせる理由 |
| `src/libretro_core.c` の入力 | 前身の `button_vk()` | クイックメニューのコンボに壊す操作を置かない |
| `vita/font_scepvf.c` | 前身の `core_font.c` | `ScePvfCharInfo.bitmap*` は実機で常に 0 |

**読まずに書いて 3 回同じ問題を作り直した**（2026-08-20〜21: ScePvf のグリフ寸法、
ビューポート、そしてレターボックス）。**「向こうにもあるか」を先に見る。**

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

前身のスタックはこれができなかった。miniJVM はスレッドを握るので、外部スレッドを attach し、
native を短く保ち、**戻らない native があると stop-the-world GC が止まる**問題を
避けて回る必要がある。**こちらが上手いのではなく、下の VM が違う形を許している。**

## 静的コアと共有コア

Vitaはdlopenが無いため、RetroArch本体へ`.a`を静的リンクします。LinuxのRetroArchは
`.so`をdlopenするため、phoneME、MIDP、CLDC、PCSLを含む全スタックを`-fPIC`付きで別出力へ
ビルドします。Pi 2 / Pi 4向けはこの共有コアが本番の形です。

`frontend`はVita相当の静的リンクを、`dynamic-frontend`はLinux RetroArch相当のdlopenを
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

共通スタックは **`build/linux/<arch>/`**、PIC版は **`build/linux/<arch>-pic/`**、接続層の
`micromidp_libretro.a`・`test_frontend_pme`・`obj/` は **`build/libretro/<arch>/`** に生成します。
共有コアとdlopenフロントエンドは **`build/libretro/<arch>-pic/`** に生成します。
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
同じ移植層を Windows 向けに建てる。**コアが全ターゲットで同じコードであることが #23 の要点。**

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
| `render-test.jar` | **テストカード。** 正しい見た目が意見の問題にならないものだけを描く — 四辺に接する 1px の枠、正方形に見えるべき 64px 角、ラベル付き RGB バー、グレーランプ。**写真から判定するために作ってある** |
| `bootmark.jar` | 起動・生存・入力。`TICK` と動く四角、`KEYS n LAST k` |
| `jp-test.jar` | 日本語。ひらがな・漢字・半角カナ・混在・**長音記号**（1 本の細い横棒で、フォントが最初に壊れるところ） |

**前身のスタック用に作った jar は使えない。** あちらは miniJVM 用で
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
   **写真からは区別できない** — この案件で実際に報告された曖昧さ。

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
最初の版はまさにそれで、**動くバーだけで文字が 1 つも出なかった。**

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
すぐ呼び直しても同じ答えが返る。**最初の版は 200 万回空回りしてインストールが終わらなかった。**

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

音声はJSR-135のトーン／MIDIを内蔵合成器で44.1kHz stereoのlibretroコールバックへ渡します。
General MIDI音源の再現ではなく、矩形波・三角波・ノイズによる簡易合成です。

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

### AMS から起動できなかった原因（2026-08-28、解決）

**記録は正しく行われていて、私たちが読む前に消されていました。**

デスクトップで Java 側とネイティブ側の両方に println を入れて順序を取ると:

```
[TRACE] AmsUtil.executeWithArgs id=2 midlet=BenchMIDlet   ← 呼ばれている
[TRACE] recording next suite 2                            ← Java static に入る
[TRACE] MIDletSuiteLoader.done next=2 last=-1             ← CommandState へ写す
[TRACE] saveCommandState called                           ← ネイティブへ保存
[TRACE] finalizeCommandState (suite was 2)                ← ★この時点では 2
[TRACE] midpGetCommandState: RE-INIT (zeroing)            ← そして 0 になる
```

**`finalizeCommandState()` が `state_initialized` を落とすので、次の
`midpGetCommandState()` は memset で 0 に作り直します。** 値は最後まで正しく、
**読める瞬間の少し手前で消えるだけ**でした。

**master モードでは起きません** ── `midp_run.c` の巡回ループが、何も finalize される前に
`commandState->suiteId` を読むからです。**slave モードではそのループが起動時に
終わっているので、読み手は組み込み側だけになり、順序が逆転します。**

対処は `midp/src/ams/ams_base_cldc/reference/native/midpCommandState.c` の
microMIDP 変更です:
**保存された瞬間に suite ID を 1 つの int に控えるだけ**（`midpGetNextSuiteToRun()`）。
`commandState->suiteId` を読んではいけません。

**この診断はデスクトップだから 30 分で終わりました。** 実機だけなら
1 往復ごとに焼き直しで、Java とネイティブに println を入れる発想にも至らなかったはずです。

### ここで分かっていること（2026-08-28）

- AMS は正しく一覧を出す（`Install Application` / `Manage …` / インストール済み suite）
- 方向キーは効く
- **一覧の 3 番目（インストール済み suite）を選んだときだけ反応する** ── 0/1/3 回の
  下キーでは何も起きず、2 回のときだけ VM が終わる。**選択自体は正しい項目に届いている**
- **それでも MIDP は何も記録しない**（`suite=0 last=0 status=0`）ので次に起動するものが
  決まらない。**未解決**
- **`suite=0` は 2 通りに読める。** `midpGetCommandState()` は
  `finalizeCommandState()` の後に呼ばれると **memset で 0 に再初期化**するので、
  「記録されなかった」と「記録された後に消えた」が区別できない。
  ライフサイクル通知で先回りしようとしたが、**shutdown の通知は上がってこない**
  （`started` しか来ない）ので、この経路では捕まえられない
- **次の一手**: `AmsUtil.executeWithArgs`（`ams_util/svm`）に println を入れて MIDP を
  建て直す。**`execute()` が呼ばれているか**が一発で分かる。MIDP のリビルドは 10 分ほど

`VKVM_TRACE_COMMAND_STATE` を定義すると、ライフサイクル通知のたびに
コマンド状態を出します（`VKVM_EXTRA_DEFS` に MIDP の include パスも渡す必要あり)。
- 起動時に出る `The MIDlet suite could not be run.` は **`runMidlet.c` が
  ネイティブ巡回ループの直後に出すもの**で、そのループは slave モードでは空回りする。
  **実際の失敗ではない**

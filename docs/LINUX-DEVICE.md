# Linux 端末向けフロントエンド（fbdev・evdev・Wayland）

`micromidp-linuxdev` は、Android の Framework を使わない Linux ユーザーランドで MIDlet を動かす実行ファイルです。
画面は Linux の **fbdev**（フレームバッファデバイス）、または **Wayland** のウィンドウに描きます。
fbdev ではキーと開閉を **evdev**（`/dev/input/event*`）から読み、Wayland ではコンポジタのキーボード入力を使います。
X11、EGL、DRM/KMS は使いません。

最初の対象は、独自の Linux ユーザーランドを起動した京セラ KYF31（MSM8909、ARMv7）です。
Android 由来の 3.10 カーネルの fbdev で始め、今は mainline カーネルの上で Wayland コンポジタ（phoc）から起動しています。
端末固有の情報はキー対応ファイルと表示の設定値で与えるので、コードに KYF31 固有の分岐はありません。
PC では、同じ画素変換、拡大、キー処理、ポリシーのコードを、仮想パネルと行コマンドで動かします。

確認済みの範囲は [対応状況](STATUS.md) を参照してください。

## 構成

```text
ポリシー     ldev_policy.c   終話キーと開閉 → 終了要求・中断・消灯（本体 UI の判断）
セッション   main.c          インストール、起動、終了、再起動。要求と完了の通知
VM           javacall の linux port（slave mode）。main.c が 1 スライスずつ実行する
バックエンド ldev_fbdev.c / ldev_sim.c / ldev_wayland.c（画面）、ldev_evdev.c / ldev_cmd.c（入力）、
             ldev_audio.c（音声）
```

VM と phoneME は既存の Linux スタック（[Linux スタック](LINUX.md)）を使います。
フロントエンドは VM の起動時にタイマー間隔を 8 ms に設定し、VM が入力と描画に制御を返す機会を増やします。
中断と復帰の完了は、javacall の `vkvm_set_lifecycle_listener()` を通して MIDP から受け取ります。

## ビルド

先に Linux スタックをビルドし、続けて `targets/linuxdev/` で `make` を実行します。

```sh
JDK8=/path/to/jdk8 scripts/build-phoneme-linux.sh
make -C targets/linuxdev            # build/linuxdev/<arch>/micromidp-linuxdev
make -C targets/linuxdev runtime    # 実行に必要な lib/、appdb/、keymaps/ をまとめる
make -C targets/linuxdev test       # 単体試験（VM 不要）
make -C targets/linuxdev smoke      # 仮想パネルで MIDlet を動かす結合試験
```

`smoke` は `out/size.jar`、`out/imeprobe.jar`、`out/softkeyprobe.jar` を使い、`out/rms.jar`、`out/audiotest.jar` があれば追加で使います。
これらは `scripts/build-content.sh` で作ります（[サンプル一覧](../samples/README.md)）。

### 端末向けバイナリの ABI

生成するのは 32 ビット ARM（armhf：glibc、hard-float）のバイナリです。
ARM64 ホストでは `arm-linux-gnueabihf-gcc` でビルドし、Raspberry Pi などの 32 ビット ARM ホストではネイティブにビルドします。

端末で動かすには、端末側のユーザーランドが同じ ABI（glibc の armhf）であり、glibc の版がビルドに使ったもの以上である必要があります。
必要な版は、生成したバイナリが参照するシンボル版のうち最大のものです。

```sh
arm-linux-gnueabihf-objdump -T build/linuxdev/armhf/micromidp-linuxdev |
    grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1
```

Wayland を無効にしたビルドがリンク時に参照する共有ライブラリは `libc`、`libm`、`libpthread`、`libdl` と動的ローダー（`/lib/ld-linux-armhf.so.3`）です。
Wayland を有効にすると、ターゲット ABI の `libwayland-client` とその依存ライブラリも必要です。
ALSA の `libasound.so.2` は実行時に読み込むので、無くても起動します（下記「音声」）。
KYF31 向けの sysroot はまだ決まっていません。
決まった時点で、その sysroot のコンパイラを `CROSS_PREFIX` で指定してスタックから作り直します（[Linux スタック](LINUX.md)）。
ホストの Ubuntu のライブラリを端末へコピーして合わせる方法は取りません。

`-D_TIME_BITS=64` は付けません。
付けると `struct input_event` の時刻欄が 64 ビットになり、3.10 カーネルが送る 32 ビットの形式と一致しなくなります。

## 実行

```sh
cd build/linuxdev/armhf/runtime

# PC：仮想パネル（KYF31 の候補値 480x854）に描き、標準入力のコマンドで操作する
./micromidp-linuxdev --display sim:480x854 --input cmd:- app.jar

# 端末：fbdev と evdev
./micromidp-linuxdev --display fbdev --keymap keymaps/kyf31.keymap \
    --data /data/micromidp --cache /tmp/micromidp app.jar
```

JAR を指定すると、初回はインストールしてから起動します。
2 回目以降は記録済みの suite を起動するので、RMS（アプリの保存データ）は残ります。
JAR を指定しなければ、MIDP のアプリケーションマネージャを起動します。
待受画面などの別のプログラムから起動する場合の取り決めは [ランチャーからの起動](LINUX-DEVICE-LAUNCHER.md) にあります。

| オプション | 既定値 | 内容 |
|---|---|---|
| `--suite ID` | なし | インストール済みの suite を起動する |
| `--list-suites` | なし | インストール済みの suite を一覧して終わる |
| `--install-only` | なし | JAR をインストールして終わる |
| `--lib DIR` | `lib` | `jwc_properties.ini`、スキン、`manager.jad` |
| `--appdb DIR` | `lib` と同じ階層の `appdb` | マネージャのアイコン |
| `--data DIR` | `data` | 書き込み先。suite、RMS、プロパティの複製 |
| `--cache DIR` | `cache` | 書き込み先。ログ（`linuxdev.log`） |
| `--font FILE` | `lib/unifont.hex`（あれば） | 日本語表示用の Unifont。無ければ MIDP 内蔵の英字フォント |
| `--display SPEC` | `fbdev` | 下記「画面」 |
| `--screen WxH` | `240x320` | MIDlet から見える画面の大きさ |
| `--scale MODE` | `integer` | `integer`（整数倍）、`fit`（縦横比を保って最大）、`none`（等倍）、または倍率（`2`、`1.5` など。MIDP の 1 画素を出力の何画素にするか。中央に置き、入らなければ縮める） |
| `--audio SPEC` | `alsa:default` | 下記「音声」 |
| `--input SPEC` | `evdev`（Wayland では seat） | 下記「入力」。複数指定できる |
| `--ime MODE` | `auto` | `auto` は OS ダイアログへ必要時に接続、`off` は従来入力だけを使う |
| `--softkeys MODE` | `auto` | Wayland と sim で OS ソフトキーへ接続を試みる。`bar` はソフトキー行をバーに譲り、Canvas が画面の高さをすべて使う。`off` は従来の行を使う |
| `--feedback MODE` | `auto` | `Display.vibrate()` の出力先。`auto` は feedbackd（マナーモードに従う）、`evdev` は振動デバイスを直接使う（マナーモードを無視する）、`none` は振動しない |
| `--vibrator PATH` | 名前で検索 | `--feedback evdev` で使う evdev の FF デバイス |
| `--keymap FILE` | なし | 下記「キー対応ファイル」 |
| `--log-raw` | なし | 入力イベントをすべて、対応する論理キーとともにログへ出す |
| `--grab` | なし | 開いた evdev デバイスを入力が有効な間 `EVIOCGRAB` で独占する。キーがカーネルのコンソール（VT）や他のプロセスにも届くのを防ぐ。`input off` の間は手放す |
| `--end ACTION` | `exit` | 終話キーの動作。`exit` または `ignore` |
| `--lid ACTION` | `pause` | 閉じたときの動作。`pause`、`blank`、`none` |
| `--on-exit ACTION` | `manager` | MIDlet 終了後の動作。`manager`、`quit`、`stay` |
| `--heap KB` / `--pool KB` | `2048` / `4096` | Java ヒープと VM のメモリプール |

## OS ソフトキーバー

Wayland と sim の `--softkeys auto` は `$XDG_RUNTIME_DIR/bananui-softkeys` に
非ブロッキングで接続し、Wayland の `--app-id` と同じ ID で現在の左右コマンドを送ります。
シェルが再起動した場合も再接続します。接続中はアプリ内のソフトキー行を空けたまま高さを保ち、
接続できないときや切断時はその行にラベルを表示します。専用バーのない Wayland デスクトップや
sim でも、AMS や Form の `Exit` などの操作が見えなくなることはありません。

`--softkeys bar` は、常にソフトキーバーを表示するシェル向けの明示的な指定です。
接続の仕方は `auto` と同じですが、アプリ内のソフトキー行は高さ 0 になり、
通常の Canvas も画面の高さをすべて使います（全画面指定のない古いアプリ向け）。
全画面の Canvas でも、`Command` があればその名前をバーに送ります
（`auto` では、全画面の間はラベルを消します）。
`Command` のない全画面の Canvas では、バーは空のまま残ります。これは意図した動作で、
Canvas の寸法を途中で変えないためです。
バーが一時的に切れても行を戻さないので、画面の寸法は変わりません（その間ラベルは見えません）。
fbdev と `--softkeys off` は従来どおりです。KYF31 の F3/F4 は MIDP コマンドへ対応していないため、
下段は空欄です。中断・バックグラウンドではラベルを消します。AMS も MIDP の画面なので
その時点のコマンドを表示します（英語スキンのアプリ一覧では `Exit` / `Launch`）。
MIDlet の無いランチャー待機中は micromidp のラベルを消し、
ランチャー自身のラベルがあればシェルがそれを表示します。

`auto` と `off` では、互換性のため MIDP の論理画面寸法と従来のソフトキー行の高さを維持します。
接続中は行を黒く塗り、コマンドだけを OS 側へ表示します。Canvas の高さ、
`sizeChanged`、全画面の寸法、`--scale fit` の計算は変えません。

## バイブレーション

`Display.vibrate(ms)` は、MIDP が `vibrate(TRUE)` を呼び、指定時間後に Java のタイマーから
`vibrate(FALSE)` を呼びます。micromidp は止まるまで 10 秒以下の区切りで振動を続けます
（feedbackd が 1 回に受け付ける長さの上限）。止める命令が失われても 60 秒で止まります。

- `auto`（既定）：セッションバスの feedbackd に
  `org.sigxcpu.Feedback.Haptic.Vibrate(app_id, [(1.0, ms)])` を返事を待たずに送ります。
  app_id は `org.bananui.Micromidp` です。止めるときは空の配列を送ります。
  libdbus-1 は実行時に `dlopen()` するので、無い環境でも起動できます。
  feedbackd が見つからないときは振動せず、次の振動要求で探し直します。
- `evdev`：`--vibrator` か名前で見つけた FF デバイスを直接鳴らします。
- `none`：`vibrate()` は失敗を返します。

中断（`pause`）、`input off`、`display off`、`freeze` で振動を止めます。
バックライトの点滅（`flashBacklight()`）は端末の省電力制御に任せるため、常に失敗を返します。

## 画面

MIDP は RGB565 で描きます。
フロントエンドはその画面を、最近傍法で縦横比を保って拡大し、余白を黒で埋めて出力先へ書きます。
既定の 240x320 を 480x854 の画面に置くと、2 倍の 480x640 になり、上下に 107 行の余白ができます。

**fbdev**：`fbdev[:PATH][,update=none|pan][,blank=0|1]`

- `PATH` を省くと、`/dev/fb0`、`/dev/graphics/fb0` の順に開きます。
- 解像度、行の長さ（stride）、色の並び（各色のビット位置と幅）、表示開始位置は、`FBIOGET_VSCREENINFO` と `FBIOGET_FSCREENINFO` の値を使います。値は起動時にすべてログへ出します。
- 16、24、32 bpp の packed true-color 形式を書けます。それ以外の形式、またはグレースケールなど非標準の形式なら、理由をログに出して起動を中止します。
- アルファ欄がある形式では、アルファを不透明の値で書きます。
- `update=pan` は、書き込みのたびに `FBIOPAN_DISPLAY` を発行します。mmap への書き込みだけで表示が更新されないドライバ向けです。KYF31 は `update=none` で表示が更新され、`update=pan` でも同じように描けます。
- `blank=1`（既定）は、消灯と点灯に `FBIOBLANK` を使います。KYF31 では、パネルの電源が切れて戻り、表示開始位置は変わりません（`show_blank_event` で確認。消えた画面を目では見ていません）。

**sim**：`sim[:WxH][,format=FMT][,stride=BYTES]`

メモリ上の仮想パネルです。
`FMT` は `rgb565`、`xrgb8888`（既定）、`argb8888`、`abgr8888`、`rgb888` から選びます。
端末の fbdev のログで形式が分かったら、同じ値を指定すると、PC でも端末と同じ変換経路で描けます。
画面の内容は `snap` コマンドで PPM 画像に書き出します。

### Wayland コンポジタから起動する

**wayland**：`wayland[:fullscreen]`

ビルドにはターゲット用の `wayland-client` のヘッダ・ライブラリと pkg-config メタデータ、
ビルドホストで動く `wayland-scanner`、`wayland-protocols` の xdg-shell XML が必要です。
`WAYLAND=auto`（既定）はこれらがそろい、ターゲット用コンパイラでリンクできる場合だけ有効にします。
`WAYLAND=1` は不足があればエラーにし、`WAYLAND=0` は依存を加えません。
`PKG_CONFIG`、`WAYLAND_SCANNER`、`WAYLAND_PROTOCOLS_DIR`、`XDG_SHELL_XML` で検出先を指定できます。
クロスビルドでは `PKG_CONFIG_LIBDIR` と、sysroot を使う場合は `PKG_CONFIG_SYSROOT_DIR` をターゲットに合わせます。
生成するプロトコルの C とヘッダはビルド出力の `obj/` にだけ置きます。

```sh
# Debian の armhf 用メタデータを使う例。既存の armhf スタックと同じコンパイラで作る
PKG_CONFIG_LIBDIR=/usr/lib/arm-linux-gnueabihf/pkgconfig:/usr/share/pkgconfig \
    make -C targets/linuxdev RUNNER_ARCH=armhf WAYLAND=1 print-config runtime

# コンポジタのセッション内で、生成した runtime ディレクトリから起動
./micromidp-linuxdev --display wayland --keymap keymaps/kyf31.keymap \
    --data /data/micromidp --cache /tmp/micromidp --on-exit quit app.jar
```

接続にはセッションの `XDG_RUNTIME_DIR` と `WAYLAND_DISPLAY` を使います。
既定は app_id が `micromidp`、タイトルが `microMIDP` の通常の xdg_toplevel です。
phoc がステータスバーを除いた領域へ配置する想定です。`--display wayland:fullscreen` は全画面表示を要求します。
configure の論理サイズと、そのウィンドウが乗る `wl_output` の整数スケールから物理バッファを作ります。
例えば出力スケール 2 の 240x427 論理画面は最大 480x854 画素で、通常のウィンドウではバーの領域を除きます。
MIDP の `--screen` と `--scale` は fbdev と同じ変換処理を使います。
SHM バッファは 2 枚で、解放通知とフレーム通知を待つ間も VM は進み、最新の画面を保持します。

キーコードは evdev と同じ番号なので、同じキー対応ファイルを使います（`device` と `lid` の行は使いません）。
フォーカスを失うと押下中のキーを解放し、戻るまで入力とリピートを止めます。
Wayland ではコンポジタの repeat_info に従い、対応する物理キーのリピートを生成します（rate が 0 なら無効）。
`/dev/input` は開きません。`--grab` と evdev 系の `--input` はエラーになります。
追加の `--input cmd:...` はランチャー制御用に使えます。閉じる操作と接続切断では VM の終了処理を行います。
`display off` は描画を止め、消灯要求はウィンドウを黒くするだけで、出力の電源管理と開閉の判断はシェルに任せます。

デスクトップエントリの例は [micromidp.desktop](../targets/linuxdev/examples/micromidp.desktop) です。
配置先に合わせて `/opt/micromidp` と `/home/user` を書き換え、シェルが読む applications ディレクトリに置きます。
端末のファイル名にシェル展開は使えません。
起動時に接続できなければ、セッションの環境変数とソケットへのアクセス権を確認します。
ビルド時に無効だった場合は、その旨を通知して終了します。
KYF31 では phoc 上で、待受画面のシェルから起動しています（確認の範囲は [対応状況](STATUS.md)）。
コンポジタが `wp_fractional_scale_v1` と `wp_viewporter` を持っていれば（ビルド時に wayland-protocols 1.31 以降のプロトコル定義が見つかったとき）、ウィンドウの描画は出力の画素の大きさで行います。出力の倍率が 2.5 のときも、コンポジタによる拡大縮小は入りません。無いときは、整数の `wl_output` の倍率を使います。
文字入力は、下記「OS の文字入力ダイアログ」を使います。text-input-v3 による直接の入力は未実装です。接続する箇所は `ldev_wayland.c` の `keyboard_focus()` です。

## 音声

MIDP の音声（`Manager.playTone`、トーン列、MIDI の Player）は、ボードと同じ合成器（`targets/common/audio_synth.c`）で PCM にします。
音声専用のスレッドが合成器からサンプルを取り出して出力先へ書くので、VM のガベージコレクションで止まっても音は途切れません。

合成器は make の `VKVM_SYNTH` で選びます。既定の `psg` は矩形波の簡単な音源です。`mss` は FM 音源の micro-smaf-synth で、SMAF（`.mmf`）も再生できます。

```sh
scripts/fetch-micro-smaf-synth.sh                       # third_party/micro-smaf-synth（または MSS_DIR=<パス>）
make -C targets/linuxdev RUNNER_ARCH=armhf VKVM_SYNTH=mss
```

`mss` では、起動時に環境変数 `VKVM_MSS_PROFILE=<ファイル>` の音色データ（MSPF）を読みます。読めないときは内蔵の音色のまま鳴ります。詳しくは [AUDIO.md](AUDIO.md) の「シンセの選択」です。
合成器のサンプリング周波数はビルド時の `AUDIO_RATE`（既定 48000）で決まり、出力は S16_LE です。

| 指定 | 内容 |
|---|---|
| `alsa[,channels=1\|2][,buffer_ms=N][:DEVICE]` | ALSA の PCM 再生。`DEVICE` の既定は `default` |
| `wav:FILE` | 実時間で WAV ファイルに書く。PC での確認用 |
| `none` | 出力しない |

`DEVICE` は最初のコロンより後ろをそのまま ALSA に渡します。
ALSA のデバイス名にはカンマや `=` が入る（`plughw:1,0`、`file:FILE=out.raw`）ので、オプションはコロンより前に書きます。

```sh
./micromidp-linuxdev --audio alsa:plughw:0,0 app.jar
./micromidp-linuxdev --audio alsa,channels=1,buffer_ms=40:hw:0,0 app.jar
```

- `channels` の既定は 2 です。合成器はモノラルなので、同じ値を左右に書きます。ハードウェアのデバイス（`hw:`）はモノラルを受け付けないことが多いためです。
- `buffer_ms`（既定 80）は ALSA に要求する遅延です。小さくすると操作から音までが短くなり、アンダーランが起きやすくなります。
- `hw:` を直接使う場合、デバイスが 48000 Hz、S16_LE、指定したチャンネル数を受け付ける必要があります。受け付けなければ `plughw:` か `default` で変換させます。
- 出力の経路（どのスピーカーへ出すか）は ALSA のミキサーで決まります。このフロントエンドはミキサーを操作しません。端末では起動前に `amixer` などで経路を設定します。

`libasound.so.2` は起動後に dlopen で読み込みます。
読み込めない場合やデバイスを開けない場合は、理由を通知して無音で動作を続けます。

```text
[ldev] audio unavailable: libasound.so.2 not loadable: ...
[ldev] audio alsa plughw:0,0 48000 Hz 2 ch
```

## 入力

| 指定 | 内容 |
|---|---|
| `evdev` | `/dev/input/event*` のうち、対応ファイルにあるキーか開閉スイッチを報告できるデバイスをすべて開く |
| `evdev:PATH` | そのデバイスだけを開く（診断用） |
| `evdev-replay:FILE` | `struct input_event` の列をファイルまたは FIFO から読む。端末で採取した入力を PC で再生できる |
| `cmd:-` / `cmd:PATH` | 行コマンドを標準入力、ファイル、FIFO から読む |

event の番号は起動ごとに変わることがあるので、通常は `evdev` の自動検出を使います。

evdev からは次のように読みます。

- `EV_KEY` の値は 1 が押下、0 が解放、2 がリピートです。リピートはカーネルが送るものだけを使い、フロントエンドでは生成しません。
- `SYN_DROPPED` を受けたら、次の `SYN_REPORT` までのイベントを捨て、`EVIOCGKEY` で現在の押下状態を読み直します。
- 開閉スイッチの初期状態は、デバイスを開いたときに `EVIOCGSW` で読みます。

### 論理キー

入力元のコードは、まず次の論理キーに変換します。
論理キーから MIDP のキーへの変換は `ldev_keys.c` だけが行います。

| 論理キー | MIDP のキー |
|---|---|
| `UP` `DOWN` `LEFT` `RIGHT` | 方向キー |
| `OK` | SELECT |
| `SOFT1` `SOFT2` | ソフトキー 1、2 |
| `BACK` | CLEAR |
| `CALL` | SEND |
| `DIGIT_0`〜`DIGIT_9` `STAR` `HASH` | `0`〜`9`、`*`、`#` |
| `END` `SOFT3` `SOFT4` | なし。`END` はポリシーが使い、MIDlet には渡さない |

複数のキーが同じ論理キーに対応する場合、論理キーは最初の押下で押され、最後の解放で離れます。
同時押しは、論理キーごとに状態を持つので区別できます。

### キー対応ファイル

Linux の入力コードと論理キーの対応を、テキストで書きます。
`#` 以降は注釈です。

```text
key 116   END          # EV_KEY のコード → 論理キー
lid 0 closed=1         # 開閉を報告する EV_SW のコードと、閉じたときの値
device matrix_keypad   # 自動検出で開くデバイスを、名前の部分一致で絞る（複数行可）
```

`keymaps/kyf31.keymap` は、KYF31 の実機で全キーを `--log-raw` で押して確かめた対応表です（2026-11-03）。
テンキーは `matrix_keypad.67`、終話（電源キー）は `qpnp_pon`、開閉は `gpio-keys` の `SW_LID`（閉じると 1）という別々のデバイスから届きます。
左右のソフトキーは 59 と 60 で、`SOFT1` と `SOFT2` に割り当てています。
メールキー（61）とブラウザキー（62）は `SOFT3` と `SOFT4` で、MIDlet には渡りません。
F1〜F3 と刻印されたキー（63〜65）と、側面のマナーキー（`qpnp_pon` の 254）は割り当てていません。
コードはデバイスツリーで決まり、純正の boot イメージのデバイスツリーに同じコードが並んでいるので、純正カーネルでも同じです。

`keymaps/pc-keyboard.keymap` は、PC のキーボードを evdev で読むための対応表です。

## 終話キーと開閉

終話キーと開閉で何をするかは本体 UI が決めることなので、VM には組み込まず、`ldev_policy.c` に分けています。
既定の動作は次のとおりです。いずれも KYF31 の純正動作を測ったものではありません。

| 操作 | 既定の動作 |
|---|---|
| 終話キーの押下 | MIDlet に終了を要求する。終了後はアプリケーションマネージャを起動する（`--on-exit`） |
| 閉じる | 押下中のキーをすべて解放し、MIDlet に中断を要求し、消灯する |
| 開く | 点灯して最後の画面を描き直し、キー状態を解放し、MIDlet に復帰を要求する |
| 閉じている間のキー | 押下とリピートは MIDlet に渡さない。閉じる前に押したキーの解放だけは渡す |

中断は MIDP の `pauseApp()` を呼ぶ協調的な中断で、MIDlet のスレッドを止めるものではありません。
CPU のサスペンド、バックライトの制御、`/sys/power/state` への書き込みはしません。

要求と完了は別の通知として標準出力に出ます。

```text
[ldev] pause requested
[ldev] pause done (status 0)
```

完了が一定時間内に来なければ `exit no-response`（5 秒）、`pause no-response`（3 秒）と通知します。
強制終了するかどうかは、通知を受けた側が決めます。

## 行コマンド

`cmd:` 入力は PC での操作と試験に使います。
本体 UI から制御する場合も同じコマンドを使えます。
結果はすべて `[ldev]` で始まる行として標準出力に出し、ログは標準エラー出力とログファイルに出します。

| コマンド | 内容 |
|---|---|
| `key KEY down\|up\|repeat` | 論理キーの状態を 1 つ送る |
| `tap KEY [ms]` | 押下して、`ms` ミリ秒後（既定 80）に解放する |
| `lid open\|closed\|unknown` | 開閉の報告を送る |
| `wait ms` | この入力元の以降の行を `ms` ミリ秒待たせる |
| `snap FILE` | 画面を PPM 画像に書き出す |
| `pause` / `resume` / `exit` | MIDlet に中断、復帰、終了を要求する |
| `input off` / `input on` | キーの配送を止める（押下中のキーは先に解放させる。`--grab` ならデバイスを手放してから通知する）/ 再開する（`--grab` なら独占し直す） |
| `display off` / `display on` | 描画を止める（パネルの電源には触れない）/ 再開して最新の画面を描く |
| `redraw` | 最新の画面を描き直す |
| `freeze` / `thaw` | VM を止める（Java のスレッドも音声の合成も進まない）/ 止めた位置から再開する |
| `launch manager` / `launch suite ID` | 実行中のものが終わったあとに起動する |
| `status` | 状態（実行状態、開閉、中断、VM の停止、消灯、描画と入力の停止、描画回数）を出す |
| `echo TEXT` / `quit` | 印を出力する / VM を止めて終了する |

## 端末側から受け取る情報

端末での接続には、端末側の作業で次の情報を確定させる必要があります。
このフロントエンドは、どの項目もコードの変更ではなく設定で受け取れるようにしてあります。

| 情報 | 使い道 | 確認方法 |
|---|---|---|
| sysroot とコンパイラ（版と hash） | 端末で動くバイナリのビルド | 最小のバイナリを端末で起動する |
| fbdev のデバイスと形式 | `--display fbdev:...` | このフロントエンドの起動ログ（`fbdev:` の行） |
| 書き込み後の表示更新の要否 | `update=none` か `pan` か | 両方で画面が変わるかを見る |
| 入力デバイスの名前とコード | `kyf31.keymap` の修正 | `--log-raw` の `raw ... key code` の行、または evtest |
| 開閉の報告方法と極性、起動時の状態 | `lid` 行 | `--log-raw` の `raw ... switch` の行 |
| 書き込める領域 | `--data`、`--cache` | 再起動後に `rms.jar` の記録が残るか |
| ALSA のデバイスと経路 | `--audio alsa:...`、起動前のミキサー設定 | `aplay -l`、`audiotest.jar` の音が鳴るか |

`--log-raw` を付けて全キーを押し、開閉を数回繰り返すと、上の入力の情報が 1 回の実行でそろいます。

## 待機と起床

メインループは、入力・コマンド・Wayland などの fd と、起床用の eventfd を `poll()` で待ちます。
MIDP がどのスレッドからスライスを要求しても（`javacall_schedule_vm_timeslice()`）、eventfd に書き込むので
すぐに起きます。待つ時間は次の中で最も早い時刻までです。

- VM が返した次のスライスの時刻と、javacall タイマー（`Thread.sleep` など）の期限
- 振動の次の区切り、Wayland のキーリピート
- 再生中の音声や処理中の通信があるときは 10 ミリ秒（終了や準備完了をポーリングで調べるため）
- それ以外は 1 秒（命令の応答待ちやソフトキー再接続など、秒単位の期限のため）

VM 自身も、期限付きの待機（`Thread.sleep` など）をしているスレッドがなければ、次のスライスを
100 ミリ秒後として返します。そのため起きる回数は状態によって違います。

- `freeze` 中（VM を動かさない）: 1 秒に 1 回程度
- 動いている MIDlet が何もしていないとき: 1 秒に 10 回程度（VM の 100 ミリ秒の区切り）

## 未対応の機能

- ALSA のミキサー（出力経路と音量）は操作しません。
- このフロントエンド自身には日本語の文字入力（マルチタップ、かな変換）がありません。数字キーはキーとして MIDlet に届きます。日本語は、OS の文字入力ダイアログ（下記）が使える環境でだけ入力できます。
- 日本語表示には `--font` で Unifont を指定する必要があります。
- 画面の回転はありません。

## ファイル

| ファイル | 内容 |
|---|---|
| `targets/linuxdev/src/main.c` | 引数、保存先、セッション、メインループ |
| `targets/linuxdev/src/ldev_policy.c` | 終話キーと開閉のポリシー |
| `targets/linuxdev/src/ldev_surface.c` | 画素変換、拡大、PPM 出力 |
| `targets/linuxdev/src/ldev_display.c` | 画面の唯一の書き込み元（消灯中の保持、描き直し） |
| `targets/linuxdev/src/ldev_fbdev.c` / `ldev_sim.c` / `ldev_wayland.c` | fbdev、仮想パネル、Wayland とキーボード |
| `targets/linuxdev/src/ldev_input.c` | 入力元をまたいだキー状態の管理 |
| `targets/linuxdev/src/ldev_evdev.c` / `ldev_cmd.c` | evdev と行コマンド |
| `targets/linuxdev/src/ldev_audio.c` | 音声の出力スレッド、ALSA、WAV |
| `targets/linuxdev/src/ldev_keymap.c` / `ldev_keys.c` | キー対応ファイルと論理キー |
| `targets/linuxdev/test/test_unit.c` / `smoke.py` | 単体試験と結合試験 |

## OS の文字入力ダイアログ

`--ime auto`（既定）では、編集可能な Form の TextField または TextBox で OK を押した時に、
`$XDG_RUNTIME_DIR/bananui-input-dialog` へ接続を試みます。表示時には自動で開きません。
TextBox を見るだけの場合や従来の数字キー入力を続ける場合に、画面を遮らないためです。
`--ime off`、ソケットがない場合、接続が切れた場合は従来の phoneME 入力モードを使います。
UNEDITABLE は開きません。ダイアログ表示中も MIDlet は動きます。

クライアントは Wayland の app ID（`--app-id`）と、ラベル、現在値、最大文字数、MIDP の制約を
version 1 の Unix socket プロトコルで渡します。完了値は MIDP の通常の文字列検証を通し、
制約違反または長すぎる値は変更しません。画面を離れると要求を取り消します。
パスワード値はログに出しません。`cmd:` 試験入力では `ime dialog on`、`ime done TEXT`、
`ime cancel`、`ime dialog off` で同じイベント経路を試せます。
`out/imeprobe.jar` は ANY・NUMERIC・PASSWORD と TextBox の診断用です。
この probe は診断のため PASSWORD を含む値を UTF-16 の hex でログへ出します。

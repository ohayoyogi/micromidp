# ランチャーから micromidp を起動する

端末の待受画面やメニューを別のネイティブプログラム（以下「ランチャー」）として作り、その中から `micromidp-linuxdev` を起動する場合の取り決めです。
ランチャーと micromidp の間でやり取りする引数、コマンド、通知、終了コードと、画面とキーの受け渡しの手順を定めます。

`micromidp-linuxdev` 自体の機能とオプションは [Linux 端末向けフロントエンド](LINUX-DEVICE.md) を参照してください。

## 構成

```text
ランチャー（常駐）
  │  fork/exec、制御用 FIFO（コマンド）、標準出力（通知）、終了コード、シグナル
  ▼
micromidp-linuxdev（MIDlet を使う間だけ動く子プロセス）
```

ランチャーは、MIDlet を起動するたびに `micromidp-linuxdev` を子プロセスとして起動します。
MIDlet が終われば子プロセスも終わり、そのメモリはすべて解放されます。
VM が応答しなくなっても、ランチャーはシグナルで子プロセスを止められます。

## 所有権

画面、キー、電源のそれぞれについて、操作するプロセスを常に一つに決めます。

| 対象 | 持ち主 |
|---|---|
| 消灯と点灯、バックライト、サスペンド | 常にランチャー。micromidp は `blank=0` で起動し、パネルの電源に触れない |
| 画面への描画 | MIDlet の実行中は micromidp。ランチャーが画面を使う間は `display off` で micromidp の描画を止める |
| 終話キー、電源キー、開閉 | 常にランチャー。micromidp は `--end ignore --lid none` で起動し、これらに反応しない |
| テンキー（数字、方向、決定、ソフトキー） | MIDlet の実行中は micromidp（`--grab` で `EVIOCGRAB` により独占）。ランチャーがダイアログを出す間は `input off` で止め、ランチャーが `EVIOCGRAB` で独占する |

micromidp に開かせる入力デバイスは、キー対応ファイルの `device` 行で絞ります。
KYF31 では、テンキーが `matrix_keypad.67`、電源キー（終話）が `qpnp_pon` という別のデバイスです（実機で確認）。テンキーだけを開かせるには `device matrix_keypad` を足します。

## 起動

ランチャーが渡す引数の例です。

```sh
mkfifo /run/micromidp.ctl
micromidp-linuxdev \
    --lib /opt/micromidp/lib --data /data/micromidp --cache /tmp/micromidp \
    --display fbdev:/dev/fb0,blank=0 \
    --input cmd:/run/micromidp.ctl --input evdev --keymap /opt/micromidp/keypad.keymap \
    --end ignore --lid none --on-exit quit --grab \
    --suite 2
```

| オプション | 理由 |
|---|---|
| `--on-exit quit` | MIDlet が終わったらプロセスを終える。待受に戻るのはランチャーの仕事 |
| `--end ignore --lid none` | 終話キーと開閉の扱いはランチャーが決める |
| `--grab` | MIDlet 向けのキーがコンソール（VT）など他の読み手に届かない。`input off` の通知の時点でデバイスは手放されているので、ランチャーはそのあと独占できる |
| `blank=0` | パネルの電源はランチャーだけが操作する |
| `--input cmd:FIFO` | ランチャーからのコマンドを受ける。FIFO は読み書き両用で開くので、ランチャーが書き込みのたびに開き直しても入力の終わりにはならない |
| `--suite ID` / JAR のパス / なし | 起動する suite / インストールしてから起動 / アプリケーションマネージャ |

## 一覧とインストール

ランチャーのメニューに並べる MIDlet の一覧は、VM を起動せずに取得できます。

```sh
micromidp-linuxdev --lib ... --data /data/micromidp --list-suites
```

```text
[ldev] hello protocol=1 pid=1234
[ldev] suite 2	Size	micromidp	1.0.0
[ldev] midlet 2	1	Size	org.example.SizeMIDlet
[ldev] midlets 2 1
[ldev] suite 3	RMS	micromidp	1.0.0
[ldev] midlet 3	1	RMS	org.example.RmsMIDlet
[ldev] midlets 3 1
[ldev] suites 2
[ldev] bye status=0
```

`suite` 行の各欄は、ID、`MIDlet-Name`、`MIDlet-Vendor`、`MIDlet-Version` の順で、タブで区切ります。
続く `midlet` 行は ID、MIDlet の番号、表示名、起動クラスの順です。複数 MIDlet を持つ suite は番号ごとに行を出します。
各 suite の末尾に `midlets ID N`、一覧の末尾に `suites N` を出します。suite 情報や MIDlet 一覧が読めない suite は `error suite ID: ...` を出して飛ばし、残りの一覧を続けます。`suites N` は一覧に出した数です。飛ばした suite も `--remove-suite ID` で削除できます。

一覧で得た ID と番号で特定の MIDlet を起動できます。

```sh
micromidp-linuxdev --lib ... --data /data/micromidp --suite 2 --midlet 1 --on-exit quit
```

`--remove-suite ID` は MIDP の suite store API で suite と RMS などの保存データを削除します。ファイル名から suite ID を推定して削除しません。

同じファイル名で中身の違う JAR を渡すと、インストーラに渡します。`MIDlet-Name` と `MIDlet-Vendor` が同じなら、その suite を同じ ID のまま入れ替え、RMS は残します。違うアプリなら新しい ID で入り、元の suite はそのまま残ります。

インストールだけを行う場合は `--install-only` を付けます。
インストーラも MIDlet なので画面を必要とします。
画面に何も出したくなければ `--display sim` を指定します。

```sh
micromidp-linuxdev --lib ... --data /data/micromidp --display sim --install-only /sdcard/app.jar
```

成功すると `installed suite N` を出して終了コード 0 で終わります。
同じ JAR（ファイル名で判定）が記録済みなら、インストールせずに記録済みの suite として扱います。

## コマンド

ランチャーは制御用 FIFO に、改行で終わるコマンドを書きます。
全コマンドの一覧は [Linux 端末向けフロントエンド](LINUX-DEVICE.md) の「行コマンド」にあります。
ランチャーが主に使うのは次のコマンドです。

| コマンド | 動作 | 通知 |
|---|---|---|
| `exit` | MIDlet に終了を要求する | `exit requested`、完了で `exit done after N ms` |
| `pause` / `resume` | MIDlet に中断（`pauseApp()`）と復帰を要求する | `pause requested`、完了で `pause done (status N)` |
| `freeze` | VM を止める。Java のスレッドは一つも動かず、音声の合成も進まない | `freeze` |
| `thaw` | VM を再開する。止めた位置から続きを動かす | `thaw after N ms` |
| `input off` | 押下中のキーをすべて MIDlet に解放させてから、以後のキーを捨てる | `input off` |
| `input on` | キーの配送を再開する。停止中に押されたキーは押されなかったものとして扱う | `input on` |
| `display off` | 描画を止める。パネルの電源と画面の内容には触れない | `display off` |
| `display on` | 描画を再開し、MIDlet の最新の画面を描き直す | `display on` |
| `redraw` | 最新の画面を描き直す | `redraw` |
| `status` | 状態を 1 行で返す | `status state=... frozen=0 ... display=on input=on ...` |
| `quit` | VM を止めてプロセスを終える | `quit requested`、`bye status=0` |

`display off` の間も MIDlet は動き続け、描いた内容は保持されます。
`display on` で描かれるのは、停止前の画面ではなく、その時点の最新の画面です。

### pause と freeze の違い

`pause` は MIDlet の `pauseApp()` を呼ぶだけです。
MIDP の仕様上、MIDlet は `pauseApp()` のあとも動き続けられるので、ゲームのループやタイマー、再生中の音は止まりません。

`freeze` は、micromidp が VM のタイムスライスを呼ぶのをやめることで、VM 全体を止めます。
MIDlet は止められたことを知らず、`thaw` のあと、止まった位置から動き続けます。
止めている間、音声の出力は無音を流し続け、合成器は進めません。
止めている間に `exit` か `quit` を受けると、micromidp は VM を再開してから終了させます。

`freeze` の間も壁時計は進みます。
`System.currentTimeMillis()` で経過時間を測る MIDlet は、`thaw` のあとに止めていた時間の分だけ時刻が飛んだように見えます。

## 通知

micromidp は標準出力に、`[ldev] ` で始まる 1 行の通知を出します。
標準出力にはこのほか、VM と MIDlet の出力（`[vkvm]` や `System.out`）も混ざるので、ランチャーは `[ldev] ` で始まる行だけを読みます。
ログは標準エラー出力と `--cache` のログファイルに出します。

| 通知 | 意味 |
|---|---|
| `hello protocol=N pid=P` | 最初の行。`N` はこの取り決めの版（現在 1） |
| `state idle\|installing\|running\|quit` | セッションの状態が変わった |
| `launch ID\|manager` | MIDlet または マネージャを起動した |
| `installed suite N` | インストールが終わった |
| `midlet exited after N ms[ without drawing]` | MIDlet が終わった。`without drawing` は一度も描かずに終わったこと |
| `X requested` / `X done ...` / `X no-response after N ms` / `X rejected: ...` | 要求（`exit`、`pause`、`resume`）の受付、完了、時間切れ、拒否 |
| `audio ...` / `audio unavailable: ...` | 音声出力の状態 |
| `error ...` | 失敗。`error setup: ...` は起動前の設定の失敗 |
| `bye status=N` | 最後の行。`N` は終了コードと同じ |
| `crash signal=N (NAME)` | 異常終了した。`bye` の代わりの最後の行で、この直後に同じシグナルで終わる |

要求の完了を待つ時間は、`exit` が 5 秒、`pause` と `resume` が 3 秒です。
時間内に完了しなければ `no-response` を通知しますが、micromidp は自分では何もしません。
強制終了するかどうかはランチャーが決めます。

## 終了コード

| コード | 意味 |
|---|---|
| 0 | 正常に終わった（`quit`、`--on-exit quit` で MIDlet が終わった、一覧やインストールの成功） |
| 1 | 設定の失敗。保存先、画面、キー対応ファイル、入力、音声の指定を使えない |
| 2 | コマンドラインの誤り |
| 3 | セッションの失敗。インストールや起動に失敗した（`--on-exit quit`、`--install-only`、`--list-suites` のとき） |

SIGTERM と SIGINT では、VM を止めてから終了コード 0 で終わります（下記「強制終了」）。
SIGKILL で終わった場合、終了コードは得られず、ランチャーはシグナルによる終了として受け取ります。

VM か micromidp 自身の不具合で SIGSEGV、SIGBUS、SIGILL、SIGFPE、SIGABRT を受けた場合は、`crash signal=N (NAME)` を通知してから、同じシグナルで終わります。
ランチャーが受け取る終了状態は、そのシグナルによる終了のままです。
落ちた位置（`addr`、`pc`、`lr`、実行ファイルの読み込み先 `base`）はログに出します。
`pc` と `lr` が実行ファイルの中なら、括弧内のオフセットを `addr2line -e micromidp-linuxdev` に渡すと関数名と行が分かります。

異常終了した micromidp は画面を片付けません。
パネルには最後のフレームが残り、そのままでは止まって見えるので、ランチャーは `bye` を受けずにシグナルで終わった子プロセスを異常終了として扱い、「終了」と同じく独占を解いて待受を描き直します。

## 手順

### 終話キーでダイアログを出す

ダイアログを出している間、MIDlet は止めておきます。
ランチャーが終話キーの押下を受けたら、次の順に進めます。

1. `input off` を送り、`input off` の通知を待つ。micromidp が押下中のキーを MIDlet に解放させる。
2. `freeze` と `display off` を送る。
3. テンキーのデバイスを `EVIOCGRAB` で独占する。micromidp が指示に従わない場合も、キーは MIDlet に届かない。`--grab` の micromidp は 1 の通知より前にデバイスを手放している。
4. ダイアログを描き、選択を受け付ける。

1 を 2 と 3 より先に行うのは、キーの解放を MIDlet に届けるためです。
`freeze` のあとでは VM が動かないので解放は処理されず、独占のあとでは解放の入力そのものが micromidp に届きません。
どちらの場合も、MIDlet の中でキーが押されたままになります。

選択ごとの続きは次のとおりです。

| 選択 | 手順 |
|---|---|
| 終了 | `exit` を送る（止めていれば micromidp が再開してから終了させる）。`exit done` と終了を待つ。`no-response` なら SIGTERM、それでも終わらなければ SIGKILL。独占を解いて待受を描く |
| キャンセル | 独占を解き、`thaw`、`display on`、`input on` の順に送る |
| 中断 | 下の「中断して待受に戻る」の手順をとる |

ダイアログの間は `pause` を送りません。
MIDlet から見て、ダイアログは何も起きなかったのと同じになります。

### 中断して待受に戻る

待受に戻る間は、`thaw`、`pause` の順に送り、`pause done` を待ってから、もう一度 `freeze` を送ります。
`pause` を挟むのは、長い中断の前に MIDlet が `pauseApp()` で状態を保存できるようにするためです。
中断している間にランチャーが micromidp を終了させても、保存した状態は RMS に残ります。
`pause done` が来ないまま `no-response` になった場合も、そのまま `freeze` を送ってかまいません。

再開するときは、`thaw`、`resume`、`display on`、`input on` の順に送ります。

中断中の micromidp はメモリを確保したままです。
この構成の VM は一度に一つの MIDlet しか動かせないので、中断中に別の MIDlet を起動するときは、中断中のものを先に終了させます。

### 閉じる・開く

| 操作 | 手順 |
|---|---|
| 閉じる | `input off`、`display off` を送り、「中断して待受に戻る」と同じく `pause` のあと `freeze` する。ランチャーが消灯する |
| 開く | ランチャーが点灯し、`thaw`、`resume`、`display on`、`input on` を送る |

### 着信・アラームなどで画面を使う

短い割り込みなら「終話キーでダイアログを出す」と同じ手順で止めて取り、用が済んだら「キャンセル」の手順で返します。
通話のように長くなる場合は、「中断して待受に戻る」の手順をとります。

### 強制終了

SIGTERM を受けた micromidp は、VM を停止してから `bye status=0` を出して終わります。
VM が 1 回のタイムスライスから戻らない状態では SIGTERM も処理されないので、一定時間で終わらなければ SIGKILL を送ります。
SIGKILL で終えた場合、書き込み途中だった RMS が失われることがあります。

## micromidp 側で確認したこと

この取り決めのうち micromidp 側の動作は、結合試験（`make -C targets/linuxdev smoke`）で確かめています。
確認できた範囲は [対応状況](STATUS.md) を参照してください。
`EVIOCGRAB` による独占とテンキーのデバイス分離はランチャーと端末の側の動作なので、この試験の対象外です。
micromidp の `--grab`（独占、`input off` での手放しと `input on` での独占し直し）は実デバイスが要るので、結合試験ではなく実機で確かめています。

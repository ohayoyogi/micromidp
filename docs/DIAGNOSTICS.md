# 診断 MIDlet で表示・入力・音声・保存を確認する

ビルド、preverify、起動、描画、入力、音声、保存はそれぞれ別の結果です。
以下の期待結果を観察してから合否を記録します。任意の携帯アプリの互換性は判定しません。

## 配布する診断と用途

ゲーム・性能測定・通信テストを含む全体の入口は [サンプル一覧](../samples/README.md) です。

| ソース / JAR | 用途 | 終了操作 |
|---|---|---|
| `samples/hello-midlet` / `hello-midlet.jar` | 最小の起動確認。ソフトキー判定には使わない | `0` |
| `samples/text/src/TextMIDlet.java` / `text.jar` | キー押下・解放・リピート、左右 Command、文字・数字入力 | `#` または Right を 2 回 → Exit |
| `samples/size/src/SizeMIDlet.java` / `size.jar` | 枠、RGB、正方形と円、Canvas 寸法 | `0`、通常画面では Exit も可 |
| `samples/fonttest/src/FontTestMIDlet.java` / `fonttest.jar` | 日本語bitmapのS/M/L metrics、幅、anchor/clip、Canvas/Form描画 | Canvas/Form CommandのExit |
| `samples/rms/src/RMSMIDlet.java` / `rms.jar` | 保存・close/reopen・次回起動時の読み戻し | Exit |
| `samples/audiotest` / `audiotest.jar` | MIDI・playTone・トーン列と Player イベント | `0` または Exit（完了後も結果は画面に残る） |

再現可能な画面テストは Size、入力・生存の観察は Text と AudioTest の進行表示を使います。
PlanetJump 等の配布ゲームは遊ぶためのコンテンツです。スコア保存があっても失敗原因を表示しないため、
RMS の合否には専用サンプルを使います。Heap/Bench はメモリ・性能向け、Hang は意図的な停止試験で、
この通常診断セットには含めません。

## ビルド・インストール

### Windows

[Windows の準備](WINDOWS.md)を済ませ、リポジトリ直下の Windows PowerShell 5.1 で実行できます。
PowerShell 7 を使う場合は、以下の `powershell.exe` を `pwsh` に置き換えます。
JDK/Cygwin が既定と異なる場合は同ページの引数を指定します。Python の実行には uv を使います。
uv を PATH に追加するか、`-UvExe 'C:\tools\uv.exe'` のように実在するパスを Build に追加します。
MIDI 生成用の Python 3 は uv が管理します。

```powershell
powershell.exe -NoProfile -File .\scripts\build-phoneme-windows.ps1 -Action Build
$runtime = Join-Path $PWD 'build\windows\i386\diagnostic-runtime'
foreach ($sample in @('text', 'size', 'rms', 'audiotest')) {
    powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action Install -Sample $sample -RuntimeDir $runtime
}
powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action List -RuntimeDir $runtime
```

`build/windows/i386/sample/` の 5 組の JAR/JAD が成果物です。各 JAR はコンパイル、preverify、
StackMap 検査を通り、AudioTest には生成した `demo.mid` が入ります。
配布時は上表の JAR と対応する JAD をペアで含め、この手順と対象構成を添付します。
Windows ではこのページの診断用保存領域を一貫して使ってください。

List に出た対象の suite ID を指定します。次は Text が ID 2 の場合です。

```powershell
powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action Run -Sample text -SuiteId 2 -RuntimeDir $runtime
```

Size/RMS/AudioTest も同様に `-Sample` とその ID を指定し、1 本ずつ終了させて起動します。
診断の Run には ID が必須です。Hello の既定の起動方法は変わりません。
ランタイムが別なら ID も別です。ログは `build/windows/i386/logs/runtime-*.log` に上書きされるため、
各試験後に証跡フォルダへコピーします。

### マイコン・libretro

[対象スタックをビルド](BUILDING.md)した環境で実行します。

```sh
JDK8=/path/to/jdk8 VKVM_CONTENT_INCLUDE="text.jar size.jar rms.jar audiotest.jar" scripts/build-content.sh
```

必要に応じて同スクリプトの `CLDC_BUILD` / `MIDP_BUILD` を対象出力に指定します。
`out/` に JAR と `apps.txt` ができます。必要な診断名が `apps.txt` にあることを確認してから、
対象の[書き込み手順](SETUP.md)でイメージに含めます。`samples/EXCLUDE` の診断除外は
この環境変数で一時的に解除します。配布ゲーム向けの通常ビルドへ戻すときは変数を外します。
音声非対応構成では `audiotest.jar` を省けます。複数アプリを置けない構成では診断 JAR を 1 本ずつ
単体起動用に選びます。イメージ容量を確認し、RMS の再起動試験中は再書き込みしないでください。
libretro のヘッドレス実行だけでは、実物のキーやスピーカーの合否は判定できません。

### libretro の新規インストール比較

任意の診断アプリを新規インストールして起動する比較には、
[`scripts/run-libretro-smoke.py`](../scripts/run-libretro-smoke.py) を使います。
Python 標準ライブラリだけで動作するため、Linux、Windows、macOS のいずれでも
`uv run --no-project python`（または同じ Python 3 実行環境）から呼び出せます。
RetroArch 本体、同じ ABI の core、アプリ JAR、システムテンプレートを指定し、毎回存在しない
保存領域を `--case-dir` に指定します。テンプレートにインストール済み suite やユーザーデータを
含めません。標準の `samples/size` を対象にする場合は、`out/size.jar` と
`--expect-log '[SIZE] mode='` を指定できます。

例えば Linux では、次のように新しい case directory を指定します。

`/path/to/system` は配布物の `system/`（中に `micromidp/` があるディレクトリ）へ置き換えます。

```sh
uv run --no-project python scripts/run-libretro-smoke.py \
  --retroarch /opt/retroarch --core build/libretro/i386-pic/micromidp_libretro.so \
  --system-template /path/to/system --jar out/size.jar \
  --case-dir "$PWD/build/size-linux-$(date +%s)" --seconds 10 \
  --expect-log '[SIZE] mode='
```

`--expect-log` と `--fail-log` は必要な回数だけ指定できるリテラル文字列です。
前者が一つでも欠ければ `INCONCLUSIVE`、後者が妥当な実時間観測中に見つかれば `FAIL` になります。
指定しなければ、インストール完了、`BOOT`、正の suite index、入力 JAR と一致する保存 JAR、
最終 PNG、妥当な観測時間だけを確認します。アプリ固有の合否や停止原因を、この runner の
既定値から推測しません。独自の core 設定が必要な場合は `--core-options path/to/options.cfg`
を指定します。ファイルは private case へコピーして使い、元ファイルは変更しません。

この検査はフレーム数や RetroArch の Runtime 表示を経過時間として扱いません。起動前に、実時間を測れる
設定（`vrr_runloop_enable = "true"`、`fastforward_ratio = "1.0"`、null ドライバ、同期設定）を検査し、
設定が欠落・変更されていれば子プロセスを起動せず、`result.json` に `INCONCLUSIVE`、
`test_validity = INVALID`、`application_result = NOT_EVALUATED`、終了コード 2 を記録します。子プロセスの
開始直前から終了後まで `time.monotonic()` で実時間を測り、設定秒数の 80% に満たない終了は
観測を無効とします。外側の期限で終了させた場合も同じ扱いです。終了コード 0 や成功らしい画面だけでも合格にはなりません。インストール完了、BOOT、
正の suite index、`_suites.dat`、入力 JAR と一致する `00000002.jar`、最終 PNG を同時に確認します。外側の期限を
超えた場合、または証跡が足りない場合も `INCONCLUSIVE` として記録し、VM のハングとは断定しません。
結果は case の `result.json` とログに残ります。OS 間の差を主張する前に、これらの証跡と core・
JAR の SHA256、実行した commit を保存してください。短時間で終了したときは、まず時計と
同期設定を調べてから、ログや画面だけで停止原因を推測しないでください。

最初に読む診断ログは `logs/diagnostics.log` です。先頭に `time.monotonic()` で測った frontend
プロセスの実時間、設定した実行時間と期限、RetroArch が報告した content accounting を別々に記録します。
`[Runtime] Content ran for a total of: ...` は stock RetroArch の表記です。別の表記を使う frontend でも
同じ値は RetroArch が
フレームから算出する content accounting であり、プロセスの実時間ではありません。診断ログではこの意味を明記して正規化しますが、
`stdout.log`、`stderr.log`、`retroarch.log` は変更せず証拠として残します。Runtime の形式を解釈できない
行は、実時間かどうかを確認できない「unverified frontend runtime metric」として記録し、測定した実時間には
使いません。RetroArch の主ログに Runtime 行があるときはそこから一度だけ読み、なければ Runtime 行を
含む一つの出力へフォールバックするため、stdout と stderr のミラー出力を合算しません。
`result.json` には時計、実時間の範囲、frontend metric の意味、診断ログのパスを保存します。

以前の timeout 修正はコア内部のインストール待ち時間を直しただけで、RetroArch の Runtime 表示や
`--max-frames` による終了条件を変更していません。短い実時間で終了した frontend が表示した 69 秒を
実時間と誤読しないため、runner は Runtime の値を時計として使わず、短い観測を無効にします。stock
RetroArch の検査に表示文言の変更は必要ありません。

## 1. キーと Command（Text）

KEYS 画面の `P` は押下、`R` は解放、`H` はリピートです。各行は ` 種類 コード a=ゲームアクション`。
上部のカウンターと末尾のイベントが見えます。次を 1 キーずつ押して離します。

| 操作 | 期待結果 |
|---|---|
| 上・下・左・右 | 同じコードの P/R、ゲームアクションが順に 1/6/2/5 |
| 決定（Windows Enter） | P/R、ゲームアクション 8 |
| 数字 0〜9 | 各キーの P/R、コード 48〜57。数字を方向と同一視しない |
| 左ソフトキー（Windows F1） | `CMD Left` と Left カウンターが増える |
| 右ソフトキー（Windows F2） | `CMD Right` と Right カウンターが増える |

この通常 Canvas では、ソフトキーは MIDP の UI 層から `CommandListener.commandAction` へ届きます。
左は BACK 型、右は SCREEN 型の Command を登録しています。F1/F2 の raw P/R がなくても、
**それぞれの Command とカウンターが表示された場合だけ**その Command 入力を合格にできます。
無反応は未確認または不合格です。別スキンがメニューへ配置した場合は画面のラベルとメニュー選択経路も記録します。

方向キーと数字 5 を各 2 秒ほど保持して離し、最初の P、保持中の H、最後の R を記録します。
`H` を出さないターゲットは[入力仕様](WINDOWS-REFERENCE.md#主要-7-キーと-12-キー)と
[キーパッド](KEYPAD.md)の実装・構成を確認し、リピート対応の有無と実測を分けます。
単発タップの成功から長押しを成功扱いしません。

右 Command を 2 回発火させるか、`#`（Windows では[割り当て表](WINDOWS-REFERENCE.md#主要-7-キーと-12-キー)参照）でメニューを開き、
Numbers を選び `0123456789` を入力します。Show を選ぶと Input result に長さ 10 と
`[0123456789]` が表示されるのが期待結果です。キーイベントと入力欄への文字変換は別項目です。
Text (multi-tap)は ANY 入力欄です。対応する実機で入力モードを確認し、例えば 2 を短く 1 回、
確定待ち後に 2 を 2 回押し、期待文字と実際の文字列を Show で比較します。
モード・待ち時間も記録してください。Windows の PC キーボード入力は実機のマルチタップの代用にはしません。
Keys で戻れます。右 Command は偶数回目にメニューを開きます。終了はメニューの Exit です。数字キーのない 7 キー構成でも右 Command から進めます。

## 2. 表示と回転（Size）

画面は自動で切り替わりません。`5`・決定（または Next）で Titled → No title → Fullscreen を切り替えます。

- 四辺の白い 1 ピクセル枠が欠けずに見える。
- R/G/B ラベルの背景が順に純赤・純緑・純青で、入れ替わりがない。
- 黄色の正方形の縦横が同じ長さで、内接する円が真円に見える。拡大表示では倍率も記録する。
- `Canvas WxH` を各モードで記録する。タイトル・ソフトキーバーがある通常 Canvas は物理画面より小さい。
- 対応構成の回転を操作し、寸法と枠が更新され、色と縦横比が保たれることを確認する。

Windows は F3 で 240×320 と 320×240 を切り替えます。Fullscreen の寸法はそれぞれこの値、
通常 Canvas はバーを除いた値です。176×220 はその構成の実機か libretro で別途確認します。
回転操作がない構成は回転非対応として記録し、画面サイズの合格で代用しません。`0` で終了します。数字キーがない場合は決定で通常画面へ戻し、Exit を選びます。

## 3. 日本語フォント（FontTest）

`fonttest.jar` は既定のインストール対象から除外している。必要なビルドでは
`VKVM_CONTENT_INCLUDE="fonttest.jar"` を指定する。日本語packを使う場合は、対象profileと
coverage setをCビルド前に固定する。例えばcustom subsetは
`VKVM_JAPANESE_FONT_PROFILE=standard VKVM_JAPANESE_FONT_SET=custom-utf8`
とし、`VKVM_JAPANESE_FONT_TEXT_FILE=samples/fonttest/characters.txt`を渡す。
起動時に `[FONTTEST]` 行を記録し、
`heightTuple`、`getSize()`、`getHeight()`、baseline、和文・ASCII・半角カナの
`charWidth`/`stringWidth`、`charSum`との一致を別々に確認する。

`heightTuple` が `11/12/14` ならcompact、`12/14/16` ならstandard、`12/16/24`
ならroomyである。small/medium/largeが同じ値になる場合は`legacy`として記録し、
日本語bitmapの合格とは分ける。`[FONTTEST] ALLPASS measurementsOnly=true` はenum、
metrics、幅和、空文字幅の検査だけを示し、実機の視認性を自動的に合格とはしない。

Canvasではplain/bold/italic+underlineの混在、offscreen Image、translate、setClip、
TOP/LEFTとBOTTOM/RIGHT anchor、baseline線、右端clip、未収録U+E000のtofuを確認する。
`日本語Form`/`画面Canvas` Commandで日本語ラベルと半角カナを表示し、Canvasへ戻れることを
確認する。pause/resume後に例外がなく、Exitで安全に終了することも記録する。

## 4. 音声（AudioTest）

[機能対応表](FEATURES.md)と[音声仕様](AUDIO.md)で、音声を有効にしたビルド、配線、
出力機器を確認します。**標準 Windows ビルドは `USE_JSR_135=false` で音声非対応です。**
そこで AudioTest が Player エラーを表示しても、対応機器の音声が故障したとは判断しません。
playTone が例外なしで戻るスタブもあるため、その OK だけで可聴音を成功扱いしません。

起動すると MIDI Player 作成、END_OF_MEDIA、ループ、停止・再開、20 回の作成/close、
5 音の playTone、ToneControl の入力・状態検査と再生を順番に試験します。ToneControl の
入力検査では null、未定義ブロック、切り詰めたヘッダーの拒否を確認し、再生ステップでは
prefetch 後と再生中の setSequence 拒否、および END_OF_MEDIA を確認します。再生列には
ブロック定義と呼び出し、REPEAT、SILENCE、SET_VOLUME を含めます。
上部に進行状態または API ALL PASS / N FAILED、各項目に OK/NG が出ます。上下または 2/8 でログをスクロールできます。
MIDI 終了待ちは 60 秒、ループ待ちは 120 秒が上限です。音声対応構成では全項目 OK が API の期待結果です。
音声が有効なのに NG や無音なら、その項目を不合格として残します。

API の合格は、文法の網羅、ブロック展開、反復回数、音程、音量、休符の長さ、再生タイミングを証明しません。
これらは PCM 検査または実機での個別測定が必要です。耳で確認する場合は MIDI の演奏と繰り返し、
停止中の無音と再開、上昇する playTone、ToneControl のブロック音・休符・音量差を別に記録します。
歪み・途切れ・停止後の鳴り残りも記録します。API ALL PASS でも未試聴なら可聴音は未確認です。
`0` または Exit で終了できます。

## 4. 保存と再起動（RMS）

1. 初回は NO PREVIOUS STORE、既存のストアがあれば PREVIOUS と保存値が出ます。
   ERROR は読み込み等の失敗で、ストアが存在しない状態と区別します。
2. Write を選び、MATCH close/reopen と `rms-数字` の値を記録・撮影します。
   これは close 後の読み戻し一致です。まだプロセス再起動の成功ではありません。
3. Exit で終了し、**同じ保存領域・suite ID**で RMS を再実行します。
   Write を押す前に PREVIOUS の値を手順 2 と比較します。完全一致が再起動後の保存成功です。
4. もう一度 Write で新しい値を保存して繰り返し、古い値が残っただけでないことを確認します。

Form の内容が長い場合は方向キーでスクロールします。`-Fresh`、再インストール、ファームウェアの
再書き込み、保存フォルダの削除はこの試験中に行いません。電源断後の保持を確認する場合も、
正常終了後の電源再投入として別途記録します。書き込み途中の電源断耐性はこの診断の範囲外です。

## 記録

合格=期待結果を観察、不合格=期待と異なる、非対応=構成の仕様上提供しない、未確認=未実施/証拠不足です。
非対応は根拠となる設定を添え、単に反応がないだけで非対応と断定しません。

```text
commit / 変更差分 / 日時:
OS・ツールチェーン / ボード / 画面 / 音声設定 / メモリ構成:
JAR名・SHA256 / runtime・suite ID:
build / preverify / start / exit:
各方向・決定・数字のP/R / 長押しH / 左右Command:
Numbersの結果 / multi-tapのモード・期待文字・結果:
各Canvas寸法 / 枠 / RGB / 縦横比 / 回転:
音声各API / 可聴音:
RMS保存値 / 次回起動値 / 再度書き込んだ値:
項目ごとの合格・不合格・非対応・未確認と根拠:
ログ・画面証跡:
```

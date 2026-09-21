# 診断MIDletで表示・入力・音声・保存を確認する

ビルド、preverify、起動、描画、入力、音声、保存はそれぞれ別の結果です。
以下の期待結果を観察してから合否を記録します。任意の携帯アプリの互換性は判定しません。

## 配布する診断と用途

| ソース / JAR | 用途 | 終了操作 |
|---|---|---|
| `examples/hello-midlet` / `hello-midlet.jar` | 最小の起動確認。ソフトキー判定には使わない | `0` |
| `content/TextMIDlet.java` / `text.jar` | キー押下・解放・リピート、左右Command、文字・数字入力 | `#`またはRightを2回 → Exit |
| `content/SizeMIDlet.java` / `size.jar` | 枠、RGB、正方形と円、Canvas寸法 | `0`、通常画面ではExitも可 |
| `content/RMSMIDlet.java` / `rms.jar` | 保存・close/reopen・次回起動時の読み戻し | Exit |
| `content/audiotest` / `audiotest.jar` | MIDI・playTone・トーン列とPlayerイベント | `0`またはExit（完了後も結果は画面に残る） |

既存のText、Size、AudioTestを拡張しています。過去の[libretroの記録](../targets/libretro/README.md)に
登場する `render-test.jar` と `bootmark.jar` は、現在の追跡ソースにはありません。
再現可能な画面テストはSize、入力・生存の観察はTextとAudioTestの進行表示を使います。
PlanetJump等の配布ゲームは遊ぶためのコンテンツです。スコア保存があっても失敗原因を表示しないため、
RMSの合否には専用サンプルを使います。Heap/Benchはメモリ・性能向け、Hangは意図的な停止試験で、
この通常診断セットには含めません。

## ビルド・インストール

### Windows

[Windowsの準備](WINDOWS.md)を済ませ、リポジトリ直下のWindows PowerShell 5.1で実行できます。
PowerShell 7を使う場合は、以下の`powershell.exe`を`pwsh`に置き換えます。
JDK/Cygwinが既定と異なる場合は同ページの引数を指定します。Pythonの実行にはuvを使います。
uvをPATHに追加するか、`-UvExe 'C:\tools\uv.exe'` のように実在するパスをBuildに追加します。
MIDI生成用のPython 3はuvが管理します。

```powershell
powershell.exe -NoProfile -File .\scripts\build-phoneme-windows.ps1 -Action Build
$runtime = Join-Path $PWD 'build\windows\i386\diagnostic-runtime'
foreach ($sample in @('text', 'size', 'rms', 'audiotest')) {
    powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action Install -Sample $sample -RuntimeDir $runtime
}
powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action List -RuntimeDir $runtime
```

`build/windows/i386/sample/` の5組のJAR/JADが成果物です。各JARはコンパイル、preverify、
StackMap検査を通り、AudioTestには生成した `demo.mid` が入ります。
配布時は上表のJARと対応するJADをペアで含め、この手順と対象構成を添付します。
Windowsではこのページの診断用保存領域を一貫して使ってください。

Listに出た対象のsuite IDを指定します。次はTextがID 2の場合です。

```powershell
powershell.exe -NoProfile -File .\scripts\run-phoneme-windows.ps1 -Action Run -Sample text -SuiteId 2 -RuntimeDir $runtime
```

Size/RMS/AudioTestも同様に `-Sample` とそのIDを指定し、1本ずつ終了させて起動します。
診断のRunにはIDが必須です。Helloの既定の起動方法は変わりません。
ランタイムが別ならIDも別です。ログは `build/windows/i386/logs/runtime-*.log` に上書きされるため、
各試験後に証跡フォルダへコピーします。

### マイコン・libretro

[対象スタックをビルド](BUILDING.md)した環境で実行します。

```sh
JDK8=/path/to/jdk8 VKVM_CONTENT_INCLUDE="text.jar size.jar rms.jar audiotest.jar" scripts/build-content.sh
```

必要に応じて同スクリプトの `CLDC_BUILD` / `MIDP_BUILD` を対象出力に指定します。
`out/` にJARと `apps.txt` ができます。必要な診断名が `apps.txt` にあることを確認してから、
対象の[書き込み手順](SETUP.md)でイメージに含めます。`content/EXCLUDE` の診断除外は
この環境変数で一時的に解除します。配布ゲーム向けの通常ビルドへ戻すときは変数を外します。
音声非対応構成では `audiotest.jar` を省けます。複数アプリを置けない構成では診断JARを1本ずつ
単体起動用に選びます。イメージ容量を確認し、RMSの再起動試験中は再書き込みしないでください。
libretroのヘッドレス実行だけでは、実物のキーやスピーカーの合否は判定できません。

## 1. キーとCommand（Text）

KEYS画面の `P` は押下、`R` は解放、`H` はリピートです。各行は `種類 コード a=ゲームアクション`。
上部のカウンターと末尾のイベントが見えます。次を1キーずつ押して離します。

| 操作 | 期待結果 |
|---|---|
| 上・下・左・右 | 同じコードのP/R、ゲームアクションが順に1/6/2/5 |
| 決定（Windows Enter） | P/R、ゲームアクション8 |
| 数字0〜9 | 各キーのP/R、コード48〜57。数字を方向と同一視しない |
| 左ソフトキー（Windows F1） | `CMD Left` とLeftカウンターが増える |
| 右ソフトキー（Windows F2） | `CMD Right` とRightカウンターが増える |

この通常Canvasでは、ソフトキーはMIDPのUI層から `CommandListener.commandAction` へ届きます。
左はBACK型、右はSCREEN型のCommandを登録しています。F1/F2のraw P/Rがなくても、
**それぞれのCommandとカウンターが表示された場合だけ**そのCommand入力を合格にできます。
無反応は未確認または不合格です。別スキンがメニューへ配置した場合は画面のラベルとメニュー選択経路も記録します。

方向キーと数字5を各2秒ほど保持して離し、最初のP、保持中のH、最後のRを記録します。
`H`を出さないターゲットは[入力仕様](WINDOWS-REFERENCE.md#主要-7-キーと-12-キー)と
[キーパッド](KEYPAD.md)の実装・構成を確認し、リピート対応の有無と実測を分けます。
単発タップの成功から長押しを成功扱いしません。

右Commandを2回発火させるか、`#`（Windowsでは[割り当て表](WINDOWS-REFERENCE.md#主要-7-キーと-12-キー)参照）でメニューを開き、
Numbersを選び `0123456789` を入力します。Showを選ぶとInput resultに長さ10と
`[0123456789]` が表示されるのが期待結果です。キーイベントと入力欄への文字変換は別項目です。
Text (multi-tap)はANY入力欄です。対応する実機で入力モードを確認し、例えば2を短く1回、
確定待ち後に2を2回押し、期待文字と実際の文字列をShowで比較します。
モード・待ち時間も記録してください。WindowsのPCキーボード入力は実機のマルチタップの代用にはしません。
Keysで戻れます。右Commandは偶数回目にメニューを開きます。終了はメニューのExitです。数字キーのない7キー構成でも右Commandから進めます。

## 2. 表示と回転（Size）

画面は自動で切り替わりません。`5`・決定（またはNext）でTitled → No title → Fullscreenを切り替えます。

- 四辺の白い1ピクセル枠が欠けずに見える。
- R/G/Bラベルの背景が順に純赤・純緑・純青で、入れ替わりがない。
- 黄色の正方形の縦横が同じ長さで、内接する円が真円に見える。拡大表示では倍率も記録する。
- `Canvas WxH` を各モードで記録する。タイトル・ソフトキーバーがある通常Canvasは物理画面より小さい。
- 対応構成の回転を操作し、寸法と枠が更新され、色と縦横比が保たれることを確認する。

WindowsはF3で240×320と320×240を切り替えます。Fullscreenの寸法はそれぞれこの値、
通常Canvasはバーを除いた値です。176×220はその構成の実機かlibretroで別途確認します。
回転操作がない構成は回転非対応として記録し、画面サイズの合格で代用しません。`0`で終了します。数字キーがない場合は決定で通常画面へ戻し、Exitを選びます。

## 3. 音声（AudioTest）

[機能対応表](FEATURES.md)と[音声仕様](AUDIO.md)で、音声を有効にしたビルド、配線、
出力機器を確認します。**標準Windowsビルドは `USE_JSR_135=false` で音声非対応です。**
そこでAudioTestがPlayerエラーを表示しても、対応機器の音声が故障したとは判断しません。
playToneが例外なしで戻るスタブもあるため、そのOKだけで可聴音を成功扱いしません。

起動するとMIDI Player作成、END_OF_MEDIA、ループ、停止・再開、20回の作成/close、
5音のplayTone、3音のToneControl列を順番に試験します。
上部に進行状態またはAPI ALL PASS / N FAILED、各項目にOK/NGが出ます。上下または2/8でログをスクロールできます。
MIDI終了待ちは60秒、ループ待ちは120秒が上限です。音声対応構成では全項目OKがAPIの期待結果です。
音声が有効なのにNGや無音なら、その項目を不合格として残します。

耳で別に確認する期待結果は、MIDIの演奏と繰り返し、停止中の無音と再開、
最後の5音の上昇音および3音のトーン列です。歪み・途切れ・停止後の鳴り残りも記録します。
API ALL PASSでも未試聴なら可聴音は未確認です。`0`またはExitで終了できます。

## 4. 保存と再起動（RMS）

1. 初回はNO PREVIOUS STORE、既存のストアがあればPREVIOUSと保存値が出ます。
   ERRORは読み込み等の失敗で、ストアが存在しない状態と区別します。
2. Writeを選び、MATCH close/reopenと `rms-数字` の値を記録・撮影します。
   これはclose後の読み戻し一致です。まだプロセス再起動の成功ではありません。
3. Exitで終了し、**同じ保存領域・suite ID**でRMSを再実行します。
   Writeを押す前にPREVIOUSの値を手順2と比較します。完全一致が再起動後の保存成功です。
4. もう一度Writeで新しい値を保存して繰り返し、古い値が残っただけでないことを確認します。

Formの内容が長い場合は方向キーでスクロールします。`-Fresh`、再インストール、ファームウェアの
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

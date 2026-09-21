# Windows自動テスト

Windowsフロントエンドには、前面ウィンドウやデスクトップの画面取得に依存せず、
入力・回転・描画・終了を確認するテスト用インターフェースがあります。
通常起動では無効です。ネットワークの待受や任意コマンドの実行機能はありません。

## 実行

[Windowsのビルド手順](WINDOWS.md)でビルドした後、Windows標準のPowerShell 5.1で実行できます。
PowerShell 7の追加インストールは不要です。7を使う場合は`powershell.exe`を`pwsh`に置き換えます。

```powershell
powershell.exe -NoProfile -File scripts/test-windows-interface.ps1
```

テストごとに新しい保存領域を作り、ビルド済みのHello MIDletをインストールします。
既存のruntimeやRMSデータを削除しません。標準のVM設定を使い、明示的に
`-Interpret`を付けた場合だけ`-int`で実行します。

成功時は終了コード0、失敗時は1です。次の項目を別々に確認します。

- 操作窓口の準備、MIDletの起動通知、最初の描画。
- `1`と上キーの押下・リピート・解放を、HelloのJava側ログで確認。
- 回転による240×320から320×240への変化と、両方向の描画バッファの保存。
- 不明なコマンド、複数行の要求、不正なキー値・余分な引数の拒否。
- shutdown要求後のMIDlet終了通知とプロセスの正常終了。

描画バッファを取得するので、他のウィンドウに隠れていても画面を保存できます。
PPMファイルの寸法とバイト数も検査します。ただし、任意のMIDletの見た目が正しいこと、
物理キーボードの配列や実時間の長押し生成、実機の動作までは証明しません。

結果は`build/windows/i386/test-interface/<固有ID>/`に残ります。
`summary.json`には段階、終了コード、所要時間、各要求の応答時間、検証済み項目が入り、
インストールとアプリの標準出力・標準エラー、縦横の`frame-*.ppm`も保存されます。
`-OutputRoot`で保存先、`-RunMidlet`で実行ファイルを指定できます。

インストールと各起動確認の期限は`-TimeoutSec`（既定10秒）、コマンド応答とJava側の
入力確認は各3秒、正常終了は5秒です。待機には単調時計を使い、途中終了は期限を待たず
検出します。失敗時は自分で起動したプロセスだけを終了し、証跡を残します。
全体の所要時間と各段階の期限は別です。

## 失敗検出の試験

次は意図的に失敗させる試験です。各コマンドが終了コード1を返すことと、
`summary.json`の分類・段階・時間を確認します。

```powershell
powershell.exe -NoProfile -File scripts/test-windows-interface.ps1 -Scenario EarlyExit -TimeoutSec 2
powershell.exe -NoProfile -File scripts/test-windows-interface.ps1 -Scenario StartupTimeout -TimeoutSec 2
powershell.exe -NoProfile -File scripts/test-windows-interface.ps1 -Scenario ResponseTimeout -TimeoutSec 2
```

| 試験 | 期待結果 |
|---|---|
| EarlyExit | `crash-or-early-exit`、実際の終了コード、起動段階で速やかに検出 |
| StartupTimeout | `timeout`、操作窓口の準備を2秒で打ち切る |
| ResponseTimeout | `timeout`、無効な要求ファイルへの応答待ちを3秒で打ち切る |

EarlyExitはhelp経路の早期終了を使用します。ネイティブクラッシュを意図的に発生させる
試験ではありません。通常の検証失敗は`assertion-or-setup`として期限切れと区別します。

## 他のMIDletから使うプロトコル

インストール済みMIDletの起動時に`MICROMIDP_TEST_DIR`を空の専用ディレクトリへ設定します。
`MIDP_HOME`もそのプロセス専用にします。テストディレクトリは再利用できません。
Win32 ANSIパスを使用し、長さは220バイト未満です。新しいディレクトリを使うことで、
前回のコマンドや結果が次の実行へ混入するのを防ぎます。

ネイティブ側は`owner`、`pid`、`state.json`を作成します。stateには`ready`、`phase`、
`frame`、`width`、`height`が入ります。frameは描画バッファのコピー番号です。
`phase=closed`は終了済みを表し、`ready`だけをアプリ起動の証拠にしてはいけません。
MIDletの起動・終了はライフサイクルの標準出力も確認してください。
テストモードでは標準出力と標準エラーをバッファリングしません。

クライアントは1つ、未応答の要求も1つにします。要求IDは1から始める単調増加の8桁10進数です。
同じディレクトリに`command-00000001.tmp`を書き終えてから、
`command-00000001.cmd`へrenameして公開します。要求本文は127バイト以下のASCIIの1行です。
応答は`response-00000001.json`に`ok`、`detail`、`frame`として公開されます。
期限切れの要求を無条件に再送してはいけません。受け付け済みの可能性があるため、
証跡を残してそのテストを終了します。

| 本文 | 動作 |
|---|---|
| `status` | ネイティブ操作窓口への応答確認 |
| `key 49 pressed` | `1`を押下。末尾は`pressed` / `released` / `repeated` |
| `rotate` | F3と同じ回転通知 |
| `snapshot` | 最後に描画したバッファを`frame-<ID>.ppm`へ保存 |
| `shutdown` | 通常のshutdown通知。プロセスの終了確認は別に必要 |

キー値はjavacallの定数で、方向キーは上=-1、下=-2、左=-3、右=-4、決定=-5、
ソフトキー=-6/-7、数字はASCIIの48〜57、`*`=42、`#`=35です。
キー入力は既存のjavanotify経路へ入り、VMやMIDletを直接呼び出しません。
UIタイマーが25msごとに最大1件を処理します。応答成功は通知の投入成功であり、
Java側の処理完了ではありません。テスト対象アプリのログや表示も検証してください。

描画時にテスト用コピーを保持し、snapshotではそのコピーを書き出します。
通常起動ではコピーもテスト用のファイルI/Oも行いません。複数プロセスの干渉を避けるため、
Win32の描画・イベントキューのmutex名にはPIDを含めています。

## 検証記録

2026-09-21、Windows 11 / MSVC 14.51 / SDK 10.0.26100 / JDK 8u504、
`c67d293fa`を基点とした本変更で、通常VMのスモークテストを確認しました。
一例ではインストール込み約2.2秒、MIDlet起動確認111ms、要求応答9〜63msでした。
これはこの環境の観測値で、性能保証ではありません。入力・回転・正常終了の検証と、
任意のMIDletの互換性や過去に観測されたネイティブクラッシュの解消は別の主張です。

同日にWindows PowerShell 5.1.26100.9444でもビルド、通常VM（約2.4秒）、
インタープリタ（約2.4秒）、3種類の失敗検出を確認しました。
空白・引用符・末尾のバックスラッシュ・空文字の引数受け渡しも確認しています。
この端末では実行ポリシーの既定がRestrictedだったため、検証プロセスにだけ
`-ExecutionPolicy RemoteSigned`を指定しました。PowerShell 7での実行も引き続き確認済みです。

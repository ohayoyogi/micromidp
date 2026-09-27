# Windows 自動テスト

Windows フロントエンドには、前面ウィンドウやデスクトップの画面取得に依存せず、
入力・回転・描画・終了を確認するテスト用インターフェースがあります。
通常起動では無効です。ネットワークの待受や任意コマンドの実行機能はありません。

## 実行

[Windows のビルド手順](WINDOWS.md)でビルドした後、Windows 標準の PowerShell 5.1 で実行できます。
PowerShell 7 の追加インストールは不要です。7 を使う場合は `powershell.exe` を `pwsh` に置き換えます。

```powershell
powershell.exe -NoProfile -File scripts/test-windows-interface.ps1
```

テストごとに新しい保存領域を作り、ビルド済みの Hello MIDlet をインストールします。
既存の runtime や RMS データを削除しません。標準の VM 設定を使い、明示的に
`-Interpret` を付けた場合だけ `-int` で実行します。

成功時は終了コード 0、失敗時は 1 です。次の項目を別々に確認します。

- 操作窓口の準備、MIDlet の起動通知、最初の描画。
- `1` と上キーの押下・リピート・解放を、Hello の Java 側ログで確認。
- 回転による 240×320 から 320×240 への変化と、両方向の描画バッファの保存。
- 不明なコマンド、複数行の要求、不正なキー値・余分な引数の拒否。
- shutdown 要求後の MIDlet 終了通知とプロセスの正常終了。

描画バッファを取得するので、他のウィンドウに隠れていても画面を保存できます。
PPM ファイルの寸法とバイト数も検査します。ただし、任意の MIDlet の見た目が正しいこと、
物理キーボードの配列や実時間の長押し生成、実機の動作までは証明しません。

結果は `build/windows/i386/test-interface/<固有ID>/` に残ります。
`summary.json` には段階、終了コード、所要時間、各要求の応答時間、検証済み項目が入り、
インストールとアプリの標準出力・標準エラー、縦横の `frame-*.ppm` も保存されます。
`-OutputRoot` で保存先、`-RunMidlet` で実行ファイルを指定できます。

インストールと各起動確認の期限は `-TimeoutSec`（既定 10 秒）、コマンド応答と Java 側の
入力確認は各 3 秒、正常終了は 5 秒です。待機には単調時計を使い、途中終了は期限を待たず
検出します。失敗時は自分で起動したプロセスだけを終了し、証跡を残します。
全体の所要時間と各段階の期限は別です。

## 失敗検出の試験

次は意図的に失敗させる試験です。各コマンドが終了コード 1 を返すことと、
`summary.json` の分類・段階・時間を確認します。

```powershell
powershell.exe -NoProfile -File scripts/test-windows-interface.ps1 -Scenario EarlyExit -TimeoutSec 2
powershell.exe -NoProfile -File scripts/test-windows-interface.ps1 -Scenario StartupTimeout -TimeoutSec 2
powershell.exe -NoProfile -File scripts/test-windows-interface.ps1 -Scenario ResponseTimeout -TimeoutSec 2
```

| 試験 | 期待結果 |
|---|---|
| EarlyExit | `crash-or-early-exit`、実際の終了コード、起動段階で速やかに検出 |
| StartupTimeout | `timeout`、操作窓口の準備を 2 秒で打ち切る |
| ResponseTimeout | `timeout`、無効な要求ファイルへの応答待ちを 3 秒で打ち切る |

EarlyExit は help 経路の早期終了を使用します。ネイティブクラッシュを意図的に発生させる
試験ではありません。通常の検証失敗は `assertion-or-setup` として期限切れと区別します。

## 他の MIDlet から使うプロトコル

インストール済み MIDlet の起動時に `MICROMIDP_TEST_DIR` を空の専用ディレクトリへ設定します。
`MIDP_HOME` もそのプロセス専用にします。テストディレクトリは再利用できません。
Win32 ANSI パスを使用し、長さは 220 バイト未満です。新しいディレクトリを使うことで、
前回のコマンドや結果が次の実行へ混入するのを防ぎます。

ネイティブ側は `owner`、`pid`、`state.json` を作成します。state には `ready`、`phase`、
`frame`、`width`、`height` が入ります。frame は描画バッファのコピー番号です。
`phase=closed` は終了済みを表し、`ready` だけをアプリ起動の証拠にしてはいけません。
MIDlet の起動・終了はライフサイクルの標準出力も確認してください。
テストモードでは標準出力と標準エラーをバッファリングしません。

クライアントは 1 つ、未応答の要求も 1 つにします。要求 ID は 1 から始める単調増加の 8 桁 10 進数です。
同じディレクトリに `command-00000001.tmp` を書き終えてから、
`command-00000001.cmd` へ rename して公開します。要求本文は 127 バイト以下の ASCII の 1 行です。
応答は `response-00000001.json` に `ok`、`detail`、`frame` として公開されます。
期限切れの要求を無条件に再送してはいけません。受け付け済みの可能性があるため、
証跡を残してそのテストを終了します。

| 本文 | 動作 |
|---|---|
| `status` | ネイティブ操作窓口への応答確認 |
| `key 49 pressed` | `1` を押下。末尾は `pressed` / `released` / `repeated` |
| `rotate` | F3 と同じ回転通知 |
| `snapshot` | 最後に描画したバッファを `frame-<ID>.ppm` へ保存 |
| `shutdown` | 通常の shutdown 通知。プロセスの終了確認は別に必要 |

キー値は javacall の定数で、方向キーは上=-1、下=-2、左=-3、右=-4、決定=-5、
ソフトキー=-6/-7、数字は ASCII の 48〜57、`*`=42、`#`=35 です。
キー入力は既存の javanotify 経路へ入り、VM や MIDlet を直接呼び出しません。
UI タイマーが 25ms ごとに最大 1 件を処理します。応答成功は通知の投入成功であり、
Java 側の処理完了ではありません。テスト対象アプリのログや表示も検証してください。

描画時にテスト用コピーを保持し、snapshot ではそのコピーを書き出します。
通常起動ではコピーもテスト用のファイル I/O も行いません。複数プロセスの干渉を避けるため、
Win32 の描画・イベントキューの mutex 名には PID を含めています。

## 検証記録

2026-09-21、Windows 11 / MSVC 14.51 / SDK 10.0.26100 / JDK 8u504、
通常 VM のスモークテストを確認しました。
一例ではインストール込み約 2.2 秒、MIDlet 起動確認 111ms、要求応答 9〜63ms でした。
これはこの環境の観測値で、性能保証ではありません。入力・回転・正常終了の検証と、
任意の MIDlet の互換性や過去に観測されたネイティブクラッシュの解消は別の主張です。

Windows PowerShell 5.1.26100.9444 でもビルド、通常 VM（約 2.4 秒）、
インタープリタ（約 2.4 秒）、3 種類の失敗検出を確認しました。
空白・引用符・末尾のバックスラッシュ・空文字の引数受け渡しも確認しています。
この端末では実行ポリシーの既定が Restricted だったため、検証プロセスにだけ
`-ExecutionPolicy RemoteSigned` を指定しました。PowerShell 7 での実行も引き続き確認済みです。

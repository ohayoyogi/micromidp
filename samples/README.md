# サンプル MIDlet 一覧

microMIDPで試す・開発するゲームと診断アプリの入口です。1ディレクトリが1アプリで、[BUILD](BUILD) が一括ビルドの対象と順序を指定します。HelloはWindowsと開発コンテナから個別にビルドします。

ソースはここで編集します。`out/` のJAR、`build/` のビルド結果、各アプリの `dist/`、`targets/esp32s3/storage/` などの格納用コピーは生成物です。

| ディレクトリ | JAR | 主なソース | 用途 | ビルド入口 |
|---|---|---|---|---|
| `bench` | `bench.jar` | `src/BenchMIDlet.java` | 描画・VM ベンチマーク | `scripts/build-content.sh` |
| `hang` | `hang.jar` | `src/HangMIDlet.java` | VM heartbeat の受入試験 | 同上（既定除外） |
| `heap` | `heap.jar` | `src/HeapMIDlet.java` | ヒープ診断 | 同上 |
| `rms` | `rms.jar` | `src/RMSMIDlet.java` | RecordStore 保存診断 | 同上（既定除外） |
| `size` | `size.jar` | `src/SizeMIDlet.java` | Canvas 寸法・色・図形診断 | 同上（既定除外） |
| `fonttest` | `fonttest.jar` | `src/FontTestMIDlet.java` | 日本語bitmap fontのS/M/L metrics・幅・描画診断 | 同上（既定除外） |
| `starraid` | `starraid.jar` | `src/StarRaidMIDlet.java` | ゲーム | 同上 |
| `feedbackprobe` | `feedbackprobe.jar` | `src/FeedbackProbeMIDlet.java` | 振動・バックライト診断 | 同上（既定除外） |
| `softkeyprobe` | `softkeyprobe.jar` | `src/SoftkeyProbeMIDlet.java` | OS ソフトキーバー診断 | 同上（既定除外） |
| `imeprobe` | `imeprobe.jar` | `src/ImeProbeMIDlet.java` | 文字入力ダイアログ診断 | 同上（既定除外） |
| `text` | `text.jar` | `src/TextMIDlet.java` | キー・Command・文字入力診断 | 同上（既定除外） |
| `audiotest` | `audiotest.jar` | `AudioTest.java` | MIDI、playTone、Player イベント | 同上（既定除外） |
| `canon-player` | `canonplayer.jar` | `CanonPlayer.java` | 曲のプレイヤー（標準 MIDI 4 曲と SMAF 1 曲） | 同上（既定除外）。曲は `make-songs.py` が生成する |
| `manyballs` | `manyballs.jar` | `SOURCE_DIR` 参照先 | phoneME ManyBalls デモ | 同上 |
| `netsuite` | `netsuite.jar` | `NetSuite.java` | HTTP 詳細試験 | 同上 |
| `nettest` | `nettest.jar` | `NetTest.java` | HTTP 接続スモーク試験 | 同上 |
| `planet-jump` | `planetjump.jar` | `src/com/micromidp/planetjump/` | ゲーム | 同上 |
| `hello-midlet` | `hello-midlet.jar`（Windows） | `src/HelloMIDlet.java` | Windows・開発用の最小起動確認 | `scripts/build-midlet-windows.sh` / `midletc` |

**`hang.jar` は意図的にVMを停止させます。** 既定ではインストールせず、必要なビルドだけ `VKVM_CONTENT_INCLUDE=hang.jar` を指定します。[EXCLUDE](EXCLUDE) の `rms`、`size`、`text`、`audiotest`、`imeprobe`、`softkeyprobe`、`feedbackprobe`、`canon-player` もコンパイルしますが、既定の `apps.txt` には入りません。

`imeprobe` は、TextBox の編集を 1 回ずつ記録するため、microMIDP 独自の変更通知を使います。標準の MIDP にはこの通知が無いので、ほかの実装でビルドするには変更が要ります。PASSWORD の欄も含めてすべての値を UTF-16 の 16 進で出力するので、本物のパスワードなどは入力しないでください。

一括ビルドの既定の順序は `bench.jar`、`heap.jar`、`starraid.jar`、`manyballs.jar`、`netsuite.jar`、`nettest.jar`、`planetjump.jar` です。配布パッケージはこれとは別に採用アプリを選びます。Helloはこのリストに追加しません。`midletc Hello ...` の出力名は `Hello.jar`、Windows用スクリプトでは `hello-midlet.jar` です。

## ManyBalls と phoneME の境界

`manyballs` は `midp/src/demos/common/classes/com/sun/midp/demos/manyballs/` を `SOURCE_DIR` で参照します。ビルダーはリポジトリ相対パスだけを受け付け、解決後もリポジトリ内にあることを検査します。Sun のヘッダーと upstream ファイルは移動・複製しません。

ほかにも以下の場所にデモやテストがあります。phoneMEの構成に属するため、元の場所で管理します。

| 場所 | 内容 |
|---|---|
| [midp/src/demos](../midp/src/demos)、[porting_demos](../midp/src/porting_demos) | ManyBallsと移植用HelloWorld |
| [midp/src/automation/mvm/example](../midp/src/automation/mvm/example) | phoneMEの自動操作例 |
| [midp/src/ams/example](../midp/src/ams/example) | AMSと実行基盤の実装。フォルダ名にexampleがあるが、利用者用サンプル集ではない |
| [cdc/src/share/basis/demo](../cdc/src/share/basis/demo)、[personal/demo](../cdc/src/share/personal/demo)、[cdc/demo](../cdc/src/share/cdc/demo) | CDC用のGUI・Xletなど。CLDC/MIDP用アプリとは別 |
| [tools/ui-generator/test](../tools/ui-generator/test)、各部品の `i3test/` | ライブラリ・ツールの試験用クラス |
| [profiles](../profiles/README.md) | 将来のJava APIプロファイル用の案内。サンプルは含まない |

## ビルドと移行

```sh
JDK8=/path/to/jdk8 scripts/build-content.sh
```

すでに preverify 済みで別に配布する JAR は `samples/prebuilt/` に置きます（ソースには含めません）。
以前の作業コピーで `content` ディレクトリの下の `prebuilt` に置いていた JAR は、`samples/prebuilt/` へ移してください。
旧 `content`、`examples/hello-midlet`、`games/planet-jump` にあったサンプルは、すべて `samples/` 以下に移動しています。

詳細は [MIDlet 開発](../docs/MIDLET-DEVELOPMENT.md)、[診断手順](../docs/DIAGNOSTICS.md)、[ドキュメント一覧](../docs/README.md)を参照してください。PlanetJump と StarRaid のゲーム部分は各ディレクトリの MIT notice、phoneME runtime とその他のサンプルはそれぞれの upstream ライセンスに従います。

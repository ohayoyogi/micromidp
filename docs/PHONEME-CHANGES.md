# phoneME ソースの変更

phoneME の基点は `5a13f65cff07b2211b7b867c51ada4bb9c7d4f32` です。phoneME の VM、クラスライブラリ、
preverifier はこのツリーで直接管理し、別 checkout へパッチを適用する工程はありません。

## 変更の責務

| 領域 | 主な場所 | 変更時に確認すること |
|---|---|---|
| VM とオブジェクトモデル | `cldc/src/`, `cldc/build/` | ホスト用生成器とターゲット用ライブラリの ABI |
| Java クラスライブラリと AMS | `midp/src/`, `midp/build/` | preverify、suite のライフサイクル、AMS の起動 |
| preverifier | `preverifier/` | JDK 8、対象ホストでの実行 |
| 共通のネイティブ機能 | `javacall/implementation/common/`, `pcsl/` | Linux、Windows、マイコン間の共有範囲 |
| ターゲット設定 | `javacall/configuration/`, `cldc/build/javacall_*` | CFLAGS、ツールチェーン、`arch = c` の選択 |
| JSR-135 | `javacall/implementation/jsr135_mmapi/` | 音声、RAM、フラッシュ書き込みとの組み合わせ |

## 現在の変更点

- 64-bit ホスト、ARM/AArch64 ホスト、現行の C コンパイラでホスト用生成器を動かせるようにする。
- ターゲット設定の CFLAGS を MIDP/CLDC の生成器とライブラリへ渡す。
- slave mode で、次に起動する suite と正常終了の状態を保持する。
- i386 アセンブラ、Windows MSVC/MinGW の ABI と実行ファイル形式を設定から選択する。
- 省略可能な文字入力ダイアログ（[PORTING.md](PORTING.md) の「オプションの文字入力ダイアログ」）。TextBox と TextField の編集を port へ渡し、確定した文字列を `EXTERNAL_IME_EVENT`（`javacall_ime_event.h`）で MIDP のイベントキューへ戻す。port が登録されていなければ、従来の入力モードのまま動く。
- 省略可能な OS ソフトキーバー（同じく「オプションの OS ソフトキーバー」）。`SoftButtonLayer` が左右のラベルを port へ渡し、バーが使える間は画面内のソフトキーの行を空白にする。
- `Display.vibrate()`：振動していないときに停止が失敗しても、新しい振動の要求を拒まない。
- 埋め込み側が MIDlet の状態の変化（中断・再開の完了）を受け取れるようにする（`vkvm_set_lifecycle_listener`）。
- 省略可能な Shift_JIS と EUC-JP の文字コード変換を追加する（`USE_JAPANESE_CONV=true`、既定は無効。[文字コード変換](#文字コード変換)）。
- `microMIDP:` コメントで、上流 phoneME と異なる理由をソースの近くに記録する。

ターゲット固有の配置は次のとおりです。

- CLDC: `cldc/build/javacall_rp2350/`, `javacall_esp32s3/`, `javacall_c_linux/`, `javacall_vita/`
- PCSL: `pcsl/types/javacall_*_gcc/`, `pcsl/makefiles/platforms/`
- Windows MSVC: `javacall_i386_vc` と `javacall/implementation/win32/`
- Windows MinGW: `cldc/build/javacall_i386_mingw/`、`javacall/configuration/windows-mingw/`、
  `javacall/implementation/win32_mingw/`
- 共通移植層: `javacall/implementation/common/`、`midp/`、`jsr135_mmapi/`

## 文字コード変換

phoneME の標準実装が扱うのは UTF-8、UTF-16、ISO-8859-1 だけです。
それ以外の名前を `new String(bytes, "SJIS")` などで指定すると `UnsupportedEncodingException` になります。
`midp/src/i18n/i18n_port/default/native/defaultGenConv.c` の `getLcGenConvMethods()` が常に `NULL` を返していたためです。

このツリーでは、`USE_JAPANESE_CONV=true` を指定してビルドしたときだけ、この移植層に Shift_JIS と EUC-JP の変換器と対応する Java の `Reader` / `Writer` クラスを組み込みます。既定（`USE_JAPANESE_CONV=false` または未指定）では変換表を含めず、上流と同じく `NULL` を返します。

| 指定できる名前 | 変換 |
|---|---|
| `SJIS`、`Shift_JIS`、`MS932`、`CP932`、`Windows-31J` | CP932（Shift_JIS に NEC 拡張と IBM 拡張を加えたもの） |
| `EUC_JP`、`EUC-JP`、`EUCJP` | EUC-JP |

名前は大文字小文字を区別せず、`-` と `_` を同じ文字として扱います。
ただし、実行時に Java 側が実際に受け付けるのは、クラスを用意した `SJIS`、`Shift_JIS`、`MS932`、`EUC_JP`（`EUC-JP` を含む）です。
`CP932`、`Windows-31J`、`EUCJP` は `Reader` と `Writer` のクラスがないため、`InputStreamReader` や `String` からは使えません。

変換の仕様は次のとおりです。

- `SJIS` と `MS932` は同じ表を使うため、結果は同じです。
- EUC-JP は CP932 の表を経由して変換します。
  JIS と CP932 で対応する Unicode が異なる 6 文字（波ダッシュ、双柱、負符号、セント、ポンド、否定記号）だけは、EUC-JP では JIS の対応に補正します。
- JIS X 0212（`0x8F` で始まる 3 バイトの文字）は、バイト列の長さだけ数えて `U+FFFD` に変換します。
- 変換できないバイト列は `U+FFFD` に、符号化できない文字は `?` に置き換えます。例外にはしません。
- 変換表は約 60 KB の定数で、フラッシュに置かれます。

変換表 `cp932_tables.inc` は `scripts/gen-cp932-tables.py` で Python の `cp932` コーデックから生成します。手で編集しません。
`scripts/test-japanese-conv.sh` は、変換器が扱える全文字（CP932 は 9,762 文字、EUC-JP は 7,037 文字）を Python の `cp932` と `euc_jp` の結果と照合します。
JDK と phoneME のビルドは要りません。
変換器の処理は、miniJVM の `jni_charset.c`（Copyright (c) 2023 Gust、MIT License）を元にしています。

`conv.c` は、一つの変換器を複数の名前で共有できるように変更しています。
上流では、非日本語構成の変換器スロットが 1 つだけで、2 種類目のエンコーディングを要求すると失敗していました。

新しいターゲットや機能を追加する場合は [PORTING.md](PORTING.md) を先に確認します。
実機と ABI の対応範囲は [STATUS.md](STATUS.md)、メモリ条件は [MEMORY.md](MEMORY.md) を基準にします。

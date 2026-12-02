# KJX の取り込みと実行

KDDI の旧 EZplus 向けアプリは、JAD と JAR を 1 つにまとめた `.kjx` として配布されました。
`tools/kjx.py` は、この `.kjx` を検証し、JAD と JAR に分けて取り出します。
標準ライブラリだけで動くため、Python 3.8 以降があれば使えます。

KDDI 独自 API を使うアプリの実行には、KDDIP を有効にしたランタイムが必要です。
SMAF 音声を再生するには、micro-smaf-synth を組み込んだフロントエンドを使います。

## RetroArch で直接開く

microMIDP コアをロードし、「コンテンツをロード」から `.kjx` を選びます。
コアは内蔵 JAD を Shift_JIS（CP932）で読み、内蔵 JAR を通常の MIDP インストーラで登録します。
Python や事前の変換は不要です。JAD の属性はアプリから参照でき、JAR のマニフェストは書き換えません。

KDDIP を有効にしたランタイムでは、KJX からインストールしたアプリと、KDDIP プロファイルを宣言するアプリの既定文字コードを Shift_JIS（CP932）にします。JAD のプロファイルが MIDP-1.0 のアプリにも KJX から起動した場合は適用します。アプリが文字コードを指定した場合は、その指定を使います。

Windows の 32 ビット版 RetroArch で使う DLL は、[Windows 用 libretro の手順](../targets/libretro/README.md) でビルドできます。

## JAD と JAR を取り出す

```sh
uv run --no-project python tools/kjx.py info Game.kjx
uv run --no-project python tools/kjx.py extract Game.kjx out/
```

`info` はヘッダ、JAD の属性、警告を JSON で表示します。
`extract` は `out/` に UTF-8 の `Game.jad` と、正規化した `Game.jar` を書き出します。
既存のファイルは上書きせず、エラーにします。

## Linux ランタイムのビルド

JDK 8 と 32 ビット ABI 用のツールチェーンを用意します。必要なパッケージは [Linux スタック](LINUX.md) を参照してください。

```sh
export LINUX_BUILD_ROOT="$PWD/build/linux-kddip"
JDK8=/path/to/jdk8 USE_KDDIP=true scripts/build-phoneme-linux.sh
scripts/fetch-micro-smaf-synth.sh
make -C targets/linuxdev VKVM_SYNTH=mss runtime
```

例えば x86_64 の Linux では、実行ファイルと設定が `build/linuxdev/i386/runtime/` に生成されます。
Wayland 対応が有効なビルドなら、次のように抽出済み JAR を起動できます。

```sh
cd build/linuxdev/i386/runtime
./micromidp-linuxdev --display wayland /path/to/out/Game.jar
```

フレームバッファを使う端末と仮想パネルでの起動方法は [Linux 端末フロントエンド](LINUX-DEVICE.md) を参照してください。
日本語の描画には、Unifont の HEX ファイルを `lib/unifont.hex` に置くか、`--font` で指定します。

### 確認したアプリの依存関係

各 JAR のクラス参照を調べた結果、4 本とも `com.kddi.media.MediaPlayerBox` と
`com.kddi.media.MediaResource` を使っていました。これらのクラスでは、メモリ上の SMAF データを
既存の MMAPI 経由で再生します。押下中のキーを読む `PhoneSystem.getKeyState(false)` は、
Linux のキー入力から更新するビットマスクを返します。

検証用の 4 本のうち、JAD の表記は MIDP-1.0 が 1 本、KDDIP-3.0 が 3 本で、CLDC はすべて 1.0 です。JAD の表記が MIDP-1.0 でも、KDDI の API を使うアプリには KDDIP が必要です。

### Linux での動作確認

2026-12-01 に Linux i386 の仮想パネル（240×320、Unifont、micro-smaf-synth）で、
4 本とも新規インストールから起動し、キーを操作して本編の画面を確認しました。
インストール済み JAR の SHA-256 は、各 KJX から抽出した JAR と一致しました。
4 本とも WAV 出力に非ゼロの PCM サンプルが含まれました。

音楽が無効な状態で始まるアプリでは、設定を有効にしてから再生を確認します。

## その他の取り込み方法

### RP2350／ESP32-S3 に同梱する

KDDIP を有効にしたファームウェアには、元の `.kjx` をそのまま格納できます。
単体起動でもアプリ管理モードでも、基板の初回起動時に内蔵 JAD と JAR をインストールします。
イメージの書き込みはインストール済みアプリとセーブデータ（RMS）を初期化します。

RP2350B-MINI-A の PSRAM 付き構成では、[基板のセットアップ](SETUP-RP2350B-MINI-A.md) に従ってビルド環境を用意し、次のように作ります。
x86-64 Linux では、32 ビットのホスト実行ファイルをビルドできるようにしてから `export HOST_GCC_PREFIX=` を実行します。

```sh
export JDK8=/path/to/jdk8
export MIDP_BUILD=/tmp/build-midp-rp2350-kddip
export CLDC_BUILD=/tmp/build-cldc-rp2350-kddip
export JAVACALL_OUT="$PWD/build-javacall-rp2350"
export CLDC_DIST_DIR="$CLDC_BUILD/javacall_rp2350/dist"
export VKVM_BOARD=rp2350b-mini-a VKVM_BOOT_MODE=ams

USE_KDDIP=true scripts/build-phoneme-rp2350.sh
VKVM_HEAP_IN_PSRAM=1 VKVM_HEAP_KB=1024 VKVM_POOL_KB=1088 VKVM_PSRAM_DIV=4 \
  VKVM_SCREEN=240x320 VKVM_FS_OFFSET_KB=2048 scripts/build-rp2350.sh
scripts/make-rp2350-image.sh /path/to/Game.kjx
```

`out/micromidp-rp2350b-mini-a.uf2` を書き込み、アプリ管理画面から起動します。
RP2350B-MINI-A の既定の配線には音声出力がないため、SMAF再生の呼び出しは無音になります。

ESP32-S3-Nano は、[基板のセットアップ](SETUP-ESP32S3-NANO.md) のビルド環境で次のように作ります。
`VKVM_MIDLET` に KJX を指定する場合は `scripts/build-content.sh` は不要です。

```sh
JDK8=/path/to/jdk8 USE_KDDIP=true VKVM_BOOT_MODE=ams VKVM_SCREEN=240x320 \
  VKVM_MIDLET=/path/to/Game.kjx scripts/build-phoneme-esp32s3.sh esp32s3-nano
```

SMAF 出力を試す場合は [SMAF 音源の手順](AUDIO.md) に従って `VKVM_SYNTH=mss` を選びます。
日本語を描画するには、日本語対応フォントを組み込みます。[フォントの設定](FONT.md)
KDDIP を有効にしたビルドから作った `image-kit/` でも、同じように元の `.kjx` を格納できます。

### PC側でJADとJARに分ける

次の入口は KJX を抽出・正規化してから使います。

| 用途 | 使い方 |
|---|---|
| 標準のマイコン用イメージ | `tools/make-image.py` の `--jar` に `.kjx` を渡す（[カスタムイメージ](CUSTOM-IMAGE.md)） |
| 同梱コンテンツ | `samples/prebuilt/` に `.kjx` を置いて `scripts/build-content.sh` を実行する |
| Windows で試す | `scripts/run-phoneme-windows.ps1 -Action Install -Content 〈ファイル〉`（`.kjx` `.jar` `.jad`） |

KDDIP を有効にしていない標準のイメージキットでは、抽出した JAR に MIDP 2.0 の検査がかかります。
KDDIP を要求するアプリには、上記の KDDIP 対応ファームウェアが必要です。

## JAD の属性を JAR に統合する理由

Linux フロントエンドなどに抽出済み JAR を渡す場合、インストーラは JAR のマニフェストを読みます。
JAD にしかない属性（`MIDlet-X-*` など）は、JAR のマニフェストに書かれていない限りアプリから見えません。
`extract` と、標準キットで `.kjx` を扱う場合の `make-image.py` は、JAD の属性を JAR のマニフェストの主セクションへ書き込んだ JAR を出力します。

- 同名の属性は JAD の値で置き換えます。
- `MIDlet-Jar-URL` と `MIDlet-Jar-Size` は JAR 自身を指す属性なので、統合しません。
- マニフェスト以外のエントリと、マニフェストの主セクション以外はそのまま残します。
- 出力する JAD の `MIDlet-Jar-Size` と `MIDlet-Jar-URL` は、統合後の JAR の大きさと、同じディレクトリに出力した JAR の名前に設定します。

Linux（armhf）の `runMidlet` で、属性を表示する確認用 MIDlet を使って確かめました。
JAD の URL でインストールすると、JAD にしかない属性が読めます。JAR の URL だけでインストールすると読めず（`null`）、同名の属性はマニフェストの値になります。
`kjx.py` で統合した JAR を JAR の URL でインストールした場合は、JAD にしかない属性が読め、同名の属性は JAD の値になります。

## 終了コード

| コード | 意味 |
|---|---|
| 0 | 成功 |
| 2 | ファイルを読めない、または出力先に書けない |
| 3 | 未対応の形式（`KJX` で始まらない、通常の JAR、ZIP でない、など） |
| 4 | 壊れたコンテナ（切り詰め、名前の不正、JAD の文字コード不正、ZIP の破損、パス逸脱など） |

3 と 4 を分けているのは、ツールが扱わない形式と、扱う形式なのに壊れているファイルを区別できるようにするためです。

## 解析するレイアウト

数値はビッグエンディアンです。J2ME-Loader の `AppInstaller.parseKjx` と同じ読み方で、他の実装や資料との突き合わせは済んでいません。

| 内容 | 大きさ |
|---|---|
| マジック `KJX` | 3 バイト |
| `start_jad_pos`（値は記録するだけで、解析には使わない） | 1 バイト |
| KJX ファイル名の長さと名前 | 1 バイト + 名前 |
| JAD の長さ | 2 バイト |
| JAD ファイル名の長さと名前 | 1 バイト + 名前 |
| JAD 本体 | JAD の長さ |
| JAR | ファイルの残り全部 |

## `tools/kjx.py` の検証と正規化

- 各長さがファイルの範囲内であることを確認します。
- ファイル名は Shift_JIS（CP932）として復号し、区切り文字（`/` `\` `:`）、`.`、`..`、制御文字を含む名前を拒否します。JAD 名は `.jad` で終わる必要があります。
- JAD は Shift_JIS として厳密に復号します。復号できなければ拒否します。属性は `キー: 値` の順序付きリストとして保持し、重複も残します。
- JAR 部分は `PK\3\4` で始まる必要があります。末尾から ZIP の終端レコードを探し、ディレクトリの位置と個数が矛盾しないものを採用します。
- 終端レコードとそのコメントの後ろにあるバイト列は `trailer` として報告し、正規化した JAR からは取り除きます。長さは固定と仮定しません。内容の意味は未検証です。
- 正規化した JAR について、エントリ名に絶対パス、`..`、`\`、`:` を含むものを拒否し、全エントリの CRC を検査します。
- 出力する JAD は UTF-8・CRLF で、`MIDlet-Jar-Size` を正規化した JAR の大きさに書き換えます。この属性がなければ追加します。元の値と食い違うときは警告を出します。

## 未対応・未検証

- **配布用チェックサム**：位置と算法を裏づける資料が無いため、検証しません。
- `start_jad_pos` の意味や、複数の JAD を含む形式は未確認です。
- Windows 実機の RetroArch と、マイコン実機での実行は未検証です。

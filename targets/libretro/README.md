# microMIDP — libretro コア

phoneME Feature（CLDC HI + Sun の MIDP）を `../../javacall` の移植層経由で埋め込む libretro コアです。VM をコア内部に含むため、実行環境に JVM は不要です。

実機・ホストでの確認範囲は [STATUS.md](../../docs/STATUS.md)、Raspberry Pi 向けの利用手順は [LINUX-SBC.md](../../docs/LINUX-SBC.md) を参照してください。

## このコアを変更する前に

`targets/libretro/src/` と `targets/libretro/vita/` の実装およびコメントを先に確認してください。PS Vita 実機固有の挙動（ScePvf のグリフ寸法、RetroArch のビューポート再計算条件、`app0:` の読み取り専用マウント）は、該当ソースのコメントに根拠を残しています。

## 入力

### RetroPad（ゲームパッド）

| RetroPad | MIDP キー | 用途 |
|---|---|---|
| 上下左右 | 上下左右 | 方向入力 |
| B | SELECT | 決定・Fire |
| A | `9` | 数字入力（GAME_D 相当） |
| Y | `1` | 数字入力（GAME_A 相当） |
| X | `3` | 数字入力（GAME_B 相当） |
| L | SOFT1 | 左ソフトキー |
| R | SOFT2 | 右ソフトキー |
| L2 | `7` | 数字入力（GAME_C 相当） |
| R2 | `0` | 数字入力 |

- 数字キー全体を使う場合は **START を押しながら**入力します（START＋上/左/下/右 ＝ `8`/`4`/`2`/`6`、START＋B ＝ `5`、START＋L/R ＝ `*`/`#`）。START 単体では入力を生成せず、SELECT は未割当です。
- Vita のメニュー呼び出し（`L+R+START+SELECT`）がすべて押されたフレームでは L/R を抑制し、ソフトキーとの誤爆を防ぎます。

### キーボード（直接入力）

キーボードは RetroPad への変換を介さず直接読み取ります。

| キーボード | MIDP の操作 | 割当の理由 |
|---|---|---|
| 矢印キー | 上下左右 | 方向と操作の一致 |
| Enter / テンキー Enter | 決定（SELECT） | 通常の決定操作に合わせる |
| F1 / F2 | 左 / 右ソフトキー | 隣り合うキーの左右順に合わせる |
| 数字列 / テンキー `0`〜`9` | 同じ数字 | キートップの数字に合わせる |
| `*` / `#` の文字入力 | 同じ記号 | 使用中のキーボード配列に従う |
| `.` / `/`（Shift 不要） | `*` / `#` | テンキーなし・日本語配列での代替入力 |
| テンキー `*` / `/` | `*` / `#` | 記号文字を報告しないフロントエンド向け代替 |
| Backspace | 削除 | 通常の削除操作に合わせる |

- 数字の `5` と決定（SELECT）は別の MIDP キーです。AMS での決定には Enter を使用します。
- RetroArch では [Game Focus](https://docs.libretro.com/guides/input-and-controls/#cores-with-direct-keyboard-input)（既定: Scroll Lock）を有効にしてください。キーボードの RetroPad 二重入力や `F1` メニュー等のホットキー競合を防げます（メニューを開く際は Game Focus を解除します）。
- キーボードの直接入力では物理キーごとに押下・解放を追跡しリピートも渡します。ゲームパッドおよびポーリング方式では状態変化のみを渡し、自動リピートは生成しません。

## コアの構造（slave mode と静的 / 共有コア）

- **slave mode**: `javanotify_vm_timeslice()` が 1 スライス実行して次の待機時間を返す契約は `retro_run` と一致するため、VM 実行部は最小限のコードで収まります。
- **静的コアと共有コア**: PS Vita は `dlopen` がないため `.a` を RetroArch 本体へ静的リンクします。Linux の RetroArch は `.so` を `dlopen` するため、スタック全体を `-fPIC` 付きで別出力先へビルドします（Pi 2 / Pi 4 向け配布物はこの共有コアです）。`frontend` が静的リンク、`dynamic-frontend` が `dlopen` の検証用です。

## ビルド

### Linux（静的コア / 共有コア）

まず [Linux 用 phoneME スタック](../../docs/LINUX.md) をビルドし、続けて libretro 接続層をビルドします。

```sh
# 静的コア + 検証フロントエンド
JDK8=/path/to/jdk8 scripts/build-phoneme-linux.sh
make -C targets/libretro frontend

# Linux RetroArch 用の共有コア（-fPIC）+ 動的検証フロントエンド
JDK8=/path/to/jdk8 LINUX_PIC=1 scripts/build-phoneme-linux.sh
LINUX_PIC=1 SHARED=1 make -C targets/libretro dynamic-frontend
```

- 出力先: 共通スタックは `build/linux/<arch>/`（PIC 版は `build/linux/<arch>-pic/`）、接続層は `build/libretro/<arch>/`（共有コアは `build/libretro/<arch>-pic/`）。`<arch>` は `i386` または `armhf` です。
- 出力先を変更する場合は、両方に同じ `LINUX_BUILD_ROOT` を渡し、make には `LIBRETRO_BUILD_ROOT` も指定します。
- `targets/libretro/test_frontend_pme` と `.a` は最後にビルドした構成への互換リンクです。`make clean RUNNER_ARCH=i386` は指定 ABI の接続層のみを削除します。
- system ディレクトリには共通スタックの `midp/lib/`・`midp/appdb/` と `midp/bin/<cpu>/jwc_properties.ini`（`i386` または `arm`）を配置します。

- 音声の標本化周波数（`AUDIO_RATE`）とシンセの実装（`VKVM_SYNTH`）は make の変数で選びます。値と出力先の選び方は [AUDIO.md](../../docs/AUDIO.md) の「libretro」の節を参照してください。

### PS Vita

```sh
./scripts/build-phoneme-vita.sh             # スタック一式 + コア（VitaSDK）
./scripts/build-vita-vpk.sh                 # RetroArch へ組み込んで VPK 生成
# → out/vita/micromidp_vita.vpk（TITLEID VKVM00003）
```

- **単一アーカイブへの統合**: RetroArch の Vita ビルドは `libretro_vita.a` 1 つだけをリンクするため、`scripts/mergelib` でコアのオブジェクト・`libjvm.a`・`libjavacall.a` を 1 本にまとめます。
- **ホスト側とターゲット側の分離**: `romgen` / `loopgen` / `preverify` はビルドホストで実行する必要があるため、ホスト側は armhf、ターゲット側のみ VitaSDK コンテナでビルドし、コンテナへホストの armhf ランタイムをマウントします（未マウント時はローダ欠損で `No such file or directory` となります）。
- **`runMidlet` のリンク失敗**: `-lnsl` 不足で単体実行ファイルのリンクは失敗しますが、コアは `libjvm.a` を直接リンクするため無害です。

#### VPK の中身

```text
eboot.bin                      コア入り RetroArch
micromidp_libretro.self        core_info 検出用の同一バイナリ
info/micromidp_libretro.info   supported_extensions（ないとコンテンツ一覧に出ない）
micromidp-pme/lib/             MIDP の lib 一式 + jwc_properties.ini（150 ファイル）
```

コアはまず `ux0:data/retroarch/system` を探し、存在しない場合は動作中アプリの読み取り専用領域 `app0:` にフォールバックするため、VPK 内に `micromidp-pme/lib/` を同梱しています。

### Windows（MinGW クロスビルドによる `.dll`）

Linux ホストから MinGW で Windows 向け libretro コア（`.dll`）をビルドします。

```sh
JDK8=/path/to/jdk8 ./scripts/build-phoneme-windows-mingw.sh   # スタック一式
make -C targets/libretro platform=win                         # → micromidp_libretro.dll
```

KDDIP と SMAF を有効にして Windows の 32 ビット版 RetroArch で使う DLL を作ります。

```sh
JDK8=/path/to/jdk8 USE_KDDIP=true scripts/build-phoneme-windows-mingw.sh
scripts/fetch-micro-smaf-synth.sh
make -C targets/libretro platform=win VKVM_SYNTH=mss \
    WINDOWS_OUT="$PWD/build/windows-mingw/i386-kddip"
```

- **MSVC ビルドとの違い**: Windows 上の MSVC ビルド（`scripts/build-phoneme-windows.sh` / `.ps1`）は上流の `phoneMEFeature/win32_x86` を使う `runMidlet.exe` 向けです。こちらは MCU ターゲットと同じ `javacall/implementation/` をビルドする libretro コア向けです。
- **ツールチェーン**: `gcc-mingw-w64-i686-posix` と `g++-mingw-w64-i686-posix` が必要です（`net_posix` が pthread を使うため win32 スレッド版では最終リンクに失敗します）。
- **単一 DLL 化**: `-static` で libgcc・libstdc++・winpthread を取り込み、実行時依存を `KERNEL32` / `WS2_32` / `msvcrt` のみに抑えています。
- **ホスト側生成器の分離**: Vita と同様、`romgen` はホスト gcc で、VM 本体のみ MinGW でビルドします。

### RetroArch で JAR を読み込む

1. 「コアをロード」で `cores/micromidp_libretro.dll`（Linux では `.so`）を選択します。
2. 「コンテンツをロード」で `*.kjx`、`*.jar` または `*.jad` を選択します。コンテンツを省略すると AMS が起動します。

KJX はコアから直接インストールできます。KDDI 独自 API を使うアプリには KDDIP が必要です。[KJX の取り込みと実行](../../docs/KJX.md)

コンテンツが一覧に出ない場合は、`info/micromidp_libretro.info` を RetroArch の Core Info ディレクトリへ配置したあと、RetroArch を終了して `info/core_info.cache` を削除し再起動してください（配布パッケージには自動更新用の `info/core_info.refresh` を同梱しています）。

## 検証用 MIDlet とデスクトップ実行

```sh
./scripts/build-content.sh          # → out/*.jar
```

| JAR | 確認する内容 |
|---|---|
| `size.jar` | 画面枠、RGB、正方形と円、Canvas 寸法 |
| `text.jar` | キー押下・解放・リピート、Command、文字・数字入力 |
| `rms.jar` | RecordStore の保存、close/reopen、再起動後の読み戻し |
| `hello-midlet.jar` | 最小の起動・描画確認（Windows・開発用） |

各サンプルの詳細は [samples/README.md](../../samples/README.md)、診断手順は [DIAGNOSTICS.md](../../docs/DIAGNOSTICS.md) を参照してください。CLDC HI は preverify 済み（`StackMap` 属性あり）の JAR のみ受け付けます。

### ヘッドレス検証フロントエンドでの実行

```sh
# 1 本の JAR を起動して実行
VITAKVM_SAVE_DIR=/tmp/save ./test_frontend_pme x <system-dir> ../../out/bench.jar 400

# コンテンツなし = AMS（アプリ管理画面）を起動
VITAKVM_SAVE_DIR=/tmp/save ./test_frontend_pme x <system-dir> - 400

# 同じ JAR を 2 回ロードして終了・再起動を確認
VITAKVM_SAVE_DIR=/tmp/save ./test_frontend_pme x <system-dir> <first.jar> 400 2

# 1 回目の JAR から 2 回目の JAR へ切り替え
VITAKVM_SAVE_DIR=/tmp/save ./test_frontend_pme x <system-dir> <first.jar> 400 2 <second.jar>

# 120 フレーム目で retro_reset を呼ぶ
VITAKVM_RESET_AT=120 VITAKVM_SAVE_DIR=/tmp/save \
  ./test_frontend_pme x <system-dir> <first.jar> 400
```

- `<system-dir>/micromidp/lib` に MIDP の `lib/`、`jwc_properties.ini`、`manager.jad` を、`<system-dir>/micromidp/appdb` に AMS アイコンを置きます。
- `VITAKVM_DUMP=<frame>` と `VITAKVM_DUMP_FILE=x.ppm` で指定フレームを PPM 画像として書き出せます。
- キー入力はフロントエンド内の `SCRIPT[]` のフレーム番号で自動送出されます。

## ライフサイクルと設計仕様

### インストールの流れとローディング画面

`retro_load_game` は同期呼び出しのためインストール処理を行わず、保存先とコンテンツのパスを決めて戻ります。スイートの照合とインストールは `retro_run` で進めます。

```text
retro_load_game    保存先とコンテンツのパスを決めて戻る

retro_run
  STATE_INSTALL    登録済みのコンテンツは STATE_START へ進む
                   新規の場合はインストーラを 1 スライス/フレームで動かす
                   完了（-2）→ STATE_START / 60 秒打ち切り → STATE_FAILED
  STATE_START      MIDlet セッションを開始 → STATE_RUNNING
  STATE_RUNNING    入力を送出し 1 スライス/フレームで描画。終了（-2）→ SHUTDOWN 要求
  STATE_FAILED     失敗理由を画面に表示し続ける
```

ローディング画面は「作業内容の文字表示」と「動き続けるバー（作業中とハングの区別）」を満たす設計です（MIDP インストーラは進捗率を返さないため、割合表示は行いません）。文字描画には `vkvm_font_draw_ascii()` を使います。

### リセットとコンテンツ切り替え

- **`retro_reset`**: 現在の VM を終了し、同じ保存先（インストール済みスイート索引と RMS を保持）から新しいセッションを開始します。AMS の再起動にも対応します。
- **`retro_unload_game` / 切り替え**: 実行中 VM へ終了イベントを送り完了を待ってから `STATE_IDLE` へ戻ります。フロントエンドがアンロードを省いた場合も、ロード時に前の VM を終了します。

JAR と KJX はファイルの内容で共有スイートストアの索引を引きます。移動や名前変更後も同じ内容なら既存のスイートと RMS を再利用します。JAD は相対パスで JAR を参照できるため、索引には JAD のパスも使います。

単体 JAR が索引にない場合は、提供元、名前、版番号が一致するスイートを探し、格納済みの JAR と照合します。ファイルの内容が変わった場合は、通常の更新処理に渡します。

### 失敗時の表示

データ不足などの通常エラーでは `retro_load_game` は `false` を返さず、`STATE_FAILED` で画面に理由と探索パスを表示します（`false` を返すと RetroArch が汎用メッセージのみ出してコア画面を描画できないため）。前の VM を安全に終了できない場合のみ `false` を返します。

コア自身のエラー文字は内蔵 ASCII フォント（`javacall/implementation/common/font_ascii_data.h`、95 グリフ・1,520 バイト）で描画するため、データディレクトリ欠損時でもメッセージを表示できます（この内蔵フォントは MIDP 本体には渡しません）。

### その他の設計上の決め事

- **読み取り専用媒体での確認**: `app0:` のような読み取り専用環境で `jwc_properties.ini` を開けることを確認するため、デスクトップ検証でも `chmod -w` を試します。
- **セッションごとのプロパティ再読込**: VM 終了時に `javacall_finalize_configurations()` が設定 DB を破棄するため、`javacall_initialize_configurations_from_file` をセッションごとに呼び直します。
- **インストールループの待機尊重**: VM が返す待機ミリ秒を守り、空回りによる過負荷を防ぎます。
- **AMS からの次回起動 suite 取得**: slave mode ではネイティブ巡回ループが常駐しないため、`midpGetNextSuiteToRun()` で保存直後の suite ID を取得します（`VKVM_TRACE_COMMAND_STATE` で追跡可能）。起動時の `The MIDlet suite could not be run.` ログは slave mode 巡回終了時に出る場合があるため、AMS 画面と suite ID ログを併せて判定します。
- **入力定義の一貫性**: ボタン対応表は `SET_INPUT_DESCRIPTORS` と一致させ、RetroArch のメニュー予約コンボと衝突しないよう START 単体・SELECT は未割当としています。

## コアオプション

Linux と Windows のコアでは、VM のタイマー間隔を 8 ms に設定します。
画面サイズはコンテンツを開くときに読み直します。より大きな画面を前提とするアプリは、「コアオプション → Screen size」で `240x320` などを選び、開き直してください。

| オプション | 既定値 | 説明 |
|---|---|---|
| `micromidp_screen` | `176x210` | 画面サイズ（ロード時に確定。MIDP 側の `Canvas.getWidth()` 等も追従） |
| `micromidp_pme_heap` | `2 MB` | Java ヒープサイズ |
| `micromidp_pme_pool` | `4 MB` | MIDP メモリプール（ヒープより大きく設定） |
| `micromidp_keypad` | `disabled` | タッチ操作用オンスクリーンキーパッド（ロード時に確定） |

### オンスクリーンキーパッド

`micromidp_keypad` を `enabled` にすると、タッチ（`RETRO_DEVICE_POINTER`）で操作する 12 キー＋ナビゲーションのキーパッドをキャンバスの右側に描画します。実装は `targets/libretro/src/keypad.c` に閉じており、物理ボタンと同じ `vkvm_send_key` 経路で MIDP へ入力を送ります。

```text
 SK1   SK2
      UP
 LEFT FIRE RIGHT
 CLR  DOWN
  1    2    3
  4    5    6
  7    8    9
  *    0    #
```

- **配置**: 横長画面（960×544 等）でキャンバスの拡大率を落とさないよう、下ではなく横に配置します。フレーム全体は画面アスペクト（16:9）以上の幅になり、`Dot by dot` 時はキャンバスをキーパッド左中央に配置します。
- **操作**: 同時押しは 1 キーまでで、指を移動すると前のキーを離して新しいキーを押します（キーパッド外や隙間へ出ると解放）。
- **描画**: ラベルはコア内蔵の 5×7 フォントで描画するため、外部フォントの有無に依存しません。
- **確認済みの範囲**: 配置・描画・当たり判定・キー送出はコア単体で確認済みです。RetroArch 上のタッチ座標対応および PS Vita 実機でのタッチ操作は未確認です。

## 自己計測と音声・未対応機能

コアは起動時間（単調増加ミリ秒）とヒープ使用量（`mallinfo()` の `uordblks + hblkhd`、mmap 分を含む）をログへ出力します。

```text
[micromidp] BOOT 124 ms to the first MIDlet frame (4 retro_run calls)
[micromidp] MEM heap 6750 KB (was 2576 KB before the VM started), pool 4 MB, java heap 2 MB, screen 176x210
[micromidp] MEM settled heap 6750 KB
```

- **音声**: JSR-135 のトーン・MIDI を内蔵合成器（矩形波・三角波・ノイズによる簡易合成）で 44.1 kHz ステレオの libretro コールバックへ出力します。
- **未対応の機能**: セーブステート（VM スナップショット機能なし）。

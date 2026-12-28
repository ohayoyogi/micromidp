# 音声サブシステム仕様書

microMIDP の J2ME MMAPI 音声合成、I2S 出力、Core 1 オフロードのアーキテクチャおよびハードウェア設計仕様です。
実機での確認状況は [STATUS.md](STATUS.md)、各ボードの対応可否は [FEATURES.md](FEATURES.md) を参照してください。

## 1. 全体アーキテクチャ（3 層分離設計）

音声サブシステムは、MIDlet の描画やイベント処理をブロックせずに MIDI とトーン列を合成するため、3 層に分かれています。

```text
     MIDlet (javax.microedition.media)
                   │
                   ▼
┌─────────────────────────────────────────┐
│ Layer 1: MMAPI 状態機械 (multimedia.c)  │  phoneME JSR-135 統合層。Java 側のライフサイクルを管理
└──────────────────┬──────────────────────┘
                   │ javacall/implementation/jsr135_mmapi/vkvm_synth.h
┌──────────────────▼──────────────────────┐
│ Layer 2: ソフトウェア音源 (synth.c)      │  SMF / トーン列 → PCM 合成。ハード・VM 非依存の純粋 C
└──────────────────┬──────────────────────┘
                   │ targets/common/include/vkvm_audio.h
┌──────────────────▼──────────────────────┐
│ Layer 3: 出力 HAL (audio.c / core1.c)   │  I2S / DMA / Core 1 オフロード。マイコン・環境別
└─────────────────────────────────────────┘
```

各層は公開ヘッダのみを介してつながり、`targets/common/audio_synth.c`（`vkvm_audio_synth_start()`）が初期化します。

| レイヤ | 主要実装ファイル | 責務と依存関係 | 主な動作コンテキスト |
|---|---|---|---|
| **Layer 1**<br>MMAPI 状態機械 | `javacall/implementation/jsr135_mmapi/multimedia.c` | phoneME との JSR-135 結合。`Player` 状態遷移、イベント通知、バッファリング管理 | Core 0（VM スライスループ） |
| **Layer 2**<br>ソフトウェア音源 | `javacall/implementation/jsr135_mmapi/synth.c`<br>`tools/synth/midi2wav.c` | SMF 解析、トーン列解析、波形合成（PCM 生成）。ホストとマイコンで同一コードを使用 | Core 1（合成バッファ生成時） |
| **Layer 3**<br>出力 HAL | `targets/rp2350/src/audio.c`<br>`targets/esp32s3/main/audio.c`<br>`targets/libretro/src/audio.c` | I2S クロック出力、DMA ストリーミング転送、Core 1 駆動、排他制御 | Core 1 / DMA コントローラ |

## 2. 設計規則とマルチコア排他制御

処理を Core 1 へ移すにあたり、デッドロックとメモリ破壊を防ぐため、次の 6 つの規則を設けています。

### 規則 1: Core 1 から MIDP API を呼び出さない

Core 1 からは `javanotify_*`、`javacall_*`、`midp_*` などの VM 側 API を呼び出しません。

- **理由**: microMIDP は組み込み環境向けにシングルスレッド構成（`VKVM_NO_THREADS`）でビルドされており、`javacall/implementation/common/events.c` 内の `vkvm_mutex_lock(m)` は `((void)(m), 0)` と定義され何もしません。また、VM ヒープは Mark-Sweep-Compact 方式（`ObjectHeap.hpp`）で GC 時にオブジェクトのアドレスが移動するため、複数コアからの同時アクセスを前提としていません。
- **代替機構**: Core 1 から Core 0 への状態通知（楽曲終了など）には、ロックフリーの SPSC（Single-Producer Single-Consumer）リングバッファであるメールボックス（`vkvm_mailbox_post()`）を使用します。Core 0 はメインスライスループ内で `vkvm_mailbox_drain()` を呼び出してメッセージを取り出し、安全に `javanotify_*` を実行します。

### 規則 2: Java バイト配列への生ポインタを保持しない

MMAPI 経由で渡される音声データバッファは Java ヒープ上に配置されており、GC で番地が移動するためネイティブ側でポインタを保持しません。`vkvm_synth_load_midi()` はデータをネイティブ領域へコピーしてから処理します。

### 規則 3: 動的 `malloc` を使わない

ヒープ断片化とメモリ不足によるパニックを防ぐため、音声サブシステムは動的メモリ確保（`malloc`）を行いません。必要なワークエリアは呼び出し側から固定長アリーナ（静的バッファ）として渡します。

### 規則 4: RP2350 におけるフラッシュ実行の排他制御（Core 1 Lockout）

Pico SDK の仕様（`hardware/flash.h:111`）では、フラッシュの消去・書き込み中に別のコアがフラッシュ上のコードを実行すると致命的なエラー（fatal）になります。microMIDP は RMS（Record Management System）の保存に littlefs 経由でフラッシュ書き込み（`flash_range_program` / `flash_range_erase`）を行います。

```mermaid
sequenceDiagram
    participant Core0 as Core 0 (VM / RMS)
    participant HW as Flash Memory
    participant Core1 as Core 1 (Audio Synth)

    Note over Core1: multicore_lockout_victim_init()
    Core0->>Core1: vkvm_core1_start() (lockout 受付の準備完了)
    Note over Core0,Core1: 通常稼働 (音声合成 & MIDlet 実行)

    rect rgb(240, 240, 240)
    Note over Core0: RMS 保存要求 (littlefs)
    Core0->>Core1: flash_safe_execute() 発行 (Lockout 割込)
    Note over Core1: SRAM 上でスピン待機 (一時停止)
    Core0->>HW: flash_range_erase / program 実行
    HW-->>Core0: 完了
    Core0->>Core1: Lockout 解除
    Note over Core1: 音声合成処理を再開
    end
```

- **Lockout の仕組み**:
  1. Core 1 の起動エントリで `multicore_lockout_victim_init()` を呼び出し、Lockout 要求を受け付ける状態にします。
  2. `vkvm_core1_start()` は、Core 1 が Lockout 要求を受け付けられる状態になるまで待ってから戻ることで、起動直後のフラッシュ書き込みとの競合期間をなくしています。
  3. `targets/rp2350/src/lfs_flash.c` による書き込み・消去はすべて `flash_safe_execute()` を経由します。SDK のハンドラ（`multicore_lockout_handler`、SRAM 配置）が Core 1 を割り込みで捕獲し、書き込み完了までスピン待機させます。
- **影響**: セクタ消去中は Core 1 が一時停止します。音声 DMA バッファは 2 ブロック（約 23 ms 分）のため、消去に数十 ms 要するフラッシュ素子では瞬間的なアンダーラン（音切れ）が生じる場合があります（後述の実測値を参照）。

### 規則 5: 音声非搭載・アンプ未接続時の耐性

アンプが配線されていない基板や、音声を無効にした構成でもシステムは停止しません。`vkvm_audio_open()` が `-1` を返した場合は音量ゼロのデバイスとして扱い、MMAPI の `Player` は例外を投げずに無音状態で正常に進行します。

### 規則 6: 音切れを数値で記録する

音切れの有無を数値で判定するため、`vkvm_audio_stats()` でアンダーラン（DMA 枯渇）回数を、`vkvm_core1_stats()` でオーバーラン（Core 1 ジョブ遅延）回数を常にカウントします。

## 3. ソフトウェア音源仕様（`synth.c`）

PSG（Programmable Sound Generator）方式の、固定小数点で動作するソフトウェアシンセサイザです。

### 基本仕様

- **音源方式**: 矩形波（パルス幅制御）、三角波、LFSR（線形帰還シフトレジスタ）擬似ノイズ。
- **演算精度**: 固定小数点演算のみ（浮動小数点数は不使用）。Cortex-M33（ARM）と Xtensa LX7（ESP32-S3）の双方でビット完全一致する出力を生成します。
- **サンプリングレート**: 既定 22,050 Hz、16-bit モノラル / ステレオ。
- **メモリ使用量**:
  - コードサイズ: 4,993 バイト（旧実装の `arm-none-eabi`、`-O2 -mthumb` 実測値。ToneControl 対応後の再計測値ではありません）。
  - BSS / DATA: 0 バイト。
  - アリーナサイズ: 共通の静的予約は 15,360 バイト（従来の 11,264 バイトから 4,096 バイト増加）。ToneControl 対応後に `vkvm_synth_arena_size(8)` を実行した値は、64-bit ホストで 14,576 バイト、32-bit ターゲットビルドで 14,448 バイトです（いずれも 8,192 バイトのクリップ固定枠を含む）。
- **演奏時間**: `vkvm_synth_duration_ms()` は `-1`（`Player.TIME_UNKNOWN`）を返します。SMF の総演奏時間を求めるには全トラックの走査が必要で、VM スライス内で上限のない遅延が生じるためです。

### ドラム・打楽器（MIDI チャンネル 10）のエンベロープ設計

MIDI のドラムトラックは note-on と note-off が隙間なく配置されることが多く、持続音として処理するとホワイトノイズが鳴り続ける問題が生じます（実測ゼロクロス率 0.45〜0.50）。そのため、チャンネル 10 は note-off を無視してワンショット減衰を行います。

| 楽器分類 | MIDI ノート番号 | 合成波形 | 減衰時間（ワンショット） | 設計意図 |
|---|---|---|---|---|
| バスドラム（Kick） | 35〜41, 43, 45, 47 | 約 65 Hz 三角波 | 急峻減衰 | 小型スピーカーでのヒスノイズ化を防止 |
| ハイハット | 42, 44, 46 等 | LFSR ノイズ | 70 ms | 歯切れの良い金属打音 |
| シンバル | 49, 51, 57 等 | LFSR ノイズ | 320 ms | 余韻を持たせたクラッシュ |
| スネア・その他 | 38, 40 等 | LFSR ノイズ | 140 ms | 標準的なパーカッション |

この処理により、打楽器パートのゼロクロス率は 0.02〜0.15 になります。

### SMF（Standard MIDI File）および ToneControl 対応表

| 規格 | 対応機能 | 非対応・制限事項 |
|---|---|---|
| SMF（JSR-135） | format 0 / format 1、ランニングステータス、テンポ変更メタイベント、CC7（Volume）、プログラムチェンジ、全音消音（All Notes Off） | format 2 / SMPTE 分解能はパーサ単純化のためエラーとして拒否。ピッチベンド・アフタータッチは未対応。 |
| ToneControl | `VERSION (-2)`、`TEMPO`、`RESOLUTION`、`SET_VOLUME`、音符（ノート＋長さ）、休符、`REPEAT`、`BLOCK_START` / `BLOCK_END` / `PLAY_BLOCK` | クリップ長は 8,192 バイトまで。ブロックは呼び出し位置より前の最後の完全な定義に束縛し、固定長の呼び出しスタックで処理。構文エラー・未定義ブロック・範囲外の値は拒否。 |

ToneControl のテンポ修飾値 `t` は毎分 `4t` 拍、分解能 `r` は全音符を `r` 分割します。音符または休符の長さ `d` に対するフレーム数は `sample_rate × d × 60 / (r × t)` で求め、分数の余りを次のイベントへ持ち越します。ToneControl の再生は単音であり、休符または次の音符へ移るときに直前の ToneControl 音を停止します（`Manager.playTone()` の音は別管理のため停止しません）。

ネイティブ層は `device://tone` のプレイヤーと `audio/x-tone-seq` の入力を ToneControl 対応として通知します。前者は端末ロケータ、後者は入力列の先頭バージョンで判別し、Java 側が `ToneControl` を取得できる制御ビットを返します。

ホスト回帰テストは `make -C tools/synth test` で実行し、ToneControl の構文、PCM の長さ、ブロック束縛、反復、無音制御列、再生状態を検査します。`make -C tools/synth sanitize` は AddressSanitizer と UndefinedBehaviorSanitizer による同じ検査です。これらはホスト上の API・PCM 検査であり、実機の音響出力やスピーカー接続を保証するものではありません。

## 4. 機種別出力 HAL 実装

### RP2350（Raspberry Pi Pico 2 等）

RP2350 には I2S ペリフェラルがないため、PIO でクロックとデータを生成します。

- **PIO 実装（`targets/rp2350/src/i2s.pio`）**: 8 命令のステートマシンで、side-set ピンとして BCLK と LRCLK をペア出力します。
  > [!IMPORTANT]
  > PIO の side-set の制約により、BCLK と LRCLK は隣接する GPIO にこの順で割り当てる必要があります。`rp2350b-mini-a` は 2.54 mm ピッチで配線できる空きピンが偶数 GPIO のみのため、標準ヘッダのままでは I2S DAC を接続できません（偶数位置のパッドへ 1 本はんだ付けすれば接続可能です。詳細は `targets/rp2350/boards/rp2350b-mini-a.h`）。
- **DMA 転送**: 2 本の DMA チャンネルを相互にチェインし、CPU を介さず転送を継続します。
- **バッファ**: 256 フレーム × 2 ブロック（約 23 ms 分）。スロットは既定 32-bit（BCLK = 64 × fs = 1.41 MHz）。
- **Core 1 ジョブ**: プリエンプションなしの協調スケジューリングで、空き DMA ブロックへの波形補充、キー入力のサンプリングとデバウンス、LED の明滅を担当します。

### ESP32-S3

- **出力方式**: ESP-IDF の `driver/i2s_std.h` を使用します。
- **音声タスク**: 専用の FreeRTOS タスクを起動し、`i2s_channel_write()` のブロッキングで出力の間隔を合わせます（現行実装の `targets/esp32s3/main/audio.c` は `xTaskCreate()` を使用しており、特定コアへは固定していません）。
- **DMA メモリの共有**: 240×320 描画時は、内部 DMA SRAM をパネルステージングバッファと分け合います。

### libretro（デスクトップ / ポータブル環境）

Core 1 のない環境では `vkvm_core1_start()` が `-1` を返し、単一スレッドで動作します。フロントエンドの描画ループ（`retro_run()`）の周期で `vkvm_audio_pump()` を呼び、PCM データを同期的に取り出します。

実際の出力先（ALSA、PulseAudio、ファイルへの録音など）はフロントエンドが選びます。
RetroArch では `audio_driver` と `audio_device` の設定で選びます。
`targets/libretro/linux-sbc/run.sh` は RetroArch を起動するだけなので、同じ設定に従います。
検証用フロントエンド `test_frontend_pme` は、環境変数 `VITAKVM_WAV=<パス>` を指定すると、コアが出した音声を WAV ファイルに書き出します。
標本化周波数は make の `AUDIO_RATE`（`44100` または `48000`、既定は `44100`）で選び、コアはこの値をフロントエンドへ報告します。
単体実行ファイル `runMidlet` には Layer 3 の実装が無いため、音は出ません。

### シンセの選択（`VKVM_SYNTH`）

Layer 2 の実装は 2 つあり、libretro コアと Linux 端末向けフロントエンド（`targets/linuxdev`）の make、RP2350 と ESP32-S3 の CMake で選びます。

| `VKVM_SYNTH` | 実装 | 内容 |
|---|---|---|
| `psg`（既定） | `javacall/implementation/jsr135_mmapi/synth.c` | 3 節の PSG 音源 |
| `mss` | `targets/common/synth_mss.c` と micro-smaf-synth | FM 音源（MIT、別リポジトリ） |

```sh
scripts/fetch-micro-smaf-synth.sh      # third_party/micro-smaf-synth に、確認したリビジョンを取得する
make -C targets/libretro frontend VKVM_SYNTH=mss
```

`MSS_DIR` には micro-smaf-synth のチェックアウトを指定します。既定は `third_party/micro-smaf-synth` です（`scripts/fetch-micro-smaf-synth.sh` が取得します。追跡しません）。make は `$(MSS_DIR)/mss.mk` を読み、エンジンのソースをこのコアと一緒にビルドします。
phoneME のスタックは再ビルドしません。`synth_mss.o` が `vkvm_synth.h` の関数をすべて定義し、`libjavacall.a` より先にリンクされるため、`synth.o` はリンクされません。
`mss` は libretro では `platform=unix` だけで選べます。Linux 端末向けフロントエンドでは `make -C targets/linuxdev VKVM_SYNTH=mss` です（同時発音数 16、アリーナ 256 KiB、プロファイルは環境変数 `VKVM_MSS_PROFILE`）。RP2350 は次の節のとおりです。
`mss` では SMAF（`.mmf`、先頭が `MMMD`）も再生できます。MMAPI は `application/vnd.smaf`、`audio/mmf`、`audio/x-smaf` を受け付け、先頭バイトでも判別します。`psg` は SMAF を持たないので、これらのコンテンツタイプを宣言せず、`Manager.createPlayer` は `MediaException` を投げます。
Linux 構成のメディアプールは 256 KiB です（`VKVM_MEDIA_POOL_BYTES`）。PCM を含む `.mmf` は 16 KiB の既定値を超えることがあります。
`samples/audiotest/demo.mmf` を置いてビルドすると、AudioTest が SMAF の再生を確かめます（このファイルは追跡しません）。
`render` を別のコアから呼ぶボードでは、`synth_mss.c` の中のフラグで読み込みと描画を排他します。読み込み（`vkvm_synth_load_*`）はフラグを取り、描画中なら終わるのを待ちます（数 ms）。描画側はフラグが取られていれば待たずに無音のブロックを返すので、音声ストリームは VM 側のコアに止められません。単一コアでは競合しません。開始、停止、巻き戻し、音量の変更は micro-smaf-synth のリングに積まれるので、フラグは要りません。

### 音源データの差し替え（プロファイル）

micro-smaf-synth の音は、エンジンのコードではなく、1 つのプロファイル（先頭が `MSPF` のブロック）にあります。
波形表、エンベロープ、ベロシティとキースケールの曲線、128 個の GM 音色、ドラムのサンプル、いくつかの調整値（変調の深さなど）です。
エンジンに入っている既定のプロファイルは虹雫（Nijishizuku）です。micro-smaf-synth のリポジトリで設計したもので、ほかの機器やデータからは取っていません。
以前の既定の音は、同じリポジトリの `profiles` ディレクトリにある Classic（ファイル名は classic.mspf）です。下の方法で指定すると戻せます。ドラムを含まないプロファイルでは、内蔵のドラム（虹雫）が鳴ります。
別のプロファイルを使うと、コードを変えずに、音色とドラムが入れ替わります。ブロックの形式は、micro-smaf-synth の `include/mss/mss.h`（`mss_profile_parse`）にあります。版 3 と版 4 を読めます（版 4 は、末尾に変調量の倍率と、旧形式（Score Track 5）の音量の設定を持ちます）。

| 対象 | 差し替え方 | 読み込み |
|---|---|---|
| libretro コア（`platform=unix`）、Linux 端末向けフロントエンド（`targets/linuxdev`） | 環境変数 `VKVM_MSS_PROFILE=<ファイル>` | シンセの生成時に 1 度読む。ファイルはプロセスの終わりまで保持する |
| RP2350、ESP32-S3 | ビルドオプション `VKVM_MSS_PROFILE=<ファイル>` | ブロックをファームウェアの読み取り専用データに埋め込む。コピーせず、フラッシュから直接読む |

```sh
VKVM_MSS_PROFILE=/path/to/other.mspf ./test_frontend_pme static <system-dir> app.jar     # ホスト
VKVM_BOARD=pico2 VKVM_AUDIO=ON VKVM_SYNTH=mss VKVM_MSS_PROFILE=/path/to/other.mspf scripts/build-rp2350.sh
```

- ブロックとして読めないとき（ファイルが無い、形式が違う、版が違う）は、エンジンの既定のプロファイルのまま鳴ります。ホストでは理由を標準エラーに出します。マイコンでは、ビルド時に決めたブロックなので、出ません。
- 埋め込むブロックは、既定のプロファイルより大きいと、プログラムの大きさが増えます（ドラムのサンプルを含む別のデータは 250 KiB 程度になります）。RP2350 のビルドは、プログラムの大きさとファイルシステムの開始位置を比べ、収まらなければ失敗します。ESP32-S3 は、パーティション表の `factory` の大きさに入る必要があります。
- ESP32-S3-Nano で、既定と同じ内容の 37 KB のプロファイルを埋め込んだビルドは、`micromidp_esp32s3.bin` が 0x207370 B で、アプリのパーティション（0x240000 B）に 10 % の空きを残して収まります（2026-11-28、ビルドの確認だけ）。ドラムを含む 280 KiB ほどのプロファイルは、約 240 KB 増えるので収まりません。
- 実行中の切り替えと、フラッシュのパーティションから読む方式は、まだありません。ブロックはコピーせずに読むので、読み取れる場所に置く必要があります。
- `tests/test_mss_profile.py` が、差し替えの経路を確かめます。既定のプロファイルと同じ内容のファイルが、既定とサンプル単位で同じ音になること、ファイルが無い・形式が違うときに既定のままであること、内容が違うと音が変わることです。

### RP2350 で `mss` を使う

```sh
VKVM_BOARD=<基板> VKVM_AUDIO=ON VKVM_SYNTH=mss MSS_DIR=/path/to/micro-smaf-synth scripts/build-rp2350.sh
```

phoneME は音声ありのビルド（`VKVM_JSR135=1 scripts/build-phoneme-rp2350.sh`）を使います。オプションは次のとおりです。

| オプション | 既定 | 内容 |
|---|---|---|
| `VKVM_SYNTH` | `psg` | `psg` か `mss` |
| `MSS_DIR` | `third_party/micro-smaf-synth` | micro-smaf-synth のチェックアウト |
| `VKVM_MSS_RAM` | `all` | `all`: エンジンの表と内側のループを SRAM に置く。`data`: 表だけ。`none`: どちらもフラッシュ |
| `VKVM_SYNTH_VOICES` | 16 | FM の同時発音数 |
| `VKVM_SYNTH_ARENA_BYTES` | 65536 | アリーナ。FM の状態（16 ボイスで約 8 KiB）と、読み込んだ曲のイベント（1 イベント 8 B）を入れる |

`mss` は、今のシンクの形式（`VKVM_AUDIO_RATE` のモノラル）でそのまま描画します。48 kHz のステレオにするには、`vkvm_audio.h` の `fill` をステレオにする変更が別に要ります。

以下の測定は、micro-smaf-synth が既定のデータを自作に置き換える前（2026 年 10 月）のものです。新しい既定のデータ（表は式、音色は設計したもの、ドラムはサンプル）では、再測定していません。

`VKVM_MSS_RAM=all` の理由は、micro-smaf-synth の RP2350 での測定（Pico 2、150 MHz、48 kHz ステレオ、16 ボイス、プレイヤーのみ）です。FM の波形表（32 KiB）とエンベロープの表を SRAM に置くだけで、描画の負荷が 4 割下がりました（カノン altrock の最悪チャンクが 119 % から 72 %）。フラッシュ経由だと、XIP キャッシュのミスが効きます。両方のコアが同じキャッシュを使うので、コア 0 の VM とも競合します。

メモリは、次のように増えます（`arm-none-eabi-size`。`pico2` と `pico-plus2` のビルドを同じ phoneME のライブラリにリンクした値）。

| 構成 | フラッシュ（プログラム） | SRAM（`.data` + `.bss`） |
|---|---|---|
| `psg` | 約 1,492 KiB | 約 129 KiB |
| `mss`、`VKVM_MSS_RAM=none`、アリーナ 64 KiB、既定のデータ（2026-11、`pico2`） | 約 1,812 KiB（1,854,936 B） | 約 149 KiB（152,680 B） |
| 同上に、既定と同じ内容の 37 KB のプロファイルを `VKVM_MSS_PROFILE` で埋め込む | 約 1,848 KiB（1,892,160 B） | 約 149 KiB |
| `mss`、`VKVM_MSS_RAM=all`、アリーナ 64 KiB（旧データ、2026-10） | 約 1,794 KiB | 約 219 KiB |

フラッシュの増加の大半は、PCM ドラムです（上の 2026-11 の測定では約 279 KiB、今の既定の虹雫では約 266 KiB。虹雫でのファームウェアの大きさは再測定していません）。
プログラムの上限は、ファイルシステムの開始位置（1,856 KiB）です。ドラムのサンプルを含む 280 KiB ほどのプロファイルを埋め込むと超えるので、`VKVM_FS_OFFSET_KB` でファイルシステムを後ろに動かします。

#### Pico 2（PSRAM なし）

SRAM が全てです。`psg` で音声ありのとき、プールは 240 KB、フレームバッファは 176×220（77 KB）で、残りは約 41 KB です。`mss` はアリーナが 25 KB 大きく、そのままでは入りません。入れるには、画面を小さくして、フレームバッファの分を回します。

| 画面 | フレームバッファ | `psg` との差（`none`、アリーナ 40 KiB） |
|---|---|---|
| 176×220（既定） | 77 KB | +25 KB（足りない） |
| 128×160 | 41 KB | 約 −11 KB（余る） |
| 128×128 | 33 KB | 約 −19 KB（余る） |

```sh
VKVM_BOARD=pico2 VKVM_AUDIO=ON VKVM_SYNTH=mss VKVM_MSS_RAM=none \
  VKVM_SYNTH_ARENA_BYTES=40960 VKVM_SCREEN=128x160 scripts/build-rp2350.sh
```

- `VKVM_MSS_RAM=none` は、波形表をフラッシュから読みます。`data` は 36 KB の SRAM を使うので、128×160 でもプールが 240 KB を割ります。
- コア 1 がフラッシュを読むと、コア 0 の VM と XIP キャッシュ（16 KB、共用）を奪い合います。micro-smaf-synth のプレイヤー（コア 0 は何もしない）の測定では、これが負荷の約 4 割でした。VM の速度への影響は、実機で `psg` とフレームレートを比べて確かめます。
- プログラムは約 1,794 KB になります。`pico2.cmake` は `mss` のとき、ファイルシステムの開始位置を 1,856 KB にします。リンクのあとで、プログラムの大きさをこの値と比べ、超えていればビルドを失敗させます。
- **ファイルシステムの位置が変わります。** `psg` で使っていた基板に `mss` のファームウェアを書くと（逆も同じ）、ファイルシステムは別の位置から読まれ、インストールした JAR と RMS のデータは見えなくなります。切り替える前に、必要なデータを取り出してください。

#### ESP32-S3-Nano（PSRAM あり）

```sh
VKVM_BOARD=esp32s3-nano VKVM_SYNTH=mss MSS_DIR=/path/to/micro-smaf-synth scripts/build-phoneme-esp32s3.sh
```

- **パーティション表が変わります。** アプリのパーティションを 0x240000 B に広げたため、`storage` の開始位置が 0x210000 から 0x250000 に移りました（`psg` のビルドも同じ表を使います）。この変更より前のファームウェアを使っていた基板では、書き込み直すと、インストールした JAR と RMS のデータは見えなくなります。必要なデータは、先に取り出してください。なお、`yd-esp32-23` の既定パーティション表は 0x200000 B のままのため、`VKVM_SYNTH=mss` を使う場合は同様に拡張が必要です。

エンジンは `main/` のコンポーネントとしてビルドされ、専用の音声タスクが描画します。アリーナは 64 KiB の内部 RAM です。表とドラムのサンプルはフラッシュからキャッシュ経由で読みます。micro-smaf-synth のプレイヤーでの実測（48 kHz ステレオ、16 ボイス、コア 1 のみ）は、平均 15〜36 %、最悪のチャンクで 27〜48 % でした。

## 5. phoneME / MMAPI 統合仕様と注意点

`javacall/implementation/jsr135_mmapi/multimedia.c` で実装される JSR-135 ネイティブ層特有の挙動と注意点です。

1. **バッファアドレスの受け渡し（`javacall_media_get_buffer_address`）**: MIDP からバッファが渡されるのではなく、ネイティブ側が用意した内部バッファのアドレスを out 引数に書き込んで返します。MIDP は返されたアドレスに対して `KNI_GetRawArrayRegion` でデータをコピーします。
2. **所有権の維持（`clear_buffer`）**: MIDP は音声データのバッファリング完了直後に `clear_buffer` を呼び出します。これはバッファ返却通知であり再生キャンセルではないため、音源の所有権は破棄しません（破棄は `close` または `destroy` で行います）。
3. **ファイナライザと世代番号（`javacall_media_destroy`）**: `javacall_media_destroy` は Java のファイナライザからのみ呼び出されます（`KNIDirectPlayer.c:551`）。一方 `Player.close()` は `javacall_media_close` までしか到達しません。リソース枯渇を防ぐため `close` でデバイスを解放し、遅延したファイナライザが再利用後の別プレイヤーを誤破棄しないよう、ハンドルに「配列インデックス＋世代番号」をエンコードして検証します。
4. **ループ再生（`setLoopCount(-1)`）**: 繰り返しは合成器が行うので、曲の継ぎ目に間が空きません。MIDP（`HighLevelPlayer.java`）は `start()` の直前に残りの回数を `javacall_media_set_loop_count` で渡します。`END_OF_MEDIA` は 1 周ごとに届き、MIDP はリスナーへの通知のあと `doLoop()` で `javacall_media_continue_loop` を呼んで、次の周がもう鳴っているかを確かめます。リスナーが `stop()` や `setLoopCount()` で続きを変えたときは、この呼び出しが鳴り始めた次の周を止めます。`StopTimeControl` で停止時刻を決めているときは、以前と同じく 1 周ごとに `start()` し直します。
5. **ポーリングの位置（`vkvm_media_poll`）**: Core 0 のメイン VM スライスループ内で毎スライス呼び出します。初期化・インストール画面のループ内にだけ置くと、アプリ実行中にイベントが配送されません。

## 6. メモリ・フラッシュ資源と実測データ

### JSR-135 導入に伴うオーバーヘッド

phoneME 同梱の標準 media サブシステム（`midp/src/media/reference/`）は引数を検査するだけで音を出さないスタブです。音を出すには JSR-135 の組み込みが必要で、コードサイズと RAM 使用量が増加します。

| プラットフォーム | 項目 | JSR-135 なし | JSR-135 あり | 増分 |
|---|---|---|---|---|
| ESP32-S3 | プログラム全体 | 1,630 KB | 1,795 KB | +165 KB |
| RP2350（Pico 2） | テキスト領域（ROM） | 1,365,824 B | 1,524,992 B | +155 KB（+159,168 B） |
| RP2350（Pico 2） | BSS 領域（RAM） | 88,844 B | 114,524 B | +25 KB（+25,680 B） |

> 旧測定に基づく静的 RAM の追加要求量（約 44 KB）: JSR-135 BSS（25 KB）＋ シンセアリーナ（11 KB）＋ DMA バッファ（4 KB）＋ Core 1 スタック（4 KB）。ToneControl 対応後の予約アリーナは 15,360 バイトであり、この旧集計は再計算していません。

### フラッシュ配置境界（`VKVM_FS_OFFSET_KB`）の制約

RP2350 では単一の SPI フラッシュ上にプログラム領域と littlefs 領域を共存させており、境界アドレス（`VKVM_FS_OFFSET_KB`）より下にプログラム全体が収まる必要があります。

- **4 MB 以上の基板（`pico2`, `pico-plus2`, `rp2350b-mini-a`）**: 境界を 1,536 KB に設定しており、JSR-135 込みのバイナリ（約 1,489 KB）が 47 KB の余裕を持って収まります。
- **2 MB フラッシュの基板（`rp2350-usb-a`）**: 境界を 1,536 KB に上げるとファイルシステム領域が 508 KB しか残らず、MIDP 標準スキン（636 KB）が収まらないため音声は非対応です（[FEATURES.md](FEATURES.md)）。

### Pico 2 における実測動作データ

Pico 2 実機（176×220、SPI クロック 62.5 MHz、MAX98357A 接続）で PlanetJump を連続プレイしたときの実測値です。

| 測定項目 | 実測値 | 備考 |
|---|---|---|
| 描画フレームレート | 24.2 fps | 4,007 フレーム / 165.9 秒 |
| パネル描画占有率 | 44% | 静的 RAM の制約により半画面バッファで同期転送 |
| 音声アンダーラン数 | 3 回 / 3,579,648 フレーム | 約 162 秒間。RMS 書き込み（Core 1 Lockout）発生時 |
| Core 1 オーバーラン数 | 9 回 / 170,325,627 パス | `dropped = 0` |
| スタック消費量 | Core 0: 7,500 / 32,768 B<br>Core 1: 840 / 4,096 B | `PICO_USE_STACK_GUARDS`（MSPLIM）有効 |

## 7. ハードウェア接続（MAX98357A I2S DAC）

標準構成では、I2S 入力の D 級モノラルアンプモジュール MAX98357A を使用します。

| MAX98357A ピン | 接続先・処理 | 備考 |
|---|---|---|
| LRC（WS） | マイコンの LRCLK ピン | ワードクロック（RP2350 では `BCLK + 1` の GPIO） |
| BCLK | マイコンの BCLK ピン | ビットクロック |
| DIN | マイコンの DIN / DOUT ピン | シリアルオーディオデータ |
| GAIN | GND に接続（12 dB） | 未接続（9 dB）では小型スピーカーの音量が不足 |
| SD_MODE | プルアップ（左チャンネル） | 多くのモジュールは基板上でプルアップ済み |
| VIN / GND | 3.3V または 5V / GND | 電源 |

音が出ない場合は、ソフトウェアより先にブレッドボードやジャンパ線のピンずれを確認してください。未接続の CMOS 入力ピンも高インピーダンスのためテスタでは中間電位を示すので、電源を切った状態で導通確認を行います。手順は [ESP32-S3-Nano の「音が出ないときは、配線を導通で確かめる」](SETUP-ESP32S3-NANO.md#音が出ないときは配線を導通で確かめる) を参照してください。

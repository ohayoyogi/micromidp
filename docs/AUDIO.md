# 音声サブシステム仕様書

microMIDP における J2ME MMAPI 音声合成、I2S 出力、Core 1 オフロードのアーキテクチャおよびハードウェア設計仕様です。

実機での検証状況は [STATUS.md](STATUS.md)、各ボードの対応可否は [FEATURES.md](FEATURES.md) を参照してください。

---

## 1. 全体アーキテクチャ（3 層分離設計）

microMIDP の音声サブシステムは、J2ME アプリケーションの描画やイベント処理を一切ブロックせずに MIDI およびトーンシーケンスをリアルタイム合成するため、明確に分離された 3 層アーキテクチャを採用しています。

```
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

各層は公開ヘッダのみを介して疎結合に結合されており、結合グルーである `targets/common/audio_synth.c`（`vkvm_audio_synth_start()`）によって初期化されます。

| レイヤ | 主要実装ファイル | 責務と依存関係 | 主な動作コンテキスト |
|---|---|---|---|
| **Layer 1**<br>MMAPI 状態機械 | `javacall/implementation/jsr135_mmapi/multimedia.c` | phoneME との JSR-135 結合。`Player` 状態遷移、イベント通知、バッファリング管理 | Core 0（VM スライスループ） |
| **Layer 2**<br>ソフトウェア音源 | `javacall/implementation/jsr135_mmapi/synth.c`<br>`tools/synth/midi2wav.c` | SMF 解析、トーン列解析、波形合成（PCM 生成）。ホスト・マイコン共通で 100% 移植可能 | Core 1（合成バッファ生成時） |
| **Layer 3**<br>出力 HAL | `targets/rp2350/src/audio.c`<br>`targets/esp32s3/main/audio.c`<br>`targets/libretro/src/audio.c` | I2S クロック出力、DMA ストリーミング転送、Core 1 駆動、排他制御 | Core 1 / DMA コントローラ |

---

## 2. 設計規則とマルチコア排他制御

Core 1 へのオフロードにあたり、デッドロックやメモリ破壊を防ぐため以下の設計規則を厳格に定めています。

### 規則 1: Core 1 から MIDP API を一切呼び出さない

Core 1 から `javanotify_*`、`javacall_*`、`midp_*` などの VM 側 API を呼び出すことは厳禁です。

- **理由**: microMIDP は組み込み環境向けにシングルスレッド構成（`VKVM_NO_THREADS`）でビルドされており、`javacall/implementation/common/events.c` 内の `vkvm_mutex_lock(m)` は `((void)(m), 0)` と定義され何もしません。また、VM ヒープは Mark-Sweep-Compact 方式（`ObjectHeap.hpp`）を採用しており、GC 発生時にオブジェクトのアドレスが移動するため、複数コアからの同時アクセスを前提としていません。
- **対処機構**: Core 1 から Core 0 への状態通知（楽曲終了など）には、ロックフリーの SPSC（Single-Producer Single-Consumer）リングバッファであるメールボックス（`vkvm_mailbox_post()`）を使用します。Core 0 はメインスライスループ内で `vkvm_mailbox_drain()` を呼び出してメッセージを取り出し、安全に `javanotify_*` を実行します。

### 規則 2: Java バイト配列への生ポインタを保持しない

MMAPI 経由で渡される音声データバッファは Java ヒープ上に配置されています。GC が実行されるとメモリ番地が移動するため、ネイティブ側で長期的にポインタを保持してはなりません。`vkvm_synth_load_midi()` はデータを必ずネイティブ管理領域へコピーして処理します。

### 規則 3: 動的 `malloc` の完全排除

ヒープ断片化とメモリ不足によるパニックを防止するため、音声サブシステム内での動的メモリ確保（`malloc`）は一切行いません。必要なワークエリアは呼び出し側から固定長アリーナ（静的バッファ）として渡します。

### 規則 4: RP2350 におけるフラッシュ実行の排他制御（Core 1 Lockout）

Raspberry Pi Pico SDK の仕様（`hardware/flash.h:111`）により、**フラッシュ消去・書き込み処理中に別コアでフラッシュ上のコードを実行すると即座に致命的クラッシュ（fatal）** が発生します。microMIDP では RMS（Record Management System）の保存に littlefs 経由でフラッシュ書き込み（`flash_range_program` / `flash_range_erase`）を行います。

```mermaid
sequenceDiagram
    participant Core0 as Core 0 (VM / RMS)
    participant HW as Flash Memory
    participant Core1 as Core 1 (Audio Synth)

    Note over Core1: multicore_lockout_victim_init()
    Core0->>Core1: vkvm_core1_start() (武装確認完了)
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

- **Lockout 機構**:
  1. Core 1 の起動エントリで `multicore_lockout_victim_init()` を呼び出し、Lockout 要求を受け付ける状態にします。
  2. `vkvm_core1_start()` は、Core 1 が Lockout 武装を完了するまで待機してから Core 0 側に復帰します。これにより、起動直後のフラッシュ書き込みとの競合窓を排除します。
  3. `targets/rp2350/src/lfs_flash.c` による書き込み・消去はすべて `flash_safe_execute()` を経由します。SDK のハンドラ（`multicore_lockout_handler`、SRAM 配置）が Core 1 を割り込みで捕獲し、書き込み完了までスピン待機させます。
- **トレードオフと影響**: セクタ消去中、Core 1 は一時停止します。音声 DMA バッファは 2 ブロック（約 23 ms 分）のため、消去に数十 ms 要するフラッシュ素子では瞬間的なアンダーラン（音切れ）が生じる場合があります（後述の測定値参照）。

### 規則 5: 音声非搭載・アンプ未接続時の耐性

アンプが配線されていない基板や、音声が無効化されている構成であっても、システム全体が停止してはなりません。`vkvm_audio_open()` が `-1` を返した場合は「音量ゼロのデバイス」として透過的に扱い、MMAPI の `Player` は例外を投げずに無音状態で正常に進行します。

### 規則 6: 観測可能なメトリクスの常時計測

音切れの有無を客観的に判定するため、`vkvm_audio_stats()` でアンダーラン（DMA 枯渇）回数を、`vkvm_core1_stats()` でオーバーラン（Core 1 ジョブ遅延）回数を常にカウントします。

---

## 3. ソフトウェア音源仕様（`synth.c`）

軽量かつ確定的な動作を実現する PSG（Programmable Sound Generator）スタイルの減算方式ソフトウェアシンセサイザです。

### 基本仕様

- **音源方式**: 矩形波（パルス幅制御）、三角波、LFSR（線形帰還シフトレジスタ）擬似ノイズ。
- **演算精度**: **完全固定小数点演算**（浮動小数点数不使用）。Cortex-M33（ARM）と Xtensa LX7（ESP32-S3）の双方でビット完全一致する出力を生成します。
- **サンプリングレート**: 既定 22,050 Hz、16-bit モノラル / ステレオ。
- **メモリ使用量**:
  - コードサイズ: **4,993 バイト**（arm-none-eabi, `-O2 -mthumb` 実測）。
  - BSS / DATA: **0 バイト**。
  - アリーナサイズ: **10,136 バイト**（うち 8,192 バイトはクリップ保管用の固定枠 `VKVM_SYNTH_CLIP_BYTES`）。
- **演奏時間取得**: `vkvm_synth_duration_ms()` は常に `-1`（`Player.TIME_UNKNOWN`）を返却します。SMF の総演奏時間算出には全トラックの走査が必要であり、VM スライス上で非有界な遅延を発生させないための設計判断です。

### ドラム・打楽器（MIDI チャンネル 10）のエンベロープ設計

MIDI のドラムトラックは note-on と note-off が隙間なく配置されることが多く、持続音として処理するとホワイトノイズが鳴り続ける問題が生じます（実測ゼロクロス率 0.45〜0.50）。このため、チャンネル 10 は note-off を無視してワンショット減衰を行います。

| 楽器分類 | MIDI ノート番号 | 合成波形 | 減衰時間（ワンショット） | 設計意図 |
|---|---|---|---|---|
| **バスドラム（Kick）** | 35〜41, 43, 45, 47 | 約 65 Hz 三角波 | 急峻減衰 | 小型スピーカーでの「サー」というヒスノイズ化を防止 |
| **ハイハット** | 42, 44, 46 等 | LFSR ノイズ | 70 ms | 歯切れの良い金属打音 |
| **シンバル** | 49, 51, 57 等 | LFSR ノイズ | 320 ms | 余韻を持たせたクラッシュ |
| **スネア・その他** | 38, 40 等 | LFSR ノイズ | 140 ms | 標準的なパーカッション |

※ この対策により、打楽器パート演奏時のゼロクロス率は **0.02〜0.15** に抑制され、明瞭なリズム再生を実現しています。

### SMF（Standard MIDI File）および ToneControl 対応表

| 規格 | 対応機能 | 非対応・拒否理由 |
|---|---|---|
| **SMF (JSR-135)** | format 0, format 1、ランニングステータス、テンポ変更メタイベント、CC7（Volume）、プログラムチェンジ、全音消音（All Notes Off） | **format 2 / SMPTE 分解能**: 実アプリでの使用例がなく、パーサ単純化のためエラーとして拒否。<br>**ピッチベンド / アフタータッチ**: 未対応。 |
| **ToneControl** | VERSION (-2)、TEMPO、RESOLUTION、SET_VOLUME、音符（ノート＋長さ）、休符 | **BLOCK_START / BLOCK_END**: 再帰スタックとメモリを要し、J2ME アプリでの実用例が僅少なため読み飛ばし。 |

---

## 4. 機種別出力 HAL 実装

### RP2350（Raspberry Pi Pico 2 等）

RP2350 にはハードウェア I2S ペリフェラルが存在しないため、プログラマブル I/O（PIO）を用いて高精度なクロックとデータを生成します。

- **PIO 実装 (`targets/rp2350/src/i2s.pio`)**: 8 命令のステートマシン。side-set ピンとして BCLK と LRCLK をペア出力。
  > [!IMPORTANT]
  > PIO の side-set 制約により、**BCLK と LRCLK は隣接する GPIO（順序固定）** でなければなりません。`rp2350b-mini-a` のようにピンヘッダに偶数 GPIO しか露出していない基板では、標準状態で I2S DAC を接続できません（基板裏面の奇数パッドへの直接配線が必要）。
- **DMA 転送**: 2 本の DMA チャンネルをピンポン結合（相互チェイン）。CPU の介入なしに自律ストリーミングを維持。
- **バッファ仕様**: 256 フレーム × 2 ブロック（約 23 ms 分）。スロットは 32-bit（既定、BCLK = 64 × fs = 1.41 MHz）。
- **Core 1 ジョブ**: プリエンプションのないコオペレーティブスケジューリング環境下で、空き DMA ブロックへの波形補充、キー入力のサンプリング・デバウンス、および LED 心拍パルスを一括して担当。

### ESP32-S3

- **出力方式**: ESP-IDF の `driver/i2s_std.h` を使用。
- **Core 1 タスク**: 専用の FreeRTOS タスクを Core 1 に固定（アフィニティ指定）。`i2s_channel_write()` のブロッキング動作を利用して正確な時間ペーシングを実行。
- **DMA 資源競合**: 240x320 解像度描画時、内部 DMA SRAM をパネルステージングバッファと分け合います。

### libretro（デスクトップ / ポータブル環境）

マルチコアの存在しない単一プロセス環境では、`vkvm_core1_start()` が `-1` を返して単一スレッドモードへ退避します。フロントエンドの描画ループ（`retro_run()`）の周期に合わせて `vkvm_audio_pump()` が呼び出され、同期的に PCM データを吸い出します。

---

## 5. phoneME / MMAPI 統合仕様と注意点

`javacall/implementation/jsr135_mmapi/multimedia.c` で実装される JSR-135 ネイティブ層特有の挙動と注意点です。

1. **バッファアドレスの受け渡し (`javacall_media_get_buffer_address`)**:
   MIDP 側からバッファが渡されるのではなく、**ネイティブ側が用意した内部バッファのアドレスを out 引数に書き込んで返す**必要があります。MIDP は返されたアドレスに対して `KNI_GetRawArrayRegion` で直接データをコピーします。
2. **所有権の維持 (`clear_buffer`)**:
   MIDP は音声データのバッファリングが完了した直後に `clear_buffer` を呼び出します。これはバッファの返却通知であり、再生のキャンセルではないため、ここで音源の所有権を破棄してはなりません。破棄は `close` または `destroy` で行います。
3. **ファイナライザと世代番号管理 (`javacall_media_destroy`)**:
   `javacall_media_destroy` は Java のファイナライザからのみ呼び出されます（`KNIDirectPlayer.c:551`）。一方、Java 側の `Player.close()` は `javacall_media_close` までしか到達しません。リソースの枯渇を防ぐため `close` でデバイスを解放し、遅延して実行されたファイナライザが再利用された別プレイヤーを誤破棄しないよう、ハンドルには「配列インデックス＋世代番号」をエンコードして検証します。
4. **ループ再生（`setLoopCount(-1)`）の振る舞い**:
   MIDP の実装（`HighLevelPlayer.java:1790-1831`）は、楽曲終了時に `END_OF_MEDIA` イベントを受信すると、リスナー通知を行った後に Java 側から自律的に `doLoop()` を呼び出します。ネイティブ側で独自にループ再生を行うと二重にトリガーされるため、**ネイティブ層は 1 回演奏終了ごとに必ず停止して `END_OF_MEDIA` を通知する**のが正しい挙動です。
5. **ポーリング配置 (`vkvm_media_poll`)**:
   Core 0 のメイン VM スライスループ内で毎スライス呼び出します。初期化・インストール画面のループ内に配置すると、アプリ実行中にイベントが一切配送されなくなります。

---

## 6. メモリ・フラッシュ資源と実測データ

### JSR-135 導入に伴うオーバーヘッド

phoneME 同梱の標準 media サブシステム（`midp/src/media/reference/`）は、引数を検査するだけで何も鳴らさない完全なスタブです。実際に音声を鳴らすためには JSR-135 の組み込みが不可欠ですが、これに伴いコードサイズと RAM 使用量が増加します。

| プラットフォーム | 項目 | JSR-135 無し | JSR-135 有り | 増分（オーバーヘッド） |
|---|---|---|---|---|
| **ESP32-S3** | プログラム全体 | 1,630 KB | 1,795 KB | **+165 KB** |
| **RP2350 (Pico 2)** | テキスト領域（ROM） | 1,365,824 B | 1,524,992 B | **+155 KB (+159,168 B)** |
| **RP2350 (Pico 2)** | BSS 領域（RAM） | 88,844 B | 114,524 B | **+25 KB (+25,680 B)** |

※ 静的 RAM の追加要求量（約 44 KB）: JSR-135 BSS（25 KB）＋ シンセアリーナ（11 KB）＋ DMA バッファ（4 KB）＋ Core 1 スタック（4 KB）。

### フラッシュ配置境界（`VKVM_FS_OFFSET_KB`）の制約

RP2350 では、単一の SPI フラッシュ上にプログラム領域と littlefs ファイルシステム領域を共存させています。境界アドレス（`VKVM_FS_OFFSET_KB`）より下にプログラム全体が収まる必要があります。

- **4 MB 以上の基板 (`pico2`, `pico-plus2`, `rp2350b-mini-a`)**:
  境界を従来の 1,344 KB から **1,536 KB** へ引き上げることで、JSR-135 組み込み後のバイナリ（約 1,489 KB、余裕 47 KB）を安全に収容可能です。
- **2 MB フラッシュ基板 (`rp2350-usb-a`)**:
  境界を 1,536 KB に引き上げるとファイルシステム領域が 508 KB しか残らず、MIDP 標準スキン（636 KB）すら格納できなくなります。このため、2 MB 機では音声機能をサポートできません（[FEATURES.md](FEATURES.md)）。

### Pico 2 における実測動作データ

Pico 2 実機（解像度 176x220、SPI クロック 62.5 MHz、MAX98357A アンプ接続）で『PlanetJump』を連続プレイした際の実測性能です。

| 測定項目 | 実測値 | 備考 |
|---|---|---|
| **描画フレームレート** | **24.2 fps** | 4,007 フレーム / 165.9 秒 |
| **パネル描画占有率** | **44%** | 静的 RAM 逼迫により半画面バッファ同期転送 |
| **音声アンダーラン数** | **3 回** / 3,579,648 フレーム | 約 162 秒間。RMS 書き込み（Core 1 Lockout）発生時 |
| **Core 1 オーバーラン数** | **9 回** / 170,325,627 パス | dropped = 0 |
| **スタック消費量** | Core 0: 7,500 / 32,768 B<br>Core 1: 840 / 4,096 B | `PICO_USE_STACK_GUARDS`（MSPLIM）有効 |

---

## 7. ハードウェア接続（MAX98357A I2S DAC）

microMIDP の標準構成では、低価格で入手性の高い I2S D 級モノラルアンプモジュール「MAX98357A」を使用します。

### 配線仕様

| MAX98357A ピン | 接続先・処理 | 備考 |
|---|---|---|
| **LRC (WS)** | マイコンの LRCLK ピン | ワードクロック（RP2350 では必ず BCLK + 1） |
| **BCLK** | マイコンの BCLK ピン | ビットクロック |
| **DIN** | マイコンの DIN / DOUT ピン | シリアルオーディオデータ |
| **GAIN** | **GND に接続（12 dB）** | **重要**: 未接続（フローティング、9 dB）では小型スピーカーでの音量が著しく不足します |
| **SD_MODE** | **プルアップ（左チャンネル）** | 通常ブレークアウト基板上でプルアップ済み |
| **VIN / GND** | 3.3V または 5V / GND | 電源 |

> [!TIP]
> **無音時のトラブルシューティング**:
> 音が出ない場合、ソフト側の問題ではなくブレッドボードやジャンパー線のピンずれ（未接続）が原因の大半を占めます。未接続の CMOS 入力ピンも高インピーダンスによりテスターでは中間電位を示すため、電圧測定ではなく電源を切った状態でのテスター「導通チェック」で配線を確認してください。

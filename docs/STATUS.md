# 対応状況

この文書では、環境ごとに確認できた動作範囲を、観測日および対象コミットとともに記録しています。
各項目は記載したサンプル・機能・構成で確認した結果であり、任意の MIDlet やほかの構成で同じように動作することを保証するものではありません。
また、ビルド成功、起動、描画、入力、音声、保存、実機確認はそれぞれ別の結果として扱います。

## 環境ごとの確認範囲

| 環境 | 確認した内容 | 制約・未確認事項 | 手順 |
|---|---|---|---|
| Windows / MSVC x86 | `6cb83865` で Hello のインストール・描画・数字/方向/Enter 入力・正常終了（2026-09-15） | 240×320 / 320×240。F1 / F2 は Hello では判定不能。176×220、マルチタップは対象外 | [Windows](WINDOWS.md) |
| Linux / x86_64 上の i386 | `7d106e43` で PlanetJump のインストール・起動・300 フレーム実行と描画（2026-09-14） | ヘッドレス検証。対話操作は含まない | [Linux](LINUX.md) |
| Linux / ARM64 上の armhf | `6cb83865` で PlanetJump のインストール・起動・300 フレーム実行と描画（2026-09-15） | ヘッドレス検証。入力と実音声は対象外 | [Linux](LINUX.md) |
| Linux 端末向けフロントエンド / KYF31（armhf） | 仮想パネルと PC の fbdev で、インストール・描画・キー入力・開閉による中断と復帰・RMS の保持・ランチャー向けの制御（2026-11-01〜02）。KYF31 の fbdev（Android 由来の 3.10 カーネル、2026-11-03）と mainline カーネル 7.3 の simpledrm（2026-11-04）で、描画・テンキーと開閉の evdev 入力・マネージャからの起動・`--grab`。`4e4e9e15` を KYF31 の phoc（Wayland）上で、待受画面のシェルからの起動・小数倍の拡大表示・文字入力ダイアログ・OS ソフトキーバー・feedbackd 経由の振動（2026-11-21〜27）。単体試験は 292 項目成功（armhf、2026-11-28） | Android の純正カーネル上では動かしていない。text-input-v3 による直接の文字入力は未実装 | [Linux 端末](LINUX-DEVICE.md) |
| デスクトップ RetroArch / armhf | RetroArch 1.14.0 で `heap.jar` のインストール・起動・ヒープ検証（2026-09-08） | armhf 共有コアを使用。他のホスト構成は対象外 | [libretro](../targets/libretro/README.md) |
| PS Vita / RetroArch | `render-test` の表示・キー入力（2026-08-21） | アプリ一覧（AMS）・ベンチマークは未確認 | [libretro](../targets/libretro/README.md) |
| RP2350-USB-A | StarRaid、5 ボタン入力（2026-08-26） | 2 MB フラッシュ構成のため AMS は起動せず | [配線](SETUP-RP2350-USB-A.md) |
| RP2350B-MINI-A | MIDlet・AMS（2026-08-30）、数字キー・テキスト入力（2026-09-01 まで） | PSRAM 付き構成 | [セットアップ](SETUP-RP2350B-MINI-A.md) |
| Pico 2 | PlanetJump の 176×220 表示・操作・音声出力、24.2 fps（2026-09-14）。ILI9225 パネルでの PlanetJump 実行（2026-09-15）。VM を意図的に停止させた状態で LED の明滅が継続（2026-09-16、`hang.jar`） | 音あり AMS は未確認。音あり 176×220 構成では StarRaid に必要なメモリが不足。ILI9225 は 32 MHz・1 フレーム 27.2 ms で確認。上下反転は ILI9225 で確認し、他のコントローラは未確認 | [セットアップ](SETUP-PICO2.md) |
| Pico Plus 2 | ボード定義のみ | 実機動作は未確認 | [ボード定義](../targets/rp2350/boards/README.md) |
| YD-ESP32-23 | StarRaid の実行・描画（2026-08-27） | N16R8・ILI9341 構成で確認 | [ESP32-S3](../targets/esp32s3/README.md) |
| ESP32-S3-Nano | MIDlet・AMS・240×320 表示、PlanetJump の音声、`audiotest`（2026-09-11 まで） | 12 キーパッドは未確認（ピン割り当ては [機能対応表](FEATURES.md) を参照） | [セットアップ](SETUP-ESP32S3-NANO.md) |
| ESP32-S3-Zero | 4 MB / 2 MB quad 構成のビルド | 実機動作は未確認 | [ESP32-S3](../targets/esp32s3/README.md) |

## アプリ・API の対応

| 項目 | 状態 |
|---|---|
| CLDC 1.1 / MIDP 2.0 | phoneME を使用。個々のアプリは必要な API とメモリ条件を確認 |
| KDDI / EZplus（`.kjx`） | コンテナの解析・取り出しのみ（[KJX コンテナ](KJX.md)、自作の検証データによるテスト）。KDDI 独自 API は未実装で、アプリは起動しない（拡張方針は [プロファイル](../profiles/README.md) を参照） |
| DoJa（i アプリ） | 未対応 |
| 音声（`playTone`・トーン列・MIDI） | Pico 2、ESP32-S3-Nano で実音声を確認。libretro は録音による検証あり。RP2350-USB-A と RP2350B-MINI-A の既定構成は非対応。`VKVM_SYNTH=mss` 選択時は FM 音源と SMAF（`.mmf`）にも対応（ビルド構成と確認範囲は [音声仕様](AUDIO.md) を参照。実機での連続検証は未記録） |
| ネットワーク | Linux の HTTP は実装・検証済み。Windows には Winsock 実装があるが、この表の検証記録はない。RP2350、ESP32-S3、PS Vita はスタブ（詳細は下記） |
| 日本語表示 | PS Vita は ScePvf 経由。他機種での Unifont 利用は未検証 |
| フォント | Windows と実機で異なる（[フォント仕様](FONT.md)） |
| 保存・アプリ一覧（AMS） | 機種の容量と入力構成に依存。AMS の確認範囲は上表を参照 |

## ネットワークの対応方針

microMIDP は MIDP 2.0 のサブセットであり、ネットワーク API の対応はターゲットごとに異なります。
Java の API クラスが含まれていても、下層の通信処理が利用できるとは限りません。

| 対象 | 状態 |
|---|---|
| Linux（armhf） | 実装済み・検証済み（下記の確認範囲） |
| Linux（i386） | 実装済み・検証済み（x86_64 ホストで確認。aarch64 ではビルド不可） |
| Windows | 実装あり・未検証（MSVC は Winsock、MinGW は `VKVM_NET` を選択） |
| RP2350、ESP32-S3、PS Vita | スタブ（通信は未対応） |
| HTTPS、OTA、PushRegistry、UDP、サーバー待受 | 対象外 |

### Linux（armhf / i386）で確認した HTTP 試験

`samples/netsuite` を `scripts/nettest-server.py` に対して実行し、armhf と i386 の両方で同じ 12 項目すべてが成功しています。
再実行手順、ABI ごとの環境、合格条件は [samples/nettest/MEASUREMENTS.md](../samples/nettest/MEASUREMENTS.md) にまとめています。

| 項目 | 確認内容 |
|---|---|
| GET / HEAD / POST（3 項目） | 応答コード・本文・`Content-Length` |
| 4xx / 5xx（2 項目） | 404 と 500 がそのまま渡されること |
| chunked | `Content-Length` のない応答 |
| バイナリ本文 | 0〜255 の全バイトが往復すること |
| 要求ヘッダ | `setRequestProperty` がサーバーへ届くこと |
| リダイレクト | 302 を自動で追わず、状態と `Location` を MIDlet に渡すこと（MIDP の仕様） |
| 途中切断 | 転送中に RST されてもハングせず、1000 バイトを受け取り切らずに終了すること（`IOException`、0 ms） |
| 接続拒否 | ハングせずに終了すること（接続拒否、1 ms） |
| 繰り返し | 40 回接続して FD が増えないこと |

### 未対応・未確認の扱い

- **`socket://`（`SocketConnection`）**: 未対応として扱います。下層の TCP 実装はありますが、未署名 suite では MIDP のセキュリティポリシーが生ソケットを拒否します（`SecurityException: Target port denied to untrusted applications`）。
- **スタブのターゲット**: 未対応の接続は即座に例外を返し、無期限待ちにはなりません（確認手順は [MEASUREMENTS.md](../samples/nettest/MEASUREMENTS.md) を参照）。
- **検証の対象範囲**: 検証はローカルのテストサーバーと MIDlet で行い、外部サービスの存続には依存させません。自作アプリや代替サーバーとの通信は想定しますが、既存サービスの復元は対象外です。
- **準拠範囲の扱い**: HTTP 対応のみで完全な MIDP 2.0 準拠とはみなさず、実装と検証がそろった API とターゲットを個別に明記します。

## 共通の制約・補足

- **preverify**: MIDlet の実行には preverify が必要です。[MIDlet 開発環境](MIDLET-DEVELOPMENT.md) ではコンパイルと preverify をまとめて行います。
- **Java クラスと機器依存機能**: クラスライブラリに API が含まれていても、下層の機器依存機能が未実装・スタブの場合は動作しません。
- **音源の仕様**: 音声合成は矩形波・三角波・ノイズによる簡易音源であり、General MIDI の音色は再現しません。Pico 2 では音声の underrun が記録されており、RMS 保存との併用にも注意が必要です。機能の組み合わせとメモリ・ピンの制約は [基板ごとの機能対応表](FEATURES.md) を参照してください。

## 関連資料

- [Windows のビルド構成と検証記録](WINDOWS-REFERENCE.md)
- [メモリ設計と SoC 選定基準](MEMORY.md)
- [数字キーパッドの仕様と設計](KEYPAD.md)

具体的なビルド・実行操作は環境別の利用手順を参照してください。

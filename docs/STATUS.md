# 対応状況

この表は、環境ごとに確認できた範囲を、観測日と対象コミットとともに記録します。
結果は記載したサンプル・機能・構成での確認で、ほかの MIDlet や現在の全構成で同じように動くことを意味しません。
ビルド成功、起動、描画、入力、音声、保存、実機確認は、それぞれ別の結果として扱います。

## 環境ごとの確認範囲

| 環境 | 確認したこと | 制約・未確認事項 | 手順 |
|---|---|---|---|
| Windows / MSVC x86 | `6cb83865` で Hello のインストール・描画・数字/方向/Enter 入力・正常終了（2026-09-15） | 240×320 / 320×240。F1/F2 は Hello では判定不能。176×220、マルチタップは対象外 | [Windows](WINDOWS.md) |
| Linux / x86_64 上の i386 | `7d106e43` で PlanetJump のインストール・起動・300 フレーム実行と描画（2026-09-14） | ヘッドレス検証。対話操作は含まない | [Linux](LINUX.md) |
| Linux / ARM64 上の armhf | `6cb83865` で PlanetJump のインストール・起動・300 フレーム実行と描画（2026-09-15） | ヘッドレス検証。入力と実音声は対象外 | [Linux](LINUX.md) |
| Linux 端末向けフロントエンド / ARM64 上の armhf | `cd0b2bb1` で size.jar・rms.jar を仮想パネル（480×854 XRGB8888）で実行し、インストール・描画（2 倍拡大・余白）・行コマンドのキー入力・evdev 形式の入力の再生（KYF31 用対応表）・開閉による中断と消灯・復帰と描き直し・終話キーによる終了・再起動後の RMS の保持を確認。virtio-gpu の `/dev/fb0`（1280×800 XRGB8888）に描画し、mmap から読み戻した画像を確認（2026-11-01）。`c33a4daf` で audiotest.jar が ALL PASS。WAV 出力と、armhf の alsa-lib 1.2.2 の `file` プラグイン経由の出力に、実時間の速さで信号が書かれることを確認（48000 Hz、2026-11-01）。`404c1447` でランチャー向けの取り決め（`--install-only`、`--list-suites`、失敗時の終了コード 3、`input off/on` 中のキーの不達、`display off/on` 中の描画停止と再開、SIGTERM での終了）を確認（2026-11-01）。`77de0146` で `freeze` の間に描画回数が増えないこと、audiotest の曲の再生中に 2.5 秒止めると所要時間が通常の約 5.6 秒から 8.1 秒に延び、止めた位置から再開することを確認（2026-11-02）。`23683488` を KYF31 実機（TWRP 3.2.3 上、カーネル 3.10.49、Debian 12 armhf の chroot、glibc 2.36）で実行し、fbdev（`mdssfb_80000`、480×854、32bpp RGBX、stride 1920、ダブルバッファの表示ページ）へ `update=none` で描画した画面をパネルで目視（240×320 を 2 倍）、テンキー 26 キー・終話・開閉（`SW_LID`）の evdev 入力が `kyf31.keymap` のとおりに届くこと、planetjump.jar と text.jar のインストールと起動、マネージャからの起動、開閉による中断と復帰、終話（注入）による終了、SIGSEGV での `crash` の通知を確認。単体試験は実機で 178 項目成功（2026-11-03）。同じ構成で `update=pan` でも描けること、`blank=1` の開閉でパネルの電源が切れて戻り（`show_blank_event`）表示開始位置が変わらないこと、rms.jar の記録が端末の再起動 2 回のあとも読めること、starraid・manyballs・size・heap・audiotest（音声デバイス無しで ALL PASS）が動くことを確認。bench.jar（240×320、整数倍 2 倍）は CLR 39.6・RECT 37.9・LINE 34.4・IMG 38.2・TEXT 33.2・CPU 7.2 fps、RSS 7.2 MB（2026-11-03）。`29311d40` を KYF31 の mainline カーネル 7.3（lk2nd から起動、同じ chroot）で実行し、simpledrm の fbdev（480×854、24bpp r8g8b8、stride 1440）への描画、evdev（keypad・pm8941_pwrkey・gpio-keys の開閉）の入力、マネージャからの bench.jar の起動を確認。bench.jar は CLR 37.6・RECT 36.0・LINE 32.5・IMG 36.0・TEXT 31.5・CPU 7.0 fps。`--grab` で 3 デバイスが独占され、注入したキーがコンソール（tty1）に届かないこと（無しでは届く）、`input off` で手放してから通知し `input on` で独占し直すことを確認。単体試験は実機で 180 項目成功（2026-11-04） | ランチャー側の `EVIOCGRAB` は未確認。KYF31 で確認したのは TWRP のカーネル上だけで、Android の純正カーネル上では動かしていない（キーのコードは純正のデバイスツリーと一致）。`FBIOBLANK` で消えた画面と、消灯中にバックライトが消えるかは目で見ていない。ALSA は端末で未確認（TWRP のカーネルにはサウンドカードが無い）で、ホストでもサウンドカードへの出力と耳での確認をしていない。日本語の文字列の表示は未確認 | [Linux 端末](LINUX-DEVICE.md) |
| デスクトップ RetroArch / armhf | RetroArch 1.14.0 で heap.jar のインストール・起動・ヒープ検証（2026-09-08） | armhf 共有コアを使用。他のホスト構成まで確認した意味ではない | [libretro](../targets/libretro/README.md) |
| PS Vita / RetroArch | render-test の表示・キー入力（2026-08-21） | アプリ一覧（AMS）・ベンチマークは未確認 | [libretro](../targets/libretro/README.md) |
| RP2350-USB-A | StarRaid、5 ボタン入力（2026-08-26） | 2MB フラッシュ構成で AMS は起動せず | [配線](SETUP-RP2350-USB-A.md) |
| RP2350B-MINI-A | MIDlet・AMS（2026-08-30）、数字キー・テキスト入力（2026-09-01 まで） | PSRAM 付き構成 | [セットアップ](SETUP-RP2350B-MINI-A.md) |
| Pico 2 | PlanetJump の 176×220 表示・操作・音声出力、24.2 fps（2026-09-14）。ILI9225 パネルでの PlanetJump 実行（2026-09-15）。VM を意図的に停止させた状態で LED の明滅が継続（2026-09-16、`hang.jar`） | 音あり AMS は未確認。音あり 176×220 構成では StarRaid に必要なメモリが不足。ILI9225 は 32MHz・1 フレーム 27.2ms で確認。上下反転は ILI9225 で確認し、他のコントローラは未確認 | [セットアップ](SETUP-PICO2.md) |
| Pico Plus 2 | ボード定義 | 実機動作は未確認 | [ボード定義](../targets/rp2350/boards/README.md) |
| YD-ESP32-23 | StarRaid の実行・描画（2026-08-27） | N16R8・ILI9341 構成で確認 | [ESP32-S3](../targets/esp32s3/README.md) |
| ESP32-S3-Nano | MIDlet・AMS・240×320 表示、PlanetJump の音声、audiotest（2026-09-11 まで） | 数字キーパッドはピンの制約あり。機能対応表を参照 | [セットアップ](SETUP-ESP32S3-NANO.md) |
| ESP32-S3-Zero | 4MB/2MB quad 構成のビルド | 実機動作は未確認 | [ESP32-S3](../targets/esp32s3/README.md) |

## アプリ・API の対応

| 項目 | 状態 |
|---|---|
| CLDC / MIDP 2.0 | phoneME を使用。個々のアプリは必要な API とメモリ条件を確認 |
| KDDI / EZplus（.kjx） | 未対応。調査記録あり |
| DoJa（i-appli） | 未対応 |
| 音声（playTone・トーン列・MIDI） | Pico 2、ESP32-S3-Nano で実音声確認。libretro は録音による検証あり。RP2350-USB-A と RP2350B-MINI-A の既定構成は非対応 |
| ネットワーク | Linux の HTTP は実装済み・armhf と i386 で検証済み。Windows には Winsock 実装がありますが、この表の検証記録はありません。RP2350、ESP32-S3、PS Vita はスタブ。下記「ネットワークの対応方針」 |
| 日本語表示 | Vita は ScePvf 経由。他機種の Unifont 利用は未検証 |
| フォント | Windows と実機で異なる。[フォント仕様](FONT.md) |
| 保存・アプリ一覧 | 機種の容量と入力構成に依存。AMS の確認範囲は上表を参照 |

## ネットワークの対応方針

本プロジェクトは MIDP 2.0 のサブセットです。ネットワーク API の対応はターゲットごとに扱います。
Java の API クラスが含まれていても、その下の通信処理が使えるとは限りません。

Linux の HTTP 通信を実装しています。

| 対象 | 状態 |
|---|---|
| Linux（armhf） | 実装済み・検証済み。下記の確認範囲 |
| Linux（i386） | 実装済み・検証済み（x86_64 ホストで確認。aarch64 ではビルドできない） |
| Windows | 実装あり・未検証。MSVC は Winsock、MinGW は `VKVM_NET` を選択 |
| RP2350、ESP32-S3、PS Vita | スタブ。通信は未対応 |
| HTTPS、OTA、PushRegistry、UDP、サーバー待受 | 対象外 |

### Linux（armhf）で確認したこと

`samples/netsuite` を `scripts/nettest-server.py` に対して実行し、12 項目すべてが成功しました。
再実行手順と合格条件は [samples/nettest/MEASUREMENTS.md](../samples/nettest/MEASUREMENTS.md)。

| 項目 | |
|---|---|
| GET / HEAD / POST | 応答コード・本文・`Content-Length` |
| 4xx / 5xx | 404 と 500 が素通しされること |
| chunked | `Content-Length` の無い応答 |
| バイナリ本文 | 0〜255 の全バイトが往復すること |
| 要求ヘッダ | `setRequestProperty` が実際に届くこと |
| リダイレクト | 302 を自動で追わず、状態と `Location` を MIDlet に渡すこと（MIDP の仕様） |
| 途中切断 | 転送中に RST されてもハングせず、1000 バイトを受け取り切らずに終了すること（IOException、0ms） |
| 接続拒否 | ハングせずに終了すること（接続拒否、1ms） |
| 繰り返し | 40 回接続して FD が増えないこと |

armhf と i386 の両方で、同じ 12 項目が通ります。 内訳と ABI ごとの環境は
[MEASUREMENTS.md](../samples/nettest/MEASUREMENTS.md)。

### 確認していないことの扱い

`socket://`（SocketConnection）は未対応として扱います。
下層の TCP 実装はありますが、未署名 suite では MIDP のポリシーが生ソケットを拒否します（`SecurityException: Target port denied to untrusted applications`）。

スタブのターゲットでは、未対応の接続はすぐに例外になります（無期限待ちにはなりません）。
実測の手順と合格条件は [MEASUREMENTS.md](../samples/nettest/MEASUREMENTS.md) にまとめています。

外部サービスの稼働状況はアプリごとに異なります。
検証はローカルのテストサーバーと MIDlet で行い、外部サービスの存続に依存させません。
自作アプリや代替サーバーとの通信も用途に含めますが、既存サービスの復元は対象外です。

HTTP 対応だけで完全な MIDP 2.0 準拠を宣言せず、実装後も検証した API とターゲットを明記します。
配布構成とネットワーク対応の範囲は、実装と検証がそろった構成ごとに判断します。

MIDlet には preverify が必要です。[開発環境](MIDLET-DEVELOPMENT.md) は
コンパイルと preverify をまとめて行います。
Java クラスが含まれていることだけで、その下の機器依存機能まで使えるとは限りません。

音源は矩形波・三角波・ノイズを使い、General MIDI の音色は再現しません。Pico 2 では音声の underrun が記録されており、RMS 保存との併用にも注意が必要です。機能の組み合わせとメモリ・ピンの制約は [FEATURES.md](FEATURES.md) を参照してください。

## 検証条件・測定データ

- [Windows のビルド構成と検証記録](WINDOWS-REFERENCE.md)
- [メモリ条件](MEMORY.md)、[入力仕様](KEYPAD.md)

具体的な操作は環境別の利用手順を参照してください。

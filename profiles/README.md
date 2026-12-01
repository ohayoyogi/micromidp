# プロファイル

このディレクトリは空です。現在動作しているプロファイルは MIDP 2.0 のみであり、MIDP 2.0 は phoneME 本体に含まれています。
MIDP 以外の Java API プロファイルを追加する際の配置先として用意しています。

## 機種とプロファイルを別軸に分ける理由

CLDC VM と `javacall/`（移植層）はプロファイルによらず共有します。DoJa や KDDI 系のアプリであっても、VM と移植層は共通で、異なるのはその上に載る Java クラスライブラリのみです。

```text
アプリ (.jar)
─────────────────────
プロファイル          MIDP / KDDI / DoJa   ← ここが分岐する
─────────────────────
CLDC VM + javacall     共有
─────────────────────
機種                  RP2350 / Vita / ESP32-S3 / ...
```

機種の追加は主に移植層の設定作業ですが、プロファイルの追加は Java クラスライブラリの実装作業になります。

## 追加時の入口

| ディレクトリ | 内容 |
|---|---|
| `kddi/` | `com.kddi.*`（EZplus 系のクラスライブラリ） |
| `doja/` | `com.nttdocomo.*`（i アプリのクラスライブラリ） |

作業を始める前に [STATUS.md](../docs/STATUS.md) と [PORTING.md](../docs/PORTING.md) を確認してください。対応対象に含める場合は、クラスライブラリ・ビルド設定・アプリ入口・対象ごとの検証を揃え、未対応の API は対応済みとして公開しません。

## `kddi/` のビルド

`jsr135/` と同じ形の追加モジュールで、既定では無効です。
有効にするには、MIDP のビルドに `USE_KDDIP=true KDDIP_DIR=<profiles/kddi のパス>` を渡します（`USE_KDDIP=true` のときは `USE_JAPANESE_CONV=true` も自動的に有効になります）。

| 項目 | 内容 |
|---|---|
| プロファイル識別 | 有効時、`microedition.profiles` に `KDDIP-3.0` が加わる。インストーラは必要なプロファイルの版が、列挙された版以下であれば受け入れるので、`KDDIP-1.0`、`2.0`、`2.5` の JAD も通る |
| 無効時 | `microedition.profiles` は `MIDP-2.1 MIDP-2.0 MIDP-1.0` のまま |
| クラスライブラリ | `com.kddi.system` の `PhoneSystem`、`PhoneState`、`DeviceController` と関連する例外・リスナのみ。これ以外の `com.kddi.*` と `com.jblend.*` は未実装 |
| 端末機能 | LED、バイブ、バックライト制御、電池残量、電波強度は持たない。制御は無視し、状態は `NO_SUPPORT` を返す |
| 未対応 | `PhoneSystem.getKeyState` は常に 0 を返す（キー入力へ接続していない）。`getID()` は仮の `0000` |

プロファイルの列挙は `midp/src/configuration/configuration_xml/share/profiles_midp.xml` と `profiles_kddip.xml` にあり、`lib.gmk` が `USE_KDDIP` で選びます。

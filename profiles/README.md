# プロファイル

phoneME の MIDP に追加するプロファイルを置きます。
`kddi/` は旧 EZplus アプリが使う KDDIP の一部を実装しています。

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
Linux では `USE_KDDIP=true scripts/build-phoneme-linux.sh` で有効にします。[KJX の取り込みと実行](../docs/KJX.md)

| 項目 | 内容 |
|---|---|
| プロファイル識別 | 有効時、`microedition.profiles` に `KDDIP-3.0` が加わる。インストーラは必要なプロファイルの版が、列挙された版以下であれば受け入れるので、`KDDIP-1.0`、`2.0`、`2.5` の JAD も通る |
| 無効時 | `microedition.profiles` は `MIDP-2.1 MIDP-2.0 MIDP-1.0` のまま |
| クラスライブラリ | `com.kddi.system` の `PhoneSystem`、`PhoneState`、`DeviceController` と関連する例外・リスナ。`com.jblend.graphics.m3d`（3D、下記）と `com.jblend.graphics.util.Calc` |
| メディア API | `MediaPlayerBox` と `MediaResource` による SMAF のバックグラウンド再生。繰り返し回数の指定、停止、破棄に対応 |
| 端末機能 | LED、バイブ、バックライト制御、電池残量、電波強度は持たない。制御は無視し、状態は `NO_SUPPORT` を返す |
| キーの状態 | `PhoneSystem.getKeyState` は、ターゲットのキー入力（`vkvm_send_key`）で押されていて、まだ離されていないキーをビットで返す。斜め方向は持たない |
| 未対応 | `getID()` は仮の `0000`。メディアの前景再生、イベント通知、SMAF 以外の KDDI 音声形式は未実装 |

プロファイルの列挙は `midp/src/configuration/configuration_xml/share/profiles_midp.xml` と `profiles_kddip.xml` にあり、`lib.gmk` が `USE_KDDIP` で選びます。

### `com.jblend.graphics.m3d`（3D）

EZplus Phase 3 の 3D API です。
中のエンジンは HI 社の MascotCapsule V3 で、データ（MBAC / MTRA / 8 bit BMP）の読み込みと描画は、ほかの 3D API と共通の `javacall/implementation/soft3d/` を使います（[3D 描画の共通層](../docs/SOFT3D.md)）。
そう判断した根拠は [3D 描画の共通層](../docs/SOFT3D.md#mascot-capsule-の形式と判断した根拠) にあります。

公開クラスのシグネチャと定数は、Phase 3 のクラスライブラリと一致します（`javap` で照合）。
`javax.microedition.lcdui.Graphics` は、KDDIP を有効にしたビルドでだけ `Graphics3D` を実装します（`Graphics.jpp` の `ENABLE_KDDIP`）。
描画は `Graphics` の描画先（画面か `Image`）に直接行います。

ターゲットが Linux のビルドでは、ディスプレイ方式にかかわらず、描画先ごとの深度
バッファを Java ヒープに保持します。ヒープの設定値は変更しません。240×320 の
16 bit 深度では、開いている描画先それぞれで 150 KiB の配列が必要です。同サイズの
使用済み配列を 1 枚再利用するために保持することがあります。実際のアプリや色バッファの
消費とは別で、空きが不足すれば `OutOfMemoryError` になります。
Linux 以外のビルド（Windows、RP2350、ESP32-S3 など）では従来のネイティブ深度バッファと
既存のヒープ設定を使います。深度パスを閉じずに描画先を切り替える従来の制限は残ります。

| 項目 | 状態 |
|---|---|
| `Figure`、`ActionTable`、`Texture` | 描画する。パターン、アクション（フレームは 16.16 固定小数点）、合成方法、透過色、ライティング |
| `PrimitiveArray`、`Primitive[]` | 描画する。点・線は 1 画素の大きさ、三角形・四角形、面ごと・頂点ごとの色、テクスチャ座標、法線 |
| `Camera` | 平行投影（倍率、幅と高さ）、透視投影（視野角、幅と高さ） |
| `Lights`、`RenderContext3D` | 環境光と平行光 1 つ、画面中心、クリップ領域、ライティングと半透明の有効化 |
| `PointSprite`、`PointSpriteArray`、`CommandList` | 値は保持するが、描画しない |
| トゥーンシェーディング、スフィアマップ | 設定は保持するが、描画に反映しない |

`Figure` では既定で MBAC の材質指定を使います。`setLighting`・`setBlendMode` を明示的に呼ぶと、
その Figure の材質指定を上書きします。`RenderContext3D` のライティング・半透明が無効なら
それぞれの効果はかかりません。法線のない Figure にはライティングがかかりません。

Javadoc で決めきれず、推定で決めた点は次のとおりです。

- `AffineTrans3D` の `rotate`、`scale`、`translate` は、`multiply(t)` と同じく右から掛ける
- 視野角は描画先の横幅に対する角度。`setPerspectiveWH` の幅と高さはモデル座標の単位
- `Lights.setDirectionLight` の向きは光が進む向きで、ワールド座標
- `drawFigure` などは `update` の値にかかわらずその場で描く。`update` と `flush()` は、深度バッファを初期化する区切りだけを決める。エンジンは `flush()` でまとめて描くので、遅延描画と `flush()` の間に描いた 2D は、エンジンでは 3D の下、ここでは 3D の上に来る

実際の Phase 3 のアプリ 1 本（3D アクションゲーム）を Linux（armhf）の検証用フロントエンドで動かし、タイトル、メニュー、3D の本編（モデル、アクション、点の粒子）が描かれることを確かめました。
そのアプリは `com.kddi.media` と `com.jblend.net.HttpUrlEncoder` も使うので、確認では手元に無音のスタブを置きました（リポジトリには含めない）。

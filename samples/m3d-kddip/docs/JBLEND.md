# KDDIP / JBlend サンプルの対応範囲

## このサンプルが使用する本体API

| 用途 | com.jblend.graphics.m3d |
|---|---|
| 描画先（LCDUI Graphicsのキャスト） | `Graphics3D.setRenderContext(RenderContext3D)`、`drawFigure(Figure, boolean)`、`drawPrimitive(PrimitiveArray, boolean)`、`flush()` |
| ビューアのモデルと姿勢 | `Figure(byte[])`、`setActionTable(ActionTable)`、`setActionIndex(int)`、`setActionFrame(int)`、`setLighting(false)`（`ObjectBase`から継承） |
| ビューアの時刻と動作 | `ActionTable(byte[])`、`getNumActions()`、`getNumFrames(int)`。取得するフレーム総数は整数、姿勢を渡すときは16.16固定小数点 |
| カメラ | `Camera(PERSPECTIVE_PROJECTION)`、`setPerspectiveWH(int,int,int,int)`、`setViewTransform(AffineTrans3D)`、`AffineTrans3D()`、`set(int×12)`。変換の回転成分Q12、移動はモデル単位 |
| 投影とクリップ | `RenderContext3D()`、`setCamera(Camera)`、`setClipRect(int,int,int,int)`、`setScreenCenter(int,int)` |
| レースの図形 | `PrimitiveArray(Primitive.TYPE_TRIANGLE, 128, Primitive.COLOR_PER_FACE)`、`getVertexArray()`、`getColorArray()`。不使用スロットはZ=0で近クリップ面から除外。falseのバッチ間でネイティブ深度を維持し、HUD前にflush |

Wrenは6ボーン・379頂点・502三角形のMBAC v5（パック頂点・色パレット・色付三角形のみ、
パターン0＋空テクスチャ枠1つ）とMTRA v5（移動・方向・ロール、トラック形式4/6、
48/64/40フレームの3動作）。色面だけなのでテクスチャファイルはありません。
空のテクスチャ枠は本体のネイティブローダが1以上の枠数を要求するためです。
当初の枠数0の資産はアプリ内Javaローダでは動きましたが、本体ローダでは拒否されます。

Violet Pass は色付き三角形だけを本体のプリミティブ描画へ送り、Zバッファ・描画は
実行環境が担当します。独自のラスタライザ、ベンダーSDK、上流KDDI実装はJAR内にありません。
回転・コース座標・相手車・タイマー・UIのみサンプル側です。

## 対応を保証しないもの

この表は**サンプルが使用する範囲**であり、本体API全体の対応表ではありません。
それ以外の仕様は上流 `profiles/README.md` と `docs/SOFT3D.md` を参照してください。
本体の現行コードでポイントスプライト／コマンドリストは描画しません。
エフェクト、ライト、テクスチャ、透明度、歴史的な遅延描画順、
実機での丸め精度、無改変の市販ゲーム互換性は、ここで実装・検証した範囲外です。
M3G（JSR-184）・標準MascotCapsule V3のJava互換APIも今回のKDDIPアプリには含みません。

## 検証の境界

- 現行mainの実JBlend Java APIクラスに対し、Java 1.3構文/CLDC 1.1でコンパイル。
  サンプル8クラスと素材だけを格納し、preverify済みの45.3クラスを生成。
  `javap`で `drawFigure` / `drawPrimitive` 呼び出しあり、`drawRGB` なしを確認。
  検証用JARは本体と同じソースから、そのCLDC/MIDPクラスとJDK 8・
  リポジトリのpreverifyを使った。ツール／APIはJARに同梱していない。
- 実クラシックmicroMIDP（CIのARM Linux版）の負の対照では、
  KDDIPクラス無効のためKDDIP-3.0アプリを拒否。元のJava描画版の動画とは別。
- 現行mainの `tools/soft3d/m3dview` で、同じ修正版Wrenの姿勢9点を独立に描画。
  これは本体ソースのC描画・ローダ試験であり、Java/KNI/VMは通らない。
- レースのホスト・テストでは実JBlend Javaの配列を捕捉し、
  同じ三角形バッチを現行mainの実C soft3dに渡した。
  [再現手順](../tests/NATIVE-REPLAY.md)。これもKDDIP有効VMへの結合実行ではない。
- **実ランタイム合格:** Ubuntu 24.04 (x86_64)上でi386向けのKDDIP有効本体を
  ビルド。simの240×320でJBlend版JARをインストール・起動し、押下・解放から
  HOVER停止、BANKへの変更、回転、レース切替、発進、操舵、ブースト、ブレーキを確認。
  30イベント・620フレーム（271種類）、20.67秒。録画はsim画面。
- **ネイティブWayland合格:** 同じ本体・JARのWAYLAND=1フロントエンドを独立Weston 13
  ヘッドレス＋Pixmanに接続。xdg_surfaceのconfigure、322バッファ送信、323 commit、
  両場面の9枚の実画面（1024×640）と正常終了を確認。X11不使用。
  物理モニターや実キーボードではなく、linuxdevのコマンドキー入力での確認。

本体からの引用コードは配布に含めていません。
オプトインのビルドパッチには上流スクリプトの変更コンテキストが含まれます。
それらのファイルは上流ライセンスを維持し、MITは新規サンプルのみに適用します。

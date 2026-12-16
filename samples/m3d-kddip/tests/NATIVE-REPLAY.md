# Violet Pass のホストCリプレイ

この試験では、サンプルのMIDlet版と同じJavaコードで `PrimitiveArray` のデータを生成し、
JBlendのAPI境界で記録します。その座標・面色・カメラ・投影面・クリップをリプレイ実行時に
microMIDP本体の `soft3d.c` へ渡し、RGB565でレンダリングします。
別のJava製3D描画器に差し替える試験ではありません。
LCDUIの2Dコールはホスト側で再現します。
**KNIの呼び出し、phoneME VM、Wayland、および実際のデバイスからの録画はこの試験の対象外です。**

JDK・C99コンパイラとKDDIPを含むmicroMIDPソースを用意し、
サンプルディレクトリから実行します。

```sh
KDDI_CLASSES=/path/to/micromidp/profiles/kddi/src/cldc_application/classes \
SOFT3D_DIR=/path/to/micromidp/javacall/implementation/soft3d \
sh tests/native-race-replay.sh /tmp/violet-pass-c-replay
```

章立ては `title.ppm`（タイトル）、`grid.ppm`（ライバルとコース）、
`boost.ppm`（走行中）です。出力先には同じ画面の描画トレースも残します。
テストは描画サンプル数と、使用していない三角形が描かれないことを確認します。

検証時点は `main` の `73a3a4c7`。C描画器 `soft3d.c` のSHA-256は
`ea5e12e9d87483c34cf05574d3083d62dc1dcfa4ef7047c06200fe6327a42bd4`。
ヘッダ `vkvm_soft3d.h` は
`586766af1ee0278eb0f1b0beb834df11ca29a870bf8fbf38f56d7452070aeecb`。
本体コードはサンプルのJARに含めず、このテストでは別途指定した本体ソースを使います。

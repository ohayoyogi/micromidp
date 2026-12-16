# microMIDP KDDIP M3D サンプル

**こちらは本体の `com.jblend.graphics.m3d` を直接使う版です。**
元のWren / Violet Passデモと操作は同じですが、MIDlet内のソフトウェア3Dエンジンはありません。
`USE_KDDIP=true` のmicroMIDPが必要です。標準版ではインストールできません。

## 描画の流れ

```text
MIDlet: Wren (MBAC/MTRA)      or   Violet Pass (camera-space triangles)
        com.jblend.graphics.m3d.Graphics3D.drawFigure / drawPrimitive
        LCDUI Graphics → Graphics3DBridge → Renderer → KNI kddip_m3d.c
        micro3d (モデル・骨アニメーション) → soft3d (投影・三角形・深度)
        microMIDP LCDUIの描画先 → linuxdev sim / Wayland など
```

Wrenは図形ファイルをMIDletのクラスローダで読み、本体の `Figure(byte[])` と
`ActionTable(byte[])` に渡します。Violet Passは道路・車・看板の頂点を計算し、
本体の `PrimitiveArray` を使って送信します。背景とHUDは従来のLCDUIの2D描画です。
`Graphics.drawRGB` を経由したアプリ側3Dラスタライズではありません。

現行 `main`（`73a3a4c7e5b2ab986745c1c10ce94f52a1faf6a3`）に、
本体側のJBlend実装は[PR #134](https://github.com/ohayoyogi/micromidp/pull/134)で取り込まれています。
今回のパッチは既存実装を複製せず、KDDIPのときだけこのサンプルを登録します。
他のプロファイルや標準ビルドは変更しません。

| キー | Wren | Violet Pass |
|---|---|---|
| 4 / 6 または左右 | 回転 | 操舵 |
| 2 / 8 または上下 | 拡大・縮小 | アクセル・ブレーキ |
| 5 / FIRE | 動作切替 | 開始・ブースト・再走 |
| * | 一時停止・再開 | 一時停止・再開 |
| # | レースへ | ビューアへ |
| 0 | リセット | リセット |

## ビルドと実機確認

リポジトリルートから実行します。新規ビルド先を使うのは、古いLCDUIネイティブオブジェクトと
KDDIP有効のROM構成を混ぜないためです。x86_64 Linuxでは既存のi386ビルド用の
GCC/G++ multilib、JDK 8、GNU Make、GNU awk、Python 3が必要です。
初回のphoneMEビルドではMAKEFLAGSに-jを入れず逐次実行してください。

```sh
export JDK8=/path/to/jdk8
export USE_KDDIP=true
export LINUX_BUILD_ROOT="$PWD/build/linux-kddip"
export LINUXDEV_BUILD_ROOT="$PWD/build/linuxdev-kddip"
./scripts/build-phoneme-linux.sh
./scripts/build-content.sh
make -C targets/linuxdev WAYLAND=0 runtime
python3 samples/m3d-kddip/tests/native-smoke.py \
  "$LINUXDEV_BUILD_ROOT/i386/runtime/micromidp-linuxdev" \
  "$PWD/out/m3d-kddip.jar" "$PWD/build/m3d-kddip-capture"
```

上のやり方では指定した新規出力ディレクトリに、その場で送る押下・解放の台本、
実ランタイムのログ、9枚の240×320 LCDフレームが保存されます。
解像度・停止中の一致・モーション・回転・レース切替・発進後のフレーム変化を比較します。
画面上の表示内容やブースト・ブレーキは出力PPMでも確認してください。
ARMでビルドした場合、バイナリパスの `i386` は `armhf` に置き換えます。

Waylandは、同じ設定を使い別の新規適合ビルド先に対して
`make -C targets/linuxdev WAYLAND=1 runtime` で明示的に有効化してください。
対象ABIのwayland-client開発ファイル、ホストのwayland-scanner、
xdg-shellのXMLが必要です。起動時はランタイムのlib/appdbを明示するか、ランタイムディレクトリから起動します。
たとえば `micromidp-linuxdev --display wayland --lib /path/to/runtime/lib --appdb /path/to/runtime/appdb /path/to/out/m3d-kddip.jar`。
この描画経路はSDLやJava SEへのフォールバックではありません。

## どこまで対応しているか

詳細は [JBlendの使用範囲と検証結果](./docs/JBLEND.md)。
既存JSR-184（`javax.microedition.m3g`）やMascotCapsule V3（`com.mascotcapsule.micro3d.v3`）
とは異なるJava APIです。今回再利用したのは、そこでも使われる歴史的なバイナリ形式の
うち互換性を確認したMBAC/MTRAと、元からある自作モデル・モーションです。

このサンプル、モデル、モーション、ソース生成コード、独自テストは[MIT](LICENSE)です。
microMIDP本体とそのJBlend実装は上流プロジェクトのライセンス（GPL-2.0系）に従い、
サンプルJAR・この配布ZIPには本体や第三者のライブラリを同梱していません。
`./tools/wren.py` が素材の元データです。 `python3 make-wren.py` で、
未コミットの生成物 `wren.mbac` と `wren.mtra` が作られます。

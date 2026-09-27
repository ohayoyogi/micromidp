# Raspberry Pi 2 / Pi 4 で使う

Raspberry Pi 2とPi 4では、同じ32-bit ARMv7 hard-float版libretroコアを使います。
Pi固有の描画コードは持たず、映像・USBキーボード／ゲームパッド・音声をRetroArchへ渡します。

## 対象と確認範囲

| 構成 | 状態 |
|---|---|
| Pi 4＋32-bit Raspberry Pi OS（trixie または bookworm、glibc 2.36 以上）＋32-bit RetroArch | 基準構成。共通コアのビルド、dlopen、描画、入力コールバック、音声生成、保存先の再利用をARM環境で確認。Pi 4実機のHDMI／USB／実出音は未確認 |
| Pi 2＋32-bit Raspberry Pi OS＋32-bit RetroArch | Pi 4と同じARMv7成果物を使用。Pi 2実機の性能、HDMI／USB／実出音は未確認 |
| 64-bit Raspberry Pi OS | 32-bit RetroArchとarmhf依存ライブラリを別途用意した場合のみ候補。初回の基準構成ではない |
| 初代Pi／初代Zero | ARMv6なので対象外。このパッケージは起動しない |

「共通コアが動くこと」と「特定のボードで表示・操作・出音まで確認済みであること」は別です。
実機確認を行った場合は、型番／Revision／RAM、OS、カーネル、RetroArch版、映像・音声
ドライバ、使用したMIDletを記録してください。

## 配布物を使う

現在、公開済みの Release はありません。利用するには下の「ソースから配布物を作る」でパッケージを生成します。
公開後は次の手順で配布物を利用できます。

実行だけならJDK、コンパイラ、ソースツリーは不要です。必要なのは次のものです。

- 32-bit ARMユーザーランド（glibc 2.36 以上。32-bit Raspberry Pi OS なら trixie（現行）か bookworm（Legacy）。bullseye 以前は対象外）
- 32-bit ARM版RetroArch
- `micromidp-<version>-linux-sbc.tar.gz`（公開済み Release に添付される場合）

OSとRetroArchのABIを先に確認します。`uname -m`だけではユーザーランドABIを判定できません。

```sh
dpkg --print-architecture
file "$(command -v retroarch)"
```

期待値はそれぞれ `armhf` と `ELF 32-bit ... ARM` です。`aarch64`のRetroArchは32-bitコアを
ロードできません。

展開して、同梱ランチャーからサンプルを起動します。

```sh
tar xf micromidp-<version>-linux-sbc.tar.gz
cd micromidp-<version>-linux-sbc
./run.sh samples/planetjump.jar
```

ランチャーはパッケージ内のコア・systemデータをRetroArchへ指定し、保存を`save/`へ置きます。
別の保存場所は`MICROMIDP_SAVE_DIR=/path/to/save`で指定できます。JARを省略するとアプリ管理画面を
起動します。

通常のRetroArchへ組み込む場合は、次をRetroArchの設定画面に表示された各Directoryへコピーします。

| 配布物 | RetroArchのDirectory |
|---|---|
| `cores/micromidp_libretro.so` | Core |
| `info/micromidp_libretro.info` | Core Info |
| `system/micromidp/` | Systemの下 |

入力割当は、方向キー、B＝決定、Y/X＝左右ソフトキー、A/L/R＝ゲーム用数字キーです。
STARTとSELECTはRetroArch自身のメニュー操作と衝突しないよう未割当です。

## ソースから配布物を作る

JDK 8とC/C++ツールチェーンが必要です。32-bit Pi本体ではネイティブ`gcc`／`g++`、ARM64
Linuxでは`arm-linux-gnueabihf-gcc`／`g++`とarmhfローダーを使います。生成器をビルド中に
実行するため、任意の別CPUからのクロスビルドには対応しません。

```sh
JDK8=/path/to/jdk8 scripts/package-release.sh linux-sbc
```

ビルドは Docker の Debian 12（glibc 2.36）の中で行います。それより新しい環境でリンクしたコアは、
古い Raspberry Pi OS で読み込めないためです。

ほかの配布物と同じく、指定したコミットの worktree から全体をビルドします（[配布パッケージの作り方](RELEASE.md)）。

1. 全phoneMEスタックを`-fPIC`付きarmhfとしてビルド
2. RetroArchが`dlopen`する共有コアと動的検証フロントエンドをビルド
3. PlanetJump・StarRaid・ManyBalls、診断用MIDlet（Text・Size・RMS・AudioTest）、Benchをビルド
4. コアが ELF32 / ARM / 共有オブジェクト / ARMv7 / hard-float であることを検査
5. コアと検証フロントエンドが要求するglibcの版が2.36以下であることを確認
6. 同梱したコアを別の場所に置いた配布物からdlopenし、PlanetJump自身が最初のフレームを描く
   ことを確認（systemデータが無い配布物と壊れたjarでは失敗することも、毎回確かめる）
7. `out/release/micromidp-<version>-linux-sbc.tar.gz`とSHA-256を生成

## 実機受入れ確認

Pi 4とPi 2を別々に確認します。片方の結果をもう片方の結果として扱いません。

- `size.jar`で1pxの外枠、RGB、64px正方形と円、画面サイズを確認
- `text.jar`とPlanetJumpを使い、USBキーボードとゲームパッドで方向、決定、
  左右ソフトキーを確認
- `audiotest.jar`とPlanetJumpでスピーカーからの出音を確認
- `rms.jar`でWriteを押して表示されたトークンを控え、終了して再起動し、同じトークンが
  前回の値として表示されることを確認する。OSを再起動したあとも確認する
- `bench.jar`の結果を記録し、PlanetJumpを10分操作して起動時間、速度感、メモリ、
  音切れ、クラッシュを記録
- 複数回の起動・終了で保存領域の衝突や破損がないことを確認

セーブステートと`retro_reset`は未対応です。J2MEのRMSによる通常のゲーム保存は別機能で、
RetroArchのsave directory以下に保持されます。

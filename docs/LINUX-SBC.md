# Raspberry Pi 2 / Pi 4 で使う

Raspberry Pi 2 と Pi 4 では、同じ 32-bit ARMv7 hard-float 版 libretro コアを使います。
Pi 固有の描画コードは持たず、映像・USB キーボード／ゲームパッド・音声を RetroArch へ渡します。

## 対象と確認範囲

| 構成 | 状態 |
|---|---|
| Pi 4＋32-bit Raspberry Pi OS（trixie または bookworm、glibc 2.36 以上）＋32-bit RetroArch | 基準構成。共通コアのビルド、dlopen、描画、入力コールバック、音声生成、保存先の再利用を ARM 環境で確認。Pi 4 実機の HDMI／USB／実出音は未確認 |
| Pi 2＋32-bit Raspberry Pi OS＋32-bit RetroArch | Pi 4 と同じ ARMv7 成果物を使用。Pi 2 実機の性能、HDMI／USB／実出音は未確認 |
| 64-bit Raspberry Pi OS | 32-bit RetroArch と armhf 依存ライブラリを別途用意した場合のみ候補。初回の基準構成ではない |
| 初代 Pi／初代 Zero | ARMv6 なので対象外。このパッケージは起動しない |

「共通コアが動くこと」と「特定のボードで表示・操作・出音まで確認済みであること」は別です。
実機確認を行った場合は、型番／Revision／RAM、OS、カーネル、RetroArch 版、映像・音声
ドライバ、使用した MIDlet を記録してください。

## 配布物を使う

配布物の公開状況は [配布構成](DISTRIBUTION.md) にあります。

実行だけなら JDK、コンパイラ、ソースツリーは不要です。必要なのは次のものです。

- 32-bit ARM ユーザーランド（glibc 2.36 以上。32-bit Raspberry Pi OS なら trixie（現行）か bookworm（Legacy）。bullseye 以前は対象外）
- 32-bit ARM 版 RetroArch
- `micromidp-<version>-linux-sbc.tar.gz`（Release に添付）

OS と RetroArch の ABI を先に確認します。`uname -m` だけではユーザーランド ABI を判定できません。

```sh
dpkg --print-architecture
file "$(command -v retroarch)"
```

期待値はそれぞれ `armhf` と `ELF 32-bit ... ARM` です。`aarch64` の RetroArch は 32-bit コアを
ロードできません。

展開して、同梱ランチャーからサンプルを起動します。

```sh
tar xf micromidp-<version>-linux-sbc.tar.gz
cd micromidp-<version>-linux-sbc
./run.sh samples/planetjump.jar
```

ランチャーはパッケージ内のコア・system データを RetroArch へ指定し、保存を `save/` へ置きます。
別の保存場所は `MICROMIDP_SAVE_DIR=/path/to/save` で指定できます。JAR を省略するとアプリ管理画面を
起動します。

通常の RetroArch へ組み込む場合は、次を RetroArch の設定画面に表示された各 Directory へコピーします。

| 配布物 | RetroArch の Directory |
|---|---|
| `cores/micromidp_libretro.so` | Core |
| `info/micromidp_libretro.info` | Core Info |
| `system/micromidp/` | System の下 |

ゲームパッドでは、方向キーが上下左右、B が決定、L / R が左右ソフトキー、A / Y / X / L2 / R2 が数字キー（`9` / `1` / `3` / `7` / `0`）です。
START を押しながらの操作で、ほかの数字と `*` / `#` を入力できます。SELECT は割り当てていません。
キーボードでは、矢印キー、Enter（決定）、F1 / F2（左右ソフトキー）、数字キーを使います。
キーボードで操作するときは、RetroArch の Game Focus（既定の切り替えキーは Scroll Lock）を有効にします。
割り当ての一覧は [libretro コアの入力](../targets/libretro/README.md#入力) にあります。

## ソースから配布物を作る

JDK 8 と C/C++ツールチェーンが必要です。32-bit Pi 本体ではネイティブ `gcc`／`g++`、ARM64
Linux では `arm-linux-gnueabihf-gcc`／`g++` と armhf ローダーを使います。生成器をビルド中に
実行するため、任意の別 CPU からのクロスビルドには対応しません。

```sh
JDK8=/path/to/jdk8 scripts/package-release.sh linux-sbc
```

ビルドは Docker の Debian 12（glibc 2.36）の中で行います。それより新しい環境でリンクしたコアは、
古い Raspberry Pi OS で読み込めないためです。

ほかの配布物と同じく、指定したコミットの worktree から全体をビルドします（[配布パッケージの作り方](RELEASE.md)）。

1. 全 phoneME スタックを `-fPIC` 付き armhf としてビルド
2. RetroArch が `dlopen` する共有コアと動的検証フロントエンドをビルド
3. PlanetJump・StarRaid・ManyBalls、診断用 MIDlet（Text・Size・RMS・AudioTest）、Bench をビルド
4. コアが ELF32 / ARM / 共有オブジェクト / ARMv7 / hard-float であることを検査
5. コアと検証フロントエンドが要求する glibc の版が 2.36 以下であることを確認
6. 同梱したコアを別の場所に置いた配布物から dlopen し、PlanetJump 自身が最初のフレームを描く
   ことを確認（system データが無い配布物と壊れた jar では失敗することも、毎回確かめる）
7. `out/release/micromidp-<version>-linux-sbc.tar.gz` と SHA-256 を生成

## 実機受入れ確認

Pi 4 と Pi 2 を別々に確認します。片方の結果をもう片方の結果として扱いません。

- `size.jar` で 1px の外枠、RGB、64px 正方形と円、画面サイズを確認
- `text.jar` と PlanetJump を使い、USB キーボードとゲームパッドで方向、決定、
  左右ソフトキーを確認
- `audiotest.jar` と PlanetJump でスピーカーからの出音を確認
- `rms.jar` で Write を押して表示されたトークンを控え、終了して再起動し、同じトークンが
  前回の値として表示されることを確認する。OS を再起動したあとも確認する
- `bench.jar` の結果を記録し、PlanetJump を 10 分操作して起動時間、速度感、メモリ、
  音切れ、クラッシュを記録
- 複数回の起動・終了で保存領域の衝突や破損がないことを確認

セーブステートは未対応です。
RetroArch の Restart（`retro_reset`）では、アプリを終了して同じ保存先から起動し直します。
J2ME の RMS による通常のゲーム保存は別機能で、
RetroArch の save directory 以下に保持されます。

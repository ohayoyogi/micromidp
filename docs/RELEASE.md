# 配布パッケージの作り方

ビルド環境の無い人が試せる配布物を、1 つのコミットから作ります。
通常は CI（`.github/workflows/release.yml`）が作ります。手元でも同じスクリプトを実行できます。

新しいマイコンパッケージの作成にはuvも必要です。`image-kit/` を書き出した後、
同梱JARを指定して利用者用コマンドを実行し、イメージを再生成できることを検査します。

| 構成 | 内容 | 作るスクリプト |
|---|---|---|
| `pico2` | Raspberry Pi Pico 2、ILI9341、音声なし、単体 MIDlet（PlanetJump） | `scripts/package-release.sh pico2`（Linux） |
| `windows-x86` | Win32 の `runMidlet.exe`、240×320、PlanetJump と Hello・診断 MIDlet（Text、Size、RMS）をインストール済み | `scripts/package-release-windows.ps1`（Windows） |
| `esp32s3-nano` | **検証用のみ（配布しない）**。ESP32-S3-Nano、ILI9341、240×320、音声、AMS | `scripts/package-release.sh esp32s3-nano`（Linux、Docker） |
| `linux-sbc` | Raspberry Pi 4 / Pi 2 の 32bit RetroArch 用 libretro コア（ARMv7 hard-float）と system データ | `scripts/package-release.sh linux-sbc`（ARM Linux、または x86-64 と qemu-user） |

出力は `out/release/` に置かれます（`esp32s3-nano` だけは `out/verify/`）。
`linux-sbc` は実行権限を保つため `.tar.gz` です。

| ファイル | 内容 |
|---|---|
| `micromidp-<version>-<config>.zip` | 配布物 |
| `micromidp-<version>-<config>.zip.sha256` | 配布物のチェックサム |

`<version>` の既定値は、そのコミットに対する `git describe --tags --always` の結果です。
どの構成を配布対象にするかは [配布構成（#63）](https://github.com/ohayoyogi/micromidp/issues/63) で決めます。

## CI

`.github/workflows/release.yml` は次のときに実行されます。

| きっかけ | 動作 |
|---|---|
| Actions 画面からの手動実行 | 両方のパッケージを作り、Artifact に置く |
| パッケージ関連ファイルを変えたブランチへの push | 同上 |
| `v*` タグの push | 同上に加え、pico2・linux-sbc・windows-x86 を添付した GitHub Release を**下書き**で作る |

Release の公開は人が行います（[#69](https://github.com/ohayoyogi/micromidp/issues/69)）。
PlanetJump の jar は Linux のジョブで 1 回だけ作り、同じものを Windows 版にも入れます。
esp32s3-nano は毎回ビルドと照合を行いますが、成果物は Artifact `esp32s3-nano-verify`（14 日で消える）に置くだけで、Release には添付しません。

## pico2

```sh
JDK8=/path/to/jdk8 PICO_SDK_PATH=/path/to/pico-sdk scripts/package-release.sh pico2
# 特定のコミットやタグから作る場合
JDK8=... PICO_SDK_PATH=... scripts/package-release.sh --rev <commit> pico2
```

x86-64 ホストでは `HOST_GCC_PREFIX=`（空）と gcc-multilib が必要です（CI と同じ）。
`MICROMIDP_VERSION` で版の名前を上書きできます。

各構成の値（ビルドに渡す設定と、ファームウェアが持つべき実効値）は
`scripts/package-release.sh` の冒頭の定義が正です。

### このスクリプトが保証すること

- **ビルド元は指定したコミットだけです。** `git worktree` でそのコミットを取り出し、
  CLDC と MIDP のビルドディレクトリも専用のものを使います。
  コミットしていない編集も、以前のビルドの古い生成物も入りません。
- **実効値を配布構成と照合します。** ファームウェアのソース（`main.c`、`panel.c`）を
  ビルド自身のフラグでプリプロセスし、起動バナーと同じ値を読み取ります。
  1 つでも構成と違えば、パッケージを作らずに停止します。
- **ファームウェアが名乗るソースと、コミットが一致すること**を確かめます（`-dirty` があれば停止）。
- ビルド中に追跡対象のファイルが書き換えられた場合も停止します。

### 配布物の中身

| ファイル | 内容 |
|---|---|
| `micromidp-pico2.uf2` | 書き込み用イメージ |
| `planetjump.jar` | 同梱の MIDlet |
| `image-kit/` | 独自JAR入りイメージをコンパイラなしで作る素材とツール。[利用手順](CUSTOM-IMAGE.md) |
| `MANIFEST.txt` | コミット、実効値（`effective.*`）、MIDlet、ツールチェーンと依存物の版 |
| `SHA256SUMS` | 同梱ファイルのチェックサム |
| `README.txt` | 書き込み手順、操作、この構成の制限（雛形は `scripts/release/README-pico2.txt`） |
| `SOURCE.txt` | 対応するソースの入手先と再生成の方法（GPLv2） |
| `LICENSES/` | micromidp（GPLv2）、PlanetJump/StarRaid（MIT）、phoneME（`legal/`）、littlefs、pico-sdk、TinyUSB のライセンス |

### 依存物の版

littlefs は `v2.11.3` に固定し、毎回 clone します（`LITTLEFS_TAG` と `LITTLEFS_URL` で変更可能）。
pico-sdk は `PICO_SDK_PATH` のものを使い、その版を `MANIFEST.txt` に記録します。CI は `2.1.1` を使います。

**同じコミットから同じ構成を作り直せます。ただし、バイト単位で一致することまでは保証しません。**
zip の中身の並びとタイムスタンプはコミット時刻に固定してあるので、
差が出るとすればファイルそのものです。

同じコミットで 2 回作って比べた結果（2026-09-23、`pico2`、aarch64 ホスト）:

| 部分 | 結果 |
|---|---|
| uf2 のプログラム部分 | **一致** |
| `planetjump.jar` | 不一致。jar のエントリに作成時刻が入るため |
| uf2 のファイルシステム部分 | jar の違いの分だけ不一致（256 バイトのブロックで 12 個） |

## esp32s3-nano（検証用）

```sh
JDK8=/path/to/jdk8 scripts/package-release.sh esp32s3-nano
```

ESP-IDF は Docker イメージ（既定 `espressif/idf:release-v5.3`、`IDF_IMAGE` で変更可能）で使います。
x86-64 ホストでは、CLDC のホスト用ツールを `-m32` でビルドするので gcc-multilib が要ります
（`HOST_GCC_PREFIX=` は空。aarch64 ホストは armhf のクロスコンパイラ）。

**配布しない理由**: ファームウェアに ESP-IDF がリンクされ、その Espressif 製の部分は Apache License 2.0 です。
micromidp と phoneME はリンク例外の無い GPLv2 で、FSF は Apache 2.0 を GPLv2 と両立しないとしています。
OS（FreeRTOS と ESP-IDF）がファームウェアに焼き込まれるので、GPLv2 第 3 条のシステムライブラリの例外にも頼れません。
**ESP32-S3 版は、利用者がソースからビルドする構成**です（[#63](https://github.com/ohayoyogi/micromidp/issues/63)）。
それでも毎回ビルドするのは、最大構成がリリース候補でビルドでき、設定が意図どおりであることを確かめるためです。

pico2 と同じく、worktree から作り、実効値（ボード、パネル、キャンバス、音声、起動モード、12 キー、ヒープ、プール）を
ビルド自身の設定でプリプロセスして読み取り、構成と照合します。ファームウェアが名乗るソースのリビジョン
（起動バナーの `source`）がコミットと一致することも確かめます（`-dirty` があれば停止）。同梱アプリは `out/apps.txt` を構成の一覧（インストール順）に書き換えて決めます。

zip には、書き込み用の単一イメージ（アドレス 0x0）、同梱の jar、MANIFEST、SHA256SUMS、README（検証用である旨）、
SOURCE、LICENSES（micromidp、phoneME、ESP-IDF の LICENSE と COPYRIGHT）が入ります。

## linux-sbc

```sh
JDK8=/path/to/jdk8 scripts/package-release.sh linux-sbc
```

**ビルドは `docker/linux-sbc-build`（Debian 12、glibc 2.36）のコンテナの中で行います。**
スクリプトがイメージを作り、自分自身をその中で実行し直すので、必要なのは Docker と JDK 8 です。
コアは共有オブジェクトで、Pi の C ライブラリにあるシンボルの版しか使えません。
対象は Raspberry Pi OS trixie（現行、glibc 2.41）と bookworm（Legacy、2.36）で、それより新しい環境でリンクすると
Pi で読み込めなくなります（Ubuntu 24.04 でビルドしたコアは `GLIBC_2.38` を要求していました）。

ビルド中に armhf の生成ツールを実行するので、ホストは armhf を実行できる必要があります。
AArch32 を実行できる aarch64 ホストならそのまま動き、x86-64 では qemu-user-static（binfmt）が要ります（CI はこの形）。導入手順と実機での確認は [Linux SBC](LINUX-SBC.md) にあります。

### このスクリプトが保証すること

- pico2 と同じく、worktree から全体をビルドします。
- **コアの ELF を構成と照合します**: ELF32、ARM、共有オブジェクト（DYN）、`Tag_CPU_arch: v7`、`Tag_ABI_VFP_args: VFP registers`。
  ARM64・ARMv6・静的アーカイブが混ざると止まります。
- **glibc の版を検査します**: コアと `test_frontend_dynamic` が要求する `GLIBC_*` の最大が 2.36 を超えると止まります。
  ビルドしたホストでの動作確認では、この不一致は分かりません（ホストには新しい glibc があるため）。
- **配布物に入れたコアを、配布物の中から dlopen して動かします。** 別の場所に置いた配布物で、
  配布物の tools フォルダにある `test_frontend_dynamic` が PlanetJump を最大 600 フレーム動かします。
  合格の条件は、**MIDlet 自身が最初のフレームを描いたこと**（コアのログ `[micromidp] BOOT ... to the first MIDlet frame`）、
  エラーレベルのログが無いこと、「MIDlet が終了した」ログが無いことです。
  画面が変化しているだけでは合格にしません。コアは失敗した状態でも、動くロード画面を描き続けるためです。
- **判定そのものも毎回検査します。** system データを消した配布物と、jar を途中で切った配布物を同じ判定に通し、
  どちらかが合格したら止まります（判定が壊れていれば、壊れた配布物も通ってしまうため）。
  結果は `MANIFEST.txt` の `smoke.*` に残ります。**実機（HDMI・USB 入力・実出音）の確認ではありません。**

### 配布物の中身

| ファイル | 内容 |
|---|---|
| `cores/micromidp_libretro.so` | コア |
| `info/micromidp_libretro.info` | RetroArch のコア情報 |
| `system/micromidp/` | MIDP のデータ（`lib/`、`appdb/`、`jwc_properties.ini`、`manager.jad`） |
| `samples/` | PlanetJump、StarRaid、ManyBalls、Text、Size、RMS、AudioTest、Bench |
| `test_frontend_dynamic`（配布物の tools フォルダ） | RetroArch を使わずにコアを動かす確認用 |
| `run.sh` | 同梱のコアと system データを指定して RetroArch を起動する |
| `MANIFEST.txt`、`SHA256SUMS`、`README.txt`、`SOURCE.txt`、`LICENSES/` | ほかの構成と同じ役割（README の雛形は `scripts/release/README-linux-sbc.txt`） |

## windows-x86

[Windowsで試す](WINDOWS.md) と同じツール（MSVC、Cygwin、JDK 8、uv）を使います。

```powershell
powershell.exe -NoProfile -File .\scripts\package-release-windows.ps1 `
    -JdkDir C:\path\to\jdk8 -CygwinRoot C:\cygwin64 -ExtraJar out\planetjump.jar
```

`-ExtraJar` には、`scripts/build-content.sh` などで作った preverify 済みの jar を渡します
（複数可）。jar のマニフェストから `.jad` を作ってインストールします。

### このスクリプトが保証すること

- **追跡対象のファイルに変更があれば停止します。** ビルドは `-Clean` で行います。
- **パッケージを別の場所に展開して、同梱のファイルだけで動かします**
  （`scripts/release/verify-windows-package.ps1`）。
  - zip のエントリ名の区切りがすべて `/` であること（`\` だと Windows 以外で展開できない）
  - `SHA256SUMS` が全ファイルと一致すること
  - DLL が 1 つも入っていないこと、起動スクリプトのランタイム確認（`micromidp.ps1 -CheckOnly`）が通ること
  - 移動後の保存領域から、インストール済みの suite が一覧に出ること
  - `bin\apps.txt` のすべてのアプリが起動し、最初の描画をし、描画バッファを保存し、
    shutdown で正常終了すること（[テスト用インターフェース](WINDOWS-TEST-INTERFACE.md) を使用）
  - **利用者と同じ経路**で起動できること: パッケージの最上位を作業ディレクトリにして
    `micromidp.cmd planetjump` を実行し（ダブルクリックと同じ）、描画と正常終了まで確かめる。
    `runMidlet.exe` は `jwc_properties.ini` を作業ディレクトリから相対名で開くので、
    起動スクリプトが `bin\` に移り忘れると、ここで失敗する

  保存した描画バッファとログは、CI では Artifact `windows-x86-logs` に残ります。
  **見た目が正しいことまでは判定しません。** 判定するのは起動・描画・終了です。

**起動はインタプリタ（`-int`）です。** 既定の i386 VM は動的コンパイラ付きで、診断 MIDlet で
ネイティブクラッシュ（終了コード `0xC0000029`）を起こしたことがあります（[#99](https://github.com/ohayoyogi/micromidp/issues/99)、原因は未解決）。
このパッケージの検証でも、既定の VM では Size が同じコードで終了しました（2026-09-23、CI）。
初回リリースは JIT を含めない方針です（[#37](https://github.com/ohayoyogi/micromidp/issues/37)）。

### 配布物の中身

| ファイル | 内容 |
|---|---|
| `micromidp.cmd` | 起動用。引数なしで PlanetJump、名前を渡すとそのアプリ。VM はインタプリタ（`-int`）で起動する |
| `bin\runMidlet.exe`、`bin\jwc_properties.ini` | VM と MIDP、javacall の設定（exe と同じフォルダから読まれる） |
| `bin\micromidp.ps1`、`bin\apps.txt` | 起動スクリプトと、アプリ名と suite ID の対応 |
| `bin\requires.txt` | 必要だが同梱しない DLL（下記）。起動スクリプトが起動前に有無を確かめる |
| `runtime\` | MIDP のデータ。同梱アプリはインストール済み。セーブデータもここに保存される |
| `apps\` | 同梱アプリの jar / jad |
| `MANIFEST.txt` | コミット、ツールの版、読み込む DLL、同梱アプリ |
| `SHA256SUMS`、`README.txt`、`SOURCE.txt`、`LICENSES\` | pico2 と同じ役割（README の雛形は `scripts/release/README-windows.txt`）。PlanetJump/StarRaid のゲーム部分は LICENSES 内の MIT notice に従う |

### Visual C++ ランタイムを同梱しない理由

MIDP は `-MD` でビルドされるので、`runMidlet.exe` は `VCRUNTIME140.dll` を読み込みます
（それ以外の依存は Windows 10 以降に標準の UCRT と OS の DLL。`dumpbin /dependents` で判定。
Win32 の実装に `LoadLibrary` は無いので、実行時に増えることもありません）。

Microsoft の条件では、この DLL を exe の隣に置いて配布できます。しかし、micromidp と phoneME は
リンク例外の無い GPLv2 です。GPLv2 第 3 条のシステムライブラリの例外は、その部品が
**"itself accompanies the executable"** のときは適用されません。同梱すると、ソースを出せない
DLL を GPL の実行ファイルと一緒に配ることになるため、同梱しません。`/MT` の静的リンクも、
ランタイムが実行ファイルの中に入るので同じ扱いです。

代わりに、利用者に Visual C++ 再頒布可能パッケージ（x86）のインストールを求めます。
`micromidp.cmd` は起動前に `bin\requires.txt` の DLL を探し、無ければ DLL 名と入手先を表示して止まります。
パッケージ作成と検証の両方で、zip に DLL が入っていないことを確かめます。

## まだ無いもの

- 配布物の実機・実環境での確認。これは [#67](https://github.com/ohayoyogi/micromidp/issues/67) で行います
- Visual C++ ランタイムが入っていない Windows で、`micromidp.cmd` が案内を表示して止まることの確認（CI のランナーにはランタイムが入っているため、確かめられるのは「ある場合に通る」ことだけです）

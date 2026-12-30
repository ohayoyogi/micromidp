# 配布パッケージの作り方

ビルド環境がない利用者でも試せる配布パッケージを、単一のコミットから生成する手順です。
通常は CI（`.github/workflows/release.yml`）が作成しますが、手元でも同じスクリプトを実行できます。

マイコン向けパッケージの作成には `uv` も必要です。`image-kit/` を出力したあと、同梱 JAR で利用者向け差し替えコマンドを実行し、イメージを再生成できることまで検証します（`uv` が Python 3.12 と依存パッケージを取得できる環境を用意してください）。

| 構成 | 内容 | 作成スクリプト |
|---|---|---|
| `pico2` | Raspberry Pi Pico 2、ILI9341、音声なし、単体 MIDlet（PlanetJump） | `scripts/package-release.sh pico2`（Linux） |
| `windows-x86` | Win32 の `runMidlet.exe`、240×320、PlanetJump・Hello・診断 MIDlet（Text・Size・RMS）をインストール済み | `scripts/package-release-windows.ps1`（Windows） |
| `esp32s3-nano` | **検証用のみ（再配布しない）**。ESP32-S3-Nano、ILI9341、240×320、音声、AMS | `scripts/package-release.sh esp32s3-nano`（Linux、Docker） |
| `linux-sbc` | Raspberry Pi 4 / Pi 2 の 32-bit RetroArch 用 libretro コア（ARMv7 hard-float）と system データ | `scripts/package-release.sh linux-sbc`（ARM Linux、または x86-64 ＋ qemu-user） |

出力先は `out/release/` です（`esp32s3-nano` のみ `out/verify/`）。`linux-sbc` は実行権限を保持するため `.tar.gz` 形式です。

| ファイル | 内容 |
|---|---|
| `micromidp-<version>-<config>.zip`（`linux-sbc` は `.tar.gz`） | 配布物 |
| 上記ファイル名に `.sha256` を加えたもの | チェックサム |

`<version>` の既定値は対象コミットに対する `git describe --tags --always` です。配布対象の構成方針は [配布構成](DISTRIBUTION.md) を参照してください。

## CI（`.github/workflows/release.yml`）

| トリガー | 動作 |
|---|---|
| Actions 画面からの手動実行 | 3 つの配布パッケージと ESP32-S3 検証用パッケージを生成して Artifact へ保存 |
| `v*` タグの push | 同上に加え、`pico2`・`linux-sbc`・`windows-x86` を添付した GitHub Release を下書きで作成 |

- 通常のブランチへの push ではパッケージを作成しません。候補コミットを検証するときは手動実行してください。
- Release の公開は手動で行います。
- PlanetJump の JAR は Linux ジョブで 1 回だけ生成し、同じファイルを Windows 版にも組み込みます。
- `esp32s3-nano` は毎回ビルドと実効値照合を行いますが、Artifact `esp32s3-nano-verify`（14 日保持）へ置くのみで Release には添付しません。

## `pico2`

```sh
JDK8=/path/to/jdk8 PICO_SDK_PATH=/path/to/pico-sdk scripts/package-release.sh pico2
# 特定のコミットやタグから作る場合
JDK8=... PICO_SDK_PATH=... scripts/package-release.sh --rev <commit> pico2
```

x86-64 ホストでは `HOST_GCC_PREFIX=`（空）と `gcc-multilib` が必要です。`MICROMIDP_VERSION` でバージョン表記を上書きできます。各構成の設定値と実効値の期待定義は `scripts/package-release.sh` 冒頭が基準です。

### スクリプトが保証すること

- **指定コミットのみからビルド**: `git worktree` で対象コミットを取り出し、CLDC・MIDP のビルドディレクトリも専用パスを使うため、未コミット編集や古い生成物が混入しません。
- **実効値の照合**: `main.c`・`panel.c` をビルド自身のフラグでプリプロセスし、起動バナーと同じ実効値が構成定義と一致することを検証します（1 つでも違えば停止）。
- **ソースリビジョン一致**: ファームウェアが名乗るコミットと対象コミットの一致を確認します（`-dirty` やビルド中の追跡ファイル書き換えがあれば停止）。

### 配布物の中身

| ファイル | 内容 |
|---|---|
| `micromidp-pico2.uf2` | 書き込み用イメージ |
| `planetjump.jar` | 同梱 MIDlet |
| `image-kit/` | コンパイラなしで独自 JAR 入りイメージを作る素材とツール（[利用手順](CUSTOM-IMAGE.md)） |
| `MANIFEST.txt` | コミット、実効値（`effective.*`）、MIDlet、ツールチェーンと依存物のバージョン |
| `SHA256SUMS` | 同梱ファイルのチェックサム |
| `README.txt` | 書き込み手順・操作・制限（雛形: `scripts/release/README-pico2.txt`） |
| `SOURCE.txt` | 対応ソースの入手先と再生成方法（GPLv2） |
| `LICENSES/` | microMIDP（GPLv2）、PlanetJump / StarRaid（MIT）、phoneME（`legal/`）、littlefs、pico-sdk、TinyUSB のライセンス |

### 依存バージョンと再現性

littlefs は `v2.11.3` に固定して毎回 clone します（`LITTLEFS_TAG` / `LITTLEFS_URL` で変更可）。pico-sdk は `PICO_SDK_PATH` のものを使い、バージョンを `MANIFEST.txt` に記録します（CI は `2.1.1`）。

同じコミットから同じ構成を再生成できますが、バイト単位の完全一致までは保証しません（zip エントリ順と時刻はコミット時刻に固定）。同一コミットから 2 回生成した比較結果:

| 部分 | 結果 |
|---|---|
| UF2 のプログラム部分 | 一致 |
| `planetjump.jar` | 不一致（JAR エントリに作成時刻が入るため） |
| UF2 のファイルシステム部分 | JAR の差分に相当する部分のみ不一致（256 バイトブロック 12 個） |

## `esp32s3-nano`（検証用）

```sh
JDK8=/path/to/jdk8 scripts/package-release.sh esp32s3-nano
```

ESP-IDF は Docker イメージ（既定 `espressif/idf:release-v5.3`、`IDF_IMAGE` で変更可）を使用します。x86-64 ホストでは `HOST_GCC_PREFIX=`（空）と `gcc-multilib` が必要です。

**バイナリを再配布しない理由**: ESP32-S3 ファームウェアは GPLv2 の microMIDP / phoneME と Apache License 2.0 の ESP-IDF を組み合わせます。[GNU のライセンス互換性一覧](https://www.gnu.org/licenses/license-list.html#apache2) では Apache License 2.0 と GPLv2 は非互換とされているため、バイナリを再配布せず、GitHub Release にも添付しません（ESP-IDF のライセンスは [Espressif v5.3 資料](https://docs.espressif.com/projects/esp-idf/en/v5.3/esp32/esp-idf-en-v5.3-esp32.pdf) を参照）。利用者が必要な場合は、このスクリプトで手元のソースから作成します。

`pico2` と同様に worktree からビルドし、実効値（ボード・パネル・キャンバス・音声・起動モード・12 キー・ヒープ・プール）およびリビジョン一致を検証して `out/verify/` に出力します。zip には単一イメージ（アドレス `0x0`）、同梱 JAR、`MANIFEST.txt`、`SHA256SUMS`、`README.txt`、`SOURCE.txt`、`LICENSES/`（microMIDP・phoneME・ESP-IDF）が入ります。

## `linux-sbc`

```sh
JDK8=/path/to/jdk8 scripts/package-release.sh linux-sbc
```

ビルドは `docker/linux-sbc-build`（Debian 12、glibc 2.36）コンテナ内で行います。Raspberry Pi OS trixie（glibc 2.41）と bookworm（glibc 2.36）の両方で読み込めるよう glibc 2.36 環境でリンクしています。ビルド中に armhf 生成器を実行するため、AArch32 実行可能な aarch64 ホストまたは x86-64 ＋ `qemu-user-static`（binfmt）が必要です。導入と実機確認は [Linux SBC](LINUX-SBC.md) を参照してください。

### スクリプトが保証すること

- `pico2` と同じく worktree から全体をビルドします。
- **ELF 構成検査**: ELF32 / ARM / 共有オブジェクト（DYN）/ `Tag_CPU_arch: v7` / `Tag_ABI_VFP_args: VFP registers` であることを確認します。
- **glibc バージョン検査**: コアと `test_frontend_dynamic` が要求する `GLIBC_*` の最大が 2.36 以下であることを確認します。
- **配布物単体での dlopen スモークテスト**: 別ディレクトリへ展開した配布物から、配布物の tools フォルダにある `test_frontend_dynamic` で PlanetJump を最大 600 フレーム実行し、MIDlet 自身が最初のフレームを描画したこと（`[micromidp] BOOT ... to the first MIDlet frame`）、エラーログおよび途中終了ログがないことを確認します。
- **判定ロジックの陰性テスト**: system データを消した配布物と途中で切り詰めた JAR を同じ判定に通し、誤合格しないことを毎回検証します。結果は `MANIFEST.txt` の `smoke.*` に記録します（実機 HDMI / USB 入力 / 実出音の確認ではありません）。

### 配布物の中身

| ファイル | 内容 |
|---|---|
| `cores/micromidp_libretro.so` | libretro コア |
| `info/micromidp_libretro.info` | RetroArch コア情報 |
| `system/micromidp/` | MIDP データ（`lib/`、`appdb/`、`jwc_properties.ini`、`manager.jad`） |
| `samples/` | PlanetJump、StarRaid、ManyBalls、Text、Size、RMS、AudioTest、Bench |
| `test_frontend_dynamic`（配布物の tools フォルダ） | RetroArch を使わずにコアを動かす確認用プログラム |
| `run.sh` | 同梱コアと system データを指定して RetroArch を起動するランチャー |
| `MANIFEST.txt`、`SHA256SUMS`、`README.txt`、`SOURCE.txt`、`LICENSES/` | 共通メタデータ・ライセンス（雛形: `scripts/release/README-linux-sbc.txt`） |

## `windows-x86`

[Windows で試す](WINDOWS.md) と同じツール（MSVC、Cygwin、JDK 8、uv）を使用します。

```powershell
powershell.exe -NoProfile -File .\scripts\package-release-windows.ps1 `
    -JdkDir C:\path\to\jdk8 -CygwinRoot C:\cygwin64 -ExtraJar out\planetjump.jar
```

`-ExtraJar` には `scripts/build-content.sh` 等で作った preverify 済み JAR を渡します（複数指定可）。マニフェストから `.jad` を自動生成してインストールします。

### スクリプトが保証すること

- 追跡対象ファイルに変更があれば停止し、`-Clean` でクリーンビルドを行います。
- パッケージを別ディレクトリへ展開し、`scripts/release/verify-windows-package.ps1` で次を自動検証します。
  - zip エントリ区切りがすべて `/` であること、`SHA256SUMS` が全ファイル一致すること。
  - DLL が 1 つも同梱されていないこと、`micromidp.ps1 -CheckOnly` が通ること。
  - 移動後の保存領域で suite 一覧が読め、`bin\apps.txt` の全アプリが [Windows 自動テスト](WINDOWS-TEST-INTERFACE.md) 経由で起動・初回描画・バッファ保存・shutdown 正常終了すること。
  - パッケージ最上位を作業ディレクトリにして `micromidp.cmd planetjump` を実行（ダブルクリックと同等経路）し、描画と正常終了まで通ること。

描画バッファとログは CI の Artifact `windows-x86-logs` に保存されます（見た目そのものの正否までは自動判定しません）。

Windows 版 VM は動的コンパイラを含みますが、`-int` なしの起動で診断 MIDlet が `0xC0000029`（`STATUS_INVALID_UNWIND_TARGET`）で異常終了した事例があるため（2026-09 に Text と Size で各 1 回。再現率は未測定、原因は未特定）、ランチャーはインタプリタ（`-int`）で起動します。

### 配布物の中身

| ファイル | 内容 |
|---|---|
| `micromidp.cmd` | 起動用（引数なしで PlanetJump、名前指定で該当アプリを `-int` 起動） |
| `bin\runMidlet.exe`、`bin\jwc_properties.ini` | VM・MIDP・javacall の実行ファイルと設定 |
| `bin\micromidp.ps1`、`bin\apps.txt` | 起動スクリプトとアプリ名・suite ID の対応表 |
| `bin\requires.txt` | 必要だが同梱しない DLL 一覧（起動前に有無を確認） |
| `runtime\` | インストール済みアプリとセーブデータの保存領域 |
| `apps\` | 同梱アプリの JAR / JAD |
| `MANIFEST.txt` | コミット、ツールバージョン、依存 DLL、同梱アプリ |
| `SHA256SUMS`、`README.txt`、`SOURCE.txt`、`LICENSES\` | 共通メタデータ・ライセンス（雛形: `scripts/release/README-windows.txt`）。PlanetJump / StarRaid のゲーム部分は MIT notice に従う |

### Visual C++ ランタイムを同梱しない理由

`runMidlet.exe` は `-MD` でビルドされるため `VCRUNTIME140.dll` を読み込みます（他は Windows 10 以降標準の UCRT と OS DLL のみ）。microMIDP と phoneME はリンク例外のない GPLv2 であり、GPLv2 第 3 条のシステムライブラリ例外は部品が実行ファイルに同梱される場合（"itself accompanies the executable"）に適用されません。`/MT` 静的リンクも同様のため同梱せず、利用者に Visual C++ 再頒布可能パッケージ（x86）の導入を案内します（未導入時は `micromidp.cmd` が不足 DLL 名と入手先を表示して停止）。

## 未確認事項・残課題

- 配布パッケージそのものを使った実機・実環境での確認（結果は対象構成ごとに [STATUS.md](STATUS.md) へ記録）。
- Visual C++ ランタイム未導入の Windows 環境で `micromidp.cmd` が案内を出して停止することの確認（CI ランナーにはランタイムが導入済みのため、未導入経路は別途実環境で確認）。

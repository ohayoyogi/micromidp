# phoneME ソースへの変更

このリポジトリは
[`magicus/phoneME@5a13f65`](https://github.com/magicus/phoneME/commit/5a13f65cff07b2211b7b867c51ada4bb9c7d4f32)
の履歴を継承し、microMIDP に必要な変更を通常のGit差分として直接管理します。
別checkoutへのパッチ適用工程はありません。

## 共有ソースの変更

旧microMIDP `main@e5c451b` で `patches/core/` に分けていた変更は、次のソースへ反映済みです。

| 旧番号 | 目的 | 主な直接管理先 |
|---|---|---|
| 01 | 64-bitホスト、ARM/AArch64、現行Cコンパイラへの対応 | `preverifier/`、`cldc/src/`、`cldc/build/share/jvm.make`、`midp/src/` |
| 02 | ターゲット固有CFLAGSをMIDPビルドへ追加 | `midp/build/common/makefiles/javacall.gmk` |
| 03 | slave modeで次に起動するsuiteを保持 | `midp/src/ams/ams_base_cldc/` |
| 04 | 起動直後のslave VMを異常終了扱いしない | `midp/src/ams/ams_base_cldc/reference/native/midp_run.c` |
| 05 | 12キー端末が実装する入力方式だけを申告 | `midp/src/highlevelui/nim_port/stubs/nim_impl.c` |
| 06 | 現行GNU assemblerでi386ソースを組み立てる | `cldc/src/vm/cpu/c/AsmStubs_i386.s` |
| 07 | `--32`をx86 assemblerだけへ渡す | `cldc/build/share/jvm.make` |
| 08 | `runMidlet`の正常なMIDP statusを成功終了へ変換 | `midp/src/ams/example/jams_port/javacall/native/runMidlet_md.c` |
| 09 | Windows増分ビルド時のromgen self-relink競合を回避 | `cldc/build/share/jvm.make` |

変更理由は各ソースの `microMIDP:` コメントと旧履歴に残しています。特にsuite lifecycle、
Pico 2の実測、メモリ上限の判断は旧コミット
[`a2328c9`](https://github.com/ohayoyogi/micromidp/commit/a2328c9)、
[`457ec72`](https://github.com/ohayoyogi/micromidp/commit/457ec72)、
[`708866c`](https://github.com/ohayoyogi/micromidp/commit/708866c)、
[`8a0e39d`](https://github.com/ohayoyogi/micromidp/commit/8a0e39d)
および関連PRから参照できます。

### MinGW クロスビルドのための変更（#23）

Windows 版 libretro コアのために、Linux ホストから MinGW で Windows/i386 を建てられる
ようにした際の変更です。**4 つとも他ターゲットには no-op** で、明示的に有効化しない限り
既存のビルドは 1 バイトも変わりません。

| 目的 | 直接管理先 | 他ターゲットへの影響 |
|---|---|---|
| CPU スタブの前処理にターゲット由来の定義を渡せるようにする（`ASM_CPREP_DEFS`） | `cldc/build/share/jvm.make` | 未設定なら空。無し |
| クロスビルド時の実行ファイル拡張子を設定から指定できるようにする（`VKVM_TARGET_EXE_SUFFIX`） | `cldc/build/share/jvm.make` | 未設定なら従来どおり `host_os` 判定。無し |
| COFF のシンボル装飾（先頭 `_`）を cygwin 以外でも選べるようにする | `cldc/src/vm/cpu/c/AsmStubs_i386.s` | `VKVM_COFF_UNDERSCORE` 未定義なら従来どおり |
| glibc 専用の `<fpu_control.h>` を MinGW で迂回する | `cldc/src/vm/cpu/c/FloatSupport_c.cpp` | `__MINGW32__` 以外では従来どおり |
| MinGW が既に定義している `__cdecl` / `_cdecl` の再定義を避ける | `cldc/src/vm/share/utilities/GlobalDefinitions_gcc.hpp` | 既存定義が無ければ従来どおり |

**上 2 つは同じ 1 つの設計上の癖への対処です。** どちらも判定が `host_os` を見ており、
「建てている機械」しか表現できません。シンボル装飾も実行ファイル拡張子も**ターゲットの
性質**なので、ネイティブビルドでは偶然一致し、クロスビルドで食い違います。

## ターゲット設定

ターゲット別のphoneME設定も配置先で直接管理します。

- CLDC: `cldc/build/javacall_rp2350/`、`javacall_esp32s3/`、`javacall_c_linux/`、
  `javacall_vita/`
- PCSL: `pcsl/types/javacall_*_gcc/` と `pcsl/makefiles/platforms/`
- Windows (MSVC): 上流の `javacall_i386_vc` 構成と `javacall/implementation/win32/` への互換変更
- Windows (MinGW): `cldc/build/javacall_i386_mingw/`、
  `javacall/configuration/windows-mingw/`、`javacall/implementation/win32_mingw/`。
  MSVC 版とは別物で、両方必要です ── 前者は上流 javacall を使う `runMidlet.exe` のため、
  後者は本プロジェクト自身の `javacall/implementation/` を使う libretro コアのためです
- microMIDP共有移植層: `javacall/implementation/common/`、`midp/`、`jsr135_mmapi/`

新しいターゲットを追加する場合は [移植ガイド](PORTING.md) を参照してください。

## 履歴の境界

- phoneME履歴の基準: `5a13f65cff07b2211b7b867c51ada4bb9c7d4f32`
- 移行元microMIDP `main`: `e5c451b2bcb58ca44549f7b3e5d233250cf022be`
- 旧microMIDP履歴は削除せず、切替前の保全refとGitHubのコミット・PRで参照できる状態を維持する

このページは現在のソース配置と変更の入口を示します。動作確認の現在値は
[STATUS.md](STATUS.md)、過去時点の判断は対象コミットとPRを参照してください。

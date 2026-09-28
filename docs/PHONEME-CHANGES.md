# phoneME ソースの変更

phoneME の基点は `5a13f65cff07b2211b7b867c51ada4bb9c7d4f32` です。phoneME の VM、クラスライブラリ、
preverifier はこのツリーで直接管理し、別 checkout へパッチを適用する工程はありません。

## 変更の責務

| 領域 | 主な場所 | 変更時に確認すること |
|---|---|---|
| VM とオブジェクトモデル | `cldc/src/`, `cldc/build/` | ホスト用生成器とターゲット用ライブラリの ABI |
| Java クラスライブラリと AMS | `midp/src/`, `midp/build/` | preverify、suite のライフサイクル、AMS の起動 |
| preverifier | `preverifier/` | JDK 8、対象ホストでの実行 |
| 共通のネイティブ機能 | `javacall/implementation/common/`, `pcsl/` | Linux、Windows、マイコン間の共有範囲 |
| ターゲット設定 | `javacall/configuration/`, `cldc/build/javacall_*` | CFLAGS、ツールチェーン、`arch = c` の選択 |
| JSR-135 | `javacall/implementation/jsr135_mmapi/` | 音声、RAM、フラッシュ書き込みとの組み合わせ |

## 現在の変更点

- 64-bit ホスト、ARM/AArch64 ホスト、現行の C コンパイラでホスト用生成器を動かせるようにする。
- ターゲット設定の CFLAGS を MIDP/CLDC の生成器とライブラリへ渡す。
- slave mode で、次に起動する suite と正常終了の状態を保持する。
- i386 アセンブラ、Windows MSVC/MinGW の ABI と実行ファイル形式を設定から選択する。
- `microMIDP:` コメントで、上流 phoneME と異なる理由をソースの近くに記録する。

ターゲット固有の配置は次のとおりです。

- CLDC: `cldc/build/javacall_rp2350/`, `javacall_esp32s3/`, `javacall_c_linux/`, `javacall_vita/`
- PCSL: `pcsl/types/javacall_*_gcc/`, `pcsl/makefiles/platforms/`
- Windows MSVC: `javacall_i386_vc` と `javacall/implementation/win32/`
- Windows MinGW: `cldc/build/javacall_i386_mingw/`、`javacall/configuration/windows-mingw/`、
  `javacall/implementation/win32_mingw/`
- 共通移植層: `javacall/implementation/common/`、`midp/`、`jsr135_mmapi/`

新しいターゲットや機能を追加する場合は [PORTING.md](PORTING.md) を先に確認します。
実機と ABI の対応範囲は [STATUS.md](STATUS.md)、メモリ条件は [MEMORY.md](MEMORY.md) を基準にします。

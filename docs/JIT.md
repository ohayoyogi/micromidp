# JIT の対応範囲

RP2350、ESP32-S3、Linux、PS Vita の構成は CLDC の C インタプリタ（`arch = c`）でビルドし、
各構成の設定で `ENABLE_COMPILER := false` を指定しています。これらの VM には JIT が含まれません。

Windows 版（`javacall_i386_vc`）は i386 の VM で、動的コンパイラを含みます。
配布パッケージの起動スクリプトが実行時に `-int` を付け、インタプリタで動かします。

## phoneME のバックエンド

phoneME には `cldc/src/vm/cpu/` の ARM、Thumb-2、Thumb、i386 の compiler backend が含まれます。
`c` backend は interpreter stub です。ESP32-S3 の Xtensa 用 backend はありません。

したがって、JIT を有効にするには compiler backend の選択、target の命令キャッシュフック、
生成コード用のメモリ領域をまとめて実装・検証する必要があります。`ENABLE_COMPILER` の変更だけでは
JIT は有効になりません。

## メモリと検証条件

生成コード領域は Java heap と別の固定領域ではなく、VM のメモリ構成と競合します。RP2350 の
小さい SRAM 構成では、[MEMORY.md](MEMORY.md) の heap 下限と同時に評価してください。

JIT を調査する場合は、次を個別に確認します。

1. 対象 backend で romgen と VM がビルドできること。
2. `javacall_os_flush_icache()` が対象 CPU の仕様に合うこと。
3. compiler area を含む heap 使用量が、対象 MIDlet の下限を満たすこと。
4. `bench.jar` の CPU 測定、起動、描画、入力、保存を別々に検証すること。

現時点で JIT の有効化を配布構成へ追加する計画や性能保証はありません。

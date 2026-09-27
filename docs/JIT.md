# JIT の対応範囲

現在の配布構成は CLDC の C interpreter (`arch = c`) としてビルドし、JIT を使用しません。
各 target configuration では `ENABLE_COMPILER := false` を設定しています。Windows 配布物も
起動スクリプトで `-int` を明示します。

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

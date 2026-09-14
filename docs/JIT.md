# JIT は使えるか

**コードベースで確認した結論: RP2350 と PS Vita には可能性があり、ESP32-S3 には無い。**
ただし**どちらも「設定を変えるだけ」ではない。**

最終確認: 2026-08-29。数字はすべて、このリポジトリで直接管理する phoneME ソースを読んだ実測。

## phoneME は JIT を持っている

`cldc/src/vm/cpu/<arch>/CodeGenerator_<arch>.cpp` の行数がそのまま実体の有無を示します。

| arch | CodeGenerator | 対応する CPU |
|---|---|---|
| `arm` | **6,130 行** | ARMv7-A ── **PS Vita（Cortex-A9）** |
| `thumb2` | **4,117 行** | Thumb-2 ── **RP2350（Cortex-M33）** |
| `thumb` | 3,273 行 | 旧 Thumb |
| `i386` | 2,735 行 | x86 |
| **`c`** | **27 行（スタブ）** | **私たちが使っている構成** |

**私たちは全ターゲットで `arch = c` を選び、`ENABLE_COMPILER := false` にしています**
（`cldc/build/javacall_*/*.cfg`）。**JIT が無いのは移植の都合であって、
phoneME に無いからではありません。**

**ESP32-S3 は Xtensa なのでバックエンドが存在せず、誰も書きません。** ここは打ち止めです。

## Cortex-M33 で thumb2 バックエンドは使えるか

**吐かれるコードは問題ありません。** 特権命令や A プロファイル専用命令
（`cps` / `mcr` / `mrc` / `rfe` / `srs` / `ldrex` / `strex`）を検索すると、
**すべて `Disassembler_thumb2.cpp`（デバッグ用の逆アセンブラ）にしかありません。**
**`CodeGenerator_thumb2.cpp` の出現回数は 0。**

例外は 1 つだけ、`SharedStubs_thumb2.cpp` の CP15 キャッシュ操作
（`generate_brute_force_icache_flush`）です。**M プロファイルに CP15 はありません。**

**ただしこれは使われません。** 実際の経路は移植インタフェースを通ります:

```c
void CompiledMethod::flush_icache() {
  OsMisc_flush_icache(entry(), size());     /* ← 移植層のフック */
}
```

`os/javacall/OsMisc_javacall.cpp` はそれを `javacall_os_flush_icache()` に流すので、
**機種ごとに正しいものを書けます。** RP2350 の M33 は SRAM に対する命令キャッシュを
持たないので、`DSB` / `ISB` で足りる見込みです（未検証）。

## 代償はメモリ

**JIT のコード領域は Java ヒープの中から取られます**（`ObjectHeap.cpp`、
`_compiler_area_start = inline_allocation_end`）。**別枠ではありません。**

| | |
|---|---|
| RP2350 の現状 | ヒープ 256KB / SRAM 520KB 中 478KB 使用、**残り 43KB** |
| Vita | 256MB。**問題にならない** |

**RP2350 で JIT を入れるなら、ヒープを削るか画面を小さくするかの判断が要ります。**
実測済みのヒープ床（最小級 MIDlet 192KB、StarRaid 256KB）を下回れません。

## 効果の見込み

**このプロジェクトで一度測っています**（miniJVM + sljit、`docs/` の旧計測）:

| | |
|---|---|
| ロジック（インタプリタ単体） | **6.8 倍** |
| 起動時間 | **6%**（750→800ms、むしろ悪化） |

**JIT はロジック専用のレバーです。** ベンチの `CPU` 行が上がり、
起動や描画はほぼ変わりません。**現在 ESP32-S3 の CPU が 2.0fps** なので、
同種の倍率が出れば 13fps 相当 ── **体感が変わる領域です。**

## 既知の障害

**Vita 向けに `linux_arm`（アセンブリインタプリタ + JIT）を建てようとして、
romgen が romize 中にクラッシュした記録があります。** `linux_c` は通るので、
**アセンブリインタプリタか GP テーブル側**が疑わしい、というところで止まっています。

**JIT を評価するにはここを通す必要があります。** `arch = c` のままでは
CodeGenerator がスタブなので、`ENABLE_COMPILER := true` にしても何も起きません。

## 順序

1. **まず `arch = arm` / `thumb2` で VM が建つこと**（＝ romgen のクラッシュを解く）。
   ここが本丸で、JIT の有無はその後の 1 行
2. `javacall_os_flush_icache` を機種ごとに実装
3. コード領域のぶんヒープを再配分
4. `bench.jar` の **CPU 行**で効果を測る。他の行は動かないはず

**1 が終わるまで 2〜4 は意味がありません。**

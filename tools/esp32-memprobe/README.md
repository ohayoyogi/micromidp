# メモリプローブ（esp32-memprobe）

対象の ESP32 系基板で microMIDP の VM が成立するかを測定するための軽量診断ファームウェアです（phoneME 本体は含みません）。

```sh
esptool.py --chip esp32 write_flash 0x0 out/esp32-memprobe.bin
# シリアルモニタ（115200 bps）を開くと約 1.5 秒後に結果を表示
```

## 用途と背景

カタログ上の総 SRAM 容量と、CLDC HI が必要とするプール容量は直接比較できません。

- 初代 ESP32 の SRAM 520 KB のうち 192 KB は命令バス専用の IRAM であり、Java ヒープを置けません。
- 残る DRAM（200 KB）と D/IRAM（128 KB）は別ヒープとして管理され、物理的に隣接していても結合されません。
- CLDC HI は Java ヒープ用プールを 1 回の連続確保で要求します（[MEMORY.md](../../docs/MEMORY.md)）。

そのため、成否を決めるのは空き合計ではなく「1 回で確保できる最大連続ブロック」であり、このプローブはその実測値を報告します。

## 出力の読み方

出力の `largest single block` を基準に判定します（`free` の合計が大きくても、複数ヒープに分断されていれば VM プールを確保できません）。

| 区分 | 必要な単一確保サイズ |
|---|---|
| 最小級の MIDlet | 224 KB（Java ヒープ 192 KB ＋ 32 KB） |
| StarRaid | 288 KB（Java ヒープ 256 KB ＋ 32 KB） |

これとは別にフレームバッファ（128×128 で 32 KB、176×220 で 77 KB）が C ヒープから確保されます。
PSRAM 搭載機ではプールを PSRAM から確保できるため、内蔵 SRAM の分断は問題になりません（`PSRAM: none` と出た場合は PSRAM なしのモジュールです）。

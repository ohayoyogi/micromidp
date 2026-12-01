#!/usr/bin/env bash
#
# What one target has and another does not.
#
# WHY THIS EXISTS
#
# Five times in one day a fix landed on one target and not the other, and each was found
# by tripping over it rather than by looking: VKVM_PANEL validated on the ESP32-S3 and
# silently defaulting on the RP2350, VKVM_SCREEN settable on one, the backlight guard
# written on one, the build options named differently, key presses logged on one.
#
# None of those were hard. They were invisible, which is a different problem and needs a
# different tool. Sharing code prevents the ones that CAN be shared (see
# targets/common/); this catches the rest -- and the rest is permanent, because a Pico SDK
# option and an ESP-IDF option can never be the same line of code.
#
# NOT A TEST. It cannot know which asymmetries are wrong: PSRAM bring-up belongs to the
# RP2350 and littlefs does not exist on the ESP32-S3. It prints the differences and leaves
# the judgement where it belongs. The allowlist below records the ones already judged, so
# that the output stays short enough to read -- an unread report is the same as no report.
#
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RP="$HERE/targets/rp2350"
ESP="$HERE/targets/esp32s3"

#
# Judged already, and judged as correct. One per line, with the reason -- a bare list
# would rot into "things somebody once silenced".
#
KNOWN_RP2350='
vkvm_psram_init     the SDK ships no PSRAM bring-up; ESP-IDF does it itself
vkvm_psram_size     same
vkvm_fs_mount       littlefs. The ESP32-S3 uses SPIFFS through ESP-IDF
vkvm_fs_list        same
vkvm_fs_report      same
vkvm_pinwalk        a diagnostic for one board with a suspected short
vkvm_platform_sleep_ms  ESP-IDF supplies this through FreeRTOS
VKVM_PSRAM_DIV      RP2350 only: the QMI clock divider
VKVM_FLASH_KB       RP2350 only: the .uf2 has to know
VKVM_FS_KB          RP2350 only: littlefs geometry
VKVM_HEAP_IN_PSRAM  RP2350 only: on the ESP32-S3 the allocator decides
VKVM_MSS_RAM        RP2350 only: places micro-smaf-synth tables/loops in SRAM to avoid XIP cache misses
VKVM_PIN_WALK       see vkvm_pinwalk
'
KNOWN_ESP32S3='
VKVM_PANEL_MHZ      the RP2350 has PANEL_BAUD as a define; SEE THE NOTE BELOW
VKVM_PANEL_TEST     needs a whole spare frame buffer; 150KB the RP2350 has not got
VKVM_PIN_LCD_BL     the RP2350 dims its backlight with PWM, so it has VKVM_BL_LEVEL
VKVM_FORCE_INSTALL  reflashing the RP2350 .uf2 erases the filesystem anyway
'

blue()  { printf '\033[1m%s\033[0m\n' "$1"; }
known() { echo "$1" | awk -v k="$2" '$1 == k {found=1} END {exit !found}'; }

difference() {
    local what="$1" a="$2" b="$3" ka="$4" kb="$5" line found=0
    blue "== $what"
    while read -r line; do
        [ -n "$line" ] || continue
        if known "$ka" "$line"; then continue; fi
        printf '   rp2350 only:   %s\n' "$line"; found=1
    done < <(comm -23 "$a" "$b")
    while read -r line; do
        [ -n "$line" ] || continue
        if known "$kb" "$line"; then continue; fi
        printf '   esp32s3 only:  %s\n' "$line"; found=1
    done < <(comm -13 "$a" "$b")
    [ "$found" = 1 ] || echo "   (差は無い、または全て既知)"
    echo
}

W=$(mktemp -d); trap 'rm -rf "$W"' EXIT

#
# 1. Build options. The asymmetry that bit hardest, because a missing one is not an error
#    anywhere -- it is an option nobody can pass.
#
grep -hoE "VKVM_[A-Z0-9_]+" "$RP/CMakeLists.txt" "$RP"/boards/*.cmake 2>/dev/null |
    grep -vE "VKVM_PANEL_(ILI|ST)" | sort -u > "$W/opt-rp"
grep -hoE "VKVM_[A-Z0-9_]+" "$ESP/main/CMakeLists.txt" "$ESP/CMakeLists.txt" 2>/dev/null |
    grep -vE "VKVM_PANEL_(ILI|ST)" | sort -u > "$W/opt-esp"
difference "ビルドオプション" "$W/opt-rp" "$W/opt-esp" "$KNOWN_RP2350" "$KNOWN_ESP32S3"

#
# 2. Exported functions. A target that defines one the other does not is either doing
#    something only it can do, or is the one that got the fix.
#
for pair in "rp2350:$RP/src" "esp32s3:$ESP/main"; do
    grep -hoE "^(void|int|long|unsigned|size_t|javacall_result) +vkvm_[a-z0-9_]+" \
        "${pair#*:}"/*.c 2>/dev/null | awk '{print $NF}' | sort -u > "$W/sym-${pair%%:*}"
done
difference "エクスポートしている vkvm_* 関数" "$W/sym-rp2350" "$W/sym-esp32s3" \
           "$KNOWN_RP2350" "$KNOWN_ESP32S3"

#
# 3. Diagnostics.
#
# The one that would have been hardest to find by reading: the ESP32-S3 did not log GPIO
# key presses at all, while docs/SETUP.md told the reader to expect it. A document can be
# wrong about a machine for months and nothing complains.
#
for pair in "rp2350:$RP/src" "esp32s3:$ESP/main"; do
    grep -hoE '\[vkvm\] [a-z]+[: ]' "${pair#*:}"/*.c 2>/dev/null |
        sed 's/[: ]$//' | sort -u > "$W/log-${pair%%:*}"
done
difference "診断ログの種類" "$W/log-rp2350" "$W/log-esp32s3" "$KNOWN_RP2350" "$KNOWN_ESP32S3"

#
# 4. Preprocessor balance.
#
# See scripts/lib/check-ppbalance.py for why. Short version: an unclosed #else broke a
# build while the output I was reading said it had passed. Costs nothing, so it runs on
# every file every time.
#
blue "== #if / #endif の均衡"
python3 "$HERE/scripts/lib/check-ppbalance.py" "$HERE" || true
echo

cat <<'NOTE'
読みかた:

  ビルドオプション   片方にしか無いものは「その機種に無い機能」か「入れ忘れ」のどちらか。
                     機種固有なら上の KNOWN_* に理由つきで足すこと。

  vkvm_* 関数        targets/common/ に上げられるものは上げる。上げられないものが
                     ここに並ぶのは正常。

  診断ログ           これが揃っていないと、同じ症状が機種によって違う見えかたをする。
                     ドキュメントは 1 つなので、揃っていないと必ずどちらかが嘘になる。

共通化できたものは targets/common/ にある（vkvm_ams.c / keys_gpio.c / keypad.c）。
このスクリプトが見ているのは「共通化できない残り」。
NOTE

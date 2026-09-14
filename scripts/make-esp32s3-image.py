#!/usr/bin/env python3
"""
Merge the ESP32-S3 images into one 4MB file.

ESP-IDF flashes four separate images at four offsets, which is fine at a desk with idf.py
and awkward for anyone else -- getting one offset wrong writes over a partition and the
board fails somewhere unrelated. This produces a single file covering the whole part, so
there is one address to get right and it is zero.

    esptool.py --chip esp32s3 write_flash 0x0 micromidp-esp32s3-zero-4MB.bin

Erased flash reads 0xff, so the gaps between partitions are filled with it rather than
with zeros -- a zeroed gap is not the same as an unwritten one to code that checks.
"""
import sys, os
#
# The storage offset and the flash size come from the build rather than from here: they
# differ per board (4MB on an S3-Zero, 16MB on a YD-ESP32-23) and a hardcoded pair would
# quietly truncate the larger one.
#
base = sys.argv[1]; out = sys.argv[2]

#
# REFUSE TO PACKAGE A BUILD THAT DID NOT HAPPEN.
#
# A failed link leaves the previous micromidp_esp32s3.bin sitting in the build directory,
# and this script was happy to wrap it up and hand it over. That shipped an image
# described as containing changes it did not contain, and the hardware test that followed
# measured the wrong binary -- which is worse than no test, because it produced a
# confident wrong answer.
#
# The .elf is the tell: ninja deletes it when the link fails, so its absence means the
# .bin beside it is from an earlier run. Compared by mtime as well, in case a stale elf
# survives some other way.
#
elf = os.path.join(base, 'micromidp_esp32s3.elf')
app = os.path.join(base, 'micromidp_esp32s3.bin')
if not os.path.exists(elf):
    sys.exit("%s is missing -- the link failed, so %s is from an earlier build. "
             "Fix the build; do not ship this." % (elf, app))
if os.path.exists(app) and os.path.getmtime(app) < os.path.getmtime(elf) - 1:
    sys.exit("%s is older than %s -- stale. Fix the build; do not ship this."
             % (app, elf))
flash_args = open(os.path.join(base, 'flash_args')).read().split()
size = {'4MB': 0x400000, '8MB': 0x800000, '16MB': 0x1000000}[
    flash_args[flash_args.index('--flash_size') + 1]]
parts = []
it = iter(flash_args)
for tok in it:
    if tok.startswith('0x'):
        parts.append((int(tok, 16), next(it)))
img = bytearray(b'\xff' * size)
for off, f in parts:
    d = open(os.path.join(base, f), 'rb').read()
    assert off + len(d) <= len(img), '%s does not fit at 0x%x' % (f, off)
    img[off:off+len(d)] = d
    print('  0x%06x  %-32s %8d B' % (off, f, len(d)))
#
# Truncated to the last byte anything writes, not padded to the flash size.
#
# esptool writes only what the file contains, so trailing 0xff is pure transfer. On a
# 16MB part with 4MB allocated that is twelve megabytes of nothing.
#
end = max(off + os.path.getsize(os.path.join(base, f)) for off, f in parts)
end = (end + 0xfff) & ~0xfff
open(out, 'wb').write(img[:end])
print("%s (%d bytes, flash is %d MB)" % (out, end, size // (1024 * 1024)))

#!/usr/bin/env python3
"""
Merge the program and the filesystem into one .uf2.

WHY THEY CANNOT BE TWO FILES

Measured on hardware, twice, and the two failures have one explanation: whichever file was
written last was the only one that survived.

    filesystem, then program  ->  the board ran and its filesystem was empty
    program, then filesystem  ->  the filesystem was there and the board did not boot

That is what a boot ROM does when it erases the whole flash before each UF2 download, which
the RP2350's does when the part carries no partition table to tell it otherwise. Two
downloads can therefore never coexist, whatever family ID they carry -- the first attempt
blamed the family, corrected it, and got the same result from the other side.

So: one download, covering both regions. The UF2 format is a list of (address, 256 bytes)
with no notion of an "image", so appending the filesystem's blocks to the program's is
simply a longer list. The program's own header still sits at the start of flash, which is
what the ROM boots from; the filesystem is just bytes at 0x10300000 that nothing but this
firmware knows the meaning of.

The cost is that reflashing the program erases the filesystem with it -- installed suites
and their save data included. A partition table would fix that, and needs picotool and a
step this project has not needed yet.
"""

import struct
import sys

MAGIC0, MAGIC1, MAGIC_END = 0x0A324655, 0x9E5D5157, 0x0AB16F30
FLAG_FAMILY = 0x00002000
PAYLOAD = 256
BLOCK = 512


def read_uf2(path):
    """Return [(raw_block, address, payload_bytes, family)] from a .uf2."""
    raw = open(path, 'rb').read()
    if len(raw) % BLOCK:
        raise SystemExit("%s: truncated UF2 block" % path)
    out = []
    for i in range(len(raw) // BLOCK):
        b = raw[i * BLOCK:(i + 1) * BLOCK]
        m0, m1, flags, addr, size, no, total, fam = struct.unpack('<IIIIIIII', b[:32])
        if m0 != MAGIC0 or m1 != MAGIC1:
            raise SystemExit("%s: block %d is not a UF2 block" % (path, i))
        if size > 476 or 32 + size > 508:
            raise SystemExit("%s: block %d has invalid payload size" % (path, i))
        if struct.unpack_from('<I', b, 508)[0] != MAGIC_END:
            raise SystemExit("%s: block %d has invalid end magic" % (path, i))
        out.append((b, addr, b[32:32 + size], fam))
    return out


def main():
    if len(sys.argv) != 5:
        raise SystemExit("usage: 78-merge-rp2350-uf2.py <program.uf2> <fs.img> "
                         "<fs-address> <out.uf2>")
    prog, img_path, fs_addr, dst = sys.argv[1], sys.argv[2], int(sys.argv[3], 0), sys.argv[4]

    blocks = read_uf2(prog)

    #
    # ABSOLUTE, stated rather than borrowed.
    #
    # This used to be blocks[0][2] -- the family of the PROGRAM's first block -- which is
    # not a property of the filesystem at all, and which turns out to differ between
    # boards. On the verified Waveshare board the program's first block happens to be a
    # 256-byte ABSOLUTE-family block at 0x10FFFF00, so the filesystem inherited ABSOLUTE,
    # and that is the combination that has run on hardware. A board whose program has no
    # such block -- the RP2350B-MINI-A, built with PICO_BOARD=none -- inherited
    # RP2350_ARM_S instead. Same script, same command, a different kind of image per board,
    # for no reason anyone chose.
    #
    # ABSOLUTE is also what these blocks ARE: bytes at a fixed flash address, not a program
    # image. The program's own blocks keep whatever family they were built with; only the
    # appended ones are named here.
    #
    # The verified board's output is unchanged by this -- it was already ABSOLUTE.
    #
    family = 0xe48bff57         # ABSOLUTE_FAMILY_ID, boot/uf2.h

    img = open(img_path, 'rb').read()
    for i in range(0, len(img), PAYLOAD):
        blocks.append((None, fs_addr + i, img[i:i + PAYLOAD].ljust(PAYLOAD, b'\xff'), family))

    #
    # Renumbered, because blockNo and numBlocks are how the ROM knows the download is
    # complete. Leaving the program's original numbering in place would have it stop after
    # the program's own count and ignore everything after it -- silently, since a UF2 that
    # ends early is indistinguishable from one that was meant to be that long.
    #
    out = bytearray()
    total = len(blocks)
    for i, (raw, addr, data, fam) in enumerate(blocks):
        if raw is not None:
            # Preserve flags, file-size/family field, extension tags and all padding.
            # Only block number and total count change when the filesystem is appended.
            block = bytearray(raw)
            struct.pack_into('<II', block, 20, i, total)
            out += block
        else:
            out += struct.pack('<IIIIIIII', MAGIC0, MAGIC1, FLAG_FAMILY,
                               addr, len(data), i, total, fam)
            out += data.ljust(476, b'\x00')
            out += struct.pack('<I', MAGIC_END)
    open(dst, 'wb').write(out)

    prog_blocks = total - (len(img) + PAYLOAD - 1) // PAYLOAD
    print("  program    %5d blocks" % prog_blocks)
    print("  filesystem %5d blocks at 0x%08X" % (total - prog_blocks, fs_addr))
    print("  -> %s (%d bytes, family 0x%08X)" % (dst, len(out), family))


if __name__ == '__main__':
    main()

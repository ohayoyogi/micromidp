#!/usr/bin/env python3
"""Generate the immutable vkvm_font_bitmap pack from vendored BDF inputs."""
import argparse, gzip, hashlib, json
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]; SOURCES = ROOT / "fonts/sources"
PROFILES = {"compact": (10, 12, 14), "standard": (12, 14, 16), "roomy": (12, 16, 24)}
SETS = ("ascii-kana", "custom-utf8", "jis1", "jis0208", "full-jis0208")
CUSTOM = "日本語表示テスト漢字かなカナ。、「」！？ー・０１２３４５６７８９ＡＢＣ"

@dataclass(frozen=True)
class Glyph:
    width: int; height: int; xoff: int; yoff: int; advance: int; rows: tuple

def parse_bdf(path):
    opener = gzip.open if path.suffix == ".gz" else open
    with opener(path, "rt", encoding="utf-8") as f: lines = f.read().splitlines()
    asc = desc = None
    for line in lines:
        if line.startswith("FONT_ASCENT "): asc = int(line.split()[1])
        elif line.startswith("FONT_DESCENT "): desc = int(line.split()[1])
    if asc is None or desc is None: raise ValueError(f"{path}: missing metrics")
    out = {}; i = 0
    while i < len(lines):
        if not lines[i].startswith("STARTCHAR "): i += 1; continue
        fields = {}; i += 1
        while i < len(lines) and lines[i] != "BITMAP":
            p = lines[i].split()
            if p and p[0] in ("ENCODING", "DWIDTH", "BBX"): fields[p[0]] = tuple(map(int, p[1:]))
            i += 1
        enc = fields.get("ENCODING", (None,))[0]; dw = fields.get("DWIDTH", (0,))[0]; bb = fields.get("BBX")
        if enc is None or bb is None: raise ValueError(f"{path}: incomplete glyph")
        w, h, xo, yo = bb; i += 1; rows = []
        while i < len(lines) and not lines[i].startswith("ENDCHAR"):
            raw = lines[i].strip()
            if set(raw) <= {".", "@"}:
                if len(raw) < w or raw[w:].strip("."): raise ValueError(f"{path}: bad padding")
                rows.append(int(raw[:w].replace(".", "0").replace("@", "1"), 2) if w else 0)
            else:
                n = len(raw) * 4
                if n < w: raise ValueError(f"{path}: row narrower than BBX")
                rows.append(int(raw, 16) >> (n - w))
            i += 1
        if len(rows) != h: raise ValueError(f"{path}: BBX height mismatch")
        out[enc] = Glyph(w, h, xo, yo, dw, tuple(rows)); i += 1
    return out, asc, desc

def _jis(k):
    try: return ord(bytes(((k >> 8) | 128, (k & 255) | 128)).decode("euc_jp"))
    except (UnicodeDecodeError, ValueError): return -1

def load_strike(size):
    if size == 10: paths = (SOURCES/"mplus/mplus_j10r.bdf.gz", SOURCES/"mplus/mplus_j10r-iso-W5.bdf.gz", SOURCES/"mplus/mplus_j10r-jisx0201.bdf.gz")
    else:
        b = SOURCES / "shinonome" / str(size); paths = (b/"kanjic/font_src.bit.gz", b/"latin1/font_src.bit.gz", b/"hankaku/font_src_diff.bit.gz")
    full, latin, kana = [parse_bdf(p) for p in paths]
    def convert(item, kind):
        src, a, d = item; result = {}
        for k, g in src.items():
            cp = k if kind == "ascii" else (0xff61 + k - 0xa1 if kind == "kana" else _jis(k))
            if cp >= 0: result[cp] = g
        return result, a, d
    j, a, d = convert(full, "jis"); asc, _, _ = convert(latin, "ascii"); kn, _, _ = convert(kana, "kana")
    return j, asc, kn, a, d, paths

def _full_set(name, j):
    if name == "ascii-kana": return []
    if name == "custom-utf8": return sorted(set(map(ord, CUSTOM)))
    keys = sorted(j)
    if name == "jis1":
        keys = sorted(x for x in keys if (lambda b: len(b) == 2 and 0x21 <= b[0] - 0x80 <= 0x4f)(chr(x).encode("euc_jp")))
        if len(keys) != 3489: raise ValueError(f"expected 3489 JIS level-1 glyphs, got {len(keys)}")
    if name == "jis0208" and len(keys) != 6879: raise ValueError(f"expected 6879 JIS glyphs, got {len(keys)}")
    return keys

def _require(cps, source):
    missing = [f"U+{x:04X}" for x in cps if x not in source]
    if missing: raise ValueError("missing requested glyphs: " + ", ".join(missing[:8]))

def _bits(glyphs, cps, cell, height, asc, advance):
    stride = (cell + 7) // 8; data = bytearray(); widths = []
    for cp in cps:
        g = glyphs[cp]; widths.append(g.advance or advance)
        if g.advance <= 0 or g.advance > cell: raise ValueError(f"U+{cp:04X}: invalid advance {g.advance} for cell {cell}")
        top = asc - (g.yoff + g.height); rows = {top + n: r for n, r in enumerate(g.rows)}
        for y in range(height):
            r = rows.get(y, 0); out = 0
            for x in range(g.width):
                if not (r & (1 << (g.width - 1 - x))): continue
                px = g.xoff + x; py = y
                if not (0 <= px < cell and 0 <= py < height):
                    raise ValueError(f"U+{cp:04X}: ink outside normalized cell")
                out |= 1 << (stride * 8 - 1 - px)
            data.extend(out.to_bytes(stride, "big"))
    return bytes(data), stride, widths

def generate(output, profile, set_name, text=None):
    label = set_name
    set_name = "jis0208" if set_name == "full-jis0208" else set_name
    if profile not in PROFILES: raise ValueError(f"unknown profile {profile}")
    if text is not None:
        if set_name != "custom-utf8": raise ValueError("--text/--text-file requires --set custom-utf8")
        text = text.lstrip("\ufeff").replace("\r", "\n").replace("\t", " ")
        text = "".join(c for c in text if c != "\n")
        if any(ord(c) < 0x20 for c in text) or any(0xD800 <= ord(c) <= 0xDFFF for c in text): raise ValueError("control or surrogate in text")
        if any(ord(c) > 0xffff for c in text): raise ValueError("non-BMP code point")
        requested = sorted(set(map(ord, text)))
    sizes = PROFILES[profile]; packs = {}; source_ids = {}
    for native in sorted(set(12 if x == 24 else x for x in sizes)):
        full, ascii_g, kana, asc, desc, paths = load_strike(native)
        cps = _full_set(set_name, full)
        if text is not None: cps = [x for x in requested if not 32 <= x < 127 and not 0xff61 <= x < 0xffa0]
        _require(cps, full); _require(range(32, 127), ascii_g); _require(range(0xff61, 0xffa0), kana)
        height = asc + desc; fb, fs, fa = _bits(full, cps, native, height, asc, native)
        hb, hs, ha = _bits(ascii_g, range(32, 127), max(g.width for g in ascii_g.values()), height, asc, 0)
        kb, ks, ka = _bits(kana, range(0xff61, 0xffa0), max(g.width for g in kana.values()), height, asc, 0)
        packs[native] = (height, asc, desc, fb, fs, fa, hb, hs, ha, kb, ks, ka)
        source_ids[str(native)] = {str(p.relative_to(ROOT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in paths}
    output.mkdir(parents=True, exist_ok=True); stem = f"japanese_{profile}_{label}"
    ref = packs[12 if 12 in packs else sizes[0]]; cps = _full_set(set_name, load_strike(12 if 12 in packs else sizes[0])[0]) if text is None else [x for x in requested if not 32 <= x < 127 and not 0xff61 <= x < 0xffa0]
    coverage_sha = hashlib.sha256(",".join(f"U+{x:04X}" for x in cps).encode()).hexdigest()
    generator_sha = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    metadata = {"profile": profile, "set": label, "codepoints": len(cps), "coverage_sha256": coverage_sha, "source_commits": {"pixelmplus": "d89b95f04eeb95bf98bb09cb9234a2f99d186df5", "shinonome": "053b21e0a11ef5799c1ea3cefc374763add80617"}, "generator_sha256": generator_sha, "source_ids": source_ids, "strikes": [{"size": s, "source_size": 12 if s == 24 else s, "scale": 2 if s == 24 else 1} for s in sizes]}
    (output/(stem+".json")).write_text(json.dumps(metadata, sort_keys=True, indent=2) + "\n", encoding="utf-8")
    cp_init = ",".join(f"0x{x:04x}" for x in cps) or "0"
    h = ["/* Generated by tools/japanese_font_generator.py. */", '#include "vkvm_font_bitmap.h"', "#define VKVM_JP_COUNT %d" % len(cps), "#define VKVM_JP_ASCII_COUNT 95", "#define VKVM_JP_KANA_COUNT 63", "static const unsigned short vkvm_jp_codepoints[] = {" + cp_init + "};", "static const unsigned short vkvm_jp_full_index[] = {" + (",".join(map(str, range(len(cps)))) or "0") + "};"]
    strike_names = {}
    for n, p in packs.items():
        height, asc, desc, fb, fs, fa, hb, hs, ha, kb, ks, ka = p; tag = str(n); strike_names[n] = f"vkvm_jp_strike_{tag}"
        for suffix, data in (("full", fb), ("half", hb), ("kana", kb)):
            h.append(f"static const unsigned char vkvm_jp_{tag}_{suffix}_bits[] = {{{','.join(f'0x{x:02x}' for x in data) or '0'}}};")
        h.append(f"static const vkvm_font_bitmap_strike {strike_names[n]} = {{{n},{height},{asc},{desc},{n},{max(ha) if ha else 0},{fs},{hs},vkvm_jp_{tag}_full_bits,vkvm_jp_{tag}_half_bits,vkvm_jp_{tag}_kana_bits,63}};")
    prof = []
    for s in sizes:
        src = 12 if s == 24 else s; p = packs[src]; prof.append(f"{{{s},{p[0] * (2 if s == 24 else 1)},&{strike_names[src]},{2 if s == 24 else 1}}}")
    h.append("static const vkvm_font_bitmap_profile vkvm_jp_profiles[] = {" + ",".join(prof) + "};")
    h.append(f"const vkvm_font_bitmap_pack vkvm_japanese_font = {{vkvm_jp_codepoints,{len(cps)},vkvm_jp_full_index,vkvm_jp_profiles,3,\"{profile}\"}};")
    (output/(stem+".h")).write_text("\n".join(h) + "\n", encoding="ascii")
    return metadata

def main(argv=None):
    p = argparse.ArgumentParser(); p.add_argument("--output-dir", type=Path, required=True); p.add_argument("--profile", choices=PROFILES, required=True); p.add_argument("--set", dest="set_name", choices=SETS, default="ascii-kana"); p.add_argument("--text-file", type=Path); p.add_argument("--text"); a = p.parse_args(argv)
    if a.text_file and a.text is not None: p.error("use only one of --text and --text-file")
    text = a.text if a.text is not None else (a.text_file.read_text(encoding="utf-8") if a.text_file else None)
    try: generate(a.output_dir, a.profile, a.set_name, text)
    except (OSError, ValueError) as exc: p.error(str(exc))
if __name__ == "__main__": main()

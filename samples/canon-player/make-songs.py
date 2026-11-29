#!/usr/bin/env python3
#
# Generates the songs CanonPlayer plays, next to this script, from the generators in
# micro-smaf-synth (MIT): the checkout named by MSS_DIR, or third_party/micro-smaf-synth, which
# scripts/fetch-micro-smaf-synth.sh fetches. This script never fetches it: a content build does not
# go to the network, nor run code that it has just downloaded.
#
# WHY GENERATED, AND NOT CHECKED IN
#
# A music file in a repository is a binary whose origin nobody can see, and "where did this come
# from" is a licensing question. These songs come from short scripts: the tune is the bass line and
# the three figures of Pachelbel's Canon in D (a work in the public domain), the arrangements are
# written in those scripts, and no other score or MIDI file is used. The generator is the provenance.
#
# WHAT IT WRITES
#
#   canon-ringtone.mid, canon-synthpop.mid, canon-lofi.mid, canon-rock.mid
#       Standard MIDI Files (format 0) of General MIDI programs: what any MIDP 2.0 phone plays through
#       MMAPI as audio/midi. The notes, programs, volumes, pans, expression and pitch bends of the
#       SMAF originals, one tick being the 4 ms of the SMAF time base.
#   canon-game.mmf
#       The SMAF original of the one song that cannot be a MIDI file: it carries eleven FM voices of its
#       own in Exclusive messages. SMAF is not part of MIDP 2.0; microMIDP plays it as an extension
#       (audio/mmf), and CanonPlayer offers it as such and survives a player that refuses it.
#
# If micro-smaf-synth is not there, nothing is written and the jar is built with
# no songs (CanonPlayer says so on its screen); the rest of the content build is not held up.
#
#   python3 make-songs.py
#
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
MSS_DIR = os.environ.get("MSS_DIR") or os.path.join(ROOT, "third_party", "micro-smaf-synth")
TOOLS = os.path.join(MSS_DIR, "tools")

# generator module -> the song it writes
SONGS = [("gen_canon_ringtone", "canon-ringtone"), ("gen_canon_synthpop", "canon-synthpop"),
         ("gen_canon_lofi", "canon-lofi"), ("gen_canon_rock", "canon-rock")]
SMAF_ONLY = [("gen_canon_game", "canon-game")]

DIVISION = 125      # ticks per quarter note ...
TEMPO_US = 500000   # ... at 500000 us per quarter: one tick is 4 ms, the time base of the SMAF files


def vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.append((n & 0x7F) | 0x80)
        n >>= 7
    return bytes(reversed(out))


def read_vlq(data, pos):
    n = 0
    while True:
        b = data[pos]
        pos += 1
        n = (n << 7) | (b & 0x7F)
        if not b & 0x80:
            return n, pos


def smf(events, end_tick):
    """A format 0 Standard MIDI File from the events of a generator's Song: (tick, order, bytes), where a
    note is 9n key velocity followed by its gate in ticks, and any other event is a complete channel message."""
    # A note-on for a key that still sounds cuts the old note in SMAF; in MIDI the old note's note-off would
    # cut the new one. So an old note ends where the next note of its key begins.
    starts = {}
    for tick, order, data in events:
        if data[0] & 0xF0 == 0x90 and len(data) > 3:
            starts.setdefault((data[0] & 15, data[1]), set()).add(tick)
    timed = []
    for tick, order, data in events:
        status = data[0] & 0xF0
        if status == 0x90 and len(data) > 3:
            gate, _ = read_vlq(data, 3)
            end = tick + max(1, gate)
            later = [t for t in starts[(data[0] & 15, data[1])] if tick < t < end]
            if later:
                end = min(later)
            timed.append((end, 0, bytes([0x80 | (data[0] & 15), data[1], 0])))   # the note-off sorts before a note-on
            timed.append((tick, 2, data[:3]))
        elif 0x80 <= status <= 0xE0:
            timed.append((tick, 1, data))
        else:
            raise ValueError("an event that is not a channel message: %r" % (data,))
    timed.sort(key=lambda e: (e[0], e[1]))
    body = vlq(0) + b"\xFF\x51\x03" + TEMPO_US.to_bytes(3, "big")
    now = 0
    for tick, _, data in timed:
        body += vlq(tick - now) + data
        now = tick
    body += vlq(max(end_tick, now) - now) + b"\xFF\x2F\x00"
    return b"MThd" + (6).to_bytes(4, "big") + (0).to_bytes(2, "big") + (1).to_bytes(2, "big") + \
        DIVISION.to_bytes(2, "big") + b"MTrk" + len(body).to_bytes(4, "big") + body


def main():
    if not os.path.isdir(TOOLS):
        print("    no micro-smaf-synth at %s (MSS_DIR, or scripts/fetch-micro-smaf-synth.sh): "
              "CanonPlayer gets no songs" % MSS_DIR)
        return 0
    sys.path.insert(0, TOOLS)
    sys.dont_write_bytecode = True
    import gen_canon_ringtone as ringtone

    captured = {}
    build = ringtone.Song.build

    def capture(self, end_tick):
        captured["song"], captured["end"] = self, end_tick
        return build(self, end_tick)

    ringtone.Song.build = capture
    saved_argv = sys.argv
    try:
        for module, name in SONGS + SMAF_ONLY:
            mmf = os.path.join(HERE, name + ".mmf") if (module, name) in SMAF_ONLY else os.devnull
            sys.argv = ["make-songs.py", mmf]
            __import__(module).main()
            if (module, name) in SMAF_ONLY:
                continue
            with open(os.path.join(HERE, name + ".mid"), "wb") as out:
                out.write(smf(captured["song"].ev, captured["end"]))
    finally:
        sys.argv = saved_argv
    return 0


if __name__ == "__main__":
    sys.exit(main())

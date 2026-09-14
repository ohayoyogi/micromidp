#!/usr/bin/env python3
#
# Generates demo.mid, the clip AudioTest plays.
#
# WHY THIS SCRIPT EXISTS RATHER THAN JUST THE .mid
#
# A MIDI file checked into a repository is a binary blob whose origin nobody can see, and
# "where did this music come from" is a licensing question, not a curiosity. Keeping the
# generator means the answer is in the tree: there is no third-party music here, and the
# file can be regenerated and diffed like anything else.
#
# The tune is eight bars of a C major scale figure written for this test -- deliberately
# the most ordinary thing possible, because it exists to exercise a synthesiser, not to be
# listened to. No part of it is transcribed from anything. It is covered by the project's
# own licence along with the rest of the repository.
#
# WHAT IT IS SHAPED TO EXERCISE
#
#   format 1, four tracks     the track merge, and the per-track running status
#   a tempo change mid-file   500000 then 375000 us/quarter, at bar 8
#   program changes           track 1 asks for program 0, track 2 for 33
#   channel 10 percussion     one-shot decay, and the kick's pitched thump
#   a real drum pattern       kick on 1 and 3, snare on 2 and 4, hats on eighths
#
# THE DRUM PATTERN MATTERS. An earlier version gated one drum on and off with no gap,
# which is legal MIDI and which the synthesiser rendered as a single unbroken noise voice
# for the length of the clip -- reported from hardware as "white noise". See docs/AUDIO.md.
#
#   python3 make-demo-mid.py        # writes demo.mid next to this script
#
import os
import struct


def vlq(n):
    """A MIDI variable-length quantity."""
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.insert(0, (n & 0x7F) | 0x80)
        n >>= 7
    return bytes(out)


def track(events):
    """(delta, [bytes]) pairs into an MTrk chunk, terminated by End of Track."""
    body = b"".join(vlq(d) + bytes(e) for d, e in events)
    body += vlq(0) + bytes([0xFF, 0x2F, 0x00])
    return b"MTrk" + struct.pack(">I", len(body)) + body


def tempo(us_per_quarter):
    return [0xFF, 0x51, 0x03] + list(struct.pack(">I", us_per_quarter)[1:])


DIV = 192       # ticks per quarter note
EIGHTH = DIV // 2

# Track 0: tempo only, with one change so the clip exercises a mid-file tempo event.
conductor = track([
    (0,       tempo(500000)),        # 120 bpm
    (DIV * 8, tempo(375000)),        # 160 bpm from bar 8
])

# Track 1: the tune. Durations are in eighths.
melody = [(0, [0xC0, 0])]            # program 0, which this synth renders as a triangle
for note, eighths in [(60, 4), (62, 4), (64, 4), (65, 4), (67, 8),
                      (65, 4), (64, 4), (62, 4), (60, 8),
                      (67, 4), (69, 4), (71, 4), (72, 8),
                      (71, 4), (69, 4), (67, 8), (64, 4), (60, 8)]:
    ticks = DIV * eighths // 8
    melody.append((0, [0x90, note, 100]))
    melody.append((ticks, [0x80, note, 0]))

# Track 2: a bass line, one note per bar.
bass = [(0, [0xC1, 33])]             # program 33, rendered as a square
for note in [36, 36, 43, 43, 41, 41, 38, 38]:
    bass.append((0, [0x91, note, 90]))
    bass.append((DIV, [0x81, note, 0]))

# Track 3: the kit. Three bars, which is about the length of the tune.
drums = []
for _bar in range(3):
    for eighth in range(8):
        hits = [42]                                   # closed hi-hat on every eighth
        if eighth in (0, 4):
            hits.append(36)                           # kick on 1 and 3
        if eighth in (2, 6):
            hits.append(38)                           # snare on 2 and 4
        for h in hits:
            drums.append((0, [0x99, h, 70 if h == 42 else 100]))
        for h in hits:
            # Released immediately: percussion is one-shot and the decay is the sound.
            drums.append((0, [0x89, h, 0]))
        drums.append((EIGHTH, [0xB9, 7, 100]))        # carries the delta to the next eighth

data = (b"MThd" + struct.pack(">IHHH", 6, 1, 4, DIV)
        + conductor + track(melody) + track(bass) + track(drums))

path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "demo.mid")
with open(path, "wb") as f:
    f.write(data)
print("%s  %d bytes" % (path, len(data)))

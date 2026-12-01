#!/usr/bin/env python3
"""Regenerate cp932_tables.inc from Python's cp932 codec.

Usage: scripts/gen-cp932-tables.py > midp/src/i18n/i18n_port/default/native/cp932_tables.inc
"""
import sys
NL,NT=60,188
def lead(i): return 0x81+i if i<31 else 0xE0+(i-31)
def trail(j): return 0x40+j if j<63 else 0x80+(j-63)
tab=[0]*(NL*NT); rev={}
for i in range(NL):
    for j in range(NT):
        try: s=bytes([lead(i),trail(j)]).decode('cp932')
        except UnicodeDecodeError: continue
        if len(s)!=1: continue
        u=ord(s)
        if u>0xFFFF: continue
        tab[i*NT+j]=u
        rev.setdefault(u,[]).append((lead(i)<<8)|trail(j))
keys=sorted(rev)
def emit(name,vals):
    out=["static const unsigned short %s[] = {"%name]
    for k in range(0,len(vals),16):
        out.append("    "+",".join("0x%04X"%v for v in vals[k:k+16])+",")
    out.append("};")
    return out
L=["/* Generated from Python's cp932 codec. Do not edit by hand. */","#define SJIS_NLEAD  60","#define SJIS_NTRAIL 188",""]
L+=emit("SJIS_TO_UNI",tab)+[""]+emit("UNI_KEYS",keys)+[""]+emit("UNI_TO_SJIS",[min(rev[k]) for k in keys])+[""]+["#define UNI_COUNT %d"%len(keys)]
print("\n".join(L))

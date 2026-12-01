#!/usr/bin/env bash
# Host-side check of the Shift_JIS / EUC-JP converter in defaultGenConv.c.
# Compares every character it can decode or encode with Python's cp932 and euc_jp codecs.
# Runs on the host only: no JDK, no phoneME build, no KNI.
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
SRC="$ROOT/midp/src/i18n/i18n_port"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

mkdir "$WORK/inc"
echo 'typedef unsigned short jchar;' > "$WORK/inc/kni.h"

cat > "$WORK/harness.c" <<'HARNESS_EOF'
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <conv.h>
int main(void){
  /* stdin: mode(S|E|D) then hex; S/E: hex bytes -> print utf16 hex; D: hex utf16 -> bytes */
  char mode[8], enc[32]; static char hex[1<<20];
  while(scanf("%31s %7s %1048575s",enc,mode,hex)==3){
    LcConvMethods m=getLcGenConvMethods(enc); if(!m){puts("NOCONV");continue;}
    int n=strlen(hex)/2; static unsigned char b[1<<19]; static jchar c[1<<19]; static unsigned char o[1<<20];
    if(mode[0]=='B'){ for(int i=0;i<n;i++){unsigned v;sscanf(hex+2*i,"%2x",&v);b[i]=v;}
      int k=m->nativeToUnicode(b,n,c,1<<19); for(int i=0;i<k;i++)printf("%04X",c[i]); printf("|%d\n",m->sizeOfByteInUnicode(b,0,n)); }
    else { n=strlen(hex)/4; for(int i=0;i<n;i++){unsigned v;sscanf(hex+4*i,"%4x",&v);c[i]=v;}
      int k=m->unicodeToNative(c,n,o,1<<20); for(int i=0;i<k;i++)printf("%02X",o[i]); printf("|%d\n",m->sizeOfUnicodeInByte(c,0,n)); }
  }
}
HARNESS_EOF

cat > "$WORK/check.py" <<'CHECK_EOF'
import subprocess
def run(lines):
    return subprocess.run(['./harness'],input="\n".join(lines)+"\n",capture_output=True,text=True).stdout.split("\n")
def u16(s): return "".join("%04X"%ord(c) for c in s)
fail=[]
# SJIS / CP932 and EUC-JP: every char the python codec can decode
for name,enc,codec in (("SJIS","SJIS","cp932"),("MS932","MS932","cp932"),("Shift_JIS","SJIS","cp932"),("EUC-JP","EUC","euc_jp")):
    chars=[]
    if codec=="cp932":
        for l in list(range(0x81,0xA0))+list(range(0xE0,0xFD)):
            for t in range(0x40,0xFD):
                if t==0x7F: continue
                try: s=bytes([l,t]).decode('cp932'); 
                except: continue
                if len(s)==1: chars.append((bytes([l,t]),s))
        for b in range(0x20,0x7F): chars.append((bytes([b]),chr(b)))
        for b in range(0xA1,0xE0): chars.append((bytes([b]),bytes([b]).decode('cp932')))
    else:
        for l in range(0xA1,0xFF):
            for t in range(0xA1,0xFF):
                try: s=bytes([l,t]).decode('euc_jp')
                except: continue
                chars.append((bytes([l,t]),s))
        for b in range(0xA1,0xE0): chars.append((bytes([0x8E,b]),bytes([0x8E,b]).decode('euc_jp')))
        for b in range(0x20,0x7F): chars.append((bytes([b]),chr(b)))
    # decode one at a time
    out=run(["%s B %s"%(name,b.hex()) for b,_ in chars])
    bad=[(b.hex(),s,o) for (b,s),o in zip(chars,out) if o.split("|")[0]!=u16(s)]
    # decode whole stream
    whole=b"".join(b for b,_ in chars); ws="".join(s for _,s in chars)
    o=run(["%s B %s"%(name,whole.hex())])[0]
    ok_whole=o.split("|")[0]==u16(ws) and int(o.split("|")[1])==len(ws)
    # encode round trip
    enc_out=run(["%s U %s"%(name,u16(ws))])[0]
    if codec=="euc_jp": exp=ws.encode('euc_jp')
    else: exp=ws.encode('cp932')
    ok=(not bad) and ok_whole and enc_out.split("|")[0]==exp.hex().upper() and int(enc_out.split("|")[1])==len(exp)
    print(name,len(chars),"chars","ok" if ok else "MISMATCH",bad[:3])
    if not ok: fail.append(name)
# undecodable / edge cases
edge=run(["SJIS B 41","SJIS B 81","SJIS B 8140FF","SJIS B 80A0FD","EUC_JP B 8FA1A1","EUC_JP B A4","EUC_JP B 80","SJIS U 0041D83D3042","EUC_JP U FF5E2225FFE0","SJIS U 301C","bogus B 41","UTF-8 B 41"])
expect=["0041|1","|1","3000FFFD|2","FFFDFFFDFFFD|3","FFFD|1","|1","FFFD|1","413F82A0|4","A1C1A1C2A1F1|6","3F|1","NOCONV","NOCONV"]
if edge[:len(expect)]!=expect: fail.append("edge:%r"%edge)
import sys
sys.exit(1 if fail else 0)
CHECK_EOF

${CC:-cc} -Wall -Wextra -DUSE_JAPANESE_CONV=1 -o "$WORK/harness" -I"$WORK/inc" -I"$SRC/include" \
    -I"$SRC/default/native" "$WORK/harness.c" "$SRC/default/native/defaultGenConv.c"
cd "$WORK" && python3 check.py

# Verify default (USE_JAPANESE_CONV unset) returns NULL for Japanese encodings.
${CC:-cc} -Wall -Wextra -o "$WORK/harness-off" -I"$WORK/inc" -I"$SRC/include" \
    -I"$SRC/default/native" "$WORK/harness.c" "$SRC/default/native/defaultGenConv.c"
off_out=$(printf 'SJIS B 41\nEUC-JP B 41\n' | "$WORK/harness-off")
if [ "$off_out" != "$(printf 'NOCONV\nNOCONV')" ]; then
    echo "expected NOCONV when USE_JAPANESE_CONV is unset, got: $off_out" >&2
    exit 1
fi
echo "default (USE_JAPANESE_CONV unset): ok"

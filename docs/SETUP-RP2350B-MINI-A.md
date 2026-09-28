# Spotpear RP2350B-MINI-A を組む

この構成では、実機で MIDlet の動作を確認しています（2026-08-30）。
12 キーのキーパッドとテキスト入力も、この基板で確認しています。

部品、MCP23017 のキー配置、動作確認の方法など、基板に共通する内容は [SETUP.md](SETUP.md) にあります。
このページはこの基板に固有の内容を扱います。

## この基板について

16MB フラッシュ / 8MB PSRAM の版を前提にします。
PSRAM 無しの版は別の構成として扱います。
ヒープが 256KB になり、フラッシュ 2MB では AMS が入りません（`docs/PHONEME-CHANGES.md`）。

2.54mm ピッチに出ているのはヘッダの奇数位置だけで、48 GPIO のうち配線できるのは 23 本です。
以下のピン配置が不規則に見えるのは、主にこの制約によります。

## 配線

### 液晶（SPI0）

| 液晶 | GPIO | ヘッダ位置 |
|---|---|---|
| SCK | GP18 | P1-19 |
| MOSI / SDI | GP23 | P1-23 |
| CS | GP30 | P2-23 |
| DC | GP21 | P1-21 |
| RST | GP16 | P1-17 |
| BL | GP14 | P1-15 |
| VCC / GND | 3V3 / GND | |

7 ピンのモジュール（GMT020-02-7P など）には BL がありません。
GP14 はつながず、`-DVKVM_PANEL=ST7789 -DVKVM_BL_LEVEL=-1` でビルドします。
`-1` は「このピンを操作しない」という指定で、指定しないと GP14 が Low に駆動されます。
詳細は [SETUP.md](SETUP.md) の「GMT020-02-7P」にあります。

CS だけが離れた P2 にあるのは意図的です。
RP2350 の I²C の SCL は、`n%4` が 1 か 3 の奇数 GPIO にしか出せません。
この基板で配線できる奇数ピンは GP21 / GP23 / GP25 の 3 本だけで、液晶が 3 本とも使っていました。

- GP23 は配線できる唯一の SPI0 TX なので、移せません。
- GP21 は DC で、移せますが SCK と MOSI の間にあります。
- GP25 は CS で、移せます。2 本の高速線から離れたヘッダの端にあります。

そこで CS を GP30 へ移し、GP25 を I²C のクロックに空けました。
転送ごとに 1 回しか動かない CS を移すほうが、1 回の転送の中で切り替わる DC を移すより影響が小さいためです。

ほかの方法はビットバンギングか PIO を 1 つ使うことでしたが、PIO は WS2812 がすでに 1 つ使っています。

### キー（片側 GND）

| キー | GPIO | ヘッダ位置 | | キー | GPIO | ヘッダ位置 |
|---|---|---|---|---|---|---|
| 上 | GP2 | P1-3 | | 決定 | GP10 | P1-11 |
| 下 | GP4 | P1-5 | | ソフト 1 | GP46 | P2-7 |
| 左 | GP6 | P1-7 | | ソフト 2 | GP44 | P2-9 |
| 右 | GP8 | P1-9 | | | | |

キーはマトリクスではなく 1 ピン 1 キーです。
GPIO が 48 本あるので、ピン数を節約する必要がありません。

ソフトキー 2 個には AMS のメニューが割り当てられます。
ソフトキーが無くても MIDlet は動きますが、アプリ一覧から起動できなくなります。

### MCP23017

| MCP23017 | RP2350 | ヘッダ位置 |
|---|---|---|
| SCL | GP25 | P1-25 |
| SDA | GP28 | P2-25 |

電源、RESET、アドレスピンは [SETUP.md](SETUP.md) の共通表のとおりです（VDD 3V3 / VSS GND / RESET 3V3 / A0-A2 は GND で 0x20）。

### 状態表示 LED

GP20 の WS2812 を使います。
ヘッダには出ていないので、配線は不要です。

色の順序は GRB です（実機で確認）。
順序を間違えると、正常に動いているときに赤が明滅します。
失敗を示す赤は明滅しない設計なので、明滅する赤が見えた場合は失敗ではなく、緑の値が別のバイトに入っていることを示します。

## ビルドと書き込み

```sh
JDK8=/path/to/jdk8 scripts/build-phoneme-rp2350.sh
git clone https://github.com/littlefs-project/littlefs vendor/littlefs

export PICO_SDK_PATH=/path/to/pico-sdk
export MIDP_BUILD=/tmp/build-midp-rp2350
export JAVACALL_OUT=$PWD/build-javacall-rp2350
export CLDC_DIST_DIR=/tmp/build-cldc-rp2350/javacall_rp2350/dist

VKVM_BOARD=rp2350b-mini-a VKVM_BOOT_MODE=ams \
VKVM_HEAP_IN_PSRAM=1 VKVM_HEAP_KB=1024 VKVM_POOL_KB=1088 VKVM_PSRAM_DIV=4 \
  scripts/build-rp2350.sh

# GMT020-02-7P（2.0" ST7789、BLK 無し）なら 2 つ足す:
#   VKVM_PANEL=ST7789 VKVM_BL_LEVEL=-1

VKVM_BOARD=rp2350b-mini-a VKVM_BOOT_MODE=ams scripts/make-rp2350-image.sh
```

`VKVM_HEAP_IN_PSRAM=1` を外すと、ヒープは SRAM の 256KB に戻ります。
MIDlet ごとのヒープの下限は `docs/MEMORY.md` にあり、最も重い MIDlet は 384KB を必要とします。

書き込みは `out/micromidp-rp2350b-mini-a.uf2` を 1 つコピーするだけです。
BOOTSEL を押しながら USB に接続し、表示されたドライブにファイルを置きます。

プログラムとファイルシステムは 1 つの .uf2 に入っています。
RP2350 のブート ROM は UF2 を書くたびにフラッシュ全体を消すので、2 回に分けて書くと後から書いたほうしか残りません（両方の順序で確認済み）。

書き込むと、ファイルシステム（インストール済みの suite とセーブデータ）も初期化されます。

`.uf2` は対象の基板の情報を持っていません。
ブート ROM はどの基板向けの `.uf2` も受け付けるので、別の基板向けのものを書くと、起動はするが何も表示されない状態になります。
そのため、ファイル名に基板名を入れています。

## この基板に固有の注意

PSRAM の初期化は、このリポジトリで実装しています（`targets/rp2350/src/psram.c`）。
SDK は QMI の 2 つ目のチップセレクトも、PSRAM のリセットも扱いません。
PSRAM は 75MHz（sys/2）で動作します。

PSRAM への書き込みには `XIP_CTRL_WRITABLE_M1` の設定が必要です。
このビットはリセット時に 0 で、0 のままだと書き込みがエラー無しで無視されます。
タイミング、QPI への切り替え、プロトコルの誤りも、書いた値と違う値が読めるという同じ症状になるので、症状だけでは原因を区別できません。

XIP キャッシュは 16KB しかなく、フラッシュからの命令フェッチと共有です。
そのため PSRAM はヒープに使い、毎フレーム全体を読み書きするフレームバッファは PSRAM に置きません。

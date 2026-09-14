# フォント

**MIDP の 3 つのフォントサイズは、この移植では全部同じ大きさです。**
**SMALL を指定しても小さくなりません。** 実装で必ず効くので、まずこれを。

```
[SIZE] default font: height 14, baseline 11, 'M' 9
[SIZE] small font:   height 14
[SIZE] large font:   height 14
```

（`content/SizeMIDlet.java`。libretro のデスクトップコアで実測、2026-09-02）

## なぜ 1 つしかないのか — 理由が 2 つある

**どちらか片方を直しても 3 サイズにはなりません。**

### 1. MIDP 自身の内蔵フォントが 1 サイズしかない

Sun の内蔵ビットマップフォントは `gxj_font_bitmap.c` にあり、先頭 5 バイトが寸法です:

```c
unsigned char TheFontBitmap0000[2024] = {
0x09,0x0e,0x0b,0x03,0x00, ...
```

| | |
|---|---|
| 幅 | **9**（固定幅） |
| 高さ | **14** |
| ascent | **11** |
| descent | **3** |
| leading | 0 |

**`FontBitmaps[]` は 4 エントリありますが、それはサイズではなく文字範囲**です
（`0000` / `0080` / `20ac` / `2026`）。**サイズは 1 つだけ。**

そして `gxj_text.c` の `gx_get_fontinfo()` は **`size` 引数を受け取って使いません**:

```c
gx_get_fontinfo(int face, int style, int size, ...)
    ...
    *ascent  = FontBitmaps[1][FONT_ASCENT];   /* size は見ない */
```

**上の実測値 14 / 11 / 9 は、この 5 バイトそのもの**です。

### 2. グリフ源を挿しても、それも 1 サイズ

`javacall_font_set_font` が `JAVACALL_OK` を返すと MIDP は描画をこちらに渡します
（`javacall/implementation/midp/font.c`）。**その場合の寸法は
`vkvm_font_metrics()` が 1 組だけ返します。**

**同梱の Unifont は 16px 固定**です（`font_unifont.c` ── `.hex` 形式は 8x16 と 16x16 しかない）。
**サイズを名乗り分けても、描くものが変わりません。**

## 実装するときに効くこと

**MIDlet がサイズでレイアウトを作っていても、全部同じ行高になります。**
一覧を SMALL、見出しを LARGE で組むような MIDlet は、**全部が LARGE の高さで積まれます** ──
入りきらなければ、はみ出すか切れます。

**`stringWidth()` を使う MIDlet は無事です。** 幅は `javacall_font_get_width()`
（グリフ源あり）か MIDP の `n * 9`（無し）で正しく返るので、**測ってから置くコードは合います。**
**壊れるのは座標を直書きしたもの**だけです。

**画面の furniture は固定ピクセルです**（`docs/SETUP.md` ではなくここに書きます ──
フォントと一緒に効くので）:

| | |
|---|---|
| タイトルバー | **20** |
| ソフトキーのラベル | **18** |
| ティッカー | 17 |

`skin.xml` の `TITLE_HEIGHT` / `SOFTBTN_HEIGHT` / `TICKER_HEIGHT` で、
**Sun が出荷した 6 構成すべてで同じ値**でした（javacall / wince / linux_fb / win32 /
linux_qte / armsd）。**フォント由来ではなく固定**であることは実測で確認しています:

| | 128x128 | 176x220 | 240x320 | |
|---|---|---|---|---|
| フルスクリーン | 128x**128** | 176x**220** | 240x**320** | 画面そのもの |
| Canvas（タイトル無し） | 128x**110** | 176x**202** | 240x**302** | **−18** |
| Canvas（タイトル有り） | 128x**90** | 176x**182** | 240x**282** | **−38** |
| `Form` | 120x**82** | 168x**174** | 232x**274** | **−8 / −46** |

**行高 14 に対してタイトル 20・ソフトキー 18** なので、
**128x128 ではタイトル付き Canvas に 6 行しか入りません**（90 ÷ 14）。

## 構造

```
javacall/implementation/midp/font.c        javacall 4 本と 1bpp の合成器
javacall/implementation/common/vkvm_font.h グリフ源の契約
  └ font_ascii_data.h    内蔵 ASCII（8x16）
  └ font_unifont.c       GNU Unifont の .hex（8x16 / 全角 16x16）
  └ font_system.c        weak な既定。「システムフォントは無い」
targets/libretro/vita/font_scepvf.c        Vita の ScePvf
```

**規則は「本当に良くできるとき以外は断る」**です。グリフ源が無いと
`javacall_font_set_font` が `JAVACALL_FAIL` を返し、**MIDP は自分の 256 グリフに戻ります** ──
読める英語が出ます。**中途半端に引き受けると、半分が空白のフォントになります。**

**寸法は実行時に測ります。** `vkvm_font_metrics()` が返す値を
`javacall_font_get_info` がそのまま MIDP に渡します。**固定値にしないでください** ──
内蔵 ASCII は 8x16 / baseline 14 ですが、**Vita のシステムフォントは同じ 16px 指定でも
もっと背が高く**（漢字が上に、`g` が下に伸びる）、16 行の cell に収まりません。
**症状は「フォントがどこかおかしい」に見えて、数値の誤りには見えません。**

## ScePvf（Vita）で踏むこと

**`ScePvfCharInfo` の `bitmapWidth` / `bitmapHeight` / `bitmapLeft` / `bitmapTop` は
実機で常に 0** です。同じ構造体の `glyphMetrics`（`horizontalAdvance64`、
`horizontalBearingX64/Y64`）は正しく返ります ── **ラスタライズ前には埋まりません。**

→ **サイズは `scePvfGetCharImageRect()`、配置は `horizontalBearingX64/Y64` から。**
間違えると**全グリフが空**になり、**API はエラーを返しません。**

**`scePvfSetCharSize()` は拒否されることがあります。戻り値を必ず見てください。**
無視すると「サイズが設定されなかった」が「全グリフ 0x0」として現れ、別の問題に見えます。

**「インクが無い」を成功として返さないこと。** 呼び出し側がフォールバックを止めるので、
**画面から文字が全部消え、その理由を説明する文字も消えます。**
空でよいのは実際の空白文字だけです。

## 今できていないこと

| | |
|---|---|
| **Unifont が未接続** | ソースはありますが、どのターゲットも glyph source に挿していません |
| **日本語表示** | 上と同じ。**文字コードは通るが字が無い** |
| **3 サイズ** | 上記のとおり。**グリフ源側で 3 つ持てば javacall は分けられます**（`font.c` は face/style/size を受け取っています） |
| **アンチエイリアス・カーニング** | 合成器は 1bpp。ScePvf の 8bit coverage だけ blend します |

**3 サイズを本気で要るとするなら、いちばん安いのは Unifont ではなく
内蔵 ASCII を 2 段（8x16 と、間引いた 6x12 など）持つこと**でしょう ──
`.hex` は 16px しか無く、縮小には rasteriser が要るためです。**未着手・未検討。**

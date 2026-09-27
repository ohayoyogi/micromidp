# フォント仕様とテキスト描画アーキテクチャ

この文書は、micromidp のフォントメトリクス、Sun phoneME の内蔵フォント、外部グリフ描画（Unifont / ScePvf）の構造をまとめます。

---

## 1. 概要と現在の仕様

micromidp は、MIDP のフォントサイズ指定（`Font.SIZE_SMALL`, `SIZE_MEDIUM`, `SIZE_LARGE`）にかかわらず、すべて同じ寸法（高さ 14px、ベースライン 11px）で描画します。

```text
[SIZE] default font: height 14, baseline 11, 'M' 9
[SIZE] small font:   height 14
[SIZE] large font:   height 14
```
*（測定環境: `samples/size/src/SizeMIDlet.java`, libretro デスクトップコア実測値）*

---

## 2. フォントサイズが 1 つになる理由

この挙動には、互いに独立した 2 つの理由があります。

### ① Sun phoneME 内蔵ビットマップフォントの制約
Sun のリファレンス実装（`gxj_font_bitmap.c`）に埋め込まれている内蔵ビットマップフォントは、単一サイズのみ定義されています。

- フォント寸法データ（先頭 5 バイト）:
  - 幅: 9 px（等幅）
  - 高さ: 14 px
  - ascent（ベースライン上の高さ）: 11 px
  - descent（ベースライン下の深さ）: 3 px
  - leading（行間）: 0 px
- 文字範囲: `FontBitmaps[]` 配列には 4 エントリありますが、これらはフォントサイズではなく Unicode 文字コードブロック（`0000`, `0080`, `20ac`, `2026`）の分割です。
- レンダラの実装: `gxj_text.c` の `gx_get_fontinfo()` 関数は、引数の `size` を参照せず、上の固定の寸法を返します。

### ② 外部グリフエンジン（Unifont 等）の単一メトリクス仕様
外部グリフエンジンを使用する場合（`javacall_font_set_font()` が `JAVACALL_OK` を返す場合）も、移植層のインターフェース（`vkvm_font_metrics()`）は 1 組のメトリクスだけを返します。
また、同梱されている GNU Unifont（`font_unifont.c`）の `.hex` 形式のデータが 16px 固定（半角 8x16、全角 16x16）なので、Java 側でサイズ指定を変えてもグリフの寸法は変わりません。

---

## 3. アプリのレイアウトへの影響

- 行高の均一性:
  - 一覧を `SIZE_SMALL`、見出しを `SIZE_LARGE` で組む MIDlet でも、すべてのテキストが同じ行高（14px または 16px）で描画されます。行数を計算している画面では、はみ出しや改行位置のずれが起きることがあります。
- 動的文字列幅計算:
  - `Font.stringWidth()` は `javacall_font_get_width()`（グリフエンジン使用時）または `n * 9`（内蔵フォント使用時）で実際の文字列幅を返します。文字列幅を測ってから描画位置を決めるレイアウトは正しく動きます。

### 画面構成要素（Furniture）の固定ピクセル寸法
MIDP の標準 UI の画面装飾（Furniture）の高さは、フォントサイズに依存せず、`skin.xml` で固定のピクセル数として定義されています。

| UI コンポーネント | 固定高さ | 設定キー（`skin.xml`） |
|---|:---:|---|
| タイトルバー | 20 px | `TITLE_HEIGHT` |
| ソフトキーラベル領域 | 18 px | `SOFTBTN_HEIGHT` |
| ティッカー（Ticker） | 17 px | `TICKER_HEIGHT` |

解像度別の実効描画領域（描画可能エリア）:

| 画面モード | 128x128 | 176x220 | 240x320 | 備考 |
|---|:---:|:---:|:---:|---|
| フルスクリーン Canvas | 128 × 128 | 176 × 220 | 240 × 320 | ディスプレイ全域を使用 |
| 通常 Canvas（タイトルなし） | 128 × 110 | 176 × 202 | 240 × 302 | ソフトキー領域（-18px） |
| 通常 Canvas（タイトルあり） | 128 × 90 | 176 × 182 | 240 × 282 | タイトル（-20px）＋ ソフトキー（-18px） |
| Form（標準フォーム画面） | 120 × 82 | 168 × 174 | 232 × 274 | 外枠マージン（横-8px）＋ ヘッダ・フッタ（縦-46px） |

たとえば 128x128 の画面でタイトル付き Canvas を表示すると、描画できる高さは 90px で、行高 14px のフォントでは最大 6 行（`90 / 14`）です。

---

## 4. ソフトウェア実装構造

```text
javacall/implementation/midp/font.c        javacall インターフェース（4関数）と 1bpp レンダラ
javacall/implementation/common/vkvm_font.h グリフ提供エンジンの共通契約
  ├ font_ascii_data.h                      内蔵 ASCII ビットマップ（8x16）
  ├ font_unifont.c                         GNU Unifont .hex パーサ（8x16 / 全角 16x16）
  └ font_system.c                          既定の weak 実装（システムフォントなし）
targets/libretro/vita/font_scepvf.c        PS Vita ScePvf フォントエンジン連携
```

### フォールバック
- グリフエンジンが要求された文字を描画できない場合、`javacall_font_set_font()` は `JAVACALL_FAIL` を返します。
- このとき MIDP は Sun の内蔵 256 グリフにフォールバックし、少なくとも ASCII 文字は表示されます（空のグリフを描くことを避けます）。
- メトリクス（フォント寸法）は、実行時に `vkvm_font_metrics()` から取得します。フォントエンジンごとの寸法（Vita のシステムフォントなど）は、この経路で MIDP ランタイムに渡ります。

---

## 5. ScePvf（PS Vita）を使うときの注意

PS Vita のベクターフォントラスタライザ `ScePvf` には、次の注意点があります。

1. メトリクス取得のタイミング:
   - `ScePvfCharInfo` の `bitmapWidth`, `bitmapHeight`, `bitmapLeft`, `bitmapTop` はラスタライズ前には設定されず、実機では `0` のままです。
   - グリフの寸法は `scePvfGetCharImageRect()` から取得し、配置のオフセットは `glyphMetrics.horizontalBearingX64 / Y64` を参照します。
2. サイズ設定の戻り値検証:
   - `scePvfSetCharSize()` が失敗するとすべてのグリフが 0x0 になるので、戻り値を検査してエラーとして扱います。
3. 空グリフの扱い:
   - 描画データの無い文字に成功を返すと、フォールバックが働かず、画面上の文字が見えなくなります。

---

## 6. 現在の制約と拡張の候補

| 項目 | 現在の状態 | 拡張の候補 |
|---|---|---|
| Unifont 接続 | パーサ実装あり（未接続） | 各ターゲットのグリフソースとしてバインド |
| 日本語フォント表示 | 未接続（文字コード処理のみ対応） | Unifont またはターゲット内蔵フォント（Vita ScePvf 等）との統合 |
| 3 サイズの完全対応 | 単一サイズで統一 | 内蔵 ASCII フォントの 2 段構成（例: 8x16 と間引き 6x12 等）の追加 |
| アンチエイリアス / カーニング | 1bpp モノクロ描画 | ScePvf の 8 ビットカバレッジブレンド描画等 |


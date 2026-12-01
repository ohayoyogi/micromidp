# フォント仕様とテキスト描画アーキテクチャ

この文書は、micromidp のフォントメトリクス、Sun phoneME の内蔵フォント、外部グリフ描画（Unifont / ScePvf）の構造をまとめます。

---

## 1. 概要と現在の仕様

既定の legacy 経路では、MIDP のフォントサイズ指定にかかわらず内蔵フォントの寸法を使います。日本語 bitmap backend はビルド時に生成データとプロファイルを選び、hostでは`VKVM_JAPANESE_FONT`で起動時にそのprofileを有効化できます。MCUでは`VKVM_JAPANESE_FONT_PROFILE`と`VKVM_JAPANESE_FONT_SET`が生成・リンク対象を決めます。

```text
[SIZE] legacy:       height 14, baseline 11, 'M' 9 (all Java sizes share this height)
[SIZE] Japanese compact: 11/12/14 (small/medium/large)
[SIZE] Japanese standard: 12/14/16
[SIZE] Japanese roomy: 12/16/24 (large is 12px bitmap at integer 2x)
```
*（測定は `samples/fonttest/src/FontTestMIDlet.java` の `[FONTTEST] heightTuple` で対象ビルドごとに確認する）*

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
また、従来の GNU Unifont（`font_unifont.c`）の `.hex` 形式のデータは16px固定（半角8x16、全角16x16）なので、legacy/Unifont経路ではJava側でサイズ指定を変えてもグリフ寸法は変わりません。日本語bitmap backendはcompact/standard/roomyを選んだ場合だけS/M/Lを別metricsへ解決します。

---

## 3. アプリのレイアウトへの影響

- 行高の均一性:
  - legacy/Unifontでは全サイズ同一行高ですが、日本語bitmap backendのcompact/standard/roomyではS/M/Lごとに異なります。行数を計算する画面は`getHeight()`と`getBaselinePosition()`を実測値で使います。
- 動的文字列幅計算:
  - legacyの幅は従来の内蔵フォント契約に従います。日本語bitmap backendでは全角字幅がcompact 10/12/14px、standard 12/14/16px、roomy 12/16/24px、半角ASCII/半角カナは各strikeの半幅です。文字列幅を測ってから描画位置を決めるレイアウトは、同じprofileを計測と描画に使う場合に成立します。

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

## 4. 日本語 bitmap backend

`compact` は全角字幅10/12/14px・行高11/12/14px、`standard` は全角字幅12/14/16px・行高12/14/16px、
`roomy` は全角字幅12/16/24px・行高12/16/24px（24px は12px bitmapの整数2倍）を選びます。
半角 ASCII はセル幅の半分、収録外の BMP 文字は同じ全角幅の tofu 枠を描画します。
profileごとに生成したpackは一つのcoverage setを持ち、初期のcustom-utf8は診断用subsetです。JIS X 0208全収録を意味せず、
サロゲート、結合文字、実行時のフォントファイル読込みには対応しません。

coverage setの指定値は`ascii-kana`、`custom-utf8`、`jis1`、`full-jis0208`です。
`custom-utf8`では`VKVM_JAPANESE_FONT_TEXT_FILE`のBMP文字を入力にし、生成器が未収録字形を
検出して停止します。生成packのJSONには入力coverageのハッシュ、source hash、profile、strikeの
整数倍率が記録されます。

生成器は `tools/japanese_font_generator.py` です。プロファイルとcoverage setに応じて
vendored sourceを自動選択し、要求した文字が欠けていれば失敗します。生成済みデータの出典と
ライセンスは `fonts/README.md`、`fonts/sources/README.md`、各sourceディレクトリのlicense
ファイルに記録しています。
診断MIDletのcustom-subset入力は `samples/fonttest/characters.txt` に集約し、
表示する日本語を追加するときはこのファイルを先に更新します。

生成とhost診断の例は次のとおりです。build wrapperがprofile、coverage、custom textを
同じ署名へ渡して生成とcompileを一度に行うため、手動で生成したheaderを先に置きません。

```sh
VKVM_JAPANESE_FONT_PROFILE=standard \
VKVM_JAPANESE_FONT_SET=custom-utf8 \
VKVM_JAPANESE_FONT_TEXT_FILE=samples/fonttest/characters.txt \
  scripts/build-phoneme-linux.sh
```

generator単体を再現する場合だけ、リポジトリのuv環境から次を実行します。

```sh
UV_CACHE_DIR=/tmp/micromidp-uv-cache \
  uv run --no-project python tools/japanese_font_generator.py \
    --output-dir build/font-generated/standard-custom-utf8 \
    --profile standard --set custom-utf8 \
    --text-file samples/fonttest/characters.txt
```

Linux buildでは生成ヘッダを`VKVM_JAPANESE_FONT_HEADER`でjavacallへ渡し、
`VKVM_JAPANESE_FONT_PROFILE`をビルド既定値にします。`VKVM_JAPANESE_FONT`はそのbuildに
リンクされたpackの名前を起動時に選ぶだけで、未生成のprofileを追加しません。RP2350/ESP32-S3
では各profileとcoverage setの変更がCMake/Cコンパイル署名に含まれ、古い生成物を再利用しません。
libretroではcore option `micromidp_font`のJapanese-compact、Japanese-standard、
Japanese-roomyを使えます。未指定時のlegacy、Unifont、Vita ScePvf経路は維持します。
実行時outline rasterizer、FS font pack/cache、既定のheap・framebuffer・partitionは初版に含めません。

## 5. ソフトウェア実装構造

```text
javacall/implementation/midp/font.c        javacall インターフェース（4関数）と 1bpp レンダラ
javacall/implementation/common/vkvm_font.h グリフ提供エンジンの共通契約
  ├ font_ascii_data.h                      内蔵 ASCII ビットマップ（8x16）
  ├ font_japanese.c                        opt-in 日本語 bitmap と style 合成
  ├ font_japanese_pack.c/.h                generated headerをbuild時に選ぶprovider
  ├ font_unifont.c                         GNU Unifont .hex パーサ（8x16 / 全角 16x16）
  └ font_system.c                          既定の weak 実装（システムフォントなし）
targets/libretro/vita/font_scepvf.c        PS Vita ScePvf フォントエンジン連携
```

### フォールバック
- 日本語bitmap packが未リンク、profile名が不正、またはpack検証に失敗した場合、`javacall_font_set_font()` は `JAVACALL_FAIL` を返し、MIDPの内蔵256グリフへ戻ります。
- 有効な日本語bitmap packを選んだ後にcoverage setへないBMP文字を描く場合、backendは全角幅のtofu枠を返します。これはpack全体を拒否するset_font失敗とは別の経路です。
- メトリクス（フォント寸法）は、実行時に `vkvm_font_metrics()` から取得します。フォントエンジンごとの寸法（Vita のシステムフォントなど）は、この経路で MIDP ランタイムに渡ります。

---

## 6. ScePvf（PS Vita）を使うときの注意

PS Vita のベクターフォントラスタライザ `ScePvf` には、次の注意点があります。

1. メトリクス取得のタイミング:
   - `ScePvfCharInfo` の `bitmapWidth`, `bitmapHeight`, `bitmapLeft`, `bitmapTop` はラスタライズ前には設定されず、実機では `0` のままです。
   - グリフの寸法は `scePvfGetCharImageRect()` から取得し、配置のオフセットは `glyphMetrics.horizontalBearingX64 / Y64` を参照します。
2. サイズ設定の戻り値検証:
   - `scePvfSetCharSize()` が失敗するとすべてのグリフが 0x0 になるので、戻り値を検査してエラーとして扱います。
3. 空グリフの扱い:
   - 描画データの無い文字に成功を返すと、フォールバックが働かず、画面上の文字が見えなくなります。

---

## 7. 現在の制約と拡張の候補

| 項目 | 現在の状態 | 拡張の候補 |
|---|---|---|
| Unifont 接続 | host/libretroの任意ファイル経路。未指定時はlegacy | ターゲットごとの標準pack、FS配置、実機検証 |
| 日本語フォント表示 | opt-in bitmap pack（custom subset/JIS1/full-jis0208をbuild時選択） | FS pack/cache、ターゲット内蔵フォントとの統合 |
| 3 サイズ | compact/standard/roomy の整数スケール | フォントごとの native 全サイズと比例幅 |
| アンチエイリアス / カーニング | 1bpp モノクロ描画 | ScePvf の 8 ビットカバレッジブレンド描画等 |

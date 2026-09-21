# VitaSDK の版と、迂回している箇所

## どの版を使うか

```
vitasdk/vitasdk:2026.08-20260919      （公式・日付で固定）
```

`scripts/build-phoneme-vita.sh` の既定で、`VITASDK_IMAGE` で上書きできます。
**`:latest` は使いません** — ツールチェーンがビルドの下で動くのは、同じ問題が
ゆっくり起きるだけだからです。

**以前は `vitasdk-devcontainer` でした。** リポジトリのどこにも作りかたが無く、
**1 台のマシンにだけ存在する 2023-02-08 のイメージ**で、他の誰も（CI も）この
ターゲットを建てられませんでした。

## 版を上げて分かったこと（2026-09-21）

gcc が **10.3.0 → 15.2.0** に上がり、**3 つの実バグが表に出ました。**
いずれも新しい問題ではなく、**GCC 10 が警告として流していたものです。**

| | 内容 |
|---|---|
| **`REPORT_CRIT2` がチャネル引数を落としていた** | `midp/src/core/log/javacall/include/midp_logging.h`。`reportToLog(severity, channelID, message, ...)` に対し `ch` を渡さず、**書式文字列をチャネル番号として渡し、以降の引数が 1 つずれていました。** 致命ログを出した瞬間に printf が壊れた書式で呼ばれます。**`core/log_base/` 側の同じマクロは正しく、2 つが食い違っていたことがタイプミスの証拠**です |
| `javautil_unicode_utf16_to_utf8` の第 5 引数 | `(int*)` でキャストしていたが API は `javacall_int32*`。同幅・別型 |
| `typedef int bool;` | **C23 で `bool` はキーワード**になり、GCC 15 の既定が C23。`#ifndef bool` はマクロしか見ないので**最初から効いていませんでした**。`<stdbool.h>` に置き換え |

**1 つ目は実害のあるバグです。** 2 年半動かさなかったツールチェーンが、
**動かした瞬間に見つけてくれた**形になります。

## 迂回している箇所は、版を上げても変わりませんでした

前身プロジェクト vitakvm の SDK 再確認メモ（そちらのリポジトリの `SDK-RETRY`）が
「SDK が追いついたら試すもの」を列挙しています。**このリポジトリには無い文書です。**
**2023 年版と 2026 年版で判定を取り直した結果、全項目が同一でした。**

| | 2023-02-08 | 2026.08 |
|---|---|---|
| `sigaction` | 宣言のみ | **宣言のみ** |
| `dlopen` | 宣言のみ | **宣言のみ** |
| `execvp` | 宣言のみ | **宣言のみ** |
| `mmap` | 宣言のみ | **宣言のみ** |
| `sys/mman.h` | 無し | **無し** |
| `memmem` | 実装あり | 実装あり |

**つまり「古い SDK だから対応状況が違うかもしれない」という懸念は、この 6 項目については
外れでした。** 迂回は今も必要です。

**判定は「ヘッダに宣言があるか」ではなく「`libc.a` に `T` として入っているか」で行います。**
VitaSDK の罠は宣言だけあって実体が無いことで、`grep` でヘッダを見ても分かりません。

```sh
docker run --rm vitasdk/vitasdk:2026.08-20260919 sh -c '
  L=/usr/local/vitasdk/arm-vita-eabi/lib/libc.a
  for s in sigaction dlopen execvp mmap memmem; do
    printf "%-10s " "$s"
    if arm-vita-eabi-nm "$L" 2>/dev/null | grep -qE " T $s$"; then echo IMPLEMENTED
    elif grep -rqw "$s" /usr/local/vitasdk/arm-vita-eabi/include/ 2>/dev/null; then
      echo "declared only"
    else echo absent; fi
  done'
```

`_stub.a`（インポートライブラリ）の有無も目安です。`ScePvf` はヘッダとスタブの両方があり
実際に動きました。`dlfcn.h` はヘッダだけでスタブが無く、実体もありません。

## 版を上げるときの手順

```sh
VITASDK_IMAGE=vitasdk/vitasdk:<新しいタグ> scripts/build-phoneme-vita.sh
```

**通ったら既定を書き換えて、この文書に「何が出たか」を追記してください。**
上の 3 件がそうやって見つかりました。**通らないことは失敗ではありません** —
止まっていた期間ぶんの負債が一度に出るだけです。

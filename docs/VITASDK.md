# VitaSDK の版と、迂回している箇所

## どの版を使うか

```
vitasdk/vitasdk:2026.08-20260919      （公式・日付で固定）
```

`scripts/build-phoneme-vita.sh` の既定で、`VITASDK_IMAGE` で上書きできます。
**`:latest` は使いません** — ツールチェーンがビルドの下で動くのは、同じ問題が
ゆっくり起きるだけだからです。

このイメージを使うことで、ローカルに固有の開発用コンテナを要求せずに同じツールチェーンを使えます。

## ソース側で必要な互換修正

| | 内容 |
|---|---|
| **`REPORT_CRIT2` がチャネル引数を落としていた** | `midp/src/core/log/javacall/include/midp_logging.h`。`reportToLog(severity, channelID, message, ...)` に対し `ch` を渡さず、**書式文字列をチャネル番号として渡し、以降の引数が 1 つずれていました。** 致命ログを出した瞬間に printf が壊れた書式で呼ばれます。**`core/log_base/` 側の同じマクロは正しく、2 つが食い違っていたことがタイプミスの証拠**です |
| `javautil_unicode_utf16_to_utf8` の第 5 引数 | `(int*)` でキャストしていたが API は `javacall_int32*`。同幅・別型 |
| `typedef int bool;` | **C23 で `bool` はキーワード**になり、GCC 15 の既定が C23。`#ifndef bool` はマクロしか見ないので**最初から効いていませんでした**。`<stdbool.h>` に置き換え |

`REPORT_CRIT2` の引数、UTF-16 変換のポインタ型、C23 の `bool` 定義を、現在のツールチェーンで
コンパイルできる形に保ちます。

## SDK に実装されていない API

次の API は SDK のヘッダに宣言があっても `libc.a` に実体がないため、引き続き迂回が必要です。

| API | 状態 |
|---|---|
| `sigaction`, `dlopen`, `execvp`, `mmap` | 宣言のみ |
| `sys/mman.h` | なし |
| `memmem` | 実装あり |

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

**通ったら既定を書き換えて、この文書に結果を追記してください。**
通らない API は、宣言と実体のどちらが不足しているかを分けて記録します。

# VitaSDK の版と、迂回している箇所

## どの版を使うか

```
vitasdk/vitasdk:2026.08-20260919      （公式・日付で固定）
```

`scripts/build-phoneme-vita.sh` の既定で、`VITASDK_IMAGE` で上書きできます。
`:latest` は使いません。
タグを固定しないと、ビルドの間にツールチェーンが変わり、原因の分からない失敗が起きるためです。

このイメージを使うことで、ローカルに固有の開発用コンテナを要求せずに同じツールチェーンを使えます。

## ソース側で必要な互換修正

| | 内容 |
|---|---|
| `REPORT_CRIT2` がチャネル引数を落としていた | `midp/src/core/log/javacall/include/midp_logging.h`。`reportToLog(severity, channelID, message, ...)` に `ch` を渡さず、書式文字列をチャネル番号として渡していたので、以降の引数が 1 つずれていた。致命ログを出すと printf が壊れた書式で呼ばれる。`core/log_base/` 側の同じマクロは正しく、上流のタイプミスと判断した |
| `javautil_unicode_utf16_to_utf8` の第 5 引数 | `(int*)` でキャストしていたが API は `javacall_int32*`。同幅・別型 |
| `typedef int bool;` | C23 で `bool` はキーワードになり、GCC 15 の既定は C23。`#ifndef bool` はマクロしか見ないので、この条件は常に真だった。`<stdbool.h>` に置き換え |

`REPORT_CRIT2` の引数、UTF-16 変換のポインタ型、C23 の `bool` 定義を、現在のツールチェーンで
コンパイルできる形に保ちます。

## SDK に実装されていない API

次の API は SDK のヘッダに宣言があっても `libc.a` に実体がないため、引き続き迂回が必要です。

| API | 状態 |
|---|---|
| `sigaction`, `dlopen`, `execvp`, `mmap` | 宣言のみ |
| `sys/mman.h` | なし |
| `memmem` | 実装あり |

判定は、ヘッダに宣言があるかではなく、`libc.a` に `T` として入っているかで行います。
VitaSDK には宣言だけあって実体の無い API があり、ヘッダを `grep` しても区別できません。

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

`_stub.a`（インポートライブラリ）の有無も目安になります。
`ScePvf` はヘッダとスタブの両方があり、実機で動作しました。
`dlfcn.h` はヘッダだけでスタブが無く、実体もありません。

## 版を上げるときの手順

```sh
VITASDK_IMAGE=vitasdk/vitasdk:<新しいタグ> scripts/build-phoneme-vita.sh
```

ビルドが通ったら既定を書き換え、この文書に結果を追記します。
通らない API は、宣言と実体のどちらが不足しているかを分けて記録します。

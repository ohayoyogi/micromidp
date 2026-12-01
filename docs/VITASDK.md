# VitaSDK のバージョンと互換対応

PS Vita ビルドで使用する VitaSDK イメージのバージョンと、ツールチェーンおよび SDK の制約に対する互換対応をまとめています。

## 使用する VitaSDK イメージ

```text
vitasdk/vitasdk:2026.08-20260919   （公式イメージ・日付タグ固定）
```

`scripts/build-phoneme-vita.sh` の既定値であり、`VITASDK_IMAGE` で上書きできます。ビルド途中のツールチェーン変化による原因不明の失敗を防ぐため、`:latest` は使用せず日付付きタグに固定しています。

## ソース側で維持している互換修正

GCC 15 を含む現行ツールチェーンでビルドできるようにするため、次の 3 点をソース側で修正・維持しています。

| 箇所 | 内容 |
|---|---|
| `REPORT_CRIT2` マクロの引数ずれ | `midp/src/core/log/javacall/include/midp_logging.h` において、`reportToLog(severity, channelID, message, ...)` へ `ch` を渡さず書式文字列をチャネル番号として渡していた上流の不具合を修正（`core/log_base/` 側の実装と整合） |
| `javautil_unicode_utf16_to_utf8` の第 5 引数 | `(int*)` キャストを API 定義どおり `javacall_int32*` に統一 |
| `typedef int bool;` | GCC 15 の既定である C23 で `bool` がキーワードとなり、`#ifndef bool` が機能しないため `<stdbool.h>` へ置換 |

## SDK に実体がない API の迂回

次の API はヘッダに宣言があっても `libc.a` に実体がないため、引き続き迂回が必要です。

| API / ヘッダ | `libc.a` での状態 |
|---|---|
| `sigaction`、`dlopen`、`execvp`、`mmap` | 宣言のみ（実体なし） |
| `sys/mman.h` | なし |
| `memmem` | 実装あり |

VitaSDK ではヘッダ宣言のみ存在し実体がない API があるため、判定はヘッダの `grep` ではなく `libc.a` にシンボル `T` があるかで行います。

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

インポートライブラリ（`*_stub.a`）の有無も目安になります。たとえば `ScePvf` はヘッダとスタブの両方があり実機で動作しますが、`dlfcn.h` はヘッダのみでスタブも実体もありません。

## バージョンを更新する手順

```sh
VITASDK_IMAGE=vitasdk/vitasdk:<新しいタグ> scripts/build-phoneme-vita.sh
```

ビルドが通ったらスクリプトの既定タグを更新し、新しく顕在化した警告や API の過不足（宣言と実体の区別）をこの文書へ追記してください。

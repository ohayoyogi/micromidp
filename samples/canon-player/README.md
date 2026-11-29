# CanonPlayer

曲を選んで鳴らすだけの小さなプレイヤーです。シンセ（`VKVM_SYNTH=mss`）の聴き比べと、音源データの差し替え（[docs/AUDIO.md](../../docs/AUDIO.md)）の確認に使います。

## 曲と形式

| 曲 | ファイル | 形式 | MMAPI のコンテンツタイプ |
|---|---|---|---|
| Ringtone（4 パート） | `canon-ringtone.mid` | Standard MIDI File（format 0、GM） | `audio/midi` |
| Synth pop | `canon-synthpop.mid` | 同上 | `audio/midi` |
| Lo-fi | `canon-lofi.mid` | 同上 | `audio/midi` |
| Rock | `canon-rock.mid` | 同上 | `audio/midi` |
| Game (SMAF) | `canon-game.mmf` | SMAF（埋め込み FM 音色 11 個） | `audio/mmf`（microMIDP の拡張） |

**4 曲は、標準の MIDI にしてあります。** MIDP 2.0 の MMAPI は `audio/midi` の再生を必須としているので、microMIDP 以外の MIDP 2.0 の端末でも、そのまま鳴ります。
SMAF（`.mmf`）は MIDP 2.0 の仕様の外にあります。`.mmf` を前提にすると、SMAF を扱う端末向けの形式（KDDI の `.kjx` など）か、microMIDP の独自拡張に寄ってしまいます。
そこで、SMAF の 1 曲だけを、拡張の見本として残しました。この曲は、MIDI では表せない、埋め込みの FM 音色（Exclusive メッセージ）を持ちます。
SMAF を知らない実装は `MediaException` を投げ、CanonPlayer はそれを画面に出して動き続けます。

## 曲の出どころ

曲のファイルは追跡しません。ビルド時に `make-songs.py` が、micro-smaf-synth の生成スクリプトから作ります。使うのは `MSS_DIR` のチェックアウトで、指定が無ければ `third_party/micro-smaf-synth` です（`scripts/fetch-micro-smaf-synth.sh` で取得します）。ビルドの途中で取得することはありません。
曲は、パッヘルベルのカノン（パブリックドメイン）の低音進行と 3 声部の音型を元にした編曲で、ほかの楽譜や MIDI は使っていません。
`.mid` は、SMAF 版の音符、音色、音量、パン、エクスプレッション、ピッチベンドをそのまま書き出したものです。micro-smaf-synth で描画すると、SMAF 版と、サンプル単位で同じ波形になります。
チェックアウトが無いときは、曲の無い JAR になり（画面に表示します）、ほかのビルドは止まりません。

## 使い方

```sh
JDK8=/path/to/jdk8 scripts/build-content.sh     # out/canonplayer.jar
```

既定ではボードにインストールしません（[EXCLUDE](../EXCLUDE)）。聴くときだけ、`VKVM_CONTENT_INCLUDE=canonplayer.jar` を付けてビルドします。
上下で曲を選び、決定で再生します。Stop で止め、Exit で終了します。曲が最後まで進むと、タイトルが `Finished` になります。
画面は、Player の状態を示すだけです。音が正しいかは、耳で判断してください。

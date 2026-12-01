# RP2350 の保存領域

RP2350 版は、プログラムの後ろに確保したフラッシュ領域へ littlefs を配置する。`vkvm_fs_mount()` は、設定した領域の全バイトが NOR フラッシュの消去値 `0xff` のときだけフォーマットする。マウントに失敗した領域に一バイトでも別の値があれば、エラーを報告して内容を保持する。フォーマット後のマウント失敗は、従来どおり `main.c` が起動を停止する。

POSIX の `rename()` は littlefs の処理を直接呼び出す。littlefs は既存の宛先を同じトランザクションで置き換えるため、MIDP が一時ファイルから保存ファイルへ更新できる。送信元がない場合や種別が合わない場合は失敗し、既存の宛先を削除する処理は行わない。ファイルの close が同期に失敗した場合は `EIO` を返し、ファイルディスクリプタのスロットは再利用できる状態に戻す。

ホスト回帰テストは、littlefs v2.11.3 の実装と SDK のシムを使い、RAM 上の NOR フラッシュモデルに製品のストレージソースを接続する。依存ソースを取得した後、次のように実行する。

```sh
git clone --depth 1 --branch v2.11.3 https://github.com/littlefs-project/littlefs /tmp/littlefs-2.11.3
make -C tools/storage LITTLEFS_DIR=/tmp/littlefs-2.11.3 test
make -C tools/storage LITTLEFS_DIR=/tmp/littlefs-2.11.3 clean sanitize
```

テストは、消去済み領域のフォーマット、保存済みファイルの再マウント、メタデータ破損時の全領域保持、rename の置換と失敗、close の同期失敗を確認する。テストの成功は、実機の電気的な書込み時間、電源断時の挙動、Java RMS の実機動作を保証しない。

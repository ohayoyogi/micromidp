# phoneMEソース直接管理への移行

## 固定した境界

- phoneME起点: `5a13f65cff07b2211b7b867c51ada4bb9c7d4f32`
- 移行元microMIDP `main`: `e5c451b2bcb58ca44549f7b3e5d233250cf022be`
- 移行ブランチはphoneMEの履歴を継承し、旧microMIDP履歴を通常mergeで祖先へ混ぜない
- 旧 `main` は切替前に保全refをremoteへ作り、コミットURLと既存PRを参照可能にする

移行時は旧 `main` の管理済みpatchを固定phoneMEへ適用し、その結果だけを最初のsource import
コミットにしました。既存の `vendor/phoneME` checkoutや生成物はコピーしていません。

## 未マージPRの扱い

main切替前に開いている #13、#14、#36、#38、#54、#55 は、2026-09-15の判断により移行候補へ
取り込まず、main切替後に個別対応します。6件の処置は切替前の完了条件には含めず、
[Issue #56](https://github.com/ohayoyogi/micromidp/issues/56) で一括管理します。

切替後は各PRを新しい `main` と比較し、必要なら新配置へ移植した別PRを作ります。旧ブランチを
mergeしてphoneME祖先へ混ぜず、元PR番号を移植PRの本文に残します。不要または他の変更で解決済み
なら、その根拠を元PRとIssue #56へ記録して閉じます。切替時点では一律に取り込んだり
閉じたりしません。

## 切替前の検証

1. 旧patchから再構成したphoneMEと直接管理ソースの差分を確認する
2. 文書・静的検査と、amd64上のLinux/i386クリーンビルド・ヘッドレス実行を行う
3. Windows/MSVCとARM64 Linux/armhfは、それぞれの検証手順で同じ候補コミットを
   独立checkoutして検証する
4. 未検証範囲、既存cloneの移行方法、復帰手順をPRへ記載する

環境別の手順と提出する証跡:

- [Windows/MSVCで検証する](VALIDATE-MIGRATION-WINDOWS.md)
- [ARM64 Linux/armhfで検証する](VALIDATE-MIGRATION-ARM64.md)

対象実機の結果は、候補SHA、日付、基板、画面モード、音声設定、メモリ構成、使用したMIDletを
添えて [対応状況](STATUS.md) の所有規則に従って記録します。

## 切替と復帰（未実施）

最終承認までは `main` の更新、force push、既定ブランチや保護設定の変更を行いません。
承認後は、切替直前の旧 `main` を保全ブランチと注記付きtagでremoteへ保存し、移行PRの候補SHAを
再確認してから切り替えます。問題があれば、保全refを新しいPRとして `main` へ戻せる状態を
維持します。既存cloneにはfetch後に新履歴へ明示的にbranchを作り直す手順を案内し、自動resetを
要求しません。

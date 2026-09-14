# phoneMEソース直接管理への移行

## 固定した境界

- phoneME起点: `5a13f65cff07b2211b7b867c51ada4bb9c7d4f32`
- 移行元microMIDP `main`: `e5c451b2bcb58ca44549f7b3e5d233250cf022be`
- 移行ブランチはphoneMEの履歴を継承し、旧microMIDP履歴を通常mergeで祖先へ混ぜない
- 旧 `main` は切替前に保全refをremoteへ作り、コミットURLと既存PRを参照可能にする

移行時は旧 `main` の管理済みpatchを固定phoneMEへ適用し、その結果だけを最初のsource import
コミットにしました。既存の `vendor/phoneME` checkoutや生成物はコピーしていません。

## 未マージPRの扱い

移行開始時点で `main` 宛てに #13、#14、#36、#38 が開いています。各PRは旧 `main` との差分を
個別に読み、必要な変更を新配置へ移植します。履歴をmergeしてphoneME祖先へ混ぜず、元PR番号を
移植PRの本文に残します。切替時には旧PRへ移行先または不要になった理由を案内します。

## 切替前の検証

1. 旧patchから再構成したphoneMEと直接管理ソースの差分を確認する
2. 文書・静的検査と、amd64上のLinux/i386クリーンビルド・ヘッドレス実行を行う
3. Windows/MSVC、ARM64 Linux/armhf、対象実機は同じ候補コミットを独立checkoutで検証する
4. 未検証範囲、既存cloneの移行方法、復帰手順をPRへ記載する

## 切替と復帰（未実施）

最終承認までは `main` の更新、force push、既定ブランチや保護設定の変更を行いません。
承認後は、切替直前の旧 `main` を保全ブランチと注記付きtagでremoteへ保存し、移行PRの候補SHAを
再確認してから切り替えます。問題があれば、保全refを新しいPRとして `main` へ戻せる状態を
維持します。既存cloneにはfetch後に新履歴へ明示的にbranchを作り直す手順を案内し、自動resetを
要求しません。

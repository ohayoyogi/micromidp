# 惑星ジャンプ

惑星の表面を周回し、外向きになった瞬間に一度だけ押して次の惑星へ飛ぶ、MIDP 2.0 の
1 ボタンスコアアタック。

## 操作

| キー | 動作 |
|---|---|
| 決定 / `5` / 左ソフトキー | 開始、ジャンプ、即リトライ |
| 右ソフトキー | プレイ中はタイトルへ、タイトルでは 2 回押して終了 |
| タイトルで `0` | サウンド切替 |

飛行中の追加入力は無効。ゲーム画面内の点滅キー、軌道、色、数字だけで操作と状態を示す。

## ビルドと起動

リポジトリの devcontainer 内で実行する。

```sh
samples/planet-jump/build.sh
# samples/planet-jump/dist/PlanetJump.jar
# samples/planet-jump/dist/PlanetJump.jad

samples/planet-jump/build.sh --run
# 加えてヘッドレス起動結果と PNG

samples/planet-jump/test.sh
# 固定小数点三角関数、角度、円衝突、スコア、初期配置を検査
```

devcontainer の準備は [../../docs/MIDLET-DEVELOPMENT.md](../../docs/MIDLET-DEVELOPMENT.md)。
実機へは JAR/JAD を AMS で導入するか、JAR を `samples/prebuilt/` に置いてファームウェアへ
同梱する。

## 進行と制約

最初の 3 着地は半径 25px、間隔 82～97px の安全な配置。その後は間隔、半径、周回速度が
段階的に変わり、移動、崩壊、トゲ惑星、小惑星の順で現れる。生成時の縦間隔は最大 142px、
横位置は画面内へ制限され、常に前の惑星を基準に次候補を置く。

座標・速度・三角関数は 8.8 固定小数点、衝突は距離の二乗で計算する。惑星 8、小惑星 5、
パーティクル 24 を固定配列で再利用し、フレーム中にゲームオブジェクトを生成しない。
目標は 25fps。ネットワークと画像素材は使わず、音が使えない端末では例外を無視して継続する。

主な調整値は `GameCanvas` 冒頭の `FRAME_MS`、`PLAYER_R`、オブジェクト上限、`jump()` の
速度、`StageGenerator.placeAfter()` の半径と距離、各難易度要素の `progress` 閾値である。

## ライセンス

PlanetJump のソース、テスト、ビルドスクリプトは [MIT License](LICENSE)、Copyright (c) 2026
ohayoyogi です。リポジトリのランタイムとその他のコンポーネントはルートの
[GNU GPL version 2](../../LICENSE) など、それぞれのライセンスに従います。

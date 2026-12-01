# 惑星ジャンプ（PlanetJump）

惑星の表面を周回し、外向きになった瞬間に一度だけ押して次の惑星へ飛ぶ、MIDP 2.0 向けの 1 ボタンスコアアタックゲームです。

## 操作

| キー | 動作 |
|---|---|
| 決定 / `5` / 左ソフトキー | 開始、ジャンプ、即リトライ |
| 右ソフトキー | プレイ中はタイトルへ戻る。タイトル画面では 2 回押して終了 |
| タイトル画面で `0` | サウンド切替 |

飛行中の追加入力は無効です。ゲーム画面内の点滅キー、軌道、色、数字だけで操作と状態が分かる設計になっています。

## ビルドと起動

リポジトリの devcontainer 内で実行します。

```sh
samples/planet-jump/build.sh
# → samples/planet-jump/dist/PlanetJump.jar
# → samples/planet-jump/dist/PlanetJump.jad

samples/planet-jump/build.sh --run
# → 上記に加えてヘッドレス起動結果と PNG を生成

samples/planet-jump/test.sh
# → 固定小数点三角関数、角度、円衝突、スコア、初期配置を検査
```

devcontainer の準備は [MIDlet 開発環境](../../docs/MIDLET-DEVELOPMENT.md) を参照してください。
実機へ導入する場合は、JAR / JAD を AMS からインストールするか、JAR を `samples/prebuilt/` に配置してファームウェアへ同梱します（配布パッケージがある場合は [カスタムイメージ](../../docs/CUSTOM-IMAGE.md) の差し替え手順も利用できます）。

## 進行と設計制約

- 最初の 3 着地は半径 25 px、間隔 82〜97 px の安全な配置から始まり、その後は間隔・半径・周回速度が段階的に変化し、移動惑星、崩壊惑星、トゲ惑星、小惑星の順に要素が増えます。生成時の縦間隔は最大 142 px、横位置は画面内に制限し、常に前の惑星を基準に次の到達可能候補を配置します。
- 座標・速度・三角関数は 8.8 固定小数点、衝突判定は距離の二乗で計算します。惑星 8、小惑星 5、パーティクル 24 を固定長配列で再利用し、フレーム中にゲームオブジェクトを生成しません。
- 目標フレームレートは 25 fps です。ネットワークと画像素材は使用せず、音声が使えない端末では例外を無視して継続します。
- 主な調整値は `GameCanvas` 冒頭の `FRAME_MS`、`PLAYER_R`、オブジェクト上限、`jump()` の速度、`StageGenerator.placeAfter()` の半径と距離、各難易度要素の `progress` 閾値です。

## ライセンス

PlanetJump のソース、テスト、ビルドスクリプトは [MIT License](LICENSE)、Copyright (c) 2026 ohayoyogi です。リポジトリのランタイムとその他のコンポーネントはルートの [GNU GPL version 2](../../LICENSE) など、それぞれのライセンスに従います。

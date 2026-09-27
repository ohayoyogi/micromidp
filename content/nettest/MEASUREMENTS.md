# Linux HTTP 検証

Linux の HTTP 実装を `scripts/nettest-server.py` と 2 つの MIDlet で確認します。対象はローカル通信です。ターゲット別の対応範囲は [対応状況](../../docs/STATUS.md) を参照してください。

## 前提

- JDK 8 と `scripts/build-content.sh` で作った preverify 済みの `out/nettest.jar`、`out/netsuite.jar`
- Linux の phoneME ビルド（armhf または i386）
- Python 3 と `timeout` が使える Linux ホスト

## 実行

リポジトリのルートから実行します。`CPU=arm` と `armhf` は armhf ビルド用です。i386 ビルドでは `CPU=i386` と `i386` に置き換えます。`installMidlet` が表示する suite ID はインストールごとに確認します。

```sh
python3 scripts/nettest-server.py &
JDK8=/path/to/jdk8 scripts/build-content.sh

REPO="$PWD"
ABI=armhf
CPU=arm
B="$REPO/build/linux/$ABI/midp"
BIN="$B/bin/$CPU"
CFG="$BIN/jwc_properties.ini"
BACKUP=$(mktemp)
cp "$CFG" "$BACKUP"
trap 'cp "$BACKUP" "$CFG"; rm -f "$BACKUP"' EXIT

# 未署名 suite の要求ごとの許可ダイアログを、この検証の間だけ抑止する。
sed -i '/^\[internal\]/a vkvm.unsigned.domain = maximum' "$CFG"
grep -q '^vkvm\.unsigned\.domain = maximum' "$CFG"
cd "$BIN"

# JAR を替えて nettest、netsuite の順にそれぞれ実行する。
JAR=nettest
cp "$REPO/out/$JAR.jar" "/tmp/$JAR.jar"
VKVM_STORAGE_ROOT="$B/appdb" VKVM_CONFIG_ROOT="$B/lib" \
  ./installMidlet "file:////tmp/$JAR.jar"
SUITE_ID=1 # installMidlet が表示した ID に置き換える
VKVM_STORAGE_ROOT="$B/appdb" VKVM_CONFIG_ROOT="$B/lib" \
  timeout 180 ./runMidlet "$SUITE_ID"

JAR=netsuite
cp "$REPO/out/$JAR.jar" "/tmp/$JAR.jar"
VKVM_STORAGE_ROOT="$B/appdb" VKVM_CONFIG_ROOT="$B/lib" \
  ./installMidlet "file:////tmp/$JAR.jar"
SUITE_ID=2 # netsuite の installMidlet が表示した ID に置き換える
VKVM_STORAGE_ROOT="$B/appdb" VKVM_CONFIG_ROOT="$B/lib" \
  timeout 180 ./runMidlet "$SUITE_ID"

cp "$BACKUP" "$CFG"
rm -f "$BACKUP"
trap - EXIT
```

NetSuite は 12 項目を実行し、成功時に `== 12 pass, 0 fail` を出します。未署名 suite への権限変更は検証専用です。最後に設定ファイルを復元し、途中でシェルが終了した場合も `trap` が復元します。スタックを再ビルドした場合は、生成された `jwc_properties.ini` に対して再設定してください。

`file:////tmp/...` のスラッシュは 4 本必要です。`installMidlet` の URL 処理により、3 本では絶対パスが正しく渡りません。非 tty で `timeout` がプロセスを終了させると標準出力が失われる場合は、`script` で擬似端末を与えて実行結果を採取してください。

## 合格条件

`nettest` は接続経路の smoke test です。`netsuite` は GET、HEAD、POST、4xx/5xx、chunked、バイナリ本文、要求ヘッダ、リダイレクト、途中切断、接続拒否、40 回の反復接続を確認します。MIDlet の出力とサーバーログの両方で判断します。

- HTTP の 3xx は自動追跡せず、状態と `Location` を MIDlet に渡す。
- 途中切断はハングせず、1000 バイト全量を受け取らない。`IOException` または 1000 バイト未満の短い読み取りを受け入れる。
- 接続拒否はハングせず `IOException` になる。
- 反復接続後もファイルディスクリプタが増え続けない。
- `socket://` は未署名 suite のセキュリティポリシーにより拒否される場合がある。

## 記録済みの検証範囲

コミット `55440e6b`（2026-09-20）で armhf と i386 の NetSuite はそれぞれ **12 pass、0 fail** でした。

| ABI | ホスト | ツールチェーン |
|---|---|---|
| armhf | aarch64 / Ubuntu | `arm-linux-gnueabihf-` GCC 9、Temurin 8 |
| i386 | x86_64 / Ubuntu 24.04.4（WSL2） | `-m32` GCC 13.3.0、Temurin 8（1.8.0_504） |

40 回の反復接続後も開いているソケットは 2 本でした。サーバーログの `GET /hello.txt` は NetSuite で 42 件（`get` 1、`header` 1、`repeat` 40）、nettest で 2 件です。ほかに `HEAD /hello.txt`、`POST /echo`、`GET /missing`（404）、`GET /boom`（500）、`GET /chunked`、`GET /binary`、`GET /redirect`（302）、`GET /cut` を確認しました。`refused` はポート 9 への接続なのでサーバーログには出ません。

記録した途中切断の結果は `IOException`、0 ms でした。合格条件は例外と短い読み取りの両方を許容します。実測はその ABI・ホスト・コミットに限定され、画面描画や他のターゲットの通信を保証しません。

# ネットワークの挙動（Linux armhf、2026-09-20）

**直す前と直した後の両方を、同じ手順で測ったものです。**

**これは #78 の作業を始める前の記録です。比較対象が無ければ「直った」と言えません。**
実装後に同じ手順で取り直し、この文書と並べてください。

測定した構成: `build/linux/armhf` の `runMidlet`、suite ID 2（`nettest.jar`、未署名）、
応答側は `scripts/nettest-server.py`（127.0.0.1:8080）。

## 結論を 2 つに分ける

**この 2 つは別の問題です。実装で解けるのは後者だけです。**

### 1. 許可ダイアログで止まる（ネットワークの実装とは無関係）

**素の `runMidlet` は `Connector.open()` で永久に止まります。例外は出ません。**

```
[nettest] url = http://127.0.0.1:8080/hello.txt
（以降 90 秒間、何も出ない）
```

止まっている間も **VM は生きています**。スレッドの状態は

```
tid=577993 state=S wchan=hrtimer_nanosleep    メインスレッド（スライスを回し続けている）
tid=577995 state=S wchan=futex_wait_queue_me  待たされている側
```

**画面を見るまで理由は分かりませんでした。** `/dev/fb0` を吸い出すと MIDP の許可ダイアログでした。

```
Is it OK to Use ...
nettest wants to send and receive data using the network. This will use airtime
[No]                                                                      [Yes]
```

**ヘッドレスの `runMidlet` には答える入力が無いので、ここで永久に待ちます。**

**`jwc_properties.ini` の `security.domain` では変えられません。** crypto 無しの
verifier（`midp/src/ams/verifier/without_crypto/classes/com/sun/midp/installer/VerifierImpl.java:66`）が
未署名 suite を `unidentified_third_party` に**固定で返し**、このプロパティを読みません。
内蔵ポリシー（`_policy.txt.JTWI`）の該当ドメインは `session(session): net_access`、
つまり**セッションごとに確認を出す**設定です。

**答えるには `VKVM_TEST_KEYS=-7`**（ソフトキー 2 = 画面右下の Yes）。
`javacall/implementation/midp/main.c:167` の仕組みで、最初のキーまで 8 秒待ちます。

**恒久対応は [#91](https://github.com/ohayoyogi/micromidp/issues/91) で検討します。**
署名しても解決しないこと（ビルドに入っている verifier が `without_crypto` で、
ドメインを固定で返す）も、そちらに調査済みとして書いてあります。

### 2. 名前解決で失敗する（ここが #78 の対象）

ダイアログに答えると、**4 段すべてが同じ 1 つの理由で落ちます。**

```
open     8036ms OK
connect  1030ms EXC javax.microedition.io.ConnectionNotFoundException: Could not resolve hostname
read     1030ms EXC javax.microedition.io.ConnectionNotFoundException: Could not resolve hostname
socket   1028ms EXC javax.microedition.io.ConnectionNotFoundException: Could not resolve hostname
```

**読みかた:**

- **`open` は成功します。** プロトコルハンドラは存在し、`Connector.open` 自体は
  ネットワークに触りません。8,036ms はダイアログを待っていた時間です。
- **`connect` で初めてソケット層に降り、そこで落ちます。** 1,030ms は
  「即座に失敗」であって、ハングでも再試行でもありません。
- **`socket://` も同じ例外です。** HTTP 固有の問題ではなく、その下の層の問題であることを意味します。
- **例外は `Could not resolve hostname`。** `127.0.0.1` は解決の要らないリテラルなので、
  **名前解決が試みられて失敗しているのではなく、`javacall_network_gethostbyname_start` が
  `JAVACALL_FAIL` を返しているだけ**です（`javacall/implementation/stubs/midp/network.c:126`）。
  **つまり「最初に呼ばれる 1 本」がここだというだけで、他の 27 本は一度も呼ばれていません。**

**サーバ側には接続が 1 件も来ません。** `scripts/nettest-server.py` のログに残るのは
手動の `curl` だけです。**ソケットは作られてすらいません。**

## 直った後（2026-09-20、同じ手順）

```
open     8040ms OK
connect  1112ms OK http 200
read     1027ms OK 19B hello from nettest
socket    949ms EXC java.lang.SecurityException: Target port denied to untrusted applications
```

**サーバのログに MIDlet からの `GET /hello.txt` が 2 件残ります。**
MIDlet の出力だけでは「繋がった」と「繋がったつもり」が区別できないので、**こちらが本当の合格条件**です。

**2 件であって 3 件ではありません。** `open` は接続しないためで、
それは直す前の測定（`open` が即座に OK を返していたこと）がそのまま示しています。

**この「2 件」は nettest の基準です。netsuite には当てはまりません**（そちらは下記）。
同じ文書に両方があるので取り違えやすく、**実際に取り違えた実例があります。**

### 名前解決も非同期になりました（同日）

`127.0.0.1` はリテラルなので解決が要りません。**実際に解決が要る名前**でも通ります。

```
[nettest] url = http://localhost:8080/hello.txt
open     8037ms OK
connect  1399ms OK http 200
read     1030ms OK 19B hello from nettest
```

**`connect` がリテラルの 1,035ms に対して 1,399ms なのが、非同期経路を通った証拠です。**
`localhost` は `/etc/hosts` にあり解決自体は 1ms 未満なので、同期実装なら差は出ません。
増えた約 360ms は `WOULD_BLOCK` → ポンプ → イベント → `_finish` の往復、
つまりスライス数回分です。

**VM が止まらないことの根拠は構造です。** `getaddrinfo` はこのディレクトリ全体で
`network.c` の `resolve_thread()` 内**1 箇所**にしかなく、VM スレッドから到達する経路がありません。
**遅い解決を実測で示すことはできませんでした** — このホストの DNS は応答が速く
（存在しない名前でも 18ms）、待たせる手段が無いためです。

**4 段目の `socket://` は失敗したままですが、理由が変わりました。**
`Could not resolve hostname`（ソケット層が無い）から
`SecurityException: Target port denied to untrusted applications`
（**MIDP のセキュリティポリシーが未署名 suite に生ソケットを許さない**）へ。
**これは正しい動作で、実装の不足ではありません。** 未署名 suite が任意のポートへ
生ソケットを開けてしまう方が問題です。[#91](https://github.com/ohayoyogi/micromidp/issues/91)
の署名・ドメインの議論と同じ根です。

## 検証マトリクス（content/netsuite、同日）

`nettest` は「そもそも何か起きるか」。その先は `netsuite` が見ます。

```
get       PASS 200 hello from nettest
head      PASS 200 len=19
post      PASS 200 echo:payload
http404   PASS got 404
http500   PASS got 500
chunked   PASS 200 first-second-third
binary    PASS 256B
header    PASS seen=abc
redirect  PASS 302 -> /hello.txt
cut       PASS threw 0ms java.io.IOException
refused   PASS 1ms javax.microedition.io.ConnectionNotFoundException
repeat    PASS 40x
== 12 pass, 0 fail
```

**`redirect` は「追わない」ことが正解です。** MIDP は 3xx を自動で追わず、状態と
`Location` を MIDlet に渡します。**黙って追う実装のほうがバグ**で（通信料がかかり、
信頼ドメインの外へ出うる）、この項目はその挙動を固定するためにあります。

**`cut` は例外でも短い読み取りでも合格**とし、どちらだったかを表示します。
どちらも同じ事象の妥当な解釈で、**要点は「待たされない」こと**だからです。

**FD は漏れません。** 40 回接続しても開いているソケットは 2 本のまま（`/proc/<pid>/fd`）。

**netsuite のサーバ側の基準は `GET /hello.txt` が 42 件**です。nettest の 2 件とは別物です。

| | |
|---|---|
| `get` | 1 |
| `header` | 1（`setRequestProperty` の確認にも `/hello.txt` を使うため） |
| `repeat` | 40 |
| **計** | **42** |

残る項目もそれぞれ 1 件ずつログに出ます — `HEAD /hello.txt`、`POST /echo`、
`GET /missing`(404)、`GET /boom`(500)、`GET /chunked`、`GET /binary`、
`GET /redirect`(302)、`GET /cut`。**`refused` だけは出ません**（ポート 9 宛てで、
誰も聴いていないのが期待する結果だからです）。

**接続が残っていると計測がおかしくなります。** 中断した前回の実行が接続を掴んだままだと
`connect` が 14,610ms になった実例があります（サーバ側に `BrokenPipeError` が 1 件残るのが手がかり）。
プロセスを掃除してからの再実行では 5ms でした。**経路が遅いのではありません。**

**このマトリクスは許可ダイアログのせいで走りませんでした。** `ONESHOT` は
**1 要求につき 1 回**確認するので、キー 5 個では 5 項目しか通りません（実測）。
`vkvm.unsigned.domain` を `jwc_properties.ini` の `[internal]` に置くと回避できます。
**出荷される ini には入れないこと** — 未署名 suite にそのドメインの権限を渡す設定です。

```ini
vkvm.unsigned.domain = maximum
```

**`jwc_properties.ini` はスタックのビルドで再生成されます。** スタックを建て直すたびに
消えるので、そのつど入れ直してください。**症状は「MIDlet が 1 行も出力しない」**で、
ネットワークの不具合に見えます（実際に一度そう誤診しました）。

## 確認した ABI

**armhf と i386 の両方で、同じ 12 項目が通ります。**

| | armhf | i386 |
|---|---|---|
| 結果 | 12 pass, 0 fail | **12 pass, 0 fail** |
| 生成物 | `ELF 32-bit LSB, ARM` | `ELF 32-bit LSB pie, Intel 80386` |
| ホスト | aarch64 / Ubuntu（`arm-linux-gnueabihf-`） | x86_64 / Ubuntu 24.04.4（WSL2、`-m32`） |
| gcc | 9（クロス） | 13.3.0 |
| JDK | Temurin 8 | Temurin 8（1.8.0_504） |
| コミット | `55440e6b` | `55440e6b` |

**i386 は aarch64 のホストでは建てられません** — CLDC はビルド中に生成器を**実行**するので、
ホストが対象 ABI を実行できる必要があります。`scripts/build-phoneme-linux.sh` が
`Cannot build i386 generators on aarch64` と明示的に拒否します
（[#92](https://github.com/ohayoyogi/micromidp/issues/92)）。

**i386 でも `socket://` は `SecurityException` で止まります** — armhf と同じで、
MIDP のポリシーが未署名 suite に生ソケットを許さないためです。**実装の不足ではありません。**

## 再現手順

```sh
python3 scripts/nettest-server.py &
JDK8=/path/to/jdk8 scripts/build-content.sh

B=$PWD/build/linux/armhf/midp
cp out/nettest.jar /tmp/nettest.jar
VKVM_STORAGE_ROOT=$B/appdb VKVM_CONFIG_ROOT=$B/lib \
    $B/bin/arm/installMidlet "file:////tmp/nettest.jar"      # ID を控える

cd $B/bin/arm                                                # jwc_properties.ini のある場所
script -q -c "env VKVM_STORAGE_ROOT=$B/appdb VKVM_CONFIG_ROOT=$B/lib \
    VKVM_TEST_KEYS=-7,-7,-7,-7 timeout 90 ./runMidlet <ID>" /dev/null
```

**`script` で pty を与えるのは、phoneME の stdout が非 tty で全バッファリングされ、
`timeout` で kill すると出力が丸ごと消えるためです。**
`stdbuf -o0` はこのホストでは使えません（`runMidlet` が 32bit、ホストの libstdbuf が 64bit）。

**`installMidlet` に渡す URL はスラッシュ 4 本です。** `FileInstaller.getUrlPath()` が
`file:///` を 8 文字まるごと剥がすため、3 本だと絶対パスが相対に落ちます。

画面を確認する場合は `/dev/fb0` を吸い出します（このホストは 1280x800x32、
MIDP の描画は中央 176x210）。**別の `runMidlet` が動いていると前の画面が残るので、
`dd if=/dev/zero of=/dev/fb0` で消してから実行してください。**
実際にこれで 29 日前のプロセスの残像を自分の画面と取り違えました。

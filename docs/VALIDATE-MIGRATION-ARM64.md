# 移行候補をARM64 Linuxで検証する

phoneMEソース直接管理への移行候補をARM64 Linuxホストでクリーンビルドし、armhf版の
Linuxスタックとlibretro検証フロントエンドを実行する手順です。通常の構成と生成物は
[Linuxスタック](LINUX.md) および [libretro検証フロントエンド](../targets/libretro/README.md)
を参照してください。

この構成で作るVMはARM64ではなく32-bit armhfです。CPUとLinuxカーネルがAArch32を実行でき、
armhfローダーとランタイムが導入されている必要があります。macOS、Windows ARM64、および
AArch32を実行できないARM64 Linuxはこの検証の対象外です。

## 1. 必要な環境を用意する

必要なのはARM64版JDK 8、GNU Make、ホスト用GCC、およびarmhfクロスC/C++ツールチェーンと
実行ランタイムです。Debian/Ubuntu系の例は次のとおりです。パッケージ名はディストリビューション
に合わせて読み替えてください。

```sh
sudo dpkg --add-architecture armhf
sudo apt update
sudo apt install \
  git make gcc g++ \
  gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf \
  libc6:armhf libstdc++6:armhf libgcc-s1:armhf
```

## 2. 候補を独立checkoutする

既存checkoutを再利用せず、新規cloneを作ります。

```sh
git clone --branch migration/phoneme-direct --single-branch \
  https://github.com/ohayoyogi/micromidp.git micromidp-phoneme-direct
cd micromidp-phoneme-direct

EXPECTED='<検証責任者から指定された40桁のcandidate SHA>'
ACTUAL=$(git rev-parse HEAD)
test "$ACTUAL" = "$EXPECTED"
test -z "$(git status --porcelain)"
```

## 3. 構成判定を確認する

`/path/to/jdk8`をARM64版JDK 8の実パスへ変更します。

```sh
export JDK8=/path/to/jdk8
uname -a
uname -m
"$JDK8/bin/javac" -version
scripts/build-phoneme-linux.sh --print-config
```

設定出力では次を確認します。

```text
LINUX_ARCH    armhf
RUNNER_CPU    arm
CROSS_PREFIX  arm-linux-gnueabihf-
LINUX_OUT     .../build/linux/armhf
```

値の区切りは実際にはタブです。ビルド冒頭の実行プローブが失敗した場合はコンパイルエラーと
扱わず、armhfローダー、ランタイム、カーネル、CPUのAArch32対応を先に確認します。

## 4. Linuxスタック、フロントエンド、MIDletをビルドする

新規cloneなので、既存生成物を消す操作は不要です。

```sh
scripts/build-phoneme-linux.sh
make -C targets/libretro frontend
scripts/build-content.sh
```

生成物が32-bit ARMであることを確認します。

```sh
file build/linux/armhf/midp/bin/arm/runMidlet
file build/libretro/armhf/test_frontend_pme
```

どちらも `ELF 32-bit` とARM/EABIを示す必要があります。

## 5. 独立した実行領域を作る

検証ごとに新しいUTC時刻のフォルダを使います。これにより、以前インストールしたsuiteや保存
データが結果へ混ざりません。

```sh
RUN_ID=$(date -u +%Y%m%dT%H%M%SZ)
EVIDENCE="$PWD/build/validation/arm64-$RUN_ID"
SYSTEM="$EVIDENCE/system"
SAVE="$EVIDENCE/save"
mkdir -p "$SYSTEM/micromidp" "$SAVE"

cp -a build/linux/armhf/midp/lib "$SYSTEM/micromidp/"
cp -a build/linux/armhf/midp/appdb "$SYSTEM/micromidp/"
cp build/linux/armhf/midp/bin/arm/jwc_properties.ini \
  "$SYSTEM/micromidp/lib/"

{
  printf 'candidate=%s\n' "$ACTUAL"
  uname -a
  "$JDK8/bin/javac" -version
  arm-linux-gnueabihf-gcc --version | head -n 1
  git status --short --branch
  file build/linux/armhf/midp/bin/arm/runMidlet
  file build/libretro/armhf/test_frontend_pme
} > "$EVIDENCE/environment.txt" 2>&1
```

## 6. 300フレーム実行する

```sh
set -o pipefail
VITAKVM_SAVE_DIR="$SAVE" \
VITAKVM_DUMP=150 \
VITAKVM_DUMP_FILE="$EVIDENCE/frame150.ppm" \
build/libretro/armhf/test_frontend_pme x \
  "$SYSTEM" "$PWD/out/planetjump.jar" 300 \
  2>&1 | tee "$EVIDENCE/run.log"
```

終了コードが0であり、`run.log`に次が現れることを確認します。

```text
installed as suite 2
started 2
BOOT ... ms to the first MIDlet frame
dumped frame 150
after 300 retro_run calls
distinct frames  : 1以上
final geometry   : 370x210
done
```

suite IDの数値は保存領域の状態に依存しますが、この手順では新しい保存領域を使うため通常は2です。
音声デバイスがない環境の `Players will run and be silent` は想定内です。

最後に画像とcheckout状態を記録します。

```sh
file "$EVIDENCE/frame150.ppm" | tee "$EVIDENCE/frame.txt"
sha256sum "$EVIDENCE/frame150.ppm" | tee "$EVIDENCE/frame.sha256"
git status --short --branch > "$EVIDENCE/git-status-after.txt"
printf 'evidence: %s\n' "$EVIDENCE"
```

報告には候補SHA、検証日時、機種、OS、カーネル、JDKとツールチェーンのバージョン、
`environment.txt`、`run.log`、`frame150.ppm`、`frame.sha256`を含めます。ビルド成功、プロセス
起動、描画の変化は別々の結果として記録してください。実行環境の情報を含む生ログはローカルに
保管し、公開PRには承認者、候補SHA、環境の概要、確認範囲、結果だけを記載します。

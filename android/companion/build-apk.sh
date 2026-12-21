#!/usr/bin/env bash
set -euo pipefail
umask 077
cd "$(dirname "$0")"
source ./env.sh
node --check assets/app.js
python3 - <<'PY'
from pathlib import Path
import re
activity = next(Path('src/android').rglob('MainActivity.java')).read_text()
allow = re.search(r'file.matches\("([^"]+)"',activity)[1]
for file in ['index.html'] + re.findall(r'(?:src|href)="([^":#]+)"', Path('assets/index.html').read_text()):
    if not re.fullmatch(allow,file) or not (Path('assets') / file).is_file():
        raise SystemExit('Missing or blocked asset: ' + file)
print('WebView asset whitelist passed')
PY
echo "c474d2eaebc8b7d9ff019d9bec37ede5d8d9a102ceae5fcec39b79cee0402c98  $JSCH_JAR" | sha256sum -c -
mkdir -p build
stage=$(mktemp -d build/apk.XXXXXX)
trap 'rm -rf "$stage"' EXIT
mkdir "$stage/classes" "$stage/dex"
"$BT/aapt2" compile --dir res -o "$stage/res.zip"
"$BT/aapt2" link --manifest src/android/AndroidManifest.xml -I "$ANDROID_JAR" -A assets -o "$stage/base.apk" "$stage/res.zip"
javac --release 11 -cp "$ANDROID_JAR:$JSCH_JAR" -d "$stage/classes" src/{main,android}/java/org/nbtaacp/companion/*.java
jar cf "$stage/app.jar" -C "$stage/classes" .
"$BT/d8" --min-api 33 --lib "$ANDROID_JAR" --output "$stage/dex" "$stage/app.jar" "$JSCH_JAR"
zip -qj "$stage/base.apk" "$stage"/dex/classes*.dex NOTICE
"$BT/zipalign" -f -P 16 4 "$stage/base.apk" "$stage/aligned.apk"
keys="$HOME/.local/share/aacp-companion"
mkdir -p "$keys"
if [[ ! -f "$keys/test.p12" && -f build/test.p12 ]]; then
    echo 'Move build/test.p12 and build/password to ~/.local/share/aacp-companion/ first.' >&2
    exit 1
fi
if [[ ! -f "$keys/test.p12" && ! -f "$keys/password" ]]; then
    openssl rand -hex 32 >"$keys/password"
    keytool -genkeypair -keystore "$keys/test.p12" -storepass:file "$keys/password" -keyalg RSA -keysize 3072 \
        -validity 3650 -alias companion -dname "CN=AACP Companion Local Test"
fi
apk=build/AACP-Companion-test.apk
"$BT/apksigner" sign --ks "$keys/test.p12" --ks-pass file:"$keys/password" --out "$apk" "$stage/aligned.apk"
"$BT/apksigner" verify --verbose "$apk"
"$BT/zipalign" -c 4 "$apk"
sha256sum "$apk"

#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
source ./env.sh

: "${JSCH_JAR:?Set JSCH_JAR to the mwiede JSch jar}"
: "${JSON_JAR:?Set JSON_JAR to an org.json jar for JVM tests}"
: "${ANDROID_JAR:?Set ANDROID_JAR to the Android platform jar}"
java_bin=${JAVA_BIN:-java}
javac_bin=${JAVAC_BIN:-javac}
python_bin=${PYTHON_BIN:-python3}
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
core=(src/main/java/org/nbtaacp/companion/*.java)
host_cp="$out/host:$JSCH_JAR:$JSON_JAR"
mkdir -p "$out/host"

"$javac_bin" --release 11 -Xlint:all -d "$out/host" -cp "$host_cp" "${core[@]}" \
    src/test/java/org/nbtaacp/companion/*.java
"$javac_bin" --release 11 -Xlint:all -d "$out/android" -cp "$ANDROID_JAR:$JSCH_JAR" "${core[@]}" \
    src/android/java/org/nbtaacp/companion/*.java
echo "Android glue compiled with javac --release 11"

"$python_bin" -B tests/fixture.py releases "$out"
"$python_bin" -B tests/fixture.py golden "$out"
"$java_bin" -ea -cp "$host_cp" org.nbtaacp.companion.HostTests "$out" "$python_bin"
"$python_bin" -B tests/fixture.py logs "$out"
diff -u "$out/python.trace" "$out/java.trace"
echo "Python/Java dry-run golden matched ($(wc -l < "$out/python.trace") trace lines)"

if [[ -n ${USBLINK_SOURCE:-} ]]; then
    "$python_bin" -B tests/usb_integration.py "$out" "$USBLINK_SOURCE" "$java_bin" "$host_cp"
fi
if [[ -n ${SSH_TEST_PYTHON:-} ]]; then
    "$SSH_TEST_PYTHON" -B tests/ssh_integration.py "$java_bin" "$host_cp"
fi
node tests/versions.cjs

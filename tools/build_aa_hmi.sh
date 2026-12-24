#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
P1001_JAR="${P1001_JAR:-/tmp/p1001_lsd/p1001-unlinked.jar}"
ECJ_JAR="${ECJ_JAR:-/tmp/p1001_lsd/tools/ecj.jar}"
SRC_DIR="$ROOT/src/aa_hmi"
CLS_DIR="$ROOT/build/aa_hmi_classes"
OUT_JAR="$ROOT/build/aa_hmi.jar"

if [ -x /opt/homebrew/opt/openjdk@21/bin/java ]; then
    JAVA="/opt/homebrew/opt/openjdk@21/bin/java"
    JAR="/opt/homebrew/opt/openjdk@21/bin/jar"
else
    JAVA="java"
    JAR="jar"
fi

if [ ! -f "$P1001_JAR" ]; then
    echo "error: P1001 classpath JAR not found at $P1001_JAR (set P1001_JAR=...)" >&2
    exit 1
fi
if [ ! -f "$ECJ_JAR" ]; then
    echo "error: ECJ 4.6.1 JAR not found at $ECJ_JAR (set ECJ_JAR=...)" >&2
    exit 1
fi

rm -rf "$CLS_DIR" "$OUT_JAR"
mkdir -p "$CLS_DIR"

JAVA_FILES=()
while IFS= read -r -d '' f; do
    JAVA_FILES+=("$f")
done < <(find "$SRC_DIR" -name '*.java' -print0 | sort -z)

echo "Compiling ${#JAVA_FILES[@]} Java overlay sources (-source 1.3 -target 1.1)..."
"$JAVA" -jar "$ECJ_JAR" \
    -source 1.3 -target 1.1 \
    -nowarn \
    -encoding UTF-8 \
    -bootclasspath "$P1001_JAR" \
    -d "$CLS_DIR" \
    "${JAVA_FILES[@]}"

# The Main Menu's Android Auto tile (make aa-icons): served by FwHMI for its
# stock image ids, stock images when missing
ICON_DIR="$ROOT/build/aa_icons"
if ls "$ICON_DIR"/*.png >/dev/null 2>&1; then
    mkdir -p "$CLS_DIR/aa_icons"
    cp "$ICON_DIR"/*.png "$CLS_DIR/aa_icons/"
fi

"$JAR" cf "$OUT_JAR" -C "$CLS_DIR" .
python3 "$ROOT/tools/verify_aa_hmi.py" "$OUT_JAR" "$P1001_JAR"
ls -lh "$OUT_JAR"

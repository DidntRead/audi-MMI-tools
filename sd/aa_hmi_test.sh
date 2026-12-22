#!/bin/ksh
# Zero-flash Phase 2 test launcher for MMI 3G+ P1001 (QNX 6.3.2 SH-4A).
# Run from telnet/SSH on the unit:
#   ksh /mnt/sdcard10t11/aa/aa_hmi_test.sh /mnt/sdcard10t11
#
# This does NOT write to flash (/lsd/ is untouched). Rebooting restores stock HMI.

SD="${1:-/mnt/sdcard10t11}"
JAR_SRC="$SD/aa/aa_hmi.jar"
BIN_SRC="$SD/apps/android_auto"
JAR_TMP=/tmp/aa_hmi.jar
BIN_TMP=/tmp/android_auto
LSD_TMP=/tmp/lsd_aa.sh

if [ ! -f "$JAR_SRC" ]; then
    echo "missing $JAR_SRC" >&2
    exit 1
fi
if [ ! -f "$BIN_SRC" ]; then
    echo "missing $BIN_SRC" >&2
    exit 1
fi

echo "1) Copying aa_hmi.jar and android_auto to /tmp..."
cp "$JAR_SRC" "$JAR_TMP" || exit 1
chmod 644 "$JAR_TMP"
cp "$BIN_SRC" "$BIN_TMP" || exit 1
chmod 755 "$BIN_TMP"

echo "2) Starting android_auto in HMI-owned headless mode (hmi=1)..."
slay -f android_auto 2>/dev/null || true
"$BIN_TMP" "$SD" hmi=1 &
sleep 1

echo "3) Restarting j9 using stock /lsd/lsd.sh flags with DSITRACER=$JAR_TMP..."
sed "s|DSITRACER=/lsd/DSITracer.jar|DSITRACER=$JAR_TMP|" /lsd/lsd.sh > "$LSD_TMP" || exit 1
chmod 755 "$LSD_TMP"
slay -f j9 2>/dev/null || true
sleep 1
cd /lsd && ksh "$LSD_TMP"

echo "Launched. Logs: /tmp/aa-hmi.log, /tmp/lsd_aa.log, $SD/var/android_auto.log"
echo "Reboot (or: slay -f j9; cd /lsd && ksh /lsd/lsd.sh) to return to stock HMI."
echo "Optional persistent install (NOT run automatically):"
echo "  mount -uw /lsd && cp $JAR_TMP /lsd/DSITracer.jar && mount -ur /lsd"
echo "Uninstall:"
echo "  mount -uw /lsd && rm /lsd/DSITracer.jar && mount -ur /lsd"

#!/bin/sh
# Zero-flash Phase 2 test launcher for MMI 3G+ P1001 (QNX 6.3.2 SH-4A).
# Run from telnet/SSH on the unit:
#   sh /mnt/sdcard10t11/aa/aa_hmi_test.sh /mnt/sdcard10t11
#
# This does NOT write to flash (/lsd/ is untouched). Rebooting restores stock HMI.

SD="${1:-/mnt/sdcard10t11}"
JAR="$SD/aa/aa_hmi.jar"
BIN="$SD/apps/android_auto"

if [ ! -f "$JAR" ]; then
    echo "missing $JAR" >&2
    exit 1
fi
if [ ! -x "$BIN" ]; then
    echo "missing $BIN" >&2
    exit 1
fi

echo "1) Starting android_auto in HMI-owned headless mode (hmi=1)..."
slay -f android_auto 2>/dev/null || true
"$BIN" "$SD" hmi=1 &
sleep 1

echo "2) Restarting j9 with $JAR ahead of /lsd/lsd.jxe..."
echo "   NOTE: stock /lsd/lsd.sh checks /lsd/DSITracer.jar; this runs the same"
echo "   modular entry point (de.dreisoft.lsd.LSD) directly from SD card."
echo "   Logs: /tmp/aa-hmi.log and $SD/var/android_auto.log"

VMOPTIONS="-Xbootclasspath:$JAR:/lsd/lsd.jxe"
slay -f j9 2>/dev/null || true
sleep 1
cd /lsd && j9 $VMOPTIONS de.dreisoft.lsd.LSD &

echo "Launched. Reboot (or slay j9 and run /lsd/lsd.sh) to return to stock HMI."
echo "Optional persistent install (NOT run automatically):"
echo "  mount -uw /lsd && cp $JAR /lsd/DSITracer.jar && mount -ur /lsd"
echo "Uninstall:"
echo "  mount -uw /lsd && rm /lsd/DSITracer.jar && mount -ur /lsd"

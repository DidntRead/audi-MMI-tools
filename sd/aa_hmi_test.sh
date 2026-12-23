#!/bin/ksh
# Zero-flash Phase 2 test launcher for MMI 3G+ P1001 (QNX 6.3.2 SH-4A).
# Run from telnet/SSH on the unit:
#   ksh /mnt/sdcard10t11/aa/aa_hmi_test.sh /mnt/sdcard10t11
#
# This does NOT write to flash (/lsd/ is untouched). Rebooting restores stock HMI.
# Because MU9411 marks /mnt/ifs-root/j9/bin/j9 auto-unlink on first exec, place
# the extracted J9 2.3 runtime files in $SD/aa/j9/ (via tools/extract_j9.py).

SD="${1:-/mnt/sdcard10t11}"
JAR_SRC="$SD/aa/aa_hmi.jar"
BIN_SRC="$SD/apps/android_auto"
J9_SRC="$SD/aa/j9"
BIN_TMP=/tmp/android_auto
J9_TMP=/tmp/j9
LSD_TMP=/tmp/lsd_aa.sh
LSD_LOG=/tmp/lsd_aa.log
J9_PID=/tmp/j9_aa.pid

if [ ! -f "$JAR_SRC" ]; then
    echo "missing $JAR_SRC" >&2
    exit 1
fi
if [ ! -f "$BIN_SRC" ]; then
    echo "missing $BIN_SRC" >&2
    exit 1
fi

echo "1) Staging android_auto and J9 runtime to /tmp (loading aa_hmi.jar directly from SD)..."
cp "$BIN_SRC" "$BIN_TMP" || exit 1
chmod 755 "$BIN_TMP"

for f in j9 java.properties libiverel23.so libj9bcv23.so libj9dyn23.so \
         libj9gc23.so libj9hookable23.so libj9jit23.so libj9jpi23.so \
         libj9prf23.so libj9prt23.so libj9thr23.so libj9vm23.so \
         libj9zlib23.so libjclfoun10_23.so; do
    if [ -f "$J9_SRC/$f" ]; then
        cp "$J9_SRC/$f" "/tmp/$f" || exit 1
    elif [ -f "/mnt/ifs-root/j9/bin/$f" ]; then
        cp "/mnt/ifs-root/j9/bin/$f" "/tmp/$f" || exit 1
    else
        echo "missing J9 file $f (checked $J9_SRC and /mnt/ifs-root/j9/bin)" >&2
        echo "aborting without stopping stock j9 (run tools/extract_j9.py -> $J9_SRC)" >&2
        exit 1
    fi
    case "$f" in
        java.properties) chmod 644 "/tmp/$f" ;;
        *) chmod 755 "/tmp/$f" ;;
    esac
done

echo "2) Starting android_auto in HMI-owned headless mode (hmi=1)..."
slay -f android_auto 2>/dev/null || true
"$BIN_TMP" "$SD" hmi=1 &
sleep 1

echo "3) Restarting /tmp/j9 using stock /lsd/lsd.sh flags with DSITRACER=$JAR_SRC..."
sed -e "s|DSITRACER=/lsd/DSITracer.jar|DSITRACER=\"$JAR_SRC\"|" \
    -e 's|\(export LD_LIBRARY_PATH=.*\)|\1:/tmp|' \
    -e 's|\$TIMELOGGER "Before J9 start"|[ -x "$TIMELOGGER" ] \&\& $TIMELOGGER "Before J9 start"|' \
    -e "s|j9 \$VMOPTIONS|$J9_TMP \$VMOPTIONS|g" \
    -e "/\/tmp\/j9 \$VMOPTIONS.*&/a\\
echo \$! > $J9_PID" \
    /lsd/lsd.sh > "$LSD_TMP" || exit 1
chmod 755 "$LSD_TMP"
rm -f "$J9_PID"
slay -f j9 2>/dev/null || true
sleep 1
export DSI_MODE=m
export DSI_PARAMFILE=/HBpersistence/channels.bin
export DSI_RESPONSEFILTER=1
export MALLOC_ARENA_SIZE=32768
export MALLOC_ARENA_CACHE_MAXSZ=32768
export MALLOC_ARENA_CACHE_MAXBLK=32
[ -r /usr/lib/libmc.so ] && export LD_PRELOAD=/usr/lib/libmc.so
export PATH=/j9/bin:/proc/boot:/bin:/sbin:/usr/sbin:/usr/bin:/tmp
export LD_LIBRARY_PATH=.:/proc/boot:/lib:/lib/dll:/usr/lib:/usr/lib/dll:/j9/bin:/mnt/ifs-root/j9/bin:/lsd:/tmp
cd /lsd && ksh "$LSD_TMP" > "$LSD_LOG" 2>&1
sleep 2
[ -f "$LSD_LOG" ] && cp "$LSD_LOG" "$SD/var/lsd_aa.log" 2>/dev/null || true
if [ -f "$J9_PID" ] && kill -0 "$(cat "$J9_PID")" 2>/dev/null; then
    echo "Launched /tmp/j9 (pid=$(cat "$J9_PID")). Logs: /tmp/aa-hmi.log, $LSD_LOG, $SD/var/android_auto.log"
else
    echo "FAIL: /tmp/j9 did not stay running; see $LSD_LOG:" >&2
    cat "$LSD_LOG" >&2
    exit 1
fi
echo "Reboot (or: slay -f j9; sed 's|j9 \$VMOPTIONS|/tmp/j9 \$VMOPTIONS|g' /lsd/lsd.sh | ksh) to return to stock HMI."
echo "Optional persistent install (NOT run automatically):"
echo "  mount -uw /lsd && cp $JAR_SRC /lsd/DSITracer.jar && mount -ur /lsd"
echo "Uninstall:"
echo "  mount -uw /lsd && rm /lsd/DSITracer.jar && mount -ur /lsd"

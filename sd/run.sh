#!/bin/ksh
# run.sh - executed by copie_scr.sh (sd/copie_scr_plain.sh) on SD insert:
#     cd $SDPATH; exec ksh ./run.sh $SDPATH
#
# Copies bin/ (the runner and the unit tools the apps use) to /tmp/mmi_apps
# and starts the runner, the knob-driven menu of the apps in apps/
# (src/runner/README.md). The runner runs each app, with its timeout,
# verdict, var/summary.txt line, slog and core files. It ends with "Leave
# the menu" or when the card is pulled.
#
# Binaries run from /tmp: the FAT32 card may not carry an exec bit, and the
# card can be pulled while a program runs. Everything a run writes goes to
# var/ on the card (the apps run with var/ as cwd).
SDPATH="${1:-${0%/*}}"
case "${SDPATH}" in /*) ;; *) SDPATH=$(cd "${SDPATH}" && pwd) ;; esac   # we cd away
VAR="${SDPATH}/var"
BIN=/tmp/mmi_apps
mkdir -p "${VAR}"
cd "${VAR}" || exit 1

{
    echo "=== run.sh  $(date)  SDPATH=${SDPATH}"
    uname -a
    # aa_hmi restarted j9 earlier in this boot (/tmp survives a card
    # reinsert): keep the HMI's state for when it did not come back
    if [ -f /tmp/lsd_aa.sh ]; then
        echo "aa_hmi left /tmp/lsd_aa.sh: saving the HMI state to aa_state_*"
        pidin > "${VAR}/aa_state_pidin.txt" 2>&1
        sloginfo > "${VAR}/aa_state_slog.txt" 2>&1
        # the 100 % CPU after the restart (io-pkt-v4-hc, EncodeStream):
        # sockets and open files, to compare with aa_hmi's net_stock.txt
        {
            echo "--- netstat -an"; netstat -an
            echo "--- pidin -p EncodeStream fds"; pidin -p EncodeStream fds
            echo "--- pidin -p EncodeStream arg"; pidin -p EncodeStream arg
            echo "--- pidin -p io-pkt-v4-hc fds"; pidin -p io-pkt-v4-hc fds
        } > "${VAR}/aa_state_net.txt" 2>&1
        # a frozen HMI: SIGQUIT makes J9 write a javacore (every Java
        # thread's stack) to IBM_JAVACOREDIR=/tmp; the unit is rebooted after
        # such a run anyway
        J9PID=$(cat /tmp/j9_aa.pid 2>/dev/null)
        if [ -n "${J9PID}" ] && kill -0 "${J9PID}" 2>/dev/null; then
            echo "SIGQUIT to j9 ${J9PID} for a javacore"
            kill -QUIT "${J9PID}"
            sleep 5
        fi
        for f in /tmp/lsd_aa.sh /tmp/lsd_aa.log /tmp/j9_aa.pid /tmp/aa-hmi.log /tmp/javacore* /lsd/javacore*; do
            [ -f "$f" ] && cp "$f" "${VAR}/aa_state_${f##*/}"
        done
    fi
    rm -rf "${BIN}" && mkdir -p "${BIN}"
    cp "${SDPATH}"/bin/* "${BIN}/" && chmod 755 "${BIN}"/*
    rm -f "${VAR}/summary.txt"

    "${BIN}/runner" "${SDPATH}" > "${VAR}/runner_out.log" 2>&1
    RC=$?
    echo "runner exit code: ${RC}"
    # a crashed runner: its slog line and core file, if the card is still in
    if [ ${RC} -ne 0 ] && [ -d "${SDPATH}" ]; then
        sloginfo > "${VAR}/runner_slog.txt" 2>&1
        for f in /HBpersistence/core/runner.* /mnt/persistence/runner.* /tmp/runner.*; do
            [ -f "$f" ] || continue
            echo "core file: $f"
            cp "$f" "${VAR}/" && rm -f "$f"
        done
    fi

    rm -rf "${BIN}"
} > "${VAR}/run.log" 2>&1

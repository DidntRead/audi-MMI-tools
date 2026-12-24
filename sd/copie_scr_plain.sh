#!/bin/ksh
# copie_scr_plain.sh - the card's autorun script, before encoding.
# make sd encodes it into copie_scr.sh (tools/copie_scr.py). The unit's
# proc_scriptlauncher decodes it on card insert and runs it with the card's
# mount path as $1. mount -u remounts the card read-write for var/.
SDPATH=$1
mount -u "${SDPATH}"
cd "${SDPATH}" || exit 1
exec ksh ./run.sh "${SDPATH}"

#!/bin/bash
# mk_sd_img.sh - pack a card layout (make sd) into a raw SD card image.
#
#   tools/mk_sd_img.sh <layout dir> <image> <size MiB>
#
# One MBR partition (type 0x0c, FAT32 LBA) from 1 MiB to the end, filled
# with mtools, so neither root nor a loop device is needed. Runs in the
# mmi-sd-img container (make sd-img). Write it to a card with dd or any
# image writer; the card then holds only this partition's size.
set -euo pipefail

if [[ $# -ne 3 ]]; then
  echo "usage: $0 <layout dir> <image> <size MiB>" >&2
  exit 2
fi
src="${1%/}"
img="$2"
mib="$3"

if [[ ! -f "$src/run.sh" ]]; then
  echo "$src: no card layout, run make sd first" >&2
  exit 1
fi
# FAT32 needs at least 65525 clusters: ~33 MiB with 512-byte clusters.
if ((mib < 64)); then
  echo "$mib MiB: too small for FAT32, give at least 64" >&2
  exit 1
fi
need=$(du -sm "$src" | cut -f1)
if ((need + 8 > mib)); then
  echo "$src needs ${need} MiB, the image has ${mib} MiB: raise SD_IMG_MB" >&2
  exit 1
fi

tmp="$img.part"
rm -f "$tmp"
truncate -s "${mib}M" "$tmp"
echo 'start=2048, type=c' | sfdisk -q --label dos "$tmp"
# Size in 1 KiB blocks: the whole image minus the 1 MiB before the partition.
mkfs.fat -F 32 -n MMIAPPS --offset 2048 "$tmp" $((mib * 1024 - 1024)) >/dev/null
export MTOOLS_SKIP_CHECK=1
# -s recursive, -p -m keep attributes and times (like make sd's cp -p).
mcopy -s -p -m -i "$tmp@@1M" "$src"/* ::/
mv "$tmp" "$img"
echo "$img: ${mib} MiB, FAT32, ${need} MiB used"

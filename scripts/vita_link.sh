#!/bin/sh
# vita_link.sh OUT.elf CC READELF -- objects and libraries...
# Links the Vita ELF, then checks the room between the end of the code segment and the start of the data segment. vita-elf-create appends its SCE
# data (~2.8 KB, grows with the imports) right after the code segment and fails with "Cannot allocate N bytes for SCE data at end of segment 0;
# segment 1 overlaps" when the code happens to end less than that before the data segment's page. Whether it does depends only on the code size,
# so any change can trigger it. When the room is under MIN bytes, relink with a padding block in .rodata just large enough to push the code past
# that page boundary (the room then becomes almost a whole page).
set -e
out=$1; cc=$2; readelf=$3; shift 4
MIN=3584
"$cc" -Wl,-q "$@" -o "$out"
room() {   # bytes between the end of the executable LOAD segment and the start of the next LOAD segment
    "$readelf" -lW "$out" | awk '$1 == "LOAD" { n++; va[n] = strtonum($3); ms[n] = strtonum($6); fl[n] = $7 $8 }
        END { for (i = 1; i < n; i++) if (fl[i] ~ /E/) { print va[i + 1] - (va[i] + ms[i]); exit } print 99999 }'
}
r=$(room)
if [ "$r" -lt "$MIN" ]; then
    dir=$(dirname "$out")
    pad=$((r + 64))
    printf 'const unsigned char vita_link_pad[%d] __attribute__((used, section(".rodata.vita_link_pad"))) = {1};\n' "$pad" > "$dir/vita_link_pad.c"
    "$cc" -c "$dir/vita_link_pad.c" -o "$dir/vita_link_pad.o"
    "$cc" -Wl,-q "$@" "$dir/vita_link_pad.o" -o "$out"
    echo "vita_link: only $r bytes between the code and data segments (vita-elf-create needs ~2.8 KB): relinked with a $pad-byte pad, now $(room)"
fi

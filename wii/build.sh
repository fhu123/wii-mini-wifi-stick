#!/bin/bash
# Builds the Wii programs with devkitPPC (tested with gcc 16.2.0).
#   docker run --rm -v "$PWD":/src devkitpro/devkitppc bash /src/wii/build.sh
set -euo pipefail
: "${DEVKITPRO:=/opt/devkitpro}"
export PATH="$DEVKITPRO/devkitPPC/bin:$DEVKITPRO/tools/bin:$PATH"
cd "$(dirname "$0")"; O=$DEVKITPRO/libogc; N=()
if grep -qE 'READSECTORS\)\((.*DISC_INTERFACE|struct)' "$O/include/ogc/disc_io.h"; then N=(-DDISK_NEU); fi
for z in P:an-pc W:an-wii A:alles-aus; do
    powerpc-eabi-gcc -O2 -Wall -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -DZIEL="'${z%%:*}'" "${N[@]}" \
        -I"$O/include" src/main.c -o /tmp/t.elf -L"$O/lib/wii" -lwiiuse -lbte -logc -lm
    elf2dol /tmp/t.elf "../pi/${z#*:}/boot.dol"
done
# Cockpit: needs ppc-libpng and ppc-zlib (portlibs) and libfat-ogc
P=$DEVKITPRO/portlibs/ppc
cd src
powerpc-eabi-gcc -O2 -Wall -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float "${N[@]}" -I"$O/include" -I"$P/include" \
    cockpit.c -o /tmp/t.elf -L"$P/lib" -L"$O/lib/wii" -lpng -lz -lfat -lwiiuse -lbte -logc -lm
elf2dol /tmp/t.elf ../../pi/cockpit/boot.dol
echo BUILD-OK

#!/bin/sh
set -eu
mkdir -p build
powerpc64-linux-gnu-as -mbig -mppc64 -o build/scalar.o tests/scalar.s
powerpc64-linux-gnu-ld -z max-page-size=4096 -T tests/offset.ld -o tests/scalar.elf build/scalar.o
"${AS_SPU:-../bu/build/gas/as-new}" -o build/vector.o tests/vector.s
"${LD_SPU:-../bu/build/ld/ld-new}" -T link.ld -o tests/vector.elf build/vector.o
"${AS_SPU:-../bu/build/gas/as-new}" -o build/mail.o tests/mail.s
"${LD_SPU:-../bu/build/ld/ld-new}" -T link.ld -o tests/mail.elf build/mail.o

#!/bin/sh
set -eu
for name in transform mix logic branch compare; do
 ${AS_SPU:-../bu/build/gas/as-new} -o $name.o $name.s
 ${LD_SPU:-../bu/build/ld/ld-new} -T link.ld -o $name.elf $name.o
 ${DUMP_SPU:-../bu/build/binutils/objdump} -d $name.elf > $name.dis
done

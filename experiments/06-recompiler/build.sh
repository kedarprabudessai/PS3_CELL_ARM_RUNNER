#!/bin/sh
set -eu
python3 translate.py
T=aarch64-linux-gnu
$T-gcc-13 -O3 -ffp-contract=off -ffreestanding -fno-stack-protector -fPIE -I${HEADERS:-../tools/usr/include} -c test.c
# Link-only symbol stubs. Runtime loads the device's Android system libraries.
for lib in libc; do
 $T-nm -u test.o | awk -v lib="$lib" '$1=="U" && (($2~/^vk/)==(lib=="libvulkan")){print ".global "$2"\n.type "$2",%function\n"$2": ret"}' > "$lib.s"
 $T-as "$lib.s" -o "$lib.o"
 $T-ld -shared -soname "$lib.so" "$lib.o" -o "$lib.so"
done
$T-ld -pie --dynamic-linker=/system/bin/linker64 -z now test.o ./libc.so -o test6
$T-objdump -d test6 > disassembly.txt

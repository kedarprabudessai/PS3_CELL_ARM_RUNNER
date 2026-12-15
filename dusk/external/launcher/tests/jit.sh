#!/bin/sh
set -eu
D=build/library
T=aarch64-linux-gnu
$T-gcc-13 -O3 -ffreestanding -ffp-contract=off -fno-stack-protector -ffunction-sections -fPIC -c launcher/tests/jit.c -o "$D/jit.o"
$T-ld -pie --gc-sections --dynamic-linker=/system/bin/linker64 "$D/jit.o" "$($T-gcc-13 -print-libgcc-file-name)" "$D/liblog.so" "$D/libc.so" -o "$D/jit"

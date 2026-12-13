#!/bin/sh
set -eu
mkdir -p build
"$AS_SPU" -o build/bytes.o bytes.s
"$LD_SPU" -T ../link.ld -o build/bytes.elf build/bytes.o
python3 ../translate.py build/bytes.elf build/vector.h
aarch64-linux-gnu-gcc-13 -O2 -Ibuild -ffreestanding -nostdlib -static -no-pie -fno-stack-protector bytes.c -o build/bytes

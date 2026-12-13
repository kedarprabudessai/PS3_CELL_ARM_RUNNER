#!/bin/sh
set -eu
mkdir -p build
(
 cd build
 python3 ../assets.py
 powerpc64-linux-gnu-as -mbig -mppc64 -o tide.o ../tide.s
 powerpc64-linux-gnu-ld -m elf64ppc -T ../../ppe.ld -o tide.elf tide.o
 python3 ../../ppe.py tide.elf tide_ppe.h
)
aarch64-linux-gnu-gcc-13 -DTIDE -O3 -ffp-contract=off -ffreestanding -fno-stack-protector -fPIC -Ibuild -c guest.c -o build/cpu.o
TIDE=1 sh ../orbit/build.sh

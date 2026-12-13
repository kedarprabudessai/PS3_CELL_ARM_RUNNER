#!/bin/sh
set -eu
python3 vectors.py
python3 translate.py
gcc -O3 -mavx2 x86.c -o test-x86
./test-x86 <vectors.bin
objdump -d -M intel test-x86 > x86-disassembly.txt
aarch64-linux-gnu-as arm.s -o arm.o
aarch64-linux-gnu-ld -static arm.o -o test-arm
aarch64-linux-gnu-objdump -d --disassemble=_start test-arm > arm-disassembly.txt
qemu-aarch64 -cpu cortex-a76 ./test-arm
echo "AArch64 QEMU PASS: 4096 vectors per path"

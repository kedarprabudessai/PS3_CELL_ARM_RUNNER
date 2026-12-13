#!/bin/sh
set -eu
gcc -O3 -march=x86-64-v3 -ffp-contract=off runtime.c -o laptop
aarch64-linux-gnu-gcc-13 -O3 -ffreestanding -fno-stack-protector -nostdlib -static -no-pie runtime.c -o phone

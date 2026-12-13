#!/bin/sh
set -eu
mkdir -p build
powerpc64-linux-gnu-gcc-13 -m32 -mcpu=cell -ffreestanding -fno-pic -fno-pie \
 -fno-stack-protector -fno-asynchronous-unwind-tables -O2 -S relay/worker.c -o build/worker.s
powerpc64-linux-gnu-as -mbig -mppc64 -o build/worker.o build/worker.s
powerpc64-linux-gnu-as -mbig -mppc64 -o build/start.o relay/start.s
powerpc64-linux-gnu-ld -m elf64ppc -T relay/relay.ld -o build/relay.elf build/start.o build/worker.o

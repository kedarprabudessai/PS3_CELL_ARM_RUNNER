#!/bin/sh
# Run from dusk/. The original guest fixture is checked in.
set -eu
mkdir -p build
python3 ppe.py tests/offset.elf build/offset.h
aarch64-linux-gnu-gcc-13 -O2 -I. -Ibuild -ffreestanding -nostdlib -static -no-pie -fno-stack-protector tests/loader.c -o build/loader-test

#!/bin/sh
set -eu
aarch64-linux-gnu-gcc-13 -O3 -ffreestanding -fno-stack-protector -nostdlib -static -no-pie bench.c -o bench

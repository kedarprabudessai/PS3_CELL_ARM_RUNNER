#!/bin/sh
# Run from dusk/. The original guest fixture is checked in.
set -eu
mkdir -p build
python3 ppe.py tests/offset.elf build/offset.h
aarch64-linux-gnu-gcc-13 -O2 -I. -Ibuild -ffreestanding -nostdlib -static -no-pie -fno-stack-protector tests/loader.c -o build/loader-test
python3 tests/reference.py
python3 ppe.py tests/scalar.elf build/scalar.h
python3 translate.py tests/vector.elf build/vector.h
aarch64-linux-gnu-gcc-13 -O2 -I. -Ibuild -ffreestanding -nostdlib -static -no-pie -fno-stack-protector tests/diff.c -o build/diff-test
python3 translate.py tests/mail.elf build/mail.h
aarch64-linux-gnu-gcc-13 -O2 -I. -Ibuild -ffreestanding -nostdlib -static -no-pie -fno-stack-protector tests/channels.c -o build/channel-test

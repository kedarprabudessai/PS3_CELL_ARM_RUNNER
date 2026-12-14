#!/bin/sh
set -eu
mkdir -p build
(
 cd build
 python3 ../../tide/assets.py
 powerpc64-linux-gnu-as -mbig -mppc64 -o tide.o ../../tide/tide.s
 powerpc64-linux-gnu-ld -m elf64ppc -T ../../ppe.ld -o tide.elf tide.o
)
powerpc64-linux-gnu-as -mbig -mppc64 -o build/hello.o hello.s
powerpc64-linux-gnu-ld -m elf64ppc -T ../ppe.ld -o build/hello.elf build/hello.o
sed 's/lis 4,1/mr 4,2/' hello.s > build/opd.s
printf '\n.balign 8\n.global descriptor\ndescriptor: .long _start,0x10000\n' >> build/opd.s
powerpc64-linux-gnu-as -mbig -mppc64 -o build/opd.o build/opd.s
powerpc64-linux-gnu-ld -m elf64ppc -T ../ppe.ld -e descriptor -o build/opd.elf build/opd.o
powerpc64-linux-gnu-as -mbig -mppc64 -o build/memory.o memory.s
powerpc64-linux-gnu-ld -m elf64ppc -T ../ppe.ld -o build/memory.elf build/memory.o
python3 ../ppe.py build/tide.elf build/tide_ppe.h
python3 cache.py
aarch64-linux-gnu-gcc-13 -Ibuild ${HOMEBREW_HIGH:+-DHOMEBREW_HIGH} ${PAD_SMOKE_TEST:+-DPAD_SMOKE_TEST} -DEXTERNAL -DTIDE -O3 -ffp-contract=off -ffreestanding -fno-stack-protector -fPIC -c engine.c -o build/cpu.o
FRAMEWORK= EXTERNAL=1 TIDE=1 sh ../orbit/build.sh
mv build/orbit build/runner${HOMEBREW_HIGH:+-high}

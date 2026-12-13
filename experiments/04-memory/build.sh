#!/bin/sh
set -eu
glslangValidator -V kernel.comp -o k.spv
spirv-val k.spv
python3 -c 'import struct;b=open("k.spv","rb").read();print("static const unsigned shader[]={"+",".join(map(hex,struct.unpack("<%dI"%(len(b)//4),b)))+"};")' > shader.h
T=aarch64-linux-gnu
$T-gcc-13 -O3 -ffp-contract=off -ffreestanding -fno-stack-protector -fPIE -I${HEADERS:-../tools/usr/include} -c test.c
# Link-only symbol stubs. Runtime loads the device's Android system libraries.
for lib in libc libvulkan; do
 $T-nm -u test.o | awk -v lib="$lib" '$1=="U" && (($2~/^vk/)==(lib=="libvulkan")){print ".global "$2"\n.type "$2",%function\n"$2": ret"}' > "$lib.s"
 $T-as "$lib.s" -o "$lib.o"
 $T-ld -shared -soname "$lib.so" "$lib.o" -o "$lib.so"
done
$T-ld -pie --dynamic-linker=/system/bin/linker64 -z now test.o ./libc.so ./libvulkan.so -o test4
$T-objdump -d test4 > disassembly.txt

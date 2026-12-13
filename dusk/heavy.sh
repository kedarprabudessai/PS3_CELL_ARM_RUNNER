#!/bin/sh
set -eu
python3 translate.py
python3 ppe.py
for s in vert frag; do
 glslangValidator -V demo.$s -o $s.spv
 spirv-val $s.spv
 python3 -c 'import sys,struct;s=sys.argv[1];b=open(s+".spv","rb").read();print("static const unsigned "+s+"[]={"+",".join(map(hex,struct.unpack("<%dI"%(len(b)//4),b)))+"};")' "$s" >$s.h
done
T=aarch64-linux-gnu
$T-gcc-13 -O3 -ffp-contract=off -ffreestanding -fno-stack-protector -fPIE -I${HEADERS:-../tools/usr/include} -I. -c sustained/heavy.c -o test.o
# Link-only symbol stubs. Runtime loads the device's Android system libraries.
for lib in libc libvulkan; do
 $T-nm -u test.o | awk -v lib="$lib" '$1=="U" && (($2~/^vk/)==(lib=="libvulkan")){print ".global "$2"\n.type "$2",%function\n"$2": ret"}' > "$lib.s"
 $T-as "$lib.s" -o "$lib.o"
 $T-ld -shared -soname "$lib.so" "$lib.o" -o "$lib.so"
done
$T-ld -pie --dynamic-linker=/system/bin/linker64 -z now test.o ./libc.so ./libvulkan.so -o armdemo
$T-objdump -d armdemo > disassembly.txt

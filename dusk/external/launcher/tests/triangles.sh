#!/bin/sh
# Run from dusk/external after launcher/build.sh has generated the link stubs.
set -eu
D=build/library
T=aarch64-linux-gnu
glslangValidator -V --vn triangles launcher/tests/triangles.comp -o "$D/triangles.inc"
$T-gcc-13 -I"$D" -I"${VK_INC:-/usr/include}" -O3 -ffreestanding -fno-stack-protector -ffunction-sections -fPIC -c launcher/tests/triangles.c -o "$D/triangles.o"
$T-ld -pie --gc-sections --dynamic-linker=/system/bin/linker64 "$D/triangles.o" "$D/libvulkan.so" "$D/liblog.so" "$D/libc.so" -o "$D/triangles"

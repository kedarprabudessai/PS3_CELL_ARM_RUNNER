#!/bin/sh
set -eu
mkdir -p build/lib/arm64-v8a
source_dir=.
extra=""
if [ "${TIDE:-}" = 1 ]; then source_dir=../orbit; extra="-DTIDE -I."; fi
if [ "${EXTERNAL:-}" = 1 ]; then extra="-DTIDE -DEXTERNAL -I../tide -I../external"; fi
python3 "$source_dir"/translate.py > build/shaders.h
T=aarch64-linux-gnu
for mode in cli app; do
 flags=-fPIE
 if [ "$mode" = app ]; then
   [ -n "${FRAMEWORK:-}" ] || exit 0
   flags="-DAPP -fPIC"
 fi
 $T-gcc-13 -Wall -Werror -O3 -ffreestanding -fno-stack-protector -DANDROID $flags -I"${INC}" -Ibuild $extra -c "$source_dir"/orbit.c -o build/$mode.o
 (
 cd build
 if [ "${TIDE:-}" = 1 ]; then
   $T-ld -r "$mode.o" cpu.o -o combined.o
   mv combined.o "$mode.o"
 fi
 extralib=""; if [ "${TIDE:-}" = 1 ]; then extralib=libaaudio; fi
 if [ "${EXTERNAL:-}" = 1 ]; then extralib="$extralib libz"; fi
 for lib in $extralib libc libEGL libGLESv3 libandroid liblog libm; do
 $T-nm -u $mode.o | awk -v lib="$lib" '$1=="U" {
 name=$2=="uncompress"?"libz":$2~/^AAudio/?"libaaudio":$2~/^egl/?"libEGL":$2~/^gl/?"libGLESv3":$2~/^A/?"libandroid":$2~/^__android/?"liblog":$2~/^(sin|cos)/?"libm":"libc"
 if(name==lib)print ".global "$2"\n.type "$2",%function\n"$2": ret"}' > "$lib.s"
 $T-as "$lib.s" -o "$lib.o"
 $T-ld -shared -soname "$lib.so" "$lib.o" -o "$lib.so"
 done
 if [ "$mode" = cli ];then
 $T-ld -pie --dynamic-linker=/system/bin/linker64 -z now cli.o ./lib*.so -o orbit
 else
 $T-ld -shared -z defs -soname liborbit.so app.o ./lib*.so -o lib/arm64-v8a/liborbit.so
 fi
 )
done
aapt package -f -M AndroidManifest.xml -I "$FRAMEWORK" -F build/orbit.apk
cd build
zip -q orbit.apk lib/arm64-v8a/liborbit.so
[ -e debug.jks ] || keytool -genkeypair -keystore debug.jks -storepass android -keypass android -alias lab -keyalg RSA -dname CN=OrbitTest -validity 365
jarsigner -keystore debug.jks -storepass android orbit.apk lab

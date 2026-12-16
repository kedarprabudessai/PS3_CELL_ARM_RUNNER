#!/bin/sh
# Run from dusk/external. Requires Android SDK platform 33 and build-tools 34.
set -eu
: "${ANDROID_JAR:?Set ANDROID_JAR to the platform android.jar}"
: "${BT:?Set BT to the Android SDK build-tools directory}"
JAVA_HOME=${JAVA_HOME:-$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")}
HOMEBREW_HIGH=1 sh build.sh
D=build/library
T=aarch64-linux-gnu
mkdir -p "$D"/assets "$D"/lib/arm64-v8a "$D"/classes "$D"/include
# JNI's header includes stdio but uses no FILE functions. This is a freestanding build.
touch "$D"/include/stdio.h
$T-gcc-13 -Ibuild -I"$D/include" -I"$JAVA_HOME/include" -I"$JAVA_HOME/include/linux" \
 -DHOMEBREW_HIGH ${RSX_TRACE_SKIN:+-DRSX_TRACE_SKIN} -DLIBRARY_APP -DEXTERNAL -DTIDE -O3 -ffp-contract=off -ffreestanding \
 -fno-stack-protector -ffunction-sections -fdata-sections -fvisibility=hidden -fPIC -c engine.c -o "$D/core.o"
$T-gcc-13 -I"$D" -I"${GLES_INC:-${VK_INC:-/usr/include}}" -O3 -ffreestanding -fno-stack-protector -ffunction-sections -fdata-sections -fPIC -fvisibility=hidden -c launcher/gpu_gles.c -o "$D/gpu_gles.o"
$T-ld -r "$D/core.o" "$D/gpu_gles.o" "$($T-gcc-13 -print-libgcc-file-name)" -o "$D/core-linked.o"
mv "$D/core-linked.o" "$D/core.o"
# Link against generated symbol stubs. Android supplies the system libraries.
rm -f "$D"/lib*.s "$D"/lib*.o "$D"/lib*.so
for lib in libc libandroid liblog libz libEGL libGLESv2;do
 $T-nm -u "$D/core.o" | sort -u | awk -v lib="$lib" '$1=="U"{
  name=$2~/^egl/?"libEGL":$2~/^gl/?"libGLESv2":$2=="uncompress"?"libz":$2~/^ANative/?"libandroid":$2~/^__android/?"liblog":"libc"
  if(name==lib)print ".global "$2"\n.type "$2",%function\n"$2": ret"}' > "$D/$lib.s"
 $T-as "$D/$lib.s" -o "$D/$lib.o"
 $T-ld -shared -soname "$lib.so" "$D/$lib.o" -o "$D/$lib.so"
done
$T-ld -shared --gc-sections -s -z defs -z now -z noexecstack -z max-page-size=16384 -soname libcell.so \
 "$D/core.o" "$D"/lib*.so -o "$D/lib/arm64-v8a/libcell.so"
cp build/hello.elf "$D/assets/test.ppc"
javac -g:none --release 8 -encoding UTF-8 -cp "$ANDROID_JAR" -d "$D/classes" launcher/*.java
java -cp "${R8_JAR:-$BT/lib/d8.jar}" com.android.tools.r8.D8 --min-api 26 --lib "$ANDROID_JAR" --output "$D" "$D"/classes/org/cellarmlab/player/*.class
"$BT/aapt" package -f -M launcher/AndroidManifest.xml -A "$D/assets" -S launcher/res -I "$ANDROID_JAR" -F "$D/base.apk"
cd "$D"
zip -q base.apk classes.dex lib/arm64-v8a/libcell.so
"$BT/zipalign" -f 4 base.apk aligned.apk
if [ ! -f signing.jks ]; then
  umask 077
  openssl rand -hex 24 > signing.pass
  keytool -genkeypair -keystore signing.jks -storepass:file signing.pass -keypass:file signing.pass \
    -alias local -keyalg RSA -keysize 3072 -dname CN=CellARMLab -validity 7300
fi
"$BT/apksigner" sign --ks signing.jks --ks-pass file:signing.pass --out Cell-ARM-Lab.apk aligned.apk
"$BT/apksigner" verify --verbose Cell-ARM-Lab.apk

#!/bin/sh
# Local game build only. APK embeds the supplied guest. Never publish build/.
set -eu
: "${FRAMEWORK:?Set FRAMEWORK to framework-res.apk}"
HOMEBREW_HIGH=1 sh build.sh
cp "$1" build/frame.self
trap 'rm -f build/frame.self' EXIT
T=aarch64-linux-gnu
flight_flag=""
if [ "$(basename "$1")" = basicwater.fake.self ]; then flight_flag=-DFLIGHT_APP; fi
$T-gcc-13 -Ibuild $flight_flag -DFRAME_ACTIVITY -DHOMEBREW_HIGH -DEXTERNAL -DTIDE -O3 -ffp-contract=off -ffreestanding -fno-stack-protector -fPIC -c engine.c -o build/frame.o
mkdir -p build/frame/lib/arm64-v8a
cp FrameManifest.xml build/frame/AndroidManifest.xml
if [ "$(basename "$1")" = basicwater.fake.self ]; then sed -i "s/org.cellarmlab.frame/org.cellarmlab.flight/;s/Cell Lab Frame/Cell Lab Flight/" build/frame/AndroidManifest.xml; fi
cd build/frame
for symbol in AChoreographer_getInstance AChoreographer_postFrameCallback ALooper_forThread AInputQueue_attachLooper AInputQueue_detachLooper AInputQueue_getEvent AInputQueue_finishEvent AInputEvent_getType AMotionEvent_getAction AMotionEvent_getX AMotionEvent_getY ANativeWindow_getWidth ANativeWindow_getHeight ANativeWindow_setBuffersGeometry ANativeWindow_lock ANativeWindow_unlockAndPost; do
 printf '.global %s\n.type %s,%%function\n%s: ret\n' "$symbol" "$symbol" "$symbol"
done > window.s
$T-as window.s -o window.o
$T-ld -shared -soname libandroid.so window.o -o window.so
$T-ld -shared -z defs -soname libframe.so ../frame.o window.so ../libc.so ../libz.so ../liblog.so -o lib/arm64-v8a/libframe.so
aapt package -f -M AndroidManifest.xml -I "$FRAMEWORK" -F frame.apk
zip -q frame.apk lib/arm64-v8a/libframe.so
[ -e debug.jks ] || keytool -genkeypair -keystore debug.jks -storepass android -keypass android -alias lab -keyalg RSA -dname CN=FrameTest -validity 365
jarsigner -keystore debug.jks -storepass android frame.apk lab
cd ../..

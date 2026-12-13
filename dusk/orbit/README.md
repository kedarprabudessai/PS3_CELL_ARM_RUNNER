# Experiment 16 · Orbit

![Two offscreen camera views captured on Android](../../media/Orbit.png)

Orbit is a standalone ARM64 graphics test. The CPU builds a synthetic big-endian RSX-style command stream and checks packet order and bounds before drawing 2,412 triangles. Texture upload, camera uniforms and presentation use Android OpenGL ES directly. Dusk's PPE/SPU guest and Vulkan renderer remain separate.

## Zenfone results

ASUS_X00TD, Android 9. The GLES driver reports Adreno (TM) 512 and ES 3.2. This is a driver string, not independent verification of the GPU model.

| Check | Observed |
|---|---|
| Texture | All 518,400 pixels matched a four-quadrant reference at 960 × 540. |
| Depth | Near geometry won in both orders. With depth disabled, the last black quad covered the screen. |
| Translation | Four DP4, two MOV, TEX and MUL in constrained forms. Two camera views differed from hand-written GLSL at 3 and 2 pixels respectively. The cause is unresolved. |
| Camera | 129,568 pixels changed in the red channel between views. |
| Stream | 434,184 bytes, 7,236 vertices. Malformed header and truncated end rejected. Three runs produced identical hashes. |
| Live window | 2160 × 1080. 540 successful swaps by 9,001 ms from the first callback. SurfaceFlinger reported 127 distinct presentation timestamps averaging 59.99 fps in its final window. |
| Input | Tap-to-reverse implemented. The phone was locked so only display was tested. The temporary app was removed. |
| Separate Vulkan regression | All 120 Dusk scaling frame hashes matched. |

The shader generator accepts logical instruction words before guest memory packing. See the [vertex](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/RSX/Program/RSXVertexProgram.h) and [fragment](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/RSX/Program/RSXFragmentProgram.h) encoding references. Other instructions and state are outside this test. Reference shaders share the same driver and inputs. These measurements establish neither physical RSX equivalence nor game performance.

## Replay

From this directory run `python3 translate.py` to generate shader declarations and exercise invalid inputs. Run `python3 test.py --offline` to check the saved seven RGBA frames and FIFO in zenfone.xz against golden.sha256. Exact hashes are specific to this build and device. The three-pixel comparison limit reflects the measured results. The hash check also catches changes within that limit.

## Device run

Use Python 3, aarch64-linux-gnu GCC 13 and binutils, EGL/GLES3 headers and adb. For the optional Android 9 test APK also provide aapt, framework-res.apk, zip, keytool and jarsigner. Run from this directory with SERIAL set to the intended test device.

```sh
INC=/usr/include FRAMEWORK=/usr/share/android-framework-res/framework-res.apk sh build.sh
python3 test.py "$SERIAL"
python3 present.py "$SERIAL" --display-only
# On an unlocked dedicated phone, test tap input too
python3 present.py "$SERIAL"
```

Omit FRAMEWORK to build only the offscreen executable. Link stubs stay on the build host. The APK uses a local self-signed test key and no permissions. Its activity can wake and show the scene over the lock screen. Display-only mode sends no input. The interactive check requires an unlocked Android 9 phone, checks activity focus and sends one tap. The script refuses an existing package and uninstalls its own test installation on exit. Timing uses the NativeActivity layer on this device and may require adjustments on other Android releases.

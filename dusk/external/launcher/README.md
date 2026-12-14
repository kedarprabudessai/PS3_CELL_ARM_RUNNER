# Cell ARM Lab for Android · 0.4.0

One ARM64 Android app can import and run multiple trusted homebrew programs. It uses the project's PowerPC64 interpreter and a limited software renderer. It includes a PowerPC self-test. Supply games separately.

## 0.4.0 development build

[Signed ARM64 APK](../../../releases/Cell-ARM-Lab-0.4.0-arm64.apk) · [Checksum](../../../releases/SHA256SUMS)

The ARM64 command-line runner on the Zenfone reached 15,509,665 operations across cooperative PPU threads with BLES02219. It stopped at PC 0x1b258 on mulhd (0x7c641892). No game frame appeared. The APK passed signature verification and the importer passed 13 host checks. This APK has not been tested on device.

The runner handles limited mutex and semaphore operations, reads PARAM.SFO and processes some graphics state packets. Callback registration does not provide full event delivery. Audio, trophy support, general SPU scheduling and retail rendering remain incomplete. The first flip request contains setup commands and is not evidence of rendered pixels.

To reproduce with trusted local files on an ARM64 Android device, build with `HOMEBREW_HIGH=1 sh build.sh`, then place runner-high, the matching game.elf and disc.iso together in a private test directory. In an ADB shell in that directory run `./runner-high disc3 3<disc.iso <game.elf`. Keep guest files out of Git. Test signed high multiplication against edge cases before the next startup run.

## Retail startup tests

Select exactly one local ISO and its separately prepared trusted big-endian PowerPC64 ELF together in **Import game**. The picker pairs these automatically and checks the embedded ELF header and program table against the supplied ELF. This check does not authenticate machine code. The app copies the ELF into private storage and keeps a read grant for the ISO. Keep the original ISO available. Direct protected SELF decoding is unsupported.

On the Zenfone, San Andreas BLES02219 with a locally prepared ELF reached 1,209,283 instructions before stopping at cellSysutil 4692ab35, PC 10c0030c. Zero frames appeared. This was the 0.3.0 result. The newer runtime accepts the audio configuration and remains silent. PRX startup now has a 100 million instruction limit per dispatch. Reciprocal square root uses an approximation. Exit callbacks are recorded only.

## Play

1. Open **Cell ARM Lab** and choose **Run PowerPC self-test**. Expect `ARM PASS` and return to the library.
2. Choose **Import game** and select one or more files in the Android picker. The app copies the executable into private storage and identifies duplicates by SHA-256. The three-dot menu shows the digest and can remove the copy without changing the original.
3. Tap **Play**. Press Android Back to see the controls, pause, check recent frame rate or return to the library.

Only import code you trust. The guest runs in a separate process under the same app identity. The app requests no network or broad storage permission.

| Input | What the importer reads |
|---|---|
| ELF, SELF or EBOOT.BIN | Big-endian PowerPC64 ELF or unencrypted developer SELF, smaller than 32 MiB |
| Local ISO 9660 | Copies `PS3_GAME/USRDIR/EBOOT.BIN` and keeps read access to the selected local ISO with 2048-byte sectors |
| ZIP | First matching executable or ISO. A nested ISO must allow forward reads within a 256 MiB seek limit. If this fails, select the extracted ISO directly. |

Import success establishes file format only. ZIP imports copy only the executable. Direct ISOs support limited read-only access under `/dev_bdvd/`. Keep the original ISO in place. Reimporting an ISO with the same executable switches the linked disc. There is no firmware installation, PKG support, protected executable support or audio. Many instructions, system services and graphics operations are missing. The launcher cannot run GTA V or Call of Duty Ghosts.

## Verified on the Zenfone Max Pro M1

- **Ping Pong** reached a 0–11 bot result. Tap the right side to select Başlat and Bota Karşı. Hold upper or lower left to move.
- **Basicwater** rendered the aircraft and instruments. Holding upper right increased throttle to 12%. Lower right reduces it. The player measured 30 frames in 9.768 seconds, about 3 FPS. The guest HUD displays simulated timing. Scenery is approximate and a full flight remains untested.
- The built-in program in [hello.s](../hello.s) printed `ARM PASS`. The local protected GTA V EBOOT was rejected by the host importer test.

## Disc test and retail status

Run `python3 launcher/tests/disc.py` from `dusk/external` with the cross tools configured. Import `build/DiscTest.iso` on the phone. The fixture checks PowerPC carry arithmetic and opens, seeks, reads and closes a second file using LV2 calls. Expect `DISC PASS` and zero graphics frames. The fixture passed on the Zenfone. [Disc reader](disc.h) also handles file stat. It handles single extents only and does not implement general cellFs library imports or writes.

A separate ARM64 diagnostic run with a locally extracted GTA V ELF stopped after 3,652 instructions at cellSpurs import 0x95180230. The new module table models load state, not the underlying services. Thread priority is tracked for the main thread only. No commercial game rendered a frame.

## Build and verify

Use the [Linux prerequisites](../../../DEVELOPMENT.md#2-build-from-a-clean-checkout), OpenSSL, a JDK with JNI headers, Android SDK platform 33 and build-tools 34.0.0. The tested build used JDK 21 and D8 from R8 8.7.18. Set `R8_JAR` to that JAR if the SDK's bundled D8 fails. The manifest sets minimum API 26 and the device test used Android 16.

Run from `dusk/external` with the cross tools and headers configured.

```sh
export ANDROID_JAR="$ANDROID_HOME/platforms/android-33/android.jar"
export BT="$ANDROID_HOME/build-tools/34.0.0"
python3 launcher/tests/check.py
sh launcher/build.sh
"$BT/apksigner" verify --verbose build/library/Cell-ARM-Lab.apk
adb install -r build/library/Cell-ARM-Lab.apk
adb shell am start -n org.cellarmlab.player/.Library
adb logcat -s CellPlayer:I
```

The script creates a local signing key and password under the ignored `build/library` on first use. Keep `signing.jks` and `signing.pass` private and back them up securely before cleaning the build directory. Updating an existing installation requires the same key. Uninstalling erases imported copies.

## Continue development

- [GuestFile.java](GuestFile.java) handles input checks and bounded extraction. [Library.java](Library.java) manages saved files. The two known hashes select labels and the flight input profile. Other executables can be tried.
- [Player.java](Player.java) sends input and schedules frames. [native.h](native.h) connects the Android surface to [engine.c](../engine.c) and returns diagnostics. Compare against [previous startup traces](../STARTUP.md).
- For a new guest record the SHA-256, file format, first stopping PC and reported instruction or import. Reproduce the missing behavior with a small independent program. Rerun the importer checks, self-test and both game paths after changing the runtime. Keep external guest files and signing material out of Git.

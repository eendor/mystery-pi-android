# Mystery P.I. Collection for Android

A standalone Android port of four Mystery P.I. hidden-object games, built by statically recompiling the original x86 game code to C and compiling it with the Android NDK for both arm64-v8a and armeabi-v7a. One app holds all four games; a chooser screen opens the one you tap.

| Game | Folder in the build inputs |
| --- | --- |
| Mystery P.I. – The Lottery Ticket | `game/Mystery PI` |
| Mystery P.I. – The Vegas Heist | `game/Mystery PI The Vegas Heist` |
| Mystery P.I. – The New York Fortune | `game/Mystery PI - The New York Fortune` |
| Mystery P.I. – Lost in Los Angeles | `game/Mystery PI - Lost in Los Angeles` |

The games draw through SDL 1.2's GDI driver; the port presents each frame through Vulkan, stretched to fill the screen with bicubic filtering.

## Install

[MysteryPICollection-arm.apk](https://github.com/eendor/mystery-pi-android/releases/latest/download/MysteryPICollection-arm.apk) · package `org.popcap.mysterypi.recomp`

Requires Android 8.0 or later with Vulkan 1.0 support. One APK contains both 64-bit (arm64-v8a) and 32-bit (armeabi-v7a) code. Open the downloaded APK on the phone and follow Android's installation prompts. This is a debug-signed build.

**Already have an earlier copy?** Install the APK over the existing app and choose **Update**. Uninstalling removes local saves.

[Release notes](https://github.com/eendor/mystery-pi-android/releases/latest) · [SHA-256 checksums](https://github.com/eendor/mystery-pi-android/releases/latest/download/SHA256SUMS.txt)

Touch works like the mouse: tap to click and drag to move; a second finger gives a right click. The on-screen keyboard opens by itself when a game asks for a player name. While the keyboard is open the picture slides up so the text box stays visible. No mouse pointer is drawn. Each game keeps its own players and progress.

## Current status

Tested on an arm64 phone with a Mali-G76 GPU: all four games start, reach their menus and play, and name entry with the on-screen keyboard works in each. The 32-bit (armeabi-v7a) build has not been tested on a device yet. The first launch of each game copies its data and takes longer than later launches.

If a game closes unexpectedly, [report the issue](https://github.com/eendor/mystery-pi-android/issues/new) with the game, app version, phone model, Android version and the last screen you saw.

## Build

The scripts run in Git Bash on Windows. You need Python 3.11 or newer, a JDK (set `JAVA_HOME`), Android SDK platform 35 with build tools 35.0.0 (set `ANDROID_HOME`) and NDK r28c (set `ANDROID_NDK_HOME`).

Clone this repository, then extract [MysteryPICollection-build-inputs.zip](https://github.com/eendor/mystery-pi-android/releases/latest/download/MysteryPICollection-build-inputs.zip) into the repository root. It supplies each game's data folder under `game/`, and the unwrapped game executables and their IDA exports under `work/mpi1` to `work/mpi4`, so builds do not need IDA.

```bash
python -m pip install capstone==5.0.9 pefile==2024.8.26 Pillow==11.3.0
./build.sh
```

`build.sh` translates the four executables to C (`tools/prepare.sh`), compiles both ABIs (`tools/colab_build.sh`) and packages and signs `MysteryPICollection-arm.apk` with the local Android debug keystore (`tools/package_mpi.sh`). A build signed with a different key cannot update a release installation in place.

Creating a new export from an executable requires IDA and its Python integration (`tools/recomp_export.py`, `tools/orphan_pass.sh`).

## Project files

- `android` contains the native activity (touch input, the automatic on-screen keyboard, audio and video start-up) and the game chooser.
- `recomp` contains the x86-to-C translator, the Win32 compatibility layer, the Vulkan renderer, the audio runtime and native versions of the games' hottest SDL blitters.
- `tools` contains the build, packaging and export scripts.
- `work/mpi1` to `work/mpi4` hold each game's translation settings: extra function entries, the text-box hooks that open the keyboard, native replacements for SDL blitters and code the port skips.
- `third_party` contains libopenmpt and its license notice.

The games and their artwork belong to their respective owners. This is an unofficial port, published with the owners' permission.

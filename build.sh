#!/bin/bash
# Builds the Mystery P.I. Collection for Android: lifts each game's x86 code to
# C, compiles it for arm64-v8a and armeabi-v7a with the NDK, and packages the
# four games with a chooser into one signed APK.
set -euo pipefail
cd "$(dirname "$0")"
[ -f work/mpi1/game.json ] || { echo "Extract the build inputs zip into this folder first (see README)."; exit 1; }
sh tools/prepare.sh mpi1 MysteryPI
sh tools/prepare.sh mpi2 MysteryPIVegas
sh tools/prepare.sh mpi3 MysteryPINewYork
sh tools/prepare.sh mpi4 MysteryPILosAngeles
OBJ=${OBJ:-$PWD/work/obj} NDK=${NDK:-${ANDROID_NDK_HOME:?set ANDROID_NDK_HOME to NDK r28c}} \
    bash tools/colab_build.sh . mpi1 mpi2 mpi3 mpi4
NDK=${NDK:-$ANDROID_NDK_HOME} bash tools/package_mpi.sh

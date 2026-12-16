#!/bin/bash
# Packages the four Mystery P.I. games into one APK with a chooser.
#   tools/package_mpi.sh     (expects out/mpi<N>/lib/<abi>/libgame.so)
# Each game keeps its data under assets/mpi<N>/ and its saves in files/mpi<N>.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)

SDK=${ANDROID_HOME:?set ANDROID_HOME}
NDK=${NDK:-$SDK/ndk/28.2.13676358}
BT="$SDK/build-tools/35.0.0"
JAVA=${JAVA_HOME:?set JAVA_HOME}
BIN="$NDK/toolchains/llvm/prebuilt/windows-x86_64/bin"
pkg=org.popcap.mysterypi.recomp
src=${GAME_DATA:-$root/game}

ids=(mpi1 mpi2 mpi3 mpi4)
dirs=("Mystery PI" "Mystery PI The Vegas Heist" "Mystery PI - The New York Fortune" "Mystery PI - Lost in Los Angeles")
exes=(MysteryPI.exe MysteryPIVegas.exe MysteryPINewYork.exe MysteryPILosAngeles.exe)
titles=("Mystery P.I." "The Vegas Heist" "The New York Fortune" "Lost in Los Angeles")
skip='^(MysteryPI[A-Za-z]*\.exe|bass\.dll|zlib1\.dll|testapp\.exe|PopUninstall\.exe|drmss\.jpg|drm/.*)$'

out="$root/work/mpi/apk"
rm -rf "$out"; mkdir -p "$out/assets" "$out/res/mipmap-xxxhdpi"

declare -A TARGET=([arm64-v8a]=aarch64-linux-android26 [armeabi-v7a]=armv7a-linux-androideabi26)
for abi in arm64-v8a armeabi-v7a; do
    [ -s "$root/out/mpi1/lib/$abi/libgame.so" ] || { echo "skipping $abi (not built)"; continue; }
    mkdir -p "$out/lib/$abi"
    for id in "${ids[@]}"; do
        lib="$root/out/$id/lib/$abi/libgame.so"
        [ -s "$lib" ] || { echo "missing $lib"; exit 1; }
        cp "$lib" "$out/lib/$abi/lib$id.so"
    done
    "$BIN/clang.exe" --target=${TARGET[$abi]} -O2 -shared -fPIC -Wl,-z,max-page-size=16384 \
        "$root/android/chooser.c" -o "$out/lib/$abi/libchooser.so" -landroid -llog
    "$BIN/llvm-strip.exe" --strip-unneeded "$out/lib/$abi/libchooser.so"
done

for i in 0 1 2 3; do
    id=${ids[$i]}; dir="$src/${dirs[$i]}"
    ( cd "$dir" && find . -type f | sed 's#^\./##' ) | grep -Ev "$skip" > "$out/$id.list"
    while IFS= read -r f; do
        mkdir -p "$out/assets/$id/$(dirname "$f")"; cp "$dir/$f" "$out/assets/$id/$f"
    done < "$out/$id.list"
    cp "$root/work/$id/${exes[$i]}" "$out/assets/$id/${exes[$i]}"
    { cat "$out/$id.list"; echo "${exes[$i]}"; } > "$out/assets/$id.txt"
done

# The chooser picture: four covers with titles, and the launcher icon.
python -I - "$src" "$out" "${dirs[@]}" "${titles[@]}" <<'EOF'
import struct, sys
from PIL import Image, ImageDraw, ImageFont
src, out = sys.argv[1], sys.argv[2]
dirs, titles = sys.argv[3:7], sys.argv[7:11]
W, H = 1600, 900
pic = Image.new('RGB', (W, H), (12, 14, 22))
for y in range(H):
    shade = int(12 + 22 * y / H)
    ImageDraw.Draw(pic).line([(0, y), (W, y)], fill=(shade, shade - 2, shade + 14))
d = ImageDraw.Draw(pic)
def font(size):
    for name in ('C:/Windows/Fonts/georgiab.ttf', 'C:/Windows/Fonts/arialbd.ttf'):
        try: return ImageFont.truetype(name, size)
        except OSError: pass
    return ImageFont.load_default()
heading, big = 'Mystery P.I. Collection', font(92)
box = d.textbbox((0, 0), heading, font=big)
hx, hy = (W - (box[2] - box[0])) // 2, 110
d.text((hx + 4, hy + 5), heading, font=big, fill=(0, 0, 0))
d.text((hx, hy), heading, font=big, fill=(232, 196, 108))
tw, th, gap = 340, 325, 40
x0 = (W - (4 * tw + 3 * gap)) // 2
y0 = 330
rects = []
title_font = font(30)
for i, (dname, title) in enumerate(zip(dirs, titles)):
    x = x0 + i * (tw + gap)
    cover = Image.open(f'{src}/{dname}/drm/game.jpg').convert('RGB').resize((tw, th), Image.LANCZOS)
    d.rounded_rectangle([x - 6, y0 - 6, x + tw + 6, y0 + th + 6], 14, fill=(205, 170, 90))
    pic.paste(cover, (x, y0))
    box = d.textbbox((0, 0), title, font=title_font)
    d.text((x + (tw - (box[2] - box[0])) // 2, y0 + th + 28), title, font=title_font, fill=(240, 228, 200))
    rects.append((x - 10, y0 - 10, x + tw + 10, y0 + th + 80))
hint = 'Tap a case to play'
f = font(26); box = d.textbbox((0, 0), hint, font=f)
d.text(((W - (box[2] - box[0])) // 2, H - 70), hint, font=f, fill=(170, 170, 190))
with open(f'{out}/assets/chooser.rgba', 'wb') as fh:
    fh.write(struct.pack('<II', W, H)); fh.write(pic.convert('RGBA').tobytes())
with open(f'{out}/assets/chooser.txt', 'w', newline='\n') as fh:
    for i, r in enumerate(rects):
        fh.write('%d %d %d %d org.popcap.mysterypi.recomp.Mpi%d\n' % (*r, i + 1))
icon = Image.open(f'{src}/{dirs[0]}/drm/game.jpg').convert('RGB')
s = min(icon.size)
icon.crop(((icon.width - s) // 2, (icon.height - s) // 2, (icon.width + s) // 2, (icon.height + s) // 2)) \
    .resize((192, 192), Image.LANCZOS).save(f'{out}/res/mipmap-xxxhdpi/ic_launcher.png')
pic.save(f'{out}/chooser-preview.png')
EOF

aliases=""
for i in 1 2 3 4; do
    aliases+="
        <activity-alias android:name=\"$pkg.Mpi$i\" android:targetActivity=\"android.app.NativeActivity\" android:exported=\"false\">
            <meta-data android:name=\"android.app.lib_name\" android:value=\"mpi$i\" />
            <meta-data android:name=\"android.app.func_name\" android:value=\"zuma_create\" />
        </activity-alias>"
done
cat > "$out/AndroidManifest.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android"
    package="$pkg" android:versionCode="${VERSION_CODE:-1}" android:versionName="${VERSION_NAME:-1.0.0}">
    <uses-sdk android:minSdkVersion="26" android:targetSdkVersion="35" />
    <uses-feature android:name="android.hardware.vulkan.version" android:version="0x400000" android:required="true" />
    <application android:label="Mystery P.I. Collection" android:icon="@mipmap/ic_launcher"
        android:debuggable="true" android:extractNativeLibs="true" android:hasCode="false" android:isGame="true">
        <activity android:name="android.app.NativeActivity"
            android:configChanges="orientation|screenSize|screenLayout|keyboardHidden|keyboard|navigation|uiMode|density"
            android:exported="true" android:screenOrientation="sensorLandscape"
            android:theme="@android:style/Theme.DeviceDefault.NoActionBar.Fullscreen">
            <meta-data android:name="android.app.lib_name" android:value="chooser" />
            <intent-filter>
                <action android:name="android.intent.action.MAIN" />
                <category android:name="android.intent.category.LAUNCHER" />
            </intent-filter>
        </activity>$aliases
    </application>
</manifest>
EOF

"$BT/aapt2.exe" compile --dir "$out/res" -o "$out/res.zip"
"$BT/aapt2.exe" link "$out/res.zip" -o "$out/unaligned.apk" --manifest "$out/AndroidManifest.xml" \
    -I "$SDK/platforms/android-35/android.jar"
( cd "$out" && "$JAVA/bin/jar.exe" uf unaligned.apk lib && "$JAVA/bin/jar.exe" --update --no-compress --file unaligned.apk assets )
"$BT/zipalign.exe" -f -P 16 4 "$out/unaligned.apk" "$out/aligned.apk"
ks="$USERPROFILE/.android/debug.keystore"
apk="$root/MysteryPICollection-arm.apk"
cmd //c "$BT\\apksigner.bat" sign --ks "$ks" --ks-pass pass:android --out "$(cygpath -w "$apk")" "$(cygpath -w "$out/aligned.apk")"
echo "built $apk ($(du -h "$apk" | cut -f1))"

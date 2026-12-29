#!/bin/bash
# build_app.sh PYTHON_ENV FFMPEG_DIR OUT_DIR : "KIRA PROJECTS.app" with everything its users need inside (Intel, macOS 12 or newer).
#   PYTHON_ENV  a conda-forge environment: python=3.12 numpy pillow       FFMPEG_DIR  folder with ffmpeg and ffprobe (native codecs only, no GPL parts)
# Before it: builder/build_native.sh and engine/build_engine.sh. The audit at the end refuses an app that holds anything of a game.
set -e; cd "$(dirname "$0")/.."; PE=$1; FF=$2; O=${3:-dist}; V=$(cat VERSION); A="$O/KIRA PROJECTS.app"; R="$A/Contents/Resources"
for f in arm9.elf arm7.elf ndstool hdkz; do [ -s builder/bin/$f ] || { echo "missing builder/bin/$f"; exit 1; }; done
rm -rf "$A"; mkdir -p "$A/Contents/MacOS" "$R/bin"
swiftc -parse-as-library -O -target x86_64-apple-macos12.0 app/KiraProjects.swift -o "$A/Contents/MacOS/KIRA PROJECTS"
swift app/icon.swift "$O/icon.iconset" && iconutil -c icns "$O/icon.iconset" -o "$R/AppIcon.icns" && rm -rf "$O/icon.iconset"
cat > "$A/Contents/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?><!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd"><plist version="1.0"><dict>
<key>CFBundleName</key><string>KIRA PROJECTS</string><key>CFBundleDisplayName</key><string>KIRA PROJECTS</string><key>CFBundleExecutable</key><string>KIRA PROJECTS</string>
<key>CFBundleIdentifier</key><string>io.github.hikari1965.kira-projects</string><key>CFBundleIconFile</key><string>AppIcon</string><key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$V</string><key>CFBundleVersion</key><string>$V</string><key>LSMinimumSystemVersion</key><string>12.0</string><key>NSHighResolutionCapable</key><true/>
<key>LSApplicationCategoryType</key><string>public.app-category.utilities</string><key>NSHumanReadableCopyright</key><string>GPL-3.0-or-later. Unofficial fan project.</string></dict></plist>
P
rsync -a --exclude __pycache__ builder "$R/"; cp LICENSE CREDITS.md README.md "$R/"; cp "$FF/ffmpeg" "$FF/ffprobe" "$R/bin/"; mkdir -p "$R/licences"; cp app/licences/* "$R/licences/"
# Python: only what the converter uses
mkdir -p "$R/python/bin" "$R/python/lib"; cp "$PE/bin/python3.12" "$R/python/bin/"; rsync -a --exclude __pycache__ --exclude 'test' --exclude tests --exclude idlelib --exclude tkinter --exclude turtledemo --exclude ensurepip --exclude lib2to3 --exclude 'config-3*' --exclude pip --exclude 'pip-*' --exclude setuptools --exclude 'setuptools-*' --exclude 'wheel*' --exclude '_tkinter*' --exclude f2py --exclude 'site-packages/numpy/_core/include' --exclude '*.a' --exclude '*.pyi' --exclude '_imagingtk*' "$PE/lib/python3.12" "$R/python/lib/"
python3 app/libs.py "$PE/lib" "$R/python"
find "$R" -name '*.py' -path '*/python/*' -prune -o -name '.DS_Store' -exec rm {} +
"$R/python/bin/python3.12" -I -B -c "import numpy, PIL.Image, ctypes, multiprocessing, zlib, hashlib; numpy.linalg.svd(numpy.eye(3)); print('python', numpy.__version__, PIL.__version__)"
python3 tests/audit.py "$A"
xattr -cr "$A"; codesign --force --deep -s - "$A"; du -sh "$A"

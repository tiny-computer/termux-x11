#!/usr/bin/env bash
set -euo pipefail

# Pick up locally extracted host tools if ci/jitpack-setup.sh had to install them without root.
TOOLS="$PWD/.jitpack-tools"
export PATH="$TOOLS/bison/usr/bin:$TOOLS/m4/usr/bin:$TOOLS/patch/usr/bin:$PATH"
if [ -d "$TOOLS/bison/usr/share/bison" ]; then
    export BISON_PKGDATADIR="$TOOLS/bison/usr/share/bison"
fi

# Build the native shell-loader executable (arm64-v8a) and embed it into the
# :lorie AAR together with libXlorie.so, so consumers only need one dependency.

./gradlew :shell-loader:assembleRelease --no-daemon --console=plain

LOADER_FILE="$(find shell-loader/build -type f -name loader | grep -m1 '/arm64-v8a/' || true)"
if [ -z "$LOADER_FILE" ]; then
    LOADER_FILE="$(find shell-loader/build -type f -name loader | head -n 1 || true)"
fi
if [ -z "$LOADER_FILE" ] || [ ! -f "$LOADER_FILE" ]; then
    echo "Cannot find built shell-loader executable; build outputs:" >&2
    find shell-loader/build -type f | head -n 80 >&2 || true
    exit 1
fi
echo "Using loader executable: $LOADER_FILE"

mkdir -p lorie/src/main/jniLibs/arm64-v8a
cp "$LOADER_FILE" lorie/src/main/jniLibs/arm64-v8a/lib__bin__x11_loader__.so
chmod +x lorie/src/main/jniLibs/arm64-v8a/lib__bin__x11_loader__.so

./gradlew :lorie:assembleRelease :lorie:publishToMavenLocal --no-daemon --console=plain

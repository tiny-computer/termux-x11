#!/usr/bin/env bash
set -euo pipefail

# Prepare JitPack environment for building :lorie with its native X server.

# 1. Fetch git submodules (xserver, libX11, pixman, ...).
git submodule update --init --recursive --depth 1 --jobs 8

# 2. Locate Android SDK.
if [ -z "${ANDROID_HOME:-}" ] && [ -n "${ANDROID_SDK_ROOT:-}" ]; then
    export ANDROID_HOME="$ANDROID_SDK_ROOT"
fi
if [ -z "${ANDROID_HOME:-}" ]; then
    for dir in /opt/android-sdk-linux /usr/local/lib/android/sdk /root/android-sdk /home/jitpack/android-sdk; do
        if [ -d "$dir" ]; then
            export ANDROID_HOME="$dir"
            break
        fi
    done
fi
if [ -z "${ANDROID_HOME:-}" ] || [ ! -d "$ANDROID_HOME" ]; then
    echo "Android SDK not found (ANDROID_HOME=$ANDROID_HOME)" >&2
    exit 1
fi
echo "Using Android SDK: $ANDROID_HOME"

NDK_VERSION="29.0.14206865"
CMAKE_VERSION="3.22.1"

SDKMANAGER="$(command -v sdkmanager || true)"
if [ -z "$SDKMANAGER" ]; then
    for candidate in \
        "$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" \
        "$ANDROID_HOME/cmdline-tools/bin/sdkmanager" \
        "$ANDROID_HOME/tools/bin/sdkmanager"; do
        if [ -x "$candidate" ]; then
            SDKMANAGER="$candidate"
            break
        fi
    done
fi

if [ ! -d "$ANDROID_HOME/ndk/$NDK_VERSION" ] || [ ! -d "$ANDROID_HOME/cmake/$CMAKE_VERSION" ]; then
    if [ -z "$SDKMANAGER" ]; then
        echo "sdkmanager not found and NDK/CMake are missing" >&2
        exit 1
    fi
    echo "Installing NDK $NDK_VERSION and CMake $CMAKE_VERSION ..."
    yes | "$SDKMANAGER" --licenses >/dev/null 2>&1 || true
    "$SDKMANAGER" --install "ndk;$NDK_VERSION" "cmake;$CMAKE_VERSION"
fi

# 3. Host tools needed by CMake (bison, flex, patch, python3).
for tool in bison flex patch python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        if command -v apt-get >/dev/null 2>&1; then
            echo "Installing missing build tool: $tool"
            (sudo apt-get update -y && sudo apt-get install -y bison flex patch python3) || \
                (apt-get update -y && apt-get install -y bison flex patch python3) || true
        fi
    fi
done

echo "JitPack setup completed."

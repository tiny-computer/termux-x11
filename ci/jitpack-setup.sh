#!/usr/bin/env bash
set -euo pipefail

# Prepare JitPack environment for building :lorie with its native X server.

# 1. Fetch git submodules. JitPack's git is old and does not support
#    the --depth/--jobs options for "git submodule update".
git submodule sync --recursive || true
git submodule update --init --recursive

# 2. Host tools needed by CMake. Android SDK/NDK/CMake are installed
#    automatically by AGP when the licenses are accepted, so only ensure
#    bison/patch/m4/python3 are available.
export DEBIAN_FRONTEND=noninteractive

missing_tools=()
for tool in bison patch m4 python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        missing_tools+=("$tool")
    fi
done

if [ "${#missing_tools[@]}" -gt 0 ]; then
    echo "Missing host tools: ${missing_tools[*]}"
    if command -v apt-get >/dev/null 2>&1; then
        if [ "$(id -u)" -eq 0 ]; then
            apt-get update -y || true
            apt-get install -y --no-install-recommends "${missing_tools[@]}" || true
        elif command -v sudo >/dev/null 2>&1; then
            sudo -n apt-get update -y || true
            sudo -n apt-get install -y --no-install-recommends "${missing_tools[@]}" || true
        fi
    fi
fi

still_missing=()
for tool in bison patch m4 python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        still_missing+=("$tool")
    fi
done

if [ "${#still_missing[@]}" -gt 0 ]; then
    echo "System install unavailable for: ${still_missing[*]}; extracting packages locally..."
    TOOLS="$PWD/.jitpack-tools"
    APT_STATE="$TOOLS/apt"
    mkdir -p "$TOOLS/debs" "$APT_STATE/lists/partial" "$APT_STATE/cache/archives/partial"
    if command -v apt-get >/dev/null 2>&1 && command -v dpkg-deb >/dev/null 2>&1; then
        APT_OPTS=(-o "Dir::State::lists=$APT_STATE/lists" -o "Dir::Cache=$APT_STATE/cache" -o "Debug::NoLocking=1")
        apt-get "${APT_OPTS[@]}" update || true
        for tool in "${still_missing[@]}"; do
            case "$tool" in
                m4) pkg=m4 ;;
                *) pkg="$tool" ;;
            esac
            (
                cd "$TOOLS/debs"
                apt-get "${APT_OPTS[@]}" download "$pkg" || true
            )
            for deb in "$TOOLS"/debs/"$pkg"_*.deb "$TOOLS"/debs/"$pkg"*.deb; do
                [ -f "$deb" ] && dpkg-deb -x "$deb" "$TOOLS/$tool"
            done
        done
    fi
fi

TOOLS="$PWD/.jitpack-tools"
export PATH="$TOOLS/bison/usr/bin:$TOOLS/m4/usr/bin:$TOOLS/patch/usr/bin:$PATH"
if [ -d "$TOOLS/bison/usr/share/bison" ]; then
    export BISON_PKGDATADIR="$TOOLS/bison/usr/share/bison"
fi

for tool in bison patch m4 python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "Required host tool is still missing: $tool" >&2
        exit 1
    fi
    echo "Using $tool: $(command -v "$tool")"
done

echo "JitPack setup completed."

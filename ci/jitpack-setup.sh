#!/usr/bin/env bash
set -euo pipefail

# Prepare JitPack environment for building :lorie with its native X server.

# JitPack checks out the repository with a special gitdir layout; avoid triggering
# "dubious ownership" and do not rely on "git submodule update" for fetching sources.
git config --global --add safe.directory '*' || true

# 1. Host tools needed by CMake. Android SDK/NDK/CMake are installed automatically
#    by AGP when licenses are accepted, so only ensure bison/patch/m4/python3 exist.
export DEBIAN_FRONTEND=noninteractive
TOOLS="$PWD/.jitpack-tools"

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
    APT_DIR="$TOOLS/apt"
    mkdir -p "$TOOLS/debs" "$APT_DIR/lists/partial" "$APT_DIR/cache/archives/partial"
    if command -v apt-get >/dev/null 2>&1 && command -v dpkg-deb >/dev/null 2>&1; then
        APT_OPTS=(-o "Dir::State::lists=$APT_DIR/lists" -o "Dir::Cache=$APT_DIR/cache" -o "Debug::NoLocking=1")
        pkgs=()
        for tool in "${still_missing[@]}"; do
            case "$tool" in
                bison|patch|m4|python3) pkgs+=("$tool") ;;
            esac
        done
        if [ "${#pkgs[@]}" -gt 0 ]; then
            echo "Downloading packages: ${pkgs[*]}"
            (
                cd "$TOOLS/debs"
                if ! apt-get download "${pkgs[@]}" >/dev/null 2>&1; then
                    apt-get "${APT_OPTS[@]}" update || true
                    apt-get "${APT_OPTS[@]}" download "${pkgs[@]}" || true
                fi
            )
            for tool in "${pkgs[@]}"; do
                for deb in "$TOOLS"/debs/"$tool"_*.deb "$TOOLS"/debs/"$tool".deb; do
                    if [ -f "$deb" ]; then
                        dpkg-deb -x "$deb" "$TOOLS/$tool"
                    fi
                done
            done
        fi
    fi
fi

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

# 2. Fetch submodule sources from ci/submodules.txt without depending on the
#    parent repository's gitdir layout.
while read -r sha path url; do
    [ -z "${sha:-}" ] && continue
    case "$path" in
        lorie/src/main/cpp/*) ;;
        *) echo "Refusing unexpected submodule path: $path" >&2; exit 1 ;;
    esac
    echo "Fetching submodule $path ($sha)"
    rm -rf "$path"
    mkdir -p "$path"
    git -C "$path" init -q
    git -C "$path" remote add origin "$url"
    if git -C "$path" fetch --depth 1 origin "$sha" >/dev/null 2>&1; then
        git -C "$path" checkout -q FETCH_HEAD
    elif git -C "$path" fetch origin "$sha" >/dev/null 2>&1; then
        git -C "$path" checkout -q FETCH_HEAD
    else
        git -C "$path" fetch origin
        git -C "$path" checkout -q "$sha"
    fi
done < ci/submodules.txt

echo "JitPack setup completed."

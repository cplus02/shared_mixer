#!/bin/sh
# Explicit source export; never invoked by Package.swift.
set -eu
if [ "$#" -ne 1 ] || [ -e "$1" ] || [ -L "$1" ]; then
    echo 'usage: sh swiftpm/generate.sh NEW_PACKAGE_DIRECTORY' >&2
    exit 2
fi
case $1 in
    /*) dest=$1 ;;
    *) dest=$PWD/$1 ;;
esac
cd "$(dirname "$0")/.."
shasum -a 256 -c swiftpm/inputs.sha256
work=$(mktemp -d /tmp/shared-mixer-export.XXXXXX)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
# Reuse the authoritative checksum list, patch application and staging layout.
cmake -S . -B "$work" -DBUILD_TESTING=OFF
(cd "$work/sm-deps" && shasum -a 256 -c -) <<'EOF'
83d326c26aeadc984526ef1dd9a5a59e2ec3946321f4f42ef9617b3bdc29896d  basics/include/signalsmith-basics/reverb.h
afafe221a72dd7733f63cdb81303f6da0ca1996d99273f38ddcaa0eb7a905dfc  basics/include/stfx/stfx-library.h
cc309aada8006ae8e51651beeac261df2befc70fdae2521dab3dc84b07fd4d23  libbs2b/src/bs2b.c
EOF
mkdir "$dest"
mkdir -p "$dest/Core/include"
cp include/shared_mixer.h "$dest/Core/include/"
cp src/shared_mixer.cpp "$dest/Core/"
cp -R "$work/sm-deps" "$dest/Core/deps"
cp LICENSE swiftpm/Package.swift "$dest/"

#!/bin/sh
# macOS: tests/interop/run.sh /path/to/Release/libshared_mixer.a
set -eu
if [ "$#" -ne 1 ] || [ ! -f "$1" ] || [ "${1##*/}" != libshared_mixer.a ]; then
    echo "usage: $0 /path/to/libshared_mixer.a" >&2
    exit 2
fi
case $1 in
    /*) lib=$1 ;;
    *) lib=$PWD/$1 ;;
esac
here=$(CDPATH= cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d /tmp/shared-mixer-interop.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

swiftc -O -import-objc-header "$here/../../include/shared_mixer.h" \
    "$here/main.swift" "$lib" -lc++ -o "$tmp/swift"
rustc --edition=2021 -O "$here/main.rs" -C "link-arg=$lib" -C link-arg=-lc++ -o "$tmp/rust"

# Same machine: two native UInt32s (delay, tail limit), then raw Float32 LR.
# Each client also compares replay after both complete and interrupted drain.
for client in swift rust; do
    for layout in planar interleaved; do
        for block in 1 64 333 4096; do
            echo "$client $layout $block"
            "$tmp/$client" "$layout" "$block" > "$tmp/current"
            if [ -f "$tmp/reference" ]; then
                cmp "$tmp/reference" "$tmp/current"
            else
                mv "$tmp/current" "$tmp/reference"
            fi
        done
    done
done
bytes=$(wc -c < "$tmp/reference")
echo "PASS: 16 bit-identical results; 16391 input frames, $(((bytes - 8) / 8 - 16391)) drained frames"
shasum -a 256 < "$tmp/reference"

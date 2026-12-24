#!/bin/sh
# macOS: supply the Release CMake archive only as a reference, never to SwiftPM.
set -eu
case ${1:?expected path to libshared_mixer.a} in
    /*) lib=$1 ;;
    *) lib=$PWD/$1 ;;
esac
cd "$(dirname "$0")/.."
tmp=$(mktemp -d /tmp/shared-mixer-swiftpm.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
sh swiftpm/generate.sh "$tmp/SharedMixer"
swiftc -O -import-objc-header include/shared_mixer.h tests/interop/main.swift "$lib" -lc++ -o "$tmp/reference"
"$tmp/reference" planar 333 > "$tmp/gold"
mkdir -p "$tmp/client/Sources/Check"
# Swift 6 isolates the top-level test state to the main actor.
{
    echo 'import SharedMixer'
    awk '/^func render\(/ {print "@MainActor"} {print}' tests/interop/main.swift
} > "$tmp/client/Sources/Check/main.swift"
cd "$tmp/client"
cat > Package.swift <<'EOF'
// swift-tools-version: 6.0
import PackageDescription
let package = Package(name: "Check", platforms: [.macOS("27.0")],
    dependencies: [.package(path: "../SharedMixer")],
    targets: [.executableTarget(name: "Check", dependencies: [
        .product(name: "SharedMixer", package: "SharedMixer")])])
EOF
swift build -c release
bin=$(swift build -c release --show-bin-path)
for layout in planar interleaved; do
    for block in 1 64 333 4096; do
        "$bin/Check" "$layout" "$block" > "$tmp/current"
        cmp "$tmp/gold" "$tmp/current"
    done
done
echo 'PASS: 8 SwiftPM renders identical to CMake'
shasum -a 256 < "$tmp/gold"

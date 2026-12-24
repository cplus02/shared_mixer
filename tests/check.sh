#!/bin/sh
# macOS: sh tests/check.sh (from any directory)
set -eu
root=$(CDPATH= cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d /tmp/shared-mixer-check.XXXXXX)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

# quiet NAME COMMAND...: keep output in a log, shown only on failure.
quiet() {
    log=$tmp/$1.log
    shift
    "$@" > "$log" 2>&1 || { cat "$log"; exit 1; }
}

# build NAME TARGET CMAKE_OPTION...
build() {
    name=$1 target=$2
    shift 2
    quiet "$name-configure" cmake -S "$root" -B "$tmp/$name" -DBUILD_TESTING=ON "$@"
    quiet "$name-build" cmake --build "$tmp/$name" --target "$target" -j 4
}

# sanitized NAME TARGET FLAGS
sanitized() {
    build "$1" "$2" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        "-DCMAKE_C_FLAGS=$3" "-DCMAKE_CXX_FLAGS=$3" "-DCMAKE_EXE_LINKER_FLAGS=$3"
}

# run_tests NAME CTEST_OPTION...
run_tests() {
    name=$1
    shift
    (cd "$tmp/$name" && ctest --output-on-failure "$@")
}

echo '== 1/6 vendor checksums'
(cd "$root/vendor" && quiet vendor shasum -a 256 -c SHA256SUMS)

echo '== 2/6 Release build and tests'
build release all -DCMAKE_BUILD_TYPE=Release
run_tests release

echo '== 3/6 Swift/Rust interop'
quiet interop sh "$root/tests/interop/run.sh" "$tmp/release/libshared_mixer.a"
tail -n 2 "$tmp/interop.log"

echo '== 4/6 SwiftPM'
quiet swiftpm sh "$root/swiftpm/check.sh" "$tmp/release/libshared_mixer.a"
tail -n 2 "$tmp/swiftpm.log"

echo '== 5/6 ASan+UBSan build and tests'
sanitized asan all '-fsanitize=address,undefined -fno-sanitize-recover=undefined'
run_tests asan

echo '== 6/6 TSan sm_threads'
sanitized tsan sm_threads -fsanitize=thread
run_tests tsan -R '^sm_threads$' --no-tests=error

echo 'PASS: all checks'

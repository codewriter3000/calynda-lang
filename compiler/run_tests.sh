#!/bin/bash
# run_tests.sh — Build and run all Calynda tests
#
# Cross runtimes are built first so the end-to-end suite can run aarch64 and
# riscv64 programs under qemu-user when the toolchains are installed.

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$SCRIPT_DIR" || exit 2

JOBS=$(nproc 2>/dev/null || echo 2)
EXIT=0

echo "=== Cleaning ==="
make clean || exit 2

echo ""
echo "=== Cross-compilation toolchain status ==="
for arch in aarch64 riscv64; do
    if command -v "$arch-linux-gnu-gcc" > /dev/null 2>&1; then
        echo "  $arch-linux-gnu-gcc: found ($("$arch-linux-gnu-gcc" -dumpversion))"
        if make -j"$JOBS" "runtime-$arch" > /dev/null; then
            echo "  runtime-$arch: built"
        else
            echo "  runtime-$arch: build FAILED"
            EXIT=1
        fi
    else
        echo "  $arch-linux-gnu-gcc: not found ($arch cross tests skipped)"
    fi
    if command -v "qemu-$arch" > /dev/null 2>&1; then
        echo "  qemu-$arch: found ($("qemu-$arch" --version 2>&1 | head -1))"
    else
        echo "  qemu-$arch: not found ($arch execution tests skipped)"
    fi
done

echo ""
echo "=== Building and running tests ==="
make -j"$JOBS" calynda build_native || EXIT=1
make test || EXIT=1

echo ""
if [ "$EXIT" -eq 0 ]; then
    echo "All tests passed."
else
    echo "Some tests failed."
fi

exit "$EXIT"

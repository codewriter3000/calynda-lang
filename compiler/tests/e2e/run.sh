#!/usr/bin/env sh
# End-to-end tests: compile real .cal programs and check what they do.
#
# Usage: run.sh [path/to/calynda]
#
# Each tests/e2e/*.cal file starts with directive comments:
#   // expect-stdout: <line>        expected stdout line (repeat for more lines)
#   // expect-exit: <n>             expected exit status (default 0)
#   // expect-error: <text>         compilation must fail and print <text>
#   // expect-runtime-error: <text> the program must print <text> on stderr
#   // max-size: <bytes>            the executable must not be larger
#   // targets: <t> [<t>...]        only run on these targets (default: all)
#   // archive: <dir>               pack tests/e2e/<dir> into a .car and pass it
#                                   with --archive
#   // xfail: <reason>              known failure; a pass is reported as an error
#
# Run-type tests are built once per GC backend. Cross targets run under
# qemu-user when the cross compiler, qemu and the runtime archive are present.
# Without those, a cross target is still assemble-checked when clang can
# assemble for it: the generated assembly must be valid, even if it cannot be
# linked or run here.

set -u

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
CALYNDA=${1:-$SCRIPT_DIR/../../build/calynda}
BIN_DIR=$(CDPATH= cd -- "$(dirname "$CALYNDA")" && pwd)
CALYNDA=$BIN_DIR/$(basename "$CALYNDA")

if [ ! -x "$CALYNDA" ]; then
    printf 'e2e: compiler not found at %s\n' "$CALYNDA" >&2
    exit 2
fi

WORK=$(mktemp -d "${TMPDIR:-/tmp}/calynda-e2e.XXXXXX") || exit 2
trap 'rm -rf "$WORK"' EXIT INT TERM
TMPDIR=$WORK
export TMPDIR

directive() {
    # directive <file> <name> : print every value of "// <name>: value"
    sed -n "s|^// $2: \{0,1\}||p" "$1"
}

can_assemble() {
    # can_assemble <target> : clang's integrated assembler supports it
    command -v clang >/dev/null 2>&1 || return 1
    printf '    nop\n' > "$WORK/probe.s"
    clang --target="$1-linux-gnu" -c "$WORK/probe.s" -o "$WORK/probe.o" >/dev/null 2>&1
}

TARGETS=x86_64
ASSEMBLE_TARGETS=
SKIPPED_TARGETS=
for cross in aarch64 riscv64; do
    if command -v "$cross-linux-gnu-gcc" >/dev/null 2>&1 &&
       command -v "qemu-$cross" >/dev/null 2>&1 &&
       [ -f "$BIN_DIR/calynda_runtime_ms_$cross.a" ] &&
       [ -f "$BIN_DIR/calynda_runtime_$cross.a" ]; then
        TARGETS="$TARGETS $cross"
    elif can_assemble "$cross"; then
        ASSEMBLE_TARGETS="$ASSEMBLE_TARGETS $cross"
    else
        SKIPPED_TARGETS="$SKIPPED_TARGETS $cross"
    fi
done

pass=0
fail=0
xfail=0
failures=

pack_archive() {
    # pack_archive <file> : sets $car to the packed dependency, or to nothing
    car=
    archive_dir=$(directive "$1" archive)
    [ -n "$archive_dir" ] || return 0
    car=$WORK/$(basename "$1" .cal).car
    "$CALYNDA" pack "$SCRIPT_DIR/$archive_dir" -o "$car" > /dev/null 2> "$WORK/pack.err"
}

record() {
    # record <outcome: ok|bad> <label> <is_xfail> <detail-file>
    if [ "$3" = yes ]; then
        if [ "$1" = ok ]; then
            fail=$((fail + 1))
            failures="$failures
  XPASS $2 (remove its xfail line)"
        else
            xfail=$((xfail + 1))
        fi
    elif [ "$1" = ok ]; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        failures="$failures
  FAIL  $2
$(sed 's/^/        /' "$4" | head -12)"
    fi
}

run_case() {
    # run_case <file> <target> <gc>
    file=$1 target=$2 gc=$3
    name=$(basename "$file" .cal)
    label="$name [$target, $gc]"
    exe=$WORK/$name.$target.$gc
    detail=$WORK/detail.txt
    : > "$detail"

    is_xfail=no
    [ -n "$(directive "$file" xfail)" ] && is_xfail=yes
    want_error=$(directive "$file" expect-error)
    want_rt_error=$(directive "$file" expect-runtime-error)
    want_exit=$(directive "$file" expect-exit)
    want_exit=${want_exit:-0}
    max_size=$(directive "$file" max-size)
    directive "$file" expect-stdout > "$WORK/want.out"

    if ! pack_archive "$file"; then
        { printf 'could not pack the archive:\n'; cat "$WORK/pack.err"; } > "$detail"
        record bad "$label" "$is_xfail" "$detail"
        return
    fi
    "$CALYNDA" build --target "$target" --gc "$gc" ${car:+--archive} ${car:+"$car"} \
        "$file" -o "$exe" > "$WORK/compile.out" 2>&1
    compile_status=$?

    if [ -n "$want_error" ]; then
        if [ "$compile_status" -eq 0 ]; then
            printf 'expected a compile error containing: %s\n' "$want_error" > "$detail"
            record bad "$label" "$is_xfail" "$detail"
        elif ! grep -qF -- "$want_error" "$WORK/compile.out"; then
            { printf 'compile error did not contain: %s\n' "$want_error"
              cat "$WORK/compile.out"; } > "$detail"
            record bad "$label" "$is_xfail" "$detail"
        else
            record ok "$label" "$is_xfail" "$detail"
        fi
        return
    fi

    if [ "$compile_status" -ne 0 ]; then
        { printf 'compilation failed:\n'; cat "$WORK/compile.out"; } > "$detail"
        record bad "$label" "$is_xfail" "$detail"
        return
    fi

    if [ "$target" = x86_64 ]; then
        timeout 10 "$exe" > "$WORK/got.out" 2> "$WORK/got.err"
    else
        timeout 20 "qemu-$target" "$exe" > "$WORK/got.out" 2> "$WORK/got.err"
    fi
    got_exit=$?

    ok=yes
    if [ "$got_exit" != "$want_exit" ]; then
        printf 'exit status: expected %s, got %s\n' "$want_exit" "$got_exit" >> "$detail"
        ok=no
    fi
    if ! cmp -s "$WORK/want.out" "$WORK/got.out"; then
        { printf 'stdout: expected\n'; sed 's/^/  | /' "$WORK/want.out"
          printf 'stdout: got\n'; sed 's/^/  | /' "$WORK/got.out"; } >> "$detail"
        ok=no
    fi
    if [ -n "$want_rt_error" ] && ! grep -qF -- "$want_rt_error" "$WORK/got.err"; then
        { printf 'stderr did not contain: %s\n' "$want_rt_error"
          sed 's/^/  | /' "$WORK/got.err"; } >> "$detail"
        ok=no
    fi
    if [ -n "$max_size" ]; then
        size=$(wc -c < "$exe" | tr -d ' ')
        if [ "$size" -gt "$max_size" ]; then
            printf 'executable is %s bytes, budget is %s\n' "$size" "$max_size" >> "$detail"
            ok=no
        fi
    fi
    [ "$ok" = no ] && [ -s "$WORK/got.err" ] && [ -z "$want_rt_error" ] &&
        sed 's/^/  stderr | /' "$WORK/got.err" >> "$detail"

    if [ "$ok" = yes ]; then
        record ok "$label" "$is_xfail" "$detail"
    else
        record bad "$label" "$is_xfail" "$detail"
    fi
    rm -f "$exe"
}

assemble_case() {
    # assemble_case <file> <target> : the emitted assembly must assemble
    file=$1 target=$2
    name=$(basename "$file" .cal)
    label="$name [$target, assemble only]"
    detail=$WORK/detail.txt

    if ! pack_archive "$file"; then
        { printf 'could not pack the archive:\n'; cat "$WORK/pack.err"; } > "$detail"
        record bad "$label" no "$detail"
    elif ! "$CALYNDA" asm --target "$target" ${car:+--archive} ${car:+"$car"} \
            "$file" > "$WORK/$name.$target.s" 2> "$WORK/compile.out"; then
        { printf 'no assembly produced:\n'; cat "$WORK/compile.out"; } > "$detail"
        record bad "$label" no "$detail"
    elif ! clang --target="$target-linux-gnu" -c "$WORK/$name.$target.s" \
            -o "$WORK/$name.$target.o" > "$detail" 2>&1; then
        record bad "$label" no "$detail"
    else
        record ok "$label" no "$detail"
    fi
    rm -f "$WORK/$name.$target.s" "$WORK/$name.$target.o"
}

for file in "$SCRIPT_DIR"/*.cal; do
    [ -f "$file" ] || continue
    only=$(directive "$file" targets)
    for target in $ASSEMBLE_TARGETS; do
        if [ -n "$only" ]; then
            case " $only " in *" $target "*) ;; *) continue ;; esac
        fi
        # Known failures and compile-error tests have nothing to assemble.
        [ -n "$(directive "$file" xfail)" ] && continue
        [ -n "$(directive "$file" expect-error)" ] && continue
        assemble_case "$file" "$target"
    done
    for target in $TARGETS; do
        if [ -n "$only" ]; then
            case " $only " in *" $target "*) ;; *) continue ;; esac
        fi
        if [ -n "$(directive "$file" expect-error)" ]; then
            run_case "$file" "$target" marksweep
        else
            run_case "$file" "$target" marksweep
            run_case "$file" "$target" legacy
        fi
    done
done

printf '\n========================================\n'
printf '  e2e: %s passed, %s failed, %s known failures (xfail)\n' "$pass" "$fail" "$xfail"
printf '  targets: %s\n' "$TARGETS"
[ -n "$ASSEMBLE_TARGETS" ] &&
    printf '  assemble-only targets (no cross toolchain or qemu to run them):%s\n' "$ASSEMBLE_TARGETS"
[ -n "$SKIPPED_TARGETS" ] &&
    printf '  skipped targets (toolchain, qemu or runtime archive missing):%s\n' "$SKIPPED_TARGETS"
printf '========================================\n'
if [ "$fail" -ne 0 ]; then
    printf '%s\n' "$failures"
    exit 1
fi
exit 0

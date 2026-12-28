#!/bin/sh
# Tests `calynda check` and `calynda surface`, the commands tools rely on.
# Usage: sh tests/tools/check_surface.sh build/calynda
set -u

CALYNDA="${1:-build/calynda}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
failed=0
passed=0

# expect <name> <expected status> <text that must appear> -- reads $WORK/out and $WORK/status
expect() {
    name="$1"; want_status="$2"; want_text="$3"
    got_status="$(cat "$WORK/status")"
    if [ "$got_status" != "$want_status" ]; then
        echo "  FAIL  $name: exit status $got_status, expected $want_status"
        failed=$((failed + 1))
    elif ! grep -qF -- "$want_text" "$WORK/out"; then
        echo "  FAIL  $name: output does not contain: $want_text"
        sed 's/^/        /' "$WORK/out"
        failed=$((failed + 1))
    else
        passed=$((passed + 1))
    fi
}

run() {
    "$@" > "$WORK/out" 2> "$WORK/err"
    echo $? > "$WORK/status"
}

cat > "$WORK/good.cal" <<'CAL'
import io.stdlib;
export int32 add = (int32 a, int32 b) -> a + b;
start -> {
    stdlib.print(add(1, 2));
    return 0;
};
CAL
run "$CALYNDA" check --json "$WORK/good.cal"
expect "valid program is ok" 0 '"ok": true'
expect "valid program lists its declarations" 0 '"name": "add", "kind": "top-level binding", "returns": "int32", "parameters": ["a", "b"]'
expect "valid program has no diagnostics" 0 '"diagnostics": []'

printf 'start -> {\n    int32 x = "s";\n    return 0;\n};\n' > "$WORK/type.cal"
run "$CALYNDA" check --json "$WORK/type.cal"
expect "type error is not ok" 1 '"ok": false'
expect "type error has a position" 1 '"severity": "error", "stage": "type", "message": "Cannot assign expression of type string to local '"'"'x'"'"' of type int32.", "line": 2, "column": 15'

printf 'start -> { return 0 }\n' > "$WORK/parse.cal"
run "$CALYNDA" check --json "$WORK/parse.cal"
expect "parse error is reported" 1 '"stage": "parse", "message": "Expected '"'"';'"'"' after return statement."'

run sh -c "printf 'start -> 0;\n' | \"$CALYNDA\" check --json -"
expect "standard input is accepted" 0 '"file": "<stdin>"'

printf 'import io.stdlib;\nboot -> { stdlib.print("x"); return 0; };\n' > "$WORK/boot.cal"
run "$CALYNDA" check --json "$WORK/boot.cal"
expect "boot runtime gaps are diagnostics" 1 'boot code uses io.stdlib.print'

cat > "$WORK/race.cal" <<'CAL'
start -> {
    int32 shared = 0;
    Thread worker = spawn () -> { shared = shared + 1; exit; };
    worker.join();
    return 0;
};
CAL
run "$CALYNDA" check --json "$WORK/race.cal"
expect "warnings do not fail the check" 0 '"severity": "warning", "message": "Possible data race'
expect "warnings carry the related location" 0 '"related": {"line": 2, "column": 11}'

run "$CALYNDA" check --json "$WORK/missing.cal"
expect "a missing file is a diagnostic" 1 '"severity": "error", "message": "No such file or directory"'

run "$CALYNDA" check --json --target riscv64 "$WORK/good.cal"
expect "the target option is honoured" 0 '"target": "riscv64"'

"$CALYNDA" check "$WORK/type.cal" > "$WORK/err" 2> "$WORK/out"
echo $? > "$WORK/status"
expect "without --json errors go to stderr as text" 1 'type.cal:2:15: type error: Cannot assign'

run "$CALYNDA" surface
expect "surface lists keywords" 0 '{"name": "thread_local", "category": "modifier"'
expect "surface lists types" 0 '{"name": "float64", "kind": "float", "bits": 64, "bytes": 8}'
expect "surface lists aliases" 0 '{"name": "double", "type": "float64"}'
expect "surface lists builtin functions" 0 '{"name": "issametype", "kind": "query", "arity": 2'
expect "surface lists memory operations" 0 '{"name": "stackalloc", "arity": 1'
expect "surface lists module members" 0 '{"module": "io.stdlib", "name": "print"'
expect "surface lists targets" 0 '"targets": ["x86_64", "aarch64", "riscv64"]'
expect "surface reports the version" 0 "\"version\": \"$(cat ../VERSION)\""

# Every word the surface calls a keyword or a type must be reserved, and so
# be rejected as a variable name.
for word in $(sed -n 's/^    {"name": "\([a-z_0-9]*\)", "\(category\|kind\)": "\(declaration\|modifier\|control\|constant\|type\|signed\|unsigned\|float\|bool\|char\|string\)".*/\1/p' "$WORK/out"); do
    printf 'start -> {\n    int32 %s = 1;\n    return 0;\n};\n' "$word" > "$WORK/word.cal"
    if "$CALYNDA" check "$WORK/word.cal" > /dev/null 2>&1; then
        echo "  FAIL  '$word' is listed as reserved but is accepted as a variable name"
        failed=$((failed + 1))
    else
        passed=$((passed + 1))
    fi
done

# The grammar file's reserved-word lists must be the compiler's.
ebnf_words() {
    sed -n "/$1-BEGIN/,/$1-END/p" calynda.ebnf | grep -v -e '-BEGIN' -e '-END' |
        tr -d '(*)' | tr -s ' ' '\n' | grep -v '^$' | sort
}
surface_words() {
    "$CALYNDA" surface | sed -n "/^  \"$1\": \[/,/^  \]/p" |
        sed -n 's/^    {"name": "\([a-z_0-9]*\)".*/\1/p'
}
{ surface_words keywords; surface_words types; surface_words typeAliases; } | sort > "$WORK/reserved.compiler"
ebnf_words RESERVED-WORDS > "$WORK/reserved.ebnf"
surface_words memoryOperations | sort > "$WORK/call.compiler"
ebnf_words CALL-RESERVED > "$WORK/call.ebnf"
for list in reserved call; do
    if cmp -s "$WORK/$list.compiler" "$WORK/$list.ebnf"; then
        passed=$((passed + 1))
    else
        echo "  FAIL  calynda.ebnf section 10 ($list words) differs from 'calynda surface':"
        diff "$WORK/$list.compiler" "$WORK/$list.ebnf" | sed 's/^/        /'
        failed=$((failed + 1))
    fi
done

echo "  tools: $passed passed, $failed failed"
[ "$failed" -eq 0 ]

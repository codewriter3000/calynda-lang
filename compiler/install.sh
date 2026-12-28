#!/usr/bin/env sh

set -eu

usage() {
    cat <<'EOF'
Usage: ./install.sh [--prefix DIR] [--bin-dir DIR] [--lib-dir DIR] [--no-build] [--help]

Installs Calynda:
  - a launcher at <bin-dir>/calynda
  - the real CLI binary at <lib-dir>/calynda/calynda
  - the runtime archives the compiler links programs against, beside it:
      calynda_runtime_ms.a    hosted, mark-and-sweep GC (default)
      calynda_runtime.a       hosted, legacy GC (--gc legacy)
      calynda_runtime_boot.a  freestanding (boot programs)
    plus the aarch64 / riscv64 archives when they are present

Run from a source checkout, this builds the compiler first (needs make and
gcc). Run from a release bundle, or with --no-build, it only copies files.

Defaults:
  - root:    prefix=/usr/local
  - non-root: prefix=$HOME/.local

Overrides:
  PREFIX   Install prefix
  BIN_DIR  Install bin directory
  LIB_DIR  Install library directory

Examples:
  ./install.sh
  ./install.sh --prefix /usr/local
  BIN_DIR=$HOME/bin LIB_DIR=$HOME/.local/lib ./install.sh
EOF
}

require_command() {
    if ! command -v "$1" >/dev/null 2>&1; then
        printf 'error: required command not found: %s\n' "$1" >&2
        exit 1
    fi
}

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname "$0")" && pwd)

PREFIX_SET=0
NO_BUILD=0
BIN_DIR_SET=0
LIB_DIR_SET=0

if [ "${PREFIX+x}" = x ]; then
    PREFIX_SET=1
else
    if [ "$(id -u)" -eq 0 ]; then
        PREFIX=/usr/local
    else
        PREFIX=$HOME/.local
    fi
fi

if [ "${BIN_DIR+x}" = x ]; then
    BIN_DIR_SET=1
else
    BIN_DIR=$PREFIX/bin
fi

if [ "${LIB_DIR+x}" = x ]; then
    LIB_DIR_SET=1
else
    LIB_DIR=$PREFIX/lib
fi

while [ "$#" -gt 0 ]; do
    case "$1" in
        --prefix)
            [ "$#" -ge 2 ] || {
                printf 'error: --prefix requires a value\n' >&2
                exit 1
            }
            PREFIX=$2
            PREFIX_SET=1
            if [ "$BIN_DIR_SET" -eq 0 ]; then
                BIN_DIR=$PREFIX/bin
            fi
            if [ "$LIB_DIR_SET" -eq 0 ]; then
                LIB_DIR=$PREFIX/lib
            fi
            shift 2
            ;;
        --bin-dir)
            [ "$#" -ge 2 ] || {
                printf 'error: --bin-dir requires a value\n' >&2
                exit 1
            }
            BIN_DIR=$2
            BIN_DIR_SET=1
            shift 2
            ;;
        --lib-dir)
            [ "$#" -ge 2 ] || {
                printf 'error: --lib-dir requires a value\n' >&2
                exit 1
            }
            LIB_DIR=$2
            LIB_DIR_SET=1
            shift 2
            ;;
        --no-build)
            NO_BUILD=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            printf 'error: unknown argument: %s\n\n' "$1" >&2
            usage >&2
            exit 1
            ;;
    esac
done

require_command install

# A source checkout has a Makefile and builds into build/. A release bundle
# has the binary and archives right beside this script.
if [ -f "$SCRIPT_DIR/Makefile" ]; then
    SOURCE_DIR=$SCRIPT_DIR/build
    if [ "$NO_BUILD" -eq 0 ]; then
        require_command make
        require_command gcc
        printf '==> Building Calynda\n'
        make -C "$SCRIPT_DIR" calynda >/dev/null
    fi
else
    SOURCE_DIR=$SCRIPT_DIR
fi

if ! command -v gcc >/dev/null 2>&1; then
    printf 'warning: gcc not found; calynda needs it to assemble and link programs\n' >&2
fi

INSTALL_ROOT=$LIB_DIR/calynda
INSTALL_BIN=$INSTALL_ROOT/calynda
LAUNCHER_PATH=$BIN_DIR/calynda
REQUIRED_FILES="calynda calynda_runtime_ms.a calynda_runtime.a calynda_runtime_boot.a"
OPTIONAL_ARCHIVES="calynda_runtime_ms_aarch64.a calynda_runtime_aarch64.a calynda_runtime_boot_aarch64.a calynda_runtime_ms_riscv64.a calynda_runtime_riscv64.a calynda_runtime_boot_riscv64.a"

for name in $REQUIRED_FILES; do
    if [ ! -f "$SOURCE_DIR/$name" ]; then
        printf 'error: %s is missing from %s\n' "$name" "$SOURCE_DIR" >&2
        exit 1
    fi
done

printf '==> Installing files\n'
install -d "$BIN_DIR" "$INSTALL_ROOT"
install -m 755 "$SOURCE_DIR/calynda" "$INSTALL_BIN"
INSTALLED_ARCHIVES=
for name in $REQUIRED_FILES $OPTIONAL_ARCHIVES; do
    [ "$name" = calynda ] && continue
    [ -f "$SOURCE_DIR/$name" ] || continue
    install -m 644 "$SOURCE_DIR/$name" "$INSTALL_ROOT/$name"
    INSTALLED_ARCHIVES="$INSTALLED_ARCHIVES $name"
done

cat > "$LAUNCHER_PATH" <<EOF
#!/usr/bin/env sh
exec "$INSTALL_BIN" "\$@"
EOF
chmod 755 "$LAUNCHER_PATH"

printf '\nInstalled Calynda:\n'
printf '  launcher: %s\n' "$LAUNCHER_PATH"
printf '  binary:   %s\n' "$INSTALL_BIN"
for name in $INSTALLED_ARCHIVES; do
    printf '  runtime:  %s\n' "$INSTALL_ROOT/$name"
done

case ":${PATH}:" in
    *":$BIN_DIR:"*)
        ;;
    *)
        printf '\n%s is not on your PATH. Add this line to your shell profile:\n' "$BIN_DIR"
        printf '  export PATH="%s:$PATH"\n' "$BIN_DIR"
        ;;
esac

printf '\nTry: calynda help\n'
# Calynda compiler build.
#
#   make, make test       build everything; run unit, end-to-end and tool tests
#   make calynda          the compiler and the runtime archives it links with
#   make DEBUG=1 ...      unoptimised build with debug info and symbols
#   make runtime-aarch64  cross runtimes (need the matching cross gcc);
#   make runtime-riscv64  `calynda build --target ...` links against them
#   make install PREFIX=  install the compiler and the runtime archives
#   make BOOT_HEAP_CAPACITY=1048576 ...
#                         bytes of heap in the boot runtime (default 65536);
#                         run `make clean` first when changing it
#
# Sources are discovered, not listed. A new .c file anywhere under src/ is
# compiled into build/libcalynda.a (or a runtime archive, if it is under
# src/runtime/), and tests/**/test_<name>_<n>.c joins the binary
# build/test_<name>. Objects all go in build/, so file names must be unique
# across src/ and tests/.

CC = gcc
AR = ar

BUILD_DIR = build

SRC_DIRS  := $(shell find src -type d | sort)
TEST_DIRS := $(shell find tests -type d | sort)
INCLUDES  := $(addprefix -I,$(SRC_DIRS))
vpath %.c $(SRC_DIRS) $(TEST_DIRS)

# ---- Flags ------------------------------------------------------------

# The default is a release build: optimised, one section per function so the
# linker can drop what is unused, and no debug info.
WARN_FLAGS    = -Wall -Wextra -pedantic -Werror=implicit-function-declaration -std=c11
SECTION_FLAGS = -ffunction-sections -fdata-sections
DEPFLAGS      = -MMD -MP
ifeq ($(DEBUG),1)
OPT_FLAGS         = -O0 -g
RUNTIME_OPT_FLAGS = -O0 -g
LDFLAGS           = -Wl,--gc-sections
else
OPT_FLAGS         = -O2
# The runtime is linked into every Calynda program, so it is built for size.
RUNTIME_OPT_FLAGS = -Os
LDFLAGS           = -Wl,--gc-sections -s
endif

# The version is written once, in the VERSION file at the repository root.
VERSION_FILE    = ../VERSION
CALYNDA_VERSION := $(strip $(shell cat $(VERSION_FILE) 2>/dev/null))
VERSION_FLAGS   = -DCALYNDA_VERSION_STRING='"$(CALYNDA_VERSION)"'

CFLAGS         = $(WARN_FLAGS) $(OPT_FLAGS) $(SECTION_FLAGS) $(DEPFLAGS) $(INCLUDES) $(VERSION_FLAGS)
RUNTIME_CFLAGS = $(WARN_FLAGS) $(RUNTIME_OPT_FLAGS) $(SECTION_FLAGS) $(DEPFLAGS) $(INCLUDES)
# No libc: the compiler must not turn a byte loop into a call to memset.
FREESTANDING   = -ffreestanding -fno-builtin -fno-stack-protector -fno-tree-loop-distribute-patterns
ifdef BOOT_HEAP_CAPACITY
FREESTANDING  += -DCALYNDA_RT_BOOT_HEAP_CAPACITY=$(BOOT_HEAP_CAPACITY)
endif
PTHREAD_FLAGS  = -pthread

# ---- Sources ----------------------------------------------------------

objs = $(addprefix $(BUILD_DIR)/,$(notdir $(1:.c=.o)))

ALL_SRCS     := $(shell find src -name '*.c' | sort)
RUNTIME_SRCS := $(filter src/runtime/%,$(ALL_SRCS))
# Files with a main(): the compiler and the small developer tools.
PROGRAM_SRCS := src/cli/calynda.c $(filter src/cli/tools/%,$(ALL_SRCS))
LIB_SRCS     := $(filter-out $(RUNTIME_SRCS) $(PROGRAM_SRCS),$(ALL_SRCS))

# The runtime comes in three archives: two hosted ones that differ only in
# the collector, and a freestanding one for `boot` programs.
RUNTIME_BOOT_SRCS  := src/runtime/runtime_boot.c
RUNTIME_ALLOC_SRCS := $(filter src/runtime/alloc/%,$(RUNTIME_SRCS))
RUNTIME_BASE_SRCS  := $(filter-out $(RUNTIME_BOOT_SRCS) $(RUNTIME_ALLOC_SRCS),$(RUNTIME_SRCS))

LIBCALYNDA      = $(BUILD_DIR)/libcalynda.a
RUNTIME_LEGACY  = $(BUILD_DIR)/calynda_runtime.a
RUNTIME_MS      = $(BUILD_DIR)/calynda_runtime_ms.a
RUNTIME_BOOT    = $(BUILD_DIR)/calynda_runtime_boot.a
RUNTIMES        = $(RUNTIME_MS) $(RUNTIME_LEGACY) $(RUNTIME_BOOT)

CALYNDA_BIN      = $(BUILD_DIR)/calynda
BUILD_NATIVE_BIN = $(BUILD_DIR)/build_native
TOOLS            = dump_ast dump_semantics emit_asm emit_bytecode build_native

PREFIX ?= /usr/local

.PHONY: all clean test e2e tools-test size-check boot-exports-check calynda install \
        $(TOOLS) runtime-aarch64 runtime-riscv64

all: test

$(BUILD_DIR) $(BUILD_DIR)/aarch64 $(BUILD_DIR)/riscv64:
	mkdir -p $@

# ---- Compiling --------------------------------------------------------

$(BUILD_DIR)/%.o: %.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(call objs,$(RUNTIME_SRCS)): CFLAGS = $(RUNTIME_CFLAGS)
$(call objs,$(RUNTIME_BOOT_SRCS)): CFLAGS = $(RUNTIME_CFLAGS) $(FREESTANDING)

# Code that runs once per invocation (command-line handling, archives, the
# bytecode text dump) is built for size: its speed does not matter and it is
# a sixth of the compiler.
COLD_SRCS := $(filter-out src/cli/tools/%,$(filter src/cli/% src/car/% src/bytecode/dump/%,$(ALL_SRCS)))
ifneq ($(DEBUG),1)
$(call objs,$(COLD_SRCS)): OPT_FLAGS = -Os
endif

# Anything that prints the version is rebuilt when it changes: the objects
# whose dependency files name the header that holds it, and the sources that
# use the macro directly.
VERSION_USERS := $(patsubst %.d,%.o,$(shell grep -ls 'calynda_metadata\.h' $(BUILD_DIR)/*.d)) \
                 $(call objs,$(shell grep -l 'CALYNDA_VERSION_STRING' $(ALL_SRCS) $(shell find tests -name '*.c')))
$(VERSION_USERS): $(VERSION_FILE)

# ---- Archives ---------------------------------------------------------

# Rebuilt from scratch so an object whose source was deleted does not linger.
define archive
	rm -f $@
	$(AR) rcs $@ $^
endef

$(LIBCALYNDA): $(call objs,$(LIB_SRCS))
	$(archive)

$(RUNTIME_LEGACY): $(call objs,$(RUNTIME_BASE_SRCS)) $(BUILD_DIR)/runtime_alloc_legacy.o
	$(archive)

$(RUNTIME_MS): $(call objs,$(RUNTIME_BASE_SRCS)) $(BUILD_DIR)/runtime_alloc_ms.o
	$(archive)

$(RUNTIME_BOOT): $(call objs,$(RUNTIME_BOOT_SRCS))
	$(archive)

# ---- Programs ---------------------------------------------------------

# Every program is its own objects plus the compiler library. The library
# shares its type-name tables with the runtime, hence the runtime archive.
LINK = $(CC) $(LDFLAGS) $(filter %.o,$^) $(LIBCALYNDA) $(RUNTIME_LEGACY) -o $@ $(PTHREAD_FLAGS)

$(CALYNDA_BIN): $(BUILD_DIR)/calynda.o $(LIBCALYNDA) $(RUNTIME_LEGACY)
	$(LINK)

$(BUILD_NATIVE_BIN): $(BUILD_DIR)/build_native.o $(BUILD_DIR)/build_native_utils.o $(LIBCALYNDA) $(RUNTIME_LEGACY)
	$(LINK)

$(addprefix $(BUILD_DIR)/,dump_ast dump_semantics emit_asm emit_bytecode): $(BUILD_DIR)/%: $(BUILD_DIR)/%.o $(LIBCALYNDA) $(RUNTIME_LEGACY)
	$(LINK)

# The compiler is no use without the runtimes it links programs against.
calynda: $(CALYNDA_BIN) $(RUNTIMES)
$(TOOLS): %: $(BUILD_DIR)/% $(RUNTIMES)

# ---- Unit tests -------------------------------------------------------

# $(call numbered,dir/test_name) is test_name.c plus test_name_<n>.c.
numbered = $(wildcard $(1).c $(1)_[0-9]*.c)

# Run in this order: front end first, so the first failure is the earliest stage.
TESTS = tokenizer ast parser ast_dump symbol_table type_resolution type_checker \
        semantic_dump hir_dump mir_dump bytecode_dump bytecode_dump_2 bytecode_dump_3 \
        lir_dump codegen_dump machine_dump runtime asm_emit build_native calynda_cli car

TEST_tokenizer       := $(call numbered,tests/frontend/tokenizer/test_tokenizer)
TEST_ast             := $(call numbered,tests/frontend/ast/test_ast)
TEST_ast_dump        := $(call numbered,tests/frontend/ast/test_ast_dump)
TEST_parser          := $(call numbered,tests/frontend/parser/test_parser)
TEST_symbol_table    := $(call numbered,tests/sema/symbols/test_symbol_table)
TEST_semantic_dump   := $(call numbered,tests/sema/symbols/test_semantic_dump)
TEST_type_resolution := $(call numbered,tests/sema/resolution/test_type_resolution)
TEST_type_checker    := $(call numbered,tests/sema/checker/test_type_checker)
TEST_hir_dump        := $(call numbered,tests/ir/hir/test_hir_dump)
TEST_mir_dump        := $(call numbered,tests/ir/mir/test_mir_dump)
TEST_lir_dump        := $(call numbered,tests/ir/lir/test_lir_dump)
# The bytecode tests are three programs, not one.
TEST_bytecode_dump   := tests/ir/bytecode/test_bytecode_dump.c
TEST_bytecode_dump_2 := tests/ir/bytecode/test_bytecode_dump_2.c
TEST_bytecode_dump_3 := tests/ir/bytecode/test_bytecode_dump_3.c
TEST_codegen_dump    := $(call numbered,tests/backend/codegen/test_codegen_dump)
TEST_machine_dump    := $(call numbered,tests/backend/codegen/test_machine_dump)
TEST_runtime         := $(call numbered,tests/backend/tools/test_runtime)
TEST_asm_emit        := $(call numbered,tests/backend/emit/test_asm_emit) tests/backend/emit/test_asm_emit_cross.c
TEST_build_native    := $(call numbered,tests/backend/emit/test_build_native)
TEST_calynda_cli     := $(call numbered,tests/backend/tools/test_calynda_cli)
TEST_car             := $(call numbered,tests/backend/tools/test_car)

TEST_BINS = $(addprefix $(BUILD_DIR)/test_,$(TESTS))

define test_rule
$(BUILD_DIR)/test_$(1): $$(call objs,$$(TEST_$(1))) $(LIBCALYNDA) $(RUNTIME_LEGACY)
	$$(LINK)
endef
$(foreach test,$(TESTS),$(eval $(call test_rule,$(test))))

# Tests hold whole expected dumps as string literals, longer than the 4095
# characters C99 obliges a compiler to accept; GCC and Clang take them.
$(call objs,$(foreach test,$(TESTS),$(TEST_$(test)))): WARN_FLAGS += -Wno-overlength-strings

# These two run the compiler and the build_native tool as programs.
$(BUILD_DIR)/test_build_native $(BUILD_DIR)/test_calynda_cli: | $(CALYNDA_BIN) $(BUILD_NATIVE_BIN) $(RUNTIMES)

# Every test source belongs to a test binary; a file the lists above miss
# would otherwise never be compiled or run.
UNLISTED_TESTS := $(filter-out $(foreach test,$(TESTS),$(TEST_$(test))),$(shell find tests -name '*.c'))
ifneq ($(UNLISTED_TESTS),)
$(error Test sources that belong to no test binary: $(UNLISTED_TESTS))
endif

test: $(TEST_BINS) $(CALYNDA_BIN) $(BUILD_NATIVE_BIN) $(RUNTIMES)
	@for test in $(TEST_BINS); do ./$$test || exit 1; done
	sh tests/e2e/run.sh $(CALYNDA_BIN)
	sh tests/tools/check_surface.sh $(CALYNDA_BIN)
	@$(MAKE) --no-print-directory size-check
	@$(MAKE) --no-print-directory boot-exports-check

# End-to-end tests only: compile and run the programs under tests/e2e.
e2e: $(CALYNDA_BIN) $(RUNTIMES)
	sh tests/e2e/run.sh $(CALYNDA_BIN)

# The commands editors and the MCP server call.
tools-test: $(CALYNDA_BIN)
	sh tests/tools/check_surface.sh $(CALYNDA_BIN)

# ---- Checks -----------------------------------------------------------

# Size budgets for release builds (see tests/e2e for the per-program budgets).
# The compiler was 2.66 MB before it was built optimised and stripped. The
# budget is there to catch that kind of regression, with room for features:
# it was 550 KB until floating point, thread_local, variadics, function
# values and the check/surface commands were added (568 KB).
CALYNDA_MAX_BYTES ?= 614400
size-check: $(CALYNDA_BIN)
ifeq ($(DEBUG),1)
	@echo "size-check: skipped for DEBUG=1 builds"
else
	@size=$$(wc -c < $(CALYNDA_BIN)); \
	if [ "$$size" -gt $(CALYNDA_MAX_BYTES) ]; then \
		echo "size-check: $(CALYNDA_BIN) is $$size bytes, budget is $(CALYNDA_MAX_BYTES)"; exit 1; \
	else \
		echo "size-check: $(CALYNDA_BIN) is $$size bytes (budget $(CALYNDA_MAX_BYTES))"; \
	fi
endif

# The compiler tells users which features a boot program cannot use by
# comparing what the program needs with what the boot runtime exports. That
# list is written down in native_link.c; fail if it drifts from the archive.
boot-exports-check: $(RUNTIME_BOOT)
	@nm -g --defined-only $(RUNTIME_BOOT) | awk 'NF == 3 { print $$3 }' | sort -u > $(BUILD_DIR)/boot_exports.actual; \
	sed -n '/BOOT_RUNTIME_EXPORTS\[\] = {/,/};/p' src/cli/native_link.c | sed -n 's/^ *"\(.*\)",\{0,1\}$$/\1/p' | sort -u > $(BUILD_DIR)/boot_exports.listed; \
	if cmp -s $(BUILD_DIR)/boot_exports.actual $(BUILD_DIR)/boot_exports.listed; then \
		echo "boot-exports-check: $$(wc -l < $(BUILD_DIR)/boot_exports.listed | tr -d ' ') boot runtime helpers match native_link.c"; \
	else \
		echo "boot-exports-check: BOOT_RUNTIME_EXPORTS in src/cli/native_link.c does not match calynda_runtime_boot.a:"; \
		diff $(BUILD_DIR)/boot_exports.listed $(BUILD_DIR)/boot_exports.actual; exit 1; \
	fi

# Installs the compiler together with the runtime archives it links against.
install: $(CALYNDA_BIN) $(RUNTIMES)
	sh ./install.sh --no-build --prefix $(PREFIX)

clean:
	rm -rf $(BUILD_DIR)

# ---- Cross-compiled runtimes ------------------------------------------

CROSS_CC_aarch64 = aarch64-linux-gnu-gcc
CROSS_CC_riscv64 = riscv64-linux-gnu-gcc

# $(1) is the architecture. Objects go in build/<arch>/; the archives are
# named calynda_runtime[_ms|_boot]_<arch>.a, which is what the compiler looks for.
define cross_runtime
cross_objs_$(1) = $$(addprefix $(BUILD_DIR)/$(1)/,$$(notdir $$(1:.c=.o)))

$(BUILD_DIR)/$(1)/%.o: %.c | $(BUILD_DIR)/$(1)
	$$(CROSS_CC_$(1)) $$(RUNTIME_CFLAGS) $$(if $$(filter runtime_boot,$$*),$$(FREESTANDING)) -c $$< -o $$@

$(BUILD_DIR)/calynda_runtime_$(1).a: $$(call cross_objs_$(1),$$(RUNTIME_BASE_SRCS)) $(BUILD_DIR)/$(1)/runtime_alloc_legacy.o
	$$(archive)

$(BUILD_DIR)/calynda_runtime_ms_$(1).a: $$(call cross_objs_$(1),$$(RUNTIME_BASE_SRCS)) $(BUILD_DIR)/$(1)/runtime_alloc_ms.o
	$$(archive)

$(BUILD_DIR)/calynda_runtime_boot_$(1).a: $$(call cross_objs_$(1),$$(RUNTIME_BOOT_SRCS))
	$$(archive)

runtime-$(1): $(BUILD_DIR)/calynda_runtime_$(1).a $(BUILD_DIR)/calynda_runtime_ms_$(1).a $(BUILD_DIR)/calynda_runtime_boot_$(1).a
endef
$(eval $(call cross_runtime,aarch64))
$(eval $(call cross_runtime,riscv64))

-include $(wildcard $(BUILD_DIR)/*.d $(BUILD_DIR)/*/*.d)

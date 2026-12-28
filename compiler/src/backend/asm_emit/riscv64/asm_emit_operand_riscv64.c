#include "asm_emit_internal.h"
#include "runtime.h"
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/*  Caller-saved register preserve detection (RV64)                    */
/* ------------------------------------------------------------------ */

/*
 * Map an RV64 caller-saved allocatable register name to a preserve index.
 * Returns -1 if the register is not a caller-saved allocatable register.
 * RV64 allocatable registers: t1-t6 (all are caller-saved).
 */
int ae_rv64_preserve_index(const char *reg_name) {
    if (!reg_name || reg_name[0] != 't') {
        return -1;
    }
    if (reg_name[1] >= '1' && reg_name[1] <= '2' && reg_name[2] == '\0') {
        return reg_name[1] - '1';
    }
    if (reg_name[1] >= '3' && reg_name[1] <= '6' && reg_name[2] == '\0') {
        return reg_name[1] - '3' + 2;
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/*  RV64 unit layout computation                                       */
/* ------------------------------------------------------------------ */

AsmUnitLayout ae_compute_unit_layout_riscv64(const MachineUnit *unit) {
    AsmUnitLayout layout;
    size_t block_index;
    size_t instruction_index;
    size_t named_local_words;
    bool preserve_seen[6];
    int pi;
    size_t preserve_count;

    memset(&layout, 0, sizeof(layout));
    memset(preserve_seen, 0, sizeof(preserve_seen));
    layout.frame_words = unit->frame_slot_count;
    layout.spill_words = unit->spill_slot_count;
    layout.helper_words = unit->helper_slot_count;
    layout.outgoing_words = unit->outgoing_stack_slot_count;

    /*
     * saved_reg_words = 2: t0 (work register) and s1 (scratch2).
     * Both are saved in the prologue below s0.
     */
    layout.saved_reg_words = 2;

    /* Detect calls and caller-saved preserve push/pop */
    for (block_index = 0; block_index < unit->block_count; block_index++) {
        for (instruction_index = 0;
             instruction_index < unit->blocks[block_index].instruction_count;
             instruction_index++) {
            const char *text =
                unit->blocks[block_index].instructions[instruction_index].text;

            if (ae_starts_with(text, "call ")) {
                layout.has_calls = true;
            }
            if (ae_starts_with(text, "push ")) {
                pi = ae_rv64_preserve_index(text + 5);
                if (pi >= 0) {
                    preserve_seen[pi] = true;
                }
            }
        }
    }

    preserve_count = 0;
    for (pi = 0; pi < 6; pi++) {
        if (preserve_seen[pi]) {
            preserve_count++;
        }
    }
    layout.call_preserve_words = preserve_count;

    named_local_words = layout.frame_words + layout.spill_words +
                        layout.helper_words + layout.call_preserve_words +
                        layout.outgoing_words;

    /* RV64 requires 16-byte stack alignment.
     * addi sp, sp, -16 saves ra+s0.  The sub sp allocates
     * (saved_reg_words + total_local_words) * 8 bytes,
     * which must be a multiple of 16. */
    if ((layout.saved_reg_words + named_local_words) % 2 != 0) {
        layout.alignment_pad_words = 1;
    }
    layout.total_local_words = named_local_words + layout.alignment_pad_words;
    return layout;
}

/* ------------------------------------------------------------------ */
/*  RV64 operand translation                                           */
/* ------------------------------------------------------------------ */

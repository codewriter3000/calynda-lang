#include "asm_emit_internal.h"
#include "runtime.h"
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/*  Caller-saved register preserve detection (ARM64)                   */
/* ------------------------------------------------------------------ */

/*
 * Map an ARM64 caller-saved allocatable register name to a preserve index.
 * Returns -1 if the register is not a caller-saved allocatable register.
 * ARM64 allocatable registers: x9-x15 (all are caller-saved).
 */
int ae_arm64_preserve_index(const char *reg_name) {
    if (strlen(reg_name) < 2 || reg_name[0] != 'x') {
        return -1;
    }
    {
        int regnum = atoi(reg_name + 1);

        if (regnum >= 9 && regnum <= 15) {
            return regnum - 9;
        }
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/*  AArch64 unit layout computation                                    */
/* ------------------------------------------------------------------ */

AsmUnitLayout ae_compute_unit_layout_aarch64(const MachineUnit *unit) {
    AsmUnitLayout layout;
    size_t block_index;
    size_t instruction_index;
    size_t named_local_words;
    bool preserve_seen[7];
    int pi;
    size_t preserve_count;

    memset(&layout, 0, sizeof(layout));
    memset(preserve_seen, 0, sizeof(preserve_seen));
    layout.frame_words = unit->frame_slot_count;
    layout.spill_words = unit->spill_slot_count;
    layout.helper_words = unit->helper_slot_count;
    layout.outgoing_words = unit->outgoing_stack_slot_count;

    /*
     * The work register (x16) is always saved: saved_reg_words = 1.
     * On ARM64, no allocatable registers (x9-x15) are callee-saved,
     * so the machine prologue does not push any additional registers.
     */
    layout.saved_reg_words = 1;

    /* Detect calls and caller-saved preserve push/pop */
    for (block_index = 0; block_index < unit->block_count; block_index++) {
        for (instruction_index = 0;
             instruction_index < unit->blocks[block_index].instruction_count;
             instruction_index++) {
            const char *text = unit->blocks[block_index].instructions[instruction_index].text;

            if (ae_starts_with(text, "bl ")) {
                layout.has_calls = true;
            }
            if (ae_starts_with(text, "push ")) {
                const char *reg = text + 5;

                pi = ae_arm64_preserve_index(reg);
                if (pi >= 0) {
                    preserve_seen[pi] = true;
                }
            }
        }
    }

    preserve_count = 0;
    for (pi = 0; pi < 7; pi++) {
        if (preserve_seen[pi]) {
            preserve_count++;
        }
    }
    layout.call_preserve_words = preserve_count;

    named_local_words = layout.frame_words + layout.spill_words +
                        layout.helper_words + layout.call_preserve_words +
                        layout.outgoing_words;

    /* ARM64 requires 16-byte stack alignment. The stp x29,x30 uses 16 bytes.
     * The sub sp allocates (saved_reg_words + total_local_words) * 8 bytes,
     * which must be a multiple of 16.  So (saved_reg_words + total) must be even. */
    if ((layout.saved_reg_words + named_local_words) % 2 != 0) {
        layout.alignment_pad_words = 1;
    }
    layout.total_local_words = named_local_words + layout.alignment_pad_words;
    return layout;
}

/* ------------------------------------------------------------------ */
/*  AArch64 operand translation                                        */
/* ------------------------------------------------------------------ */

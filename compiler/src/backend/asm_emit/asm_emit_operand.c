#include "asm_emit_internal.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

AsmUnitLayout ae_compute_unit_layout(const MachineUnit *unit) {
    AsmUnitLayout layout;
    size_t block_index;
    size_t instruction_index;
    size_t named_local_words;

    memset(&layout, 0, sizeof(layout));
    layout.frame_words = unit->frame_slot_count;
    layout.spill_words = unit->spill_slot_count;
    layout.helper_words = unit->helper_slot_count;
    layout.outgoing_words = unit->outgoing_stack_slot_count;

    if (unit->block_count > 0) {
        const MachineBlock *entry_block = &unit->blocks[0];

        for (instruction_index = 0; instruction_index < entry_block->instruction_count; instruction_index++) {
            if (strcmp(entry_block->instructions[instruction_index].text, "push r12") == 0) {
                layout.saves_r12 = true;
            } else if (strcmp(entry_block->instructions[instruction_index].text, "push r13") == 0) {
                layout.saves_r13 = true;
            }
        }
    }

    for (block_index = 0; block_index < unit->block_count; block_index++) {
        for (instruction_index = 0;
             instruction_index < unit->blocks[block_index].instruction_count;
             instruction_index++) {
            const char *text = unit->blocks[block_index].instructions[instruction_index].text;

            if (ae_starts_with(text, "call ")) {
                layout.has_calls = true;
            }
            if (strcmp(text, "push r10") == 0 || strcmp(text, "pop r10") == 0) {
                layout.preserves_r10 = true;
            }
            if (strcmp(text, "push r11") == 0 || strcmp(text, "pop r11") == 0) {
                layout.preserves_r11 = true;
            }
        }
    }

    layout.saved_reg_words = 1 + (layout.saves_r12 ? 1 : 0) + (layout.saves_r13 ? 1 : 0);
    layout.call_preserve_words = (layout.preserves_r10 ? 1 : 0) + (layout.preserves_r11 ? 1 : 0);
    named_local_words = layout.frame_words + layout.spill_words + layout.helper_words + layout.call_preserve_words + layout.outgoing_words;
    if (layout.has_calls && ((layout.saved_reg_words + named_local_words) % 2) != 0) {
        layout.alignment_pad_words = 1;
    }
    layout.total_local_words = named_local_words + layout.alignment_pad_words;
    return layout;
}

#include "asm_emit_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool ae_source_span_is_valid(AstSourceSpan span) {
    return span.start_line > 0 && span.start_column > 0;
}

static size_t ae_find_program_unit_index(const AsmEmitContext *context,
                                         const char *name) {
    size_t i;

    if (!context || !context->program || !name) {
        return (size_t)-1;
    }

    for (i = 0; i < context->program->unit_count; i++) {
        if (context->program->units[i].name &&
            strcmp(context->program->units[i].name, name) == 0) {
            return i;
        }
    }

    return (size_t)-1;
}

static void ae_mark_unit_reachable(AsmEmitContext *context, size_t unit_index);

static void ae_mark_named_unit_reachable(AsmEmitContext *context, const char *name) {
    size_t unit_index = ae_find_program_unit_index(context, name);

    if (unit_index == (size_t)-1) {
        return;
    }

    ae_mark_unit_reachable(context, unit_index);
}

static void ae_mark_unit_dependencies(AsmEmitContext *context,
                                      const MachineUnit *unit) {
    size_t block_index;

    if (!context || !unit) {
        return;
    }

    for (block_index = 0; block_index < unit->block_count; block_index++) {
        size_t instruction_index;

        for (instruction_index = 0;
             instruction_index < unit->blocks[block_index].instruction_count;
             instruction_index++) {
            const MachineInstruction *instruction =
                &unit->blocks[block_index].instructions[instruction_index];
            size_t operand_index;

            /* A unit is needed when it is called, when its address is taken,
             * or when a global it initialises is read or written. */
            for (operand_index = 0; operand_index < instruction->operand_count; operand_index++) {
                const MachineOperand *operand = &instruction->operands[operand_index];

                if (operand->kind == MACHINE_OPERAND_CALL_TARGET ||
                    operand->kind == MACHINE_OPERAND_CODE ||
                    operand->kind == MACHINE_OPERAND_GLOBAL) {
                    ae_mark_named_unit_reachable(context, operand->text);
                }
            }
        }
    }
}

static void ae_mark_unit_reachable(AsmEmitContext *context, size_t unit_index) {
    if (!context || !context->program || !context->reachable_units ||
        unit_index >= context->program->unit_count || context->reachable_units[unit_index]) {
        return;
    }

    context->reachable_units[unit_index] = true;
    ae_mark_unit_dependencies(context, &context->program->units[unit_index]);
}

static bool ae_compute_reachable_units(AsmEmitContext *context) {
    size_t unit_index;
    bool found_start = false;

    if (!context || !context->program) {
        return false;
    }

    if (context->program->unit_count == 0) {
        return true;
    }

    context->reachable_units = calloc(context->program->unit_count,
                                      sizeof(*context->reachable_units));
    if (!context->reachable_units) {
        return false;
    }

    for (unit_index = 0; unit_index < context->program->unit_count; unit_index++) {
        if (context->program->units[unit_index].kind == LIR_UNIT_START) {
            found_start = true;
            ae_mark_unit_reachable(context, unit_index);
        }
    }

    if (!found_start) {
        memset(context->reachable_units,
               1,
               context->program->unit_count * sizeof(*context->reachable_units));
    }

    return true;
}

/* Marks every unit whose address is taken by a `code(name)` operand. */
static bool ae_compute_closure_units(AsmEmitContext *context) {
    size_t unit_index;

    if (context->program->unit_count == 0) {
        return true;
    }
    context->closure_units = calloc(context->program->unit_count,
                                    sizeof(*context->closure_units));
    if (!context->closure_units) {
        return false;
    }
    for (unit_index = 0; unit_index < context->program->unit_count; unit_index++) {
        const MachineUnit *unit = &context->program->units[unit_index];
        size_t block_index;

        for (block_index = 0; block_index < unit->block_count; block_index++) {
            size_t instruction_index;

            for (instruction_index = 0;
                 instruction_index < unit->blocks[block_index].instruction_count;
                 instruction_index++) {
                const MachineInstruction *instruction =
                    &unit->blocks[block_index].instructions[instruction_index];
                size_t operand_index;

                for (operand_index = 0; operand_index < instruction->operand_count;
                     operand_index++) {
                    const MachineOperand *operand = &instruction->operands[operand_index];
                    size_t target;

                    if (operand->kind != MACHINE_OPERAND_CODE) {
                        continue;
                    }
                    for (target = 0; target < context->program->unit_count; target++) {
                        const char *name = context->program->units[target].name;

                        if (name && strcmp(name, operand->text) == 0) {
                            context->closure_units[target] = true;
                        }
                    }
                }
            }
        }
    }
    return true;
}

bool ae_unit_needs_closure_wrapper(const AsmEmitContext *context, const MachineUnit *unit) {
    size_t unit_index;

    if (!context || !context->program || !unit) {
        return false;
    }
    if (unit->kind == LIR_UNIT_LAMBDA) {
        return true;
    }
    if (unit->kind != LIR_UNIT_BINDING && unit->kind != LIR_UNIT_ASM) {
        return false;
    }
    unit_index = (size_t)(unit - context->program->units);
    return context->closure_units && unit_index < context->program->unit_count &&
           context->closure_units[unit_index];
}

bool asm_emit_get_error(const MachineProgram *program, AsmEmitError *out) {
    const MachineBuildError *machine_error;

    if (!program || !out) {
        return false;
    }

    memset(out, 0, sizeof(*out));
    machine_error = machine_get_error(program);
    if (!machine_error) {
        return false;
    }

    out->primary_span = machine_error->primary_span;
    out->related_span = machine_error->related_span;
    out->has_related_span = machine_error->has_related_span;
    memcpy(out->message, machine_error->message, sizeof(out->message));
    return true;
}

bool asm_emit_format_error(const AsmEmitError *error,
                           char *buffer,
                           size_t buffer_size) {
    int written;

    if (!error || !buffer || buffer_size == 0) {
        return false;
    }

    if (ae_source_span_is_valid(error->primary_span)) {
        if (error->has_related_span && ae_source_span_is_valid(error->related_span)) {
            written = snprintf(buffer,
                               buffer_size,
                               "%d:%d: %s Related location at %d:%d.",
                               error->primary_span.start_line,
                               error->primary_span.start_column,
                               error->message,
                               error->related_span.start_line,
                               error->related_span.start_column);
        } else {
            written = snprintf(buffer,
                               buffer_size,
                               "%d:%d: %s",
                               error->primary_span.start_line,
                               error->primary_span.start_column,
                               error->message);
        }
    } else {
        written = snprintf(buffer, buffer_size, "%s", error->message);
    }

    return written >= 0 && (size_t)written < buffer_size;
}

bool asm_emit_program(FILE *out, const MachineProgram *program) {
    AsmEmitContext context;
    size_t unit_index;
    bool is_arm64;
    bool ok = false;

    ae_clear_error();
    if (!out || !program) {
        return false;
    }
    if (machine_get_error(program) != NULL) {
        return false;
    }

    memset(&context, 0, sizeof(context));
    context.program = program;
    if (!ae_compute_reachable_units(&context) || !ae_compute_closure_units(&context)) {
        goto cleanup;
    }
    is_arm64 = program->target_desc &&
               program->target_desc->kind == TARGET_KIND_AARCH64_AAPCS_ELF;
    {
        bool is_riscv64 = program->target_desc &&
                          program->target_desc->kind == TARGET_KIND_RISCV64_LP64D_ELF;

        if (is_arm64 || is_riscv64) {
            if (fputs(".text\n", out) == EOF) {
                goto cleanup;
            }
        } else {
            if (fputs(".intel_syntax noprefix\n.text\n", out) == EOF) {
                goto cleanup;
            }
        }
    }
    for (unit_index = 0; unit_index < program->unit_count; unit_index++) {
        if (!ae_is_unit_reachable(&context, unit_index)) {
            continue;
        }
        if (!ae_emit_unit_text(&context, out, unit_index, &program->units[unit_index])) {
            goto cleanup;
        }
    }
    {
        bool is_riscv64 = program->target_desc &&
                          program->target_desc->kind == TARGET_KIND_RISCV64_LP64D_ELF;

        if (is_arm64) {
            if (!ae_emit_program_entry_glue_aarch64(&context, out)) {
                goto cleanup;
            }
        } else if (is_riscv64) {
            if (!ae_emit_program_entry_glue_riscv64(&context, out)) {
                goto cleanup;
            }
        } else {
            if (!ae_emit_program_entry_glue(&context, out)) {
                goto cleanup;
            }
        }
    }
    if (!ae_emit_rodata(out, &context) || !ae_emit_data(out, &context) ||
        !ae_emit_thread_local_data(out, &context) ||
        !ae_emit_line(out, ".section .note.GNU-stack,\"\",@progbits\n")) {
        goto cleanup;
    }

    ok = !ferror(out);

cleanup:
    free(context.reachable_units);
    free(context.closure_units);
    return ok;
}

char *asm_emit_program_to_string(const MachineProgram *program) {
    FILE *stream;
    char *buffer;
    long size;
    size_t read_size;

    if (!program) {
        return NULL;
    }

    stream = tmpfile();
    if (!stream) {
        return NULL;
    }

    if (!asm_emit_program(stream, program) || fflush(stream) != 0 ||
        fseek(stream, 0, SEEK_END) != 0) {
        fclose(stream);
        return NULL;
    }

    size = ftell(stream);
    if (size < 0 || fseek(stream, 0, SEEK_SET) != 0) {
        fclose(stream);
        return NULL;
    }

    buffer = malloc((size_t)size + 1);
    if (!buffer) {
        fclose(stream);
        return NULL;
    }

    read_size = fread(buffer, 1, (size_t)size, stream);
    fclose(stream);
    if (read_size != (size_t)size) {
        free(buffer);
        return NULL;
    }

    buffer[size] = '\0';
    return buffer;
}

bool ae_emit_line(FILE *out, const char *format, ...) {
    va_list args;
    int written;

    va_start(args, format);
    written = vfprintf(out, format, args);
    va_end(args);
    return written >= 0;
}

/* x86-64 instructions take at most a sign-extended 32-bit immediate; only
 * `mov reg, imm` can carry a full 64-bit value. */
static bool ae_immediate_needs_64_bits(const AsmOperand *operand) {
    const char *text;
    char *end = NULL;

    if (!operand || operand->kind != ASM_OPERAND_IMMEDIATE || !operand->text) {
        return false;
    }
    text = operand->text;
    if (text[0] == '-') {
        long long value = strtoll(text, &end, 10);

        return end && *end == '\0' && value < -2147483648LL;
    } else {
        unsigned long long value = strtoull(text, &end, 10);

        return end && *end == '\0' && end != text && value > 2147483647ULL;
    }
}

bool ae_emit_two_operand(FILE *out,
                         const char *mnemonic,
                         AsmOperand *destination,
                         AsmOperand *source) {
    const char *scratch;

    if (!out || !mnemonic || !destination || !source) {
        return false;
    }

    /*
     * The scratch register for moves that x86 cannot encode directly. An
     * outgoing stack argument is written after rcx already holds the fourth
     * argument, so those writes go through rax, which is free until the call.
     */
    scratch = (destination->kind == ASM_OPERAND_MEMORY && destination->text &&
               strstr(destination->text, "[rsp") != NULL) ? "rax" : "rcx";

    if (ae_immediate_needs_64_bits(source) &&
        !(strcmp(mnemonic, "mov") == 0 && destination->kind == ASM_OPERAND_REGISTER) &&
        !(destination->kind == ASM_OPERAND_REGISTER && strcmp(destination->text, "rcx") == 0)) {
        /* Materialise the constant in the emitter's scratch register. */
        return ae_emit_line(out, "    mov %s, %s\n", scratch, source->text) &&
               ae_emit_line(out, "    %s ", mnemonic) &&
               ae_write_operand(out, destination) &&
               ae_emit_line(out, ", %s\n", scratch);
    }

    if (strcmp(mnemonic, "mov") == 0) {
        if (destination->kind == ASM_OPERAND_REGISTER && source->kind == ASM_OPERAND_ADDRESS) {
            return ae_emit_line(out, "    lea %s, [rip + %s]\n", destination->text, source->text);
        }
        if (destination->kind == ASM_OPERAND_MEMORY &&
            (source->kind == ASM_OPERAND_MEMORY || source->kind == ASM_OPERAND_ADDRESS)) {
            if (source->kind == ASM_OPERAND_ADDRESS) {
                return ae_emit_line(out, "    lea %s, [rip + %s]\n", scratch, source->text) &&
                       ae_emit_line(out, "    mov %s, %s\n", destination->text, scratch);
            }
            return ae_emit_line(out, "    mov %s, %s\n", scratch, source->text) &&
                   ae_emit_line(out, "    mov %s, %s\n", destination->text, scratch);
        }
    }
    if (strcmp(mnemonic, "cmp") == 0 && destination->kind == ASM_OPERAND_MEMORY &&
        source->kind == ASM_OPERAND_MEMORY) {
        return ae_emit_line(out, "    mov rcx, %s\n", source->text) &&
               ae_emit_line(out, "    cmp %s, rcx\n", destination->text);
    }

    if (!ae_emit_line(out, "    %s ", mnemonic) ||
        !ae_write_operand(out, destination) ||
        !ae_emit_line(out, ", ") ||
        !ae_write_operand(out, source) ||
        !ae_emit_line(out, "\n")) {
        return false;
    }

    return true;
}

bool ae_emit_setcc(FILE *out, const char *mnemonic, AsmOperand *destination) {
    const char *byte_reg = NULL;

    if (!out || !mnemonic || !destination || destination->kind != ASM_OPERAND_REGISTER) {
        return false;
    }

    if (strcmp(destination->text, "rax") == 0) {
        byte_reg = "al";
    } else if (strcmp(destination->text, "rcx") == 0) {
        byte_reg = "cl";
    } else if (strcmp(destination->text, "rdx") == 0) {
        byte_reg = "dl";
    } else if (strcmp(destination->text, "rdi") == 0) {
        byte_reg = "dil";
    } else if (strcmp(destination->text, "rsi") == 0) {
        byte_reg = "sil";
    } else if (strcmp(destination->text, "r8") == 0) {
        byte_reg = "r8b";
    } else if (strcmp(destination->text, "r9") == 0) {
        byte_reg = "r9b";
    } else if (strcmp(destination->text, "r10") == 0) {
        byte_reg = "r10b";
    } else if (strcmp(destination->text, "r11") == 0) {
        byte_reg = "r11b";
    } else if (strcmp(destination->text, "r12") == 0) {
        byte_reg = "r12b";
    } else if (strcmp(destination->text, "r13") == 0) {
        byte_reg = "r13b";
    } else if (strcmp(destination->text, "r14") == 0) {
        byte_reg = "r14b";
    } else if (strcmp(destination->text, "r15") == 0) {
        byte_reg = "r15b";
    }

    if (!byte_reg) {
        return false;
    }

    return ae_emit_line(out, "    %s %s\n", mnemonic, byte_reg) &&
           ae_emit_line(out, "    movzx %s, %s\n", destination->text, byte_reg);
}

bool ae_emit_shift(FILE *out,
                   const char *mnemonic,
                   AsmOperand *destination,
                   AsmOperand *source) {
    if (!out || !mnemonic || !destination || !source) {
        return false;
    }
    if (source->kind == ASM_OPERAND_IMMEDIATE) {
        return ae_emit_two_operand(out, mnemonic, destination, source);
    }
    return ae_emit_line(out, "    mov rcx, ") &&
           ae_write_operand(out, source) &&
           ae_emit_line(out, "\n    %s %s, cl\n", mnemonic, destination->text);
}

bool ae_emit_div(FILE *out, const char *mnemonic, AsmOperand *source, size_t label_id) {
    AsmOperand divisor;
    char rcx_name[] = "rcx";

    if (!out || !mnemonic || !source) {
        return false;
    }
    divisor = *source;
    if (source->kind == ASM_OPERAND_IMMEDIATE || source->kind == ASM_OPERAND_ADDRESS) {
        if (!ae_emit_line(out, "    mov rcx, ") || !ae_write_operand(out, source) ||
            !ae_emit_line(out, "\n")) {
            return false;
        }
        divisor.kind = ASM_OPERAND_REGISTER;
        divisor.text = rcx_name;
    }
    if (strcmp(mnemonic, "idiv") == 0) {
        /*
         * The most negative integer divided by -1 does not fit, and idiv
         * traps on it. Dividing by -1 is negation, which wraps the way the
         * other targets' divide instructions do, and leaves no remainder.
         */
        if (!ae_emit_line(out, "    cmp ") || !ae_write_operand(out, &divisor) ||
            !ae_emit_line(out, ", -1\n"
                               "    jne .Lcalynda_idiv_%zu\n"
                               "    neg rax\n"
                               "    xor edx, edx\n"
                               "    jmp .Lcalynda_idivdone_%zu\n"
                               ".Lcalynda_idiv_%zu:\n",
                          label_id, label_id, label_id) ||
            !ae_emit_line(out, "    idiv ") || !ae_write_operand(out, &divisor) ||
            !ae_emit_line(out, "\n.Lcalynda_idivdone_%zu:\n", label_id)) {
            return false;
        }
        return true;
    }
    return ae_emit_line(out, "    %s ", mnemonic) && ae_write_operand(out, &divisor) &&
           ae_emit_line(out, "\n");
}

#include "machine_internal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * The one place that decides what a machine operand is. The machine layer
 * writes an instruction as text; it is read back here, once, as it is
 * appended, and every back end then works from the result. What a bare name
 * means is settled by the instruction it is in, never by its spelling: the
 * operand of a call is a function, the last operand of a branch is a block,
 * and any other bare name has to be a register of the target. A function may
 * therefore be called `rax`, `x9` or `bbq`.
 */

static bool mo_name_in_list(const char *name, const char *const *list, size_t count) {
    size_t i;

    for (i = 0; i < count; i++) {
        if (strcmp(name, list[i]) == 0) {
            return true;
        }
    }
    return false;
}

bool machine_register_is_valid(TargetKind target, const char *name) {
    static const char *const x86_64[] = {
        "rax", "rbp", "rsp", "rdi", "rsi", "rdx", "rcx",
        "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"
    };
    static const char *const aarch64[] = {
        "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7",
        "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15",
        "x16", "x17", "x18", "x19", "x20", "x21", "x22", "x23",
        "x24", "x25", "x26", "x27", "x28", "x29", "x30", "sp"
    };
    static const char *const riscv64[] = {
        "zero", "ra", "sp",
        "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
        "t0", "t1", "t2", "t3", "t4", "t5", "t6",
        "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7",
        "s8", "s9", "s10", "s11"
    };

    if (!name) {
        return false;
    }
    switch (target) {
    case TARGET_KIND_X86_64_SYSV_ELF:
        return mo_name_in_list(name, x86_64, sizeof(x86_64) / sizeof(x86_64[0]));
    case TARGET_KIND_AARCH64_AAPCS_ELF:
        return mo_name_in_list(name, aarch64, sizeof(aarch64) / sizeof(aarch64[0]));
    case TARGET_KIND_RISCV64_LP64D_ELF:
        return mo_name_in_list(name, riscv64, sizeof(riscv64) / sizeof(riscv64[0]));
    }
    return false;
}

static bool mo_opcode_is_call(MachineOpcode opcode) {
    return opcode == MACHINE_OP_CALL || opcode == MACHINE_OP_BL;
}

static bool mo_opcode_is_branch(MachineOpcode opcode) {
    return opcode == MACHINE_OP_JMP || opcode == MACHINE_OP_JNE ||
           opcode == MACHINE_OP_B || opcode == MACHINE_OP_B_NE ||
           opcode == MACHINE_OP_J || opcode == MACHINE_OP_BNE;
}

static char *mo_copy_n(const char *text, size_t length) {
    char *copy = malloc(length + 1);

    if (copy) {
        memcpy(copy, text, length);
        copy[length] = '\0';
    }
    return copy;
}

/* The end of the operand starting at `text`: the next comma that is not
 * inside parentheses or a quoted literal, or the end of the text. */
static const char *mo_operand_end(const char *text) {
    size_t depth = 0;
    bool quoted = false;

    for (; *text; text++) {
        if (quoted) {
            if (*text == '\\' && text[1]) {
                text++;
            } else if (*text == '"') {
                quoted = false;
            }
        } else if (*text == '"') {
            quoted = true;
        } else if (*text == '(') {
            depth++;
        } else if (*text == ')' && depth > 0) {
            depth--;
        } else if (*text == ',' && depth == 0) {
            break;
        }
    }
    return text;
}

static const struct {
    const char        *prefix;
    MachineOperandKind kind;
    bool               indexed;
} MO_FORMS[] = {
    { "frame(",    MACHINE_OPERAND_FRAME,           false },
    { "spill(",    MACHINE_OPERAND_SPILL,           true  },
    { "helper(",   MACHINE_OPERAND_HELPER,          true  },
    { "argin(",    MACHINE_OPERAND_ARG_IN,          true  },
    { "argout(",   MACHINE_OPERAND_ARG_OUT,         true  },
    { "env(",      MACHINE_OPERAND_CAPTURE,         true  },
    { "global(",   MACHINE_OPERAND_GLOBAL,          false },
    { "code(",     MACHINE_OPERAND_CODE,            false },
    { "symbol(",   MACHINE_OPERAND_SYMBOL,          false },
    { "text(",     MACHINE_OPERAND_TEXT,            false },
    { "string(",   MACHINE_OPERAND_STRING,          false },
    { "typedesc(", MACHINE_OPERAND_TYPE_DESCRIPTOR, false },
    { "tag(",      MACHINE_OPERAND_TEMPLATE_TAG,    false },
    { "type(",     MACHINE_OPERAND_TYPE_TAG,        false },
    { "int32(",    MACHINE_OPERAND_IMMEDIATE,       false },
    { "int64(",    MACHINE_OPERAND_IMMEDIATE,       false },
    { "i64(",      MACHINE_OPERAND_IMMEDIATE,       false }
};

static bool mo_set(MachineOperand *operand, MachineOperandKind kind,
                   const char *text, size_t length) {
    operand->kind = kind;
    operand->index = 0;
    operand->text = mo_copy_n(text, length);
    return operand->text != NULL;
}

/* Returns false with `*unknown` set when the text is not an operand, and
 * false with it clear when memory ran out. */
static bool mo_parse_one(TargetKind target, MachineOpcode opcode,
                         size_t position, bool is_last,
                         const char *text, size_t length,
                         MachineOperand *operand, bool *unknown) {
    size_t i;

    *unknown = false;
    if (length == 0) {
        *unknown = true;
        return false;
    }
    if (mo_opcode_is_call(opcode) && position == 0) {
        return mo_set(operand, MACHINE_OPERAND_CALL_TARGET, text, length);
    }
    if (mo_opcode_is_branch(opcode) && is_last) {
        return mo_set(operand, MACHINE_OPERAND_BLOCK, text, length);
    }
    if (opcode == MACHINE_OP_CSET && position == 1) {
        return mo_set(operand, MACHINE_OPERAND_CONDITION, text, length);
    }
    if (isdigit((unsigned char)text[0]) ||
        (text[0] == '-' && length > 1 && isdigit((unsigned char)text[1]))) {
        return mo_set(operand, MACHINE_OPERAND_IMMEDIATE, text, length);
    }
    if (length == 4 && strncmp(text, "null", 4) == 0) {
        return mo_set(operand, MACHINE_OPERAND_IMMEDIATE, "0", 1);
    }
    if (length == 10 && strncmp(text, "bool(true)", 10) == 0) {
        return mo_set(operand, MACHINE_OPERAND_IMMEDIATE, "1", 1);
    }
    if (length == 11 && strncmp(text, "bool(false)", 11) == 0) {
        return mo_set(operand, MACHINE_OPERAND_IMMEDIATE, "0", 1);
    }
    if (text[length - 1] == ')') {
        for (i = 0; i < sizeof(MO_FORMS) / sizeof(MO_FORMS[0]); i++) {
            size_t prefix_length = strlen(MO_FORMS[i].prefix);

            if (length <= prefix_length ||
                strncmp(text, MO_FORMS[i].prefix, prefix_length) != 0) {
                continue;
            }
            if (!mo_set(operand, MO_FORMS[i].kind,
                        text + prefix_length, length - prefix_length - 1)) {
                return false;
            }
            if (MO_FORMS[i].indexed) {
                char *end = NULL;

                operand->index = (size_t)strtoull(operand->text, &end, 10);
                if (!end || *end != '\0' || end == operand->text) {
                    free(operand->text);
                    operand->text = NULL;
                    *unknown = true;
                    return false;
                }
            }
            return true;
        }
    }
    {
        char *name = mo_copy_n(text, length);
        bool is_register;

        if (!name) {
            return false;
        }
        is_register = machine_register_is_valid(target, name);
        if (!is_register) {
            free(name);
            *unknown = true;
            return false;
        }
        operand->kind = MACHINE_OPERAND_REGISTER;
        operand->index = 0;
        operand->text = name;
        return true;
    }
}

void machine_operands_free(MachineOperand *operands, size_t count) {
    size_t i;

    for (i = 0; i < count; i++) {
        free(operands[i].text);
    }
    free(operands);
}

bool machine_parse_operands(TargetKind target, MachineOpcode opcode,
                            const char *operand_text,
                            MachineOperand **operands_out, size_t *count_out,
                            char *problem, size_t problem_size) {
    MachineOperand *operands = NULL;
    size_t count = 0;
    size_t capacity = 0;
    const char *cursor = operand_text ? operand_text : "";

    *operands_out = NULL;
    *count_out = 0;
    if (problem_size > 0) {
        problem[0] = '\0';
    }
    while (*cursor == ' ') {
        cursor++;
    }
    while (*cursor) {
        const char *end = mo_operand_end(cursor);
        const char *trimmed_end = end;
        bool unknown = false;

        while (trimmed_end > cursor && trimmed_end[-1] == ' ') {
            trimmed_end--;
        }
        if (!calynda_reserve_items((void **)&operands, &capacity, count + 1,
                                   sizeof(*operands))) {
            machine_operands_free(operands, count);
            snprintf(problem, problem_size, "out of memory");
            return false;
        }
        if (!mo_parse_one(target, opcode, count, *end == '\0',
                          cursor, (size_t)(trimmed_end - cursor),
                          &operands[count], &unknown)) {
            if (unknown) {
                snprintf(problem, problem_size, "'%.*s' is not an operand",
                         (int)(trimmed_end - cursor), cursor);
            } else {
                snprintf(problem, problem_size, "out of memory");
            }
            machine_operands_free(operands, count);
            return false;
        }
        count++;
        cursor = end;
        if (*cursor == ',') {
            cursor++;
            while (*cursor == ' ') {
                cursor++;
            }
            if (*cursor == '\0') {
                snprintf(problem, problem_size, "an operand is missing after ','");
                machine_operands_free(operands, count);
                return false;
            }
        }
    }
    *operands_out = operands;
    *count_out = count;
    return true;
}

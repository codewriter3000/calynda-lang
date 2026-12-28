#include "asm_emit_internal.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

char *ae_copy_text(const char *text) {
    return ae_copy_text_n(text ? text : "", text ? strlen(text) : 0);
}

char *ae_copy_text_n(const char *text, size_t length) {
    char *copy = malloc(length + 1);

    if (!copy) {
        return NULL;
    }
    if (length > 0) {
        memcpy(copy, text, length);
    }
    copy[length] = '\0';
    return copy;
}

char *ae_copy_format(const char *format, ...) {
    va_list args;
    va_list args_copy;
    int needed;
    char *buffer;

    va_start(args, format);
    va_copy(args_copy, args);
    needed = vsnprintf(NULL, 0, format, args_copy);
    va_end(args_copy);
    if (needed < 0) {
        va_end(args);
        return NULL;
    }
    buffer = malloc((size_t)needed + 1);
    if (!buffer) {
        va_end(args);
        return NULL;
    }
    vsnprintf(buffer, (size_t)needed + 1, format, args);
    va_end(args);
    return buffer;
}

char *ae_sanitize_symbol(const char *name) {
    size_t i;
    size_t length;
    char *sanitized;

    if (!name) {
        return NULL;
    }
    length = strlen(name);
    sanitized = malloc(length + 1);
    if (!sanitized) {
        return NULL;
    }
    for (i = 0; i < length; i++) {
        sanitized[i] = (char)(isalnum((unsigned char)name[i]) ? name[i] : '_');
    }
    sanitized[length] = '\0';
    return sanitized;
}

bool ae_starts_with(const char *text, const char *prefix) {
    return text && prefix && strncmp(text, prefix, strlen(prefix)) == 0;
}

bool ae_decode_quoted_text(const char *quoted, char **decoded, size_t *decoded_length) {
    char *buffer;
    size_t i;
    size_t length = 0;

    if (!quoted || !decoded || !decoded_length) {
        return false;
    }
    if (quoted[0] != '"' || strlen(quoted) < 2 || quoted[strlen(quoted) - 1] != '"') {
        return false;
    }

    buffer = malloc(strlen(quoted));
    if (!buffer) {
        return false;
    }
    for (i = 1; i + 1 < strlen(quoted); i++) {
        if (quoted[i] == '\\' && i + 2 < strlen(quoted)) {
            i++;
            switch (quoted[i]) {
            case 'n':
                buffer[length++] = '\n';
                break;
            case 'r':
                buffer[length++] = '\r';
                break;
            case 't':
                buffer[length++] = '\t';
                break;
            case '\\':
                buffer[length++] = '\\';
                break;
            case '"':
                buffer[length++] = '"';
                break;
            case '0':
                buffer[length++] = '\0';
                break;
            default:
                buffer[length++] = quoted[i];
                break;
            }
        } else {
            buffer[length++] = quoted[i];
        }
    }
    buffer[length] = '\0';
    *decoded = buffer;
    *decoded_length = length;
    return true;
}

static char g_ae_last_error[256];

void ae_clear_error(void) {
    g_ae_last_error[0] = '\0';
}

void ae_set_error(const char *format, ...) {
    va_list args;

    if (g_ae_last_error[0] != '\0') {
        return;
    }
    va_start(args, format);
    vsnprintf(g_ae_last_error, sizeof(g_ae_last_error), format, args);
    va_end(args);
}

const char *asm_emit_last_error(void) {
    return g_ae_last_error[0] != '\0' ? g_ae_last_error : NULL;
}

/*
 * Decodes an `extend_<s|u><bits>` pseudo-instruction mnemonic: wrap the
 * register to `bits` bits and sign- or zero-extend it back to 64.
 */
bool ae_parse_extend_mnemonic(const char *mnemonic, bool *is_signed, int *bits) {
    const char *kind;

    if (!mnemonic || strncmp(mnemonic, "extend_", 7) != 0) {
        return false;
    }
    kind = mnemonic + 7;
    if (kind[0] != 's' && kind[0] != 'u') {
        return false;
    }
    if (strcmp(kind + 1, "8") == 0) {
        *bits = 8;
    } else if (strcmp(kind + 1, "16") == 0) {
        *bits = 16;
    } else if (strcmp(kind + 1, "32") == 0) {
        *bits = 32;
    } else {
        return false;
    }
    *is_signed = kind[0] == 's';
    return true;
}

/*
 * The 8-, 16- or 32-bit name of an x86-64 general-purpose register
 * ("rax" -> "eax", "r10" -> "r10d"). Returns false for anything else.
 */
bool ae_x86_subregister(const char *reg64, int bits, char *buffer, size_t buffer_size) {
    static const struct {
        const char *full;
        const char *dword;
        const char *word;
        const char *byte;
    } legacy[] = {
        { "rax", "eax", "ax", "al" },   { "rbx", "ebx", "bx", "bl" },
        { "rcx", "ecx", "cx", "cl" },   { "rdx", "edx", "dx", "dl" },
        { "rsi", "esi", "si", "sil" },  { "rdi", "edi", "di", "dil" },
        { "rbp", "ebp", "bp", "bpl" },  { "rsp", "esp", "sp", "spl" }
    };
    size_t i;

    if (!reg64 || !buffer || (bits != 8 && bits != 16 && bits != 32)) {
        return false;
    }
    for (i = 0; i < sizeof(legacy) / sizeof(legacy[0]); i++) {
        if (strcmp(reg64, legacy[i].full) == 0) {
            const char *name = bits == 32 ? legacy[i].dword
                             : bits == 16 ? legacy[i].word
                             : legacy[i].byte;

            return snprintf(buffer, buffer_size, "%s", name) < (int)buffer_size;
        }
    }
    if (reg64[0] == 'r' && reg64[1] >= '0' && reg64[1] <= '9' &&
        (reg64[2] == '\0' || (reg64[2] >= '0' && reg64[2] <= '9' && reg64[3] == '\0'))) {
        return snprintf(buffer, buffer_size, "%s%s", reg64,
                        bits == 32 ? "d" : bits == 16 ? "w" : "b") < (int)buffer_size;
    }
    return false;
}

bool ae_parse_float_instruction(const char *instruction_text,
                                AeFloatOp *op,
                                int *register_index,
                                const char **operand_text) {
    static const struct {
        const char *name;
        AeFloatOp   op;
        int         register_index;
        bool        has_operand;
    } table[] = {
        { "fp.load0",   AE_FP_LOAD,    0, true  }, { "fp.load1",   AE_FP_LOAD,    1, true },
        { "fp.conv0_s", AE_FP_CONV_S,  0, true  }, { "fp.conv1_s", AE_FP_CONV_S,  1, true },
        { "fp.conv0_u", AE_FP_CONV_U,  0, true  }, { "fp.conv1_u", AE_FP_CONV_U,  1, true },
        { "fp.add",     AE_FP_ADD,     0, false }, { "fp.sub",     AE_FP_SUB,     0, false },
        { "fp.mul",     AE_FP_MUL,     0, false }, { "fp.div",     AE_FP_DIV,     0, false },
        { "fp.neg",     AE_FP_NEG,     0, false }, { "fp.round32", AE_FP_ROUND32, 0, false },
        { "fp.store",   AE_FP_STORE,   0, true  },
        { "fp.eq",      AE_FP_EQ,      0, true  }, { "fp.ne",      AE_FP_NE,      0, true },
        { "fp.lt",      AE_FP_LT,      0, true  }, { "fp.le",      AE_FP_LE,      0, true },
        { "fp.gt",      AE_FP_GT,      0, true  }, { "fp.ge",      AE_FP_GE,      0, true },
        { "fp.toint_s", AE_FP_TOINT_S, 0, true  }, { "fp.toint_u", AE_FP_TOINT_U, 0, true }
    };
    size_t name_length;
    size_t i;

    if (!instruction_text || !ae_starts_with(instruction_text, "fp.")) {
        return false;
    }
    name_length = strcspn(instruction_text, " ");
    for (i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
        if (strlen(table[i].name) == name_length &&
            strncmp(table[i].name, instruction_text, name_length) == 0) {
            const char *rest = instruction_text + name_length;

            while (*rest == ' ') {
                rest++;
            }
            if (table[i].has_operand != (*rest != '\0')) {
                break;
            }
            *op = table[i].op;
            *register_index = table[i].register_index;
            *operand_text = table[i].has_operand ? rest : NULL;
            return true;
        }
    }
    ae_set_error("malformed floating-point instruction '%s'", instruction_text);
    return false;
}

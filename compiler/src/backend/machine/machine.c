#include "machine_internal.h"

#include <stdlib.h>
#include <string.h>

void machine_program_init(MachineProgram *program) {
    if (!program) {
        return;
    }

    memset(program, 0, sizeof(*program));
    program->target = CODEGEN_TARGET_X86_64_SYSV_ELF;
    program->target_desc = target_get_default();
}

void machine_program_free(MachineProgram *program) {
    size_t i;

    if (!program) {
        return;
    }

    for (i = 0; i < program->unit_count; i++) {
        mc_unit_free(&program->units[i]);
    }
    for (i = 0; i < program->static_array_object_count; i++) {
        free(program->static_array_objects[i].elements);
    }
    for (i = 0; i < program->static_array_binding_count; i++) {
        free(program->static_array_bindings[i].global_name);
    }
    for (i = 0; i < program->thread_local_count; i++) {
        free(program->thread_locals[i].global_name);
    }
    free(program->thread_locals);
    free(program->units);
    free(program->static_array_objects);
    free(program->static_array_bindings);
    memset(program, 0, sizeof(*program));
}

bool machine_program_has_boot(const MachineProgram *program) {
    size_t i;

    if (!program) {
        return false;
    }

    for (i = 0; i < program->unit_count; i++) {
        if (program->units[i].kind == LIR_UNIT_START &&
            program->units[i].is_boot) {
            return true;
        }
    }
    return false;
}

const MachineBuildError *machine_get_error(const MachineProgram *program) {
    if (!program || !program->has_error) {
        return NULL;
    }

    return &program->error;
}

bool machine_format_error(const MachineBuildError *error,
                          char *buffer,
                          size_t buffer_size) {
    int written;

    if (!error || !buffer || buffer_size == 0) {
        return false;
    }

    if (mc_source_span_is_valid(error->primary_span)) {
        if (error->has_related_span && mc_source_span_is_valid(error->related_span)) {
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

/* ---- thread_local bindings ---------------------------------------------- */

typedef struct {
    bool      is_float;
    double    float_value;
    long long integer_value;
} McConstant;

/* Evaluates the constant a thread_local binding is initialised with. The
 * type checker has already limited it to a literal, possibly negated. */
static bool mc_evaluate_constant(const HirExpression *expression, McConstant *constant) {
    unsigned long long unsigned_value = 0;
    unsigned long code_point = 0;

    if (!expression) {
        return false;
    }
    switch (expression->kind) {
    case HIR_EXPR_LITERAL:
        switch (expression->as.literal.kind) {
        case AST_LITERAL_INTEGER:
            if (!ast_parse_integer_literal(expression->as.literal.as.text, &unsigned_value)) {
                return false;
            }
            constant->is_float = false;
            constant->integer_value = (long long)unsigned_value;
            return true;
        case AST_LITERAL_FLOAT: {
            char digits[128];
            size_t length = 0;
            const char *source = expression->as.literal.as.text;

            for (; source && *source && length + 1 < sizeof(digits); source++) {
                if (*source != '_') {
                    digits[length++] = *source;
                }
            }
            digits[length] = '\0';
            constant->is_float = true;
            constant->float_value = strtod(digits, NULL);
            return true;
        }
        case AST_LITERAL_BOOL:
            constant->is_float = false;
            constant->integer_value = expression->as.literal.as.bool_value ? 1 : 0;
            return true;
        case AST_LITERAL_CHAR:
            if (!mc_decode_char_literal(expression->as.literal.as.text, &code_point)) {
                return false;
            }
            constant->is_float = false;
            constant->integer_value = (long long)code_point;
            return true;
        default:
            return false;
        }
    case HIR_EXPR_UNARY:
        if (!mc_evaluate_constant(expression->as.unary.operand, constant)) {
            return false;
        }
        if (expression->as.unary.operator == AST_UNARY_OP_NEGATE) {
            if (constant->is_float) {
                constant->float_value = -constant->float_value;
            } else {
                constant->integer_value =
                    (long long)(0ULL - (unsigned long long)constant->integer_value);
            }
            return true;
        }
        return expression->as.unary.operator == AST_UNARY_OP_PLUS;
    case HIR_EXPR_CAST:
        return mc_evaluate_constant(expression->as.cast.expression, constant);
    default:
        return false;
    }
}

/* The word a constant occupies when held as a value of `type`. */
static long long mc_constant_bits(McConstant constant, CheckedType type) {
    long long bits = 0;

    if (type.kind == CHECKED_TYPE_VALUE && ast_primitive_is_float(type.primitive)) {
        double value = constant.is_float ? constant.float_value
                                         : (double)constant.integer_value;

        if (type.primitive == AST_PRIMITIVE_FLOAT32) {
            value = (double)(float)value;
        }
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }
    bits = constant.is_float ? (long long)constant.float_value : constant.integer_value;
    if (type.kind == CHECKED_TYPE_VALUE) {
        int width = ast_primitive_value_bits(type.primitive);

        if (type.primitive == AST_PRIMITIVE_BOOL) {
            return bits != 0;
        }
        if (width > 0 && width < 64) {
            unsigned long long mask = (1ULL << width) - 1ULL;
            unsigned long long low = (unsigned long long)bits & mask;

            if (ast_primitive_kind(type.primitive) == AST_PRIMITIVE_KIND_SIGNED &&
                (low >> (width - 1)) != 0) {
                low |= ~mask;
            }
            bits = (long long)low;
        }
    }
    return bits;
}

static bool mc_collect_thread_locals(MachineBuildContext *context) {
    const HirProgram *hir_program = context->hir_program;
    size_t count = 0;
    size_t i;

    if (!hir_program) {
        return true;
    }
    for (i = 0; i < hir_program->top_level_count; i++) {
        const HirTopLevelDecl *decl = hir_program->top_level_decls[i];

        if (decl->kind == HIR_TOP_LEVEL_BINDING && decl->as.binding.symbol &&
            decl->as.binding.symbol->is_thread_local) {
            count++;
        }
    }
    if (count == 0) {
        return true;
    }
    context->program->thread_locals = calloc(count, sizeof(*context->program->thread_locals));
    if (!context->program->thread_locals) {
        mc_set_error(context, (AstSourceSpan){0}, NULL,
                     "Out of memory while recording thread_local bindings.");
        return false;
    }
    for (i = 0; i < hir_program->top_level_count; i++) {
        const HirTopLevelDecl *decl = hir_program->top_level_decls[i];
        const Symbol *symbol;
        MachineThreadLocal *entry;
        McConstant constant;

        if (decl->kind != HIR_TOP_LEVEL_BINDING || !decl->as.binding.symbol ||
            !decl->as.binding.symbol->is_thread_local) {
            continue;
        }
        symbol = decl->as.binding.symbol;
        memset(&constant, 0, sizeof(constant));
        if (!mc_evaluate_constant(decl->as.binding.initializer, &constant)) {
            mc_set_error(context, decl->as.binding.source_span, NULL,
                         "thread_local binding '%s' must be initialised with a constant.",
                         decl->as.binding.name);
            return false;
        }
        entry = &context->program->thread_locals[context->program->thread_local_count];
        entry->global_name = ast_copy_text(symbol->qualified_name ? symbol->qualified_name
                                                                  : decl->as.binding.name);
        entry->initial_bits = mc_constant_bits(constant, decl->as.binding.type);
        if (!entry->global_name) {
            mc_set_error(context, (AstSourceSpan){0}, NULL,
                         "Out of memory while recording thread_local bindings.");
            return false;
        }
        context->program->thread_local_count++;
    }
    return true;
}

bool machine_build_program(MachineProgram *program,
                           const LirProgram *lir_program,
                           const CodegenProgram *codegen_program,
                           const HirProgram *hir_program) {
    MachineBuildContext context;
    const LirBuildError *lir_error;
    const CodegenBuildError *codegen_error;
    size_t i;

    if (!program || !lir_program || !codegen_program) {
        return false;
    }

    machine_program_free(program);
    machine_program_init(program);

    memset(&context, 0, sizeof(context));
    context.program = program;
    context.lir_program = lir_program;
    context.codegen_program = codegen_program;
    context.hir_program = hir_program;
    if (!mc_collect_thread_locals(&context)) {
        return false;
    }

    lir_error = lir_get_error(lir_program);
    if (lir_error != NULL) {
        mc_set_error(&context,
                     lir_error->primary_span,
                     lir_error->has_related_span
                         ? &lir_error->related_span
                         : NULL,
                     "%s",
                     lir_error->message);
        return false;
    }
    codegen_error = codegen_get_error(codegen_program);
    if (codegen_error != NULL) {
        mc_set_error(&context,
                     codegen_error->primary_span,
                     codegen_error->has_related_span
                         ? &codegen_error->related_span
                         : NULL,
                     "%s",
                     codegen_error->message);
        return false;
    }
    if (codegen_program->target != CODEGEN_TARGET_X86_64_SYSV_ELF &&
        codegen_program->target != TARGET_KIND_AARCH64_AAPCS_ELF &&
        codegen_program->target != TARGET_KIND_RISCV64_LP64D_ELF) {
        mc_set_error(&context,
                     (AstSourceSpan){0},
                     NULL,
                     "Unsupported machine emission target %d.",
                     codegen_program->target);
        return false;
    }
    if (lir_program->unit_count != codegen_program->unit_count) {
        mc_set_error(&context,
                     (AstSourceSpan){0},
                     NULL,
                     "Machine emission requires matching LIR/codegen unit counts.");
        return false;
    }

    if (!mc_collect_static_arrays(&context)) {
        return false;
    }

    program->target = codegen_program->target;
    program->target_desc = codegen_program->target_desc;
    program->unit_count = lir_program->unit_count;
    if (program->unit_count > 0) {
        program->units = calloc(program->unit_count, sizeof(*program->units));
        if (!program->units) {
            mc_set_error(&context,
                         (AstSourceSpan){0},
                         NULL,
                         "Out of memory while allocating machine units.");
            return false;
        }
    }

    for (i = 0; i < program->unit_count; i++) {
        if (!mc_build_unit(&context,
                           &lir_program->units[i],
                           &codegen_program->units[i],
                           &program->units[i])) {
            return false;
        }
    }

    return true;
}

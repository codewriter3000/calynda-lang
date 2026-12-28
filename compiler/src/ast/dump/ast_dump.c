#include "ast_dump_internal.h"

#include <stdio.h>

bool ast_dump_builder_start_line(AstDumpBuilder *builder, int indent) {
    return calynda_text_indent(builder, indent);
}

bool ast_dump_builder_finish_line(AstDumpBuilder *builder) {
    return calynda_text_append_char(builder, '\n');
}

bool ast_dump_builder_append_quoted(AstDumpBuilder *builder, const char *text) {
    const unsigned char *current = (const unsigned char *)text;

    if (!calynda_text_append_char(builder, '"')) {
        return false;
    }

    while (current && *current != '\0') {
        switch (*current) {
        case '\\':
            if (!calynda_text_append(builder, "\\\\")) {
                return false;
            }
            break;
        case '"':
            if (!calynda_text_append(builder, "\\\"")) {
                return false;
            }
            break;
        case '\n':
            if (!calynda_text_append(builder, "\\n")) {
                return false;
            }
            break;
        case '\r':
            if (!calynda_text_append(builder, "\\r")) {
                return false;
            }
            break;
        case '\t':
            if (!calynda_text_append(builder, "\\t")) {
                return false;
            }
            break;
        default:
            if (isprint(*current)) {
                if (!calynda_text_append_char(builder, (char)*current)) {
                    return false;
                }
            } else if (!calynda_text_appendf(builder, "\\x%02X", *current)) {
                return false;
            }
            break;
        }

        current++;
    }

    return calynda_text_append_char(builder, '"');
}

bool ast_dump_program(FILE *out, const AstProgram *program) {
    char *dump;
    int status;

    if (!out) {
        return false;
    }

    dump = ast_dump_program_to_string(program);
    if (!dump) {
        return false;
    }

    status = fputs(dump, out);
    free(dump);
    return status >= 0;
}

bool ast_dump_expression(FILE *out, const AstExpression *expression) {
    char *dump;
    int status;

    if (!out) {
        return false;
    }

    dump = ast_dump_expression_to_string(expression);
    if (!dump) {
        return false;
    }

    status = fputs(dump, out);
    free(dump);
    return status >= 0;
}

char *ast_dump_program_to_string(const AstProgram *program) {
    AstDumpBuilder builder;

    memset(&builder, 0, sizeof(builder));
    if (!calynda_text_reserve(&builder, 1)) {
        return NULL;
    }
    builder.data[0] = '\0';

    if (!ast_dump_program_node(&builder, program, 0)) {
        free(builder.data);
        return NULL;
    }

    return builder.data;
}

char *ast_dump_expression_to_string(const AstExpression *expression) {
    AstDumpBuilder builder;

    memset(&builder, 0, sizeof(builder));
    if (!calynda_text_reserve(&builder, 1)) {
        return NULL;
    }
    builder.data[0] = '\0';

    if (!ast_dump_expression_node(&builder, expression, 0)) {
        free(builder.data);
        return NULL;
    }

    return builder.data;
}

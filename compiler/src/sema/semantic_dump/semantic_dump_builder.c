#include "semantic_dump_internal.h"

bool sd_builder_start_line(SemanticDumpBuilder *builder, int indent) {
    return calynda_text_indent(builder, indent);
}

bool sd_builder_finish_line(SemanticDumpBuilder *builder) {
    return calynda_text_append_char(builder, '\n');
}

const char *sd_primitive_type_name(AstPrimitiveType primitive) {
    return ast_primitive_type_name(primitive);
}

const char *sd_scope_kind_label(ScopeKind kind) {
    switch (kind) {
    case SCOPE_KIND_PROGRAM:
        return "program";
    case SCOPE_KIND_START:
        return "start";
    case SCOPE_KIND_LAMBDA:
        return "lambda";
    case SCOPE_KIND_BLOCK:
        return "block";
    case SCOPE_KIND_UNION:
        return "union";
    }

    return "unknown";
}

bool sd_source_span_is_valid(AstSourceSpan span) {
    return span.start_line > 0 && span.start_column > 0;
}

bool sd_builder_append_span(SemanticDumpBuilder *builder, AstSourceSpan span) {
    if (!sd_source_span_is_valid(span)) {
        return calynda_text_append(builder, "?");
    }

    return calynda_text_appendf(builder, "%d:%d", span.start_line, span.start_column);
}

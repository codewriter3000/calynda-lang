#include "tokenizer_internal.h"

/* ------------------------------------------------------------------ */
/*  Keyword table                                                     */
/* ------------------------------------------------------------------ */

typedef struct {
    const char *text;
    TokenType   type;
} Keyword;

static const Keyword keywords[] = {
    /* Reserved words come from surface/keywords.def. */
#define CALYNDA_KEYWORD(spelling, id, category, summary) {spelling, TOK_##id},
#include "../surface/keywords.def"
#undef CALYNDA_KEYWORD
    /* Reserved only where they are called; see tokenizer_scan_identifier. */
#define CALYNDA_MEMORY_OP(name, id, arity, summary) {name, TOK_##id},
#include "../surface/builtins.def"
#undef CALYNDA_MEMORY_OP
    /* Type names and their alias spellings come from surface/types.def. */
#define CALYNDA_PRIMITIVE(id, spelling, kind, value_bits, memory_bytes) {spelling, TOK_##id},
#define CALYNDA_TYPE_ALIAS(spelling, token_id, primitive_id) {spelling, TOK_##token_id},
#include "../surface/types.def"
#undef CALYNDA_PRIMITIVE
#undef CALYNDA_TYPE_ALIAS
    {NULL, TOK_EOF}
};

static TokenType check_keyword(const char *start, size_t len) {
    for (int i = 0; keywords[i].text != NULL; i++) {
        if (strlen(keywords[i].text) == len &&
            memcmp(keywords[i].text, start, len) == 0) {
            return keywords[i].type;
        }
    }
    return TOK_IDENTIFIER;
}

static bool is_memory_op_token(TokenType type) {
    switch (type) {
#define CALYNDA_MEMORY_OP(name, id, arity, summary) case TOK_##id:
#include "../surface/builtins.def"
#undef CALYNDA_MEMORY_OP
        return true;
    default:
        return false;
    }
}

/* ------------------------------------------------------------------ */
/*  Identifier / keyword                                              */
/* ------------------------------------------------------------------ */

Token tokenizer_scan_identifier(Tokenizer *t, const char *start,
                                int line, int col) {
    while (!is_at_end(t) && (isalnum((unsigned char)peek(t)) || peek(t) == '_'))
        advance_char(t);
    size_t len = (size_t)(t->current - start);
    /* A standalone '_' is the discard token, not an identifier. */
    if (len == 1 && start[0] == '_')
        return make_token(t, TOK_UNDERSCORE, start, line, col);
    TokenType type = check_keyword(start, len);
    /* A memory operation's name is only special when it is called, so that
     * `offset`, `store` or `free` can still name variables and members. */
    if (is_memory_op_token(type)) {
        const char *next = t->current;

        while (*next == ' ' || *next == '\t') {
            next++;
        }
        if (*next != '(') {
            type = TOK_IDENTIFIER;
        }
    }
    return make_token(t, type, start, line, col);
}

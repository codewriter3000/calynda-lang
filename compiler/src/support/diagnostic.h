#ifndef CALYNDA_DIAGNOSTIC_H
#define CALYNDA_DIAGNOSTIC_H

/*
 * What a compiler stage reports when it rejects a program: a message, where
 * it applies, and optionally a second place worth pointing at (an earlier
 * declaration, the other operand). Every stage after the parser uses this
 * one type under its own name (TypeCheckError, MirBuildError, ...).
 */

#include <stdbool.h>

#include "ast_types.h"

typedef struct {
    AstSourceSpan primary_span;
    AstSourceSpan related_span;
    bool          has_related_span;
    char          message[256];
} CalyndaDiagnostic;

#endif /* CALYNDA_DIAGNOSTIC_H */

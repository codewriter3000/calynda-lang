#ifndef CALYNDA_SURFACE_BUILTINS_H
#define CALYNDA_SURFACE_BUILTINS_H

/* Lookup over builtins.def. Shared by every compiler stage. */

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

typedef enum {
    CALYNDA_BUILTIN_QUERY = 0,
    CALYNDA_BUILTIN_LIST,
    CALYNDA_BUILTIN_SYSTEM
} CalyndaBuiltinKind;

typedef struct {
    const char        *name;
    CalyndaBuiltinKind kind;
    size_t             arity;
    const char        *helper;  /* runtime symbol, or "" if it varies */
    const char        *summary;
} CalyndaBuiltinFunction;

typedef struct {
    const char *name;
    const char *summary;
} CalyndaBuiltinType;

static const CalyndaBuiltinFunction CALYNDA_BUILTIN_FUNCTIONS[] = {
#define CALYNDA_BUILTIN_FUNCTION(name, kind, arity, helper, summary) \
    { name, CALYNDA_BUILTIN_##kind, arity, helper, summary },
#include "builtins.def"
#undef CALYNDA_BUILTIN_FUNCTION
};

static const CalyndaBuiltinType CALYNDA_BUILTIN_TYPES[] = {
#define CALYNDA_BUILTIN_TYPE(name, summary) { name, summary },
#include "builtins.def"
#undef CALYNDA_BUILTIN_TYPE
};

typedef struct {
    const char *module;
    const char *name;
    const char *summary;
} CalyndaModuleMember;

static const CalyndaModuleMember CALYNDA_MODULE_MEMBERS[] = {
#define CALYNDA_MODULE_MEMBER(module, name, summary) { module, name, summary },
#include "builtins.def"
#undef CALYNDA_MODULE_MEMBER
};

#define CALYNDA_MODULE_MEMBER_COUNT \
    (sizeof(CALYNDA_MODULE_MEMBERS) / sizeof(CALYNDA_MODULE_MEMBERS[0]))

#define CALYNDA_BUILTIN_FUNCTION_COUNT \
    (sizeof(CALYNDA_BUILTIN_FUNCTIONS) / sizeof(CALYNDA_BUILTIN_FUNCTIONS[0]))
#define CALYNDA_BUILTIN_TYPE_COUNT \
    (sizeof(CALYNDA_BUILTIN_TYPES) / sizeof(CALYNDA_BUILTIN_TYPES[0]))

/* The builtin function called `name`, or NULL. */
static inline const CalyndaBuiltinFunction *calynda_builtin_function(const char *name) {
    size_t i;

    if (!name) {
        return NULL;
    }
    for (i = 0; i < CALYNDA_BUILTIN_FUNCTION_COUNT; i++) {
        if (strcmp(CALYNDA_BUILTIN_FUNCTIONS[i].name, name) == 0) {
            return &CALYNDA_BUILTIN_FUNCTIONS[i];
        }
    }
    return NULL;
}

static inline bool calynda_builtin_is_type(const char *name) {
    size_t i;

    if (!name) {
        return false;
    }
    for (i = 0; i < CALYNDA_BUILTIN_TYPE_COUNT; i++) {
        if (strcmp(CALYNDA_BUILTIN_TYPES[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

/* True if the compiler's own `module` has a member called `name`. */
static inline bool calynda_builtin_module_has_member(const char *module, const char *name) {
    size_t i;

    if (!module || !name) {
        return false;
    }
    for (i = 0; i < CALYNDA_MODULE_MEMBER_COUNT; i++) {
        if (strcmp(CALYNDA_MODULE_MEMBERS[i].module, module) == 0 &&
            strcmp(CALYNDA_MODULE_MEMBERS[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

/* True for a type name that stands for a family of types, such as num. */
static inline bool calynda_builtin_is_constraint_type(const char *name) {
#define CALYNDA_CONSTRAINT_TYPE(constraint, summary) \
    if (name && strcmp(name, constraint) == 0) { \
        return true; \
    }
#include "builtins.def"
#undef CALYNDA_CONSTRAINT_TYPE
    return false;
}

#endif /* CALYNDA_SURFACE_BUILTINS_H */

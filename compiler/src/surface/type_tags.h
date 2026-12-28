#ifndef CALYNDA_SURFACE_TYPE_TAGS_H
#define CALYNDA_SURFACE_TYPE_TAGS_H

/*
 * Runtime type tags, generated from types.def. Shared by the compiler and
 * the runtime, so the two cannot disagree about a tag's number or name.
 */

#include <stdbool.h>
#include <string.h>

typedef enum {
#define CALYNDA_TYPE_TAG(id, number, name, is_scalar) CALYNDA_RT_TYPE_##id = number,
#include "types.def"
#undef CALYNDA_TYPE_TAG
} CalyndaRtTypeTag;

static inline const char *calynda_type_tag_name(CalyndaRtTypeTag tag) {
    switch (tag) {
#define CALYNDA_TYPE_TAG(id, number, name, is_scalar) case CALYNDA_RT_TYPE_##id: return name;
#include "types.def"
#undef CALYNDA_TYPE_TAG
    }
    return "raw_word";
}

/* Looks a tag up by its name in types.def. Returns false if there is none. */
static inline bool calynda_type_tag_from_name(const char *name, CalyndaRtTypeTag *tag_out) {
    if (!name || !tag_out) {
        return false;
    }
#define CALYNDA_TYPE_TAG(id, number, tag_name, is_scalar) \
    if (strcmp(name, tag_name) == 0) {                    \
        *tag_out = CALYNDA_RT_TYPE_##id;                  \
        return true;                                      \
    }
#include "types.def"
#undef CALYNDA_TYPE_TAG
    return false;
}

/* True for types whose words are plain numbers, never object pointers. */
static inline bool calynda_type_tag_is_scalar(CalyndaRtTypeTag tag) {
    switch (tag) {
#define CALYNDA_TYPE_TAG(id, number, name, is_scalar) case CALYNDA_RT_TYPE_##id: return is_scalar;
#include "types.def"
#undef CALYNDA_TYPE_TAG
    }
    return false;
}

#endif /* CALYNDA_SURFACE_TYPE_TAGS_H */

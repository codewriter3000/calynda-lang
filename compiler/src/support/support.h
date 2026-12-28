#ifndef CALYNDA_SUPPORT_H
#define CALYNDA_SUPPORT_H

/*
 * Small utilities every compiler stage needs. One copy of each: a growable
 * array, growable text, and a whole-file reader. The runtime does not use
 * these (it is a separate library linked into compiled programs).
 */

#include <stdbool.h>
#include <stddef.h>

/*
 * Makes room for at least `needed` items of `item_size` bytes in the array
 * `*items`, whose current room is `*capacity` items. Capacity doubles, so
 * appending one item at a time is cheap. Returns false if memory runs out
 * or the size overflows; the array is unchanged then.
 */
bool calynda_reserve_items(void **items, size_t *capacity, size_t needed, size_t item_size);

/* Text that grows as it is appended to. Zero-initialise; free `data`. */
typedef struct {
    char  *data;      /* always NUL-terminated once anything is appended */
    size_t length;    /* not counting the terminator */
    size_t capacity;
} CalyndaText;

bool calynda_text_reserve(CalyndaText *text, size_t needed);
bool calynda_text_append_n(CalyndaText *text, const char *piece, size_t length);
bool calynda_text_append(CalyndaText *text, const char *piece);
bool calynda_text_append_char(CalyndaText *text, char value);
bool calynda_text_appendf(CalyndaText *text, const char *format, ...);
/* Two spaces per level. */
bool calynda_text_indent(CalyndaText *text, int levels);

/*
 * Reads a whole file as NUL-terminated text; "-" reads standard input.
 * Returns NULL on failure with `*problem` (if not NULL) set to a short
 * description: the system's message if the file could not be opened.
 * The caller frees the result.
 */
char *calynda_read_file(const char *path, const char **problem);

/* The same, writing "<path>: <problem>" to standard error on failure. */
char *calynda_read_file_or_complain(const char *path);

#endif /* CALYNDA_SUPPORT_H */

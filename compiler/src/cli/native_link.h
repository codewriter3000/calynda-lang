#ifndef CALYNDA_NATIVE_LINK_H
#define CALYNDA_NATIVE_LINK_H

#include <stdbool.h>

/*
 * The one place that turns emitted assembly plus a runtime archive into an
 * executable. Both the `calynda` CLI and the `build_native` tool call this,
 * so they always link the same way.
 */
typedef struct {
    const char *linker_command;       /* e.g. "gcc" or a cross gcc */
    const char *linker_flags;         /* single target flag, or NULL */
    const char *assembly_path;
    const char *runtime_archive_path;
    const char *output_path;
    bool        is_boot;              /* freestanding boot image */
    bool        keep_symbols;         /* do not strip the output */
} CalyndaNativeLinkOptions;

/* Returns the linker's exit status, or -1 if it could not be run. */
int calynda_native_link(const CalyndaNativeLinkOptions *options);

/*
 * A boot (freestanding) program is linked with -nostdlib against the small
 * boot runtime, which implements only part of the language. Reports every
 * symbol the generated assembly needs that the boot runtime does not provide,
 * naming the language feature responsible, so the user does not have to
 * decode a linker error. Returns false if anything is missing.
 */
bool calynda_native_boot_preflight(const char *source_path, const char *assembly);

/* The same check, handing each finding ("error" or "note") to `report`. */
typedef void (*CalyndaBootReportFn)(void *context, const char *kind, const char *message);
bool calynda_native_boot_preflight_report(const char *assembly,
                                          CalyndaBootReportFn report,
                                          void *context);

#endif /* CALYNDA_NATIVE_LINK_H */

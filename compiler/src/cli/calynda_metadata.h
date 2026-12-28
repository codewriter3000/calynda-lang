#ifndef CALYNDA_METADATA_H
#define CALYNDA_METADATA_H

/*
 * The version is written once, in the VERSION file at the top of the
 * repository. The Makefile passes it in as CALYNDA_VERSION_STRING.
 */
#ifndef CALYNDA_VERSION_STRING
#define CALYNDA_VERSION_STRING "0.0.0-unversioned"
#endif

#define CALYNDA_CLI_NAME "calynda"
#define CALYNDA_CLI_VERSION CALYNDA_VERSION_STRING
#define CALYNDA_CLI_VERSION_LINE CALYNDA_CLI_NAME " " CALYNDA_CLI_VERSION

static inline const char *calynda_cli_name(void) {
    return CALYNDA_CLI_NAME;
}

static inline const char *calynda_cli_version(void) {
    return CALYNDA_CLI_VERSION;
}

static inline const char *calynda_cli_version_line(void) {
    return CALYNDA_CLI_VERSION_LINE;
}

#endif

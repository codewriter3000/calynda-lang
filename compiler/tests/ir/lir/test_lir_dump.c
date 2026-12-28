#include "hir.h"
#include "lir.h"
#include "mir.h"
#include "parser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int tests_run = 0;
int tests_passed = 0;
int tests_failed = 0;

#define ASSERT_TRUE(condition, msg) do {                                    \
    tests_run++;                                                            \
    if (condition) {                                                        \
        tests_passed++;                                                     \
    } else {                                                                \
        tests_failed++;                                                     \
        fprintf(stderr, "  FAIL [%s:%d] %s\n",                            \
                __FILE__, __LINE__, (msg));                                 \
    }                                                                       \
} while (0)
#define REQUIRE_TRUE(condition, msg) do {                                   \
    tests_run++;                                                            \
    if (condition) {                                                        \
        tests_passed++;                                                     \
    } else {                                                                \
        tests_failed++;                                                     \
        fprintf(stderr, "  FAIL [%s:%d] %s\n",                            \
                __FILE__, __LINE__, (msg));                                 \
        return;                                                             \
    }                                                                       \
} while (0)
#define ASSERT_EQ_STR(expected, actual, msg) do {                           \
    tests_run++;                                                            \
    if ((actual) != NULL && strcmp((expected), (actual)) == 0) {            \
        tests_passed++;                                                     \
    } else {                                                                \
        tests_failed++;                                                     \
        fprintf(stderr, "  FAIL [%s:%d] %s: expected \"%s\", got \"%s\"\n", \
                __FILE__, __LINE__, (msg), (expected),                      \
                (actual) ? (actual) : "(null)");                           \
    }                                                                       \
} while (0)
#define ASSERT_CONTAINS(needle, haystack, msg) do {                         \
    const char *haystack_ = (haystack);                                     \
    tests_run++;                                                            \
    if (haystack_ != NULL && strstr(haystack_, (needle)) != NULL) {               \
        tests_passed++;                                                     \
    } else {                                                                \
        tests_failed++;                                                     \
        fprintf(stderr, "  FAIL [%s:%d] %s: missing \"%s\" in \"%s\"\n", \
                __FILE__, __LINE__, (msg), (needle),                        \
                haystack_ ? haystack_ : "(null)");                           \
    }                                                                       \
} while (0)
#define RUN_TEST(fn) do {                                                   \
    printf("  %s ...\n", #fn);                                            \
    fn();                                                                   \
} while (0)

void test_lir_dump_lowers_minimal_callable_slice(void);
void test_lir_dump_covers_globals_branches_closures_and_runtime_like_ops(void);
void test_lir_dump_lowers_hetero_array_literal(void);
void test_lir_dump_lowers_union_descriptors(void);
void test_lir_dump_lowers_throw_terminator(void);
void test_lir_dump_lowers_union_tag_and_payload_access(void);
void test_lir_error_api_returns_null_on_success(void);
void test_lir_builder_preserves_upstream_error_spans(void);


int main(void) {
    printf("Running LIR dump tests...\n\n");

    RUN_TEST(test_lir_dump_lowers_minimal_callable_slice);
    RUN_TEST(test_lir_dump_covers_globals_branches_closures_and_runtime_like_ops);
    RUN_TEST(test_lir_dump_lowers_hetero_array_literal);
    RUN_TEST(test_lir_dump_lowers_union_descriptors);
    RUN_TEST(test_lir_dump_lowers_throw_terminator);
    RUN_TEST(test_lir_dump_lowers_union_tag_and_payload_access);
    RUN_TEST(test_lir_error_api_returns_null_on_success);
    RUN_TEST(test_lir_builder_preserves_upstream_error_spans);

    printf("\n========================================\n");
    printf("  Total: %d  |  Passed: %d  |  Failed: %d\n",
           tests_run, tests_passed, tests_failed);
    printf("========================================\n");

    return tests_failed > 0 ? 1 : 0;
}

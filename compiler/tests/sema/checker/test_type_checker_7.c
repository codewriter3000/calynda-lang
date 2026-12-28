#include "parser.h"
#include "symbol_table.h"
#include "type_checker.h"

#include <stdio.h>
#include <string.h>

extern int tests_run;
extern int tests_passed;
extern int tests_failed;

#define ASSERT_EQ_INT(expected, actual, msg) do {                           \
    tests_run++;                                                            \
    if ((expected) == (actual)) {                                           \
        tests_passed++;                                                     \
    } else {                                                                \
        tests_failed++;                                                     \
        fprintf(stderr, "  FAIL [%s:%d] %s: expected %d, got %d\n",      \
                __FILE__, __LINE__, (msg), (int)(expected), (int)(actual)); \
    }                                                                       \
} while (0)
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


/* ------------------------------------------------------------------ */
/* V2: postfix ++/-- numeric validation                                */
/* ------------------------------------------------------------------ */

void test_type_checker_rejects_postfix_increment_on_non_numeric(void) {
    const char *source =
        "string s = () -> \"hi\";\n"
        "start(string[] args) -> {\n"
        "    s++;\n"
        "    return 0;\n"
        "};\n";
    Parser parser;
    AstProgram program;
    SymbolTable symbols;
    TypeChecker checker;
    const TypeCheckError *error;
    char diagnostic_buffer[256];
    char *diagnostic = diagnostic_buffer;

    symbol_table_init(&symbols);
    type_checker_init(&checker);
    parser_init(&parser, source);
    REQUIRE_TRUE(parser_parse_program(&parser, &program), "parse postfix inc non-numeric");
    REQUIRE_TRUE(symbol_table_build(&symbols, &program), "build symbols postfix inc");
    ASSERT_TRUE(!type_checker_check_program(&checker, &program, &symbols),
                "postfix ++ on string fails type checking");

    error = type_checker_get_error(&checker);
    REQUIRE_TRUE(error != NULL, "postfix inc error exists");
    REQUIRE_TRUE(type_checker_format_error(error, diagnostic, sizeof(diagnostic_buffer)),
                 "format postfix inc error");
    ASSERT_CONTAINS("Postfix operator requires a numeric operand",
                    diagnostic,
                    "postfix inc diagnostic mentions numeric operand");

    type_checker_free(&checker);
    symbol_table_free(&symbols);
    ast_program_free(&program);
    parser_free(&parser);
}


/* ------------------------------------------------------------------ */
/* V2: discard _ as assignment target                                  */
/* ------------------------------------------------------------------ */

void test_type_checker_allows_discard_assignment(void) {
    const char *source =
        "int32 compute = () -> 42;\n"
        "start(string[] args) -> {\n"
        "    _ = compute();\n"
        "    return 0;\n"
        "};\n";
    Parser parser;
    AstProgram program;
    SymbolTable symbols;
    TypeChecker checker;

    symbol_table_init(&symbols);
    type_checker_init(&checker);
    parser_init(&parser, source);
    REQUIRE_TRUE(parser_parse_program(&parser, &program), "parse discard assignment");
    REQUIRE_TRUE(symbol_table_build(&symbols, &program), "build symbols discard");
    ASSERT_TRUE(type_checker_check_program(&checker, &program, &symbols),
                "discard assignment passes type checking");

    type_checker_free(&checker);
    symbol_table_free(&symbols);
    ast_program_free(&program);
    parser_free(&parser);
}


/* ------------------------------------------------------------------ */
/* V2: varargs call argument count validation                          */
/* ------------------------------------------------------------------ */

void test_type_checker_allows_varargs_call(void) {
    const char *source =
        "int32 sum = (int32... nums) -> 0;\n"
        "start(string[] args) -> {\n"
        "    sum(1, 2, 3);\n"
        "    return 0;\n"
        "};\n";
    Parser parser;
    AstProgram program;
    SymbolTable symbols;
    TypeChecker checker;

    symbol_table_init(&symbols);
    type_checker_init(&checker);
    parser_init(&parser, source);
    REQUIRE_TRUE(parser_parse_program(&parser, &program), "parse varargs call");
    REQUIRE_TRUE(symbol_table_build(&symbols, &program), "build symbols varargs");
    ASSERT_TRUE(type_checker_check_program(&checker, &program, &symbols),
                "varargs call with multiple args passes type checking");

    type_checker_free(&checker);
    symbol_table_free(&symbols);
    ast_program_free(&program);
    parser_free(&parser);
}


void test_type_checker_rejects_varargs_type_mismatch(void) {
    const char *source =
        "int32 sum = (int32... nums) -> 0;\n"
        "start(string[] args) -> {\n"
        "    sum(1, \"bad\", 3);\n"
        "    return 0;\n"
        "};\n";
    Parser parser;
    AstProgram program;
    SymbolTable symbols;
    TypeChecker checker;
    const TypeCheckError *error;
    char diagnostic_buffer[256];
    char *diagnostic = diagnostic_buffer;

    symbol_table_init(&symbols);
    type_checker_init(&checker);
    parser_init(&parser, source);
    REQUIRE_TRUE(parser_parse_program(&parser, &program), "parse varargs type mismatch");
    REQUIRE_TRUE(symbol_table_build(&symbols, &program), "build symbols varargs mismatch");
    ASSERT_TRUE(!type_checker_check_program(&checker, &program, &symbols),
                "varargs call with wrong type fails");

    error = type_checker_get_error(&checker);
    REQUIRE_TRUE(error != NULL, "varargs type mismatch error exists");
    REQUIRE_TRUE(type_checker_format_error(error, diagnostic, sizeof(diagnostic_buffer)),
                 "format varargs mismatch error");
    ASSERT_CONTAINS("expects int32 but got string",
                    diagnostic,
                    "varargs mismatch diagnostic mentions type");

    type_checker_free(&checker);
    symbol_table_free(&symbols);
    ast_program_free(&program);
    parser_free(&parser);
}

void test_type_checker_allows_trailing_default_arguments(void) {
    const char *source =
        "int32 add = (int32 left, int32 right = left + 1) -> left + right;\n"
        "start -> {\n"
        "    return add(4) == 9 ? (add(4, 6) == 10 ? 0 : 2) : 1;\n"
        "};\n";
    Parser parser;
    AstProgram program;
    SymbolTable symbols;
    TypeChecker checker;

    symbol_table_init(&symbols);
    type_checker_init(&checker);
    parser_init(&parser, source);
    REQUIRE_TRUE(parser_parse_program(&parser, &program), "parse trailing default arguments");
    REQUIRE_TRUE(symbol_table_build(&symbols, &program), "build symbols trailing default arguments");
    ASSERT_TRUE(type_checker_check_program(&checker, &program, &symbols),
                "call with omitted trailing default argument passes type checking");

    type_checker_free(&checker);
    symbol_table_free(&symbols);
    ast_program_free(&program);
    parser_free(&parser);
}

void test_type_checker_rejects_required_parameter_after_default(void) {
    const char *source =
        "int32 bad = (int32 left = 1, int32 right) -> left + right;\n"
        "start -> bad(2);\n";
    Parser parser;
    AstProgram program;
    SymbolTable symbols;
    TypeChecker checker;
    char diagnostic[256];

    symbol_table_init(&symbols);
    type_checker_init(&checker);
    parser_init(&parser, source);
    REQUIRE_TRUE(parser_parse_program(&parser, &program), "parse required-after-default program");
    REQUIRE_TRUE(symbol_table_build(&symbols, &program), "build symbols required-after-default");
    ASSERT_TRUE(!type_checker_check_program(&checker, &program, &symbols),
                "required parameter after default is rejected");
    REQUIRE_TRUE(type_checker_format_error(type_checker_get_error(&checker),
                                           diagnostic,
                                           sizeof(diagnostic)),
                 "format required-after-default diagnostic");
    ASSERT_CONTAINS("Required parameter 'right' cannot follow",
                    diagnostic,
                    "required-after-default diagnostic mentions ordering");

    type_checker_free(&checker);
    symbol_table_free(&symbols);
    ast_program_free(&program);
    parser_free(&parser);
}


/* ------------------------------------------------------------------ */
/* V2: Java-style primitive aliases type check                         */
/* ------------------------------------------------------------------ */

void test_type_checker_handles_java_primitive_aliases(void) {
    const char *source =
        "int x = () -> 42;\n"
        "long big = () -> 3;\n"
        "start(string[] args) -> {\n"
        "    var result = x() + int(big());\n"
        "    return result;\n"
        "};\n";
    Parser parser;
    AstProgram program;
    SymbolTable symbols;
    TypeChecker checker;

    symbol_table_init(&symbols);
    type_checker_init(&checker);
    parser_init(&parser, source);
    REQUIRE_TRUE(parser_parse_program(&parser, &program), "parse java alias program");
    REQUIRE_TRUE(symbol_table_build(&symbols, &program), "build symbols java alias");
    ASSERT_TRUE(type_checker_check_program(&checker, &program, &symbols),
                "java primitive aliases pass type checking");

    type_checker_free(&checker);
    symbol_table_free(&symbols);
    ast_program_free(&program);
    parser_free(&parser);
}

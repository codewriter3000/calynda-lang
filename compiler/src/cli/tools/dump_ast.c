#include "ast_dump.h"
#include "parser.h"
#include "support.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char *program_name);
static int dump_program_file(const char *path);
static int dump_expression_file(const char *path);

int main(int argc, char **argv) {
    const char *path;
    int expression_mode = 0;

    if (argc == 2) {
        path = argv[1];
    } else if (argc == 3 && strcmp(argv[1], "--expr") == 0) {
        expression_mode = 1;
        path = argv[2];
    } else {
        print_usage(argv[0]);
        return 64;
    }

    return expression_mode ? dump_expression_file(path) : dump_program_file(path);
}

static void print_usage(const char *program_name) {
    fprintf(stderr, "Usage: %s [--expr] <source-file>\n", program_name);
    fprintf(stderr, "  Without --expr, parses the file as a full program.\n");
    fprintf(stderr, "  With --expr, parses the file as a single expression.\n");
}

static int dump_program_file(const char *path) {
    char *source;
    Parser parser;
    AstProgram program;
    const ParserError *error;

    source = calynda_read_file_or_complain(path);
    if (!source) {
        return 66;
    }

    parser_init(&parser, source);
    if (!parser_parse_program(&parser, &program)) {
        error = parser_get_error(&parser);
        if (error) {
            fprintf(stderr, "%s:%d:%d: parse error: %s\n",
                    path, error->token.line, error->token.column, error->message);
        }
        parser_free(&parser);
        free(source);
        return 1;
    }

    if (!ast_dump_program(stdout, &program)) {
        fprintf(stderr, "%s: failed to write AST dump\n", path);
        ast_program_free(&program);
        parser_free(&parser);
        free(source);
        return 1;
    }

    ast_program_free(&program);
    parser_free(&parser);
    free(source);
    return 0;
}

static int dump_expression_file(const char *path) {
    char *source;
    Parser parser;
    AstExpression *expression;
    const ParserError *error;

    source = calynda_read_file_or_complain(path);
    if (!source) {
        return 66;
    }

    parser_init(&parser, source);
    expression = parser_parse_expression(&parser);
    if (!expression) {
        error = parser_get_error(&parser);
        if (error) {
            fprintf(stderr, "%s:%d:%d: parse error: %s\n",
                    path, error->token.line, error->token.column, error->message);
        }
        parser_free(&parser);
        free(source);
        return 1;
    }

    if (!ast_dump_expression(stdout, expression)) {
        fprintf(stderr, "%s: failed to write AST dump\n", path);
        ast_expression_free(expression);
        parser_free(&parser);
        free(source);
        return 1;
    }

    ast_expression_free(expression);
    parser_free(&parser);
    free(source);
    return 0;
}
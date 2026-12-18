#include <ctype.h>  // isspace / isalpha / isalnum / isdigit
#include <stdio.h>  // fprintf
#include <stdlib.h> // exit / strtoll
#include <string.h> // strlen / memcmp / strncmp / strcspn / strstr / strchr

#include "compiler.h"

global_variable const char *source;
global_variable const char *cursor;
Token token;

void init_lexer(const char *data)
{
    source = cursor = data;
    if (strncmp(cursor, "\xEF\xBB\xBF", 3) == 0) {
        cursor += 3; // 跳过 UTF-8 BOM。
    }
}

[[noreturn]] void error(const char *message, const char *where)
{
    const char *location = where != nullptr ? where : token.start;
    fprintf(stderr, "error: %s at byte %td\n", message, location - source);
    exit(1);
}

bool matches(const char *text)
{
    const size_t length = (size_t)(cursor - token.start);
    return length == strlen(text) && memcmp(token.start, text, length) == 0;
}

// 每次只读一个词，原文直接引用源码中的 [token.start, cursor)。
void next()
{
    for (;;) {
        while (isspace((u8)*cursor) != 0) {
            ++cursor;
        }
        token.start = cursor;
        if (strncmp(cursor, "//", 2) == 0) {
            cursor += strcspn(cursor, "\r\n");
        } else if (strncmp(cursor, "/*", 2) == 0) {
            const char *end = strstr(cursor + 2, "*/");
            if (end == nullptr) {
                error("unterminated comment");
            }
            cursor = end + 2;
        } else {
            break;
        }
    }

    if (*cursor == '\0') {
        token.kind = TOKEN_EOF;
    } else if (isalpha((u8)*cursor) != 0 || *cursor == '_') {
        while (isalnum((u8)*cursor) != 0 || *cursor == '_') {
            ++cursor;
        }
        if (matches("int")) {
            token.kind = TOKEN_KW_INT;
        } else if (matches("return")) {
            token.kind = TOKEN_KW_RETURN;
        } else if (matches("nullptr")) {
            token.kind = TOKEN_NULLPTR;
        } else {
            token.kind = TOKEN_IDENTIFIER;
        }
    } else if (isdigit((u8)*cursor) != 0) {
        if (*cursor == '0' && isdigit((u8)cursor[1]) != 0) {
            error("only decimal integers are supported");
        }
        char *end;
        const i64 value = strtoll(cursor, &end, 10);
        if (value > INT32_MAX) {
            error("integer out of range");
        }
        cursor = end;
        token.kind = TOKEN_INTEGER;
        token.value = (i32)value;
    } else {
        const char op = *cursor++;
        if ((op == '+' || op == '-') && *cursor == op) {
            token.kind = op == '+' ? TOKEN_INCREMENT : TOKEN_DECREMENT;
            ++cursor;
        } else if ((op == '+' || op == '-') && *cursor == '=') {
            token.kind = op == '+' ? TOKEN_PLUS_ASSIGN : TOKEN_MINUS_ASSIGN;
            ++cursor;
        } else if (op == '&' && *cursor == '&') {
            error("unsupported operator");
        } else if (strchr("+-*/=(){};&[],", (int)op) == nullptr) {
            error("unexpected character");
        } else {
            token.kind = (TokenKind)op;
        }
    }
}

void expect(TokenKind kind)
{
    if (token.kind != kind) {
        if (kind == TOKEN_KW_INT) {
            error("expected 'int'");
        }
        if (kind == TOKEN_KW_RETURN) {
            error("expected 'return'");
        }
        fprintf(stderr, "error: expected '%c' at byte %td\n", (int)kind, token.start - source);
        exit(1);
    }
    next();
}

int variable_index()
{
    const char name = *token.start;
    if (token.kind != TOKEN_IDENTIFIER || cursor - token.start != 1 || name < 'a' || name > 'z') {
        error("expected a variable name from 'a' to 'z'");
    }
    return name - 'a';
}

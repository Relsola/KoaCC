#include <ctype.h>  // isspace / isalpha / isalnum / isdigit / isprint
#include <stdlib.h> // strtoll
#include <string.h> // strlen / memcmp / strncmp / strcspn / strstr / strchr

#include "compiler.h"

global_variable const char *cursor;
global_variable const char *previous_end;
Token token;

void init_lexer(const char *path, const char *data)
{
    cursor = data;
    if (strncmp(cursor, "\xEF\xBB\xBF", 3) == 0) {
        cursor += 3; // 跳过 UTF-8 BOM。
    }
    init_diagnostics(path, cursor);
}

bool matches(const char *text)
{
    const size_t length = (size_t)(cursor - token.start);
    return length == strlen(text) && memcmp(token.start, text, length) == 0;
}

// 每次只读一个词，原文直接引用源码中的 [token.start, cursor)。
void next()
{
    previous_end = cursor;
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
            error("unsupported operator '&&'");
        } else if (strchr("+-*/=(){};&[],", (int)op) == nullptr) {
            if (isprint((u8)op) != 0) {
                error_at(token.start, "unexpected character '%c'", op);
            }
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
        // 缺少分号时标出插入位置，跳过的注释和换行不属于上一条语句。
        if (kind == TOKEN_SEMICOLON) {
            error("expected ';' after statement", previous_end);
        }
        if (token.kind == TOKEN_EOF) {
            error_at(token.start, "expected '%c' at end of file", (int)kind);
        }
        error_at(token.start, "expected '%c', found '%.*s'", (int)kind, (int)(cursor - token.start), token.start);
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

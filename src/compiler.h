#pragma once

#include "core.h"

enum TokenKind
{
    TOKEN_EOF,
    TOKEN_IDENTIFIER,
    TOKEN_INTEGER,
    TOKEN_KW_INT,
    TOKEN_KW_RETURN,
    TOKEN_NULLPTR,
    TOKEN_INCREMENT,
    TOKEN_DECREMENT,
    TOKEN_PLUS_ASSIGN,
    TOKEN_MINUS_ASSIGN,
    TOKEN_AMP = '&',
    TOKEN_LBRACKET = '[',
    TOKEN_RBRACKET = ']',
    TOKEN_PLUS = '+',
    TOKEN_MINUS = '-',
    TOKEN_STAR = '*',
    TOKEN_SLASH = '/',
    TOKEN_ASSIGN = '=',
    TOKEN_LPAREN = '(',
    TOKEN_RPAREN = ')',
    TOKEN_LBRACE = '{',
    TOKEN_RBRACE = '}',
    TOKEN_SEMICOLON = ';',
};

struct Token
{
    TokenKind kind;
    const char *start;
    i32 value; // 仅整数字面量使用
};

// 正数表示 int 上的指针层数。指针差在 Windows x64 上是 64 位有符号整数。
constexpr int TYPE_INT = 0;
constexpr int TYPE_DIFF = -1;
constexpr int TYPE_NULLPTR = -2;

struct Variable
{
    int offset;
    int type;
    bool reference;
};

// 只保留当前表达式。赋值必须先算右侧，才能确定左侧解引用的地址。
struct Expr
{
    Token op;
    Expr *left;
    Expr *right;
    Variable *variable;
};

// 词法分析
extern Token token;
[[noreturn]] void error(const char *message, const char *where = nullptr);
void init_lexer(const char *data);
bool matches(const char *text);
void next();
void expect(TokenKind kind);
int variable_index();

// 语法分析
void program();

// x86-64 代码生成
void emit_begin();
void emit_local(Variable *var, const Expr *init);
int emit_value(const Expr *expr);
void emit_return(const Expr *result);

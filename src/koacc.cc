#include <ctype.h>  // isspace / isalpha / isalnum / isdigit
#include <stdio.h>  // fopen_s / fseek / ftell / rewind / fread / fclose / fprintf / printf / puts
#include <stdlib.h> // exit / strtoll / malloc / free
#include <string.h> // strlen / memcmp / strncmp / strcspn / strstr / strchr / memchr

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

constexpr int STACK_SLOT_SIZE = 8;
constexpr int VARIABLE_INITIALIZING = -1;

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

global_variable const char *source;
global_variable const char *cursor;
global_variable Token token;
global_variable Variable variables[26];

[[noreturn]] internal void error(const char *message, const char *where = nullptr)
{
    const char *location = where != nullptr ? where : token.start;
    fprintf(stderr, "error: %s at byte %td\n", message, location - source);
    exit(1);
}

internal bool matches(const char *text)
{
    const size_t length = (size_t)(cursor - token.start);
    return length == strlen(text) && memcmp(token.start, text, length) == 0;
}

// 每次只读一个词，原文直接引用源码中的 [token.start, cursor)。
internal void next()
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
        } else if (strchr("+-*/=(){};&[]", (int)op) == nullptr) {
            error("unexpected character");
        } else {
            token.kind = (TokenKind)op;
        }
    }
}

internal void expect(TokenKind kind)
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

internal int variable_index()
{
    const char name = *token.start;
    if (token.kind != TOKEN_IDENTIFIER || cursor - token.start != 1 || name < 'a' || name > 'z') {
        error("expected a variable name from 'a' to 'z'");
    }
    return name - 'a';
}

// 只保留当前表达式。赋值必须先算右侧，才能确定左侧解引用的地址。
struct Expr
{
    Token op;
    Expr *left;
    Expr *right;
    Variable *variable;
};

internal Expr *node(Token op, Expr *left, Expr *right)
{
    Expr *expr = (Expr *)malloc(sizeof(Expr));
    if (expr == nullptr) {
        error("out of memory");
    }
    *expr = { op, left, right, nullptr };
    return expr;
}

internal void release(Expr *expr)
{
    if (expr != nullptr) {
        release(expr->left);
        release(expr->right);
        free(expr);
    }
}

constexpr int PREC_ASSIGN = 1;
constexpr int PREC_ADDITIVE = 2;
constexpr int PREC_MULTIPLICATIVE = 3;
constexpr int PREC_UNARY = 4;

internal int binary_precedence(TokenKind op)
{
    if (op == TOKEN_ASSIGN || op == TOKEN_PLUS_ASSIGN || op == TOKEN_MINUS_ASSIGN) {
        return PREC_ASSIGN;
    }
    if (op == TOKEN_PLUS || op == TOKEN_MINUS) {
        return PREC_ADDITIVE;
    }
    if (op == TOKEN_STAR || op == TOKEN_SLASH) {
        return PREC_MULTIPLICATIVE;
    }
    return 0;
}

internal Expr *expression(int min_precedence = PREC_ASSIGN)
{
    const Token first = token;
    Expr *expr;
    if (first.kind == TOKEN_LPAREN) {
        next();
        expr = expression();
        expect(TOKEN_RPAREN);
    } else if (first.kind == TOKEN_PLUS || first.kind == TOKEN_MINUS || first.kind == TOKEN_AMP ||
               first.kind == TOKEN_STAR || first.kind == TOKEN_INCREMENT || first.kind == TOKEN_DECREMENT) {
        next();
        expr = node(first, nullptr, expression(PREC_UNARY));
    } else if (first.kind == TOKEN_IDENTIFIER) {
        Variable *variable = &variables[variable_index()];
        if (variable->offset == 0) {
            error("undeclared variable");
        }
        if (variable->offset == VARIABLE_INITIALIZING) {
            error("variable used in its own initializer");
        }
        expr = node(first, nullptr, nullptr);
        expr->variable = variable;
        next();
    } else if (first.kind == TOKEN_INTEGER || first.kind == TOKEN_NULLPTR) {
        expr = node(first, nullptr, nullptr);
        next();
    } else {
        error("expected an integer, variable or '('");
    }

    // 后缀运算先于一元运算，*p++ 等价于 *(p++)。
    for (;;) {
        const Token op = token;
        if (op.kind == TOKEN_LBRACKET) {
            next();
            expr = node(op, expr, expression());
            expect(TOKEN_RBRACKET);
        } else if (op.kind == TOKEN_INCREMENT || op.kind == TOKEN_DECREMENT) {
            next();
            expr = node(op, expr, nullptr);
        } else {
            break;
        }
    }

    for (;;) {
        const Token op = token;
        const int precedence = binary_precedence(op.kind);
        if (precedence < min_precedence) {
            return expr;
        }
        next();
        // 赋值从右向左结合，其余二元运算从左向右结合。
        expr = node(op, expr, expression(precedence == PREC_ASSIGN ? precedence : precedence + 1));
    }
}

internal bool is_integer(int type)
{
    return type == TYPE_INT || type == TYPE_DIFF;
}

// int 占 4 字节，指针占 8 字节。步长取决于所指对象，与局部变量栈槽大小无关。
internal int element_size(int pointer_type)
{
    return pointer_type == 1 ? 4 : 8;
}

internal void check_conversion(int dest, int src, const Expr *expr)
{
    if (dest == src || (is_integer(dest) && is_integer(src))) {
        return;
    }
    if (dest > 0 && (src == TYPE_NULLPTR || (expr->op.kind == TOKEN_INTEGER && expr->op.value == 0))) {
        return;
    }
    error("incompatible types", expr->op.start);
}

internal int emit_value(const Expr *expr);

// 二元运算的左操作数在 rax，右操作数在 rcx。int 偏移必须先符号扩展。
internal int emit_binary(Token op, int left, int right)
{
    if (left == TYPE_NULLPTR || right == TYPE_NULLPTR) {
        error("invalid nullptr arithmetic", op.start);
    }
    if (left > 0 || right > 0) {
        if (op.kind == TOKEN_MINUS && left == right) {
            puts("    sub rax, rcx");
            puts(element_size(left) == 4 ? "    sar rax, 2" : "    sar rax, 3");
            return TYPE_DIFF;
        }
        if (op.kind == TOKEN_PLUS && right > 0 && is_integer(left)) {
            puts("    xchg rax, rcx");
            const int pointer = right;
            right = left;
            left = pointer;
        }
        if (left <= 0 || !is_integer(right) || (op.kind != TOKEN_PLUS && op.kind != TOKEN_MINUS)) {
            error("invalid pointer arithmetic", op.start);
        }
        if (right == TYPE_INT) {
            puts("    movsxd rcx, ecx");
        }
        if (op.kind == TOKEN_MINUS) {
            puts("    neg rcx");
        }
        printf("    lea rax, [rax + rcx * %d]\n", element_size(left));
        return left;
    }

    const bool wide = left == TYPE_DIFF || right == TYPE_DIFF;
    if (wide && left == TYPE_INT) {
        puts("    cdqe");
    }
    if (wide && right == TYPE_INT) {
        puts("    movsxd rcx, ecx");
    }
    switch (op.kind) {
    default:
        error("expected a binary operator", op.start);
    case TOKEN_PLUS:
        puts(wide ? "    add rax, rcx" : "    add eax, ecx");
        break;
    case TOKEN_MINUS:
        puts(wide ? "    sub rax, rcx" : "    sub eax, ecx");
        break;
    case TOKEN_STAR:
        puts(wide ? "    imul rax, rcx" : "    imul eax, ecx");
        break;
    case TOKEN_SLASH:
        puts(wide ? "    cqo\n    idiv rcx" : "    cdq\n    idiv ecx");
        break;
    }
    return wide ? TYPE_DIFF : TYPE_INT;
}

internal int emit_pair(const Expr *expr, Token op)
{
    const int left = emit_value(expr->left);
    puts("    push rax");
    const int right = emit_value(expr->right);
    puts("    mov rcx, rax\n    pop rax");
    return emit_binary(op, left, right);
}

// 可写对象的地址放入 rax，返回对象的类型。引用槽里保存的是被引用对象的地址。
internal int emit_address(const Expr *expr, const char *message = "expected an lvalue")
{
    const Variable *var = expr->variable;
    if (var != nullptr) {
        printf(var->reference ? "    mov rax, QWORD PTR [rbp - %d]\n" : "    lea rax, [rbp - %d]\n", var->offset);
        return var->type;
    }
    if (expr->op.kind == TOKEN_STAR && expr->left == nullptr) {
        const int type = emit_value(expr->right);
        if (type <= 0) {
            error("dereference requires a pointer", expr->op.start);
        }
        return type - 1;
    }
    if (expr->op.kind == TOKEN_LBRACKET) {
        Token add = expr->op;
        add.kind = TOKEN_PLUS;
        const int type = emit_pair(expr, add);
        if (type <= 0) {
            error("subscript requires a pointer", expr->op.start);
        }
        return type - 1;
    }
    error(message, expr->op.start);
}

internal void load_indirect(int type)
{
    puts(type == TYPE_INT ? "    mov eax, DWORD PTR [rax]" : "    mov rax, QWORD PTR [rax]");
}

internal int emit_assignment(const Expr *expr)
{
    const int src = emit_value(expr->right);
    const Variable *var = expr->left->variable;
    if (expr->op.kind == TOKEN_ASSIGN && var != nullptr && !var->reference) {
        check_conversion(var->type, src, expr->right);
        printf(var->type == TYPE_INT ? "    mov DWORD PTR [rbp - %d], eax\n" : "    mov QWORD PTR [rbp - %d], rax\n", var->offset);
        return var->type;
    }

    // 间接赋值只计算一次目标地址。先保护右侧的值，再把目标地址保存在 rdx。
    puts("    push rax");
    const int dest = emit_address(expr->left, "expected a modifiable lvalue on the left of assignment");
    puts("    mov rdx, rax\n    pop rax");
    if (expr->op.kind == TOKEN_ASSIGN) {
        check_conversion(dest, src, expr->right);
    } else {
        if (!is_integer(src)) {
            error("compound assignment requires an integer offset", expr->op.start);
        }
        puts("    mov rcx, rax\n    mov rax, rdx");
        load_indirect(dest);
        Token op = expr->op;
        op.kind = op.kind == TOKEN_PLUS_ASSIGN ? TOKEN_PLUS : TOKEN_MINUS;
        emit_binary(op, dest, src);
    }
    puts(dest == TYPE_INT ? "    mov DWORD PTR [rdx], eax" : "    mov QWORD PTR [rdx], rax");
    return dest;
}

internal int emit_value(const Expr *expr)
{
    const Token op = expr->op;
    const Variable *var = expr->variable;
    if (var != nullptr && !var->reference) {
        printf(var->type == TYPE_INT ? "    mov eax, DWORD PTR [rbp - %d]\n" : "    mov rax, QWORD PTR [rbp - %d]\n", var->offset);
        return var->type;
    }
    if (var != nullptr || op.kind == TOKEN_LBRACKET || (op.kind == TOKEN_STAR && expr->left == nullptr)) {
        const int type = emit_address(expr);
        load_indirect(type);
        return type;
    }
    if (op.kind == TOKEN_INTEGER) {
        printf("    mov eax, %d\n", op.value);
        return TYPE_INT;
    }
    if (op.kind == TOKEN_NULLPTR) {
        puts("    xor eax, eax");
        return TYPE_NULLPTR;
    }
    if (op.kind == TOKEN_AMP) {
        return emit_address(expr->right) + 1;
    }
    if (op.kind == TOKEN_INCREMENT || op.kind == TOKEN_DECREMENT) {
        const bool postfix = expr->left != nullptr;
        const int type = emit_address(postfix ? expr->left : expr->right);
        puts("    mov rdx, rax");
        if (postfix) {
            load_indirect(type);
        }
        const int step = type == TYPE_INT ? 1 : element_size(type);
        printf("    %s %s PTR [rdx], %d\n", op.kind == TOKEN_INCREMENT ? "add" : "sub", type == TYPE_INT ? "DWORD" : "QWORD", step);
        if (!postfix) {
            load_indirect(type);
        }
        return type;
    }
    if (expr->left == nullptr) {
        const int type = emit_value(expr->right);
        if (!is_integer(type)) {
            error("expected an integer operand", op.start);
        }
        if (op.kind == TOKEN_MINUS) {
            puts(type == TYPE_DIFF ? "    neg rax" : "    neg eax");
        }
        return type;
    }
    if (binary_precedence(op.kind) == PREC_ASSIGN) {
        return emit_assignment(expr);
    }
    return emit_pair(expr, op);
}

internal void declaration(int offset)
{
    next();
    int type = TYPE_INT;
    while (token.kind == TOKEN_STAR) {
        ++type;
        next();
    }
    const bool reference = token.kind == TOKEN_AMP;
    if (reference) {
        next();
    }
    Variable *var = &variables[variable_index()];
    if (var->offset != 0) {
        error("redefinition of variable");
    }
    var->offset = VARIABLE_INITIALIZING;
    next();
    expect(TOKEN_ASSIGN);
    Expr *init = expression();
    expect(TOKEN_SEMICOLON);
    if (reference) {
        if (emit_address(init, "reference requires an lvalue") != type) {
            error("incompatible reference type", init->op.start);
        }
    } else {
        check_conversion(type, emit_value(init), init);
    }
    release(init);
    puts("    push rax");
    *var = { offset, type, reference };
}

internal void program()
{
    next();
    expect(TOKEN_KW_INT);
    if (token.kind != TOKEN_IDENTIFIER || !matches("main")) {
        error("expected 'main'");
    }
    next();
    expect(TOKEN_LPAREN);
    expect(TOKEN_RPAREN);
    expect(TOKEN_LBRACE);

    puts(".intel_syntax noprefix\n.text\n.globl main\nmain:");
    puts("    push rbp\n    mov rbp, rsp");
    int offset = 0;
    while (token.kind != TOKEN_KW_RETURN && token.kind != TOKEN_RBRACE && token.kind != TOKEN_EOF) {
        if (token.kind == TOKEN_KW_INT) {
            offset += STACK_SLOT_SIZE;
            declaration(offset);
        } else {
            Expr *expr = expression();
            expect(TOKEN_SEMICOLON);
            emit_value(expr);
            release(expr);
        }
    }

    expect(TOKEN_KW_RETURN);
    Expr *result = expression();
    expect(TOKEN_SEMICOLON);
    expect(TOKEN_RBRACE);
    if (token.kind != TOKEN_EOF) {
        error("expected end of file");
    }
    check_conversion(TYPE_INT, emit_value(result), result);
    release(result);
    puts("    mov rsp, rbp\n    pop rbp\n    ret");
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: koacc <file.cc>\n");
        return 1;
    }

    FILE *file;
    if (fopen_s(&file, argv[1], "rb") != 0) {
        fprintf(stderr, "error: cannot open '%s'\n", argv[1]);
        return 1;
    }
    const long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1L;
    rewind(file);
    const size_t size = length >= 0 ? (size_t)length : 0;
    char *data = length >= 0 ? (char *)malloc(size + 1) : nullptr;
    const bool ok = data != nullptr && fread(data, 1, size, file) == size;
    fclose(file);
    if (!ok || memchr(data, '\0', size) != nullptr) {
        fprintf(stderr, "error: cannot read '%s'\n", argv[1]);
        free(data);
        return 1;
    }
    data[size] = '\0';
    source = cursor = data;
    if (strncmp(cursor, "\xEF\xBB\xBF", 3) == 0) {
        cursor += 3; // 跳过 UTF-8 BOM。
    }
    program();
    free(data);
}

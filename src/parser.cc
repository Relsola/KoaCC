#include <stdlib.h> // malloc / free

#include "compiler.h"

constexpr int VARIABLE_INITIALIZING = -1;
global_variable Variable variables[26];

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

internal void declaration()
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
    var->type = type;
    var->reference = reference;
    emit_local(var, init);
    release(init);
}

void program()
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

    emit_begin();
    while (token.kind != TOKEN_KW_RETURN && token.kind != TOKEN_RBRACE && token.kind != TOKEN_EOF) {
        if (token.kind == TOKEN_KW_INT) {
            declaration();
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
    emit_return(result);
    release(result);
}

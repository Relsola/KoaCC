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
    *expr = { op, left, right, nullptr, nullptr };
    return expr;
}

internal void release(Expr *expr)
{
    while (expr != nullptr) {
        Expr *next_expr = expr->next;
        release(expr->left);
        release(expr->right);
        free(expr);
        expr = next_expr;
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
            error_at(first.start, "undeclared variable '%c'", *first.start);
        }
        if (variable->offset == VARIABLE_INITIALIZING) {
            error_at(first.start, "variable used in its own initializer: '%c'", *first.start);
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

internal void array_bound(Variable *var)
{
    next();
    if (token.kind != TOKEN_RBRACKET) {
        if (token.kind != TOKEN_INTEGER || token.value == 0) {
            error("expected a positive array bound");
        }
        var->count = token.value;
        next();
    }
    expect(TOKEN_RBRACKET);
}

// 标量最多接受一项。数组省略长度时，从列表推断元素个数。
internal Expr *initializer_list(Variable *var, bool array)
{
    expect(TOKEN_LBRACE);
    const int limit = array ? var->count : 1;
    Expr *head = nullptr;
    Expr **tail = &head;
    int count = 0;
    while (token.kind != TOKEN_RBRACE) {
        if (limit != 0 && count == limit) {
            error(array ? "too many array initializers" : "too many initializers");
        }
        *tail = expression();
        tail = &(*tail)->next;
        ++count;
        if (token.kind != TOKEN_COMMA) {
            break;
        }
        next();
    }
    if (array && var->count == 0) {
        if (count == 0) {
            error("cannot infer array bound from an empty list");
        }
        var->count = count;
    }
    expect(TOKEN_RBRACE);
    return head;
}

internal void declaration()
{
    next();
    int type = TYPE_INT;
    while (token.kind == TOKEN_STAR) {
        ++type;
        next();
    }
    if (token.kind == TOKEN_AMP) {
        error("references are not supported. Use a pointer instead");
    }
    Variable *var = &variables[variable_index()];
    if (var->offset != 0) {
        error_at(token.start, "redefinition of variable '%c'", *token.start);
    }
    *var = { VARIABLE_INITIALIZING, type, 0, token.start };
    next();
    const bool array = token.kind == TOKEN_LBRACKET;
    if (array) {
        array_bound(var);
    }

    InitKind kind = INIT_NONE;
    Expr *init = nullptr;
    if (token.kind == TOKEN_LBRACE || token.kind == TOKEN_LPAREN) {
        error("expected '=' before initializer");
    }
    if (token.kind == TOKEN_ASSIGN) {
        next();
        if (array || token.kind == TOKEN_LBRACE) {
            kind = INIT_LIST;
            init = initializer_list(var, array);
        } else {
            kind = INIT_EXPRESSION;
            init = expression();
        }
    } else if (array && var->count == 0) {
        error("expected an array bound or initializer");
    }
    expect(TOKEN_SEMICOLON);
    emit_local(var, kind, init);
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

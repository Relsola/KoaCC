#include <stdio.h> // printf / puts

#include "compiler.h"

constexpr int STACK_SLOT_SIZE = 8;
global_variable int stack_size;

internal bool is_integer(int type)
{
    return type == TYPE_INT || type == TYPE_DIFF;
}

// int 占 4 字节，指针占 8 字节。步长取决于所指对象，与局部变量栈槽大小无关。
internal int type_size(int type)
{
    return type == TYPE_INT ? 4 : 8;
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

// 二元运算的左操作数在 rax，右操作数在 rcx。int 偏移必须先符号扩展。
internal int emit_binary(Token op, int left, int right)
{
    if (left == TYPE_NULLPTR || right == TYPE_NULLPTR) {
        error("invalid nullptr arithmetic", op.start);
    }
    if (left > 0 || right > 0) {
        if (op.kind == TOKEN_MINUS && left == right) {
            puts("    sub rax, rcx");
            puts(type_size(left - 1) == 4 ? "    sar rax, 2" : "    sar rax, 3");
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
        printf("    lea rax, [rax + rcx * %d]\n", type_size(left - 1));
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
        if (var->count != 0) {
            error("cannot use the whole array as a scalar lvalue", expr->op.start);
        }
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

internal void store_local(int type, int offset)
{
    printf(type == TYPE_INT ? "    mov DWORD PTR [rbp - %d], eax\n" : "    mov QWORD PTR [rbp - %d], rax\n", offset);
}

internal int emit_assignment(const Expr *expr)
{
    const int src = emit_value(expr->right);
    const Variable *var = expr->left->variable;
    if (expr->op.kind == TOKEN_ASSIGN && var != nullptr && !var->reference && var->count == 0) {
        check_conversion(var->type, src, expr->right);
        store_local(var->type, var->offset);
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

int emit_value(const Expr *expr)
{
    const Token op = expr->op;
    const Variable *var = expr->variable;
    if (var != nullptr && var->count != 0) {
        // 数组用作值时转换为指向首元素的指针。
        printf("    lea rax, [rbp - %d]\n", var->offset);
        return var->type + 1;
    }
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
        const int step = type == TYPE_INT ? 1 : type_size(type - 1);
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
    if (op.kind == TOKEN_ASSIGN || op.kind == TOKEN_PLUS_ASSIGN || op.kind == TOKEN_MINUS_ASSIGN) {
        return emit_assignment(expr);
    }
    return emit_pair(expr, op);
}

void emit_begin()
{
    puts(".intel_syntax noprefix\n.text\n.globl main\nmain:");
    puts("    push rbp\n    mov rbp, rsp");
}

// 大块栈空间逐页探测，不写入未初始化的局部变量。
internal void reserve_stack(int bytes)
{
    constexpr int PAGE_SIZE = 4096;
    if (bytes >= PAGE_SIZE) {
        printf("    mov ecx, %d\n", bytes / PAGE_SIZE);
        printf("1:\n    sub rsp, %d\n", PAGE_SIZE);
        puts("    test BYTE PTR [rsp], 0\n    dec ecx\n    jnz 1b");
    }
    if (bytes % PAGE_SIZE != 0) {
        printf("    sub rsp, %d\n", bytes % PAGE_SIZE);
        puts("    test BYTE PTR [rsp], 0");
    }
}

internal void emit_initializer(int type, InitKind kind, const Expr *init)
{
    const int src = emit_value(init);
    if (kind == INIT_LIST && type == TYPE_INT && src == TYPE_DIFF) {
        error("narrowing list initializer", init->op.start);
    }
    check_conversion(type, src, init);
}

void emit_local(Variable *var, InitKind kind, const Expr *init)
{
    const int width = type_size(var->type);
    const i64 bytes = var->count == 0 ? STACK_SLOT_SIZE : (i64)var->count * width;
    const i64 slots = (bytes + STACK_SLOT_SIZE - 1) / STACK_SLOT_SIZE;
    if (slots * STACK_SLOT_SIZE > INT32_MAX - stack_size) {
        error("local stack frame too large");
    }
    const int size = (int)slots * STACK_SLOT_SIZE;
    stack_size += size;
    var->offset = stack_size;

    if (kind == INIT_NONE || var->count != 0) {
        reserve_stack(size);
    }
    if (kind == INIT_NONE) {
        return;
    }
    if (var->count != 0) {
        int offset = var->offset;
        int remaining = var->count;
        for (const Expr *item = init; item != nullptr; item = item->next) {
            emit_initializer(var->type, kind, item);
            store_local(var->type, offset);
            offset -= width;
            --remaining;
        }
        // 只给列表未覆盖的元素补零。
        if (remaining > 0) {
            printf("    lea rdx, [rbp - %d]\n    mov ecx, %d\n", offset, remaining);
            puts(var->type == TYPE_INT ? "1:\n    mov DWORD PTR [rdx], 0" : "1:\n    mov QWORD PTR [rdx], 0");
            printf("    add rdx, %d\n    dec ecx\n    jnz 1b\n", width);
        }
        return;
    }
    if (init == nullptr) {
        puts("    push 0");
        return;
    }
    if (var->reference) {
        if (emit_address(init, "reference requires an lvalue") != var->type) {
            error("incompatible reference type", init->op.start);
        }
    } else {
        emit_initializer(var->type, kind, init);
    }
    puts("    push rax");
}

void emit_return(const Expr *result)
{
    check_conversion(TYPE_INT, emit_value(result), result);
    puts("    mov rsp, rbp\n    pop rbp\n    ret");
}

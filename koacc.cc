#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum TokenKind {
    Eof, Identifier, Integer, Int, Return,
    Plus = '+', Minus = '-', Star = '*', Slash = '/', Assign = '=',
    LParen = '(', RParen = ')', LBrace = '{', RBrace = '}', Semicolon = ';',
};

struct Token {
    TokenKind kind;
    const char* start;
    int value; // 仅整数字面量使用
};

static const char* source;
static const char* cursor;
static Token token;
static int variables[26]; // 0 表示未声明，-1 表示初始化中，正数表示相对 rbp 向下的偏移。

[[noreturn]] static void error(const char* message)
{
    fprintf(stderr, "error: %s at byte %td\n", message, token.start - source);
    exit(1);
}

static bool matches(const char* text)
{
    size_t length = cursor - token.start;
    return length == strlen(text) && memcmp(token.start, text, length) == 0;
}

// 每次只读一个词，原文直接引用源码中的 [token.start, cursor)。
static void next()
{
    for (;;) {
        while (isspace((unsigned char)*cursor))
            ++cursor;
        token.start = cursor;
        if (strncmp(cursor, "//", 2) == 0) {
            cursor += strcspn(cursor, "\r\n");
        } else if (strncmp(cursor, "/*", 2) == 0) {
            const char* end = strstr(cursor + 2, "*/");
            if (!end)
                error("unterminated comment");
            cursor = end + 2;
        } else {
            break;
        }
    }

    if (!*cursor) {
        token.kind = Eof;
    } else if (isalpha((unsigned char)*cursor) || *cursor == '_') {
        while (isalnum((unsigned char)*cursor) || *cursor == '_')
            ++cursor;
        token.kind = matches("int") ? Int : matches("return") ? Return : Identifier;
    } else if (isdigit((unsigned char)*cursor)) {
        if (*cursor == '0' && isdigit((unsigned char)cursor[1]))
            error("only decimal integers are supported");
        char* end;
        long long value = strtoll(cursor, &end, 10);
        if (value > INT_MAX)
            error("integer out of range");
        cursor = end;
        token.kind = Integer;
        token.value = (int)value;
    } else {
        // C++ 将相邻的两个加号或减号识别为自增或自减。
        if ((*cursor == '+' || *cursor == '-') && cursor[1] == *cursor)
            error("unsupported operator");
        if (!strchr("+-*/=(){};", *cursor))
            error("unexpected character");
        token.kind = (TokenKind)*cursor++;
    }
}

static void expect(TokenKind kind)
{
    if (token.kind != kind) {
        if (kind == Int)
            error("expected 'int'");
        if (kind == Return)
            error("expected 'return'");
        fprintf(stderr, "error: expected '%c' at byte %td\n", (int)kind, token.start - source);
        exit(1);
    }
    next();
}

static int variable_index()
{
    char name = *token.start;
    if (token.kind != Identifier || cursor - token.start != 1 || name < 'a' || name > 'z')
        error("expected a variable name from 'a' to 'z'");
    return name - 'a';
}

// 变量先保留栈偏移，只有需要它的值时才读取。偏移为 0 表示结果已在 eax。
static void load(int offset)
{
    if (offset)
        printf("    mov eax, DWORD PTR [rbp - %d]\n", offset);
}

static int expression(int min_precedence = 1)
{
    int offset = 0;
    TokenKind first = token.kind;
    if (first == LParen) {
        next();
        offset = expression();
        expect(RParen);
    } else if (first == Plus || first == Minus) {
        next();
        load(expression(3)); // 一元正负号的优先级高于乘除。
        if (first == Minus)
            puts("    neg eax");
    } else if (first == Identifier) {
        offset = variables[variable_index()];
        if (offset == 0)
            error("undeclared variable");
        if (offset < 0)
            error("variable used in its own initializer");
        next();
    } else if (first == Integer) {
        printf("    mov eax, %d\n", token.value);
        next();
    } else {
        error("expected an integer, variable or '('");
    }

    for (;;) {
        TokenKind op = token.kind;
        int precedence = (op == Plus || op == Minus) ? 1 : (op == Star || op == Slash) ? 2 : 0;
        if (precedence < min_precedence)
            break;
        next();

        // 暂存左操作数。右侧只解析优先级更高的运算，保证同级运算从左到右执行。
        load(offset);
        offset = 0;
        puts("    push rax");
        load(expression(precedence + 1));
        puts("    mov ecx, eax");
        puts("    pop rax");

        switch (op) {
        case Plus:  puts("    add eax, ecx"); break;
        case Minus: puts("    sub eax, ecx"); break;
        case Star:  puts("    imul eax, ecx"); break;
        case Slash:
            puts("    cdq"); // 将 eax 符号扩展到 edx:eax，供有符号除法使用。
            puts("    idiv ecx");
            break;
        default: error("expected a binary operator");
        }
    }

    // 赋值优先级最低。递归解析完整右侧，使 a = b = 3 先写 b 再写 a。
    if (min_precedence == 1 && token.kind == Assign) {
        if (!offset)
            error("expected a variable on the left of '='");
        next();
        load(expression());
        printf("    mov DWORD PTR [rbp - %d], eax\n", offset);
        return 0; // 写回后 eax 仍然保存赋值结果。
    }
    return offset;
}

static void program()
{
    next();
    expect(Int);
    if (token.kind != Identifier || !matches("main"))
        error("expected 'main'");
    next();
    expect(LParen);
    expect(RParen);
    expect(LBrace);

    puts(".intel_syntax noprefix\n.text\n.globl main\nmain:");
    puts("    push rbp\n    mov rbp, rsp");
    int offset = 0;
    while (token.kind != Return && token.kind != RBrace && token.kind != Eof) {
        if (token.kind != Int) {
            expression(); // 表达式语句只保留副作用。
            expect(Semicolon);
            continue;
        }

        next();
        int index = variable_index();
        if (variables[index])
            error("redefinition of variable");
        variables[index] = -1;
        next();
        expect(Assign);
        load(expression());
        expect(Semicolon);

        // 初始化表达式的临时值已全部出栈，保留结果作为下一个 8 字节栈槽。
        puts("    push rax");
        offset += 8;
        variables[index] = offset;
    }

    expect(Return);
    load(expression());
    expect(Semicolon);
    expect(RBrace);
    if (token.kind != Eof)
        error("expected end of file");
    puts("    mov rsp, rbp\n    pop rbp\n    ret");
}

int main(int argc, char** argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: koacc <file.cc>\n");
        return 1;
    }

    FILE* file;
    if (fopen_s(&file, argv[1], "rb")) {
        fprintf(stderr, "error: cannot open '%s'\n", argv[1]);
        return 1;
    }
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    rewind(file);
    char* data = size >= 0 ? (char*)malloc((size_t)size + 1) : nullptr;
    bool ok = data && fread(data, 1, size, file) == (size_t)size;
    fclose(file);
    if (!ok || memchr(data, '\0', size)) {
        fprintf(stderr, "error: cannot read '%s'\n", argv[1]);
        free(data);
        return 1;
    }
    data[size] = '\0';
    source = cursor = data;
    if (strncmp(cursor, "\xEF\xBB\xBF", 3) == 0)
        cursor += 3; // 跳过 UTF-8 BOM。
    program();
    free(data);
}

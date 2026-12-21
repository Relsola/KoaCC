#include <ctype.h>  // isalnum
#include <stdarg.h> // va_list / va_start / va_end
#include <stdio.h>  // fprintf / vfprintf / fputc / snprintf
#include <stdlib.h> // exit

#include "compiler.h"

global_variable const char *source_path;
global_variable const char *source;

void init_diagnostics(const char *path, const char *data)
{
    source_path = path;
    source = data;
}

// 列号按 UTF-8 字节计算。对齐标记时，续字节不占列，常见汉字和全角标点占两列。
internal int display_width(const char *p)
{
    const u8 first = (u8)*p;
    if ((first & 0xC0) == 0x80) {
        return 0;
    }
    if ((first & 0xF0) == 0xE0 && p[1] != '\0' && p[2] != '\0') {
        const int c = ((first & 15) << 12) | ((p[1] & 63) << 6) | (p[2] & 63);
        if ((c >= 0x3000 && c <= 0x9FFF) || (c >= 0xFF01 && c <= 0xFF60)) {
            return 2;
        }
    }
    return 1;
}

// 只在报错时回查行号，正常编译无需维护行表。
[[noreturn]] void error_at(const char *where, const char *format, ...)
{
    const char *start = source;
    int line = 1;
    for (const char *p = source; p < where; ++p) {
        if (*p == '\r' || *p == '\n') {
            if (*p == '\r' && p + 1 < where && p[1] == '\n') {
                ++p;
            }
            start = p + 1;
            ++line;
        }
    }

    fprintf(stderr, "%s:%d:%td: error: ", source_path, line, where - start + 1);
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);

    fputc('\n', stderr);
    const int gutter = fprintf(stderr, " %d | ", line);
    for (const char *p = start; *p != '\0' && *p != '\r' && *p != '\n'; ++p) {
        fputc(*p == '\t' || (u8)*p >= ' ' ? *p : '?', stderr);
    }
    fprintf(stderr, "\n%*s", gutter, "| ");
    for (const char *p = start; p < where; ++p) {
        if (*p == '\t') {
            fputc('\t', stderr);
        } else {
            fprintf(stderr, "%*s", display_width(p), "");
        }
    }
    fputc('^', stderr);
    if (isalnum((u8)*where) != 0 || *where == '_') {
        for (const char *p = where + 1; isalnum((u8)*p) != 0 || *p == '_'; ++p) {
            fputc('~', stderr);
        }
    }
    fputc('\n', stderr);
    exit(1);
}

[[noreturn]] void error(const char *message, const char *where)
{
    error_at(where != nullptr ? where : token.start, "%s", message);
}

struct TypeName
{
    char text[32];
};

internal TypeName type_name(int type)
{
    if (type == TYPE_NULLPTR) {
        return { "nullptr" };
    }
    if (type == TYPE_DIFF) {
        return { "ptrdiff_t" };
    }
    TypeName name = { "int" };
    if (type >= (int)sizeof(name.text) - 3) {
        snprintf(name.text, sizeof(name.text), "int (%d pointer levels)", type);
    } else {
        for (int i = 0; i < type; ++i) {
            name.text[3 + i] = '*';
        }
    }
    return name;
}

[[noreturn]] void type_error(const char *where, int expected, int actual)
{
    error_at(where, "incompatible types: expected '%s', got '%s'", type_name(expected).text, type_name(actual).text);
}

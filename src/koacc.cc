#include <stdio.h>  // fopen_s / fseek / ftell / rewind / fread / fclose / fprintf
#include <stdlib.h> // malloc / free
#include <string.h> // memchr

#include "compiler.h"

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: koacc <file.cc>\n");
        return 1;
    }

    FILE *file;
    if (fopen_s(&file, argv[1], "rb") != 0) {
        fprintf(stderr, "koacc: error: cannot open '%s'\n", argv[1]);
        return 1;
    }
    const long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1L;
    rewind(file);
    const size_t size = length >= 0 ? (size_t)length : 0;
    char *data = length >= 0 ? (char *)malloc(size + 1) : nullptr;
    const bool ok = data != nullptr && fread(data, 1, size, file) == size;
    fclose(file);
    if (!ok || memchr(data, '\0', size) != nullptr) {
        fprintf(stderr, "koacc: error: cannot read '%s'\n", argv[1]);
        free(data);
        return 1;
    }
    data[size] = '\0';
    init_lexer(argv[1], data);
    program();
    free(data);
}

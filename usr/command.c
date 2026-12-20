#include "command.h"
#include "../src/memory.h"
#include "../src/ucfs_format.h"

static bool blank(char c)
{
    return c == ' ' || c == '\t';
}

enum command_kind parse_command(char *line, const char **name)
{
    while (blank(*line)) {
        ++line;
    }
    if (!*line) {
        return EMPTY_LINE;
    }

    char *end = line;
    while (*end && !blank(*end)) {
        char c = *end++;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) {
            return INVALID_COMMAND;
        }
    }
    size_t length = end - line;
    if (length >= NAME_SIZE) {
        return INVALID_COMMAND;
    }
    while (blank(*end)) {
        ++end;
    }
    if (*end) {
        return INVALID_COMMAND;
    }
    line[length] = 0;
    *name = line;
    if (length == 4 && !memcmp(line, "help", 4)) {
        return SHOW_HELP;
    }
    if (length == 4 && !memcmp(line, "exit", 4)) {
        return EXIT_SHELL;
    }
    return RUN_PROGRAM;
}

#include "../usr/command.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    struct {
        char input[64];
        enum command_kind expected;
    } cases[] = {
        {" \t ", EMPTY_LINE}, {"  help\t", SHOW_HELP}, {"exit", EXIT_SHELL},
        {"exit now", INVALID_COMMAND}, {"a|b", INVALID_COMMAND}, {"x>y", INVALID_COMMAND},
        {"a;b", INVALID_COMMAND}, {"a&", INVALID_COMMAND}, {"/hello", INVALID_COMMAND},
        {"1234567890123456789012345678901", RUN_PROGRAM},
        {"12345678901234567890123456789012", INVALID_COMMAND},
    };
    const char *name;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        assert(parse_command(cases[i].input, &name) == cases[i].expected);
    }
    char command[] = "\t hello.elf   ";
    assert(parse_command(command, &name) == RUN_PROGRAM && !strcmp(name, "hello.elf"));
    return 0;
}

#ifndef UCORE_COMMAND_H
#define UCORE_COMMAND_H

enum command_kind { EMPTY_LINE, INVALID_COMMAND, SHOW_HELP, EXIT_SHELL, RUN_PROGRAM };

/* 原地去除空白，成功时 name 指向 line 内的命令名。 */
enum command_kind parse_command(char *line, const char **name);

#endif

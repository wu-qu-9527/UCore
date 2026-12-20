#include "line.h"
#include "note.h"
#include "syscall.h"

void user_main(void)
{
    struct note note = {0};
    if (user_write_all(1, "note> ", 6)) {
        user_exit(1);
    }
    long length = user_read_line(note.text, sizeof(note.text));
    if (length < 0) {
        user_write_all(2, "invalid note\n", 13);
        user_exit(1);
    }
    note.length = length;
    long fd = user_open(NOTE_FILE, FD_WRITE | FD_CREATE);
    if (fd < 0) {
        user_write_all(2, "cannot open note for writing\n", 29);
        user_exit(1);
    }
    long result = user_write_all(fd, &note, sizeof(note));
    if (user_close(fd) || result) {
        user_write_all(2, "save failed\n", 12);
        user_exit(1);
    }
    user_write_all(1, "saved\n", 6);
    user_exit(0);
}

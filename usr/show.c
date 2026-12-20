#include "line.h"
#include "note.h"
#include "syscall.h"

void user_main(void)
{
    long fd = user_open(NOTE_FILE, O_RDONLY);
    if (fd < 0) {
        user_write_all(2, "cannot open note\n", 17);
        user_exit(1);
    }

    struct note note;
    size_t done = 0;
    while (done < sizeof(note)) {
        long n = user_read(fd, (unsigned char *)&note + done, sizeof(note) - done);
        if (n <= 0) {
            break;
        }
        done += n;
    }
    if (user_close(fd) || done != sizeof(note) || note.length >= sizeof(note.text)) {
        user_write_all(2, "read failed\n", 12);
        user_exit(1);
    }
    if (user_write_all(1, note.text, note.length) || user_write_all(1, "\n", 1)) {
        user_exit(1);
    }
    user_exit(0);
}

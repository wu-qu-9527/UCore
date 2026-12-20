#ifndef UCORE_NOTE_H
#define UCORE_NOTE_H

/* 固定大小记录。长度与文本分开保存，较短的新行不会留下可见的旧后缀。 */
struct note {
    unsigned char length;
    char text[128];
};

#define NOTE_FILE "note"

#endif

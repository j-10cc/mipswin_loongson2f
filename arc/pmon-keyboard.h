#ifndef LOONGSON_PMON_KEYBOARD_H
#define LOONGSON_PMON_KEYBOARD_H

#include "arc.h"

struct pmon_keyboard_report {
    uint32_t raw_count, delivered, scan_tail, ascii_tail;
};

int pmon_keyboard_start(void);
int32_t pmon_keyboard_status(uint32_t fd);
int32_t pmon_keyboard_read(uint32_t fd, void *buffer, uint32_t length, uint32_t *read);
struct pmon_keyboard_report pmon_keyboard_result(void);

#endif

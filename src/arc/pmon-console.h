#ifndef LOONGSON_PMON_CONSOLE_H
#define LOONGSON_PMON_CONSOLE_H

#include "arc.h"

enum { PMON_CONSOLE_COLS = 16, PMON_CONSOLE_ROWS = 3 };

uint32_t pmon_console_open(uint32_t vector, uint32_t *viewport);
int32_t pmon_console_write(uint32_t fd, const void *buffer, uint32_t length, uint32_t *written);
const struct arc_display_status *pmon_console_status(uint32_t fd);
void pmon_console_evidence(unsigned line, const char *text);
#ifdef PMON_ACCESS_SAMPLE
void pmon_console_sample_begin(void);
void pmon_console_sample(unsigned line, unsigned column_index, const char *text);
#endif
void pmon_console_hold(void);
uint32_t pmon_console_close(uint32_t *total);

#endif

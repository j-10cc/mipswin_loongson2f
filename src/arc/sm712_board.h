#ifndef LOONGSON_SM712_BOARD_H
#define LOONGSON_SM712_BOARD_H

#include <stdbool.h>
#include <stdint.h>

struct sm712_mode {
    uint32_t bridge_id, pcimap, display_id, matches, command, raw_bar, base, vpr;
    uint32_t format, start, pitch, graphics, stride;
};

uint32_t sm712_read_mode(struct sm712_mode *mode);
bool sm712_matches_pmon_mode(const struct sm712_mode *mode);

#endif

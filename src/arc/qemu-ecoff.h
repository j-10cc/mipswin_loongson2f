#ifndef LOONGSON_ARC_QEMU_ECOFF_H
#define LOONGSON_ARC_QEMU_ECOFF_H

#include "arc.h"

int arc_qemu_ecoff_start(const struct arc_firmware_vector *vector, struct arc_memory_map *memory_map,
                         const struct arc_memory_region *regions, uint32_t region_count);

#endif

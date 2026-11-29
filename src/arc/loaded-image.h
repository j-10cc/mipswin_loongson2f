#ifndef LOONGSON_ARC_LOADED_IMAGE_H
#define LOONGSON_ARC_LOADED_IMAGE_H

#include "arc.h"

/* Reserve one page-aligned physical span inside a single free input region. */
int arc_build_loaded_image_map(struct arc_memory_map *map,
                              const struct arc_memory_region *regions, uint32_t count,
                              uint32_t image_base, uint32_t image_size);

#endif

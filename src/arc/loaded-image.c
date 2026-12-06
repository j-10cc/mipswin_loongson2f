#include "loaded-image.h"

int arc_build_loaded_image_map(struct arc_memory_map *map,
                              const struct arc_memory_region *regions, uint32_t count,
                              uint32_t image_base, uint32_t image_size)
{
    struct arc_memory_region split[ARC_MAX_MEMORY_REGIONS];
    uint32_t split_count = 0;
    int placed = 0;
    const uint64_t image_end = (uint64_t)image_base + image_size;

    if (!map)
        return 0;
    map->count = 0;
    if (!regions || count > ARC_MAX_MEMORY_REGIONS || !image_size ||
        ((image_base | image_size) & (ARC_PAGE_SIZE - 1u)) ||
        image_end > (uint64_t)UINT32_MAX + 1u)
        return 0;

    for (uint32_t index = 0; index < count; ++index) {
        const struct arc_memory_region region = regions[index];
        const uint64_t region_end = (uint64_t)region.base + region.size;

        if (split_count == ARC_MAX_MEMORY_REGIONS)
            return 0;
        if (region.base >= image_end || region_end <= image_base) {
            split[split_count++] = region;
            continue;
        }

        if (placed || region.base > image_base || region_end < image_end ||
            (region.type != ARC_FREE_MEMORY && region.type != ARC_FREE_CONTIGUOUS))
            return 0;

        const uint32_t before = image_base - region.base;
        const uint32_t after = (uint32_t)(region_end - image_end);
        if (split_count + 1u + (before != 0u) + (after != 0u) > ARC_MAX_MEMORY_REGIONS)
            return 0;
        if (before)
            split[split_count++] = (struct arc_memory_region){region.base, before, region.type};
        split[split_count++] = (struct arc_memory_region){image_base, image_size, ARC_LOADED_PROGRAM};
        if (after)
            split[split_count++] = (struct arc_memory_region){(uint32_t)image_end, after, region.type};
        placed = 1;
    }

    return placed && arc_build_memory_map(map, split, split_count);
}

#include "arc.h"

void arc_initialize_spb(struct arc_spb *spb, uint32_t vector_address)
{
    *spb = (struct arc_spb){
        .signature = ARC_SPB_SIGNATURE,
        .length = sizeof(*spb),
        .version = 1,
        .revision = 2,
        .firmware_vector_length = ARC_VECTOR_SIZE,
        .firmware_vector = vector_address,
    };
}

int arc_build_memory_map(struct arc_memory_map *map,
                         const struct arc_memory_region *regions, uint32_t count)
{
    const uint32_t address_space_pages = UINT32_MAX / ARC_PAGE_SIZE + 1u;
    uint32_t previous_end = 0;

    /* Publish the descriptors only when every input region is valid. */
    map->count = 0;
    if (count > ARC_MAX_MEMORY_REGIONS || (count && !regions))
        return 0;

    for (uint32_t i = 0; i < count; ++i) {
        const struct arc_memory_region *region = &regions[i];
        const uint32_t first_page = region->base / ARC_PAGE_SIZE;
        const uint32_t page_count = region->size / ARC_PAGE_SIZE;

        if ((region->base | region->size) & (ARC_PAGE_SIZE - 1u))
            return 0;
        if (!page_count || first_page < previous_end ||
            page_count > address_space_pages - first_page ||
            (uint32_t)region->type > ARC_FREE_CONTIGUOUS)
            return 0;

        map->descriptors[i] = (struct arc_memory_descriptor){region->type, first_page, page_count};
        previous_end = first_page + page_count;
    }

    map->count = count;
    return 1;
}

const struct arc_memory_descriptor *arc_next_memory_descriptor(
    const struct arc_memory_map *map, const struct arc_memory_descriptor *current)
{
    if (!current)
        return map->count ? &map->descriptors[0] : NULL;

    for (uint32_t i = 0; i + 1 < map->count; ++i) {
        if (current == &map->descriptors[i])
            return &map->descriptors[i + 1];
    }
    return NULL;
}

int32_t arc_console_write(arc_console_sink_fn sink, uint32_t fd, const void *buffer,
                          uint32_t length, uint32_t *written)
{
    if (!written)
        return ARC_EINVAL;

    *written = 0;
    if (fd != 1)
        return ARC_EBADF;
    if (!length)
        return ARC_SUCCESS;
    if (!buffer || !sink)
        return ARC_EINVAL;

    const uint32_t sent = sink(buffer, length);
    *written = sent <= length ? sent : 0;
    return sent == length ? ARC_SUCCESS : ARC_EIO;
}

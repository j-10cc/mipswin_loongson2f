#ifndef LOONGSON_ARC_ECOFF_H
#define LOONGSON_ARC_ECOFF_H

#include <stdint.h>

/* Return ARC_SUCCESS only after filling all count bytes. */
typedef int32_t (*arc_ecoff_read_at)(void *context, uint32_t offset, void *buffer, uint32_t count);

struct arc_ecoff_image {
    uint32_t entry;
    uint32_t virtual_start;
    uint32_t virtual_end;
};

/* Inspect only headers. virtual_end is exclusive and includes declared padding. */
int32_t arc_ecoff_inspect(arc_ecoff_read_at read_at, void *context, uint32_t file_size,
                          struct arc_ecoff_image *image);

/* Validate headers and the RAM window, then load sections. The source must stay stable.
 * On failure image stays zero and a transfer error may leave bytes in the reserved RAM.
 */
int32_t arc_ecoff_load(arc_ecoff_read_at read_at, void *context, uint32_t file_size,
                       uint8_t *ram, uint32_t ram_virtual_base, uint32_t ram_size,
                       struct arc_ecoff_image *image);

#endif

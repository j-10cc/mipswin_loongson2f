#ifndef LOONGSON_ARC_H
#define LOONGSON_ARC_H

#include <stddef.h>
#include <stdint.h>

#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error This ARC layout requires a little-endian target.
#endif

#define ARC_SPB_PHYSICAL 0x00001000u
#define ARC_SPB_ADDRESS 0x80001000u
#define ARC_SPB_SIGNATURE 0x53435241u
#define ARC_PAGE_SIZE 4096u
#define ARC_VECTOR_SIZE 0x94u
#define ARC_MAX_MEMORY_REGIONS 16u

enum arc_vector_offset {
    ARC_GET_PEER = 0x24,
    ARC_GET_CHILD = 0x28,
    ARC_GET_PARENT = 0x2c,
    ARC_GET_CONFIGURATION_DATA = 0x30,
    ARC_GET_COMPONENT = 0x3c,
    ARC_GET_SYSTEM_ID = 0x44,
    ARC_GET_MEMORY_DESCRIPTOR = 0x48,
    ARC_GET_RELATIVE_TIME = 0x54,
    ARC_GET_DIRECTORY_ENTRY = 0x58,
    ARC_OPEN = 0x5c,
    ARC_CLOSE = 0x60,
    ARC_READ = 0x64,
    ARC_GET_READ_STATUS = 0x68,
    ARC_WRITE = 0x6c,
    ARC_SEEK = 0x70,
    ARC_GET_ENVIRONMENT_VARIABLE = 0x78,
    ARC_SET_ENVIRONMENT_VARIABLE = 0x7c,
    ARC_GET_FILE_INFORMATION = 0x80,
    ARC_FLUSH_ALL_CACHES = 0x88,
    ARC_GET_DISPLAY_STATUS = 0x90,
};

enum arc_status {
    ARC_SUCCESS = 0,
    ARC_EBADF = 4,
    ARC_EINVAL = 7,
    ARC_EIO = 8,
};

enum arc_memory_type {
    ARC_EXCEPTION_BLOCK = 0,
    ARC_SYSTEM_PARAMETER_BLOCK = 1,
    ARC_FREE_MEMORY = 2,
    ARC_BAD_MEMORY = 3,
    ARC_LOADED_PROGRAM = 4,
    ARC_FIRMWARE_TEMPORARY = 5,
    ARC_FIRMWARE_PERMANENT = 6,
    ARC_FREE_CONTIGUOUS = 7,
};

struct arc_spb {
    uint32_t signature;
    uint32_t length;
    uint16_t version;
    uint16_t revision;
    uint32_t restart_block;
    uint32_t debug_block;
    uint32_t general_exception_vector;
    uint32_t user_tlb_miss_vector;
    uint32_t firmware_vector_length;
    uint32_t firmware_vector;
    uint32_t private_vector_length;
    uint32_t private_vector;
    uint32_t adapter_count;
};

struct arc_firmware_vector {
    uint32_t entries[ARC_VECTOR_SIZE / sizeof(uint32_t)];
};

struct arc_system_id {
    char vendor[8];
    char product[8];
};

struct arc_display_status {
    uint16_t x, y, max_x, max_y;
    uint8_t foreground, background, high_intensity, underscored, reverse_video;
};

struct arc_memory_descriptor {
    uint32_t type;
    uint32_t base_page;
    uint32_t page_count;
};

/* Input regions are physical byte ranges in ascending address order. */
struct arc_memory_region {
    uint32_t base;
    uint32_t size;
    enum arc_memory_type type;
};

struct arc_memory_map {
    uint32_t count;
    struct arc_memory_descriptor descriptors[ARC_MAX_MEMORY_REGIONS];
};

typedef const struct arc_system_id *(*arc_get_system_id_fn)(void);
typedef const struct arc_display_status *(*arc_get_display_status_fn)(uint32_t fd);
typedef const struct arc_memory_descriptor *(*arc_get_memory_descriptor_fn)(
    const struct arc_memory_descriptor *current);

struct arc_component;
struct arc_directory_entry;
struct arc_large_integer;
struct arc_file_information;

typedef const struct arc_component *(*arc_component_relation_fn)(
    const struct arc_component *component);
typedef const struct arc_component *(*arc_get_component_fn)(const char *path);
typedef int32_t (*arc_get_configuration_data_fn)(void *buffer,
                                                 const struct arc_component *component);
typedef int32_t (*arc_get_directory_entry_fn)(uint32_t fd, struct arc_directory_entry *buffer,
                                              uint32_t length, uint32_t *read);
typedef int32_t (*arc_open_fn)(const char *path, uint32_t mode, uint32_t *fd);
typedef int32_t (*arc_file_id_fn)(uint32_t fd);
typedef int32_t (*arc_read_fn)(uint32_t fd, void *buffer, uint32_t length, uint32_t *read);
typedef int32_t (*arc_write_fn)(uint32_t fd, const void *buffer, uint32_t length,
                               uint32_t *written);
typedef int32_t (*arc_seek_fn)(uint32_t fd, const struct arc_large_integer *position,
                               uint32_t mode);
typedef int32_t (*arc_get_file_information_fn)(uint32_t fd, struct arc_file_information *result);
typedef uint32_t (*arc_console_sink_fn)(const void *buffer, uint32_t length);

void arc_initialize_spb(struct arc_spb *spb, uint32_t vector_address);
int arc_build_memory_map(struct arc_memory_map *map,
                         const struct arc_memory_region *regions, uint32_t count);
const struct arc_memory_descriptor *arc_next_memory_descriptor(
    const struct arc_memory_map *map, const struct arc_memory_descriptor *current);
int32_t arc_console_write(arc_console_sink_fn sink, uint32_t fd, const void *buffer,
                          uint32_t length, uint32_t *written);

_Static_assert(sizeof(struct arc_spb) == 0x30, "ARC SPB without adapter vectors");
_Static_assert(offsetof(struct arc_spb, revision) == 0x0a, "ARC SPB version fields");
_Static_assert(offsetof(struct arc_spb, firmware_vector_length) == 0x1c, "ARC vector length");
_Static_assert(offsetof(struct arc_spb, firmware_vector) == 0x20, "ARC vector address");
_Static_assert(offsetof(struct arc_spb, adapter_count) == 0x2c, "ARC adapter count");
_Static_assert(sizeof(struct arc_firmware_vector) == ARC_VECTOR_SIZE, "ARC vector size");
_Static_assert(sizeof(struct arc_system_id) == 16, "ARC system ID size");
_Static_assert(sizeof(struct arc_memory_descriptor) == 12, "ARC descriptor size");

#endif

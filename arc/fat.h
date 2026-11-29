#ifndef LOONGSON_ARC_FAT_H
#define LOONGSON_ARC_FAT_H

#include "file.h"

#define ARC_FAT_SECTOR_SIZE 512u
#define ARC_FAT_DISK_PATH "multi(0)disk(0)rdisk(0)"
#define ARC_FAT_PARTITION_PATH ARC_FAT_DISK_PATH "partition(1)"
#define ARC_FAT_DEVICE_TYPE 25u
#define ARC_FAT_PRIMARY_PARTITIONS 4u
#define ARC_FAT_MAX_PARTITIONS 32u
#define ARC_FAT_SHORT_NAME_CAPACITY 13u

/* A successful callback fills one 512-byte sector from the MBR disk. */
typedef int32_t (*arc_fat_sector_read_fn)(void *context, uint32_t lba, uint8_t *sector);

struct arc_fat_partition {
    uint32_t start;
    uint32_t sectors;
    uint32_t fat_lba;
    uint32_t root_lba;
    uint32_t data_lba;
    uint32_t root_entries;
    uint32_t cluster_count;
    uint8_t sectors_per_cluster;
    uint8_t mbr_type;
};

struct arc_fat_slot {
    uint64_t size;
    uint64_t position;
    uint32_t start_lba;
    uint32_t cluster_index;
    uint16_t first_cluster;
    uint16_t current_cluster;
    uint8_t partition;
    uint8_t kind;
    uint8_t attributes;
    uint8_t name_length;
    char name[ARC_FAT_SHORT_NAME_CAPACITY];
};

/* Caller-owned, single-threaded service. The backing disk is immutable while open. */
struct arc_fat_file_system {
    arc_fat_sector_read_fn read_sector;
    void *sector_context;
    uint32_t sector_count;
    uint32_t cached_fat_lba;
    struct arc_fat_partition partitions[ARC_FAT_MAX_PARTITIONS];
    struct arc_fat_slot slots[ARC_FILE_MAX_OPEN];
    _Alignas(4) uint8_t sector[ARC_FAT_SECTOR_SIZE];
    _Alignas(4) uint8_t fat_sector[ARC_FAT_SECTOR_SIZE];
};

int32_t arc_fat_init(struct arc_fat_file_system *fs, arc_fat_sector_read_fn read_sector,
                     void *context, uint32_t sector_count);
int32_t arc_fat_open(struct arc_fat_file_system *fs, const char *path, uint32_t mode,
                     uint32_t *fd);
int32_t arc_fat_open_disk(struct arc_fat_file_system *fs, const char *path, uint32_t mode,
                          uint32_t *fd, uint32_t disk);
int32_t arc_fat_close(struct arc_fat_file_system *fs, uint32_t fd);
int32_t arc_fat_read(struct arc_fat_file_system *fs, uint32_t fd, void *buffer,
                     uint32_t count, uint32_t *read);
int32_t arc_fat_seek(struct arc_fat_file_system *fs, uint32_t fd,
                     const struct arc_large_integer *position, uint32_t mode);
int32_t arc_fat_get_read_status(struct arc_fat_file_system *fs, uint32_t fd);
int32_t arc_fat_get_information(struct arc_fat_file_system *fs, uint32_t fd,
                                struct arc_file_information *result);
int32_t arc_fat_write(struct arc_fat_file_system *fs, uint32_t fd, const void *buffer,
                      uint32_t count, uint32_t *written);

#endif

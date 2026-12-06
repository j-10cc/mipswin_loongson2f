#ifndef LOONGSON_ARC_FILE_H
#define LOONGSON_ARC_FILE_H

#include "arc.h"

#define ARC_CD_PATH "scsi(0)cdrom(6)fdisk(0)"
#define ARC_SECTOR_SIZE 2048u
#define ARC_FILE_FIRST_ID 2u
#define ARC_FILE_MAX_OPEN 20u
#define ARC_FILE_NAME_CAPACITY 32u

/* ARC 1.22 Table 4-1, extending the common values in arc.h. */
enum arc_file_status {
    ARC_EACCES = 2,
    ARC_EAGAIN = 3,
    ARC_EISDIR = 9,
    ARC_EMFILE = 10,
    ARC_ENAMETOOLONG = 12,
    ARC_ENODEV = 13,
    ARC_ENOENT = 14,
    ARC_ENOSPC = 16,
    ARC_ENOTDIR = 18,
    ARC_ENXIO = 20,
    ARC_EROFS = 21,
};

enum arc_open_mode {
    ARC_OPEN_READ_ONLY = 0,
    ARC_OPEN_WRITE_ONLY = 1,
    ARC_OPEN_READ_WRITE = 2,
    ARC_CREATE_WRITE_ONLY = 3,
    ARC_CREATE_READ_WRITE = 4,
    ARC_SUPERSEDE_WRITE_ONLY = 5,
    ARC_SUPERSEDE_READ_WRITE = 6,
    ARC_OPEN_DIRECTORY = 7,
    ARC_CREATE_DIRECTORY = 8,
};

enum arc_seek_mode {
    ARC_SEEK_ABSOLUTE = 0,
    ARC_SEEK_RELATIVE = 1,
};

enum arc_file_attribute {
    ARC_FILE_READ_ONLY = 1,
    ARC_FILE_HIDDEN = 2,
    ARC_FILE_DIRECTORY = 16,
};

/* FloppyDiskPeripheral is the fdisk leaf in the profile's ARC CD path. */
#define ARC_FILE_DEVICE_TYPE 26u

struct arc_large_integer {
    uint32_t low_part;
    int32_t high_part;
};

struct arc_file_information {
    struct arc_large_integer starting_address;
    struct arc_large_integer ending_address;
    struct arc_large_integer current_address;
    uint32_t type;
    uint32_t file_name_length;
    uint8_t attributes;
    char file_name[ARC_FILE_NAME_CAPACITY];
};

/* ARC 1.22 Definition 4-24. String bytes start at the first filename word. */
struct arc_directory_entry {
    uint32_t file_name_length;
    uint32_t file_attribute;
    uint32_t file_name[ARC_FILE_NAME_CAPACITY];
};

/* A successful callback fills exactly one 2048-byte sector with raw ISO data. */
typedef int32_t (*arc_sector_read_fn)(void *context, uint32_t lba, uint8_t *sector);

struct arc_iso_extent {
    uint32_t lba;
    uint32_t length;
};

struct arc_file_slot {
    uint64_t length;
    uint64_t position;
    uint32_t first_lba;
    uint8_t attributes;
    uint8_t name_length;
    uint8_t raw_device;
    char name[ARC_FILE_NAME_CAPACITY];
};

/* Caller-owned storage. Initialize before using the single-threaded service. */
struct arc_file_system {
    arc_sector_read_fn read_sector;
    void *sector_context;
    uint32_t sector_count;
    struct arc_iso_extent root;
    struct arc_file_slot slots[ARC_FILE_MAX_OPEN];
    _Alignas(4) uint8_t sector[ARC_SECTOR_SIZE];
};

int32_t arc_file_init(struct arc_file_system *fs, arc_sector_read_fn read_sector,
                      void *context, uint32_t sector_count);
int32_t arc_file_open(struct arc_file_system *fs, const char *path, uint32_t mode,
                      uint32_t *fd);
int32_t arc_file_close(struct arc_file_system *fs, uint32_t fd);
int32_t arc_file_read(struct arc_file_system *fs, uint32_t fd, void *buffer,
                      uint32_t count, uint32_t *read);
int32_t arc_file_seek(struct arc_file_system *fs, uint32_t fd,
                      const struct arc_large_integer *position, uint32_t mode);
int32_t arc_file_get_read_status(struct arc_file_system *fs, uint32_t fd);
int32_t arc_file_get_information(struct arc_file_system *fs, uint32_t fd,
                                 struct arc_file_information *result);
int32_t arc_file_get_directory_entry(struct arc_file_system *fs, uint32_t fd,
                                     struct arc_directory_entry *buffer, uint32_t count,
                                     uint32_t *read);
int32_t arc_file_write(struct arc_file_system *fs, uint32_t fd, const void *buffer,
                       uint32_t count, uint32_t *written);

_Static_assert(sizeof(struct arc_large_integer) == 8, "ARC LARGEINTEGER size");
_Static_assert(offsetof(struct arc_file_information, attributes) == 32, "ARC file attributes");
_Static_assert(offsetof(struct arc_file_information, file_name) == 33, "ARC file name");
_Static_assert(sizeof(struct arc_file_information) == 68, "ARC FILEINFORMATION size");
_Static_assert(offsetof(struct arc_directory_entry, file_name) == 8, "ARC directory name");
_Static_assert(sizeof(struct arc_directory_entry) == 136, "ARC DIRECTORYENTRY size");

#endif

#include "fat.h"

#include <stdbool.h>

#define MBR_PARTITION_TABLE 446u
#define MBR_ENTRY_SIZE 16u
#define FAT_DIRECTORY_ENTRY_SIZE 32u
#define FAT_ENTRIES_PER_SECTOR (ARC_FAT_SECTOR_SIZE / FAT_DIRECTORY_ENTRY_SIZE)
#define FAT_SHORT_NAME_LENGTH 11u
#define FAT_DIRECTORY 0x10u
#define FAT_VOLUME_LABEL 0x08u
#define FAT_ARCHIVE 0x20u
#define FAT16_RESERVED 0xfff0u
#define FAT16_EOF 0xfff8u
#define FAT_PATH_LIMIT 255u
#define ARC_SYSTEM_FILE 4u
#define ARC_ARCHIVE_FILE 8u

enum fat_handle_kind {
    HANDLE_DISK = 1,
    HANDLE_PARTITION,
    HANDLE_FILE,
};

struct fat_directory_entry {
    uint8_t name[FAT_SHORT_NAME_LENGTH];
    uint8_t attributes;
    uint16_t first_cluster;
    uint32_t size;
};

static uint32_t little16(const uint8_t *bytes)
{
    return bytes[0] | ((uint32_t)bytes[1] << 8);
}

static uint32_t little32(const uint8_t *bytes)
{
    return little16(bytes) | (little16(bytes + 2) << 16);
}

static bool has_boot_signature(const uint8_t *sector)
{
    return sector[510] == 0x55 && sector[511] == 0xaa;
}

static int32_t read_disk(struct arc_fat_file_system *fs, uint32_t lba, uint8_t *sector)
{
    if (lba >= fs->sector_count)
        return ARC_EIO;
    return fs->read_sector(fs->sector_context, lba, sector);
}

static bool extended_type(uint8_t type)
{
    return type == 0x05 || type == 0x0f || type == 0x85;
}

static int32_t read_logical_partitions(struct arc_fat_file_system *fs,
                                       arc_fat_sector_read_fn read_sector, void *context,
                                       uint32_t base, uint32_t sectors, uint32_t index)
{
    const uint32_t limit = base + sectors;
    uint32_t ebr = base;
    while (index < ARC_FAT_MAX_PARTITIONS) {
        int32_t status = read_sector(context, ebr, fs->sector);
        if (status != ARC_SUCCESS)
            return status;
        if (!has_boot_signature(fs->sector))
            return ARC_EIO;

        const uint8_t *volume = fs->sector + MBR_PARTITION_TABLE;
        const uint8_t *link = volume + MBR_ENTRY_SIZE;
        const uint32_t offset = little32(volume + 8);
        const uint32_t count = little32(volume + 12);
        const uint32_t next_offset = little32(link + 8);
        const uint32_t next_count = little32(link + 12);
        const uint8_t type = volume[4];
        if ((volume[0] != 0 && volume[0] != 0x80) || !type || extended_type(type) ||
            !offset || offset >= limit - ebr || !count || count > limit - ebr - offset)
            return ARC_EIO;
        const uint32_t start = ebr + offset;
        fs->partitions[index++] = (struct arc_fat_partition){
            .start = start, .sectors = count, .mbr_type = type,
        };

        if (!link[4] && !next_offset && !next_count)
            return ARC_SUCCESS;
        if (link[0] || !extended_type(link[4]) || next_offset >= sectors ||
            !next_count || next_count > sectors - next_offset || base + next_offset < start + count)
            return ARC_EIO;
        ebr = base + next_offset;
    }
    return ARC_EIO;
}

int32_t arc_fat_init(struct arc_fat_file_system *fs, arc_fat_sector_read_fn read_sector,
                     void *context, uint32_t sector_count)
{
    if (fs == NULL)
        return ARC_EINVAL;
    fs->read_sector = NULL;
    fs->cached_fat_lba = UINT32_MAX;
    for (uint32_t index = 0; index < ARC_FILE_MAX_OPEN; ++index)
        fs->slots[index].kind = 0;
    if (read_sector == NULL || sector_count == 0)
        return ARC_ENXIO;

    int32_t status = read_sector(context, 0, fs->sector);
    if (status != ARC_SUCCESS)
        return status;
    if (!has_boot_signature(fs->sector))
        return ARC_EIO;

    uint32_t container = ARC_FAT_PRIMARY_PARTITIONS;
    for (uint32_t index = 0; index < ARC_FAT_MAX_PARTITIONS; ++index)
        fs->partitions[index] = (struct arc_fat_partition){0};
    for (uint32_t index = 0; index < ARC_FAT_PRIMARY_PARTITIONS; ++index) {
        const uint8_t *entry = fs->sector + MBR_PARTITION_TABLE + index * MBR_ENTRY_SIZE;
        struct arc_fat_partition *partition = &fs->partitions[index];
        uint32_t start = little32(entry + 8);
        uint32_t sectors = little32(entry + 12);
        uint8_t type = entry[4];

        if (type == 0 && sectors == 0)
            continue;
        if ((entry[0] != 0 && entry[0] != 0x80) || !type || !sectors
            || !start || start >= sector_count || sectors > sector_count - start)
            return ARC_EIO;

        for (uint32_t prior = 0; prior < index; ++prior) {
            const struct arc_fat_partition *other = &fs->partitions[prior];
            if (other->sectors && start < other->start + other->sectors && other->start < start + sectors)
                return ARC_EIO;
        }
        partition->start = start;
        partition->sectors = sectors;
        partition->mbr_type = type;
        if (extended_type(type)) {
            if (container < ARC_FAT_PRIMARY_PARTITIONS)
                return ARC_EIO;
            container = index;
        }
    }

    if (container < ARC_FAT_PRIMARY_PARTITIONS) {
        const struct arc_fat_partition extended = fs->partitions[container];
        uint32_t count = 0;
        for (uint32_t index = 0; index < ARC_FAT_PRIMARY_PARTITIONS; ++index) {
            if (index != container && fs->partitions[index].sectors)
                fs->partitions[count++] = fs->partitions[index];
        }
        for (uint32_t index = count; index < ARC_FAT_PRIMARY_PARTITIONS; ++index)
            fs->partitions[index].sectors = 0;
        status = read_logical_partitions(fs, read_sector, context, extended.start, extended.sectors, count);
        if (status != ARC_SUCCESS)
            return status;
    }

    fs->sector_context = context;
    fs->sector_count = sector_count;
    fs->read_sector = read_sector;
    return ARC_SUCCESS;
}

static int32_t mount_fat16(struct arc_fat_file_system *fs, struct arc_fat_partition *partition)
{
    if (partition->cluster_count)
        return ARC_SUCCESS;
    if (partition->mbr_type != 0x04 && partition->mbr_type != 0x06 && partition->mbr_type != 0x0e)
        return ARC_ENODEV;

    int32_t status = read_disk(fs, partition->start, fs->sector);
    if (status != ARC_SUCCESS)
        return status;
    const uint8_t *bpb = fs->sector;
    uint32_t reserved = little16(bpb + 14);
    uint32_t fat_count = bpb[16];
    uint32_t root_entries = little16(bpb + 17);
    uint32_t tot16 = little16(bpb + 19);
    uint32_t fat_sectors = little16(bpb + 22);
    uint32_t tot32 = little32(bpb + 32);
    uint32_t spc = bpb[13];
    if (!has_boot_signature(bpb) || little16(bpb + 11) != ARC_FAT_SECTOR_SIZE
        || !spc || (spc & (spc - 1)) || !reserved || !fat_count || !fat_sectors || !root_entries
        || (tot16 == 0) == (tot32 == 0))
        return ARC_EIO;

    uint32_t total_sectors = tot16 ? tot16 : tot32;
    uint32_t root_sectors = (root_entries + FAT_ENTRIES_PER_SECTOR - 1) / FAT_ENTRIES_PER_SECTOR;
    uint32_t root_offset = reserved + fat_count * fat_sectors;
    uint32_t data_offset = root_offset + root_sectors;
    if (total_sectors > partition->sectors || data_offset >= total_sectors)
        return ARC_EIO;

    /* Cluster count is authoritative for FAT type, even if the BPB contains a label. */
    uint32_t clusters = (total_sectors - data_offset) / spc;
    if (clusters < 4085u || clusters >= 65525u || clusters + 2u > fat_sectors * (ARC_FAT_SECTOR_SIZE / 2u))
        return ARC_EIO;

    partition->fat_lba = partition->start + reserved;
    partition->root_lba = partition->start + root_offset;
    partition->data_lba = partition->start + data_offset;
    partition->root_entries = root_entries;
    partition->sectors_per_cluster = (uint8_t)spc;
    partition->cluster_count = clusters;
    return ARC_SUCCESS;
}

static bool is_data_cluster(const struct arc_fat_partition *part, uint16_t cluster)
{
    return cluster >= 2 && cluster < FAT16_RESERVED && cluster - 2u < part->cluster_count;
}

static uint32_t data_lba(const struct arc_fat_partition *part, uint16_t cluster)
{
    return part->data_lba + (cluster - 2u) * part->sectors_per_cluster;
}

static int32_t fat_link(struct arc_fat_file_system *fs, const struct arc_fat_partition *part,
                        uint16_t cluster, uint16_t *next)
{
    if (!is_data_cluster(part, cluster))
        return ARC_EIO;

    uint32_t offset = (uint32_t)cluster * 2u;
    uint32_t lba = part->fat_lba + offset / ARC_FAT_SECTOR_SIZE;
    if (fs->cached_fat_lba != lba) {
        fs->cached_fat_lba = UINT32_MAX;
        int32_t status = read_disk(fs, lba, fs->fat_sector);
        if (status != ARC_SUCCESS)
            return status;
        fs->cached_fat_lba = lba;
    }
    uint16_t value = (uint16_t)little16(fs->fat_sector + offset % ARC_FAT_SECTOR_SIZE);
    if (value < FAT16_EOF && !is_data_cluster(part, value))
        return ARC_EIO;
    *next = value;
    return ARC_SUCCESS;
}

/* Directories have unknown length. Files must end at the size-implied cluster. */
static int32_t validate_chain(struct arc_fat_file_system *fs, const struct arc_fat_partition *part,
                              uint16_t cluster, uint32_t expected_clusters)
{
    if (expected_clusters > part->cluster_count)
        return ARC_EIO;

    uint16_t checkpoint = cluster;
    uint32_t span = 1;
    uint32_t steps = 0;
    uint32_t max_clusters = expected_clusters ? expected_clusters : part->cluster_count;
    for (uint32_t seen = 1; seen <= max_clusters; ++seen) {
        uint16_t next;
        int32_t status = fat_link(fs, part, cluster, &next);
        if (status != ARC_SUCCESS)
            return status;
        if (next >= FAT16_EOF)
            return !expected_clusters || seen == expected_clusters ? ARC_SUCCESS : ARC_EIO;
        if (next == checkpoint)
            return ARC_EIO;

        /* Detect cycles during the single forward traversal, without a visited bitmap. */
        if (++steps == span) {
            checkpoint = next;
            span *= 2u;
            steps = 0;
        }
        cluster = next;
    }
    return ARC_EIO;
}

static uint8_t ascii_upper(uint8_t character)
{
    if (character >= 'a' && character <= 'z')
        return character - ('a' - 'A');
    return character;
}

static bool has_prefix(const char *text, const char *prefix)
{
    while (*prefix) {
        if (ascii_upper((uint8_t)*text) != ascii_upper((uint8_t)*prefix))
            return false;
        ++text;
        ++prefix;
    }
    return true;
}

static bool is_separator(char character)
{
    return character == '\\' || character == '/';
}

static int32_t parse_arc_path(const char **path, uint32_t disk, uint32_t *partition)
{
    char prefix[] = ARC_FAT_DISK_PATH;
    if (disk > 9)
        return ARC_EINVAL;
    prefix[sizeof(prefix) - 3] = (char)('0' + disk);
    if (!has_prefix(*path, prefix))
        return ARC_ENODEV;
    const char *suffix = *path + sizeof(ARC_FAT_DISK_PATH) - 1;
    *partition = 0;
    if (*suffix) {
        if (!has_prefix(suffix, "partition("))
            return ARC_ENODEV;
        suffix += sizeof("partition(") - 1;
        if (*suffix < '0' || *suffix > '9')
            return ARC_EINVAL;
        uint32_t digits = 0;
        while (*suffix >= '0' && *suffix <= '9') {
            if (++digits > FAT_PATH_LIMIT || *partition > ARC_FAT_MAX_PARTITIONS)
                return ARC_ENOENT;
            *partition = *partition * 10u + (uint32_t)(*suffix++ - '0');
        }
        if (*suffix++ != ')' || (*suffix && !is_separator(*suffix)))
            return ARC_EINVAL;
        if (*partition > ARC_FAT_MAX_PARTITIONS || (!*partition && *suffix))
            return ARC_ENOENT;
    }
    *path = suffix;
    return ARC_SUCCESS;
}

static bool bad_short_character(uint8_t character)
{
    static const char prohibited[] = "\"*+,/:;<=>?[\\]|";
    if (character < 0x21 || character > 0x7e)
        return true;
    for (uint32_t index = 0; index < sizeof(prohibited) - 1; ++index) {
        if (character == (uint8_t)prohibited[index])
            return true;
    }
    return false;
}

static int32_t short_name(const char **path, uint8_t name[FAT_SHORT_NAME_LENGTH])
{
    uint32_t position = 0;
    uint32_t end = 8;
    for (uint32_t index = 0; index < FAT_SHORT_NAME_LENGTH; ++index)
        name[index] = ' ';

    while (**path && !is_separator(**path)) {
        uint8_t character = (uint8_t)*(*path)++;
        if (character == '.') {
            if (!position || end != 8)
                return ARC_EINVAL;
            position = 8;
            end = FAT_SHORT_NAME_LENGTH;
            continue;
        }
        if (bad_short_character(character))
            return ARC_EINVAL;
        if (position == end)
            return ARC_ENAMETOOLONG;
        name[position++] = ascii_upper(character);
    }
    return position == 0 || (position == 8 && end == FAT_SHORT_NAME_LENGTH) ? ARC_EINVAL : ARC_SUCCESS;
}

static bool record_matches(const uint8_t *record, const uint8_t name[FAT_SHORT_NAME_LENGTH])
{
    if (record[0] == 0xe5 || (record[11] & FAT_VOLUME_LABEL))
        return false;
    for (uint32_t index = 0; index < FAT_SHORT_NAME_LENGTH; ++index) {
        if (ascii_upper(record[index]) != name[index])
            return false;
    }
    return true;
}

static int32_t find_entry(struct arc_fat_file_system *fs, const struct arc_fat_partition *part,
                          uint16_t directory, const uint8_t name[FAT_SHORT_NAME_LENGTH],
                          struct fat_directory_entry *result)
{
    uint32_t entries = part->root_entries;
    uint32_t sector = part->root_lba;
    if (directory) {
        int32_t status = validate_chain(fs, part, directory, 0);
        if (status != ARC_SUCCESS)
            return status;
        entries = part->sectors_per_cluster * FAT_ENTRIES_PER_SECTOR;
        sector = data_lba(part, directory);
    }

    for (;;) {
        int32_t status = read_disk(fs, sector++, fs->sector);
        if (status != ARC_SUCCESS)
            return status;

        uint32_t in_sector = entries < FAT_ENTRIES_PER_SECTOR ? entries : FAT_ENTRIES_PER_SECTOR;
        for (uint32_t index = 0; index < in_sector; ++index) {
            const uint8_t *record = fs->sector + index * FAT_DIRECTORY_ENTRY_SIZE;
            if (!record[0])
                return ARC_ENOENT;
            if (!record_matches(record, name))
                continue;
            for (uint32_t byte = 0; byte < FAT_SHORT_NAME_LENGTH; ++byte)
                result->name[byte] = record[byte];
            result->attributes = record[11];
            result->first_cluster = (uint16_t)little16(record + 26);
            result->size = little32(record + 28);
            return ARC_SUCCESS;
        }
        entries -= in_sector;
        if (entries)
            continue;
        if (!directory)
            return ARC_ENOENT;

        status = fat_link(fs, part, directory, &directory);
        if (status != ARC_SUCCESS)
            return status;
        if (directory >= FAT16_EOF)
            return ARC_ENOENT;
        sector = data_lba(part, directory);
        entries = part->sectors_per_cluster * FAT_ENTRIES_PER_SECTOR;
    }
}

static void set_file_name(struct arc_fat_slot *slot, const uint8_t name[FAT_SHORT_NAME_LENGTH])
{
    uint8_t length = 0;
    for (uint32_t index = 0; index < 8 && name[index] != ' '; ++index)
        slot->name[length++] = (char)name[index];
    if (name[8] != ' ') {
        slot->name[length++] = '.';
        for (uint32_t index = 8; index < FAT_SHORT_NAME_LENGTH && name[index] != ' '; ++index)
            slot->name[length++] = (char)name[index];
    }
    slot->name[length] = '\0';
    slot->name_length = length;
}

static int32_t open_file(struct arc_fat_file_system *fs, struct arc_fat_partition *part,
                         const char *path, struct arc_fat_slot *slot)
{
    if (!*path)
        return ARC_EISDIR;
    for (uint32_t index = 0; path[index]; ++index) {
        if (index == FAT_PATH_LIMIT)
            return ARC_ENAMETOOLONG;
    }

    int32_t status = mount_fat16(fs, part);
    if (status != ARC_SUCCESS)
        return status;
    struct fat_directory_entry entry;
    uint16_t directory = 0;
    for (;;) {
        uint8_t name[FAT_SHORT_NAME_LENGTH];
        status = short_name(&path, name);
        if (status != ARC_SUCCESS)
            return status;
        status = find_entry(fs, part, directory, name, &entry);
        if (status != ARC_SUCCESS)
            return status;
        if (!*path)
            break;
        if (!(entry.attributes & FAT_DIRECTORY))
            return ARC_ENOTDIR;
        if (!entry.first_cluster)
            return ARC_EIO;
        directory = entry.first_cluster;
        if (!*++path)
            return ARC_EISDIR;
    }
    if (entry.attributes & FAT_DIRECTORY)
        return ARC_EISDIR;

    if (entry.size) {
        uint32_t cluster_bytes = part->sectors_per_cluster * ARC_FAT_SECTOR_SIZE;
        uint32_t clusters = ((entry.size - 1) / cluster_bytes) + 1;
        status = validate_chain(fs, part, entry.first_cluster, clusters);
        if (status != ARC_SUCCESS)
            return status;
    } else if (entry.first_cluster) {
        return ARC_EIO;
    }

    slot->size = entry.size;
    slot->first_cluster = entry.first_cluster;
    slot->current_cluster = entry.first_cluster;
    slot->cluster_index = 0;
    /* FAT and ARC use the same hidden/system masks, but different archive masks. */
    slot->attributes = ARC_FILE_READ_ONLY | (entry.attributes & (ARC_FILE_HIDDEN | ARC_SYSTEM_FILE));
    if (entry.attributes & FAT_ARCHIVE)
        slot->attributes |= ARC_ARCHIVE_FILE;
    set_file_name(slot, entry.name);
    slot->kind = HANDLE_FILE;
    return ARC_SUCCESS;
}

int32_t arc_fat_open_disk(struct arc_fat_file_system *fs, const char *path, uint32_t mode,
                          uint32_t *fd, uint32_t disk)
{
    if (fs == NULL || path == NULL || fd == NULL)
        return ARC_EINVAL;
    uint32_t partition_number;
    int32_t status = parse_arc_path(&path, disk, &partition_number);
    if (status != ARC_SUCCESS)
        return status;
    if (mode > ARC_CREATE_DIRECTORY || mode == ARC_OPEN_DIRECTORY)
        return ARC_EINVAL;
    if (fs->read_sector == NULL)
        return ARC_ENXIO;

    struct arc_fat_partition *partition = NULL;
    if (partition_number) {
        partition = &fs->partitions[partition_number - 1];
        if (!partition->sectors)
            return ARC_ENOENT;
    }
    if (mode != ARC_OPEN_READ_ONLY)
        return *path ? ARC_EACCES : ARC_EROFS;

    uint32_t index = 0;
    while (index < ARC_FILE_MAX_OPEN && fs->slots[index].kind)
        ++index;
    if (index == ARC_FILE_MAX_OPEN)
        return ARC_EMFILE;

    struct arc_fat_slot *slot = &fs->slots[index];
    if (*path) {
        status = open_file(fs, partition, path + 1, slot);
        if (status != ARC_SUCCESS)
            return status;
    } else {
        slot->start_lba = partition ? partition->start : 0;
        uint32_t sectors = partition ? partition->sectors : fs->sector_count;
        slot->size = (uint64_t)sectors * ARC_FAT_SECTOR_SIZE;
        slot->name_length = 0;
        slot->attributes = ARC_FILE_READ_ONLY;
        slot->kind = partition ? HANDLE_PARTITION : HANDLE_DISK;
    }
    slot->partition = (uint8_t)partition_number;
    slot->position = 0;
    *fd = ARC_FILE_FIRST_ID + index;
    return ARC_SUCCESS;
}

int32_t arc_fat_open(struct arc_fat_file_system *fs, const char *path, uint32_t mode,
                     uint32_t *fd)
{
    return arc_fat_open_disk(fs, path, mode, fd, 0);
}

static struct arc_fat_slot *get_slot(struct arc_fat_file_system *fs, uint32_t fd)
{
    uint32_t index = fd - ARC_FILE_FIRST_ID;
    if (fs == NULL || fs->read_sector == NULL || index >= ARC_FILE_MAX_OPEN || !fs->slots[index].kind)
        return NULL;
    return &fs->slots[index];
}

int32_t arc_fat_close(struct arc_fat_file_system *fs, uint32_t fd)
{
    struct arc_fat_slot *slot = get_slot(fs, fd);
    if (slot == NULL)
        return ARC_EBADF;
    slot->kind = 0;
    return ARC_SUCCESS;
}

int32_t arc_fat_read(struct arc_fat_file_system *fs, uint32_t fd, void *buffer,
                     uint32_t count, uint32_t *read)
{
    struct arc_fat_slot *slot = get_slot(fs, fd);
    if (read == NULL)
        return ARC_EINVAL;
    *read = 0;
    if (slot == NULL)
        return ARC_EBADF;
    if (count && buffer == NULL)
        return ARC_EINVAL;

    uint8_t *output = buffer;
    uint64_t position = slot->position;
    uint64_t available = slot->size - position;
    if (available < count)
        count = (uint32_t)available;
    const struct arc_fat_partition *part = slot->kind == HANDLE_FILE ? &fs->partitions[slot->partition - 1] : NULL;
    uint32_t cluster_index = 0;
    uint16_t cluster = 0;
    if (part != NULL) {
        cluster_index = slot->cluster_index;
        cluster = slot->current_cluster;
    }

    uint32_t copied = 0;
    int32_t status;
    while (copied < count) {
        uint32_t sector = (uint32_t)(position / ARC_FAT_SECTOR_SIZE);
        uint32_t lba;
        if (part != NULL) {
            uint32_t target = sector / part->sectors_per_cluster;
            if (cluster_index > target) {
                cluster = slot->first_cluster;
                cluster_index = 0;
            }
            while (cluster_index < target) {
                status = fat_link(fs, part, cluster, &cluster);
                if (status != ARC_SUCCESS)
                    goto failed;
                ++cluster_index;
            }
            if (!is_data_cluster(part, cluster)) {
                status = ARC_EIO;
                goto failed;
            }
            lba = data_lba(part, cluster) + sector % part->sectors_per_cluster;
        } else {
            lba = slot->start_lba + sector;
        }

        status = read_disk(fs, lba, fs->sector);
        if (status != ARC_SUCCESS)
            goto failed;

        uint32_t offset = (uint32_t)(position % ARC_FAT_SECTOR_SIZE);
        uint32_t length = ARC_FAT_SECTOR_SIZE - offset;
        if (length > count - copied)
            length = count - copied;
        for (uint32_t index = 0; index < length; ++index)
            output[copied + index] = fs->sector[offset + index];
        position += length;
        copied += length;
    }

    if (part != NULL) {
        slot->current_cluster = cluster;
        slot->cluster_index = cluster_index;
    }
    slot->position = position;
    *read = copied;
    return ARC_SUCCESS;

failed:
    *read = copied;
    return status;
}

int32_t arc_fat_seek(struct arc_fat_file_system *fs, uint32_t fd,
                     const struct arc_large_integer *position, uint32_t mode)
{
    struct arc_fat_slot *slot = get_slot(fs, fd);
    if (slot == NULL)
        return ARC_EBADF;
    if (position == NULL)
        return ARC_EINVAL;

    uint64_t amount = ((uint64_t)(uint32_t)position->high_part << 32) | position->low_part;
    switch (mode) {
    case ARC_SEEK_ABSOLUTE:
        if (amount > slot->size)
            return ARC_EINVAL;
        slot->position = amount;
        break;
    case ARC_SEEK_RELATIVE:
        if (position->high_part < 0) {
            uint64_t distance = 0 - amount;
            if (distance > slot->position)
                return ARC_EINVAL;
            slot->position -= distance;
        } else {
            if (amount > slot->size - slot->position)
                return ARC_EINVAL;
            slot->position += amount;
        }
        break;
    default:
        return ARC_EINVAL;
    }
    return ARC_SUCCESS;
}

int32_t arc_fat_get_read_status(struct arc_fat_file_system *fs, uint32_t fd)
{
    struct arc_fat_slot *slot = get_slot(fs, fd);
    if (slot == NULL)
        return ARC_EBADF;
    if (slot->position == slot->size)
        return ARC_EAGAIN;
    return ARC_SUCCESS;
}

static void set_address(struct arc_large_integer *result, uint64_t address)
{
    result->low_part = (uint32_t)address;
    result->high_part = (int32_t)(address >> 32);
}

int32_t arc_fat_get_information(struct arc_fat_file_system *fs, uint32_t fd,
                                struct arc_file_information *result)
{
    struct arc_fat_slot *slot = get_slot(fs, fd);
    if (slot == NULL)
        return ARC_EBADF;
    if (slot->kind == HANDLE_DISK || result == NULL)
        return ARC_EINVAL;

    uint8_t *bytes = (uint8_t *)result;
    for (uint32_t index = 0; index < sizeof(*result); ++index)
        bytes[index] = 0;
    uint64_t start = slot->kind == HANDLE_PARTITION ? (uint64_t)slot->start_lba * ARC_FAT_SECTOR_SIZE : 0;
    set_address(&result->starting_address, start);
    set_address(&result->ending_address, start + slot->size);
    set_address(&result->current_address, slot->position);
    result->type = ARC_FAT_DEVICE_TYPE;
    result->attributes = slot->attributes;
    result->file_name_length = slot->name_length;
    for (uint32_t index = 0; index < slot->name_length; ++index)
        result->file_name[index] = slot->name[index];
    return ARC_SUCCESS;
}

int32_t arc_fat_write(struct arc_fat_file_system *fs, uint32_t fd, const void *buffer,
                      uint32_t count, uint32_t *written)
{
    (void)buffer;
    if (written == NULL)
        return ARC_EINVAL;
    *written = 0;
    if (get_slot(fs, fd) == NULL)
        return ARC_EBADF;
    if (count)
        return ARC_EROFS;
    return ARC_SUCCESS;
}

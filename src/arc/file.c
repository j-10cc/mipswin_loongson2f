#include "file.h"

#include <stdbool.h>

#define ISO_FIRST_DESCRIPTOR 16u
#define ISO_ROOT_RECORD 156u
#define ISO_RECORD_NAME 33u
#define ISO_DIRECTORY 0x02u
#define ISO_ASSOCIATED_FILE 0x04u
#define ISO_MULTI_EXTENT 0x80u
#define ARC_FILE_PATH_MAX 255u

struct iso_directory_cursor {
    struct arc_iso_extent extent;
    uint32_t position;
    uint32_t loaded_lba;
};

static bool read_both16(const uint8_t *data, uint16_t expected)
{
    uint16_t little = (uint16_t)data[0] | ((uint16_t)data[1] << 8);
    uint16_t big = ((uint16_t)data[2] << 8) | (uint16_t)data[3];

    return little == expected && big == expected;
}

static bool read_both32(const uint8_t *data, uint32_t *value)
{
    uint32_t little = 0;
    uint32_t big = 0;

    for (uint32_t index = 0; index < 4; ++index) {
        little |= (uint32_t)data[index] << (index * 8);
        big = (big << 8) | data[4 + index];
    }
    *value = little;
    return little == big;
}

static bool decode_extent(const uint8_t *record, uint32_t volume_sectors,
                          struct arc_iso_extent *extent)
{
    uint32_t lba, length;

    if ((record[25] & ISO_MULTI_EXTENT) || record[26] || record[27]
        || !read_both16(record + 28, 1)
        || !read_both32(record + 2, &lba) || !read_both32(record + 10, &length))
        return false;

    /* The directory record's LBA precedes any extended-attribute blocks. */
    if (lba > volume_sectors || record[1] > volume_sectors - lba)
        return false;
    lba += record[1];
    uint32_t blocks = length / ARC_SECTOR_SIZE + (length % ARC_SECTOR_SIZE != 0);
    if (blocks > volume_sectors - lba)
        return false;

    extent->lba = lba;
    extent->length = length;
    return true;
}

int32_t arc_file_init(struct arc_file_system *fs, arc_sector_read_fn read_sector,
                      void *context, uint32_t sector_count)
{
    if (fs == NULL)
        return ARC_EINVAL;

    fs->read_sector = NULL;
    for (uint32_t index = 0; index < ARC_FILE_MAX_OPEN; ++index)
        fs->slots[index].attributes = 0;
    if (read_sector == NULL || sector_count <= ISO_FIRST_DESCRIPTOR)
        return ARC_ENXIO;

    for (uint32_t lba = ISO_FIRST_DESCRIPTOR; lba < sector_count; ++lba) {
        uint8_t *descriptor = fs->sector;
        int32_t status = read_sector(context, lba, descriptor);

        if (status != ARC_SUCCESS)
            return status;
        if (descriptor[1] != 'C' || descriptor[2] != 'D' || descriptor[3] != '0'
            || descriptor[4] != '0' || descriptor[5] != '1' || descriptor[6] != 1)
            return ARC_EIO;
        if (descriptor[0] == 255)
            break;
        if (descriptor[0] != 1)
            continue;

        uint32_t volume_sectors;
        const uint8_t *root = descriptor + ISO_ROOT_RECORD;

        if (!read_both32(descriptor + 80, &volume_sectors) || volume_sectors <= lba
            || volume_sectors > sector_count
            || !read_both16(descriptor + 120, 1) || !read_both16(descriptor + 124, 1)
            || !read_both16(descriptor + 128, ARC_SECTOR_SIZE)
            || root[0] != 34 || !(root[25] & ISO_DIRECTORY) || root[32] != 1 || root[33]
            || !decode_extent(root, volume_sectors, &fs->root) || !fs->root.length)
            return ARC_EIO;

        fs->sector_count = volume_sectors;
        fs->sector_context = context;
        fs->read_sector = read_sector;
        return ARC_SUCCESS;
    }
    return ARC_EIO;
}

static uint8_t ascii_upper(uint8_t character)
{
    if (character >= 'a' && character <= 'z')
        return character - ('a' - 'A');
    return character;
}

static bool name_matches(const char *path, const uint8_t *name, uint32_t length)
{
    for (uint32_t index = 0; index < length; ++index) {
        if (ascii_upper((uint8_t)path[index]) != ascii_upper(name[index]))
            return false;
    }
    return true;
}

/* ISO file versions may be omitted from the ARC path. */
static uint32_t unversioned_length(const uint8_t *name, uint32_t length)
{
    uint32_t suffix = length;

    while (suffix && name[suffix - 1] >= '0' && name[suffix - 1] <= '9')
        --suffix;
    if (suffix < 2 || suffix == length || name[suffix - 1] != ';')
        return length;

    uint32_t basename = suffix - 1;
    return name[basename - 1] == '.' ? basename - 1 : basename;
}

static int32_t next_record(struct arc_file_system *fs, struct iso_directory_cursor *cursor,
                           const uint8_t **result)
{
    while (cursor->position < cursor->extent.length) {
        uint32_t lba = cursor->extent.lba + cursor->position / ARC_SECTOR_SIZE;
        uint32_t offset = cursor->position % ARC_SECTOR_SIZE;
        uint32_t available = ARC_SECTOR_SIZE - offset;
        uint32_t remaining = cursor->extent.length - cursor->position;

        if (remaining < available)
            available = remaining;
        if (cursor->loaded_lba != lba) {
            int32_t status = fs->read_sector(fs->sector_context, lba, fs->sector);
            if (status != ARC_SUCCESS)
                return status;
            cursor->loaded_lba = lba;
        }

        const uint8_t *record = fs->sector + offset;
        uint32_t record_bytes = record[0];
        if (!record_bytes) {
            cursor->position += available;
            continue;
        }
        if (record_bytes < ISO_RECORD_NAME + 1 || record_bytes > available)
            return ARC_EIO;

        uint32_t name_bytes = record[32];
        if (!name_bytes || ISO_RECORD_NAME + name_bytes + (name_bytes % 2 == 0) > record_bytes)
            return ARC_EIO;
        cursor->position += record_bytes;

        if ((name_bytes == 1 && record[ISO_RECORD_NAME] < 2) || (record[25] & ISO_ASSOCIATED_FILE))
            continue;
        *result = record;
        return ARC_SUCCESS;
    }
    *result = NULL;
    return ARC_SUCCESS;
}

static int32_t find_record(struct arc_file_system *fs, const struct arc_iso_extent *directory,
                           const char *name, uint32_t length, const uint8_t **match)
{
    struct iso_directory_cursor cursor = {*directory, 0, UINT32_MAX};

    for (;;) {
        int32_t status = next_record(fs, &cursor, match);
        if (status != ARC_SUCCESS)
            return status;
        const uint8_t *record = *match;
        if (record == NULL)
            return ARC_ENOENT;

        uint32_t name_bytes = record[32];
        const uint8_t *iso_name = record + ISO_RECORD_NAME;
        if ((length == name_bytes || length == unversioned_length(iso_name, name_bytes))
            && name_matches(name, iso_name, length))
            return ARC_SUCCESS;
    }
}

static bool is_separator(char character)
{
    return character == '\\' || character == '/';
}

static uint8_t record_attributes(const uint8_t *record)
{
    uint8_t attributes = ARC_FILE_READ_ONLY;

    if (record[25] & ISO_DIRECTORY)
        attributes |= ARC_FILE_DIRECTORY;
    if (record[25] & 1u)
        attributes |= ARC_FILE_HIDDEN;
    return attributes;
}

static int32_t open_iso_path(struct arc_file_system *fs, const char *path, bool open_directory,
                             struct arc_file_slot *slot)
{
    struct arc_iso_extent extent = fs->root;
    uint32_t path_bytes = 0;

    while (path[path_bytes]) {
        if (path_bytes == ARC_FILE_PATH_MAX)
            return ARC_ENAMETOOLONG;
        ++path_bytes;
    }

    const uint8_t *record = NULL;
    while (*path) {
        uint32_t length = 0;
        while (path[length] && !is_separator(path[length]))
            ++length;
        if (!length)
            return ARC_EINVAL;

        int32_t status = find_record(fs, &extent, path, length, &record);
        if (status != ARC_SUCCESS)
            return status;
        if (!decode_extent(record, fs->sector_count, &extent))
            return ARC_EIO;

        if (!path[length])
            break;
        if (!(record[25] & ISO_DIRECTORY))
            return ARC_ENOTDIR;
        path += length + 1;
    }

    uint8_t attributes = record ? record_attributes(record) : ARC_FILE_READ_ONLY | ARC_FILE_DIRECTORY;
    if (open_directory != ((attributes & ARC_FILE_DIRECTORY) != 0))
        return open_directory ? ARC_ENOTDIR : ARC_EISDIR;

    const uint8_t *name = record ? record + ISO_RECORD_NAME : NULL;
    uint32_t name_length = record ? unversioned_length(name, record[32]) : 0;
    if (name_length >= sizeof(slot->name))
        return ARC_ENAMETOOLONG;

    slot->length = extent.length;
    slot->first_lba = extent.lba;
    slot->name_length = (uint8_t)name_length;
    for (uint32_t index = 0; index < name_length; ++index)
        slot->name[index] = (char)name[index];
    slot->name[name_length] = '\0';
    slot->attributes = attributes;
    return ARC_SUCCESS;
}

int32_t arc_file_open(struct arc_file_system *fs, const char *path, uint32_t mode,
                      uint32_t *fd)
{
    static const uint8_t device[] = ARC_CD_PATH;

    if (fs == NULL || path == NULL || fd == NULL)
        return ARC_EINVAL;
    if (!name_matches(path, device, sizeof(device) - 1))
        return ARC_ENODEV;
    path += sizeof(device) - 1;
    if (*path && !is_separator(*path))
        return ARC_ENODEV;
    if (mode > ARC_CREATE_DIRECTORY || (mode == ARC_OPEN_DIRECTORY && !*path))
        return ARC_EINVAL;
    if (mode != ARC_OPEN_READ_ONLY && mode != ARC_OPEN_DIRECTORY)
        return *path ? ARC_EACCES : ARC_EROFS;
    if (fs->read_sector == NULL)
        return ARC_ENXIO;

    uint32_t index = 0;
    while (index < ARC_FILE_MAX_OPEN && fs->slots[index].attributes)
        ++index;
    if (index == ARC_FILE_MAX_OPEN)
        return ARC_EMFILE;

    struct arc_file_slot *slot = &fs->slots[index];
    if (*path) {
        int32_t status = open_iso_path(fs, path + 1, mode == ARC_OPEN_DIRECTORY, slot);
        if (status != ARC_SUCCESS)
            return status;
        slot->raw_device = 0;
    } else {
        slot->length = (uint64_t)fs->sector_count * ARC_SECTOR_SIZE;
        slot->first_lba = 0;
        slot->name_length = 0;
        slot->name[0] = '\0';
        slot->attributes = ARC_FILE_READ_ONLY;
        slot->raw_device = 1;
    }
    slot->position = 0;
    *fd = ARC_FILE_FIRST_ID + index;
    return ARC_SUCCESS;
}

static struct arc_file_slot *get_file_slot(struct arc_file_system *fs, uint32_t fd)
{
    uint32_t index = fd - ARC_FILE_FIRST_ID;

    if (fs == NULL || fs->read_sector == NULL || index >= ARC_FILE_MAX_OPEN || !fs->slots[index].attributes)
        return NULL;
    return &fs->slots[index];
}

int32_t arc_file_close(struct arc_file_system *fs, uint32_t fd)
{
    struct arc_file_slot *slot = get_file_slot(fs, fd);
    if (slot == NULL)
        return ARC_EBADF;
    slot->attributes = 0;
    return ARC_SUCCESS;
}

int32_t arc_file_read(struct arc_file_system *fs, uint32_t fd, void *buffer,
                      uint32_t count, uint32_t *read)
{
    struct arc_file_slot *slot = get_file_slot(fs, fd);
    if (read == NULL)
        return ARC_EINVAL;
    *read = 0;
    if (slot == NULL)
        return ARC_EBADF;
    if (count && buffer == NULL)
        return ARC_EINVAL;
    if (slot->attributes & ARC_FILE_DIRECTORY)
        return count ? ARC_EISDIR : ARC_SUCCESS;

    uint64_t available = slot->length - slot->position;
    if (available < count)
        count = (uint32_t)available;

    uint8_t *output = buffer;
    uint64_t position = slot->position;
    uint32_t copied = 0;
    while (copied < count) {
        uint32_t lba = slot->first_lba + (uint32_t)(position / ARC_SECTOR_SIZE);
        uint32_t offset = (uint32_t)(position % ARC_SECTOR_SIZE);
        uint32_t length = ARC_SECTOR_SIZE - offset;
        if (length > count - copied)
            length = count - copied;

        int32_t status = fs->read_sector(fs->sector_context, lba, fs->sector);
        if (status != ARC_SUCCESS) {
            *read = copied;
            return status;
        }
        for (uint32_t index = 0; index < length; ++index)
            output[copied + index] = fs->sector[offset + index];
        copied += length;
        position += length;
    }

    slot->position = position;
    *read = copied;
    return ARC_SUCCESS;
}

int32_t arc_file_seek(struct arc_file_system *fs, uint32_t fd,
                      const struct arc_large_integer *position, uint32_t mode)
{
    struct arc_file_slot *slot = get_file_slot(fs, fd);
    if (slot == NULL)
        return ARC_EBADF;
    if (position == NULL)
        return ARC_EINVAL;

    uint64_t amount = ((uint64_t)(uint32_t)position->high_part << 32) | position->low_part;
    if ((slot->attributes & ARC_FILE_DIRECTORY) && (mode != ARC_SEEK_ABSOLUTE || amount))
        return ARC_EINVAL;
    switch (mode) {
    case ARC_SEEK_ABSOLUTE:
        if (amount > slot->length)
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
            if (amount > slot->length - slot->position)
                return ARC_EINVAL;
            slot->position += amount;
        }
        break;
    default:
        return ARC_EINVAL;
    }
    return ARC_SUCCESS;
}

int32_t arc_file_get_read_status(struct arc_file_system *fs, uint32_t fd)
{
    struct arc_file_slot *slot = get_file_slot(fs, fd);
    if (slot == NULL)
        return ARC_EBADF;
    if (slot->attributes & ARC_FILE_DIRECTORY)
        return ARC_EISDIR;
    return slot->position < slot->length ? ARC_SUCCESS : ARC_EAGAIN;
}

int32_t arc_file_get_information(struct arc_file_system *fs, uint32_t fd,
                                 struct arc_file_information *result)
{
    struct arc_file_slot *slot = get_file_slot(fs, fd);
    if (slot == NULL)
        return ARC_EBADF;
    if (slot->raw_device || result == NULL)
        return ARC_EINVAL;

    uint8_t *bytes = (uint8_t *)result;
    for (uint32_t index = 0; index < sizeof(*result); ++index)
        bytes[index] = 0;
    result->ending_address.low_part = (uint32_t)slot->length;
    result->ending_address.high_part = (int32_t)(slot->length >> 32);
    result->current_address.low_part = (uint32_t)slot->position;
    result->current_address.high_part = (int32_t)(slot->position >> 32);
    result->type = ARC_FILE_DEVICE_TYPE;
    result->file_name_length = slot->name_length;
    result->attributes = slot->attributes;
    for (uint32_t index = 0; index < slot->name_length; ++index)
        result->file_name[index] = slot->name[index];
    return ARC_SUCCESS;
}

int32_t arc_file_get_directory_entry(struct arc_file_system *fs, uint32_t fd,
                                     struct arc_directory_entry *buffer, uint32_t count,
                                     uint32_t *read)
{
    struct arc_file_slot *slot = get_file_slot(fs, fd);
    if (read == NULL)
        return ARC_EINVAL;
    *read = 0;
    if (slot == NULL || !(slot->attributes & ARC_FILE_DIRECTORY))
        return ARC_EBADF;
    if (count && (buffer == NULL || SIZE_MAX / count < sizeof(*buffer)))
        return ARC_EINVAL;
    if (!count)
        return ARC_SUCCESS;

    struct iso_directory_cursor cursor = {
        {slot->first_lba, (uint32_t)slot->length}, (uint32_t)slot->position, UINT32_MAX,
    };
    while (*read < count) {
        const uint8_t *record;
        int32_t status = next_record(fs, &cursor, &record);
        if (status != ARC_SUCCESS)
            return status;
        if (record == NULL)
            break;

        const uint8_t *name = record + ISO_RECORD_NAME;
        uint32_t length = unversioned_length(name, record[32]);
        char *output = (char *)buffer[*read].file_name;
        if (length >= sizeof(buffer[*read].file_name))
            return ARC_ENAMETOOLONG;
        buffer[*read].file_name_length = length;
        buffer[*read].file_attribute = record_attributes(record);
        for (uint32_t index = 0; index < sizeof(buffer[*read].file_name); ++index)
            output[index] = index < length ? (char)name[index] : '\0';
        ++*read;
    }

    slot->position = cursor.position;
    return *read ? ARC_SUCCESS : ARC_ENOTDIR;
}

int32_t arc_file_write(struct arc_file_system *fs, uint32_t fd, const void *buffer,
                       uint32_t count, uint32_t *written)
{
    (void)buffer;
    if (written == NULL)
        return ARC_EINVAL;
    *written = 0;
    if (get_file_slot(fs, fd) == NULL)
        return ARC_EBADF;
    return count ? ARC_EROFS : ARC_SUCCESS;
}

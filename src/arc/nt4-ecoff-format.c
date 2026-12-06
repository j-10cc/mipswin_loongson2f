/* Standalone ECOFF loader for NT 4.0 SETUPLDR & OSLOADER.EXE (NT4-8089B.ELF).
 * Identical to arc/ecoff.c except it permits non-zero COFF debug line-number
 * fields (s_lnnoptr / s_nlnno) present in NT 4.0's MIPS SETUPLDR and OSLOADER.EXE,
 * while still strictly rejecting unapplied relocations (s_relptr / s_nreloc).
 */
#include "arc.h"
#include "ecoff.h"

#include <stdbool.h>

#define KSEG0_START UINT32_C(0x80000000)
#define KSEG0_END   UINT32_C(0xa0000000)

enum {
    FILE_HEADER_SIZE = 20,
    OPTIONAL_HEADER_SIZE = 56,
    SECTION_HEADER_SIZE = 40,
    SECTION_TABLE_START = FILE_HEADER_SIZE + OPTIONAL_HEADER_SIZE,
    SECTION_NAME_SIZE = 8,
    MAX_SECTIONS = 32,

    MIPS_LITTLE = 0x0162,
    MIPS_LITTLE2 = 0x0166,
    MIPS_LITTLE3 = 0x0142,
    OMAGIC = 0x0107,
    F_RELFLG = 0x0001,
    F_EXEC = 0x0002,
    F_LNNO = 0x0004,
    F_LSYMS = 0x0008,
    F_AR32WR = 0x0100,
    SUPPORTED_FILE_FLAGS = F_RELFLG | F_EXEC | F_LNNO | F_LSYMS | F_AR32WR,
    STYP_TEXT = 0x20,
    STYP_DATA = 0x40,
    STYP_BSS = 0x80,
    STYP_RDATA = 0x100,
    STYP_SDATA = 0x200,
    STYP_SBSS = 0x400,
};

enum segment_type { TEXT, DATA, BSS, SEGMENT_COUNT };

struct range {
    uint32_t start;
    uint32_t end;
};

struct section {
    struct range address;
    struct range file;
    uint8_t name[SECTION_NAME_SIZE];
};

struct plan {
    struct arc_ecoff_image image;
    uint32_t section_count;
    struct section sections[MAX_SECTIONS];
};

static uint16_t le16(const uint8_t *bytes)
{
    return (uint16_t)((uint16_t)bytes[0] | (uint16_t)bytes[1] << 8);
}

static uint32_t le32(const uint8_t *bytes)
{
    return (uint32_t)le16(bytes) | (uint32_t)le16(bytes + 2) << 16;
}

static bool contains(struct range range, uint32_t start, uint32_t size)
{
    return range.start <= start && start <= range.end && size <= range.end - start;
}

static bool intersects(struct range first, struct range second)
{
    return first.start < second.end && second.start < first.end;
}

static bool parse_optional(const uint8_t *optional, struct range segments[SEGMENT_COUNT],
                           struct arc_ecoff_image *image)
{
    if (le16(optional) != OMAGIC)
        return false;

    const struct range kseg0 = {KSEG0_START, KSEG0_END};
    uint32_t image_start = KSEG0_END;
    uint32_t image_end = KSEG0_START;

    for (unsigned int i = 0; i < SEGMENT_COUNT; ++i) {
        const uint32_t size = le32(optional + 4 + 4 * i);
        const uint32_t start = le32(optional + 20 + 4 * i);
        if (size == 0) {
            segments[i] = (struct range){0, 0};
            continue;
        }
        if (!contains(kseg0, start, size))
            return false;
        segments[i] = (struct range){start, start + size};
        for (unsigned int previous = 0; previous < i; ++previous) {
            if (intersects(segments[i], segments[previous]))
                return false;
        }
        if (start < image_start)
            image_start = start;
        if (start + size > image_end)
            image_end = start + size;
    }

    const uint32_t entry = le32(optional + 16);
    if ((entry & 3u) || !contains(segments[TEXT], entry, 4))
        return false;
    *image = (struct arc_ecoff_image){entry, image_start, image_end};
    return true;
}

static bool read_name(uint8_t name[SECTION_NAME_SIZE], const uint8_t *bytes)
{
    if (bytes[0] == '\0')
        return false;
    bool ended = false;
    for (unsigned int i = 0; i < SECTION_NAME_SIZE; ++i) {
        uint8_t value = ended ? 0 : bytes[i];
        if (value > 0x7fu)
            return false;
        name[i] = value;
        ended = value == 0;
    }
    return true;
}

static bool names_equal(const uint8_t first[SECTION_NAME_SIZE],
                        const uint8_t second[SECTION_NAME_SIZE])
{
    for (unsigned int i = 0; i < SECTION_NAME_SIZE; ++i) {
        if (first[i] != second[i])
            return false;
    }
    return true;
}

static bool parse_section(const uint8_t *bytes, const struct range segments[SEGMENT_COUNT],
                          struct range payload, struct section *section, bool *text)
{
    const uint32_t flags = le32(bytes + 36);
    enum segment_type segment;
    switch (flags) {
    case STYP_TEXT:
        segment = TEXT;
        break;
    case STYP_DATA:
    case STYP_RDATA:
    case STYP_SDATA:
        segment = DATA;
        break;
    case STYP_BSS:
    case STYP_SBSS:
        segment = BSS;
        break;
    default:
        return false;
    }

    const uint32_t address = le32(bytes + 12);
    const uint32_t size = le32(bytes + 16);
    const uint32_t raw_offset = le32(bytes + 20);
    /* Reject unapplied relocations (offset 24 / 32), allow COFF line numbers (offset 28 / 34). */
    if (size == 0 || !contains(segments[segment], address, size) ||
        le32(bytes + 24) || le16(bytes + 32) ||
        !read_name(section->name, bytes))
        return false;

    if (segment == BSS) {
        if (raw_offset != 0)
            return false;
        section->file = (struct range){0, 0};
    } else {
        if (!contains(payload, raw_offset, size))
            return false;
        section->file = (struct range){raw_offset, raw_offset + size};
    }
    section->address = (struct range){address, address + size};
    *text = segment == TEXT;
    return true;
}

static int32_t inspect(arc_ecoff_read_at read_at, void *context, uint32_t file_size,
                       struct plan *plan)
{
    uint8_t headers[SECTION_TABLE_START];
    if (!read_at || file_size < sizeof(headers))
        return ARC_EINVAL;

    int32_t status = read_at(context, 0, headers, sizeof(headers));
    if (status != ARC_SUCCESS)
        return status;

    const uint16_t magic = le16(headers);
    const uint16_t flags = le16(headers + 18);
    const uint32_t count = le16(headers + 2);
    const uint32_t table_end = SECTION_TABLE_START + count * SECTION_HEADER_SIZE;
    const uint32_t symbol_offset = le32(headers + 8);
    const uint32_t symbol_count = le32(headers + 12);
    if ((magic != MIPS_LITTLE && magic != MIPS_LITTLE2 && magic != MIPS_LITTLE3) ||
        le16(headers + 16) != OPTIONAL_HEADER_SIZE || !(flags & F_EXEC) ||
        (flags & ~SUPPORTED_FILE_FLAGS) || count == 0 || count > MAX_SECTIONS ||
        table_end > file_size)
        return ARC_EINVAL;
    if (symbol_offset ? symbol_offset < table_end || symbol_offset >= file_size : symbol_count != 0)
        return ARC_EINVAL;

    struct range segments[SEGMENT_COUNT];
    if (!parse_optional(headers + FILE_HEADER_SIZE, segments, &plan->image))
        return ARC_EINVAL;

    const struct range payload = {table_end, symbol_offset ? symbol_offset : file_size};
    bool entry_in_text = false;
    uint8_t header[SECTION_HEADER_SIZE];
    for (uint32_t i = 0; i < count; ++i) {
        status = read_at(context, SECTION_TABLE_START + i * SECTION_HEADER_SIZE, header, sizeof(header));
        if (status != ARC_SUCCESS)
            return status;

        struct section *section = &plan->sections[i];
        bool text;
        if (!parse_section(header, segments, payload, section, &text))
            return ARC_EINVAL;
        for (uint32_t previous = 0; previous < i; ++previous) {
            const struct section *other = &plan->sections[previous];
            if (intersects(section->address, other->address) || intersects(section->file, other->file) ||
                names_equal(section->name, other->name))
                return ARC_EINVAL;
        }
        if (text && contains(section->address, plan->image.entry, 4))
            entry_in_text = true;
    }
    if (!entry_in_text)
        return ARC_EINVAL;
    plan->section_count = count;
    return ARC_SUCCESS;
}

int32_t arc_ecoff_inspect(arc_ecoff_read_at read_at, void *context, uint32_t file_size,
                          struct arc_ecoff_image *image)
{
    if (!image)
        return ARC_EINVAL;
    *image = (struct arc_ecoff_image){0, 0, 0};

    struct plan plan;
    int32_t status = inspect(read_at, context, file_size, &plan);
    if (status == ARC_SUCCESS)
        *image = plan.image;
    return status;
}

int32_t arc_ecoff_load(arc_ecoff_read_at read_at, void *context, uint32_t file_size,
                       uint8_t *ram, uint32_t ram_virtual_base, uint32_t ram_size,
                       struct arc_ecoff_image *image)
{
    if (!image)
        return ARC_EINVAL;
    *image = (struct arc_ecoff_image){0, 0, 0};
    if (!ram || ram_size == 0 || !contains((struct range){KSEG0_START, KSEG0_END},
                                           ram_virtual_base, ram_size))
        return ARC_EINVAL;

    struct plan plan;
    int32_t status = inspect(read_at, context, file_size, &plan);
    if (status != ARC_SUCCESS)
        return status;

    const struct range window = {ram_virtual_base, ram_virtual_base + ram_size};
    if (!contains(window, plan.image.virtual_start, plan.image.virtual_end - plan.image.virtual_start))
        return ARC_EINVAL;

    for (uint32_t i = 0; i < plan.section_count; ++i) {
        const struct section *section = &plan.sections[i];
        const uint32_t length = section->address.end - section->address.start;
        uint8_t *destination = ram + (section->address.start - ram_virtual_base);
        if (section->file.start != 0) {
            status = read_at(context, section->file.start, destination, length);
            if (status != ARC_SUCCESS)
                return status;
        } else {
            for (uint32_t j = 0; j < length; ++j)
                destination[j] = 0;
        }
    }
    *image = plan.image;
    return ARC_SUCCESS;
}

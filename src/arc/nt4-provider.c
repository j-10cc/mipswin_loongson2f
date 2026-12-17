/* Standalone ARC provider for Lemote Yeeloong 8089B Windows NT 4.0 MIPS (NT4-8089B.ELF).
 * Reuses arc/qemu.c without modifying any NT 3.51 files.
 */
#include <stdbool.h>
#include "pmon-native.h"
#include "nt4-kernel-offsets-generated.h"

/* Override NT 3.51 generated constants before qemu.c includes them. */
#define LOONGSON_ARC_LOADED_IMAGE_GENERATED_H
#define ARC_SETUPLDR_VIRTUAL_ENTRY NT4_SETUPLDR_ENTRY
#define ARC_SETUPLDR_PHYSICAL_BASE 0x00600000u
#define ARC_SETUPLDR_PHYSICAL_SIZE NT4_SETUPLDR_PAGE_SPAN
#define ARC_SETUPLDR_BASE_PAGE     0x600u
#define ARC_SETUPLDR_PAGE_COUNT    (NT4_SETUPLDR_PAGE_SPAN >> 12)

#define LOONGSON_ARC_FAT_FIXTURE_GENERATED_H
#define ARC_FAT_FIXTURE_REAL_MEDIA          1u
#define ARC_FAT_FIXTURE_DISK_SECTORS        262144u
#define ARC_FAT_FIXTURE_PARTITION_START_LBA 2048u
#define ARC_FAT_FIXTURE_PARTITION_SECTORS   260096u
#define ARC_FAT_FIXTURE_SETUPLDR_PATH       "\\SETNT4\\SETUPLDR"
#define ARC_FAT_FIXTURE_SETUPLDR_SIZE       NT4_SETUPLDR_SIZE

#define pmon_native_trace(event, detail) ((void)0)
#define select_setup_system_partition nt4_unused_legacy_select_partition
#include "qemu.c"
#undef select_setup_system_partition

static bool match_tag_file(const char *path, const char *expected, unsigned expected_len)
{
    uint32_t fd = 0, got = 0;
    if (arc_fat_open(&files, path, ARC_OPEN_READ_ONLY, &fd) != ARC_SUCCESS)
        return false;
    char buf[32];
    int status = arc_fat_read(&files, fd, buf, expected_len + 1u, &got);
    (void)arc_fat_close(&files, fd);
    if (status != ARC_SUCCESS || got != expected_len)
        return false;
    for (unsigned i = 0; i < expected_len; ++i) {
        if (buf[i] != expected[i])
            return false;
    }
    return true;
}

static bool partition_has_file(unsigned part_num, const char *rel_path)
{
    char path[96];
    static const char prefix[] = ARC_FAT_DISK_PATH "partition(";
    unsigned pos = 0;
    while (prefix[pos]) {
        path[pos] = prefix[pos];
        ++pos;
    }
    if (part_num >= 10u)
        path[pos++] = (char)('0' + part_num / 10u);
    path[pos++] = (char)('0' + part_num % 10u);
    path[pos++] = ')';
    unsigned r = 0;
    while (rel_path[r] && pos + 1u < sizeof(path))
        path[pos++] = rel_path[r++];
    path[pos] = '\0';

    uint32_t fd = 0;
    if (arc_fat_open(&files, path, ARC_OPEN_READ_ONLY, &fd) != ARC_SUCCESS)
        return false;
    (void)arc_fat_close(&files, fd);
    return true;
}

static int set_system_partition_num(unsigned selected)
{
    char part_path[64];
    static const char prefix[] = ARC_FAT_DISK_PATH "partition(";
    unsigned pos = 0;
    while (prefix[pos]) {
        part_path[pos] = prefix[pos];
        ++pos;
    }
    if (selected >= 10u)
        part_path[pos++] = (char)('0' + selected / 10u);
    part_path[pos++] = (char)('0' + selected % 10u);
    part_path[pos++] = ')';
    part_path[pos] = '\0';
    return nt_set_environment_variable("SystemPartition", part_path) == ARC_SUCCESS;
}

/* Selects SystemPartition for NT 4.0 Setup & Installed OS:
 *   1. Explicit NTDEST.TAG ("8089B SETUP TARGET NT4\n" or "8089B SETUP TARGET 899\n") on partition 1..N
 *   2. Existing \OS\WINNT40\OSLOADER.EXE on partition 2..N, then partition 1 (single-partition install)
 *   3. Fresh single-partition Text Setup fallback: partition 1 containing \SETNT4\SETUPLDR or \MIPS\SETUPLDR
 */
static __attribute__((section(".pde.text"), noinline)) int nt4_select_system_partition(void)
{
    static const char marker_nt4[] = "8089B SETUP TARGET NT4\n";
    static const char marker_899[] = "8089B SETUP TARGET 899\n";
    static char tag_path[] = ARC_FAT_DISK_PATH "partition(00)\\NTDEST.TAG";
    const unsigned digit = sizeof(ARC_FAT_DISK_PATH "partition(") - 1u;

    unsigned selected = 0u;
    for (unsigned n = 1u; n <= ARC_FAT_MAX_PARTITIONS; ++n) {
        if (!files.partitions[n - 1u].sectors)
            continue;
        tag_path[digit] = (char)('0' + n / 10u);
        tag_path[digit + 1u] = (char)('0' + n % 10u);
        if (match_tag_file(tag_path, marker_nt4, sizeof(marker_nt4) - 1u) ||
            match_tag_file(tag_path, marker_899, sizeof(marker_899) - 1u)) {
            if (selected)
                return 0;
            selected = n;
        }
    }
    if (selected)
        return set_system_partition_num(selected);

    for (unsigned n = 2u; n <= ARC_FAT_MAX_PARTITIONS; ++n) {
        if (files.partitions[n - 1u].sectors &&
            partition_has_file(n, "\\OS\\WINNT40\\OSLOADER.EXE"))
            return set_system_partition_num(n);
    }
    if (files.partitions[0].sectors &&
        (partition_has_file(1u, "\\OS\\WINNT40\\OSLOADER.EXE") ||
         partition_has_file(1u, "\\SETNT4\\SETUPLDR") ||
         partition_has_file(1u, "\\MIPS\\SETUPLDR")))
        return set_system_partition_num(1u);

    return 0;
}

extern void nt4_boot_puts(const char *text);
extern void nt4_boot_hex(const char *prefix, uint32_t v);

int nt4_arc_main(void)
{
    struct arc_spb *const spb = (struct arc_spb *)(uintptr_t)ARC_SPB_ADDRESS;
    if (!arc_build_memory_map(&memory_map, regions, sizeof(regions) / sizeof(regions[0])))
        return 1;
    nt4_boot_puts("  [2/5] IDE IDENTIFY...");
    const uint32_t disk_secs = DISK_SECTORS;
    nt4_boot_hex(" secs=0x", disk_secs);
    nt4_boot_puts(" FAT16...");
    const int32_t fat_rc = arc_fat_init(&files, pmon_native_sector_read, NULL, disk_secs);
    if (fat_rc != ARC_SUCCESS) {
        nt4_boot_hex(" FAIL=0x", (uint32_t)fat_rc);
        return 0x100 + (int)fat_rc;
    }
    nt4_boot_puts(" OK\r\n");
    const int status = pmon_native_check_source(&files);
    if (status)
        return status;
    nt4_boot_puts("  [3/5] SystemPartition: ");
    if (!nt4_select_system_partition()) {
        nt4_boot_puts("NOT FOUND\r\n");
        return 0x21;
    }
    nt4_boot_puts(nt_get_environment_variable("SystemPartition"));
    nt4_boot_puts("\r\n");
    if (!pmon_keyboard_start()) {
        nt4_boot_puts("  [!] pmon_keyboard_start FAILED\r\n");
        return 0x22;
    }
    if (arc_config_build_nt_8089b(&config, (uintptr_t)&config, 0) != ARC_SUCCESS)
        return 1;

    INSTALL(ARC_GET_PEER, get_peer);
    INSTALL(ARC_GET_CHILD, get_child);
    INSTALL(ARC_GET_PARENT, get_parent);
    INSTALL(ARC_GET_CONFIGURATION_DATA, get_configuration_data);
    INSTALL(ARC_GET_COMPONENT, get_component);
    INSTALL(ARC_GET_SYSTEM_ID, get_system_id);
    INSTALL(ARC_GET_MEMORY_DESCRIPTOR, get_memory_descriptor);
    INSTALL(ARC_OPEN, open_file);
    INSTALL(ARC_CLOSE, close_file);
    INSTALL(ARC_READ, read_file);
    INSTALL(ARC_GET_READ_STATUS, get_read_status);
    INSTALL(ARC_WRITE, write_console_or_file);
    INSTALL(ARC_SEEK, seek_file);
    INSTALL(ARC_GET_FILE_INFORMATION, get_file_information);
    INSTALL(ARC_GET_RELATIVE_TIME, nt_relative_time);
    INSTALL(ARC_GET_ENVIRONMENT_VARIABLE, nt_get_environment_variable);
    INSTALL(ARC_SET_ENVIRONMENT_VARIABLE, nt_set_environment_variable);
    INSTALL(ARC_FLUSH_ALL_CACHES, nt_flush_all_caches);
    INSTALL(ARC_GET_DISPLAY_STATUS, nt_display_status);
    for (uint32_t i = 0; i < ARC_VECTOR_SIZE / sizeof(uint32_t); ++i) {
        if (!vector.entries[i])
            vector.entries[i] = (uintptr_t)(arc_nt_missing_vectors + i * 8u);
    }
    arc_initialize_spb(spb, (uintptr_t)&vector);
    return arc_qemu_ecoff_start(&vector, &memory_map, regions, sizeof(regions) / sizeof(regions[0]));
}

#include "arc.h"
#include "setup-target.h"
#include "config.h"
#include "file.h"
#include "loaded-image.h"
#include "loaded-image-generated.h"
#include "qemu-malta-uart.h"
#ifdef ARC_PMON_NATIVE
#include "pmon-native.h"
#ifdef ARC_PMON_SETUP
#include "pmon-console.h"
#include "pmon-keyboard.h"
#endif
#endif
#ifdef ARC_QEMU_ECOFF
#include "qemu-ecoff.h"
#endif

#ifdef ARC_PMON_NATIVE
#define TRACE(line) ((void)0)
#else
#define TRACE(line) qemu_malta_uart_write(line "\n", sizeof(line))
#endif
#define INSTALL(service, routine) vector.entries[(service) / sizeof(uint32_t)] = (uintptr_t)(routine)
#define FIXTURE_PHYSICAL 0x03e00000u
#ifdef ARC_QEMU_FAT
#include "fat.h"
#include "qemu-ide.h"
#if defined(ARC_QEMU_NT)
#include "fat-source-generated.h"
#if defined(ARC_PMON_SETUP) || defined(ARC_PMON_CAPACITY)
#define DISK_SECTORS arc_ide_master_sectors()
#elif defined(ARC_NT_DISK_BOOT)
#define DISK_SECTORS TARGET_SECTORS
#else
#define DISK_SECTORS ARC_FAT_FIXTURE_DISK_SECTORS
#endif
#elif defined(ARC_QEMU_ECOFF)
#include "build/ecoff-probe-generated.h"
#define DISK_SECTORS ARC_ECOFF_PROBE_DISK_SECTORS
#else
#include "fat-source-generated.h"
#define DISK_SECTORS ARC_FAT_FIXTURE_DISK_SECTORS
#endif
#define FILE_API(name) arc_fat_ ## name
_Static_assert(ARC_FAT_SECTOR_SIZE == ARC_QEMU_IDE_SECTOR_SIZE, "FAT and IDE sector sizes");
static struct arc_fat_file_system files;
#ifdef ARC_QEMU_NT
static struct arc_fat_file_system target_files;
#define TARGET_SECTORS (512u * 1024u * 1024u / ARC_FAT_SECTOR_SIZE)
#define TARGET_FD_FLAG (1u << 8)

static struct arc_fat_file_system *file_system(uint32_t fd)
{
    return (fd & TARGET_FD_FLAG) ? &target_files : &files;
}
#define FILE_SYSTEM(fd) file_system(fd)
#define FILE_ID(fd) ((fd) & ~TARGET_FD_FLAG)
#endif
#else
#define FIXTURE_SECTORS 24u
#define FILE_API(name) arc_file_ ## name
static struct arc_file_system files;
#endif
#ifndef FILE_SYSTEM
#define FILE_SYSTEM(fd) (&files)
#define FILE_ID(fd) (fd)
#endif

static const struct arc_memory_region regions[] = {
    {0x00000000u, 0x00001000u, ARC_EXCEPTION_BLOCK},
    {ARC_SPB_PHYSICAL, 0x00001000u, ARC_SYSTEM_PARAMETER_BLOCK},
    {0x00002000u, 0x002fe000u, ARC_FIRMWARE_PERMANENT},
#ifdef ARC_PMON_NATIVE
    /* Yeeloong 8089B low 256 MiB RAM (0x00000000-0x0FFFFFFF):
     * [0x00300000, 0x0FF00000) = 252 MiB contiguous free RAM for OSLOADER & NT 3.51;
     * [0x0FF00000, 0x10000000) = 1 MiB PMON handoff area kept permanently reserved. */
    {0x00300000u, 0x0fc00000u, ARC_FREE_MEMORY},
    {0x0ff00000u, 0x00100000u, ARC_FIRMWARE_PERMANENT},
#else
    {0x00300000u, FIXTURE_PHYSICAL - 0x00300000u, ARC_FREE_MEMORY},
    {FIXTURE_PHYSICAL, 0x04000000u - FIXTURE_PHYSICAL, ARC_FIRMWARE_TEMPORARY},
#endif
};

static const struct arc_system_id system_id = {"LEMOTE", "8089B"};
static struct arc_memory_map memory_map;
static struct arc_firmware_vector vector;
static struct arc_config_tree config;
#ifdef ARC_QEMU_NT
extern const uint8_t arc_nt_missing_vectors[];

enum { ENV_NAME_SIZE = 24, ENV_VALUE_SIZE = 384, ENV_COUNT = 12 };
static struct {
    char name[ENV_NAME_SIZE];
    char value[ENV_VALUE_SIZE];
} nt_environment[ENV_COUNT] = {
#ifdef ARC_NT_DISK_BOOT
    {"SystemPartition", ARC_FAT_PARTITION_PATH},
#else
    {"SystemPartition", "multi(0)disk(0)rdisk(1)partition(1)"},
#endif
};

static char upper_ascii(char character)
{
    return character >= 'a' && character <= 'z' ? character - 'a' + 'A' : character;
}

static int environment_index(const char *name)
{
    for (int i = 0; i < ENV_COUNT; ++i) {
        const char *current = nt_environment[i].name;
        size_t j = 0;
        while (current[j] && upper_ascii(current[j]) == upper_ascii(name[j]))
            ++j;
        if (j && !current[j] && !name[j])
            return i;
    }
    return -1;
}

static char *nt_get_environment_variable(const char *name)
{
    if (!name)
        return NULL;
    int index = environment_index(name);
    return index >= 0 && nt_environment[index].value[0] ? nt_environment[index].value : NULL;
}

static int32_t nt_set_environment_variable(const char *name, const char *value)
{
    if (!name || !value)
        return ARC_EINVAL;
    size_t name_size = 0, value_size = 0;
    while (name_size < ENV_NAME_SIZE && name[name_size])
        ++name_size;
    while (value_size < ENV_VALUE_SIZE && value[value_size])
        ++value_size;
    if (!name_size || name_size >= ENV_NAME_SIZE || value_size >= ENV_VALUE_SIZE)
        return ARC_ENOSPC;

    int index = environment_index(name);
    if (index < 0) {
        for (index = 0; index < ENV_COUNT && nt_environment[index].name[0]; ++index) {}
        if (index == ENV_COUNT)
            return ARC_ENOSPC;
        for (size_t i = 0; i <= name_size; ++i)
            nt_environment[index].name[i] = name[i];
    }
    for (size_t i = 0; i <= value_size; ++i)
        nt_environment[index].value[i] = value[i];
    return 0;
}

#ifdef ARC_PMON_SETUP
static __attribute__((section(".pde.text"), noinline)) int partition_has_file(unsigned n, const char *rel_path)
{
    char path[96];
    static const char prefix[] = ARC_FAT_DISK_PATH "partition(";
    unsigned pos = 0;
    for (unsigned i = 0; prefix[i]; ++i)
        path[pos++] = prefix[i];
    if (n >= 10u)
        path[pos++] = (char)('0' + n / 10u);
    path[pos++] = (char)('0' + n % 10u);
    path[pos++] = ')';
    for (unsigned i = 0; rel_path[i] && pos + 1u < sizeof(path); ++i)
        path[pos++] = rel_path[i];
    path[pos] = 0;
    uint32_t fd;
    if (arc_fat_open(&files, path, ARC_OPEN_READ_ONLY, &fd) != ARC_SUCCESS)
        return 0;
    arc_fat_close(&files, fd);
    return 1;
}

static __attribute__((section(".pde.text"), noinline)) int set_system_partition_num(unsigned selected)
{
    char path[64];
    static const char prefix[] = ARC_FAT_DISK_PATH "partition(";
    unsigned pos = 0;
    for (unsigned i = 0; prefix[i]; ++i)
        path[pos++] = prefix[i];
    if (selected >= 10u)
        path[pos++] = (char)('0' + selected / 10u);
    path[pos++] = (char)('0' + selected % 10u);
    path[pos++] = ')';
    path[pos] = 0;
    return nt_set_environment_variable("SystemPartition", path) == ARC_SUCCESS;
}

/* NT351-R3: Strict Setup-only SystemPartition selection (evaluated AFTER Mode 2 Setup is chosen).
 * Never inspects OSLOADER.EXE so residual/duplicate loaders on multi-partition disks cannot cause
 * ambiguous Setup target selection. Accepts ONLY:
 *   1. A unique valid NTDEST.TAG ("8089B SETUP TARGET 899\n") across partition(1..N); OR
 *   2. Zero NTDEST.TAG candidates on a strictly single-partition disk containing \SET899\SETUPLDR. */
#ifndef ARC_PMON_UI_PREVIEW
static int setup_cb_has_sectors(void *ctx, unsigned n)
{
    (void)ctx;
    return (n >= 1u && n <= ARC_FAT_MAX_PARTITIONS && files.partitions[n - 1u].sectors != 0u) ? 1 : 0;
}

static int setup_cb_probe_tag(void *ctx, unsigned n)
{
    (void)ctx;
    if (n < 1u || n > ARC_FAT_MAX_PARTITIONS || !files.partitions[n - 1u].sectors)
        return 0;
    const uint8_t t = files.partitions[n - 1u].mbr_type;
    /* Match src/arc/fat.c:170: explicitly non-FAT16 partitions cannot hold NTDEST.TAG */
    if (t != 0x04u && t != 0x06u && t != 0x0eu)
        return 0;
    static const char marker[] = "8089B SETUP TARGET 899\n";
    static char path[] = ARC_FAT_DISK_PATH "partition(00)\\NTDEST.TAG";
    const unsigned digit = sizeof(ARC_FAT_DISK_PATH "partition(") - 1u;
    path[digit]     = (char)('0' + n / 10u);
    path[digit + 1] = (char)('0' + n % 10u);
    uint32_t fd = 0u, got = 0u;
    int32_t open_rc = arc_fat_open(&files, path, ARC_OPEN_READ_ONLY, &fd);
    if (open_rc == ARC_ENOENT || open_rc == ARC_ENODEV ||
        open_rc == ARC_EISDIR || open_rc == ARC_ENOTDIR)
        return 0;
    if (open_rc != ARC_SUCCESS)
        return -1; /* FAT16 open/mount I/O error -> uniqueness cannot be proven */
    char data[sizeof(marker)];
    int32_t rd_rc = arc_fat_read(&files, fd, data, sizeof(data), &got);
    arc_fat_close(&files, fd);
    if (rd_rc != ARC_SUCCESS)
        return -1; /* FAT16 read I/O error -> uniqueness cannot be proven */
    if (got != sizeof(marker) - 1u)
        return 0;
    for (unsigned i = 0u; i < got; ++i) {
        if (data[i] != marker[i])
            return 0;
    }
    return 1;
}

static int setup_cb_has_setupldr(void *ctx, unsigned n)
{
    (void)ctx;
    return partition_has_file(n, "\\SET899\\SETUPLDR");
}
#endif

__attribute__((section(".pde.text"), noinline)) int arc_select_strict_setup_partition_ex(unsigned *out_err_part)
{
    if (out_err_part)
        *out_err_part = 0u;
#ifdef ARC_PMON_UI_PREVIEW
    if (files.partitions[0].mbr_type != 6 && files.partitions[0].mbr_type != 14 &&
        files.partitions[0].mbr_type != 4) return 0;
    for (unsigned i = 1; i < ARC_FAT_MAX_PARTITIONS; ++i)
        if (files.partitions[i].sectors) return 0;
    return nt_set_environment_variable("SystemPartition", ARC_FAT_PARTITION_PATH) == ARC_SUCCESS;
#else
    const unsigned target = arc_eval_strict_setup_target_ex(
        NULL, ARC_FAT_MAX_PARTITIONS,
        setup_cb_has_sectors, setup_cb_probe_tag, setup_cb_has_setupldr, out_err_part);
    return target ? set_system_partition_num(target) : 0;
#endif
}

__attribute__((section(".pde.text"), noinline)) int arc_select_strict_setup_partition(void)
{
    return arc_select_strict_setup_partition_ex(NULL);
}
#endif

static const struct arc_display_status *nt_display_status(uint32_t fd)
{
    static const struct arc_display_status display = {1, 1, 80, 25, 7, 0, 0, 0, 0};
    TRACE("ARC CALL GetDisplayStatus");
    return fd == 1 ? &display : NULL;
}

static uint32_t nt_relative_time(void)
{
#ifdef ARC_PMON_NATIVE
    const uint32_t ticks_per_second = 398500000u;
#else
    const uint32_t ticks_per_second = 160000000u;
#endif
    static uint32_t previous, seconds, fraction;
    static int started;
    uint32_t count;
    __asm__ volatile("mfc0 %0,$9" : "=r"(count));
    if (started) {
        const uint32_t elapsed = count - previous;
        seconds += elapsed / ticks_per_second;
        fraction += elapsed % ticks_per_second;
        if (fraction >= ticks_per_second) {
            ++seconds;
            fraction -= ticks_per_second;
        }
    }
    previous = count;
    started = 1;
    return seconds;
}

static void nt_flush_all_caches(void)
{
    TRACE("ARC CALL FlushAllCaches");
#ifdef ARC_PMON_NATIVE
    pmon_native_trace(PMON_TRACE_FLUSH, 0);
#endif
#ifdef ARC_NT_2F_WRAP
    extern _Bool arc_nt_2f_install(void);
    if (arc_nt_2f_install())
        TRACE("ARC NT 2F user address compatibility installed");
#endif
#ifdef ARC_PMON_NATIVE
    pmon_native_sweep_data();
    pmon_native_sweep_instruction();
    pmon_native_trace(PMON_TRACE_FLUSH_OK, 0);
#else
    for (uint32_t address = 0x80000000u; address < 0x80010000u; address += 32u)
        __asm__ volatile("cache 1,0(%0)" :: "r"(address) : "memory");
    __asm__ volatile("sync" ::: "memory");
    for (uint32_t address = 0x80000000u; address < 0x80010000u; address += 32u)
        __asm__ volatile("cache 0,0(%0)" :: "r"(address) : "memory");
    __asm__ volatile("sync" ::: "memory");
#endif
}
#endif

_Static_assert(sizeof(uintptr_t) == sizeof(uint32_t), "ARC guest needs O32 pointers");

static const struct arc_system_id *get_system_id(void)
{
    TRACE("ARC CALL GetSystemId");
    return &system_id;
}

static const struct arc_memory_descriptor *get_memory_descriptor(
    const struct arc_memory_descriptor *current)
{
    TRACE("ARC CALL GetMemoryDescriptor");
#ifdef ARC_PMON_NATIVE
    pmon_native_trace(PMON_TRACE_MEMORY, 0);
#endif
    return arc_next_memory_descriptor(&memory_map, current);
}

static const struct arc_component *get_peer(const struct arc_component *component)
{
    TRACE("ARC CALL GetPeer");
    return arc_config_get_peer(&config, component);
}

static const struct arc_component *get_child(const struct arc_component *component)
{
    TRACE("ARC CALL GetChild");
    return arc_config_get_child(&config, component);
}

static const struct arc_component *get_parent(const struct arc_component *component)
{
    TRACE("ARC CALL GetParent");
    return arc_config_get_parent(&config, component);
}

static int32_t get_configuration_data(void *buffer, const struct arc_component *component)
{
    TRACE("ARC CALL GetConfigurationData");
    return arc_config_get_data(&config, buffer, SIZE_MAX, component);
}

static const struct arc_component *get_component(const char *path)
{
    TRACE("ARC CALL GetComponent");
    return arc_config_get_component(&config, path);
}

#ifndef ARC_QEMU_FAT
/* QEMU's generic loader places the generated ISO in reserved guest RAM. */
static int32_t read_fixture_sector(void *context, uint32_t lba, uint8_t *buffer)
{
    if (lba >= FIXTURE_SECTORS)
        return ARC_EIO;
    const uint8_t *sector = (const uint8_t *)context + lba * ARC_SECTOR_SIZE;
    for (uint32_t i = 0; i < ARC_SECTOR_SIZE; ++i)
        buffer[i] = sector[i];
    return ARC_SUCCESS;
}

static int32_t get_directory_entry(uint32_t fd, struct arc_directory_entry *buffer,
                                   uint32_t count, uint32_t *read)
{
    TRACE("ARC CALL GetDirectoryEntry");
    return arc_file_get_directory_entry(&files, fd, buffer, count, read);
}
#endif

static int32_t open_file(const char *path, uint32_t mode, uint32_t *fd)
{
#ifdef ARC_QEMU_NT
    if (path) {
        size_t length = 0;
        while (length < 255 && path[length])
            ++length;
#ifndef ARC_PMON_NATIVE
        const char mode_text[] = {' ', '0' + (mode < 10 ? mode : 9), '\n'};
        qemu_malta_uart_write("ARC Open ", sizeof("ARC Open ") - 1);
        qemu_malta_uart_write(path, length);
        qemu_malta_uart_write(mode_text, sizeof(mode_text));
#endif
        static const char console_path[] = "multi(0)serial(0)";
        if (fd && length == sizeof(console_path) - 1) {
            size_t index = 0;
            while (index < length && upper_ascii(path[index]) == upper_ascii(console_path[index]))
                ++index;
            if (index == length && (mode == ARC_OPEN_READ_ONLY || mode == ARC_OPEN_WRITE_ONLY)) {
                *fd = mode;
                return ARC_SUCCESS;
            }
        }
    }
#else
    TRACE("ARC CALL Open");
#endif
    int32_t status = FILE_API(open)(&files, path, mode, fd);
#ifdef ARC_QEMU_NT
    if (status == ARC_ENODEV && target_files.read_sector) {
        status = arc_fat_open_disk(&target_files, path, mode, fd, 1);
        if (status == ARC_SUCCESS)
            *fd |= TARGET_FD_FLAG;
    }
#endif
    return status;
}

static int32_t close_file(uint32_t fd)
{
    TRACE("ARC CALL Close");
#ifdef ARC_QEMU_NT
    if (fd < ARC_FILE_FIRST_ID)
        return ARC_SUCCESS;
#endif
    return FILE_API(close)(FILE_SYSTEM(fd), FILE_ID(fd));
}

static int32_t read_file(uint32_t fd, void *buffer, uint32_t length, uint32_t *read)
{
#ifdef ARC_QEMU_NT
    if (fd == 0) {
        if (!read || (length && !buffer))
            return ARC_EINVAL;
        *read = 0;
#ifdef ARC_PMON_SETUP
        return pmon_keyboard_read(fd, buffer, length, read);
#elif defined(ARC_PMON_NATIVE)
        return length ? ARC_EAGAIN : ARC_SUCCESS;
#else
        uint8_t *bytes = buffer;
        if (length) {
            while (!qemu_malta_uart_input_ready())
                __asm__ volatile("nop");
        }
        while (*read < length && qemu_malta_uart_input_ready())
            bytes[(*read)++] = qemu_malta_uart_read_byte();
        return ARC_SUCCESS;
#endif
    }
#endif
#ifndef ARC_QEMU_FAT
    TRACE("ARC CALL Read");
#endif
    return FILE_API(read)(FILE_SYSTEM(fd), FILE_ID(fd), buffer, length, read);
}

static int32_t get_read_status(uint32_t fd)
{
#ifdef ARC_QEMU_NT
    if (fd == 0)
#ifdef ARC_PMON_SETUP
        return pmon_keyboard_status(fd);
#elif defined(ARC_PMON_NATIVE)
        return ARC_EAGAIN;
#else
        return qemu_malta_uart_input_ready() ? ARC_SUCCESS : ARC_EAGAIN;
#endif
#endif
    TRACE("ARC CALL GetReadStatus");
    return FILE_API(get_read_status)(FILE_SYSTEM(fd), FILE_ID(fd));
}

static int32_t write_console_or_file(uint32_t fd, const void *buffer, uint32_t length,
                                     uint32_t *written)
{
#ifndef ARC_QEMU_NT
    TRACE("ARC CALL Write");
#endif
    if (fd == 1u)
#ifdef ARC_PMON_SETUP
        return pmon_console_write(fd, buffer, length, written);
#elif defined(ARC_PMON_NATIVE)
    {
        /* SETUPLDR sends ANSI terminal output here. The proof uses its own display. */
        if (!written || (length && !buffer))
            return ARC_EINVAL;
        *written = length;
        return ARC_SUCCESS;
    }
#else
        return arc_console_write(qemu_malta_uart_write, fd, buffer, length, written);
#endif
    return FILE_API(write)(FILE_SYSTEM(fd), FILE_ID(fd), buffer, length, written);
}

static int32_t seek_file(uint32_t fd, const struct arc_large_integer *position, uint32_t mode)
{
#ifndef ARC_QEMU_NT
    TRACE("ARC CALL Seek");
#endif
    return FILE_API(seek)(FILE_SYSTEM(fd), FILE_ID(fd), position, mode);
}

static int32_t get_file_information(uint32_t fd, struct arc_file_information *result)
{
    TRACE("ARC CALL GetFileInformation");
    return FILE_API(get_information)(FILE_SYSTEM(fd), FILE_ID(fd), result);
}

int arc_qemu_main(void)
{
    struct arc_spb *const spb = (struct arc_spb *)(uintptr_t)ARC_SPB_ADDRESS;
#ifdef ARC_QEMU_ECOFF
    if (!arc_build_memory_map(&memory_map, regions, sizeof(regions) / sizeof(regions[0])))
        return 1;
#else
    int (*const client)(void) =
        (int (*)(void))(uintptr_t)(0x80000000u + ARC_SETUPLDR_PHYSICAL_BASE);

    if (!arc_build_loaded_image_map(&memory_map, regions, sizeof(regions) / sizeof(regions[0]),
                                    ARC_SETUPLDR_PHYSICAL_BASE, ARC_SETUPLDR_PHYSICAL_SIZE))
        return 1;
#endif
#ifdef ARC_QEMU_FAT
#ifdef ARC_PMON_NATIVE
    if (arc_fat_init(&files, pmon_native_sector_read, NULL, DISK_SECTORS) != ARC_SUCCESS)
#else
    if (arc_fat_init(&files, arc_qemu_ide_read, NULL, DISK_SECTORS) != ARC_SUCCESS)
#endif
        return 1;
#ifdef ARC_QEMU_NT
#ifdef ARC_PMON_NATIVE
    const int status = pmon_native_check_source(&files);
    if (status)
        return status;
#ifdef ARC_PMON_SETUP
#ifndef ARC_QEMU_ECOFF
    if (!arc_select_strict_setup_partition()) return 0x21;
#endif
    if (!pmon_keyboard_start()) return 0x22;
#endif
    const int second_disk = 0;
#else
    int second_disk = arc_fat_init(&target_files, arc_qemu_ide_read, (void *)1,
                                  TARGET_SECTORS) == ARC_SUCCESS;
#endif
    if (arc_config_build_nt_8089b(&config, (uintptr_t)&config, second_disk) != ARC_SUCCESS)
        return 1;
#else
    if (arc_config_build_8089b(&config, (uintptr_t)&config) != ARC_SUCCESS)
        return 1;
#endif
#else
    if (arc_config_build_qemu_8089b(&config, (uintptr_t)&config) != ARC_SUCCESS ||
        arc_file_init(&files, read_fixture_sector, (void *)(uintptr_t)(0x80000000u + FIXTURE_PHYSICAL),
                      FIXTURE_SECTORS) != ARC_SUCCESS)
        return 1;
#endif

    INSTALL(ARC_GET_PEER, get_peer);
    INSTALL(ARC_GET_CHILD, get_child);
    INSTALL(ARC_GET_PARENT, get_parent);
    INSTALL(ARC_GET_CONFIGURATION_DATA, get_configuration_data);
    INSTALL(ARC_GET_COMPONENT, get_component);
    INSTALL(ARC_GET_SYSTEM_ID, get_system_id);
    INSTALL(ARC_GET_MEMORY_DESCRIPTOR, get_memory_descriptor);
#ifndef ARC_QEMU_FAT
    INSTALL(ARC_GET_DIRECTORY_ENTRY, get_directory_entry);
#endif
    INSTALL(ARC_OPEN, open_file);
    INSTALL(ARC_CLOSE, close_file);
    INSTALL(ARC_READ, read_file);
    INSTALL(ARC_GET_READ_STATUS, get_read_status);
    INSTALL(ARC_WRITE, write_console_or_file);
    INSTALL(ARC_SEEK, seek_file);
    INSTALL(ARC_GET_FILE_INFORMATION, get_file_information);
#ifdef ARC_QEMU_NT
    INSTALL(ARC_GET_RELATIVE_TIME, nt_relative_time);
    INSTALL(ARC_GET_ENVIRONMENT_VARIABLE, nt_get_environment_variable);
    INSTALL(ARC_SET_ENVIRONMENT_VARIABLE, nt_set_environment_variable);
    INSTALL(ARC_FLUSH_ALL_CACHES, nt_flush_all_caches);
    INSTALL(ARC_GET_DISPLAY_STATUS, nt_display_status);
    for (uint32_t i = 0; i < ARC_VECTOR_SIZE / sizeof(uint32_t); ++i) {
        if (!vector.entries[i])
            vector.entries[i] = (uintptr_t)(arc_nt_missing_vectors + i * 8u);
    }
#endif
    arc_initialize_spb(spb, (uintptr_t)&vector);

    TRACE("ARC QEMU READY");
#ifdef ARC_QEMU_ECOFF
    return arc_qemu_ecoff_start(&vector, &memory_map, regions, sizeof(regions) / sizeof(regions[0]));
#else
    return client();
#endif
}

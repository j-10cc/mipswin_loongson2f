/* M0 Unified Bootloader ECOFF Loader (NT8089B.ELF):
 * Supports BOTH:
 *   Mode 1 (default when installed): Phase 2 / Desktop (\OS\WINNT351\OSLOADER.EXE)
 *   Mode 2 (fallback or press '2'):  Text Setup (\SET899\SETUPLDR)
 */
#include <stdbool.h>
#include "qemu-ecoff.h"
#include "ecoff.h"
#include "fat.h"
#include "loaded-image.h"
#include "loaded-image-generated.h"
#include "pmon-console.h"
#include "pmon-keyboard.h"
#include "pmon-native.h"
#include "fat-source-generated.h"

#define SERVICE(vector, type, offset) ((type)(uintptr_t)(vector)->entries[(offset) / sizeof(uint32_t)])
#define KSEG0 0x80000000u
#define OS_LOADER_ENTRY 0x806001a0u
#define OS_LOADER_SPAN  0x00045600u
#define OS_LOADER_SIZE  311296u
#define SETUP_LOADER_ENTRY ARC_SETUPLDR_VIRTUAL_ENTRY
#define SETUP_LOADER_SPAN  ARC_SETUPLDR_PHYSICAL_SIZE
#define SETUP_LOADER_SIZE  ARC_FAT_FIXTURE_SETUPLDR_SIZE
#define IMAGE_BASE (KSEG0 + ARC_SETUPLDR_PHYSICAL_BASE)
#define TEST_GUARD 16u

struct open_image {
    arc_seek_fn seek;
    arc_read_fn read;
    uint32_t fd;
};

struct arc_ecoff_image ecoff_loaded_image;
uint32_t m0_boot_mode;  /* 1 = Windows NT 3.51 OS, 2 = Windows NT 3.51 Text Setup */
uint32_t m3_cache_mode; /* 0 = Safe Uncached, 1 = M3.1 KSEG0 Cache, 2 = M3.2 Color-Aware Cache */
extern int32_t arc_qemu_ecoff_invoke(uint32_t entry, int32_t argc, char **argv, char **envp);

__attribute__((noinline)) void arc_ecoff_loaded_checkpoint(void)
{
    __asm__ volatile("" ::: "memory");
}

static void menu_print(const char *s)
{
    uint32_t len = 0, written;
    while (s[len]) ++len;
    (void)pmon_console_write(1, s, len, &written);
}

static uint32_t read_cp0_count(void)
{
    uint32_t c;
    __asm__ volatile("mfc0 %0,$9\n\tnop\n\tnop" : "=r"(c) :: "memory");
    return c;
}

static bool probe_file(const struct arc_firmware_vector *vector, const char *path, uint32_t expected_size)
{
    const arc_open_fn open = SERVICE(vector, arc_open_fn, ARC_OPEN);
    const arc_file_id_fn close = SERVICE(vector, arc_file_id_fn, ARC_CLOSE);
    const arc_get_file_information_fn get_info =
        SERVICE(vector, arc_get_file_information_fn, ARC_GET_FILE_INFORMATION);
    uint32_t fd = 0;
    if (open(path, ARC_OPEN_READ_ONLY, &fd) != ARC_SUCCESS)
        return false;
    struct arc_file_information info;
    bool ok = (get_info(fd, &info) == ARC_SUCCESS &&
               info.ending_address.high_part == 0 &&
               info.ending_address.low_part == expected_size);
    (void)close(fd);
    return ok;
}

static int32_t read_at(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    const struct open_image *image = context;
    const struct arc_large_integer position = {offset, 0};
    uint32_t bytes_read = 0;
    int32_t status = image->seek(image->fd, &position, ARC_SEEK_ABSOLUTE);
    if (status != ARC_SUCCESS)
        return status;
    status = image->read(image->fd, buffer, length, &bytes_read);
    if (status != ARC_SUCCESS)
        return status;
    return bytes_read == length ? ARC_SUCCESS : ARC_EIO;
}

static int32_t load_image(const struct arc_firmware_vector *vector, const char *path,
                          uint32_t expected_size, uint32_t max_span,
                          struct arc_ecoff_image *image)
{
    const arc_open_fn open = SERVICE(vector, arc_open_fn, ARC_OPEN);
    const arc_file_id_fn close = SERVICE(vector, arc_file_id_fn, ARC_CLOSE);
    const arc_get_file_information_fn get_info =
        SERVICE(vector, arc_get_file_information_fn, ARC_GET_FILE_INFORMATION);
    struct open_image file = {
        .seek = SERVICE(vector, arc_seek_fn, ARC_SEEK),
        .read = SERVICE(vector, arc_read_fn, ARC_READ),
    };
    struct arc_file_information info;

    int32_t status = open(path, ARC_OPEN_READ_ONLY, &file.fd);
    if (status != ARC_SUCCESS)
        return status;
    status = get_info(file.fd, &info);
    if (status == ARC_SUCCESS) {
        if (info.ending_address.high_part != 0 || info.ending_address.low_part != expected_size)
            status = ARC_EIO;
        else
            status = arc_ecoff_load(read_at, &file, expected_size, (void *)(uintptr_t)IMAGE_BASE,
                                    IMAGE_BASE, max_span, image);
    }
    int32_t close_status = close(file.fd);
    return status == ARC_SUCCESS ? close_status : status;
}

struct nt_boot_paths {
    char loader[80];
    char kernel_probe[80];
    char system_partition[64];
    char os_partition[64];
    char os_loader[80];
};

static struct nt_boot_paths os_boot_paths[] = {
    {
        ARC_FAT_DISK_PATH "partition(2)\\OS\\WINNT351\\OSLOADER.EXE",
        ARC_FAT_DISK_PATH "partition(2)\\WINNT35\\SYSTEM32\\NTOSKRNL.EXE",
        "systempartition=" ARC_FAT_DISK_PATH "partition(2)",
        "osloadpartition=" ARC_FAT_DISK_PATH "partition(2)",
        "osloader=" ARC_FAT_DISK_PATH "partition(2)\\OS\\WINNT351\\OSLOADER.EXE",
    },
    {
        ARC_FAT_DISK_PATH "partition(1)\\OS\\WINNT351\\OSLOADER.EXE",
        ARC_FAT_DISK_PATH "partition(2)\\WINNT35\\SYSTEM32\\NTOSKRNL.EXE",
        "systempartition=" ARC_FAT_DISK_PATH "partition(1)",
        "osloadpartition=" ARC_FAT_DISK_PATH "partition(2)",
        "osloader=" ARC_FAT_DISK_PATH "partition(1)\\OS\\WINNT351\\OSLOADER.EXE",
    },
    {
        ARC_FAT_DISK_PATH "partition(1)\\OS\\WINNT351\\OSLOADER.EXE",
        ARC_FAT_DISK_PATH "partition(1)\\WINNT35\\SYSTEM32\\NTOSKRNL.EXE",
        "systempartition=" ARC_FAT_DISK_PATH "partition(1)",
        "osloadpartition=" ARC_FAT_DISK_PATH "partition(1)",
        "osloader=" ARC_FAT_DISK_PATH "partition(1)\\OS\\WINNT351\\OSLOADER.EXE",
    },
};

static bool probe_exists(const struct arc_firmware_vector *vector, const char *path)
{
    typedef int32_t (*open_fn)(const char *, uint32_t, uint32_t *);
    typedef int32_t (*close_fn)(uint32_t);
    const open_fn open = SERVICE(vector, open_fn, ARC_OPEN);
    const close_fn close = SERVICE(vector, close_fn, ARC_CLOSE);
    uint32_t fd = 0;
    if (open(path, ARC_OPEN_READ_ONLY, &fd) != ARC_SUCCESS)
        return false;
    close(fd);
    return true;
}

static char setup_loader_path[] = ARC_FAT_PARTITION_PATH "\\SET899\\SETUPLDR";

static uint32_t choose_boot_mode(bool has_os, bool has_setup)
{
    if (!has_os && has_setup) {
        m3_cache_mode = 0u;
        return 2u;
    }
    if (!has_os && !has_setup) {
        m3_cache_mode = 0u;
        return 1u;
    }

    /* Default: M3.2 Color-Aware L1/L2 Cache for installed NT 3.51 Desktop. */
    m3_cache_mode = 2u;
    (void)pmon_keyboard_start();
    menu_print("\r\n\r\n"
               "  Lemote Yeeloong 8089B - Windows NT 3.51 Boot Manager\r\n"
               "  ====================================================\r\n"
               "    [1] Windows NT 3.51 (Default)\r\n");
    if (has_setup)
        menu_print("    [2] Windows NT 3.51 Setup\r\n");
    menu_print("\r\n  Press 1-2 or Enter (auto-boot [1] in 3s)...\r\n");

    const uint32_t start = read_cp0_count();
    /* ~3.0s at 398.5 MHz CP0 Count on Yeeloong 8089B. */
    const uint32_t wait_ticks = 1200000000u;
    while ((uint32_t)(read_cp0_count() - start) < wait_ticks) {
        if (pmon_keyboard_status(0) == ARC_SUCCESS) {
            uint8_t ch = 0;
            uint32_t got = 0;
            if (pmon_keyboard_read(0, &ch, 1, &got) == ARC_SUCCESS && got == 1) {
                if (has_setup && (ch == '2' || ch == 's' || ch == 'S')) {
                    m3_cache_mode = 0u;
                    menu_print("  -> Starting Windows NT 3.51 Setup...\r\n");
                    return 2u;
                }
                if (ch == '1' || ch == '\r' || ch == '\n' || ch == ' ') {
                    m3_cache_mode = 2u;
                    menu_print("  -> Starting Windows NT 3.51...\r\n");
                    return 1u;
                }
            }
        }
    }
    menu_print("  -> Starting Windows NT 3.51...\r\n");
    return 1u;
}

extern int arc_select_strict_setup_partition_ex(unsigned *out_err_part);

int arc_qemu_ecoff_start(const struct arc_firmware_vector *vector, struct arc_memory_map *memory_map,
                         const struct arc_memory_region *regions, uint32_t region_count)
{
    struct nt_boot_paths *boot = &os_boot_paths[0];
    bool has_os = false;
    for (unsigned i = 0; i < sizeof(os_boot_paths) / sizeof(os_boot_paths[0]); ++i) {
        if (probe_file(vector, os_boot_paths[i].loader, OS_LOADER_SIZE) &&
            probe_exists(vector, os_boot_paths[i].kernel_probe)) {
            boot = &os_boot_paths[i];
            has_os = true;
            break;
        }
    }
    if (!has_os) {
        for (unsigned i = 0; i < sizeof(os_boot_paths) / sizeof(os_boot_paths[0]); ++i) {
            if (probe_file(vector, os_boot_paths[i].loader, OS_LOADER_SIZE)) {
                boot = &os_boot_paths[i];
                has_os = true;
                break;
            }
        }
    }
    const bool has_setup = probe_file(vector, setup_loader_path, SETUP_LOADER_SIZE);
    m0_boot_mode = choose_boot_mode(has_os, has_setup);
    if (m0_boot_mode == 2u) {
        unsigned err_part = 0u;
        if (!arc_select_strict_setup_partition_ex(&err_part)) {
            if (err_part != 0u) {
                static char io_msg[] =
                    "\r\n  [SETUP ABORT] I/O error reading NTDEST.TAG on partition(00).\r\n"
                    "                Cannot verify unique target FAT16 volume.\r\n";
                const unsigned digit = sizeof("\r\n  [SETUP ABORT] I/O error reading NTDEST.TAG on partition(") - 1u;
                io_msg[digit]      = (char)('0' + err_part / 10u);
                io_msg[digit + 1u] = (char)('0' + err_part % 10u);
                menu_print(io_msg);
            } else {
                menu_print("\r\n  [SETUP ABORT] Multi-partition disk requires a unique valid NTDEST.TAG\r\n"
                           "                on the target FAT16 volume.\r\n");
            }
            return 0x21;
        }
    }

    const uint32_t span = (m0_boot_mode == 1u) ? OS_LOADER_SPAN : SETUP_LOADER_SPAN;
    const uint32_t expected_entry = (m0_boot_mode == 1u) ? OS_LOADER_ENTRY : SETUP_LOADER_ENTRY;
    const uint32_t expected_size = (m0_boot_mode == 1u) ? OS_LOADER_SIZE : SETUP_LOADER_SIZE;
    const char *loader_path = (m0_boot_mode == 1u) ? boot->loader : setup_loader_path;

    volatile uint8_t *test_memory = (volatile uint8_t *)(uintptr_t)(IMAGE_BASE - TEST_GUARD);
    for (uint32_t i = 0; i < span + 2u * TEST_GUARD; ++i)
        test_memory[i] = 0;

    struct arc_ecoff_image image;
    int32_t status = load_image(vector, loader_path, expected_size, span, &image);
    if (status != ARC_SUCCESS)
        return 10 + status;
    if (image.entry != expected_entry || image.virtual_start != IMAGE_BASE ||
        image.virtual_end != IMAGE_BASE + span)
        return 40;

    const uint32_t first_page = (image.virtual_start - KSEG0) & ~(ARC_PAGE_SIZE - 1u);
    const uint32_t end_page = (image.virtual_end - KSEG0 + ARC_PAGE_SIZE - 1u) & ~(ARC_PAGE_SIZE - 1u);
    if (!arc_build_loaded_image_map(memory_map, regions, region_count, first_page, end_page - first_page))
        return 41;

    ecoff_loaded_image = image;
    status = pmon_native_status_at_load(image.virtual_start, image.virtual_end, image.entry,
                                        (end_page - first_page) / ARC_PAGE_SIZE);
    if (status)
        return status;
    arc_ecoff_loaded_checkpoint();

    uint32_t cp0_status;
    __asm__ volatile("mfc0 %0,$12" : "=r"(cp0_status));
    uint32_t loader_status = (cp0_status | 0x20000000u) & ~0x04000000u;
    __asm__ volatile("mtc0 %0,$12\n\tnop\n\tnop\n\tnop" :: "r"(loader_status) : "memory");
    pmon_native_report()[23] = PMON_NATIVE_LOADER_ENTRY;

    static char *envp[] = {NULL};
    if (m0_boot_mode == 1u) {
        static char os_filename[] = "osloadfilename=\\WINNT35";
        static char os_options[] = "osloadoptions=/nodebug";
        static char console_in[] = "consolein=multi(0)serial(0)";
        static char console_out[] = "consoleout=multi(0)serial(0)";
        char *argv[] = {boot->loader, boot->system_partition, boot->os_partition, os_filename,
                        boot->os_loader, os_options, console_in, console_out, NULL};
        typedef int32_t (*set_environment_fn)(const char *, const char *);
        const set_environment_fn set_environment =
            SERVICE(vector, set_environment_fn, ARC_SET_ENVIRONMENT_VARIABLE);
        set_environment("SystemPartition", boot->system_partition + sizeof("systempartition=") - 1);
        status = arc_qemu_ecoff_invoke(image.entry, (int32_t)(sizeof(argv) / sizeof(argv[0]) - 1), argv, envp);
    } else {
        static char *argv[] = {setup_loader_path, NULL};
        status = arc_qemu_ecoff_invoke(image.entry, 1, argv, envp);
    }

    __asm__ volatile("mtc0 %0,$12\n\tnop\n\tnop\n\tnop" :: "r"(cp0_status) : "memory");
    return status;
}

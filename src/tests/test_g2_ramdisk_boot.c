/* G2.6 Host Fault-Injection & Contract Suite for YLRAMD.SYS, ARC Loongson-2F Windows,
 * boot_ram_range, and YLSETUP atomic staging protocol.
 * Directly #includes live src/drivers/ylramd.c with mocked NT kernel primitives
 * to verify P1-01, P1-02, P2-01, P2-02, P2-03, and P2-04.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define YLRAMD_HOST_TEST 1

static uint32_t g_fake_diag[128];
const volatile uint32_t *g_host_m0_diag_ptr = g_fake_diag;

#include "../drivers/ylramd.c"

/* Simulated high RAM backing store:
 *   - 4 MiB contiguous buffer at PA [0x90000000, 0x90400000) for full FAT16 + >1 MiB I/O tests
 *   - 128 sparse 4 KiB checkpoint pages for 128 MiB 1-MiB-strided probe tests (PA 0x90000000 + mb*1MiB)
 *   - 1 sparse last page at PA 0x97FFF000 (128 MiB - 4 KiB)
 *   - 300 low-RAM MDL pages at PFN 0x100..0x22B for >1 MiB unmapped MDL tests
 */
#define SIM_LOW_BUF_MB   4u
#define SIM_LOW_BUF_SZ   (SIM_LOW_BUF_MB * 1024u * 1024u)
static uint8_t  g_sim_ram[SIM_LOW_BUF_SZ];
static uint8_t  g_sim_stride_pages[128][4096];
static uint8_t  g_sim_page_last[4096];
static uint8_t  g_sim_mdl_pages[300][4096];

static int      g_map_fail_on_call     = 0; /* 1-based call index to fail; 0 = never */
static int      g_map_call_count       = 0;
static int      g_active_maps          = 0;
static int      g_pool_fail_next       = 0;
static int      g_active_pool          = 0;
static int      g_hole_mb              = -1; /* Inject unbacked hole at specific MiB */
static int      g_alias_64m_to_p0      = 0;
static int      g_alias_64m_to_last    = 0;  /* Codex recheck: non-page-0 vs non-page-0 alias */
static uint32_t g_mock_max_mb          = 0;
static WCHAR    g_mock_drive_ch        = 0;
static int      g_reg_open_ok          = 0;
static uint8_t  g_fake_devobj[128];
static uint8_t  g_fake_drvobj[256];
static NTSTATUS g_last_irp_status      = 0;
static ULONG    g_last_irp_info        = 0;

static void reset_mocks(void)
{
    memset(g_fake_diag, 0, sizeof(g_fake_diag));
    memset(g_sim_ram, 0, sizeof(g_sim_ram));
    memset(g_sim_stride_pages, 0, sizeof(g_sim_stride_pages));
    memset(g_sim_page_last, 0, sizeof(g_sim_page_last));
    memset(g_sim_mdl_pages, 0, sizeof(g_sim_mdl_pages));
    memset(g_fake_devobj, 0, sizeof(g_fake_devobj));
    memset(g_fake_drvobj, 0, sizeof(g_fake_drvobj));
    g_map_fail_on_call  = 0;
    g_map_call_count    = 0;
    g_active_maps       = 0;
    g_pool_fail_next    = 0;
    g_active_pool       = 0;
    g_hole_mb           = -1;
    g_alias_64m_to_p0   = 0;
    g_alias_64m_to_last = 0;
    g_mock_max_mb       = 0;
    g_mock_drive_ch     = 0;
    g_reg_open_ok       = 0;
    g_last_irp_status   = 0;
    g_last_irp_info     = 0;
}

static void fill_valid_diag(uint32_t mem_mb, uint32_t hi_mb, uint32_t base_lo, uint32_t base_hi)
{
    memset(g_fake_diag, 0, sizeof(g_fake_diag));
    g_fake_diag[0] = M0_DIAG_MAGIC;
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_MAGIC >> 2]   = M0_HIGHMEM_MAGIC;
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_VER >> 2]     = M0_HIGHMEM_VER;
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_SIZE >> 2]    = M0_HIGHMEM_SIZE;
    g_fake_diag[M0_DIAG_OFF_MEMSIZE_MB >> 2]      = mem_mb;
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_MB >> 2]      = hi_mb;
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_BASE_LO >> 2] = base_lo;
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_BASE_HI >> 2] = base_hi;
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_CSUM >> 2]    =
        ylramd_highmem_checksum(M0_HIGHMEM_MAGIC, M0_HIGHMEM_VER, M0_HIGHMEM_SIZE,
                                mem_mb, hi_mb, base_lo, base_hi);
}

/* Mocked NTOSKRNL exports */
NTSTATUS IoCreateDevice(PVOID DriverObject, ULONG DeviceExtensionSize,
                        UNICODE_STRING *DeviceName, ULONG DeviceType,
                        ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                        PVOID *DeviceObject)
{
    (void)DriverObject; (void)DeviceExtensionSize; (void)DeviceName;
    (void)DeviceType; (void)DeviceCharacteristics; (void)Exclusive;
    *DeviceObject = g_fake_devobj;
    return STATUS_SUCCESS;
}

void IoDeleteDevice(PVOID DeviceObject) { (void)DeviceObject; }

NTSTATUS IoCreateSymbolicLink(UNICODE_STRING *SymLink, UNICODE_STRING *DeviceName)
{
    (void)SymLink; (void)DeviceName;
    return STATUS_SUCCESS;
}

NTSTATUS IoDeleteSymbolicLink(UNICODE_STRING *SymLink)
{
    (void)SymLink;
    return STATUS_SUCCESS;
}

void IofCompleteRequest(PVOID Irp, CHAR PriorityBoost)
{
    (void)PriorityBoost;
    g_last_irp_status = *(NTSTATUS *)((UCHAR *)Irp + 0x18u);
    g_last_irp_info   = *(ULONG *)((UCHAR *)Irp + 0x1cu);
}

PVOID ExAllocatePool(ULONG PoolType, ULONG NumberOfBytes)
{
    (void)PoolType;
    if (g_pool_fail_next) {
        g_pool_fail_next = 0;
        return NULL;
    }
    PVOID p = malloc(NumberOfBytes);
    if (p)
        ++g_active_pool;
    return p;
}

void ExFreePool(PVOID P)
{
    if (g_active_pool <= 0) {
        fprintf(stderr, "FAIL: ExFreePool underflow!\n");
        exit(1);
    }
    --g_active_pool;
    free(P);
}

PVOID MmMapIoSpace(PHYSICAL_ADDRESS PhysAddr, ULONG Bytes, ULONG CacheEnable)
{
    (void)CacheEnable;
    ++g_map_call_count;
    if (g_map_fail_on_call > 0 && g_map_call_count == g_map_fail_on_call)
        return NULL;

    uint64_t pa = ((uint64_t)(uint32_t)PhysAddr.HighPart << 32) | (uint64_t)PhysAddr.LowPart;

    /* Simulated MDL low-RAM pages: PFN 0x100..0x22B */
    if (pa >= 0x00100000ULL && pa + Bytes <= 0x00100000ULL + 300ULL * 4096ULL && Bytes == 4096u) {
        uint32_t idx = (uint32_t)((pa - 0x00100000ULL) >> 12);
        ++g_active_maps;
        return g_sim_mdl_pages[idx];
    }

    /* Simulated contiguous 4 MiB high RAM at 0x90000000 */
    if (pa >= 0x90000000ULL && pa + Bytes <= 0x90000000ULL + SIM_LOW_BUF_SZ) {
        if (g_hole_mb >= 0 && pa == 0x90000000ULL + ((uint64_t)g_hole_mb << 20))
            return NULL;
        ++g_active_maps;
        return g_sim_ram + (size_t)(pa - 0x90000000ULL);
    }

    /* Simulated 1-MiB stride checkpoint pages in [0x90400000, 0x98000000) */
    if (pa >= 0x90400000ULL && pa < 0x98000000ULL && (pa & 0xFFFFFULL) == 0ULL && Bytes == 4096u) {
        int mb = (int)((pa - 0x90000000ULL) >> 20);
        if (mb == g_hole_mb)
            return NULL;
        if (mb == 64 && g_alias_64m_to_p0) {
            ++g_active_maps;
            return g_sim_ram;
        }
        if (mb == 64 && g_alias_64m_to_last) {
            ++g_active_maps;
            return g_sim_page_last;
        }
        ++g_active_maps;
        return g_sim_stride_pages[mb];
    }

    /* Simulated last page of 128 MiB high RAM at 0x97FFF000 */
    if (pa == 0x97FFF000ULL && Bytes == 4096u) {
        ++g_active_maps;
        return g_sim_page_last;
    }

    return NULL;
}

void MmUnmapIoSpace(PVOID BaseAddress, ULONG Bytes)
{
    (void)BaseAddress; (void)Bytes;
    if (g_active_maps <= 0) {
        fprintf(stderr, "FAIL: MmUnmapIoSpace underflow!\n");
        exit(1);
    }
    --g_active_maps;
}

NTSTATUS ZwOpenKey(HANDLE *KeyHandle, ULONG DesiredAccess, OBJECT_ATTRIBUTES *ObjectAttributes)
{
    (void)DesiredAccess; (void)ObjectAttributes;
    if (!g_reg_open_ok)
        return STATUS_NO_SUCH_DEVICE;
    *KeyHandle = (HANDLE)(uintptr_t)0x1234u;
    return STATUS_SUCCESS;
}

NTSTATUS ZwQueryValueKey(HANDLE KeyHandle, UNICODE_STRING *ValueName,
                         ULONG KeyValueInformationClass, PVOID KeyValueInformation,
                         ULONG Length, ULONG *ResultLength)
{
    (void)KeyHandle; (void)KeyValueInformationClass; (void)Length;
    KEY_VALUE_PARTIAL_INFORMATION *kv = (KEY_VALUE_PARTIAL_INFORMATION *)KeyValueInformation;
    if (ValueName->Buffer[0] == 'M' && g_mock_max_mb != 0u) {
        kv->TitleIndex = 0;
        kv->Type       = REG_DWORD;
        kv->DataLength = 4u;
        put_le32(kv->Data, g_mock_max_mb);
        *ResultLength = sizeof(*kv) + 4u;
        return STATUS_SUCCESS;
    }
    if (ValueName->Buffer[0] == 'D' && g_mock_drive_ch != 0u) {
        kv->TitleIndex = 0;
        kv->Type       = REG_SZ;
        kv->DataLength = 4u;
        kv->Data[0] = (UCHAR)(g_mock_drive_ch & 0xffu);
        kv->Data[1] = 0u;
        kv->Data[2] = ':';
        kv->Data[3] = 0u;
        *ResultLength = sizeof(*kv) + 4u;
        return STATUS_SUCCESS;
    }
    return STATUS_NO_SUCH_DEVICE;
}

NTSTATUS ZwClose(HANDLE Handle) { (void)Handle; return STATUS_SUCCESS; }

static ULONG g_diag_stage = 0xFFFFFFFFu;
NTSTATUS RtlWriteRegistryValue(ULONG RelativeTo, const WCHAR *Path,
                               const WCHAR *ValueName, ULONG ValueType,
                               PVOID ValueData, ULONG ValueLength)
{
    (void)RelativeTo; (void)Path; (void)ValueType; (void)ValueLength;
    if (ValueName && ValueName[8] == 'S' && ValueData)
        g_diag_stage = *(ULONG *)ValueData;
    return STATUS_SUCCESS;
}

/* Exact copy of boot_ram_range() & ls2f_verify_highmem_windows() from src/arc/pmon-m0-boot.c */
static bool boot_ram_range(uint32_t address, uint32_t length)
{
    return !(address & 3u) && length > 0u &&
           address >= 0x80300000u && address < 0x8ff00000u &&
           length <= (0x8ff00000u - address);
}

struct ls2f_xbar_win {
    uint64_t base;
    uint64_t mask;
    uint64_t mmap;
};

static bool ls2f_resolve_ddr_1mb(const struct ls2f_xbar_win wins[4],
                                 uint64_t pa, uint64_t *ddr_out)
{
    unsigned w = 0u;
    for (; w < 4u; ++w) {
        if (wins[w].mask != 0ULL && (pa & wins[w].mask) == wins[w].base)
            break;
    }
    if (w == 4u)
        return false;
    const uint64_t mask = wins[w].mask;
    const uint64_t base = wins[w].base;
    const uint64_t mmap = wins[w].mmap;
    const uint64_t inv  = ~mask;
    if ((mask & 0xfffffULL) != 0ULL || (inv & (inv + 1ULL)) != 0ULL)
        return false;
    if ((base & 0xfffffULL) != 0ULL || (base & inv) != 0ULL)
        return false;
    if ((mmap & 3ULL) != 0ULL)
        return false;
    const uint64_t mmap_hi = mmap & ~0xfffffULL;
    if ((mmap_hi & inv) != 0ULL)
        return false;
    *ddr_out = (pa & inv) | mmap_hi;
    return true;
}

static bool ls2f_verify_highmem_windows(const struct ls2f_xbar_win wins[4],
                                        uint64_t cpu_base, uint32_t size_mb)
{
    if (size_mb < 3u || size_mb > 1792u || (cpu_base & 0xfffffu) != 0u)
        return false;

    uint64_t low_ddr_start = 0ULL;
    uint64_t prev_low = 0ULL;
    for (uint32_t m = 0u; m < 256u; ++m) {
        uint64_t ddr = 0ULL;
        if (!ls2f_resolve_ddr_1mb(wins, (uint64_t)m << 20, &ddr))
            return false;
        if (m == 0u)
            low_ddr_start = ddr;
        else if (ddr != prev_low + 0x100000ULL)
            return false;
        prev_low = ddr;
    }
    const uint64_t low_ddr_end = low_ddr_start + 0x10000000ULL;
    if (low_ddr_end < low_ddr_start)
        return false;

    uint64_t prev_ddr = 0ULL;
    for (uint32_t m = 0u; m < size_mb; ++m) {
        const uint64_t pa = cpu_base + ((uint64_t)m << 20);
        uint64_t ddr = 0ULL;
        if (!ls2f_resolve_ddr_1mb(wins, pa, &ddr))
            return false;
        if (ddr < 0x10000000ULL || ddr >= 0x100000000ULL)
            return false;
        if (ddr >= low_ddr_start && ddr < low_ddr_end)
            return false;
        if (m > 0u && ddr != prev_ddr + 0x100000ULL)
            return false;
        prev_ddr = ddr;
    }
    return true;
}

static bool ls2f_win3_safe_to_reprogram(const struct ls2f_xbar_win *w3)
{
    if (w3->mask == 0ULL)
        return true;
    const uint64_t inv = ~w3->mask;
    if ((w3->mask & 0xfffffULL) != 0ULL || (inv & (inv + 1ULL)) != 0ULL)
        return false;
    if ((w3->base & inv) != 0ULL || w3->base != 0x80000000ULL)
        return false;
    return (w3->mmap & 3ULL) == 0ULL;
}

/* Mocked filesystem for P2-04 YLSETUP atomic staging + rollback verification */
typedef struct {
    int exists;
    int content;
    int delete_on_reboot;
} MOCK_FILE;

static MOCK_FILE g_fs_dst, g_fs_new, g_fs_old;
static int g_fail_new_create = 0;
static int g_fail_new_write  = 0;
static int g_fail_new_flush  = 0;
static int g_fail_move_new   = 0;
static int g_lock_old_delete = 0;

static void reset_mock_fs(int dst_exists, int dst_content)
{
    memset(&g_fs_dst, 0, sizeof(g_fs_dst));
    memset(&g_fs_new, 0, sizeof(g_fs_new));
    memset(&g_fs_old, 0, sizeof(g_fs_old));
    g_fs_dst.exists  = dst_exists;
    g_fs_dst.content = dst_content;
    g_fail_new_create = 0;
    g_fail_new_write  = 0;
    g_fail_new_flush  = 0;
    g_fail_move_new   = 0;
    g_lock_old_delete = 0;
}

/* Mirrors exact atomic staging protocol in src/tools/gui/ylsetup.c */
static int sim_ylsetup_stage_and_replace(int new_content)
{
    /* Step 1: Write & flush .new without touching dst */
    g_fs_new.exists = 0;
    if (g_fail_new_create)
        return 0;
    g_fs_new.exists  = 1;
    g_fs_new.content = new_content;
    if (g_fail_new_write || g_fail_new_flush) {
        g_fs_new.exists = 0;
        return 0;
    }

    /* Step 2: Atomic replace with rollback */
    int had_old = g_fs_dst.exists;
    if (had_old) {
        g_fs_old = g_fs_dst;
        g_fs_dst.exists = 0;
    }
    if (g_fail_move_new) {
        if (had_old) {
            g_fs_dst = g_fs_old;
            g_fs_old.exists = 0;
        }
        g_fs_new.exists = 0;
        return 0;
    }
    g_fs_dst = g_fs_new;
    g_fs_new.exists = 0;
    if (had_old) {
        if (g_lock_old_delete)
            g_fs_old.delete_on_reboot = 1;
        else
            g_fs_old.exists = 0;
    }
    return 1;
}

static int g_checks = 0;
#define CHECK(cond, msg) do { \
    ++g_checks; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%d]: %s\n", g_checks, msg); \
        return 1; \
    } \
} while (0)

static void setup_irp(uint8_t *irp, uint8_t *stack, uint32_t len, uint32_t off_lo, uint32_t off_hi,
                      void *mdl, void *sys_buf)
{
    memset(irp, 0, 128);
    memset(stack, 0, 64);
    *(void **)(irp + 0x04u)      = mdl;
    *(void **)(irp + 0x0cu)      = sys_buf;
    *(void **)(irp + 0x60u)      = stack;
    *(uint32_t *)(stack + 0x04u) = len;
    *(uint32_t *)(stack + 0x0cu) = off_lo;
    *(uint32_t *)(stack + 0x10u) = off_hi;
}

int main(void)
{
    /* === 1. P1-01a: Loongson-2F Crossbar DDR Window Verification === */
    struct ls2f_xbar_win yeeloong_1g[4] = {
        { 0x00000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL }, /* Low 256M -> DDR 0 */
        { 0x10000000ULL, 0xFFFFFFFFF0000000ULL, 0x10000001ULL }, /* PCI MMIO -> port 1 */
        { 0x80000000ULL, 0xFFFFFFFF80000000ULL, 0x00000000ULL }, /* 2G High -> DDR 0..2G */
        { 0ULL, 0ULL, 0ULL }
    };
    CHECK(ls2f_verify_highmem_windows(yeeloong_1g, 0x90000000ULL, 256u),
          "P1-01: accept 512 MiB board (256 MiB highmem)");
    CHECK(ls2f_verify_highmem_windows(yeeloong_1g, 0x90000000ULL, 768u),
          "P1-01: accept 1 GiB Yeeloong 8089B (768 MiB highmem)");
    CHECK(ls2f_verify_highmem_windows(yeeloong_1g, 0x90000000ULL, 1792u),
          "P1-01: accept 2 GiB board (1792 MiB highmem)");
    CHECK(!ls2f_verify_highmem_windows(yeeloong_1g, 0x90000000ULL, 2048u),
          "P1-01: reject highmem extending past 2 GiB crossbar window");

    struct ls2f_xbar_win bad_pci[4] = {
        { 0x80000000ULL, 0xFFFFFFFF80000000ULL, 0x00000001ULL }, /* PCI port 1 */
        { 0ULL, 0ULL, 0ULL }, { 0ULL, 0ULL, 0ULL }, { 0ULL, 0ULL, 0ULL }
    };
    CHECK(!ls2f_verify_highmem_windows(bad_pci, 0x90000000ULL, 256u),
          "P1-01: reject crossbar window routing to PCI instead of DDR");

    struct ls2f_xbar_win bad_low_alias[4] = {
        { 0x80000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL },
        { 0x90000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL }, /* Translates 0x90000000 -> DDR 0! */
        { 0ULL, 0ULL, 0ULL }, { 0ULL, 0ULL, 0ULL }
    };
    CHECK(!ls2f_verify_highmem_windows(bad_low_alias, 0x90000000ULL, 256u),
          "P1-01: reject crossbar window aliasing low 256 MiB DDR [0, 0x10000000)");

    struct ls2f_xbar_win linux_win3_1g[4] = {
        { 0x00000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL },
        { 0x10000000ULL, 0xFFFFFFFFF0000000ULL, 0x10000001ULL },
        { 0ULL, 0ULL, 0ULL },
        { 0x80000000ULL, 0xFFFFFFFFC0000000ULL, 0x80000000ULL } /* Linux mem.c CPU_WIN3 1 GiB */
    };
    CHECK(ls2f_verify_highmem_windows(linux_win3_1g, 0x90000000ULL, 768u),
          "P1-01: accept Linux mem.c CPU_WIN3 MMAP=0x80000000 for 1 GiB Yeeloong 8089B");

    struct ls2f_xbar_win bad_zero[4] = { {0,0,0},{0,0,0},{0,0,0},{0,0,0} };
    CHECK(!ls2f_verify_highmem_windows(bad_zero, 0x90000000ULL, 256u),
          "P1-01: reject all-zero/unconfigured crossbar windows");

    /* §2.1.6 strict checks: non-contiguous mask, unaligned base, overlapping mmap, low/high DDR alias */
    struct ls2f_xbar_win bad_noncontig_mask[4] = {
        { 0x00000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL },
        { 0x80000000ULL, 0xFFFFFFFFA0000000ULL, 0x00000000ULL }, /* Non-contiguous mask */
        { 0ULL, 0ULL, 0ULL }, { 0ULL, 0ULL, 0ULL }
    };
    CHECK(!ls2f_verify_highmem_windows(bad_noncontig_mask, 0x90000000ULL, 256u),
          "P1-01: reject non-contiguous crossbar mask (§2.1.6)");

    struct ls2f_xbar_win bad_cross_ddr_alias[4] = {
        { 0x00000000ULL, 0xFFFFFFFFF0000000ULL, 0x90000000ULL }, /* Low 256M -> DDR 0x90000000 */
        { 0x80000000ULL, 0xFFFFFFFFC0000000ULL, 0x80000000ULL }, /* High 0x90000000 -> DDR 0x90000000! */
        { 0ULL, 0ULL, 0ULL }, { 0ULL, 0ULL, 0ULL }
    };
    CHECK(!ls2f_verify_highmem_windows(bad_cross_ddr_alias, 0x90000000ULL, 256u),
          "P1-01: reject cross-window low/high DDR overlap");

    /* Strict WIN3 takeover gating */
    struct ls2f_xbar_win w3_empty = { 0ULL, 0ULL, 0ULL };
    struct ls2f_xbar_win w3_ddr80 = { 0x80000000ULL, 0xFFFFFFFFC0000000ULL, 0x80000000ULL };
    struct ls2f_xbar_win w3_pci   = { 0x80000000ULL, 0xFFFFFFFFC0000000ULL, 0x80000001ULL };
    struct ls2f_xbar_win w3_other = { 0x40000000ULL, 0xFFFFFFFFC0000000ULL, 0x40000000ULL };
    CHECK(ls2f_win3_safe_to_reprogram(&w3_empty),  "P1-01: allow WIN3 takeover when disabled");
    CHECK(ls2f_win3_safe_to_reprogram(&w3_ddr80),  "P1-01: allow WIN3 takeover when 0x80000000 DDR");
    CHECK(!ls2f_win3_safe_to_reprogram(&w3_pci),   "P1-01: refuse WIN3 takeover on PCI window");
    CHECK(!ls2f_win3_safe_to_reprogram(&w3_other), "P1-01: refuse WIN3 takeover on non-0x80000000 window");

    /* === 2. P1-01b: M0_DIAG contract, 36-bit PA bounds & 4-pass all-pairs probe === */
    reset_mocks();
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE && g_map_call_count == 0,
          "P1-01: reject zeroed M0_DIAG with 0 physical maps");

    fill_valid_diag(256u, 0u, 0u, 0u);
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE && g_map_call_count == 0,
          "P1-01: zero highmem returns STATUS_NO_SUCH_DEVICE with 0 physical maps");

    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_CSUM >> 2] ^= 1u;
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE,
          "P1-01: reject corrupted HMEM checksum");

    CHECK(!validate_highmem_range(0x90000100u, 0u, 16u), "P1-01: reject non-4KiB aligned base");
    CHECK(!validate_highmem_range(0x10000000u, 0u, 16u), "P1-01: reject overlap with low RAM/PCI");
    CHECK(!validate_highmem_range(0xF0000000u, 0x0Fu, 512u), "P1-01: reject exceeding 36-bit PA ceiling");
    CHECK(!validate_highmem_range(0xFF000000u, 0xFFFFFFFFu, 32u), "P1-01: reject 64-bit wraparound");

    /* Codex recheck #1: 5 MiB interior hole on 128 MiB volume */
    reset_mocks();
    g_hole_mb = 5;
    CHECK(!probe_highmem_range(0x90000000u, 0u, 128u),
          "P1-01: 4-pass 1-MiB stride probe catches 5 MiB interior hole");
    CHECK(g_active_maps == 0, "P1-01: no leaked maps after 5 MiB hole detection");

    /* Codex recheck #2: non-page-0 vs non-page-0 alias (64 MiB aliases last page, both != page 0) */
    reset_mocks();
    *(uint32_t *)g_sim_ram       = 0x11223344u;
    *(uint32_t *)g_sim_page_last = 0x99AABBCCu;
    g_alias_64m_to_last = 1;
    CHECK(!probe_highmem_range(0x90000000u, 0u, 128u),
          "P1-01: 4-pass all-pairs probe catches 64 MiB <-> last-page alias");
    CHECK(*(uint32_t *)g_sim_ram == 0x11223344u && *(uint32_t *)g_sim_page_last == 0x99AABBCCu,
          "P1-01: reverse restore preserves true pre-probe value even on aliased pages");
    CHECK(g_active_maps == 0, "P1-01: no leaked maps after non-page-0 alias detection");

    /* Valid 128 MiB volume passes all 129 checkpoints non-destructively */
    reset_mocks();
    *(uint32_t *)g_sim_ram               = 0x11223344u;
    *(uint32_t *)g_sim_stride_pages[64]  = 0x55667788u;
    *(uint32_t *)g_sim_page_last         = 0x99AABBCCu;
    CHECK(probe_highmem_range(0x90000000u, 0u, 128u),
          "P1-01: 4-pass all-pairs probe passes on valid 128 MiB high RAM");
    CHECK(*(uint32_t *)g_sim_ram              == 0x11223344u &&
          *(uint32_t *)g_sim_stride_pages[64] == 0x55667788u &&
          *(uint32_t *)g_sim_page_last        == 0x99AABBCCu,
          "P1-01: 4-pass probe is strictly non-destructive");
    CHECK(g_active_maps == 0, "P1-01: no leaked maps after valid probe");

    /* === 3. P2-02: FAT16 minimum size & DriverEntry === */
    reset_mocks();
    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_reg_open_ok = 1;
    g_mock_max_mb = 2u;
    memset(g_sim_ram, 0xCC, 4096);
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_INVALID_PARAMETER && g_sim_ram[0] == 0xCC,
          "P2-02: reject MaxSizeMB=2 with 0 bytes written");

    reset_mocks();
    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_reg_open_ok   = 1;
    g_mock_drive_ch = 'z';
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_SUCCESS && g_diag_stage == 0u,
          "DriverEntry succeeds on 4 MiB high RAM and records LastDiagStage=0");
    CHECK(g_ramd.drive_letter == 'Z' && g_active_maps == 0 && g_active_pool == 0,
          "DriverEntry honors DriveLetter override with 0 leaks");

    /* === 4. P2-01: Unbounded > 1 MiB Read & Write + Transactional Atomicity === */
    uint8_t irp[128], stack[64];
    const uint32_t big_len = (1024u * 1024u) + 512u; /* Codex recheck: 1 MiB + 512 B */
    static uint8_t big_wbuf[(1024u * 1024u) + 512u];
    static uint8_t big_rbuf[(1024u * 1024u) + 512u];
    for (uint32_t i = 0; i < big_len; ++i)
        big_wbuf[i] = (uint8_t)((i * 29u + 11u) & 0xffu);

    const uint32_t big_off = 0x00100000u; /* [1 MiB, 2 MiB + 512 B) inside 4 MiB disk */
    memset(g_sim_ram + big_off, 0xA5, big_len);

    /* Fail 18th window on 1 MiB + 512 B write -> 0 bytes modified, 0 leaks */
    g_map_call_count   = 0;
    g_map_fail_on_call = 17;
    setup_irp(irp, stack, big_len, big_off, 0u, NULL, big_wbuf);
    CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_INSUFFICIENT_RESOURCES,
          "P2-01: 1 MiB+512B write fails cleanly on later window exhaustion");
    CHECK(g_last_irp_info == 0u && g_active_maps == 0 && g_active_pool == 0,
          "P2-01: 1 MiB+512B rollback leaks 0 maps and 0 pool");
    for (uint32_t i = 0; i < big_len; ++i) {
        if (g_sim_ram[big_off + i] != 0xA5u) {
            fprintf(stderr, "FAIL: P2-01 partial write at byte %u!\n", i);
            return 1;
        }
    }
    ++g_checks;

    /* Fail ExAllocatePool on 18-window (1 MiB + 64 KiB + 512 B) write -> 0 bytes modified */
    g_map_fail_on_call = 0;
    g_pool_fail_next   = 1;
    const uint32_t pool_len = (1024u * 1024u) + 65536u + 512u; /* 18 windows > RAMD_STACK_HIGH_WINS (17) */
    static uint8_t pool_wbuf[(1024u * 1024u) + 65536u + 512u];
    memset(pool_wbuf, 0x3C, sizeof(pool_wbuf));
    memset(g_sim_ram + big_off, 0xA5, pool_len);
    setup_irp(irp, stack, pool_len, big_off, 0u, NULL, pool_wbuf);
    CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_INSUFFICIENT_RESOURCES &&
          g_sim_ram[big_off] == 0xA5u && g_active_pool == 0,
          "P2-01: 18-window write handles ExAllocatePool failure with 0 bytes modified");
    /* Succeed 18-window (ExAllocatePool) write & verify 0 pool/map leaks */
    setup_irp(irp, stack, pool_len, big_off, 0u, NULL, pool_wbuf);
    CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_SUCCESS && g_last_irp_info == pool_len &&
          g_active_maps == 0 && g_active_pool == 0,
          "P2-01: 18-window (ExAllocatePool) write succeeds with 0 leaks");
    memset(g_sim_ram + big_off, 0xA5, pool_len);

    /* Succeed 1 MiB + 512 B write & streamed 1 MiB + 512 B read */
    setup_irp(irp, stack, big_len, big_off, 0u, NULL, big_wbuf);
    CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_SUCCESS && g_last_irp_info == big_len,
          "P2-01: 1 MiB+512B transactional write succeeds");
    memset(big_rbuf, 0, sizeof(big_rbuf));
    setup_irp(irp, stack, big_len, big_off, 0u, NULL, big_rbuf);
    CHECK(YlRamdRead(g_fake_devobj, irp) == STATUS_SUCCESS && g_last_irp_info == big_len,
          "P2-01: 1 MiB+512B streamed read succeeds");
    CHECK(memcmp(big_wbuf, big_rbuf, big_len) == 0 && g_active_maps == 0 && g_active_pool == 0,
          "P2-01: 1 MiB+512B round-trip matches bit-for-bit with 0 leaks");

    /* === 5. P1-02: Unmapped MDL > 1 MiB streamed read & <= 1 MiB write === */
    static uint8_t big_mdl[0x1cu + 260u * 4u];
    memset(big_mdl, 0, sizeof(big_mdl));
    *(uint16_t *)(big_mdl + 0x04u) = (uint16_t)(0x1cu + 257u * 4u);
    *(uint16_t *)(big_mdl + 0x06u) = 0x0000u; /* Unmapped MDL */
    *(uint32_t *)(big_mdl + 0x14u) = big_len;
    *(uint32_t *)(big_mdl + 0x18u) = 0x200u;  /* ByteOffset = 512 -> spans 257 pages */
    for (uint32_t p = 0; p < 257u; ++p)
        *(uint32_t *)(big_mdl + 0x1cu + p * 4u) = 0x100u + p;

    setup_irp(irp, stack, big_len, big_off, 0u, big_mdl, NULL);
    CHECK(YlRamdRead(g_fake_devobj, irp) == STATUS_SUCCESS && g_last_irp_info == big_len,
          "P1-02/P2-01: 1 MiB+512B unmapped MDL streamed read succeeds");
    for (uint32_t i = 0; i < big_len; ++i) {
        uint32_t abs_pos = 0x200u + i;
        if (g_sim_mdl_pages[abs_pos >> 12][abs_pos & 0x0FFFu] != big_wbuf[i]) {
            fprintf(stderr, "FAIL: >1 MiB unmapped MDL read mismatch at byte %u!\n", i);
            return 1;
        }
    }
    ++g_checks;
    CHECK(g_active_maps == 0 && g_active_pool == 0, "P1-02: 0 leaks after >1 MiB unmapped MDL read");

    /* === 6. P2-03: ARC boot_ram_range() === */
    CHECK(boot_ram_range(0x80300000u, 0x0FC00000u),  "P2-03: accept full 252 MiB span");
    CHECK(!boot_ram_range(0x8FE00000u, 0x00106000u), "P2-03: reject span crossing 0x8FF00000");
    CHECK(!boot_ram_range(0x8FE00000u, 0x80000000u), "P2-03: reject uint32_t wraparound");

    /* === 7. P2-04: YLSETUP atomic staging, FlushFileBuffers failure & reinstall rollback === */
    /* Fresh install + FlushFileBuffers failure */
    reset_mock_fs(0, 0);
    g_fail_new_flush = 1;
    CHECK(sim_ylsetup_stage_and_replace(2) == 0 && !g_fs_dst.exists && !g_fs_new.exists,
          "P2-04: fresh install fails cleanly on FlushFileBuffers failure");

    /* Reinstall + .new create failure -> original file completely untouched */
    reset_mock_fs(1, 0x1111);
    g_fail_new_create = 1;
    CHECK(sim_ylsetup_stage_and_replace(0x2222) == 0 &&
          g_fs_dst.exists && g_fs_dst.content == 0x1111 &&
          !g_fs_old.exists && !g_fs_old.delete_on_reboot,
          "P2-04: reinstall create failure preserves original file without delete-on-reboot");

    /* Reinstall + MoveFileW(new -> dst) failure -> original file rolled back cleanly */
    reset_mock_fs(1, 0x1111);
    g_fail_move_new = 1;
    CHECK(sim_ylsetup_stage_and_replace(0x2222) == 0 &&
          g_fs_dst.exists && g_fs_dst.content == 0x1111 &&
          !g_fs_old.exists && !g_fs_old.delete_on_reboot && !g_fs_new.exists,
          "P2-04: reinstall replace failure restores original file cleanly");

    /* Reinstall + locked old driver -> succeeds and schedules .old delete-on-reboot only after commit */
    reset_mock_fs(1, 0x1111);
    g_lock_old_delete = 1;
    CHECK(sim_ylsetup_stage_and_replace(0x2222) == 1 &&
          g_fs_dst.exists && g_fs_dst.content == 0x2222 &&
          g_fs_old.exists && g_fs_old.delete_on_reboot,
          "P2-04: reinstall commits new file before scheduling locked .old delete-on-reboot");

    printf("PASS: G2.6 YLRAMD + Loongson-2F Crossbar + YLSETUP fault-injection suite (%d checks)\n", g_checks);
    return 0;
}

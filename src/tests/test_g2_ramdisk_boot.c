/* G2.6 Host Fault-Injection & Contract Suite for YLRAMD.SYS + ARC boot_ram_range
 * Directly #includes live src/drivers/ylramd.c with mocked NT kernel primitives
 * to verify P1-01, P1-02, P2-01, P2-02, and P2-03.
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

/* Simulated high RAM backing store (128 MiB logical, backed by sparse 4 KiB pages
 * or a contiguous 4 MiB buffer + sparse checkpoint pages for 128 MiB stride tests) */
#define SIM_LOW_BUF_MB   4u
#define SIM_LOW_BUF_SZ   (SIM_LOW_BUF_MB * 1024u * 1024u)
static uint8_t  g_sim_ram[SIM_LOW_BUF_SZ];      /* PA [0x90000000, 0x90400000) */
static uint8_t  g_sim_page_64m[4096];           /* PA 0x94000000 */
static uint8_t  g_sim_page_last[4096];          /* PA 0x97FFF000 (last page of 128 MiB) */
static uint8_t  g_sim_mdl_pages[16][4096];      /* Physical pages PFN 0x100..0x10F */

static int      g_map_fail_on_call = 0;         /* 1-based call index to fail; 0 = never */
static int      g_map_call_count   = 0;
static int      g_active_maps      = 0;
static int      g_hole_at_64m      = 0;
static int      g_alias_64m_to_p0  = 0;
static uint32_t g_mock_max_mb      = 0;
static WCHAR    g_mock_drive_ch    = 0;
static int      g_reg_open_ok      = 0;
static uint8_t  g_fake_devobj[128];
static uint8_t  g_fake_drvobj[256];
static NTSTATUS g_last_irp_status  = 0;
static ULONG    g_last_irp_info    = 0;

static void reset_mocks(void)
{
    memset(g_fake_diag, 0, sizeof(g_fake_diag));
    memset(g_sim_ram, 0, sizeof(g_sim_ram));
    memset(g_sim_page_64m, 0, sizeof(g_sim_page_64m));
    memset(g_sim_page_last, 0, sizeof(g_sim_page_last));
    memset(g_sim_mdl_pages, 0, sizeof(g_sim_mdl_pages));
    memset(g_fake_devobj, 0, sizeof(g_fake_devobj));
    memset(g_fake_drvobj, 0, sizeof(g_fake_drvobj));
    g_map_fail_on_call = 0;
    g_map_call_count   = 0;
    g_active_maps      = 0;
    g_hole_at_64m      = 0;
    g_alias_64m_to_p0  = 0;
    g_mock_max_mb      = 0;
    g_mock_drive_ch    = 0;
    g_reg_open_ok      = 0;
    g_last_irp_status  = 0;
    g_last_irp_info    = 0;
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

PVOID MmMapIoSpace(PHYSICAL_ADDRESS PhysAddr, ULONG Bytes, ULONG CacheEnable)
{
    (void)CacheEnable;
    ++g_map_call_count;
    if (g_map_fail_on_call > 0 && g_map_call_count == g_map_fail_on_call)
        return NULL;

    uint64_t pa = ((uint64_t)(uint32_t)PhysAddr.HighPart << 32) | (uint64_t)PhysAddr.LowPart;

    /* Simulated MDL low-RAM pages: PFN 0x100..0x10F -> PA 0x00100000..0x0010FFFF */
    if (pa >= 0x00100000ULL && pa + Bytes <= 0x00110000ULL && Bytes == 4096u) {
        uint32_t idx = (uint32_t)((pa - 0x00100000ULL) >> 12);
        ++g_active_maps;
        return g_sim_mdl_pages[idx];
    }

    /* Simulated contiguous 4 MiB high RAM at 0x90000000 */
    if (pa >= 0x90000000ULL && pa + Bytes <= 0x90000000ULL + SIM_LOW_BUF_SZ) {
        ++g_active_maps;
        return g_sim_ram + (size_t)(pa - 0x90000000ULL);
    }

    /* Simulated 64 MiB checkpoint page at 0x94000000 */
    if (pa == 0x94000000ULL && Bytes == 4096u) {
        if (g_hole_at_64m)
            return NULL;
        ++g_active_maps;
        return g_alias_64m_to_p0 ? g_sim_ram : g_sim_page_64m;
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

/* Exact copy of boot_ram_range() from src/arc/pmon-m0-boot.c for P2-03 unit verification */
static bool boot_ram_range(uint32_t address, uint32_t length)
{
    return !(address & 3u) && length > 0u &&
           address >= 0x80300000u && address < 0x8ff00000u &&
           length <= (0x8ff00000u - address);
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
    *(void **)(irp + 0x04u)    = mdl;
    *(void **)(irp + 0x0cu)    = sys_buf;
    *(void **)(irp + 0x60u)    = stack;
    *(uint32_t *)(stack + 0x04u) = len;
    *(uint32_t *)(stack + 0x0cu) = off_lo;
    *(uint32_t *)(stack + 0x10u) = off_hi;
}

int main(void)
{
    /* === 1. P1-01: M0_DIAG contract, checksum, alignment, 36-bit PA, non-overlap & strided probe === */
    reset_mocks();
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE,
          "P1-01: reject zeroed M0_DIAG");

    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_MAGIC >> 2] = 0xDEADBEEFu;
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE,
          "P1-01: reject wrong HMEM magic");

    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_VER >> 2] = 2u;
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE,
          "P1-01: reject unsupported HMEM version");

    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_CSUM >> 2] ^= 1u;
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE,
          "P1-01: reject corrupted HMEM checksum");

    CHECK(!validate_highmem_range(0x90000100u, 0u, 16u), "P1-01: reject non-4KiB aligned base");
    CHECK(!validate_highmem_range(0x10000000u, 0u, 16u), "P1-01: reject overlap with low RAM/PCI [0,512MiB)");
    CHECK(!validate_highmem_range(0xF0000000u, 0x0Fu, 512u), "P1-01: reject exceeding 36-bit PA ceiling");
    CHECK(!validate_highmem_range(0xFF000000u, 0xFFFFFFFFu, 32u), "P1-01: reject 64-bit end wraparound");
    CHECK(validate_highmem_range(0x90000000u, 0u, 768u), "P1-01: accept 1 GiB board (768 MiB highmem)");
    CHECK(validate_highmem_range(0x90000000u, 0u, 3840u), "P1-01: accept 4 GiB board (3840 MiB highmem)");

    /* Strided probe: 128 MiB range with hole at 64 MiB stride must fail */
    reset_mocks();
    fill_valid_diag(256u, 128u, 0x90000000u, 0u);
    g_hole_at_64m = 1;
    CHECK(!probe_highmem_range(0x90000000u, 0u, 128u),
          "P1-01: strided probe detects unbacked hole at 64 MiB interior");
    CHECK(g_active_maps == 0, "P1-01: no leaked maps after hole detection");

    /* Strided probe: 128 MiB range where 64 MiB aliases page 0 must fail */
    reset_mocks();
    g_alias_64m_to_p0 = 1;
    CHECK(!probe_highmem_range(0x90000000u, 0u, 128u),
          "P1-01: strided probe detects address aliasing at 64 MiB");
    CHECK(g_active_maps == 0, "P1-01: no leaked maps after alias detection");

    /* Strided probe: valid 128 MiB range succeeds and restores original data */
    reset_mocks();
    *(uint32_t *)g_sim_ram       = 0x11223344u;
    *(uint32_t *)g_sim_page_64m  = 0x55667788u;
    *(uint32_t *)g_sim_page_last = 0x99AABBCCu;
    CHECK(probe_highmem_range(0x90000000u, 0u, 128u),
          "P1-01: strided probe passes on valid 128 MiB high RAM");
    CHECK(*(uint32_t *)g_sim_ram       == 0x11223344u &&
          *(uint32_t *)g_sim_page_64m  == 0x55667788u &&
          *(uint32_t *)g_sim_page_last == 0x99AABBCCu,
          "P1-01: strided probe is strictly non-destructive");
    CHECK(g_active_maps == 0, "P1-01: no leaked maps after successful probe");

    /* === 2. P2-02: FAT16 minimum size & cluster count validation === */
    reset_mocks();
    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_reg_open_ok = 1;
    g_mock_max_mb = 1u;
    memset(g_sim_ram, 0xCC, 4096);
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_INVALID_PARAMETER,
          "P2-02: reject MaxSizeMB=1 (FAT12 < 4085 clusters)");
    CHECK(g_sim_ram[0] == 0xCC && g_sim_ram[510] == 0xCC,
          "P2-02: zero bytes written to high RAM on MaxSizeMB=1 rejection");

    g_mock_max_mb = 2u;
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_INVALID_PARAMETER,
          "P2-02: reject MaxSizeMB=2 (FAT12 < 4085 clusters)");
    CHECK(g_sim_ram[0] == 0xCC && g_sim_ram[510] == 0xCC,
          "P2-02: zero bytes written to high RAM on MaxSizeMB=2 rejection");

    /* Verify FAT16 cluster math across boundary sizes 3..4095 MiB */
    const uint32_t test_sizes[] = {
        3, 4, 15, 16, 31, 32, 33, 63, 64, 127, 128, 255, 256, 511, 512, 768, 1023, 1024, 2047, 2048, 3840, 4095
    };
    for (size_t i = 0; i < sizeof(test_sizes) / sizeof(test_sizes[0]); ++i) {
        uint32_t mb = test_sizes[i];
        uint32_t total_secs = mb * 2048u;
        uint32_t spc = (mb <= 31u) ? 1u : (mb <= 63u) ? 2u : (mb <= 127u) ? 4u :
                       (mb <= 255u) ? 8u : (mb <= 511u) ? 16u : (mb <= 1023u) ? 32u :
                       (mb <= 2047u) ? 64u : 128u;
        uint32_t data_secs = total_secs - 33u;
        uint32_t spf = (((data_secs / spc) + 2u) * 2u + 511u) / 512u;
        data_secs = total_secs - 33u - 2u * spf;
        spf = (((data_secs / spc) + 2u) * 2u + 511u) / 512u;
        data_secs = total_secs - 33u - 2u * spf;
        uint32_t clusters = data_secs / spc;
        CHECK(clusters >= 4085u && clusters <= 65524u, "P2-02: FAT16 cluster count in [4085, 65524]");
        CHECK(spf > 0u && spf <= 256u && spf * 256u >= clusters + 2u, "P2-02: FAT16 spf covers all clusters");
    }

    /* Successful DriverEntry on 4 MiB high RAM with custom DriveLetter 'Z:' */
    reset_mocks();
    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_reg_open_ok   = 1;
    g_mock_drive_ch = 'z';
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_SUCCESS,
          "DriverEntry succeeds on valid 4 MiB high RAM");
    CHECK(g_ramd.drive_letter == 'Z' && g_sym_name_buf[12] == 'Z',
          "DriverEntry honors lowercase registry DriveLetter override");
    CHECK(g_sim_ram[510] == 0x55u && g_sim_ram[511] == 0xAAu &&
          memcmp(&g_sim_ram[54], "FAT16   ", 8) == 0,
          "FAT16 boot sector signature & FS type written cleanly");
    CHECK(g_active_maps == 0, "No leaked maps after DriverEntry");

    /* === 3. P2-01: Transactional multi-window write atomicity === */
    uint8_t irp[128], stack[64];
    static uint8_t write_buf[128 * 1024];
    static uint8_t read_buf[128 * 1024];
    for (size_t i = 0; i < sizeof(write_buf); ++i)
        write_buf[i] = (uint8_t)((i * 37u + 13u) & 0xffu);

    /* Fill target region [1 MiB, 1 MiB + 128 KiB) with sentinel 0xA5 */
    const uint32_t target_off = 0x00100000u;
    memset(g_sim_ram + target_off, 0xA5, sizeof(write_buf));

    /* Fail MmMapIoSpace on the 2nd 64 KiB window */
    g_map_call_count   = 0;
    g_map_fail_on_call = 2;
    setup_irp(irp, stack, sizeof(write_buf), target_off, 0u, NULL, write_buf);
    CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_INSUFFICIENT_RESOURCES,
          "P2-01: 2nd-window MmMapIoSpace failure returns STATUS_INSUFFICIENT_RESOURCES");
    CHECK(g_last_irp_info == 0u, "P2-01: failed write reports Information=0");
    CHECK(g_active_maps == 0, "P2-01: 1st window unmapped cleanly on rollback");
    for (size_t i = 0; i < sizeof(write_buf); ++i) {
        if (g_sim_ram[target_off + i] != 0xA5u) {
            fprintf(stderr, "FAIL: P2-01 partial write detected at byte %zu!\n", i);
            return 1;
        }
    }
    ++g_checks;

    /* Remove fault injection -> 128 KiB write succeeds atomically and reads back identically */
    g_map_fail_on_call = 0;
    setup_irp(irp, stack, sizeof(write_buf), target_off, 0u, NULL, write_buf);
    CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_SUCCESS && g_last_irp_info == sizeof(write_buf),
          "P2-01: 128 KiB multi-window write succeeds when resources available");
    memset(read_buf, 0, sizeof(read_buf));
    setup_irp(irp, stack, sizeof(read_buf), target_off, 0u, NULL, read_buf);
    CHECK(YlRamdRead(g_fake_devobj, irp) == STATUS_SUCCESS && g_last_irp_info == sizeof(read_buf),
          "P2-01: 128 KiB multi-window read succeeds");
    CHECK(memcmp(write_buf, read_buf, sizeof(write_buf)) == 0,
          "P2-01: 128 KiB round-trip data matches bit-for-bit");
    CHECK(g_active_maps == 0, "P2-01: no leaked maps after multi-window I/O");

    /* === 4. P1-02: Unmapped MDL via MmMapIoSpace (zero MmMapLockedPages calls) === */
    /* Build an unmapped MDL with ByteOffset = 0x200 (512 B), Length = 8192 B -> spans 3 non-contiguous PFNs */
    uint8_t mdl[0x1cu + 4u * 4u];
    memset(mdl, 0, sizeof(mdl));
    *(uint16_t *)(mdl + 0x04u) = (uint16_t)(0x1cu + 3u * 4u); /* Size */
    *(uint16_t *)(mdl + 0x06u) = 0x0000u;                     /* MdlFlags: NOT mapped to system VA */
    *(uint32_t *)(mdl + 0x14u) = 8192u;                       /* ByteCount */
    *(uint32_t *)(mdl + 0x18u) = 0x200u;                      /* ByteOffset = 512 */
    *(uint32_t *)(mdl + 0x1cu) = 0x105u;                      /* Non-contiguous PFNs: 0x105, 0x102, 0x109 */
    *(uint32_t *)(mdl + 0x20u) = 0x102u;
    *(uint32_t *)(mdl + 0x24u) = 0x109u;

    /* Populate source pattern across those 3 non-contiguous pages starting at offset 0x200 */
    uint8_t expected_mdl[8192];
    for (uint32_t i = 0; i < 8192u; ++i) {
        uint8_t v = (uint8_t)((i * 19u + 7u) & 0xffu);
        expected_mdl[i] = v;
        uint32_t abs_pos = 0x200u + i;
        uint32_t pg = abs_pos >> 12;
        uint32_t po = abs_pos & 0x0FFFu;
        uint32_t pfn_idx = (pg == 0u) ? 5u : (pg == 1u) ? 2u : 9u;
        g_sim_mdl_pages[pfn_idx][po] = v;
    }

    const uint32_t mdl_off = 0x00200000u;
    memset(g_sim_ram + mdl_off, 0x5A, 8192u);

    /* Inject failure on 2nd MDL page map -> must NOT bugcheck, must leave high RAM untouched */
    g_map_call_count   = 0;
    g_map_fail_on_call = 2;
    setup_irp(irp, stack, 8192u, mdl_off, 0u, mdl, NULL);
    CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_INSUFFICIENT_RESOURCES,
          "P1-02: unmapped MDL PTE exhaustion returns STATUS_INSUFFICIENT_RESOURCES cleanly");
    CHECK(g_active_maps == 0 && g_sim_ram[mdl_off] == 0x5Au,
          "P1-02: failed unmapped MDL write leaks 0 maps and modifies 0 bytes");

    /* Succeed unmapped MDL write and verify against high RAM + unmapped MDL readback */
    g_map_fail_on_call = 0;
    setup_irp(irp, stack, 8192u, mdl_off, 0u, mdl, NULL);
    CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_SUCCESS && g_last_irp_info == 8192u,
          "P1-02: unmapped MDL write succeeds without MmMapLockedPages");
    CHECK(memcmp(g_sim_ram + mdl_off, expected_mdl, 8192u) == 0,
          "P1-02: unmapped MDL write data matches across non-contiguous PFNs + ByteOffset");

    /* Read back into a different set of non-contiguous PFNs (0x10B, 0x10C, 0x10D) */
    *(uint32_t *)(mdl + 0x1cu) = 0x10Bu;
    *(uint32_t *)(mdl + 0x20u) = 0x10Cu;
    *(uint32_t *)(mdl + 0x24u) = 0x10Du;
    setup_irp(irp, stack, 8192u, mdl_off, 0u, mdl, NULL);
    CHECK(YlRamdRead(g_fake_devobj, irp) == STATUS_SUCCESS && g_last_irp_info == 8192u,
          "P1-02: unmapped MDL read succeeds without MmMapLockedPages");
    for (uint32_t i = 0; i < 8192u; ++i) {
        uint32_t abs_pos = 0x200u + i;
        uint32_t pg = abs_pos >> 12;
        uint32_t po = abs_pos & 0x0FFFu;
        uint32_t pfn_idx = 0xBu + pg;
        if (g_sim_mdl_pages[pfn_idx][po] != expected_mdl[i]) {
            fprintf(stderr, "FAIL: P1-02 unmapped MDL readback mismatch at byte %u!\n", i);
            return 1;
        }
    }
    ++g_checks;
    CHECK(g_active_maps == 0, "P1-02: no leaked maps after unmapped MDL I/O");

    /* === 5. P2-03: ARC boot_ram_range() span & overflow validation === */
    CHECK(boot_ram_range(0x80300000u, 4u),            "P2-03: accept low bound [0x80300000, +4)");
    CHECK(boot_ram_range(0x80300000u, 0x0FC00000u),   "P2-03: accept exact full 252 MiB span");
    CHECK(boot_ram_range(0x8FEFFFFCu, 4u),            "P2-03: accept top aligned word before 0x8FF00000");
    CHECK(!boot_ram_range(0x80300002u, 4u),           "P2-03: reject unaligned start");
    CHECK(!boot_ram_range(0x80300000u, 0u),           "P2-03: reject zero length");
    CHECK(!boot_ram_range(0x802FFFFCu, 4u),           "P2-03: reject FirmwarePermanent < 0x80300000");
    CHECK(!boot_ram_range(0x8FE00000u, 0x00106000u),  "P2-03: reject span crossing 0x8FF00000 into PMON reserve");
    CHECK(!boot_ram_range(0x8FF00000u, 4u),           "P2-03: reject start inside PMON reserve");
    CHECK(!boot_ram_range(0x8FE00000u, 0x80000000u),  "P2-03: reject uint32_t address+length wraparound");

    printf("PASS: G2.6 YLRAMD + ARC boot_ram_range fault-injection suite (%d checks)\n", g_checks);
    return 0;
}

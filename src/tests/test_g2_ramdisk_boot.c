/* G2.6 Host Fault-Injection & Contract Suite for YLRAMD.SYS, ARC Loongson-2F Windows,
 * ARC Strict Setup Target Selection, boot_ram_range, and YLSETUP Transactional Rollback.
 * Directly #includes live production sources:
 *   - src/drivers/ylramd.c
 *   - src/arc/ls2f-xbar.h
 *   - src/arc/setup-target.h
 *   - src/tools/gui/ylsetup_atomic.h
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define YLRAMD_HOST_TEST 1

static uint32_t g_fake_diag[128];
const volatile uint32_t *g_host_m0_diag_ptr = g_fake_diag;

static uint32_t g_cache_sync_pre_l1  = 0;
static uint32_t g_cache_sync_post_l1 = 0;
static uint32_t g_cache_sync_pre_l2  = 0;
static uint32_t g_cache_sync_post_l2 = 0;
static int      g_dev_created_had_dispatch = 0;

void ylramd_host_cache_sync_hook(uint32_t op)
{
    if (op == 1u) ++g_cache_sync_pre_l1;
    else if (op == 2u) ++g_cache_sync_post_l1;
    else if (op == 3u) ++g_cache_sync_pre_l2;
    else if (op == 4u) ++g_cache_sync_post_l2;
}

#include "../drivers/ylramd.c"
#include "../arc/ls2f-xbar.h"
#include "../arc/setup-target.h"

/* Simulated high RAM backing store:
 *   - 4 MiB contiguous buffer at PA [0x90000000, 0x90400000) for FAT16 + >1 MiB I/O
 *   - 64 KiB contiguous window at 32 MiB offset [0x92000000, 0x92010000) for 768 MiB A25 test
 *   - Dynamic 4 KiB sparse page pool (up to 600 pages) for arbitrary 3..4095 MiB probe points
 *   - 300 low-RAM MDL pages at PFN 0x100..0x22B for >1 MiB unmapped MDL tests
 */
#define SIM_LOW_BUF_MB   4u
#define SIM_LOW_BUF_SZ   (SIM_LOW_BUF_MB * 1024u * 1024u)
static uint8_t  g_sim_ram[SIM_LOW_BUF_SZ];
static uint8_t  g_sim_12m_win[65536];
static uint8_t  g_sim_32m_win[65536];
static uint8_t  g_sim_268m_win[65536];
static uint8_t  g_sim_mdl_pages[300][4096];

typedef struct {
    uint64_t off;
    int      used;
    uint8_t  data[4096];
} SPARSE_PAGE;
#define MAX_SPARSE_PAGES 600
static SPARSE_PAGE g_sparse[MAX_SPARSE_PAGES];

static int      g_map_fail_on_call     = 0; /* 1-based call index to fail; 0 = never */
static int      g_map_call_count       = 0;
static int      g_active_maps          = 0;
static int      g_pool_fail_next       = 0;
static int      g_active_pool          = 0;
static int      g_hole_mb              = -1;
static int      g_alias_64m_to_last    = 0; /* ONLY 64 MiB aliases last page */
static int      g_alias_63m_to_last    = 0; /* ONLY 63 MiB aliases last page */
static int      g_clear_a25            = 0; /* Simulate stuck-0 A25: offset &= ~(1ULL << 25) */
static int      g_local_alias_src_mb   = -1; /* M01: remap [src_mb, src_mb+1) MiB -> [dst_mb, dst_mb+1) MiB */
static int      g_local_alias_dst_mb   = -1;
static uint64_t g_sim_vol_bytes        = 128ULL * 1024ULL * 1024ULL;
static uint32_t g_mock_max_mb          = 0;
static WCHAR    g_mock_drive_ch        = 0;
static int      g_reg_open_ok          = 0;
static int      g_dev_created          = 0;
static uint8_t  g_fake_devobj[128];
static uint8_t  g_fake_drvobj[256];
static NTSTATUS g_last_irp_status      = 0;
static ULONG    g_last_irp_info        = 0;

static void reset_mocks(void)
{
    memset(g_fake_diag, 0, sizeof(g_fake_diag));
    memset(g_sim_ram, 0, sizeof(g_sim_ram));
    memset(g_sim_12m_win, 0, sizeof(g_sim_12m_win));
    memset(g_sim_32m_win, 0, sizeof(g_sim_32m_win));
    memset(g_sim_268m_win, 0, sizeof(g_sim_268m_win));
    memset(g_sim_mdl_pages, 0, sizeof(g_sim_mdl_pages));
    memset(g_sparse, 0, sizeof(g_sparse));
    memset(g_fake_devobj, 0, sizeof(g_fake_devobj));
    memset(g_fake_drvobj, 0, sizeof(g_fake_drvobj));
    g_map_fail_on_call   = 0;
    g_map_call_count     = 0;
    g_active_maps        = 0;
    g_pool_fail_next     = 0;
    g_active_pool        = 0;
    g_hole_mb            = -1;
    g_alias_64m_to_last  = 0;
    g_alias_63m_to_last  = 0;
    g_clear_a25          = 0;
    g_local_alias_src_mb = -1;
    g_local_alias_dst_mb = -1;
    g_sim_vol_bytes      = 128ULL * 1024ULL * 1024ULL;
    g_mock_max_mb        = 0;
    g_mock_drive_ch      = 0;
    g_reg_open_ok        = 0;
    g_dev_created        = 0;
    g_last_irp_status    = 0;
    g_last_irp_info      = 0;
    g_cache_sync_pre_l1  = 0;
    g_cache_sync_post_l1 = 0;
    g_cache_sync_pre_l2  = 0;
    g_cache_sync_post_l2 = 0;
    g_dev_created_had_dispatch = 0;
}

static uint8_t *get_sparse_page(uint64_t off)
{
    off &= ~0xFFFULL;
    for (int i = 0; i < MAX_SPARSE_PAGES; ++i) {
        if (g_sparse[i].used && g_sparse[i].off == off)
            return g_sparse[i].data;
    }
    for (int i = 0; i < MAX_SPARSE_PAGES; ++i) {
        if (!g_sparse[i].used) {
            g_sparse[i].used = 1;
            g_sparse[i].off  = off;
            memset(g_sparse[i].data, 0, 4096);
            return g_sparse[i].data;
        }
    }
    fprintf(stderr, "FAIL: sparse page pool exhausted!\n");
    exit(1);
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
    g_sim_vol_bytes = (uint64_t)hi_mb << 20;
}

/* Mocked NTOSKRNL exports */
NTSTATUS IoCreateDevice(PVOID DriverObject, ULONG DeviceExtensionSize,
                        UNICODE_STRING *DeviceName, ULONG DeviceType,
                        ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                        PVOID *DeviceObject)
{
    (void)DeviceExtensionSize; (void)DeviceName;
    (void)DeviceType; (void)DeviceCharacteristics; (void)Exclusive;
    UCHAR *drv = (UCHAR *)DriverObject;
    g_dev_created_had_dispatch =
        (*(PVOID *)(drv + 0x38u + IRP_MJ_READ * 4u) != NULL) &&
        (*(PVOID *)(drv + 0x38u + IRP_MJ_DEVICE_CONTROL * 4u) != NULL);
    g_dev_created = 1;
    *DeviceObject = g_fake_devobj;
    return STATUS_SUCCESS;
}

void IoDeleteDevice(PVOID DeviceObject) { (void)DeviceObject; g_dev_created = 0; }
NTSTATUS IoCreateSymbolicLink(UNICODE_STRING *SymLink, UNICODE_STRING *DeviceName)
{ (void)SymLink; (void)DeviceName; return STATUS_SUCCESS; }
NTSTATUS IoDeleteSymbolicLink(UNICODE_STRING *SymLink) { (void)SymLink; return STATUS_SUCCESS; }

void IofCompleteRequest(PVOID Irp, CHAR PriorityBoost)
{
    (void)PriorityBoost;
    g_last_irp_status = *(NTSTATUS *)((UCHAR *)Irp + 0x18u);
    g_last_irp_info   = *(ULONG *)((UCHAR *)Irp + 0x1cu);
}

PVOID ExAllocatePool(ULONG PoolType, ULONG NumberOfBytes)
{
    (void)PoolType;
    if (g_pool_fail_next) { g_pool_fail_next = 0; return NULL; }
    PVOID p = malloc(NumberOfBytes);
    if (p) ++g_active_pool;
    return p;
}

void ExFreePool(PVOID P)
{
    if (g_active_pool <= 0) { fprintf(stderr, "FAIL: ExFreePool underflow!\n"); exit(1); }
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

    if (pa >= 0x90000000ULL && pa + Bytes <= 0x90000000ULL + g_sim_vol_bytes) {
        uint64_t off = pa - 0x90000000ULL;
        if (g_clear_a25)
            off &= ~(1ULL << 25);

        if (g_local_alias_src_mb >= 0 && g_local_alias_dst_mb >= 0) {
            uint64_t src_base = (uint64_t)g_local_alias_src_mb << 20;
            if (off >= src_base && off + Bytes <= src_base + (1ULL << 20))
                off = (off - src_base) + ((uint64_t)g_local_alias_dst_mb << 20);
        }

        if (g_hole_mb >= 0 && off == ((uint64_t)g_hole_mb << 20))
            return NULL;

        uint64_t last_off = g_sim_vol_bytes - 4096ULL;
        if (Bytes == 4096u) {
            if (g_alias_64m_to_last && off == (64ULL << 20))
                off = last_off;
            if (g_alias_63m_to_last && off == (63ULL << 20))
                off = last_off;
        }

        if (off + Bytes <= SIM_LOW_BUF_SZ) {
            ++g_active_maps;
            return g_sim_ram + (size_t)off;
        }
        if (off >= (12ULL << 20) && off + Bytes <= (12ULL << 20) + sizeof(g_sim_12m_win)) {
            ++g_active_maps;
            return g_sim_12m_win + (size_t)(off - (12ULL << 20));
        }
        if (off >= (32ULL << 20) && off + Bytes <= (32ULL << 20) + sizeof(g_sim_32m_win)) {
            ++g_active_maps;
            return g_sim_32m_win + (size_t)(off - (32ULL << 20));
        }
        if (off >= (268ULL << 20) && off + Bytes <= (268ULL << 20) + sizeof(g_sim_268m_win)) {
            ++g_active_maps;
            return g_sim_268m_win + (size_t)(off - (268ULL << 20));
        }
        if (Bytes == 4096u) {
            ++g_active_maps;
            return get_sparse_page(off);
        }
    }
    return NULL;
}

void MmUnmapIoSpace(PVOID BaseAddress, ULONG Bytes)
{
    (void)BaseAddress; (void)Bytes;
    if (g_active_maps <= 0) { fprintf(stderr, "FAIL: MmUnmapIoSpace underflow!\n"); exit(1); }
    --g_active_maps;
}

NTSTATUS ZwOpenKey(HANDLE *KeyHandle, ULONG DesiredAccess, OBJECT_ATTRIBUTES *ObjectAttributes)
{
    (void)DesiredAccess; (void)ObjectAttributes;
    if (!g_reg_open_ok) return STATUS_NO_SUCH_DEVICE;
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
        kv->TitleIndex = 0; kv->Type = REG_DWORD; kv->DataLength = 4u;
        put_le32(kv->Data, g_mock_max_mb);
        *ResultLength = sizeof(*kv) + 4u;
        return STATUS_SUCCESS;
    }
    if (ValueName->Buffer[0] == 'D' && g_mock_drive_ch != 0u) {
        kv->TitleIndex = 0; kv->Type = REG_SZ; kv->DataLength = 4u;
        kv->Data[0] = (UCHAR)(g_mock_drive_ch & 0xffu);
        kv->Data[1] = 0u; kv->Data[2] = ':'; kv->Data[3] = 0u;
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

static bool boot_ram_range(uint32_t address, uint32_t length)
{
    return !(address & 3u) && length > 0u &&
           address >= 0x80300000u && address < 0x8ff00000u &&
           length <= (0x8ff00000u - address);
}

/* Mocked hardware crossbar registers for production ls2f_ensure_highmem_window_ops() tests */
static struct ls2f_xbar_win g_mock_xbar[4];
static int g_xbar_probe_ok        = 1;
static int g_xbar_corrupt_restore = 0;
static int g_xbar_wrote_mask_zero = 0;
static int g_xbar_low_overlap     = 0; /* M02: tracks any intermediate overlap on low 256 MiB */
static int g_xbar_write_count     = 0;
static int g_xbar_truncate_40bit  = 0;

static uint64_t mock_xbar_read(uint32_t pa)
{
    unsigned idx = (pa & 0x18u) >> 3;
    uint64_t v;
    if ((pa & 0x60u) == 0x00u) v = g_mock_xbar[idx].base;
    else if ((pa & 0x60u) == 0x20u) v = g_mock_xbar[idx].mask;
    else v = g_mock_xbar[idx].mmap;
    return g_xbar_truncate_40bit ? (v & 0x000000ffffffffffULL) : v;
}

static void mock_xbar_write(uint32_t pa, uint64_t val)
{
    ++g_xbar_write_count;
    unsigned idx = (pa & 0x18u) >> 3;
    if (g_xbar_truncate_40bit)
        val &= 0x000000ffffffffffULL;
    if ((pa & 0x60u) == 0x20u && val == 0ULL && g_mock_xbar[idx].base == 0ULL && g_mock_xbar[idx].mask != 0ULL)
        g_xbar_wrote_mask_zero = 1; /* Catch-all MASK=0 while BASE=0 */
    if (g_xbar_corrupt_restore && g_xbar_write_count > 10 && (pa & 0x60u) == 0x20u) {
        g_mock_xbar[idx].mask = 0x000000de00000000ULL;
        return;
    }
    if ((pa & 0x60u) == 0x00u)      g_mock_xbar[idx].base = val;
    else if ((pa & 0x60u) == 0x20u) g_mock_xbar[idx].mask = val;
    else                            g_mock_xbar[idx].mmap = val;

    /* M02: After EVERY single MMIO write, verify all 256 MiB of low RAM uniquely resolve to WIN0 DDR! */
    for (uint32_t m = 0u; m < 256u; ++m) {
        uint64_t ddr = 0ULL;
        if (!ls2f_resolve_ddr_1mb(g_mock_xbar, (uint64_t)m << 20, &ddr) || ddr != ((uint64_t)m << 20)) {
            g_xbar_low_overlap = 1;
            break;
        }
    }
}

static bool mock_xbar_probe(uint32_t base_lo, uint32_t size_mb)
{ (void)base_lo; (void)size_mb; return g_xbar_probe_ok != 0; }

/* Mocked Win32 filesystem + SCM + Registry wired DIRECTLY into production ylsetup_atomic.h */
typedef uint32_t BOOL;
typedef uint32_t DWORD;
typedef void    *HKEY;
typedef void    *SC_HANDLE;
typedef uint8_t  BYTE;
#define HKEY_LOCAL_MACHINE     ((HKEY)(uintptr_t)0x80000002u)
#define KEY_ALL_ACCESS         0x000F003Fu
#define SC_MANAGER_ALL_ACCESS  0x000F003Fu
#define SERVICE_ALL_ACCESS     0x000F01FFu

typedef struct {
    int exists;
    int content;
    int delete_on_reboot;
} MOCK_FILE;

static MOCK_FILE g_fs_dst, g_fs_new, g_fs_old;
static int g_fail_move_new     = 0;
static int g_fail_move_restore = 0;
static int g_lock_old_delete   = 0;
static int g_lock_dst_delete   = 0;

static DWORD g_mock_last_error = 0u;
static DWORD GetLastError(void) { return g_mock_last_error; }

typedef struct {
    DWORD  dwServiceType;
    DWORD  dwStartType;
    DWORD  dwErrorControl;
    WCHAR *lpBinaryPathName;
    WCHAR *lpLoadOrderGroup;
    DWORD  dwTagId;
    WCHAR *lpDependencies;
    WCHAR *lpServiceStartName;
    WCHAR *lpDisplayName;
} QUERY_SERVICE_CONFIGW;

static struct {
    /* Independent SCM state (separate from Registry state for M04-A!) */
    int   scm_exists;
    DWORD scm_type, scm_start, scm_err;
    WCHAR scm_bin[260], scm_grp[96], scm_disp[160];
    int   scm_grp_return_empty; /* 1 -> QueryServiceConfigW returns L"" when scm_grp[0]==0, else NULL */
    int   scm_change_calls;
    int   fail_query_svc_cfg;
    int   fail_change_svc_cfg;
    /* Independent Registry state */
    int   svc_key_exists;
    int   params_key_exists;
    int   has_type, has_start, has_err, has_img, has_disp, has_grp, has_letter;
    DWORD type, start, err;
    DWORD img_type, disp_type, grp_type, letter_type;
    WCHAR img[260], disp[160], grp[96], letter[16];
    int   fail_params_open;
    int   fail_params_create;
    int   fail_letter_set;
    int   fail_letter_query_on_call;
    int   letter_query_calls;
} g_reg_mock;

static void yl_wcpy(WCHAR *dst, const WCHAR *src, DWORD max_chars)
{
    DWORD i = 0u;
    while (i + 1u < max_chars && src[i]) { dst[i] = src[i]; ++i; }
    if (max_chars) dst[i] = 0u;
}

static void yl_wcat_ascii(WCHAR *dst, const char *s, DWORD max_chars)
{
    DWORD n = 0u;
    while (dst[n]) ++n;
    for (DWORD i = 0u; s[i] && n + 1u < max_chars; ++i)
        dst[n++] = (WCHAR)(unsigned char)s[i];
    if (max_chars) dst[n] = 0u;
}

static int w_ends_with_ascii(const WCHAR *w, const char *sfx)
{
    size_t wl = 0, sl = strlen(sfx);
    while (w[wl]) ++wl;
    if (wl < sl) return 0;
    for (size_t i = 0; i < sl; ++i)
        if (w[wl - sl + i] != (WCHAR)(unsigned char)sfx[i]) return 0;
    return 1;
}

static int w_eq_ascii(const WCHAR *w, const char *s)
{
    size_t i = 0;
    while (s[i]) {
        if (w[i] != (WCHAR)(unsigned char)s[i]) return 0;
        ++i;
    }
    return w[i] == 0u;
}

static MOCK_FILE *mock_resolve(const WCHAR *p)
{
    if (w_ends_with_ascii(p, ".new")) return &g_fs_new;
    if (w_ends_with_ascii(p, ".old")) return &g_fs_old;
    return &g_fs_dst;
}

static BOOL file_exists_w(const WCHAR *p) { return mock_resolve(p)->exists ? 1u : 0u; }

static BOOL DeleteFileW(const WCHAR *p)
{
    MOCK_FILE *f = mock_resolve(p);
    if (!f->exists) return 0u;
    if (f == &g_fs_old && g_lock_old_delete) return 0u;
    if (f == &g_fs_dst && g_lock_dst_delete) return 0u;
    f->exists = 0;
    return 1u;
}

static BOOL MoveFileW(const WCHAR *src, const WCHAR *dst)
{
    MOCK_FILE *s = mock_resolve(src), *d = mock_resolve(dst);
    if (!s->exists) return 0u;
    if (s == &g_fs_new && d == &g_fs_dst && g_fail_move_new) return 0u;
    if (s == &g_fs_old && d == &g_fs_dst && g_fail_move_restore) return 0u;
    *d = *s;
    s->exists = 0;
    return 1u;
}

static BOOL MoveFileExW(const WCHAR *src, const WCHAR *dst, DWORD flags)
{
    (void)dst; (void)flags;
    MOCK_FILE *s = mock_resolve(src);
    if (!s->exists) return 0u;
    s->delete_on_reboot = 1;
    return 1u;
}

static SC_HANDLE OpenSCManagerW(const WCHAR *m, const WCHAR *d, DWORD a)
{ (void)m; (void)d; (void)a; g_mock_last_error = 0u; return (SC_HANDLE)(uintptr_t)1u; }
static SC_HANDLE OpenServiceW(SC_HANDLE s, const WCHAR *n, DWORD a)
{
    (void)s; (void)n; (void)a;
    if (g_reg_mock.scm_exists) { g_mock_last_error = 0u; return (SC_HANDLE)(uintptr_t)2u; }
    g_mock_last_error = 1060u; /* ERROR_SERVICE_DOES_NOT_EXIST */
    return 0;
}
static BOOL QueryServiceConfigW(SC_HANDLE s, QUERY_SERVICE_CONFIGW *cfg, DWORD cb_buf, DWORD *pcb_needed)
{
    (void)s;
    if (!g_reg_mock.scm_exists || g_reg_mock.fail_query_svc_cfg) {
        g_mock_last_error = 5u;
        return 0u;
    }
    if (cb_buf < sizeof(QUERY_SERVICE_CONFIGW)) {
        if (pcb_needed) *pcb_needed = (DWORD)sizeof(QUERY_SERVICE_CONFIGW);
        g_mock_last_error = 122u;
        return 0u;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->dwServiceType    = g_reg_mock.scm_type;
    cfg->dwStartType      = g_reg_mock.scm_start;
    cfg->dwErrorControl   = g_reg_mock.scm_err;
    cfg->lpBinaryPathName = g_reg_mock.scm_bin[0] ? g_reg_mock.scm_bin : 0;
    cfg->lpLoadOrderGroup = g_reg_mock.scm_grp[0] ? g_reg_mock.scm_grp
                          : (g_reg_mock.scm_grp_return_empty ? g_reg_mock.scm_grp : 0);
    cfg->lpDisplayName    = g_reg_mock.scm_disp[0] ? g_reg_mock.scm_disp : 0;
    if (pcb_needed) *pcb_needed = (DWORD)sizeof(QUERY_SERVICE_CONFIGW);
    return 1u;
}
static BOOL DeleteService(SC_HANDLE s)
{ (void)s; if (!g_reg_mock.scm_exists) return 0u; g_reg_mock.scm_exists = 0; return 1u; }
static BOOL ChangeServiceConfigW(SC_HANDLE s, DWORD t, DWORD st, DWORD e, const WCHAR *b,
                                 const WCHAR *g, DWORD *tg, const WCHAR *dp, const WCHAR *o,
                                 const WCHAR *pw, const WCHAR *dn)
{
    (void)s; (void)tg; (void)dp; (void)o; (void)pw;
    if (g_reg_mock.fail_change_svc_cfg) {
        g_mock_last_error = 5u;
        return 0u;
    }
    ++g_reg_mock.scm_change_calls;
    g_reg_mock.scm_type = t; g_reg_mock.scm_start = st; g_reg_mock.scm_err = e;
    if (b) yl_wcpy(g_reg_mock.scm_bin, b, 260u);
    if (g) yl_wcpy(g_reg_mock.scm_grp, g, 96u);
    if (dn) yl_wcpy(g_reg_mock.scm_disp, dn, 160u);
    return 1u;
}
static BOOL CloseServiceHandle(SC_HANDLE h) { (void)h; return 1u; }

#define MOCK_HK_SVC    ((HKEY)(uintptr_t)0x10u)
#define MOCK_HK_PARAMS ((HKEY)(uintptr_t)0x20u)

static LONG RegOpenKeyExW(HKEY hk, const WCHAR *sub, DWORD opt, DWORD sam, HKEY *out)
{
    (void)hk; (void)opt; (void)sam;
    if (w_ends_with_ascii(sub, "Parameters")) {
        if (g_reg_mock.fail_params_open) return 5; /* ERROR_ACCESS_DENIED */
        if (!g_reg_mock.params_key_exists) return 2;
        *out = MOCK_HK_PARAMS;
        return 0;
    }
    if (!g_reg_mock.svc_key_exists) return 2;
    *out = MOCK_HK_SVC;
    return 0;
}

static LONG RegCreateKeyExW(HKEY hk, const WCHAR *sub, DWORD res, WCHAR *cls, DWORD opt,
                            DWORD sam, PVOID sa, HKEY *out, DWORD *disp)
{
    (void)hk; (void)res; (void)cls; (void)opt; (void)sam; (void)sa;
    if (disp) *disp = 1u;
    if (w_ends_with_ascii(sub, "Parameters")) {
        if (g_reg_mock.fail_params_create) {
            --g_reg_mock.fail_params_create;
            return 5;
        }
        g_reg_mock.params_key_exists = 1;
        *out = MOCK_HK_PARAMS;
        return 0;
    }
    g_reg_mock.svc_key_exists = 1;
    *out = MOCK_HK_SVC;
    return 0;
}

static LONG RegDeleteKeyW(HKEY hk, const WCHAR *sub)
{
    (void)hk;
    if (w_ends_with_ascii(sub, "Parameters")) {
        if (!g_reg_mock.params_key_exists) return 2;
        g_reg_mock.params_key_exists = 0;
        g_reg_mock.has_letter = 0;
        return 0;
    }
    if (w_ends_with_ascii(sub, "Security") || w_ends_with_ascii(sub, "Enum"))
        return 2;
    if (g_reg_mock.params_key_exists) return 5; /* Cannot delete parent with subkey */
    if (!g_reg_mock.svc_key_exists) return 2;
    g_reg_mock.svc_key_exists = 0;
    return 0;
}

static LONG RegDeleteValueW(HKEY hk, const WCHAR *name)
{
    if (hk == MOCK_HK_PARAMS && name[0] == 'D') { g_reg_mock.has_letter = 0; return 0; }
    if (hk == MOCK_HK_SVC) {
        if (name[0] == 'T') g_reg_mock.has_type  = 0;
        if (name[0] == 'S') g_reg_mock.has_start = 0;
        if (name[0] == 'E') g_reg_mock.has_err   = 0;
        if (name[0] == 'I') g_reg_mock.has_img   = 0;
        if (name[0] == 'D') g_reg_mock.has_disp  = 0;
        if (name[0] == 'G') g_reg_mock.has_grp   = 0;
    }
    return 0;
}

static LONG RegQueryValueExW(HKEY hk, const WCHAR *name, DWORD *res, DWORD *type, BYTE *data, DWORD *cb)
{
    (void)res;
    if (hk == MOCK_HK_PARAMS && name[0] == 'D') {
        ++g_reg_mock.letter_query_calls;
        if (g_reg_mock.fail_letter_query_on_call > 0 &&
            g_reg_mock.letter_query_calls == g_reg_mock.fail_letter_query_on_call)
            return 5; /* ERROR_ACCESS_DENIED */
        if (!g_reg_mock.has_letter) return 2;
        *type = g_reg_mock.letter_type ? g_reg_mock.letter_type : REG_SZ;
        DWORD n = 0u; while (g_reg_mock.letter[n]) ++n;
        DWORD need = (n + 1u) * 2u;
        memcpy(data, g_reg_mock.letter, need);
        *cb = need;
        return 0;
    }
    if (hk == MOCK_HK_SVC) {
        if (name[0] == 'T' && g_reg_mock.has_type)  { *type = REG_DWORD; memcpy(data, &g_reg_mock.type, 4);  *cb = 4; return 0; }
        if (name[0] == 'S' && g_reg_mock.has_start) { *type = REG_DWORD; memcpy(data, &g_reg_mock.start, 4); *cb = 4; return 0; }
        if (name[0] == 'E' && g_reg_mock.has_err)   { *type = REG_DWORD; memcpy(data, &g_reg_mock.err, 4);   *cb = 4; return 0; }
        if (name[0] == 'I' && g_reg_mock.has_img) {
            *type = g_reg_mock.img_type ? g_reg_mock.img_type : REG_SZ;
            DWORD n = 0u; while (g_reg_mock.img[n]) ++n;
            DWORD need = (n + 1u) * 2u;
            memcpy(data, g_reg_mock.img, need); *cb = need; return 0;
        }
        if (name[0] == 'D' && g_reg_mock.has_disp) {
            *type = g_reg_mock.disp_type ? g_reg_mock.disp_type : REG_SZ;
            DWORD n = 0u; while (g_reg_mock.disp[n]) ++n;
            DWORD need = (n + 1u) * 2u;
            memcpy(data, g_reg_mock.disp, need); *cb = need; return 0;
        }
        if (name[0] == 'G' && g_reg_mock.has_grp) {
            *type = g_reg_mock.grp_type ? g_reg_mock.grp_type : REG_SZ;
            DWORD n = 0u; while (g_reg_mock.grp[n]) ++n;
            DWORD need = (n + 1u) * 2u;
            memcpy(data, g_reg_mock.grp, need); *cb = need; return 0;
        }
    }
    return 2;
}

static LONG RegSetValueExW(HKEY hk, const WCHAR *name, DWORD res, DWORD type, const BYTE *data, DWORD cb)
{
    (void)res;
    if (hk == MOCK_HK_PARAMS && name[0] == 'D') {
        if (g_reg_mock.fail_letter_set) { --g_reg_mock.fail_letter_set; return 5; }
        g_reg_mock.has_letter  = 1;
        g_reg_mock.letter_type = type;
        memset(g_reg_mock.letter, 0, sizeof(g_reg_mock.letter));
        memcpy(g_reg_mock.letter, data, cb < sizeof(g_reg_mock.letter) ? cb : sizeof(g_reg_mock.letter));
        return 0;
    }
    if (hk == MOCK_HK_SVC) {
        if (name[0] == 'T' && type == REG_DWORD) { g_reg_mock.has_type = 1;  memcpy(&g_reg_mock.type, data, 4);  return 0; }
        if (name[0] == 'S' && type == REG_DWORD) { g_reg_mock.has_start = 1; memcpy(&g_reg_mock.start, data, 4); return 0; }
        if (name[0] == 'E' && type == REG_DWORD) { g_reg_mock.has_err = 1;   memcpy(&g_reg_mock.err, data, 4);   return 0; }
        if (name[0] == 'I') { g_reg_mock.has_img = 1;  g_reg_mock.img_type = type;  memset(g_reg_mock.img, 0, sizeof(g_reg_mock.img));  memcpy(g_reg_mock.img, data, cb < sizeof(g_reg_mock.img) ? cb : sizeof(g_reg_mock.img));  return 0; }
        if (name[0] == 'D') { g_reg_mock.has_disp = 1; g_reg_mock.disp_type = type; memset(g_reg_mock.disp, 0, sizeof(g_reg_mock.disp)); memcpy(g_reg_mock.disp, data, cb < sizeof(g_reg_mock.disp) ? cb : sizeof(g_reg_mock.disp)); return 0; }
        if (name[0] == 'G') { g_reg_mock.has_grp = 1;  g_reg_mock.grp_type = type;  memset(g_reg_mock.grp, 0, sizeof(g_reg_mock.grp));  memcpy(g_reg_mock.grp, data, cb < sizeof(g_reg_mock.grp) ? cb : sizeof(g_reg_mock.grp));  return 0; }
    }
    return 0;
}

static LONG RegCloseKey(HKEY hk) { (void)hk; return 0; }

#include "../tools/gui/ylsetup_atomic.h"

static void reset_mock_fs(int dst_exists, int dst_content, int new_exists, int new_content)
{
    memset(&g_fs_dst, 0, sizeof(g_fs_dst));
    memset(&g_fs_new, 0, sizeof(g_fs_new));
    memset(&g_fs_old, 0, sizeof(g_fs_old));
    g_fs_dst.exists  = dst_exists;
    g_fs_dst.content = dst_content;
    g_fs_new.exists  = new_exists;
    g_fs_new.content = new_content;
    g_fail_move_new     = 0;
    g_fail_move_restore = 0;
    g_lock_old_delete   = 0;
    g_lock_dst_delete   = 0;
}

static BOOL mock_extract_ok_cb(const WCHAR *dst, YL_REPLACE_TX *tx)
{
    WCHAR p_new[260];
    yl_wcpy(p_new, dst, 252u);
    yl_wcat_ascii(p_new, ".new", 260u);
    g_fs_new.exists  = 1;
    g_fs_new.content = 0x2222;
    return yl_atomic_replace_begin(p_new, dst, tx);
}

static BOOL mock_install_svc_ok_cb(void)
{
    if (g_reg_mock.scm_exists) {
        /* Existing service: update SCM independently via ChangeServiceConfigW (ignoring fail_change_svc_cfg during install) */
        int saved_fail = g_reg_mock.fail_change_svc_cfg;
        g_reg_mock.fail_change_svc_cfg = 0;
        ChangeServiceConfigW((SC_HANDLE)(uintptr_t)2u, 1u, 1u, 0u,
                             u"\\SystemRoot\\System32\\drivers\\ylramd.sys",
                             u"Extended Base", 0, 0, 0, 0, u"Yeeloong 8089B RAMDisk");
        g_reg_mock.fail_change_svc_cfg = saved_fail;
    } else {
        g_reg_mock.scm_exists = 1;
        g_reg_mock.scm_type = 1u; g_reg_mock.scm_start = 1u; g_reg_mock.scm_err = 0u;
        yl_wcpy(g_reg_mock.scm_bin, u"\\SystemRoot\\System32\\drivers\\ylramd.sys", 260u);
    }
    g_reg_mock.svc_key_exists = 1;
    g_reg_mock.has_type       = 1; g_reg_mock.type  = 1u;
    g_reg_mock.has_start      = 1; g_reg_mock.start = 1u;
    g_reg_mock.has_err        = 1; g_reg_mock.err   = 0u;
    g_reg_mock.has_img        = 1; g_reg_mock.img_type = REG_SZ;
    yl_wcpy(g_reg_mock.img, u"\\SystemRoot\\System32\\drivers\\ylramd.sys", 260u);
    g_reg_mock.has_disp       = 1; g_reg_mock.disp_type = REG_SZ;
    yl_wcpy(g_reg_mock.disp, u"Yeeloong 8089B RAMDisk", 160u);
    g_reg_mock.has_grp        = 1; g_reg_mock.grp_type = REG_SZ;
    yl_wcpy(g_reg_mock.grp, u"Extended Base", 96u);
    return 1u;
}

static void seed_existing_svc_mock(DWORD start_val, DWORD img_type, int has_reg_img, WCHAR letter_ch, DWORD letter_type)
{
    memset(&g_reg_mock, 0, sizeof(g_reg_mock));
    g_reg_mock.scm_exists = 1;
    g_reg_mock.scm_type   = 1u;
    g_reg_mock.scm_start  = start_val;
    g_reg_mock.scm_err    = 1u;
    yl_wcpy(g_reg_mock.scm_bin, u"\\SystemRoot\\System32\\drivers\\ylramd.sys", 260u);
    g_reg_mock.svc_key_exists    = 1;
    g_reg_mock.params_key_exists = 1;
    g_reg_mock.has_type  = 1; g_reg_mock.type  = 1u;
    g_reg_mock.has_start = 1; g_reg_mock.start = start_val;
    g_reg_mock.has_err   = 1; g_reg_mock.err   = 1u;
    if (has_reg_img) {
        g_reg_mock.has_img  = 1;
        g_reg_mock.img_type = img_type;
        yl_wcpy(g_reg_mock.img,
                img_type == REG_EXPAND_SZ ? u"%SystemRoot%\\System32\\drivers\\ylramd.sys"
                                          : u"\\SystemRoot\\System32\\drivers\\ylramd.sys", 260u);
    }
    if (letter_ch) {
        g_reg_mock.has_letter  = 1;
        g_reg_mock.letter_type = letter_type;
        g_reg_mock.letter[0] = letter_ch;
        g_reg_mock.letter[1] = ':';
        g_reg_mock.letter[2] = 0u;
    }
}

/* Mocked disk fixture for NT351-R3 production arc_eval_strict_setup_target() */
typedef struct {
    int sectors[4];
    int valid_tag[4];
    int setupldr[4];
    int osloader[4]; /* Ignored by strict Setup target selection! */
} MOCK_DISK_R3;

static int r3_has_sectors(void *c, unsigned n)   { return ((MOCK_DISK_R3 *)c)->sectors[n - 1]; }
static int r3_has_valid_tag(void *c, unsigned n) { return ((MOCK_DISK_R3 *)c)->valid_tag[n - 1]; }
static int r3_has_setupldr(void *c, unsigned n)  { return ((MOCK_DISK_R3 *)c)->setupldr[n - 1]; }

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
    /* === 1. NT351-R1: Loongson-2F Crossbar Full-Window Pre-Check & Zero-Write Guarantees === */
    struct ls2f_xbar_win yeeloong_1g[4] = {
        { 0x00000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL },
        { 0x10000000ULL, 0xFFFFFFFFF0000000ULL, 0x10000001ULL },
        { 0x80000000ULL, 0xFFFFFFFF80000000ULL, 0x00000000ULL },
        { 0ULL, 0ULL, 0ULL }
    };
    CHECK(ls2f_verify_highmem_windows(yeeloong_1g, 0x90000000ULL, 256u),  "R1: accept 512 MiB board");
    CHECK(ls2f_verify_highmem_windows(yeeloong_1g, 0x90000000ULL, 768u),  "R1: accept 1 GiB board");
    CHECK(ls2f_verify_highmem_windows(yeeloong_1g, 0x90000000ULL, 1792u), "R1/M08: accept 1792 MiB (2 GiB board cap)");
    CHECK(!ls2f_verify_highmem_windows(yeeloong_1g, 0x90000000ULL, 1793u), "M08: reject 1793 MiB (>1792 MiB bootloader cap)");
    CHECK(!ls2f_verify_highmem_windows(yeeloong_1g, 0x90000000ULL, 2048u), "R1: reject >2 GiB window");

    /* M06 restored: reject PCI port, low-DDR alias, all-zero, non-contiguous mask, cross-DDR alias */
    {
        struct ls2f_xbar_win bad_pci[4] = {
            { 0x00000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL },
            { 0x10000000ULL, 0xFFFFFFFFF0000000ULL, 0x10000001ULL },
            { 0x80000000ULL, 0xFFFFFFFF80000000ULL, 0x00000001ULL },
            { 0ULL, 0ULL, 0ULL }
        };
        CHECK(!ls2f_verify_highmem_windows(bad_pci, 0x90000000ULL, 256u), "M06: reject non-DDR PCI high window");

        struct ls2f_xbar_win bad_low_alias[4] = {
            { 0x00000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL },
            { 0x10000000ULL, 0xFFFFFFFFF0000000ULL, 0x10000001ULL },
            { 0x90000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL },
            { 0ULL, 0ULL, 0ULL }
        };
        CHECK(!ls2f_verify_highmem_windows(bad_low_alias, 0x90000000ULL, 256u), "M06: reject high window aliasing low DDR 0");

        struct ls2f_xbar_win bad_zero[4] = { {0,0,0}, {0,0,0}, {0,0,0}, {0,0,0} };
        CHECK(!ls2f_verify_highmem_windows(bad_zero, 0x90000000ULL, 256u), "M06: reject all-zero crossbar");

        struct ls2f_xbar_win bad_noncontig[4] = {
            { 0x00000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL },
            { 0x10000000ULL, 0xFFFFFFFFF0000000ULL, 0x10000001ULL },
            { 0x80000000ULL, 0xFFFFFFFFD0000000ULL, 0x00000000ULL },
            { 0ULL, 0ULL, 0ULL }
        };
        CHECK(!ls2f_verify_highmem_windows(bad_noncontig, 0x90000000ULL, 256u), "M06: reject non-contiguous mask");

        struct ls2f_xbar_win bad_cross_ddr[4] = {
            { 0x00000000ULL, 0xFFFFFFFFF0000000ULL, 0x20000000ULL },
            { 0x10000000ULL, 0xFFFFFFFFF0000000ULL, 0x10000001ULL },
            { 0x90000000ULL, 0xFFFFFFFFF0000000ULL, 0x20000000ULL },
            { 0ULL, 0ULL, 0ULL }
        };
        CHECK(!ls2f_verify_highmem_windows(bad_cross_ddr, 0x90000000ULL, 256u), "M06: reject high window aliasing non-zero low DDR");
    }

    struct ls2f_xbar_win linux_win3_1g[4] = {
        { 0x00000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL },
        { 0x10000000ULL, 0xFFFFFFFFF0000000ULL, 0x10000001ULL },
        { 0ULL, 0ULL, 0ULL },
        { 0x80000000ULL, 0xFFFFFFFFC0000000ULL, 0x80000000ULL }
    };
    CHECK(ls2f_verify_highmem_windows(linux_win3_1g, 0x90000000ULL, 768u),
          "R1: accept Linux mem.c CPU_WIN3 MMAP=0x80000000");

    struct ls2f_xbar_win w3_mask0_nonddr = { 0ULL, 0ULL, 0x00000001ULL };
    CHECK(!ls2f_win3_safe_to_reprogram(&w3_mask0_nonddr), "R1: refuse BASE=0/MASK=0/MMAP!=0 slot");

    const struct ls2f_xbar_ops mock_ops = { mock_xbar_read, mock_xbar_write, mock_xbar_probe };
    struct ls2f_xbar_win pmon_no_win3[4] = {
        { 0x00000000ULL, 0xFFFFFFFFF0000000ULL, 0x00000000ULL },
        { 0x10000000ULL, 0xFFFFFFFFF0000000ULL, 0x10000001ULL },
        { 0ULL, 0ULL, 0ULL },
        { 0ULL, 0ULL, 0ULL }
    };

    /* Control: programs WIN3 cleanly -> rc=2, zero MASK=0 writes */
    memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
    g_xbar_probe_ok = 1; g_xbar_corrupt_restore = 0; g_xbar_wrote_mask_zero = 0; g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 2u && !g_xbar_wrote_mask_zero,
          "R1: control WIN3 programming succeeds (rc=2, 0 MASK=0 writes)");

    /* Codex R1 subcase A: WIN2 = 256 MiB non-DDR at 0x90000000 -> rc=0 AND 0 MMIO writes! */
    memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
    g_mock_xbar[2].base = 0x90000000ULL;
    g_mock_xbar[2].mask = 0xFFFFFFFFF0000000ULL;
    g_mock_xbar[2].mmap = 0x90000001ULL;
    g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 0u && g_xbar_write_count == 0,
          "R1: WIN2 conflict at 0x90000000 exits before touching hardware (0 MMIO writes)");

    /* Codex R1 subcase B: WIN2 = 256 MiB non-DDR at 0x80000000 (inside 1 GiB WIN3 prefix!) -> rc=0 AND 0 MMIO writes! */
    memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
    g_mock_xbar[2].base = 0x80000000ULL;
    g_mock_xbar[2].mask = 0xFFFFFFFFF0000000ULL;
    g_mock_xbar[2].mmap = 0x80000001ULL;
    g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 0u && g_xbar_write_count == 0,
          "R1: WIN2 conflict in [0x80000000, 0x90000000) prefix exits with 0 MMIO writes");

    /* Rounded-up tail conflict: highmem=700 MiB -> 1 GiB WIN3 [0x80000000, 0xC0000000), WIN2 at 0xBC000000 -> rc=0, 0 writes */
    memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
    g_mock_xbar[2].base = 0xBC000000ULL;
    g_mock_xbar[2].mask = 0xFFFFFFFFFC000000ULL;
    g_mock_xbar[2].mmap = 0xBC000001ULL;
    g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 700u) == 0u && g_xbar_write_count == 0,
          "R1: WIN2 conflict in rounded-up power-of-two tail exits with 0 MMIO writes");

    /* Probe failure -> clean rollback -> rc=0 with ZERO intermediate low-256M overlap (M02) */
    memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
    g_xbar_probe_ok = 0; g_xbar_corrupt_restore = 0; g_xbar_wrote_mask_zero = 0; g_xbar_low_overlap = 0; g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 0u &&
          ls2f_win_is_unused(&g_mock_xbar[3]) && !g_xbar_wrote_mask_zero && !g_xbar_low_overlap,
          "R1/M02: all-zero WIN3 rollback has ZERO transient overlap on low 256 MiB");

    /* M02: Non-zero PMON placeholder rollback on probe failure -> ZERO low-256M overlap */
    memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
    g_mock_xbar[3].base = 0xFFFFFFFFF0000000ULL;
    g_mock_xbar[3].mask = 0xFFFFFFFFFFF00000ULL;
    g_mock_xbar[3].mmap = 0ULL;
    g_xbar_probe_ok = 0; g_xbar_corrupt_restore = 0; g_xbar_low_overlap = 0; g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 0u &&
          g_mock_xbar[3].base == 0xFFFFFFFFF0000000ULL && g_mock_xbar[3].mask == 0xFFFFFFFFFFF00000ULL &&
          g_mock_xbar[3].mmap == 0ULL && !g_xbar_low_overlap,
          "M02: PMON placeholder WIN3 rollback restores tuple with ZERO low-256M overlap");

    /* M02: Pre-existing 0x80000000 DDR WIN3 rollback on probe failure -> ZERO low-256M overlap */
    memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
    g_mock_xbar[3].base = 0x80000000ULL;
    g_mock_xbar[3].mask = 0xFFFFFFFFE0000000ULL;
    g_mock_xbar[3].mmap = 0x80000000ULL;
    g_xbar_probe_ok = 0; g_xbar_corrupt_restore = 0; g_xbar_low_overlap = 0; g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 0u &&
          g_mock_xbar[3].base == 0x80000000ULL && g_mock_xbar[3].mask == 0xFFFFFFFFE0000000ULL &&
          g_mock_xbar[3].mmap == 0x80000000ULL && !g_xbar_low_overlap,
          "M02: pre-existing DDR WIN3 rollback restores tuple with ZERO low-256M overlap");

    memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
    g_xbar_probe_ok = 0; g_xbar_corrupt_restore = 1; g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 3u,
          "R1: rollback readback mismatch returns fatal rc=3");

    /* Real Loongson-2F silicon 40-bit crossbar readback (bits [63:40] == 0) */
    const struct ls2f_xbar_win pmon_40bit[4] = {
        { 0x00000000ULL, 0x000000FFF0000000ULL, 0x00000000ULL },
        { 0x10000000ULL, 0x000000FFF0000000ULL, 0x10000001ULL },
        { 0ULL, 0ULL, 0ULL },
        { 0ULL, 0ULL, 0ULL }
    };
    g_xbar_truncate_40bit = 1;
    memcpy(g_mock_xbar, pmon_40bit, sizeof(g_mock_xbar));
    g_xbar_probe_ok = 1; g_xbar_corrupt_restore = 0; g_xbar_wrote_mask_zero = 0; g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 2u &&
          g_mock_xbar[3].mask == 0x000000FFC0000000ULL && !g_xbar_wrote_mask_zero,
          "R1-40b: real Loongson-2F 40-bit MASK/MMAP readback programs WIN3 (rc=2)");

    /* 40-bit PMON-preconfigured WIN3 (with non-port low MMAP attr bits) -> XBAR=OK (rc=1) */
    g_mock_xbar[3].base = 0x80000000ULL;
    g_mock_xbar[3].mask = 0x000000FFC0000000ULL;
    g_mock_xbar[3].mmap = 0x80000010ULL; /* DDR port 0 with reserved/cache attr bit */
    g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 1u && g_xbar_write_count == 0,
          "R1-40b: preconfigured 40-bit PMON WIN3 accepted as XBAR=OK (rc=1, 0 writes)");

    /* 40-bit probe failure -> clean rollback -> rc=0 */
    memcpy(g_mock_xbar, pmon_40bit, sizeof(g_mock_xbar));
    g_xbar_probe_ok = 0; g_xbar_corrupt_restore = 0; g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 0u && ls2f_win_is_unused(&g_mock_xbar[3]),
          "R1-40b: 40-bit probe failure rolls back WIN3 cleanly -> rc=0");

    /* 40-bit park constants must fit in 40 bits and stay strictly above 36-bit PA [0, 64 GiB) */
    CHECK((LS2F_XBAR_PARK_BASE & ~0x000000ffffffffffULL) == 0ULL &&
          (LS2F_XBAR_PARK_MASK & ~0x000000ffffffffffULL) == 0ULL &&
          LS2F_XBAR_PARK_BASE >= (1ULL << 36),
          "R1-40b: LS2F_XBAR_PARK_BASE/MASK are valid 40-bit values outside 36-bit PA");

    /* 40-bit / 64-bit / 32-bit mask encoding validation & invalid upper-bit rejection */
    {
        uint64_t inv = 0ULL;
        CHECK(ls2f_valid_xbar_mask(0x000000FFE0000000ULL, &inv) && inv == 0x1FFFFFFFULL &&
              ls2f_valid_xbar_mask(0x000000FFC0000000ULL, &inv) && inv == 0x3FFFFFFFULL &&
              ls2f_valid_xbar_mask(0x000000FF80000000ULL, &inv) && inv == 0x7FFFFFFFULL &&
              ls2f_valid_xbar_mask(0xFFFFFFFFC0000000ULL, &inv) && inv == 0x3FFFFFFFULL &&
              ls2f_valid_xbar_mask(0x00000000C0000000ULL, &inv) && inv == 0x3FFFFFFFULL &&
              !ls2f_valid_xbar_mask(0x000000FEC0000000ULL, &inv) &&
              !ls2f_valid_xbar_mask(0x000000FFD0000000ULL, &inv) &&
              !ls2f_valid_xbar_mask(0x0000000000000000ULL, &inv),
              "R1-40b: accepts 40b/64b/32b masks (512M/1G/2G) & rejects invalid hi/non-contiguous/zero");
    }

    /* 40-bit pre-existing smaller 512 MiB WIN3 safely upgraded to 1 GiB (0 MASK=0 writes) */
    memcpy(g_mock_xbar, pmon_40bit, sizeof(g_mock_xbar));
    g_mock_xbar[3].base = 0x80000000ULL;
    g_mock_xbar[3].mask = 0x000000FFE0000000ULL; /* 512 MiB only -> too small for 768 MiB highmem */
    g_mock_xbar[3].mmap = 0x80000000ULL;
    g_xbar_probe_ok = 1; g_xbar_corrupt_restore = 0; g_xbar_wrote_mask_zero = 0; g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 2u &&
          g_mock_xbar[3].mask == 0x000000FFC0000000ULL && !g_xbar_wrote_mask_zero,
          "R1-40b: upgrades pre-existing 40-bit 512 MiB WIN3 to 1 GiB without MASK=0");

    /* 40-bit WIN2 prefix conflict -> rc=0 with 0 MMIO writes */
    memcpy(g_mock_xbar, pmon_40bit, sizeof(g_mock_xbar));
    g_mock_xbar[2].base = 0x80000000ULL;
    g_mock_xbar[2].mask = 0x000000FFF0000000ULL;
    g_mock_xbar[2].mmap = 0x80000001ULL;
    g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 0u && g_xbar_write_count == 0,
          "R1-40b: 40-bit WIN2 prefix conflict exits with 0 MMIO writes");
    g_xbar_truncate_40bit = 0;

    /* Real Yeeloong 8089B PMON unused CPU_WIN3 reset placeholder (64-bit sign-extended BASE=0xFFFFFFFF_F0000000 / FFF00000) */
    memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
    g_mock_xbar[3].base = 0xFFFFFFFFF0000000ULL;
    g_mock_xbar[3].mask = 0xFFFFFFFFFFF00000ULL;
    g_mock_xbar[3].mmap = 0x0000000000000000ULL;
    g_xbar_probe_ok = 1; g_xbar_corrupt_restore = 0; g_xbar_wrote_mask_zero = 0; g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 2u &&
          g_mock_xbar[3].mask == 0xFFFFFFFFC0000000ULL && !g_xbar_wrote_mask_zero,
          "R1-PMON: reprograms 8089B PMON unused WIN3 placeholder 0xFFFFFFFF_F0000000 -> rc=2");

    memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
    g_mock_xbar[3].base = 0xFFFFFFFFFFF00000ULL;
    g_mock_xbar[3].mask = 0xFFFFFFFFFFF00000ULL;
    g_mock_xbar[3].mmap = 0x0000000000000000ULL;
    g_xbar_probe_ok = 1; g_xbar_wrote_mask_zero = 0; g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 2u && !g_xbar_wrote_mask_zero,
          "R1-PMON: reprograms 8089B PMON unused WIN3 placeholder 0xFFFFFFFF_FFF00000 -> rc=2");

    /* Negative guards + M05: non-DDR port, non-1MiB mask, non-zero DDR offset, non-zero MMAP[19:2], or other BASE */
    {
        const struct ls2f_xbar_win bad_w3[10] = {
            { 0xFFFFFFFFF0000000ULL, 0xFFFFFFFFFFF00000ULL, 0x0000000000000001ULL }, /* PCI port */
            { 0xFFFFFFFFF0000000ULL, 0xFFFFFFFFF0000000ULL, 0x0000000000000000ULL }, /* 256 MiB != 1 MiB */
            { 0xFFFFFFFFF0000000ULL, 0xFFFFFFFFFFF00000ULL, 0x0000000010000000ULL }, /* non-zero MMAP offset */
            { 0xFFFFFFFFE0000000ULL, 0xFFFFFFFFFFF00000ULL, 0x0000000000000000ULL }, /* unrelated BASE */
            /* M05: non-zero low MMAP bits [19:2] across 64b/40b/32b & both BASEs MUST be rejected with 0 writes */
            { 0xFFFFFFFFF0000000ULL, 0xFFFFFFFFFFF00000ULL, 0x0000000000000010ULL },
            { 0xFFFFFFFFFFF00000ULL, 0xFFFFFFFFFFF00000ULL, 0x0000000000000010ULL },
            { 0x000000FFF0000000ULL, 0x000000FFFFF00000ULL, 0x0000000000000010ULL },
            { 0x000000FFFFF00000ULL, 0x000000FFFFF00000ULL, 0x0000000000000010ULL },
            { 0x00000000F0000000ULL, 0x00000000FFF00000ULL, 0x0000000000000010ULL },
            { 0x00000000FFF00000ULL, 0x00000000FFF00000ULL, 0x0000000000000004ULL },
        };
        int all_rejected = 1;
        for (int b = 0; b < 10; ++b) {
            memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
            g_mock_xbar[3] = bad_w3[b];
            g_xbar_write_count = 0;
            if (ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) != 0u || g_xbar_write_count != 0)
                all_rejected = 0;
        }
        CHECK(all_rejected, "R1-PMON/M05: rejects non-placeholder & non-zero MMAP[19:2] WIN3 across 64b/40b/32b with 0 writes");
    }

    /* === 2. P1-01b + M06 Restored + M01 Cross-Batch All-Pairs Probe === */
    reset_mocks();
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE && g_map_call_count == 0,
          "M06: reject zeroed M0_DIAG with 0 physical maps");
    fill_valid_diag(256u, 0u, 0u, 0u);
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE && g_map_call_count == 0,
          "M06: zero highmem returns STATUS_NO_SUCH_DEVICE with 0 physical maps");
    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_fake_diag[M0_DIAG_OFF_HIGHMEM_CSUM >> 2] ^= 1u;
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE,
          "M06: reject corrupted HMEM checksum");
    CHECK(!validate_highmem_range(0x90000100u, 0u, 16u), "M06: reject non-4KiB aligned base");
    CHECK(!validate_highmem_range(0x10000000u, 0u, 16u), "M06: reject overlap with low RAM/PCI");
    CHECK(!validate_highmem_range(0xF0000000u, 0x0Fu, 512u), "M06: reject exceeding 36-bit PA ceiling");
    CHECK(!validate_highmem_range(0xFF000000u, 0xFFFFFFFFu, 32u), "M06: reject 64-bit wraparound");
    /* Keep BOTH 5 MiB hole and 6 MiB hole on 128 MiB */
    reset_mocks(); g_hole_mb = 5;
    CHECK(!probe_highmem_range(0x90000000u, 0u, 128u) && g_active_maps == 0,
          "R2: catches 5 MiB interior hole on 128 MiB");
    reset_mocks(); g_hole_mb = 6;
    CHECK(!probe_highmem_range(0x90000000u, 0u, 128u) && g_active_maps == 0,
          "R2: catches 6 MiB interior hole on 128 MiB");

    /* Keep BOTH 64 MiB <-> last-page alias AND 63 MiB <-> last-page alias on 128 MiB */
    reset_mocks();
    *(uint32_t *)g_sim_ram = 0x11223344u;
    *(uint32_t *)get_sparse_page((128ULL << 20) - 4096ULL) = 0x99AABBCCu;
    g_alias_64m_to_last = 1;
    CHECK(!probe_highmem_range(0x90000000u, 0u, 128u) && g_active_maps == 0 &&
          *(uint32_t *)get_sparse_page((128ULL << 20) - 4096ULL) == 0x99AABBCCu,
          "R2: catches 64 MiB <-> last-page alias and restores original value");

    reset_mocks();
    *(uint32_t *)get_sparse_page((128ULL << 20) - 4096ULL) = 0x99AABBCCu;
    g_alias_63m_to_last = 1;
    CHECK(!probe_highmem_range(0x90000000u, 0u, 128u) && g_active_maps == 0 &&
          *(uint32_t *)get_sparse_page((128ULL << 20) - 4096ULL) == 0x99AABBCCu,
          "R2: catches 63 MiB <-> last-page alias and restores original value");

    /* Per-site MmMapIoSpace failure injection across EVERY probe map call on 128 MiB */
    reset_mocks();
    CHECK(probe_highmem_range(0x90000000u, 0u, 128u) && g_active_maps == 0,
          "R2: valid 128 MiB probe passes cleanly");
    const int total_128m_maps = g_map_call_count;
    CHECK(total_128m_maps > 100, "R2: 128 MiB probe covers full anchor + 1-MiB grid batches");
    for (int fail_idx = 1; fail_idx <= total_128m_maps; ++fail_idx) {
        reset_mocks();
        *(uint32_t *)g_sim_ram = 0x11223344u;
        *(uint32_t *)(g_sim_ram + 4096) = 0x55667788u;
        *(uint32_t *)get_sparse_page(64ULL << 20) = 0xCAFEBABEu;
        *(uint32_t *)get_sparse_page((128ULL << 20) - 4096ULL) = 0x99AABBCCu;
        g_map_fail_on_call = fail_idx;
        if (probe_highmem_range(0x90000000u, 0u, 128u) ||
            g_active_maps != 0 ||
            *(uint32_t *)g_sim_ram != 0x11223344u ||
            *(uint32_t *)(g_sim_ram + 4096) != 0x55667788u ||
            *(uint32_t *)get_sparse_page(64ULL << 20) != 0xCAFEBABEu ||
            *(uint32_t *)get_sparse_page((128ULL << 20) - 4096ULL) != 0x99AABBCCu) {
            fprintf(stderr, "FAIL: R2 per-site map failure leak/residue at call %d/%d!\n",
                    fail_idx, total_128m_maps);
            return 1;
        }
    }
    ++g_checks;

    /* Codex R2 End-to-End 768 MiB A25 (32 MiB) wraparound reproduction & control */
    reset_mocks();
    fill_valid_diag(256u, 768u, 0x90000000u, 0u);
    g_clear_a25 = 1;
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE &&
          g_diag_stage == 7u && !g_dev_created && g_active_maps == 0,
          "R2: 768 MiB A25 (32 MiB) wraparound rejected before format/IoCreateDevice (stage=7)");

    /* Codex M01 Reproduction: cross-batch, intra-batch, anchor, and first-vs-last local aliases on 768 MiB */
    {
        const int alias_pairs[4][2] = {
            { 268, 12 }, /* Cross-batch (Codex M01 exact repro!) */
            { 20,  12 }, /* Intra-batch */
            { 16,  12 }, /* Anchor involved */
            { 764, 12 }, /* First-vs-last group */
        };
        for (int i = 0; i < 4; ++i) {
            reset_mocks();
            fill_valid_diag(256u, 768u, 0x90000000u, 0u);
            *(uint32_t *)g_sim_12m_win = 0x13572468u;
            g_local_alias_src_mb = alias_pairs[i][0];
            g_local_alias_dst_mb = alias_pairs[i][1];
            CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_NO_SUCH_DEVICE &&
                  g_diag_stage == 7u && !g_dev_created && g_active_maps == 0 && g_active_pool == 0 &&
                  *(uint32_t *)g_sim_12m_win == 0x13572468u,
                  "M01: rejects local alias (cross-batch/intra-batch/anchor/first-last) before format/IoCreateDevice");
        }
        /* Cross-batch local alias on 128 MiB too */
        reset_mocks();
        g_local_alias_src_mb = 100; g_local_alias_dst_mb = 12;
        CHECK(!probe_highmem_range(0x90000000u, 0u, 128u) && g_active_maps == 0,
              "M01: catches 100 -> 12 MiB cross-group alias on 128 MiB");
    }

    /* Codex M01 + R2 Control on 768 MiB: full sector write/readback at 12 MiB, 32 MiB & 268 MiB */
    reset_mocks();
    fill_valid_diag(256u, 768u, 0x90000000u, 0u);
    g_clear_a25 = 0;
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_SUCCESS && g_diag_stage == 0u && g_dev_created,
          "R2/M01: 768 MiB control DriverEntry succeeds (stage=0)");
    {
        uint8_t irp[128], stack[64], sec_11[512], sec_a5[512], sec_rd[512];
        memset(sec_11, 0x11, sizeof(sec_11));
        memset(sec_a5, 0xA5, sizeof(sec_a5));
        setup_irp(irp, stack, 512u, 12u << 20, 0u, NULL, sec_11);
        CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_SUCCESS, "M01: write 0x11 at 12 MiB");
        setup_irp(irp, stack, 512u, 268u << 20, 0u, NULL, sec_a5);
        CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_SUCCESS, "M01: write 0xA5 at 268 MiB");
        memset(sec_rd, 0, sizeof(sec_rd));
        setup_irp(irp, stack, 512u, 12u << 20, 0u, NULL, sec_rd);
        CHECK(YlRamdRead(g_fake_devobj, irp) == STATUS_SUCCESS && memcmp(sec_rd, sec_11, 512) == 0,
              "M01: 12 MiB sector reads back full 512B of 0x11 unaffected by 268 MiB write");
        memset(sec_rd, 0, sizeof(sec_rd));
        setup_irp(irp, stack, 512u, 268u << 20, 0u, NULL, sec_rd);
        CHECK(YlRamdRead(g_fake_devobj, irp) == STATUS_SUCCESS && memcmp(sec_rd, sec_a5, 512) == 0,
              "M01: 268 MiB sector reads back full 512B of 0xA5");

        setup_irp(irp, stack, 512u, 32u << 20, 0u, NULL, sec_a5);
        CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_SUCCESS, "R2: write 0xA5 at 32 MiB offset");
        memset(sec_rd, 0, sizeof(sec_rd));
        setup_irp(irp, stack, 512u, 0u, 0u, NULL, sec_rd);
        CHECK(YlRamdRead(g_fake_devobj, irp) == STATUS_SUCCESS &&
              sec_rd[510] == 0x55u && sec_rd[511] == 0xAAu,
              "R2: 32 MiB write does not corrupt sector 0 FAT16 BPB signature");
    }

    /* === 3. P2-01, P1-02 & M06 Restored: >1 MiB Transactional Write / 18-Window Pool / Unmapped MDL === */
    reset_mocks();
    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_reg_open_ok = 1; g_mock_max_mb = 2u;
    memset(g_sim_ram, 0xCC, 4096);
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_INVALID_PARAMETER && g_sim_ram[0] == 0xCC,
          "P2-02/M06: reject MaxSizeMB=2 with 0 bytes written");

    reset_mocks();
    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_reg_open_ok = 1; g_mock_drive_ch = 'z';
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_SUCCESS && g_diag_stage == 0u &&
          g_ramd.drive_letter == 'Z' && g_active_maps == 0 && g_active_pool == 0,
          "M06: DriverEntry honors DriveLetter override Z: with 0 leaks");
    {
        uint8_t irp[128], stack[64];
        const uint32_t big_len  = (1024u * 1024u) + 512u;
        const uint32_t pool_len = (17u * 65536u) + 512u; /* 18 windows -> forces ExAllocatePool */
        static uint8_t big_wbuf[(17u * 65536u) + 512u];
        static uint8_t big_rbuf[(17u * 65536u) + 512u];
        for (uint32_t i = 0; i < pool_len; ++i) big_wbuf[i] = (uint8_t)((i * 29u + 11u) & 0xffu);
        const uint32_t big_off = 0x00100000u;

        /* M06 restored: 1 MiB+512B write failure leaves ENTIRE range unchanged (not just byte 0) */
        memset(g_sim_ram + big_off, 0xA5, big_len);
        g_map_call_count = 0; g_map_fail_on_call = 17;
        setup_irp(irp, stack, big_len, big_off, 0u, NULL, big_wbuf);
        int all_a5 = 1;
        NTSTATUS wfail = YlRamdWrite(g_fake_devobj, irp);
        for (uint32_t i = 0; i < big_len; ++i)
            if (g_sim_ram[big_off + i] != 0xA5u) { all_a5 = 0; break; }
        CHECK(wfail == STATUS_INSUFFICIENT_RESOURCES && g_last_irp_info == 0u && all_a5 &&
              g_active_maps == 0 && g_active_pool == 0,
              "P2-01/M06: 1 MiB+512B failed write leaves ENTIRE range unchanged and leaks 0");

        /* M06 restored: 18-window ExAllocatePool failure & success */
        g_map_fail_on_call = 0;
        memset(g_sim_ram + big_off, 0xA5, pool_len);
        g_pool_fail_next = 1;
        setup_irp(irp, stack, pool_len, big_off, 0u, NULL, big_wbuf);
        CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_INSUFFICIENT_RESOURCES &&
              g_sim_ram[big_off] == 0xA5u && g_active_maps == 0 && g_active_pool == 0,
              "M06: 18-window ExAllocatePool failure fails cleanly with 0 writes & 0 leaks");
        setup_irp(irp, stack, pool_len, big_off, 0u, NULL, big_wbuf);
        CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_SUCCESS && g_last_irp_info == pool_len &&
              g_active_maps == 0 && g_active_pool == 0,
              "M06: 18-window ExAllocatePool write succeeds with 0 leaks");

        /* 1 MiB+512B transactional write + streamed read */
        setup_irp(irp, stack, big_len, big_off, 0u, NULL, big_wbuf);
        CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_SUCCESS && g_last_irp_info == big_len,
              "P2-01: 1 MiB+512B write succeeds");
        memset(big_rbuf, 0, sizeof(big_rbuf));
        setup_irp(irp, stack, big_len, big_off, 0u, NULL, big_rbuf);
        CHECK(YlRamdRead(g_fake_devobj, irp) == STATUS_SUCCESS && g_last_irp_info == big_len &&
              memcmp(big_wbuf, big_rbuf, big_len) == 0 && g_active_maps == 0 && g_active_pool == 0,
              "P2-01: 1 MiB+512B round-trip matches bit-for-bit with 0 leaks");

        /* M06 restored: >1 MiB unmapped MDL spanning 257 pages streamed read */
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
              "P1-02/M06: 1 MiB+512B unmapped MDL (257 pages) streamed read succeeds");
        int mdl_ok = 1;
        for (uint32_t i = 0; i < big_len; ++i) {
            uint32_t abs_pos = 0x200u + i;
            if (g_sim_mdl_pages[abs_pos >> 12][abs_pos & 0x0FFFu] != big_wbuf[i]) { mdl_ok = 0; break; }
        }
        CHECK(mdl_ok && g_active_maps == 0 && g_active_pool == 0,
              "P1-02/M06: >1 MiB unmapped MDL 257-page payload matches bit-for-bit with 0 leaks");
    }

    /* === 4. NT351-R3 + M03: Production arc_eval_strict_setup_target_ex() Tri-State I/O Error Guards === */
    MOCK_DISK_R3 d_r3;
    unsigned r3_err_part = 0u;
    memset(&d_r3, 0, sizeof(d_r3)); d_r3.sectors[0] = 1; d_r3.setupldr[0] = 1;
    CHECK(arc_eval_strict_setup_target_ex(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr, &r3_err_part) == 1u && r3_err_part == 0u,
          "R3: single-partition SETUPLDR without tag selects partition(1)");

    memset(&d_r3, 0, sizeof(d_r3)); d_r3.sectors[0] = 1; d_r3.sectors[1] = 1; d_r3.setupldr[0] = 1;
    CHECK(arc_eval_strict_setup_target_ex(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr, &r3_err_part) == 0u,
          "R3: dual-partition without tag rejected (including FAT16+NTFS multi-partition)");

    memset(&d_r3, 0, sizeof(d_r3));
    d_r3.sectors[0] = 1; d_r3.sectors[1] = 1; d_r3.setupldr[0] = 1; d_r3.osloader[0] = 1; d_r3.osloader[1] = 1;
    CHECK(arc_eval_strict_setup_target_ex(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr, &r3_err_part) == 0u,
          "R3: dual-partition with existing OSLOADERs on P1/P2 rejected in Setup without unique NTDEST.TAG");

    d_r3.valid_tag[0] = 1; d_r3.valid_tag[1] = 1;
    CHECK(arc_eval_strict_setup_target_ex(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr, &r3_err_part) == 0u,
          "R3: duplicate NTDEST.TAG rejected");

    /* M03: Dual-tag disk where P2 fails with ARC_EIO (-1) -> MUST abort & report err_part=2 (never pick P1!) */
    d_r3.valid_tag[0] = 1; d_r3.valid_tag[1] = -1;
    CHECK(arc_eval_strict_setup_target_ex(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr, &r3_err_part) == 0u &&
          r3_err_part == 2u,
          "M03: P2 tag read I/O error aborts and reports err_part=2 instead of selecting P1");

    /* M03: Swapped fault where P1 fails with ARC_EIO (-1) -> MUST abort & report err_part=1 (never pick P2!) */
    d_r3.valid_tag[0] = -1; d_r3.valid_tag[1] = 1;
    CHECK(arc_eval_strict_setup_target_ex(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr, &r3_err_part) == 0u &&
          r3_err_part == 1u,
          "M03: P1 tag read I/O error aborts and reports err_part=1 instead of selecting P2");

    /* Dual partition, unique NTDEST.TAG on P2 (P1 absent/non-FAT16 -> 0) -> selects partition(2) */
    d_r3.valid_tag[0] = 0; d_r3.valid_tag[1] = 1;
    CHECK(arc_eval_strict_setup_target_ex(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr, &r3_err_part) == 2u &&
          r3_err_part == 0u,
          "R3/M03: unique NTDEST.TAG on P2 (P1=0) selects partition(2)");

    /* === 5. NT351-R4 + M04 + M06: Production ylsetup_atomic.h Snapshot, Rollback & Fault Matrix === */
    const WCHAR p_dst[] = { 'C',':','\\','y','l','r','a','m','d','.','s','y','s',0 };
    const WCHAR p_new[] = { 'C',':','\\','y','l','r','a','m','d','.','s','y','s','.','n','e','w',0 };
    YL_REPLACE_TX tx;
    BOOL svc_rb_fail = 0u;

    /* M06 restored: replace failure restores cleanly, double rename failure preserves .old, locked .old commit */
    reset_mock_fs(1, 0x1111, 1, 0x2222); g_fail_move_new = 1;
    CHECK(!yl_atomic_replace_begin(p_new, p_dst, &tx) && !tx.rollback_failed &&
          g_fs_dst.exists && g_fs_dst.content == 0x1111 && !g_fs_old.exists && !g_fs_new.exists,
          "M06: replace failure restores original file cleanly");
    reset_mock_fs(1, 0x1111, 1, 0x2222); g_fail_move_new = 1; g_fail_move_restore = 1;
    CHECK(!yl_atomic_replace_begin(p_new, p_dst, &tx) && tx.rollback_failed &&
          !g_fs_dst.exists && g_fs_old.exists && g_fs_old.content == 0x1111 && !g_fs_old.delete_on_reboot,
          "M06: double rename failure reports rollback_failed=1 and preserves .old backup");
    reset_mock_fs(1, 0x1111, 1, 0x2222); g_lock_old_delete = 1;
    CHECK(yl_atomic_replace_begin(p_new, p_dst, &tx) && !g_fs_old.delete_on_reboot,
          "M06: locked .old NOT marked delete-on-reboot before commit");
    yl_atomic_replace_commit(&tx);
    CHECK(g_fs_dst.exists && g_fs_dst.content == 0x2222 && g_fs_old.exists && g_fs_old.delete_on_reboot,
          "M06: commit schedules locked .old delete-on-reboot after full success");

    /* R4 subcase A: Fresh install -> service created -> Parameters fails -> BOTH file & service removed */
    reset_mock_fs(0, 0, 0, 0);
    memset(&g_reg_mock, 0, sizeof(g_reg_mock));
    g_reg_mock.fail_params_create = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          !svc_rb_fail && !tx.rollback_failed &&
          !g_fs_dst.exists && !g_reg_mock.scm_exists && !g_reg_mock.svc_key_exists && !g_reg_mock.params_key_exists,
          "R4: fresh install Parameters failure rolls back BOTH ylramd.sys and newly created service");

    /* R4 subcase B: Fresh install -> Parameters fails AND newly placed file is locked -> rollback_failed=1 */
    reset_mock_fs(0, 0, 0, 0);
    memset(&g_reg_mock, 0, sizeof(g_reg_mock));
    g_reg_mock.fail_params_create = 1; g_lock_dst_delete = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          tx.rollback_failed && tx.err_path[0] == 'C' &&
          !g_reg_mock.scm_exists && !g_reg_mock.svc_key_exists,
          "R4: locked new file on fresh-install rollback sets rollback_failed=1 and reports residual path");

    /* M04 subcase 1: Snapshot RegOpenKeyExW(Parameters) returns 5 (ACCESS_DENIED) -> ABORT BEFORE MUTATING! */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_SZ, 1, 'S', REG_SZ);
    g_reg_mock.fail_params_open = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          g_fs_dst.exists && g_fs_dst.content == 0x1111 && !g_fs_old.exists &&
          g_reg_mock.params_key_exists && g_reg_mock.has_letter && g_reg_mock.letter[0] == 'S' &&
          g_reg_mock.start == 3u && g_reg_mock.scm_start == 3u && g_reg_mock.scm_change_calls == 0,
          "M04-1: snapshot Parameters ACCESS_DENIED aborts zero-mutation preserving Parameters & DriveLetter=S:");

    /* M04 subcase 2: Initial ImagePath is REG_EXPAND_SZ -> rollback preserves exact REG_EXPAND_SZ & SCM Start=3! */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_EXPAND_SZ, 1, 'S', REG_SZ);
    g_reg_mock.fail_params_create = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          !svc_rb_fail && !tx.rollback_failed &&
          g_reg_mock.has_img && g_reg_mock.img_type == REG_EXPAND_SZ && g_reg_mock.img[0] == '%' &&
          g_reg_mock.start == 3u && g_reg_mock.scm_start == 3u && g_reg_mock.scm_change_calls == 2 &&
          g_reg_mock.letter[0] == 'S',
          "M04-2: rollback preserves initial REG_EXPAND_SZ ImagePath AND restores independent SCM Start=3");

    /* M04-A1: Registry missing ImagePath while SCM has full config -> BOTH SCM Start=3, empty Group, and Registry restored! */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_SZ, 0 /* missing reg ImagePath */, 'S', REG_SZ);
    g_reg_mock.fail_params_create = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          !svc_rb_fail && !tx.rollback_failed &&
          g_reg_mock.scm_start == 3u && g_reg_mock.scm_change_calls == 2 &&
          g_reg_mock.scm_grp[0] == 0u && !g_reg_mock.has_grp &&
          g_reg_mock.start == 3u && !g_reg_mock.has_img && g_fs_dst.content == 0x1111,
          "M04-A1: missing Registry ImagePath still restores BOTH SCM (Start=3, cleared Group) and Registry accurately");

    /* M04-C: Pre-existing service LoadOrderGroup rollback matrix (NULL, empty L"", and CustomGroup)
     * across BOTH Parameters create failure AND DriveLetter write failure, asserting SCM & Registry independently. */
    for (int fail_mode = 0; fail_mode < 2; ++fail_mode) {
        /* Case 1: Original SCM lpLoadOrderGroup == NULL, Registry Group absent */
        reset_mock_fs(1, 0x1111, 0, 0);
        seed_existing_svc_mock(3u, REG_SZ, 1, fail_mode == 0 ? 'S' : 0, REG_SZ);
        g_reg_mock.scm_grp_return_empty = 0;
        if (fail_mode == 0) g_reg_mock.fail_params_create = 1;
        else                g_reg_mock.fail_letter_set    = 1;
        CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
              !svc_rb_fail && !tx.rollback_failed &&
              g_reg_mock.scm_change_calls == 2 && g_reg_mock.scm_start == 3u && g_reg_mock.start == 3u &&
              g_reg_mock.scm_grp[0] == 0u && !g_reg_mock.has_grp && g_fs_dst.content == 0x1111,
              "M04-C1: NULL original LoadOrderGroup clears SCM Extended Base & keeps Registry Group absent");

        /* Case 2: Original SCM lpLoadOrderGroup == L"", Registry Group absent */
        reset_mock_fs(1, 0x1111, 0, 0);
        seed_existing_svc_mock(3u, REG_SZ, 1, fail_mode == 0 ? 'S' : 0, REG_SZ);
        g_reg_mock.scm_grp_return_empty = 1;
        if (fail_mode == 0) g_reg_mock.fail_params_create = 1;
        else                g_reg_mock.fail_letter_set    = 1;
        CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
              !svc_rb_fail && !tx.rollback_failed &&
              g_reg_mock.scm_change_calls == 2 && g_reg_mock.scm_start == 3u && g_reg_mock.start == 3u &&
              g_reg_mock.scm_grp[0] == 0u && !g_reg_mock.has_grp && g_fs_dst.content == 0x1111,
              "M04-C2: empty-string original LoadOrderGroup clears SCM Extended Base & keeps Registry Group absent");

        /* Case 3: Original SCM & Registry LoadOrderGroup == "CustomGroup" */
        reset_mock_fs(1, 0x1111, 0, 0);
        seed_existing_svc_mock(3u, REG_SZ, 1, fail_mode == 0 ? 'S' : 0, REG_SZ);
        yl_wcpy(g_reg_mock.scm_grp, u"CustomGroup", 96u);
        g_reg_mock.has_grp = 1; g_reg_mock.grp_type = REG_SZ;
        yl_wcpy(g_reg_mock.grp, u"CustomGroup", 96u);
        if (fail_mode == 0) g_reg_mock.fail_params_create = 1;
        else                g_reg_mock.fail_letter_set    = 1;
        CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
              !svc_rb_fail && !tx.rollback_failed &&
              g_reg_mock.scm_change_calls == 2 && g_reg_mock.scm_start == 3u && g_reg_mock.start == 3u &&
              w_eq_ascii(g_reg_mock.scm_grp, "CustomGroup") &&
              g_reg_mock.has_grp && w_eq_ascii(g_reg_mock.grp, "CustomGroup") &&
              g_fs_dst.content == 0x1111,
              "M04-C3: custom original LoadOrderGroup restores CustomGroup in BOTH SCM and Registry");
    }

    /* M04-C4: NULL original LoadOrderGroup when rollback ChangeServiceConfigW fails -> MUST report svc_rb_fail=1! */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_SZ, 1, 0, REG_SZ);
    g_reg_mock.fail_letter_set     = 1;
    g_reg_mock.fail_change_svc_cfg = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          svc_rb_fail == 1u && !tx.rollback_failed &&
          w_eq_ascii(g_reg_mock.scm_grp, "Extended Base") && !g_reg_mock.has_grp,
          "M04-C4: ChangeServiceConfigW failure while clearing LoadOrderGroup sets svc_rb_fail=1");

    /* M04-A2: Existing SCM service has empty/unreadable BinaryPathName -> aborts BEFORE any mutation! */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_SZ, 1, 'S', REG_SZ);
    g_reg_mock.scm_bin[0] = 0u;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          g_fs_dst.content == 0x1111 && !g_fs_old.exists && g_reg_mock.scm_change_calls == 0 &&
          g_reg_mock.scm_start == 3u && g_reg_mock.start == 3u,
          "M04-A2: incomplete SCM config (empty BinaryPath) aborts before touching file/SCM/Registry");

    /* M04-A3: QueryServiceConfigW failure on existing service -> aborts BEFORE any mutation! */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_SZ, 1, 'S', REG_SZ);
    g_reg_mock.fail_query_svc_cfg = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          g_fs_dst.content == 0x1111 && !g_fs_old.exists && g_reg_mock.scm_change_calls == 0,
          "M04-A3: QueryServiceConfigW failure aborts before touching file/SCM/Registry");

    /* M04-A4: Direct rollback with scm_existed=1 & scm_cfg_valid=0 MUST report failure (never silent skip) */
    {
        YL_RAMDISK_SNAP broken_snap;
        memset(&broken_snap, 0, sizeof(broken_snap));
        broken_snap.scm_existed = 1u;
        broken_snap.scm_cfg_valid = 0u;
        CHECK(!yl_ramdisk_rollback_service(&broken_snap, 0u),
              "M04-A4: rollback with scm_existed=1 & scm_cfg_valid=0 reports failure instead of silent skip");
    }

    /* M04 subcase 3: Rollback ChangeServiceConfigW returns failure -> svc_rb_fail MUST be 1! */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_SZ, 1, 'S', REG_SZ);
    g_reg_mock.fail_params_create = 1;
    g_reg_mock.fail_change_svc_cfg = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          svc_rb_fail == 1u && !tx.rollback_failed && g_reg_mock.scm_start == 1u,
          "M04-3: ChangeServiceConfigW failure during rollback sets svc_rb_fail=1");

    /* M04 subcase 4: Snapshot succeeds (S:), 2nd DriveLetter query returns 5 -> ABORT & rollback, S: NOT overwritten! */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_SZ, 1, 'S', REG_SZ);
    g_reg_mock.fail_letter_query_on_call = 2; /* 1st = snapshot OK, 2nd = install query returns 5 */
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          !svc_rb_fail && !tx.rollback_failed &&
          g_fs_dst.content == 0x1111 && g_reg_mock.letter[0] == 'S' &&
          g_reg_mock.start == 3u && g_reg_mock.scm_start == 3u,
          "M04-4: DriveLetter query ACCESS_DENIED fails & rolls back without overwriting S: to R:");

    /* M04 subcase 5: Simultaneous file AND service rollback failure -> BOTH flags set! */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_SZ, 1, 'S', REG_SZ);
    g_reg_mock.fail_params_create = 1;
    g_reg_mock.fail_change_svc_cfg = 1;
    g_lock_dst_delete = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          svc_rb_fail == 1u && tx.rollback_failed == 1u && tx.err_path[0] == 'C',
          "M04-5: simultaneous file & service rollback failure sets BOTH rollback_failed=1 and svc_rb_fail=1");

    /* M04-B1: Existing pure DriveLetter S: stored as REG_EXPAND_SZ -> normalized to REG_SZ & DriverEntry mounts S:! */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_SZ, 1, 'S', REG_EXPAND_SZ);
    CHECK(yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          g_reg_mock.letter_type == REG_SZ && g_reg_mock.letter[0] == 'S' && g_reg_mock.letter[1] == ':',
          "M04-B1: pure REG_EXPAND_SZ DriveLetter S: normalized to REG_SZ on commit");
    /* Verify DriverEntry agrees with normalized REG_SZ S: */
    reset_mocks();
    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_reg_open_ok = 1;
    g_mock_drive_ch = (g_reg_mock.letter_type == REG_SZ) ? g_reg_mock.letter[0] : 0;
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_SUCCESS && g_ramd.drive_letter == 'S',
          "M04-B1: DriverEntry mounts S: matching normalized REG_SZ DriveLetter");

    /* M04-B2: REG_EXPAND_SZ DriveLetter S: when write fails -> rolled back to exact original REG_EXPAND_SZ S:! */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_SZ, 1, 'S', REG_EXPAND_SZ);
    g_reg_mock.fail_letter_set = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          g_reg_mock.letter_type == REG_EXPAND_SZ && g_reg_mock.letter[0] == 'S' &&
          g_reg_mock.scm_start == 3u && g_reg_mock.start == 3u,
          "M04-B2: REG_EXPAND_SZ normalization write failure rolls back to original REG_EXPAND_SZ S:");

    /* R4 subcase D: Overwrite install full success -> updates SCM & Reg Start=1, preserves REG_SZ S:, cleans .old */
    reset_mock_fs(1, 0x1111, 0, 0);
    seed_existing_svc_mock(3u, REG_SZ, 1, 'S', REG_SZ);
    CHECK(yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          g_fs_dst.exists && g_fs_dst.content == 0x2222 && !g_fs_old.exists &&
          g_reg_mock.start == 1u && g_reg_mock.scm_start == 1u &&
          g_reg_mock.letter_type == REG_SZ && g_reg_mock.letter[0] == 'S',
          "R4: overwrite install commits new file, updates SCM & Reg, preserves REG_SZ S:, and cleans .old");

    /* === 6. P2-03 + M06 Restored: ARC boot_ram_range() === */
    CHECK(boot_ram_range(0x80300000u, 0x0FC00000u),  "P2-03: accept full 252 MiB span");
    CHECK(!boot_ram_range(0x8FE00000u, 0x00106000u), "P2-03: reject span crossing 0x8FF00000");
    CHECK(!boot_ram_range(0x8FE00000u, 0x80000000u), "P2-03/M06: reject uint32_t wraparound");

    /* === 7. Real-Hardware Loongson-2F Cache Coherency & Startup Order Regression === */
    reset_mocks();
    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_SUCCESS && g_dev_created_had_dispatch == 1,
          "CACHE-1: DriverEntry registers MajorFunction dispatch table BEFORE IoCreateDevice");
    {
        /* Simulate FASTFAT FatMountVolume sector-0 read via unmapped MDL */
        uint8_t irp_buf[128], stk_buf[64], mdl_buf[64];
        memset(irp_buf, 0, sizeof(irp_buf));
        memset(stk_buf, 0, sizeof(stk_buf));
        memset(mdl_buf, 0, sizeof(mdl_buf));
        *(uint16_t *)(mdl_buf + 0x04u) = 0x20u;
        *(uint16_t *)(mdl_buf + 0x06u) = 0x0002u; /* MDL_PAGES_LOCKED (unmapped, like IoPageRead) */
        *(uint32_t *)(mdl_buf + 0x14u) = 512u;
        *(uint32_t *)(mdl_buf + 0x18u) = 0u;
        *(uint32_t *)(mdl_buf + 0x1cu) = 0x100u; /* g_sim_mdl_pages[0] */
        *(void **)(irp_buf + 0x04u) = mdl_buf;
        *(void **)(irp_buf + 0x60u) = stk_buf;
        *(uint32_t *)(stk_buf + 0x04u) = 512u;
        *(uint32_t *)(stk_buf + 0x0cu) = 0u;
        *(uint32_t *)(stk_buf + 0x10u) = 0u;

        g_cache_sync_pre_l1 = g_cache_sync_post_l1 = 0;
        g_cache_sync_pre_l2 = g_cache_sync_post_l2 = 0;
        NTSTATUS st = YlRamdRead(g_fake_devobj, irp_buf);
        CHECK(st == STATUS_SUCCESS && g_sim_mdl_pages[0][0] == 0xEBu &&
              g_sim_mdl_pages[0][510] == 0x55u && g_sim_mdl_pages[0][511] == 0xAAu &&
              g_cache_sync_pre_l2 == 1u && g_cache_sync_post_l2 == 1u && g_active_maps == 0,
              "CACHE-2: unmapped MDL sector-0 read (FatMountVolume) performs pre- and post-transfer cache sync");

        /* Simulate mapped MDL write + read (L1 VIPT color coherency) */
        uint8_t kbuf[512];
        memset(kbuf, 0x5Au, sizeof(kbuf));
        *(uint16_t *)(mdl_buf + 0x06u) = 0x0005u; /* MDL_MAPPED_TO_SYSTEM_VA | NONPAGED */
        *(void **)(mdl_buf + 0x0cu) = kbuf;
        *(uint32_t *)(stk_buf + 0x0cu) = 4096u * 64u;
        g_cache_sync_pre_l1 = g_cache_sync_post_l1 = 0;
        st = YlRamdWrite(g_fake_devobj, irp_buf);
        CHECK(st == STATUS_SUCCESS && g_cache_sync_pre_l1 == 1u && g_cache_sync_post_l1 == 0u,
              "CACHE-3: mapped MDL write performs pre-transfer L1 D-cache VIPT flush");
        g_cache_sync_pre_l1 = g_cache_sync_post_l1 = 0;
        st = YlRamdRead(g_fake_devobj, irp_buf);
        CHECK(st == STATUS_SUCCESS && g_cache_sync_pre_l1 == 1u && g_cache_sync_post_l1 == 1u,
              "CACHE-4: mapped MDL read performs pre-transfer L1 D flush and post-transfer L1 D+I flush");
    }

    printf("PASS: G2.6 YLRAMD + Loongson-2F Crossbar + SetupTarget + YLSETUP suite (%d checks)\n", g_checks);
    return 0;
}

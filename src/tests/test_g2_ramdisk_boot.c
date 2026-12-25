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
static uint8_t  g_sim_32m_win[65536];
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
    memset(g_sim_32m_win, 0, sizeof(g_sim_32m_win));
    memset(g_sim_mdl_pages, 0, sizeof(g_sim_mdl_pages));
    memset(g_sparse, 0, sizeof(g_sparse));
    memset(g_fake_devobj, 0, sizeof(g_fake_devobj));
    memset(g_fake_drvobj, 0, sizeof(g_fake_drvobj));
    g_map_fail_on_call  = 0;
    g_map_call_count    = 0;
    g_active_maps       = 0;
    g_pool_fail_next    = 0;
    g_active_pool       = 0;
    g_hole_mb           = -1;
    g_alias_64m_to_last = 0;
    g_alias_63m_to_last = 0;
    g_clear_a25         = 0;
    g_sim_vol_bytes     = 128ULL * 1024ULL * 1024ULL;
    g_mock_max_mb       = 0;
    g_mock_drive_ch     = 0;
    g_reg_open_ok       = 0;
    g_dev_created       = 0;
    g_last_irp_status   = 0;
    g_last_irp_info     = 0;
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
    (void)DriverObject; (void)DeviceExtensionSize; (void)DeviceName;
    (void)DeviceType; (void)DeviceCharacteristics; (void)Exclusive;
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
        if (off >= (32ULL << 20) && off + Bytes <= (32ULL << 20) + sizeof(g_sim_32m_win)) {
            ++g_active_maps;
            return g_sim_32m_win + (size_t)(off - (32ULL << 20));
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
    if ((pa & 0x60u) == 0x20u && val == 0ULL && g_mock_xbar[idx].mask != 0ULL)
        g_xbar_wrote_mask_zero = 1;
    if (g_xbar_corrupt_restore && g_xbar_write_count > 10 && (pa & 0x60u) == 0x20u) {
        g_mock_xbar[idx].mask = 0x000000de00000000ULL;
        return;
    }
    if ((pa & 0x60u) == 0x00u)      g_mock_xbar[idx].base = val;
    else if ((pa & 0x60u) == 0x20u) g_mock_xbar[idx].mask = val;
    else                            g_mock_xbar[idx].mmap = val;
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

static struct {
    int   scm_exists;
    int   svc_key_exists;
    int   params_key_exists;
    int   has_type, has_start, has_err, has_img, has_disp, has_grp, has_letter;
    DWORD type, start, err;
    WCHAR img[260], disp[160], grp[96], letter[16];
    int   fail_params_create;
    int   fail_letter_set;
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
{ (void)m; (void)d; (void)a; return (SC_HANDLE)(uintptr_t)1u; }
static SC_HANDLE OpenServiceW(SC_HANDLE s, const WCHAR *n, DWORD a)
{ (void)s; (void)n; (void)a; return g_reg_mock.scm_exists ? (SC_HANDLE)(uintptr_t)2u : 0; }
static BOOL DeleteService(SC_HANDLE s)
{ (void)s; if (!g_reg_mock.scm_exists) return 0u; g_reg_mock.scm_exists = 0; return 1u; }
static BOOL ChangeServiceConfigW(SC_HANDLE s, DWORD t, DWORD st, DWORD e, const WCHAR *b,
                                 const WCHAR *g, DWORD *tg, const WCHAR *dp, const WCHAR *o,
                                 const WCHAR *pw, const WCHAR *dn)
{
    (void)s; (void)tg; (void)dp; (void)o; (void)pw;
    g_reg_mock.type = t; g_reg_mock.start = st; g_reg_mock.err = e;
    if (b) yl_wcpy(g_reg_mock.img, b, 260u);
    if (g) yl_wcpy(g_reg_mock.grp, g, 96u);
    if (dn) yl_wcpy(g_reg_mock.disp, dn, 160u);
    return 1u;
}
static BOOL CloseServiceHandle(SC_HANDLE h) { (void)h; return 1u; }

#define MOCK_HK_SVC    ((HKEY)(uintptr_t)0x10u)
#define MOCK_HK_PARAMS ((HKEY)(uintptr_t)0x20u)

static LONG RegOpenKeyExW(HKEY hk, const WCHAR *sub, DWORD opt, DWORD sam, HKEY *out)
{
    (void)hk; (void)opt; (void)sam;
    if (w_ends_with_ascii(sub, "Parameters")) {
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
    if (g_reg_mock.params_key_exists) return 5; /* Cannot delete parent with subkey */
    if (!g_reg_mock.svc_key_exists) return 2;
    g_reg_mock.svc_key_exists = 0;
    return 0;
}

static LONG RegDeleteValueW(HKEY hk, const WCHAR *name)
{
    if (hk == MOCK_HK_PARAMS && name[0] == 'D') { g_reg_mock.has_letter = 0; return 0; }
    return 0;
}

static LONG RegQueryValueExW(HKEY hk, const WCHAR *name, DWORD *res, DWORD *type, BYTE *data, DWORD *cb)
{
    (void)res;
    if (hk == MOCK_HK_PARAMS && name[0] == 'D' && g_reg_mock.has_letter) {
        *type = REG_SZ;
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
        if (name[0] == 'I' && g_reg_mock.has_img)   { *type = REG_SZ; memcpy(data, g_reg_mock.img, 40);  *cb = 40; return 0; }
        if (name[0] == 'D' && g_reg_mock.has_disp)  { *type = REG_SZ; memcpy(data, g_reg_mock.disp, 40); *cb = 40; return 0; }
        if (name[0] == 'G' && g_reg_mock.has_grp)   { *type = REG_SZ; memcpy(data, g_reg_mock.grp, 40);  *cb = 40; return 0; }
    }
    return 2;
}

static LONG RegSetValueExW(HKEY hk, const WCHAR *name, DWORD res, DWORD type, const BYTE *data, DWORD cb)
{
    (void)res;
    if (hk == MOCK_HK_PARAMS && name[0] == 'D') {
        if (g_reg_mock.fail_letter_set) return 5;
        g_reg_mock.has_letter = 1;
        memset(g_reg_mock.letter, 0, sizeof(g_reg_mock.letter));
        memcpy(g_reg_mock.letter, data, cb < sizeof(g_reg_mock.letter) ? cb : sizeof(g_reg_mock.letter));
        return 0;
    }
    if (hk == MOCK_HK_SVC) {
        if (name[0] == 'T' && type == REG_DWORD) { g_reg_mock.has_type = 1;  memcpy(&g_reg_mock.type, data, 4);  return 0; }
        if (name[0] == 'S' && type == REG_DWORD) { g_reg_mock.has_start = 1; memcpy(&g_reg_mock.start, data, 4); return 0; }
        if (name[0] == 'E' && type == REG_DWORD) { g_reg_mock.has_err = 1;   memcpy(&g_reg_mock.err, data, 4);   return 0; }
        if (name[0] == 'I') { g_reg_mock.has_img = 1;  memcpy(g_reg_mock.img, data, cb);  return 0; }
        if (name[0] == 'D') { g_reg_mock.has_disp = 1; memcpy(g_reg_mock.disp, data, cb); return 0; }
        if (name[0] == 'G') { g_reg_mock.has_grp = 1;  memcpy(g_reg_mock.grp, data, cb);  return 0; }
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
    g_reg_mock.scm_exists     = 1;
    g_reg_mock.svc_key_exists = 1;
    g_reg_mock.has_type       = 1; g_reg_mock.type  = 1u;
    g_reg_mock.has_start      = 1; g_reg_mock.start = 1u;
    g_reg_mock.has_err        = 1; g_reg_mock.err   = 0u;
    return 1u;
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
    CHECK(ls2f_verify_highmem_windows(yeeloong_1g, 0x90000000ULL, 1792u), "R1: accept 2 GiB board");
    CHECK(!ls2f_verify_highmem_windows(yeeloong_1g, 0x90000000ULL, 2048u), "R1: reject >2 GiB window");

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

    /* Probe failure -> clean rollback -> rc=0; corrupt rollback -> rc=3 */
    memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
    g_xbar_probe_ok = 0; g_xbar_corrupt_restore = 0; g_xbar_write_count = 0;
    CHECK(ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) == 0u && ls2f_win_is_unused(&g_mock_xbar[3]),
          "R1: probe failure rolls back WIN3 cleanly -> rc=0");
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

    /* Negative guards: non-DDR port, non-1MiB mask, non-zero DDR offset, or unrelated BASE must NOT be taken over */
    {
        const struct ls2f_xbar_win bad_w3[4] = {
            { 0xFFFFFFFFF0000000ULL, 0xFFFFFFFFFFF00000ULL, 0x0000000000000001ULL }, /* PCI port */
            { 0xFFFFFFFFF0000000ULL, 0xFFFFFFFFF0000000ULL, 0x0000000000000000ULL }, /* 256 MiB != 1 MiB */
            { 0xFFFFFFFFF0000000ULL, 0xFFFFFFFFFFF00000ULL, 0x0000000010000000ULL }, /* non-zero MMAP offset */
            { 0xFFFFFFFFE0000000ULL, 0xFFFFFFFFFFF00000ULL, 0x0000000000000000ULL }, /* unrelated BASE */
        };
        int all_rejected = 1;
        for (int b = 0; b < 4; ++b) {
            memcpy(g_mock_xbar, pmon_no_win3, sizeof(g_mock_xbar));
            g_mock_xbar[3] = bad_w3[b];
            g_xbar_write_count = 0;
            if (ls2f_ensure_highmem_window_ops(&mock_ops, 256u, 768u) != 0u || g_xbar_write_count != 0)
                all_rejected = 0;
        }
        CHECK(all_rejected, "R1-PMON: rejects non-placeholder WIN3 (PCI/non-1MiB/non-zero-MMAP/other BASE) with 0 writes");
    }

    /* === 2. NT351-R2: Pre-Mapped Power-of-2 Anchor + Fine Grid Probe & A25 End-to-End === */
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

    reset_mocks();
    fill_valid_diag(256u, 768u, 0x90000000u, 0u);
    g_clear_a25 = 0;
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_SUCCESS && g_diag_stage == 0u && g_dev_created,
          "R2: 768 MiB control DriverEntry succeeds (stage=0)");
    {
        uint8_t irp[128], stack[64], sec_a5[512], sec0[512];
        memset(sec_a5, 0xA5, sizeof(sec_a5));
        memset(sec0, 0, sizeof(sec0));
        setup_irp(irp, stack, 512u, 32u << 20, 0u, NULL, sec_a5);
        CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_SUCCESS, "R2: write 0xA5 at 32 MiB offset");
        setup_irp(irp, stack, 512u, 0u, 0u, NULL, sec0);
        CHECK(YlRamdRead(g_fake_devobj, irp) == STATUS_SUCCESS &&
              sec0[510] == 0x55u && sec0[511] == 0xAAu,
              "R2: 32 MiB write does not corrupt sector 0 FAT16 BPB signature");
    }

    /* === 3. P2-01 & P1-02: >1 MiB Transactional Write / Streamed Read / Unmapped MDL === */
    reset_mocks();
    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    g_reg_open_ok = 1; g_mock_max_mb = 2u;
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_INVALID_PARAMETER, "P2-02: reject MaxSizeMB=2");

    reset_mocks();
    fill_valid_diag(256u, 4u, 0x90000000u, 0u);
    CHECK(DriverEntry(g_fake_drvobj, NULL) == STATUS_SUCCESS, "DriverEntry succeeds on 4 MiB");
    {
        uint8_t irp[128], stack[64];
        const uint32_t big_len = (1024u * 1024u) + 512u;
        static uint8_t big_wbuf[(1024u * 1024u) + 512u];
        static uint8_t big_rbuf[(1024u * 1024u) + 512u];
        for (uint32_t i = 0; i < big_len; ++i) big_wbuf[i] = (uint8_t)((i * 29u + 11u) & 0xffu);
        const uint32_t big_off = 0x00100000u;
        memset(g_sim_ram + big_off, 0xA5, big_len);
        g_map_call_count = 0; g_map_fail_on_call = 17;
        setup_irp(irp, stack, big_len, big_off, 0u, NULL, big_wbuf);
        CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_INSUFFICIENT_RESOURCES &&
              g_sim_ram[big_off] == 0xA5u && g_active_maps == 0 && g_active_pool == 0,
              "P2-01: 1 MiB+512B failed write modifies 0 bytes and leaks 0");

        g_map_fail_on_call = 0;
        setup_irp(irp, stack, big_len, big_off, 0u, NULL, big_wbuf);
        CHECK(YlRamdWrite(g_fake_devobj, irp) == STATUS_SUCCESS, "P2-01: 1 MiB+512B write succeeds");
        setup_irp(irp, stack, big_len, big_off, 0u, NULL, big_rbuf);
        CHECK(YlRamdRead(g_fake_devobj, irp) == STATUS_SUCCESS &&
              memcmp(big_wbuf, big_rbuf, big_len) == 0, "P2-01: 1 MiB+512B read matches");
    }

    /* === 4. NT351-R3: Production arc_eval_strict_setup_target() Post-Mode Selection === */
    MOCK_DISK_R3 d_r3;
    /* Single partition with SETUPLDR, no tag -> 1 */
    memset(&d_r3, 0, sizeof(d_r3)); d_r3.sectors[0] = 1; d_r3.setupldr[0] = 1;
    CHECK(arc_eval_strict_setup_target(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr) == 1u,
          "R3: single-partition SETUPLDR without tag selects partition(1)");

    /* Dual partition, SETUPLDR on P1, no tag -> reject (0) */
    memset(&d_r3, 0, sizeof(d_r3)); d_r3.sectors[0] = 1; d_r3.sectors[1] = 1; d_r3.setupldr[0] = 1;
    CHECK(arc_eval_strict_setup_target(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr) == 0u,
          "R3: dual-partition without tag rejected");

    /* Dual partition, OSLOADER on P1 (or both P1 & P2), user enters Mode 2 Setup without tag -> reject (0) */
    memset(&d_r3, 0, sizeof(d_r3));
    d_r3.sectors[0] = 1; d_r3.sectors[1] = 1; d_r3.setupldr[0] = 1; d_r3.osloader[0] = 1; d_r3.osloader[1] = 1;
    CHECK(arc_eval_strict_setup_target(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr) == 0u,
          "R3: dual-partition with existing OSLOADERs on P1/P2 rejected in Setup without unique NTDEST.TAG");

    /* Dual partition, duplicate NTDEST.TAG on P1 & P2 -> reject (0) */
    d_r3.valid_tag[0] = 1; d_r3.valid_tag[1] = 1;
    CHECK(arc_eval_strict_setup_target(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr) == 0u,
          "R3: duplicate NTDEST.TAG rejected");

    /* Dual partition, unique NTDEST.TAG on P2 -> selects partition(2) */
    d_r3.valid_tag[0] = 0; d_r3.valid_tag[1] = 1;
    CHECK(arc_eval_strict_setup_target(&d_r3, 4u, r3_has_sectors, r3_has_valid_tag, r3_has_setupldr) == 2u,
          "R3: unique NTDEST.TAG on P2 selects partition(2)");

    /* === 5. NT351-R4: Production ylsetup_atomic.h Service/Param Rollback & Locked Delete === */
    const WCHAR p_dst[] = { 'C',':','\\','y','l','r','a','m','d','.','s','y','s',0 };
    YL_REPLACE_TX tx;
    BOOL svc_rb_fail = 0u;

    /* R4 subcase A: Fresh install -> service created -> Parameters key fails -> BOTH file & service removed! */
    reset_mock_fs(0, 0, 0, 0);
    memset(&g_reg_mock, 0, sizeof(g_reg_mock));
    g_reg_mock.fail_params_create = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          !svc_rb_fail && !tx.rollback_failed &&
          !g_fs_dst.exists && !g_reg_mock.scm_exists && !g_reg_mock.svc_key_exists && !g_reg_mock.params_key_exists,
          "R4: fresh install Parameters failure rolls back BOTH ylramd.sys and newly created service");

    /* R4 subcase B: Fresh install -> Parameters fails AND newly placed file is locked -> rollback_failed=1! */
    reset_mock_fs(0, 0, 0, 0);
    memset(&g_reg_mock, 0, sizeof(g_reg_mock));
    g_reg_mock.fail_params_create = 1;
    g_lock_dst_delete = 1;
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          tx.rollback_failed && tx.err_path[0] == 'C' &&
          !g_reg_mock.scm_exists && !g_reg_mock.svc_key_exists,
          "R4: locked new file on fresh-install rollback sets rollback_failed=1 and reports residual path");

    /* R4 subcase C: Overwrite install (existing Start=3, DriveLetter='S:') -> failure mid-way restores BOTH! */
    reset_mock_fs(1, 0x1111, 0, 0);
    memset(&g_reg_mock, 0, sizeof(g_reg_mock));
    g_reg_mock.scm_exists = 1; g_reg_mock.svc_key_exists = 1; g_reg_mock.params_key_exists = 1;
    g_reg_mock.has_type = 1; g_reg_mock.type = 1u;
    g_reg_mock.has_start = 1; g_reg_mock.start = 3u; /* DEMAND_START before reinstall */
    g_reg_mock.has_err = 1; g_reg_mock.err = 1u;
    g_reg_mock.has_letter = 1; g_reg_mock.letter[0] = 'S'; g_reg_mock.letter[1] = ':';
    g_reg_mock.fail_params_create = 1; /* Fail opening/creating Parameters during reinstall */
    CHECK(!yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          !svc_rb_fail && !tx.rollback_failed &&
          g_fs_dst.exists && g_fs_dst.content == 0x1111 && !g_fs_old.exists &&
          g_reg_mock.scm_exists && g_reg_mock.svc_key_exists && g_reg_mock.start == 3u &&
          g_reg_mock.params_key_exists && g_reg_mock.letter[0] == 'S',
          "R4: overwrite install failure restores original file, service Start=3, and DriveLetter=S:");

    /* R4 subcase D: Overwrite install full success -> updates Start=1, preserves DriveLetter='S:', cleans .old */
    g_reg_mock.fail_params_create = 0;
    CHECK(yl_install_ramdisk_tx(p_dst, mock_extract_ok_cb, mock_install_svc_ok_cb, &tx, &svc_rb_fail) &&
          g_fs_dst.exists && g_fs_dst.content == 0x2222 && !g_fs_old.exists &&
          g_reg_mock.start == 1u && g_reg_mock.letter[0] == 'S',
          "R4: overwrite install commits new file, updates service, preserves S:, and cleans .old");

    /* === 6. P2-03: ARC boot_ram_range() === */
    CHECK(boot_ram_range(0x80300000u, 0x0FC00000u),  "P2-03: accept full 252 MiB span");
    CHECK(!boot_ram_range(0x8FE00000u, 0x00106000u), "P2-03: reject span crossing 0x8FF00000");

    printf("PASS: G2.6 YLRAMD + Loongson-2F Crossbar + SetupTarget + YLSETUP suite (%d checks)\n", g_checks);
    return 0;
}

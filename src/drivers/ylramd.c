/* Lemote Loongson-2F High-Memory RAM Disk Kernel Driver (YLRAMD.SYS)
 * Windows NT 3.51 MIPS (Yeeloong 8089B / Fuloong 2F / any Loongson-2F board > 256 MiB)
 *
 * Architecture:
 *   - Reads PMON-reported physical memory geometry from NT8089B.ELF's resident
 *     M0_DIAG block at KSEG1 0xA02FF000 using the versioned + checksummed 'HMEM'
 *     sub-record (+0x120..+0x13C).
 *   - Validates 4 KiB alignment, 64-bit end non-overflow, 36-bit MIPS PA ceiling
 *     (<= 64 GiB), and strict non-overlap with low RAM / PCI MMIO [0, 512 MiB).
 *   - Runs a non-destructive hardware probe across page 0, every 64 MiB interior
 *     stride, and the last page (with anti-alias and complementary bit patterns)
 *     before mounting; cleanly declines to load if highmem == 0 or unbacked.
 *   - Transactional sliding-window I/O (pre-maps all required high-RAM 64 KiB
 *     windows and any unmapped MDL 4 KiB pages via MmMapIoSpace before modifying
 *     a single byte; never calls MmMapLockedPages, eliminating BugCheck 0x3F).
 *   - Synthesizes a clean, spec-compliant FAT16 volume ("LOONGSONRAM", default R:)
 *     for 3..4095 MiB (DataClusters strictly in [4085, 65524]).
 *   - Strictly 32-bit aligned MIPS III code: zero 64-bit ld/sd or unaligned lwl/swl ops.
 */
#include <stdint.h>

typedef uint8_t  UCHAR, BOOLEAN;
typedef int8_t   CHAR;
typedef uint16_t USHORT, WCHAR;
typedef uint32_t ULONG, NTSTATUS;
typedef int32_t  LONG;
typedef void    *PVOID, *HANDLE;

typedef struct __attribute__((aligned(8))) {
    ULONG LowPart;
    LONG  HighPart;
} PHYSICAL_ADDRESS, LARGE_INTEGER;

typedef struct {
    USHORT Length;
    USHORT MaximumLength;
    WCHAR *Buffer;
} UNICODE_STRING;

typedef struct {
    ULONG           Length;
    HANDLE          RootDirectory;
    UNICODE_STRING *ObjectName;
    ULONG           Attributes;
    PVOID           SecurityDescriptor;
    PVOID           SecurityQualityOfService;
} OBJECT_ATTRIBUTES;

typedef struct {
    LARGE_INTEGER Cylinders;
    ULONG         MediaType;
    ULONG         TracksPerCylinder;
    ULONG         SectorsPerTrack;
    ULONG         BytesPerSector;
} DISK_GEOMETRY;

typedef struct {
    LARGE_INTEGER StartingOffset;
    LARGE_INTEGER PartitionLength;
    ULONG         HiddenSectors;
    ULONG         PartitionNumber;
    UCHAR         PartitionType;
    BOOLEAN       BootIndicator;
    BOOLEAN       RecognizedPartition;
    BOOLEAN       RewritePartition;
} PARTITION_INFORMATION;

typedef struct {
    LARGE_INTEGER StartingOffset;
    ULONG         Length;
} VERIFY_INFORMATION;

typedef struct {
    ULONG TitleIndex;
    ULONG Type;
    ULONG DataLength;
    UCHAR Data[1];
} KEY_VALUE_PARTIAL_INFORMATION;

/* Custom status query IOCTL for diagnostics / Control Center */
#define IOCTL_YLRAMD_GET_INFO            0x80002200u

typedef struct {
    ULONG magic;          /* 'RAMD' = 0x52414D44 */
    ULONG version;        /* 0x00010000 */
    ULONG phys_base_lo;
    ULONG phys_base_hi;
    ULONG total_mb;
    ULONG total_sectors;
    ULONG drive_letter;   /* ASCII uppercase 'A'..'Z' */
    ULONG reserved;
    ULONG read_ops;
    ULONG write_ops;
} YLRAMD_INFO;

#define TRUE  1u
#define FALSE 0u

#define STATUS_SUCCESS                   0x00000000u
#define STATUS_INVALID_PARAMETER         0xC000000Du
#define STATUS_NO_SUCH_DEVICE            0xC000000Eu
#define STATUS_INVALID_DEVICE_REQUEST    0xC0000010u
#define STATUS_BUFFER_TOO_SMALL          0xC0000023u
#define STATUS_INSUFFICIENT_RESOURCES    0xC000009Au
#define STATUS_NONEXISTENT_SECTOR        0xC0000015u

#define FILE_DEVICE_DISK                 0x00000007u
#define DO_DIRECT_IO                     0x00000010u
#define DO_DEVICE_INITIALIZING           0x00000080u
#define IO_NO_INCREMENT                  0
#define IO_DISK_INCREMENT                1

#define IRP_MJ_CREATE                    0x00u
#define IRP_MJ_CLOSE                     0x02u
#define IRP_MJ_READ                      0x03u
#define IRP_MJ_WRITE                     0x04u
#define IRP_MJ_FLUSH_BUFFERS             0x09u
#define IRP_MJ_DEVICE_CONTROL            0x0eu
#define IRP_MJ_SHUTDOWN                  0x10u
#define IRP_MJ_CLEANUP                   0x12u

#define IOCTL_DISK_GET_DRIVE_GEOMETRY    0x00070000u
#define IOCTL_DISK_VERIFY                0x00070014u
#define IOCTL_DISK_IS_WRITABLE           0x00070024u
#define IOCTL_DISK_GET_MEDIA_TYPES       0x00070c00u
#define IOCTL_DISK_GET_PARTITION_INFO    0x00074004u
#define IOCTL_DISK_CHECK_VERIFY          0x00074800u
#define IOCTL_DISK_SET_PARTITION_INFO    0x0007c008u
#define IOCTL_DISK_FORMAT_TRACKS         0x0007c018u
#define IOCTL_DISK_FORMAT_TRACKS_EX      0x0007c02cu
#define IOCTL_STORAGE_CHECK_VERIFY       0x002d4800u
#define IOCTL_STORAGE_GET_MEDIA_TYPES    0x002d0c00u

#define OBJ_CASE_INSENSITIVE             0x00000040u
#define KEY_READ                         0x00020019u
#define KeyValuePartialInformation       2u
#define REG_SZ                           1u
#define REG_DWORD                        4u

/* Resident M0_DIAG block at ARC FirmwarePermanent KSEG1 0xA02FF000 */
#define M0_DIAG_MAGIC                    0x44494147u
#define M0_DIAG_KSEG1_ADDR               0xA02FF000u
#define M0_HIGHMEM_MAGIC                 0x484D454Du
#define M0_HIGHMEM_VER                   1u
#define M0_HIGHMEM_SIZE                  32u
#define M0_DIAG_OFF_HIGHMEM_MAGIC        0x120u
#define M0_DIAG_OFF_HIGHMEM_VER          0x124u
#define M0_DIAG_OFF_HIGHMEM_SIZE         0x128u
#define M0_DIAG_OFF_MEMSIZE_MB           0x12Cu
#define M0_DIAG_OFF_HIGHMEM_MB           0x130u
#define M0_DIAG_OFF_HIGHMEM_BASE_LO      0x134u
#define M0_DIAG_OFF_HIGHMEM_BASE_HI      0x138u
#define M0_DIAG_OFF_HIGHMEM_CSUM         0x13Cu

#define RAMD_WINDOW_BYTES                0x00010000u /* 64 KiB sliding MmMapIoSpace window */
#define RAMD_STACK_IO_BYTES              0x00100000u /* 1 MiB fast stack-array transactional threshold */
#define RAMD_STACK_HIGH_WINS             17u         /* ceil(1 MiB / 64 KiB) + 1 */
#define RAMD_STACK_MDL_PAGES             257u        /* ceil(1 MiB / 4 KiB) + 1 */
#define RAMD_MIN_FAT16_MB                3u          /* >= 4085 clusters for spec-compliant FAT16 */
#define RAMD_MAX_FAT16_MB                4095u       /* NT FASTFAT max (64 KiB clusters) */
#define RAMD_LOW_EXCLUDED_LIMIT          0x20000000u /* Reject low RAM + PCI/MMIO [0, 512 MiB) */
#define RAMD_PA36_LIMIT_HI               0x00000010u /* 36-bit MIPS PA ceiling = 0x10_00000000 */
#define RAMD_PROBE_BATCH_MAX             64u         /* Max simultaneously pre-mapped probe pages */
#define RAMD_PROBE_GROUP_MAX             32u         /* Max non-anchor grid pages per cross-pair group */
#define RAMD_PROBE_MAX_GRID              256u        /* Max non-anchor interior grid sample points */
#define RAMD_PROBE_MAX_ANCHORS           24u         /* Page 0 + A12..A31 power-of-2 + last page */

#ifdef YLRAMD_HOST_TEST
extern const volatile ULONG *g_host_m0_diag_ptr;
extern void ylramd_host_cache_sync_hook(ULONG op);
#define M0_DIAG_PTR()           (g_host_m0_diag_ptr)
#define RAMD_SYNC()             do { } while (0)
#define RAMD_USE_KSEG0_PFN(pfn) (0)
#define RAMD_SYNC_PRE_L1_D()    ylramd_host_cache_sync_hook(1u)
#define RAMD_SYNC_POST_L1_DI()  ylramd_host_cache_sync_hook(2u)
#define RAMD_SYNC_PRE_L2()      ylramd_host_cache_sync_hook(3u)
#define RAMD_SYNC_POST_L2_I()   ylramd_host_cache_sync_hook(4u)
#else
#define M0_DIAG_PTR()           ((const volatile ULONG *)(uintptr_t)M0_DIAG_KSEG1_ADDR)
#define RAMD_SYNC()             __asm__ volatile("sync" ::: "memory")
#define RAMD_USE_KSEG0_PFN(pfn) ((pfn) < 0x10000u)

/* Loongson-2F cache maintenance (64 KiB 4-way VIPT L1 D/I + 512 KiB 4-way PIPT L2).
 * Index_Writeback_Inv_D (cache 1) pushes dirty lines from all 4 VIPT colors into shared
 * PIPT L2 without discarding unrelated live data on partial-page transfers. */
static void ramd_flush_l1_dcache(void)
{
    for (ULONG va = 0x80000000u; va < 0x80004000u; va += 32u) {
        __asm__ volatile(
            "cache 1,0(%0)\n\tcache 1,1(%0)\n\tcache 1,2(%0)\n\tcache 1,3(%0)"
            :: "r"(va) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
}

static void ramd_flush_l1_icache(void)
{
    ULONG diag_val = 4u;
    for (ULONG va = 0x80000000u; va < 0x80004000u; va += 32u) {
        __asm__ volatile(
            "cache 0,0(%0)\n\tcache 0,1(%0)\n\tcache 0,2(%0)\n\tcache 0,3(%0)"
            :: "r"(va) : "memory");
    }
    __asm__ volatile("mtc0 %0, $22\n\tsync" :: "r"(diag_val) : "memory");
}

static void ramd_flush_l2_all(void)
{
    ramd_flush_l1_dcache();
    for (ULONG va = 0x80000000u; va < 0x80020000u; va += 32u) {
        __asm__ volatile(
            "cache 3,0(%0)\n\tcache 3,1(%0)\n\tcache 3,2(%0)\n\tcache 3,3(%0)"
            :: "r"(va) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
}

#define RAMD_SYNC_PRE_L1_D()    ramd_flush_l1_dcache()
#define RAMD_SYNC_POST_L1_DI()  do { ramd_flush_l1_dcache(); ramd_flush_l1_icache(); } while (0)
#define RAMD_SYNC_PRE_L2()      ramd_flush_l2_all()
#define RAMD_SYNC_POST_L2_I()   do { ramd_flush_l2_all(); ramd_flush_l1_icache(); } while (0)
#endif

extern NTSTATUS IoCreateDevice(PVOID DriverObject, ULONG DeviceExtensionSize,
                               UNICODE_STRING *DeviceName, ULONG DeviceType,
                               ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                               PVOID *DeviceObject);
extern void     IoDeleteDevice(PVOID DeviceObject);
extern NTSTATUS IoCreateSymbolicLink(UNICODE_STRING *SymLink, UNICODE_STRING *DeviceName);
extern NTSTATUS IoDeleteSymbolicLink(UNICODE_STRING *SymLink);
extern void     IofCompleteRequest(PVOID Irp, CHAR PriorityBoost);
extern PVOID    MmMapIoSpace(PHYSICAL_ADDRESS PhysAddr, ULONG Bytes, ULONG CacheEnable);
extern void     MmUnmapIoSpace(PVOID BaseAddress, ULONG Bytes);
extern PVOID    ExAllocatePool(ULONG PoolType, ULONG NumberOfBytes);
extern void     ExFreePool(PVOID P);
extern NTSTATUS RtlWriteRegistryValue(ULONG RelativeTo, const WCHAR *Path,
                                      const WCHAR *ValueName, ULONG ValueType,
                                      PVOID ValueData, ULONG ValueLength);
extern NTSTATUS ZwOpenKey(HANDLE *KeyHandle, ULONG DesiredAccess, OBJECT_ATTRIBUTES *ObjectAttributes);
extern NTSTATUS ZwQueryValueKey(HANDLE KeyHandle, UNICODE_STRING *ValueName,
                                ULONG KeyValueInformationClass, PVOID KeyValueInformation,
                                ULONG Length, ULONG *ResultLength);
extern NTSTATUS ZwClose(HANDLE Handle);

typedef struct {
    PVOID   dev_obj;
    ULONG   phys_base_lo;
    ULONG   phys_base_hi;
    ULONG   total_mb;
    ULONG   total_sectors;
    UCHAR   part_type;
    WCHAR   drive_letter;
    ULONG   sym_created;
    volatile ULONG read_ops;
    volatile ULONG write_ops;
} YLRAMD_STATE;

static YLRAMD_STATE g_ramd;

static const WCHAR g_dev_name_buf[] = {
    '\\','D','e','v','i','c','e','\\','Y','l','R','a','m','D','i','s','k','0',0
};
static WCHAR g_sym_name_buf[] = {
    '\\','D','o','s','D','e','v','i','c','e','s','\\','R',':',0
};
static const WCHAR g_reg_params_path[] = {
    '\\','R','e','g','i','s','t','r','y','\\','M','a','c','h','i','n','e','\\',
    'S','Y','S','T','E','M','\\','C','u','r','r','e','n','t','C','o','n','t','r','o','l','S','e','t','\\',
    'S','e','r','v','i','c','e','s','\\','y','l','r','a','m','d','\\','P','a','r','a','m','e','t','e','r','s',0
};
static const WCHAR g_val_drive_letter[] = {
    'D','r','i','v','e','L','e','t','t','e','r',0
};
static const WCHAR g_val_max_size_mb[] = {
    'M','a','x','S','i','z','e','M','B',0
};
static const WCHAR g_val_diag_stage[] = {
    'L','a','s','t','D','i','a','g','S','t','a','g','e',0
};
static const WCHAR g_val_diag_addr[] = {
    'L','a','s','t','D','i','a','g','A','d','d','r',0
};
static const WCHAR g_val_diag_got[] = {
    'L','a','s','t','D','i','a','g','G','o','t',0
};

static void record_diag(ULONG stage, ULONG addr, ULONG got)
{
    RtlWriteRegistryValue(0u /* RTL_REGISTRY_ABSOLUTE */, g_reg_params_path,
                          g_val_diag_stage, REG_DWORD, &stage, 4u);
    RtlWriteRegistryValue(0u /* RTL_REGISTRY_ABSOLUTE */, g_reg_params_path,
                          g_val_diag_addr, REG_DWORD, &addr, 4u);
    RtlWriteRegistryValue(0u /* RTL_REGISTRY_ABSOLUTE */, g_reg_params_path,
                          g_val_diag_got, REG_DWORD, &got, 4u);
}

static void make_ustr(UNICODE_STRING *u, const WCHAR *s)
{
    ULONG n = 0u;
    while (s[n])
        ++n;
    u->Length        = (USHORT)(n * 2u);
    u->MaximumLength = (USHORT)((n + 1u) * 2u);
    u->Buffer        = (WCHAR *)s;
}

static void mem_zero(PVOID p, ULONG n)
{
    UCHAR *b = (UCHAR *)p;
    for (ULONG i = 0u; i < n; ++i)
        b[i] = 0u;
}

static void put_le16(UCHAR *p, USHORT v)
{
    p[0] = (UCHAR)(v & 0xffu);
    p[1] = (UCHAR)((v >> 8) & 0xffu);
}

static void put_le32(UCHAR *p, ULONG v)
{
    p[0] = (UCHAR)(v & 0xffu);
    p[1] = (UCHAR)((v >> 8) & 0xffu);
    p[2] = (UCHAR)((v >> 16) & 0xffu);
    p[3] = (UCHAR)((v >> 24) & 0xffu);
}

static ULONG ylramd_highmem_checksum(ULONG magic, ULONG ver, ULONG sz,
                                     ULONG mem_mb, ULONG hi_mb,
                                     ULONG base_lo, ULONG base_hi)
{
    ULONG h = 0x811c9dc5u;
    const ULONG w[7] = { magic, ver, sz, mem_mb, hi_mb, base_lo, base_hi };
    for (ULONG i = 0u; i < 7u; ++i) {
        h ^= w[i];
        h = (h << 5) | (h >> 27);
        h += 0x9e3779b9u;
    }
    return h;
}

static PHYSICAL_ADDRESS add_pa64(ULONG base_lo, ULONG base_hi, ULONG off_lo, ULONG off_hi)
{
    PHYSICAL_ADDRESS pa;
    ULONG lo = base_lo + off_lo;
    ULONG carry = (lo < base_lo) ? 1u : 0u;
    pa.LowPart  = lo;
    pa.HighPart = (LONG)(base_hi + off_hi + carry);
    return pa;
}

/* Compute (mb * 1 MiB) - sub_bytes as 64-bit (lo, hi) using pure 32-bit math */
static void mb_minus_bytes_64(ULONG mb, ULONG sub_bytes, ULONG *out_lo, ULONG *out_hi)
{
    ULONG lo = mb << 20;
    ULONG hi = mb >> 12;
    if (lo < sub_bytes)
        --hi;
    lo -= sub_bytes;
    *out_lo = lo;
    *out_hi = hi;
}

/* P1-01: Validate physical address range before touching any hardware:
 *   - size_mb in [RAMD_MIN_FAT16_MB, RAMD_MAX_FAT16_MB]
 *   - 4 KiB page-aligned base
 *   - 64-bit base + size does not wrap
 *   - end <= 36-bit MIPS PA ceiling (0x10_00000000 = 64 GiB)
 *   - strictly disjoint from low RAM & PCI/MMIO [0x00000000, 0x20000000)
 */
static BOOLEAN validate_highmem_range(ULONG base_lo, ULONG base_hi, ULONG size_mb)
{
    if (size_mb < RAMD_MIN_FAT16_MB || size_mb > RAMD_MAX_FAT16_MB)
        return FALSE;
    if ((base_lo & 0x0FFFu) != 0u)
        return FALSE;
    if (base_hi == 0u && base_lo < RAMD_LOW_EXCLUDED_LIMIT)
        return FALSE;
    if (base_hi >= RAMD_PA36_LIMIT_HI)
        return FALSE;

    ULONG size_lo = size_mb << 20;
    ULONG size_hi = size_mb >> 12;
    ULONG end_lo  = base_lo + size_lo;
    ULONG carry   = (end_lo < base_lo) ? 1u : 0u;
    ULONG end_hi  = base_hi + size_hi;
    if (end_hi < base_hi)
        return FALSE;
    if (carry) {
        if (end_hi == 0xFFFFFFFFu)
            return FALSE;
        ++end_hi;
    }

    if (end_hi > RAMD_PA36_LIMIT_HI)
        return FALSE;
    if (end_hi == RAMD_PA36_LIMIT_HI && end_lo != 0u)
        return FALSE;

    return TRUE;
}

static BOOLEAN pa64_lt(ULONG a_lo, ULONG a_hi, ULONG b_lo, ULONG b_hi)
{
    if (a_hi != b_hi)
        return (a_hi < b_hi) ? TRUE : FALSE;
    return (a_lo < b_lo) ? TRUE : FALSE;
}

/* Execute one pre-mapped all-pairs anti-alias & dual-complement probe batch (<= 64 pages).
 * Every page in the batch is pre-mapped BEFORE a single test word is written, and original words
 * are restored in reverse order BEFORE unmapping, guaranteeing zero residual markers on any path. */
static BOOLEAN probe_run_batch(ULONG base_lo, ULONG base_hi,
                               const ULONG *pt_lo, const ULONG *pt_hi, ULONG n_pts)
{
    volatile ULONG *ptrs[RAMD_PROBE_BATCH_MAX];
    ULONG orig[RAMD_PROBE_BATCH_MAX];

    for (ULONG i = 0u; i < n_pts; ++i) {
        PHYSICAL_ADDRESS pa = add_pa64(base_lo, base_hi, pt_lo[i], pt_hi[i]);
        ptrs[i] = (volatile ULONG *)MmMapIoSpace(pa, 4096u, FALSE);
        if (!ptrs[i]) {
            for (ULONG j = 0u; j < i; ++j)
                MmUnmapIoSpace((PVOID)ptrs[j], 4096u);
            return FALSE;
        }
    }

    for (ULONG i = 0u; i < n_pts; ++i) {
        orig[i]    = ptrs[i][0];
        ptrs[i][0] = 0x5A3C96E1u ^ (i * 0x9E3779B9u + 0x13579BDFu);
    }
    RAMD_SYNC();

    BOOLEAN ok = TRUE;
    for (ULONG i = 0u; i < n_pts; ++i) {
        ULONG exp_a = 0x5A3C96E1u ^ (i * 0x9E3779B9u + 0x13579BDFu);
        if (ptrs[i][0] != exp_a) {
            ok = FALSE;
            break;
        }
    }
    if (ok) {
        for (ULONG i = 0u; i < n_pts; ++i) {
            ULONG exp_a = 0x5A3C96E1u ^ (i * 0x9E3779B9u + 0x13579BDFu);
            ptrs[i][0] = ~exp_a;
        }
        RAMD_SYNC();
        for (ULONG i = 0u; i < n_pts; ++i) {
            ULONG exp_b = ~(0x5A3C96E1u ^ (i * 0x9E3779B9u + 0x13579BDFu));
            if (ptrs[i][0] != exp_b) {
                ok = FALSE;
                break;
            }
        }
    }

    for (ULONG i = n_pts; i > 0u; --i) {
        ULONG idx = i - 1u;
        ptrs[idx][0] = orig[idx];
    }
    RAMD_SYNC();

    for (ULONG i = 0u; i < n_pts; ++i)
        MmUnmapIoSpace((PVOID)ptrs[i], 4096u);

    return ok;
}

/* NT351-R2 + M01: Non-destructive pre-mapped ALL-PAIRS anti-alias probe across the entire
 * sampled set (anchors + fine interior MiB grid):
 *   1. Anchor Set (page 0, ALL power-of-two byte offsets 4 KiB .. 2 GiB covering A12..A31
 *      including A25=32 MiB & A26=64 MiB, and exact last 4 KiB page; <= 22 pages).
 *   2. Fine interior MiB grid (1 MiB stride up to 256 MiB; <= 18 MiB stride up to 4095 MiB)
 *      partitioned into groups of <= 32 pages.
 *   3. Phase A: run pre-mapped batch (anchors U group[g]) for every group g (<= 54 pages).
 *   4. Phase B: run pre-mapped batch (group[g1] U group[g2]) for every pair 0 <= g1 < g2
 *      (<= 64 pages), guaranteeing EVERY pair of sampled pages co-exists in at least one
 *      pre-mapped batch with unconditional reverse-order restoration before unmapping. */
static BOOLEAN probe_highmem_range(ULONG base_lo, ULONG base_hi, ULONG size_mb)
{
    if (!validate_highmem_range(base_lo, base_hi, size_mb))
        return FALSE;

    ULONG last_lo = 0u, last_hi = 0u;
    mb_minus_bytes_64(size_mb, 4096u, &last_lo, &last_hi);

    ULONG anc_lo[RAMD_PROBE_MAX_ANCHORS];
    ULONG anc_hi[RAMD_PROBE_MAX_ANCHORS];
    ULONG n_anc = 0u;

    /* Anchor 0: first 4 KiB page */
    anc_lo[n_anc] = 0u;
    anc_hi[n_anc] = 0u;
    ++n_anc;

    /* Anchors for address lines A12..A31 (4 KiB .. 2 GiB) */
    for (ULONG bit = 12u; bit <= 31u && n_anc + 1u < RAMD_PROBE_MAX_ANCHORS; ++bit) {
        ULONG o_lo = (ULONG)1u << bit;
        ULONG o_hi = 0u;
        if (!pa64_lt(o_lo, o_hi, last_lo, last_hi))
            break;
        anc_lo[n_anc] = o_lo;
        anc_hi[n_anc] = o_hi;
        ++n_anc;
    }

    /* Final anchor: exact last 4 KiB page */
    anc_lo[n_anc] = last_lo;
    anc_hi[n_anc] = last_hi;
    ++n_anc;

    /* Collect all non-anchor interior grid MiB offsets (<= 256 points) */
    ULONG grid_mb[RAMD_PROBE_MAX_GRID];
    ULONG n_grid = 0u;
    const ULONG stride_mb = (size_mb <= 256u) ? 1u : ((size_mb + 239u) / 240u);

    for (ULONG mb = stride_mb; mb < size_mb && n_grid < RAMD_PROBE_MAX_GRID; mb += stride_mb) {
        ULONG o_lo = mb << 20;
        ULONG o_hi = mb >> 12;
        BOOLEAN is_anc = FALSE;
        for (ULONG a = 0u; a < n_anc; ++a) {
            if (anc_lo[a] == o_lo && anc_hi[a] == o_hi) {
                is_anc = TRUE;
                break;
            }
        }
        if (!is_anc)
            grid_mb[n_grid++] = mb;
    }

    if (n_grid == 0u)
        return probe_run_batch(base_lo, base_hi, anc_lo, anc_hi, n_anc);

    ULONG batch_lo[RAMD_PROBE_BATCH_MAX];
    ULONG batch_hi[RAMD_PROBE_BATCH_MAX];
    const ULONG n_groups = (n_grid + RAMD_PROBE_GROUP_MAX - 1u) / RAMD_PROBE_GROUP_MAX;

    /* Phase A: anchors U group[g] for every group g (<= 22 + 32 = 54 pages) */
    for (ULONG g = 0u; g < n_groups; ++g) {
        ULONG n_batch = 0u;
        for (ULONG a = 0u; a < n_anc; ++a) {
            batch_lo[n_batch] = anc_lo[a];
            batch_hi[n_batch] = anc_hi[a];
            ++n_batch;
        }
        ULONG start = g * RAMD_PROBE_GROUP_MAX;
        ULONG end   = start + RAMD_PROBE_GROUP_MAX;
        if (end > n_grid)
            end = n_grid;
        for (ULONG k = start; k < end; ++k) {
            batch_lo[n_batch] = grid_mb[k] << 20;
            batch_hi[n_batch] = grid_mb[k] >> 12;
            ++n_batch;
        }
        if (!probe_run_batch(base_lo, base_hi, batch_lo, batch_hi, n_batch))
            return FALSE;
    }

    /* Phase B: group[g1] U group[g2] for all pairs 0 <= g1 < g2 (<= 32 + 32 = 64 pages) */
    for (ULONG g1 = 0u; g1 < n_groups; ++g1) {
        ULONG s1 = g1 * RAMD_PROBE_GROUP_MAX;
        ULONG e1 = s1 + RAMD_PROBE_GROUP_MAX;
        if (e1 > n_grid)
            e1 = n_grid;
        for (ULONG g2 = g1 + 1u; g2 < n_groups; ++g2) {
            ULONG s2 = g2 * RAMD_PROBE_GROUP_MAX;
            ULONG e2 = s2 + RAMD_PROBE_GROUP_MAX;
            if (e2 > n_grid)
                e2 = n_grid;
            ULONG n_batch = 0u;
            for (ULONG k = s1; k < e1; ++k) {
                batch_lo[n_batch] = grid_mb[k] << 20;
                batch_hi[n_batch] = grid_mb[k] >> 12;
                ++n_batch;
            }
            for (ULONG k = s2; k < e2; ++k) {
                batch_lo[n_batch] = grid_mb[k] << 20;
                batch_hi[n_batch] = grid_mb[k] >> 12;
                ++n_batch;
            }
            if (!probe_run_batch(base_lo, base_hi, batch_lo, batch_hi, n_batch))
                return FALSE;
        }
    }

    return TRUE;
}

static void copy_chunk(volatile UCHAR *hi_ptr, UCHAR *mem_ptr, ULONG len, BOOLEAN is_write)
{
    if ((((ULONG)(uintptr_t)hi_ptr | (ULONG)(uintptr_t)mem_ptr | len) & 3u) == 0u) {
        volatile ULONG *r32 = (volatile ULONG *)hi_ptr;
        ULONG          *b32 = (ULONG *)mem_ptr;
        ULONG           n32 = len >> 2;
        if (is_write) {
            for (ULONG i = 0u; i < n32; ++i)
                r32[i] = b32[i];
        } else {
            for (ULONG i = 0u; i < n32; ++i)
                b32[i] = r32[i];
        }
    } else {
        if (is_write) {
            for (ULONG i = 0u; i < len; ++i)
                hi_ptr[i] = mem_ptr[i];
        } else {
            for (ULONG i = 0u; i < len; ++i)
                mem_ptr[i] = hi_ptr[i];
        }
    }
}

/* P1-02 + P2-01: Transactional sliding-window transfer of ANY legal volume-bounded length.
 *   - Supports linear kernel buffers OR unmapped MDLs (via MmMapIoSpace; zero MmMapLockedPages).
 *   - For length <= 1 MiB, uses zero-allocation stack tracking arrays.
 *   - For writes > 1 MiB, dynamically allocates the tracking arrays via ExAllocatePool so ALL
 *     required high-RAM windows and MDL pages are pre-mapped BEFORE a single byte is modified;
 *     if pool or any MmMapIoSpace fails, all mappings are rolled back and
 *     STATUS_INSUFFICIENT_RESOURCES is returned with ZERO bytes modified.
 *   - Reads > 1 MiB are streamed by caller in <= 1 MiB chunks (zero heap allocation, zero side effects). */
typedef struct {
    UCHAR *win;
    ULONG  map_len;
    ULONG  page_off;
    ULONG  chunk;
} RAMD_HI_WIN;

static NTSTATUS ramd_transfer_core(ULONG off_lo, ULONG off_hi,
                                   UCHAR *linear_buf, UCHAR *unmapped_mdl,
                                   ULONG mdl_skip_bytes,
                                   ULONG length, BOOLEAN is_write,
                                   BOOLEAN sync_cpu_caches)
{
    if (length == 0u)
        return STATUS_SUCCESS;
    if (!linear_buf && !unmapped_mdl)
        return STATUS_INVALID_PARAMETER;

    /* Compute exact number of high-RAM windows needed */
    ULONG need_hi = 0u;
    {
        ULONG tmp_lo = off_lo;
        ULONG rem    = length;
        while (rem > 0u) {
            ULONG page_off = tmp_lo & 0x0FFFu;
            ULONG max_here = RAMD_WINDOW_BYTES - page_off;
            ULONG chunk    = (rem < max_here) ? rem : max_here;
            ++need_hi;
            tmp_lo += chunk;
            rem    -= chunk;
        }
    }

    /* Validate unmapped MDL & compute exact MDL page count needed */
    ULONG need_mdl   = 0u;
    ULONG start_pfn  = 0u;
    ULONG start_poff = 0u;
    const ULONG *pfns = 0;
    if (unmapped_mdl) {
        ULONG mdl_byte_cnt = *(ULONG *)(unmapped_mdl + 0x14u);
        ULONG mdl_byte_off = *(ULONG *)(unmapped_mdl + 0x18u);
        if (mdl_byte_off >= 4096u || mdl_skip_bytes > mdl_byte_cnt ||
            length > (mdl_byte_cnt - mdl_skip_bytes))
            return STATUS_INVALID_PARAMETER;

        ULONG abs_start = mdl_byte_off + mdl_skip_bytes;
        start_pfn  = abs_start >> 12;
        start_poff = abs_start & 0x0FFFu;
        need_mdl   = (start_poff + length + 4095u) >> 12;
        if (need_mdl == 0u)
            return STATUS_INVALID_PARAMETER;

        USHORT mdl_size = *(USHORT *)(unmapped_mdl + 0x04u);
        if (mdl_size != 0u && (ULONG)mdl_size < (0x1cu + (start_pfn + need_mdl) * 4u))
            return STATUS_INVALID_PARAMETER;
        pfns = (const ULONG *)(unmapped_mdl + 0x1cu);
    }

    RAMD_HI_WIN stack_hi[RAMD_STACK_HIGH_WINS];
    UCHAR      *stack_mdl[RAMD_STACK_MDL_PAGES];
    RAMD_HI_WIN *hi_arr  = stack_hi;
    UCHAR      **mdl_arr = stack_mdl;
    PVOID        dyn_buf = 0;

    if (need_hi > RAMD_STACK_HIGH_WINS || need_mdl > RAMD_STACK_MDL_PAGES) {
        ULONG hi_bytes  = need_hi * (ULONG)sizeof(RAMD_HI_WIN);
        ULONG mdl_bytes = need_mdl * (ULONG)sizeof(UCHAR *);
        if (need_hi > 0x00100000u || need_mdl > 0x00100000u)
            return STATUS_INSUFFICIENT_RESOURCES;
        dyn_buf = ExAllocatePool(0u /* NonPagedPool */, hi_bytes + mdl_bytes);
        if (!dyn_buf)
            return STATUS_INSUFFICIENT_RESOURCES;
        hi_arr  = (RAMD_HI_WIN *)dyn_buf;
        mdl_arr = (UCHAR **)((UCHAR *)dyn_buf + hi_bytes);
    }

    ULONG   hi_cnt            = 0u;
    ULONG   mdl_cnt           = 0u;
    BOOLEAN used_uncached_mdl = FALSE;

    /* Phase 1a: Resolve all required unmapped MDL 4 KiB pages.
     * On real Loongson-2F hardware, low 256 MiB RAM (pfn < 0x10000) is accessed CACHED
     * via direct-mapped KSEG0 (zero PTE pressure + full PIPT L2 coherency with FASTFAT/Cc).
     * Any fallback pfn >= 0x10000 (or host test) maps via MmMapIoSpace with full L2 sync. */
    if (unmapped_mdl) {
        for (ULONG p = 0u; p < need_mdl; ++p) {
            ULONG pfn = pfns[start_pfn + p];
            if (RAMD_USE_KSEG0_PFN(pfn)) {
                mdl_arr[mdl_cnt++] = (UCHAR *)(uintptr_t)(0x80000000u | (pfn << 12));
            } else {
                PHYSICAL_ADDRESS pa;
                pa.LowPart  = pfn << 12;
                pa.HighPart = (LONG)(pfn >> 20);
                UCHAR *va = (UCHAR *)MmMapIoSpace(pa, 4096u, FALSE);
                if (!va) {
                    for (ULONG j = 0u; j < mdl_cnt; ++j) {
                        if (!RAMD_USE_KSEG0_PFN(pfns[start_pfn + j]))
                            MmUnmapIoSpace(mdl_arr[j], 4096u);
                    }
                    if (dyn_buf) ExFreePool(dyn_buf);
                    return STATUS_INSUFFICIENT_RESOURCES;
                }
                mdl_arr[mdl_cnt++] = va;
                used_uncached_mdl  = TRUE;
            }
        }
    }

    /* Phase 1b: Pre-map all required high-RAM 64 KiB windows */
    ULONG cur_lo = off_lo;
    ULONG cur_hi = off_hi;
    ULONG rem    = length;
    while (rem > 0u) {
        ULONG page_off = cur_lo & 0x0FFFu;
        ULONG max_here = RAMD_WINDOW_BYTES - page_off;
        ULONG chunk    = (rem < max_here) ? rem : max_here;
        ULONG map_len  = (page_off + chunk + 0x0FFFu) & ~0x0FFFu;

        PHYSICAL_ADDRESS page_pa = add_pa64(g_ramd.phys_base_lo, g_ramd.phys_base_hi,
                                            cur_lo & ~0x0FFFu, cur_hi);
        UCHAR *win = (UCHAR *)MmMapIoSpace(page_pa, map_len, FALSE);
        if (!win) {
            for (ULONG j = 0u; j < hi_cnt; ++j)
                MmUnmapIoSpace(hi_arr[j].win, hi_arr[j].map_len);
            if (unmapped_mdl) {
                for (ULONG j = 0u; j < mdl_cnt; ++j) {
                    if (!RAMD_USE_KSEG0_PFN(pfns[start_pfn + j]))
                        MmUnmapIoSpace(mdl_arr[j], 4096u);
                }
            }
            if (dyn_buf) ExFreePool(dyn_buf);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        hi_arr[hi_cnt].win      = win;
        hi_arr[hi_cnt].map_len  = map_len;
        hi_arr[hi_cnt].page_off = page_off;
        hi_arr[hi_cnt].chunk    = chunk;
        ++hi_cnt;

        ULONG next_lo = cur_lo + chunk;
        if (next_lo < cur_lo)
            ++cur_hi;
        cur_lo = next_lo;
        rem   -= chunk;
    }

    /* Pre-Phase 2 Loongson-2F cache sync:
     * Evict dirty lines from all 4 VIPT L1 D-cache colors (and L2 if uncached MDL fallback)
     * BEFORE touching the buffer, preventing stale-read on writes AND preventing a dirty
     * opposite-color Zero-Page-Thread / caller line from later clobbering our read data. */
    if (sync_cpu_caches) {
        if (used_uncached_mdl)
            RAMD_SYNC_PRE_L2();
        else
            RAMD_SYNC_PRE_L1_D();
    }

    /* Phase 2: Commit (cannot fail; all mappings are live) */
    if (linear_buf) {
        UCHAR *bp = linear_buf;
        for (ULONG w = 0u; w < hi_cnt; ++w) {
            copy_chunk((volatile UCHAR *)(hi_arr[w].win + hi_arr[w].page_off),
                       bp, hi_arr[w].chunk, is_write);
            bp += hi_arr[w].chunk;
        }
    } else {
        ULONG p_idx = 0u;
        ULONG p_off = start_poff;
        for (ULONG w = 0u; w < hi_cnt; ++w) {
            volatile UCHAR *hp = (volatile UCHAR *)(hi_arr[w].win + hi_arr[w].page_off);
            ULONG w_rem = hi_arr[w].chunk;
            while (w_rem > 0u) {
                ULONG p_avail = 4096u - p_off;
                ULONG step    = (w_rem < p_avail) ? w_rem : p_avail;
                copy_chunk(hp, mdl_arr[p_idx] + p_off, step, is_write);
                hp    += step;
                w_rem -= step;
                p_off += step;
                if (p_off == 4096u) {
                    p_off = 0u;
                    ++p_idx;
                }
            }
        }
    }

    if (is_write) {
        RAMD_SYNC();
    } else if (sync_cpu_caches) {
        if (used_uncached_mdl) {
            RAMD_SYNC();
            RAMD_SYNC_POST_L2_I();
        } else {
            RAMD_SYNC_POST_L1_DI();
        }
    }

    /* Phase 3: Teardown */
    for (ULONG j = 0u; j < hi_cnt; ++j)
        MmUnmapIoSpace(hi_arr[j].win, hi_arr[j].map_len);
    if (unmapped_mdl) {
        for (ULONG j = 0u; j < mdl_cnt; ++j) {
            if (!RAMD_USE_KSEG0_PFN(pfns[start_pfn + j]))
                MmUnmapIoSpace(mdl_arr[j], 4096u);
        }
    }
    if (dyn_buf)
        ExFreePool(dyn_buf);

    return STATUS_SUCCESS;
}

static NTSTATUS ramd_transfer(ULONG off_lo, ULONG off_hi, UCHAR *buf, ULONG length, BOOLEAN is_write)
{
    return ramd_transfer_core(off_lo, off_hi, buf, 0, 0u, length, is_write, FALSE);
}

static NTSTATUS ramd_zero_range(ULONG off_lo, ULONG off_hi, ULONG length)
{
    ULONG cur_lo = off_lo;
    ULONG cur_hi = off_hi;
    ULONG rem    = length;

    while (rem > 0u) {
        ULONG page_off = cur_lo & 0x0FFFu;
        ULONG max_here = RAMD_WINDOW_BYTES - page_off;
        ULONG chunk    = (rem < max_here) ? rem : max_here;
        ULONG map_len  = (page_off + chunk + 0x0FFFu) & ~0x0FFFu;

        PHYSICAL_ADDRESS page_pa = add_pa64(g_ramd.phys_base_lo, g_ramd.phys_base_hi,
                                            cur_lo & ~0x0FFFu, cur_hi);
        UCHAR *win = (UCHAR *)MmMapIoSpace(page_pa, map_len, FALSE);
        if (!win)
            return STATUS_INSUFFICIENT_RESOURCES;

        UCHAR *ram_ptr = win + page_off;
        if ((((ULONG)(uintptr_t)ram_ptr | chunk) & 3u) == 0u) {
            volatile ULONG *r32 = (volatile ULONG *)ram_ptr;
            ULONG           n32 = chunk >> 2;
            for (ULONG i = 0u; i < n32; ++i)
                r32[i] = 0u;
        } else {
            volatile UCHAR *r8 = (volatile UCHAR *)ram_ptr;
            for (ULONG i = 0u; i < chunk; ++i)
                r8[i] = 0u;
        }
        RAMD_SYNC();
        MmUnmapIoSpace(win, map_len);

        ULONG next_lo = cur_lo + chunk;
        if (next_lo < cur_lo)
            ++cur_hi;
        cur_lo = next_lo;
        rem   -= chunk;
    }
    return STATUS_SUCCESS;
}

/* P2-02: Pre-format the RAMDisk as a spec-compliant FAT16 volume (< 300 KiB metadata).
 * Enforces 3..4095 MiB and verifies DataClusters in [4085, 65524] BEFORE writing. */
static NTSTATUS ramd_format_fat16(ULONG disk_mb)
{
    if (disk_mb < RAMD_MIN_FAT16_MB || disk_mb > RAMD_MAX_FAT16_MB)
        return STATUS_INVALID_PARAMETER;

    ULONG total_secs = disk_mb * 2048u;

    /* Select cluster size so DataClusters falls cleanly inside FAT16 [4085..65524] */
    UCHAR spc;
    if (disk_mb <= 31u)        spc = 1u;
    else if (disk_mb <= 63u)   spc = 2u;
    else if (disk_mb <= 127u)  spc = 4u;
    else if (disk_mb <= 255u)  spc = 8u;
    else if (disk_mb <= 511u)  spc = 16u;
    else if (disk_mb <= 1023u) spc = 32u;
    else if (disk_mb <= 2047u) spc = 64u;
    else                       spc = 128u;

    const ULONG rsvd_secs = 1u;
    const ULONG root_ents = 512u;
    const ULONG root_secs = 32u;

    /* Two-pass exact SectorsPerFat convergence */
    if (total_secs <= rsvd_secs + root_secs)
        return STATUS_INVALID_PARAMETER;
    ULONG data_secs = total_secs - rsvd_secs - root_secs;
    ULONG spf = (((data_secs / spc) + 2u) * 2u + 511u) / 512u;
    if (total_secs <= rsvd_secs + root_secs + 2u * spf)
        return STATUS_INVALID_PARAMETER;
    data_secs = total_secs - rsvd_secs - root_secs - 2u * spf;
    spf = (((data_secs / spc) + 2u) * 2u + 511u) / 512u;
    if (total_secs <= rsvd_secs + root_secs + 2u * spf)
        return STATUS_INVALID_PARAMETER;
    data_secs = total_secs - rsvd_secs - root_secs - 2u * spf;

    ULONG data_clusters = data_secs / spc;
    if (data_clusters < 4085u || data_clusters > 65524u)
        return STATUS_INVALID_PARAMETER;
    if (spf == 0u || spf > 256u || (spf * 256u) < (data_clusters + 2u))
        return STATUS_INVALID_PARAMETER;

    ULONG meta_secs = rsvd_secs + 2u * spf + root_secs;
    NTSTATUS st = ramd_zero_range(0u, 0u, meta_secs * 512u);
    if (st != STATUS_SUCCESS)
        return st;

    static UCHAR sec[512];
    mem_zero(sec, sizeof(sec));

    /* Sector 0: FAT16 Boot Sector / BPB */
    sec[0] = 0xEBu; sec[1] = 0x3Cu; sec[2] = 0x90u;
    sec[3] = 'Y'; sec[4] = 'L'; sec[5] = 'R'; sec[6] = 'A';
    sec[7] = 'M'; sec[8] = 'D'; sec[9] = '3'; sec[10] = '5';
    put_le16(&sec[11], 512u);                           /* BPB_BytsPerSec */
    sec[13] = spc;                                      /* BPB_SecPerClus */
    put_le16(&sec[14], (USHORT)rsvd_secs);              /* BPB_RsvdSecCnt */
    sec[16] = 2u;                                       /* BPB_NumFATs */
    put_le16(&sec[17], (USHORT)root_ents);              /* BPB_RootEntCnt */
    put_le16(&sec[19], (total_secs < 65536u) ? (USHORT)total_secs : 0u);
    sec[21] = 0xF8u;                                    /* BPB_Media (Fixed) */
    put_le16(&sec[22], (USHORT)spf);                    /* BPB_FATSz16 */
    put_le16(&sec[24], 32u);                            /* BPB_SecPerTrk */
    put_le16(&sec[26], 64u);                            /* BPB_NumHeads */
    put_le32(&sec[28], 0u);                             /* BPB_HiddSec */
    put_le32(&sec[32], (total_secs >= 65536u) ? total_secs : 0u);
    sec[36] = 0x80u;                                    /* BS_DrvNum */
    sec[38] = 0x29u;                                    /* BS_BootSig */
    put_le32(&sec[39], 0x2089B351u ^ total_secs);       /* BS_VolID */
    static const char vol_lab[11] = "LOONGSONRAM";
    static const char fs_type[8]  = "FAT16   ";
    for (ULONG i = 0u; i < 11u; ++i) sec[43u + i] = (UCHAR)vol_lab[i];
    for (ULONG i = 0u; i < 8u;  ++i) sec[54u + i] = (UCHAR)fs_type[i];
    sec[510] = 0x55u;
    sec[511] = 0xAAu;

    st = ramd_transfer(0u, 0u, sec, 512u, TRUE);
    if (st != STATUS_SUCCESS)
        return st;

    /* FAT1 & FAT2 initial cluster markers (clusters 0 & 1 reserved) */
    UCHAR fat_hdr[4] = { 0xF8u, 0xFFu, 0xFFu, 0xFFu };
    st = ramd_transfer(rsvd_secs * 512u, 0u, fat_hdr, 4u, TRUE);
    if (st != STATUS_SUCCESS)
        return st;
    st = ramd_transfer((rsvd_secs + spf) * 512u, 0u, fat_hdr, 4u, TRUE);
    if (st != STATUS_SUCCESS)
        return st;

    /* Root directory volume label entry */
    UCHAR vol_ent[32];
    mem_zero(vol_ent, sizeof(vol_ent));
    for (ULONG i = 0u; i < 11u; ++i)
        vol_ent[i] = (UCHAR)vol_lab[i];
    vol_ent[11] = 0x08u; /* ATTR_VOLUME_ID */
    st = ramd_transfer((rsvd_secs + 2u * spf) * 512u, 0u, vol_ent, 32u, TRUE);
    return st;
}

static void read_registry_overrides(WCHAR *drive_letter_out, ULONG *max_mb_out)
{
    UNICODE_STRING key_path;
    OBJECT_ATTRIBUTES oa;
    HANDLE hkey = 0;

    make_ustr(&key_path, g_reg_params_path);
    oa.Length                   = sizeof(oa);
    oa.RootDirectory            = 0;
    oa.ObjectName               = &key_path;
    oa.Attributes               = OBJ_CASE_INSENSITIVE;
    oa.SecurityDescriptor       = 0;
    oa.SecurityQualityOfService = 0;

    if (ZwOpenKey(&hkey, KEY_READ, &oa) != STATUS_SUCCESS || !hkey)
        return;

    UCHAR qbuf[64];
    ULONG res_len = 0u;
    UNICODE_STRING vname;

    make_ustr(&vname, g_val_drive_letter);
    if (ZwQueryValueKey(hkey, &vname, KeyValuePartialInformation, qbuf, sizeof(qbuf), &res_len) == STATUS_SUCCESS) {
        KEY_VALUE_PARTIAL_INFORMATION *kv = (KEY_VALUE_PARTIAL_INFORMATION *)qbuf;
        if (kv->Type == REG_SZ && kv->DataLength >= 2u) {
            WCHAR ch = (WCHAR)(kv->Data[0] | ((USHORT)kv->Data[1] << 8));
            if (ch >= 'a' && ch <= 'z')
                ch = (WCHAR)(ch - ('a' - 'A'));
            if (ch >= 'C' && ch <= 'Z')
                *drive_letter_out = ch;
        }
    }

    make_ustr(&vname, g_val_max_size_mb);
    if (ZwQueryValueKey(hkey, &vname, KeyValuePartialInformation, qbuf, sizeof(qbuf), &res_len) == STATUS_SUCCESS) {
        KEY_VALUE_PARTIAL_INFORMATION *kv = (KEY_VALUE_PARTIAL_INFORMATION *)qbuf;
        if (kv->Type == REG_DWORD && kv->DataLength >= 4u) {
            ULONG val = (ULONG)kv->Data[0] | ((ULONG)kv->Data[1] << 8) |
                        ((ULONG)kv->Data[2] << 16) | ((ULONG)kv->Data[3] << 24);
            if (val > 0u)
                *max_mb_out = val;
        }
    }

    ZwClose(hkey);
}

static NTSTATUS complete_irp(PVOID irp, NTSTATUS status, ULONG info, CHAR boost)
{
    *(NTSTATUS *)((UCHAR *)irp + 0x18u) = status;
    *(ULONG *)((UCHAR *)irp + 0x1cu)    = info;
    IofCompleteRequest(irp, boost);
    return status;
}

static NTSTATUS YlRamdCreateClose(PVOID dev_obj, PVOID irp)
{
    (void)dev_obj;
    return complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
}

static NTSTATUS YlRamdReadWrite(PVOID dev_obj, PVOID irp, BOOLEAN is_write)
{
    (void)dev_obj;
    UCHAR *irp_b  = (UCHAR *)irp;
    UCHAR *stack  = *(UCHAR **)(irp_b + 0x60u);
    ULONG  length = *(ULONG *)(stack + 0x04u);
    ULONG  off_lo = *(ULONG *)(stack + 0x0cu);
    ULONG  off_hi = *(ULONG *)(stack + 0x10u);

    if (length == 0u)
        return complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
    if ((length & 511u) || (off_lo & 511u) || (off_hi >> 9) != 0u)
        return complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);

    ULONG lba     = (off_lo >> 9) | (off_hi << 23);
    ULONG sec_cnt = length >> 9;
    if (lba >= g_ramd.total_sectors || sec_cnt > (g_ramd.total_sectors - lba))
        return complete_irp(irp, STATUS_NONEXISTENT_SECTOR, 0u, IO_NO_INCREMENT);

    UCHAR *linear_buf   = 0;
    UCHAR *unmapped_mdl = 0;
    UCHAR *mdl          = *(UCHAR **)(irp_b + 0x04u);
    if (mdl) {
        ULONG mdl_byte_cnt = *(ULONG *)(mdl + 0x14u);
        if (mdl_byte_cnt < length)
            return complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        USHORT flags = *(USHORT *)(mdl + 0x06u);
        if (flags & 0x0005u) {
            linear_buf = *(UCHAR **)(mdl + 0x0cu);
            if (!linear_buf)
                return complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        } else {
            unmapped_mdl = mdl;
        }
    } else {
        linear_buf = *(UCHAR **)(irp_b + 0x0cu);
        if (!linear_buf)
            return complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
    }

    NTSTATUS st = STATUS_SUCCESS;
    if (!is_write && length > RAMD_STACK_IO_BYTES) {
        /* Stream large reads in <= 1 MiB stack-bounded chunks (zero heap alloc, read-only) */
        ULONG cur_lo = off_lo;
        ULONG cur_hi = off_hi;
        ULONG done   = 0u;
        while (done < length) {
            ULONG rem   = length - done;
            ULONG chunk = (rem > RAMD_STACK_IO_BYTES) ? RAMD_STACK_IO_BYTES : rem;
            st = ramd_transfer_core(cur_lo, cur_hi,
                                    linear_buf ? (linear_buf + done) : 0,
                                    unmapped_mdl, done, chunk, FALSE, TRUE);
            if (st != STATUS_SUCCESS)
                break;
            ULONG next_lo = cur_lo + chunk;
            if (next_lo < cur_lo)
                ++cur_hi;
            cur_lo = next_lo;
            done  += chunk;
        }
    } else {
        /* Writes (any size) and reads <= 1 MiB: single atomic pre-mapped transaction */
        st = ramd_transfer_core(off_lo, off_hi, linear_buf, unmapped_mdl, 0u, length, is_write, TRUE);
    }
    if (st == STATUS_SUCCESS) {
        if (is_write) g_ramd.write_ops++;
        else          g_ramd.read_ops++;
        return complete_irp(irp, STATUS_SUCCESS, length, IO_DISK_INCREMENT);
    }
    return complete_irp(irp, st, 0u, IO_NO_INCREMENT);
}

static NTSTATUS YlRamdRead(PVOID dev_obj, PVOID irp)  { return YlRamdReadWrite(dev_obj, irp, FALSE); }
static NTSTATUS YlRamdWrite(PVOID dev_obj, PVOID irp) { return YlRamdReadWrite(dev_obj, irp, TRUE);  }

static NTSTATUS YlRamdDeviceControl(PVOID dev_obj, PVOID irp)
{
    (void)dev_obj;
    UCHAR *irp_b   = (UCHAR *)irp;
    UCHAR *stack   = *(UCHAR **)(irp_b + 0x60u);
    ULONG  out_len = *(ULONG *)(stack + 0x04u);
    ULONG  in_len  = *(ULONG *)(stack + 0x08u);
    ULONG  code    = *(ULONG *)(stack + 0x0cu);
    PVOID  sys_buf = *(PVOID *)(irp_b + 0x0cu);

    switch (code) {
    case IOCTL_DISK_CHECK_VERIFY:
    case IOCTL_STORAGE_CHECK_VERIFY: {
        ULONG info = 0u;
        if (out_len >= 4u && sys_buf) {
            *(ULONG *)sys_buf = 0u;
            info = 4u;
        }
        return complete_irp(irp, STATUS_SUCCESS, info, IO_NO_INCREMENT);
    }
    case IOCTL_DISK_IS_WRITABLE:
    case IOCTL_DISK_FORMAT_TRACKS:
    case IOCTL_DISK_FORMAT_TRACKS_EX:
        return complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);

    case IOCTL_DISK_GET_DRIVE_GEOMETRY:
    case IOCTL_DISK_GET_MEDIA_TYPES:
    case IOCTL_STORAGE_GET_MEDIA_TYPES: {
        if (out_len < sizeof(DISK_GEOMETRY) || !sys_buf)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        DISK_GEOMETRY *dg = (DISK_GEOMETRY *)sys_buf;
        mem_zero(dg, sizeof(*dg));
        dg->Cylinders.LowPart  = g_ramd.total_mb;
        dg->Cylinders.HighPart = 0;
        dg->MediaType          = 12u; /* FixedMedia */
        dg->TracksPerCylinder  = 64u;
        dg->SectorsPerTrack    = 32u;
        dg->BytesPerSector     = 512u;
        return complete_irp(irp, STATUS_SUCCESS, sizeof(DISK_GEOMETRY), IO_NO_INCREMENT);
    }

    case IOCTL_DISK_GET_PARTITION_INFO: {
        if (out_len < sizeof(PARTITION_INFORMATION) || !sys_buf)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        PARTITION_INFORMATION *pi = (PARTITION_INFORMATION *)sys_buf;
        mem_zero(pi, sizeof(*pi));
        pi->StartingOffset.LowPart   = 0u;
        pi->StartingOffset.HighPart  = 0;
        pi->PartitionLength.LowPart  = g_ramd.total_sectors << 9;
        pi->PartitionLength.HighPart = (LONG)(g_ramd.total_sectors >> 23);
        pi->HiddenSectors            = 0u;
        pi->PartitionNumber          = 1u;
        pi->PartitionType            = g_ramd.part_type;
        pi->BootIndicator            = FALSE;
        pi->RecognizedPartition      = TRUE;
        pi->RewritePartition         = FALSE;
        return complete_irp(irp, STATUS_SUCCESS, sizeof(PARTITION_INFORMATION), IO_NO_INCREMENT);
    }

    case IOCTL_DISK_SET_PARTITION_INFO: {
        if (in_len < 1u || !sys_buf)
            return complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        g_ramd.part_type = *(UCHAR *)sys_buf;
        return complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
    }

    case IOCTL_DISK_VERIFY: {
        if (in_len < sizeof(VERIFY_INFORMATION) || !sys_buf)
            return complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        VERIFY_INFORMATION *vi = (VERIFY_INFORMATION *)sys_buf;
        ULONG off_lo = vi->StartingOffset.LowPart;
        ULONG off_hi = (ULONG)vi->StartingOffset.HighPart;
        if ((vi->Length & 511u) || (off_lo & 511u) || (off_hi >> 9) != 0u)
            return complete_irp(irp, STATUS_INVALID_PARAMETER, 0u, IO_NO_INCREMENT);
        ULONG lba = (off_lo >> 9) | (off_hi << 23);
        ULONG cnt = vi->Length >> 9;
        if (lba >= g_ramd.total_sectors || cnt > (g_ramd.total_sectors - lba))
            return complete_irp(irp, STATUS_NONEXISTENT_SECTOR, 0u, IO_NO_INCREMENT);
        return complete_irp(irp, STATUS_SUCCESS, 0u, IO_NO_INCREMENT);
    }

    case IOCTL_YLRAMD_GET_INFO: {
        if (out_len < sizeof(YLRAMD_INFO) || !sys_buf)
            return complete_irp(irp, STATUS_BUFFER_TOO_SMALL, 0u, IO_NO_INCREMENT);
        YLRAMD_INFO *info = (YLRAMD_INFO *)sys_buf;
        info->magic         = 0x52414D44u;
        info->version       = 0x00010000u;
        info->phys_base_lo  = g_ramd.phys_base_lo;
        info->phys_base_hi  = g_ramd.phys_base_hi;
        info->total_mb      = g_ramd.total_mb;
        info->total_sectors = g_ramd.total_sectors;
        info->drive_letter  = (ULONG)g_ramd.drive_letter;
        info->reserved      = 0u;
        info->read_ops      = g_ramd.read_ops;
        info->write_ops     = g_ramd.write_ops;
        return complete_irp(irp, STATUS_SUCCESS, sizeof(YLRAMD_INFO), IO_NO_INCREMENT);
    }

    default:
        return complete_irp(irp, STATUS_INVALID_DEVICE_REQUEST, 0u, IO_NO_INCREMENT);
    }
}

static void YlRamdUnload(PVOID driver_obj)
{
    (void)driver_obj;
    if (g_ramd.sym_created) {
        UNICODE_STRING usym;
        make_ustr(&usym, g_sym_name_buf);
        IoDeleteSymbolicLink(&usym);
        g_ramd.sym_created = 0u;
    }
    if (g_ramd.dev_obj) {
        IoDeleteDevice(g_ramd.dev_obj);
        g_ramd.dev_obj = 0;
    }
}

NTSTATUS DriverEntry(PVOID driver_obj, PVOID registry_path)
{
    (void)registry_path;
    mem_zero(&g_ramd, sizeof(g_ramd));

    /* 1. Read and verify versioned + checksummed 'HMEM' sub-record in M0_DIAG */
    const volatile ULONG *diag = M0_DIAG_PTR();
    if (!diag || diag[0] != M0_DIAG_MAGIC) {
        record_diag(1u, M0_DIAG_KSEG1_ADDR, diag ? diag[0] : 0u);
        return STATUS_NO_SUCH_DEVICE;
    }

    ULONG hm_magic   = diag[M0_DIAG_OFF_HIGHMEM_MAGIC >> 2];
    ULONG hm_ver     = diag[M0_DIAG_OFF_HIGHMEM_VER >> 2];
    ULONG hm_size    = diag[M0_DIAG_OFF_HIGHMEM_SIZE >> 2];
    ULONG memsize_mb = diag[M0_DIAG_OFF_MEMSIZE_MB >> 2];
    ULONG highmem_mb = diag[M0_DIAG_OFF_HIGHMEM_MB >> 2];
    ULONG base_lo    = diag[M0_DIAG_OFF_HIGHMEM_BASE_LO >> 2];
    ULONG base_hi    = diag[M0_DIAG_OFF_HIGHMEM_BASE_HI >> 2];
    ULONG hm_csum    = diag[M0_DIAG_OFF_HIGHMEM_CSUM >> 2];

    if (hm_magic != M0_HIGHMEM_MAGIC || hm_ver != M0_HIGHMEM_VER || hm_size != M0_HIGHMEM_SIZE) {
        record_diag(2u, hm_magic, (hm_ver << 16) | (hm_size & 0xffffu));
        return STATUS_NO_SUCH_DEVICE;
    }
    if (hm_csum != ylramd_highmem_checksum(hm_magic, hm_ver, hm_size,
                                           memsize_mb, highmem_mb, base_lo, base_hi)) {
        record_diag(3u, hm_csum, highmem_mb);
        return STATUS_NO_SUCH_DEVICE;
    }
    if (highmem_mb == 0u || (base_lo == 0u && base_hi == 0u)) {
        record_diag(4u, base_lo, highmem_mb);
        return STATUS_NO_SUCH_DEVICE;
    }

    /* 2. Apply optional registry overrides (DriveLetter, MaxSizeMB) */
    WCHAR drive_letter = 'R';
    ULONG max_mb = 0u;
    read_registry_overrides(&drive_letter, &max_mb);
    if (max_mb > 0u && max_mb < highmem_mb)
        highmem_mb = max_mb;

    /* Cap to FAT16 ceiling so reported geometry matches formatted filesystem */
    if (highmem_mb > RAMD_MAX_FAT16_MB)
        highmem_mb = RAMD_MAX_FAT16_MB;

    /* Reject < 3 MiB (cannot form spec-compliant FAT16 >= 4085 clusters) */
    if (highmem_mb < RAMD_MIN_FAT16_MB) {
        record_diag(5u, base_lo, highmem_mb);
        return STATUS_INVALID_PARAMETER;
    }

    /* 3. Validate 36-bit PA bounds / alignment / non-overlap and run strided probe */
    if (!validate_highmem_range(base_lo, base_hi, highmem_mb)) {
        record_diag(6u, base_lo, highmem_mb);
        return STATUS_NO_SUCH_DEVICE;
    }
    if (!probe_highmem_range(base_lo, base_hi, highmem_mb)) {
        record_diag(7u, base_lo, highmem_mb);
        return STATUS_NO_SUCH_DEVICE;
    }

    g_ramd.phys_base_lo  = base_lo;
    g_ramd.phys_base_hi  = base_hi;
    g_ramd.total_mb      = highmem_mb;
    g_ramd.total_sectors = highmem_mb * 2048u;
    g_ramd.part_type     = (highmem_mb <= 32u) ? 0x04u : 0x06u;
    g_ramd.drive_letter  = drive_letter;
    g_sym_name_buf[12]   = drive_letter;

    /* 4. Pre-format FAT16 volume metadata (< 5 ms) so R: is immediately usable */
    NTSTATUS st = ramd_format_fat16(highmem_mb);
    if (st != STATUS_SUCCESS)
        return st;

    /* 5. Register IRP dispatch handlers BEFORE exposing device / symbolic link */
    UCHAR *drv = (UCHAR *)driver_obj;
    *(PVOID *)(drv + 0x34u) = (PVOID)YlRamdUnload;
    *(PVOID *)(drv + 0x38u + IRP_MJ_CREATE * 4u)         = (PVOID)YlRamdCreateClose;
    *(PVOID *)(drv + 0x38u + IRP_MJ_CLOSE * 4u)          = (PVOID)YlRamdCreateClose;
    *(PVOID *)(drv + 0x38u + IRP_MJ_READ * 4u)           = (PVOID)YlRamdRead;
    *(PVOID *)(drv + 0x38u + IRP_MJ_WRITE * 4u)          = (PVOID)YlRamdWrite;
    *(PVOID *)(drv + 0x38u + IRP_MJ_FLUSH_BUFFERS * 4u)  = (PVOID)YlRamdCreateClose;
    *(PVOID *)(drv + 0x38u + IRP_MJ_DEVICE_CONTROL * 4u) = (PVOID)YlRamdDeviceControl;
    *(PVOID *)(drv + 0x38u + IRP_MJ_SHUTDOWN * 4u)       = (PVOID)YlRamdCreateClose;
    *(PVOID *)(drv + 0x38u + IRP_MJ_CLEANUP * 4u)        = (PVOID)YlRamdCreateClose;

    /* 6. Create \Device\YlRamDisk0 and \DosDevices\<DriveLetter>: */
    UNICODE_STRING udev, usym;
    make_ustr(&udev, g_dev_name_buf);
    make_ustr(&usym, g_sym_name_buf);

    st = IoCreateDevice(driver_obj, 0u, &udev, FILE_DEVICE_DISK, 0u, FALSE, &g_ramd.dev_obj);
    if (st != STATUS_SUCCESS)
        return st;

    *(ULONG *)((UCHAR *)g_ramd.dev_obj + 0x1cu) |= DO_DIRECT_IO;
    *(ULONG *)((UCHAR *)g_ramd.dev_obj + 0x1cu) &= ~DO_DEVICE_INITIALIZING;

    st = IoCreateSymbolicLink(&usym, &udev);
    if (st != STATUS_SUCCESS) {
        IoDeleteDevice(g_ramd.dev_obj);
        g_ramd.dev_obj = 0;
        return st;
    }
    g_ramd.sym_created = 1u;

    record_diag(0u, base_lo, highmem_mb);
    return STATUS_SUCCESS;
}

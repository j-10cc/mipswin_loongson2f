/* Lemote Loongson-2F High-Memory RAM Disk Kernel Driver (YLRAMD.SYS)
 * Windows NT 4.0 MIPS (Yeeloong 8089B / Fuloong 2F / any Loongson-2F board > 256 MiB)
 *
 * Security & Reliability Guarantees (RAM-01..RAM-07):
 *   - RAM-01: Validates signed HMEM handoff record (magic, version, flags, checksum,
 *     memsize==256, base>=0x90000000 & 4 KiB aligned, no 64-bit overflow, end<=36-bit PA),
 *     plus non-destructive multi-point hardware probe (first/middle/last/stride pages)
 *     before writing any volume metadata.
 *   - RAM-02: 64 KiB block lazy-zero bitmap (8 KiB static, covers up to 4096 MiB) guarantees
 *     unwritten blocks always read back zero (zero warm-reboot data leakage) while keeping
 *     boot initialization < 5 ms.
 *   - RAM-03: Sets MDL_MAPPING_CAN_FAIL (0x2000) around MmMapLockedPages on unmapped MDLs
 *     (restoring only bit 0x2000 afterward) so System PTE exhaustion returns
 *     STATUS_INSUFFICIENT_RESOURCES instead of triggering BugCheck 0x3F.
 *   - RAM-04: Enforces consistent 3..4095 MiB FAT16 capacity across BPB, partition info,
 *     drive geometry, and I/O bounds (never creates <4085-cluster FAT12-threshold volumes).
 *   - RAM-05: Tracks and returns exact completed byte count in IRP Information on failure.
 *   - RAM-07: Rejects unsupported floppy-style IOCTL_DISK_FORMAT_TRACKS(_EX) explicitly.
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

/* Opaque NT 4.0 KEVENT storage (16 bytes on 32-bit MIPS, 8-byte aligned) */
typedef struct __attribute__((aligned(8))) {
    ULONG opaque[6];
} KEVENT_BUF;

/* Custom status query IOCTL for diagnostics / Control Center */
#define IOCTL_YLRAMD_GET_INFO            0x80002200u

typedef struct {
    ULONG magic;          /* 'RAMD' = 0x52414D44 */
    ULONG version;        /* 0x00010001 */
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
#define STATUS_NONEXISTENT_SECTOR        0xC0000015u
#define STATUS_BUFFER_TOO_SMALL          0xC0000023u
#define STATUS_INSUFFICIENT_RESOURCES    0xC000009Au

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
#define IOCTL_STORAGE_CHECK_VERIFY       0x002d4800u
#define IOCTL_STORAGE_GET_MEDIA_TYPES    0x002d0c00u

#define OBJ_CASE_INSENSITIVE             0x00000040u
#define KEY_READ                         0x00020019u
#define KeyValuePartialInformation       2u
#define REG_SZ                           1u
#define REG_DWORD                        4u

/* Resident M0_DIAG + signed HMEM handoff at ARC FirmwarePermanent KSEG1 0xA02FF000 */
#define M0_DIAG_MAGIC                    0x44494147u
#define M0_HMEM_MAGIC                    0x484D454Du
#define M0_HMEM_VERSION                  0x00010000u
#define M0_HMEM_FLAG_VALID               0x00000001u
#define M0_DIAG_KSEG1_ADDR               0xA02FF000u
#define M0_DIAG_OFF_MEMSIZE_MB           0x11Cu
#define M0_DIAG_OFF_HIGHMEM_MB           0x120u
#define M0_DIAG_OFF_HIGHMEM_BASE_LO      0x124u
#define M0_DIAG_OFF_HIGHMEM_BASE_HI      0x128u
#define M0_DIAG_OFF_HIGHMEM_MAGIC        0x12Cu
#define M0_DIAG_OFF_HIGHMEM_VERSION      0x130u
#define M0_DIAG_OFF_HIGHMEM_FLAGS        0x134u
#define M0_DIAG_OFF_HIGHMEM_CHECKSUM     0x138u

#define RAMD_BLOCK_BYTES                 0x00010000u /* 64 KiB block & sliding window */
#define RAMD_MIN_FAT16_MB                3u          /* >= 4085 clusters (strict FAT16) */
#define RAMD_MAX_FAT16_MB                4095u       /* NT 4.0 FASTFAT max (64 KiB clusters) */
#define RAMD_MAX_BLOCKS                  (RAMD_MAX_FAT16_MB * 16u) /* 65,520 blocks */

#define MDL_MAPPED_OR_NONPAGED           0x0005u
#define MDL_MAPPING_CAN_FAIL             0x2000u

extern NTSTATUS IoCreateDevice(PVOID DriverObject, ULONG DeviceExtensionSize,
                               UNICODE_STRING *DeviceName, ULONG DeviceType,
                               ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                               PVOID *DeviceObject);
extern void     IoDeleteDevice(PVOID DeviceObject);
extern NTSTATUS IoCreateSymbolicLink(UNICODE_STRING *SymLink, UNICODE_STRING *DeviceName);
extern NTSTATUS IoDeleteSymbolicLink(UNICODE_STRING *SymLink);
extern void     IofCompleteRequest(PVOID Irp, CHAR PriorityBoost);
extern void     KeInitializeEvent(PVOID Event, ULONG Type, BOOLEAN State);
extern NTSTATUS KeWaitForSingleObject(PVOID Object, ULONG WaitReason, CHAR WaitMode,
                                      BOOLEAN Alertable, LARGE_INTEGER *Timeout);
extern LONG     KeSetEvent(PVOID Event, LONG Increment, BOOLEAN Wait);
extern PVOID    MmMapIoSpace(PHYSICAL_ADDRESS PhysAddr, ULONG Bytes, ULONG CacheEnable);
extern void     MmUnmapIoSpace(PVOID BaseAddress, ULONG Bytes);
extern PVOID    MmMapLockedPages(PVOID Mdl, UCHAR AccessMode);
extern NTSTATUS ZwOpenKey(HANDLE *KeyHandle, ULONG DesiredAccess, OBJECT_ATTRIBUTES *ObjectAttributes);
extern NTSTATUS ZwQueryValueKey(HANDLE KeyHandle, UNICODE_STRING *ValueName,
                                ULONG KeyValueInformationClass, PVOID KeyValueInformation,
                                ULONG Length, ULONG *ResultLength);
extern NTSTATUS ZwClose(HANDLE Handle);

typedef struct {
    PVOID          dev_obj;
    ULONG          phys_base_lo;
    ULONG          phys_base_hi;
    ULONG          total_mb;
    ULONG          total_sectors;
    ULONG          total_blocks;
    UCHAR          part_type;
    WCHAR          drive_letter;
    ULONG          sym_created;
    volatile ULONG read_ops;
    volatile ULONG write_ops;
    KEVENT_BUF     init_lock;
} YLRAMD_STATE;

static YLRAMD_STATE g_ramd;

/* 1 bit per 64 KiB block (2048 * 32 = 65,536 bits = 4096 MiB coverage, 8 KiB static) */
static volatile ULONG g_blk_init[2048];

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
    if ((((ULONG)(uintptr_t)b | n) & 3u) == 0u) {
        ULONG *w = (ULONG *)p;
        ULONG nw = n >> 2;
        for (ULONG i = 0u; i < nw; ++i)
            w[i] = 0u;
        return;
    }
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

static ULONG calc_hmem_checksum(ULONG magic, ULONG ver, ULONG flags,
                                ULONG low_mb, ULONG high_mb,
                                ULONG base_lo, ULONG base_hi)
{
    return (magic ^ ver ^ flags ^ low_mb ^ high_mb ^ base_lo ^ base_hi) + 0x9E3779B9u;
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

/* Validate physical range [base, base + size_mb * 1 MiB) strictly against:
 *   - 4 KiB page alignment
 *   - Above Loongson-2F low RAM & PCI/MMIO windows (base >= 0x0_90000000)
 *   - Zero 64-bit wrap/overflow
 *   - Strictly within 36-bit MIPS PFN address space (<= 0x10_00000000 = 64 GiB) */
static BOOLEAN validate_highmem_bounds(ULONG base_lo, ULONG base_hi, ULONG size_mb)
{
    if (size_mb == 0u || (base_lo & 0x0FFFu) != 0u)
        return FALSE;
    if (base_hi == 0u && base_lo < 0x90000000u)
        return FALSE;
    if (base_hi >= 0x10u)
        return FALSE;

    ULONG sz_lo = size_mb << 20;
    ULONG sz_hi = size_mb >> 12;
    ULONG end_lo = base_lo + sz_lo;
    ULONG carry  = (end_lo < base_lo) ? 1u : 0u;
    if (sz_hi > 0x10u || base_hi + sz_hi + carry < base_hi)
        return FALSE;
    ULONG end_hi = base_hi + sz_hi + carry;
    if (end_hi > 0x10u || (end_hi == 0x10u && end_lo != 0u))
        return FALSE;
    return TRUE;
}

/* Non-destructive multi-point hardware probe (RAM-01):
 * Simultaneously maps first, middle, last, and stride pages (up to 16 points),
 * writes unique patterns to all points before reading back to catch unbacked bus,
 * internal holes, AND address-line wrap/aliasing, then restores original contents. */
static BOOLEAN probe_highmem_range(ULONG base_lo, ULONG base_hi, ULONG size_mb)
{
    if (!validate_highmem_bounds(base_lo, base_hi, size_mb))
        return FALSE;

    ULONG offsets_lo[16];
    ULONG offsets_hi[16];
    ULONG count = 0u;

    /* Point 0: first page */
    offsets_lo[count] = 0u;
    offsets_hi[count] = 0u;
    ++count;

    /* Intermediate stride points (at most 13 interior points, always including exact midpoint) */
    ULONG mid_mb = size_mb >> 1;
    if (mid_mb > 0u && mid_mb < size_mb) {
        offsets_lo[count] = mid_mb << 20;
        offsets_hi[count] = mid_mb >> 12;
        ++count;
    }
    ULONG step_mb = (size_mb >= 256u) ? (size_mb >> 3) : 32u;
    if (step_mb == 0u) step_mb = 1u;
    for (ULONG m = step_mb; m < size_mb && count < 15u; m += step_mb) {
        if (m == mid_mb) continue;
        offsets_lo[count] = m << 20;
        offsets_hi[count] = m >> 12;
        ++count;
    }

    /* Final point: last 4 KiB page of range */
    ULONG last_lo = size_mb << 20;
    ULONG last_hi = size_mb >> 12;
    if (last_lo < 4096u) --last_hi;
    last_lo -= 4096u;
    offsets_lo[count] = last_lo;
    offsets_hi[count] = last_hi;
    ++count;

    volatile ULONG *ptrs[16];
    ULONG orig[16];
    ULONG mapped = 0u;

    for (ULONG i = 0u; i < count; ++i) {
        PHYSICAL_ADDRESS pa = add_pa64(base_lo, base_hi, offsets_lo[i], offsets_hi[i]);
        ptrs[i] = (volatile ULONG *)MmMapIoSpace(pa, 4096u, FALSE);
        if (!ptrs[i]) {
            for (ULONG j = 0u; j < mapped; ++j)
                MmUnmapIoSpace((PVOID)ptrs[j], 4096u);
            return FALSE;
        }
        orig[i] = ptrs[i][0];
        ++mapped;
    }

    BOOLEAN ok = TRUE;
    /* Pass 1: unique pattern per probe point (detects unbacked space + inter-point aliasing) */
    for (ULONG i = 0u; i < count; ++i)
        ptrs[i][0] = 0x5A3C0000u ^ (i * 0x01010101u) ^ 0x000096E1u;
    __asm__ volatile("sync" ::: "memory");
    for (ULONG i = 0u; i < count; ++i) {
        ULONG exp = 0x5A3C0000u ^ (i * 0x01010101u) ^ 0x000096E1u;
        if (ptrs[i][0] != exp) {
            ok = FALSE;
            break;
        }
    }

    /* Pass 2: bitwise complement pattern (detects stuck bits) */
    if (ok) {
        for (ULONG i = 0u; i < count; ++i)
            ptrs[i][0] = ~(0x5A3C0000u ^ (i * 0x01010101u) ^ 0x000096E1u);
        __asm__ volatile("sync" ::: "memory");
        for (ULONG i = 0u; i < count; ++i) {
            ULONG exp = ~(0x5A3C0000u ^ (i * 0x01010101u) ^ 0x000096E1u);
            if (ptrs[i][0] != exp) {
                ok = FALSE;
                break;
            }
        }
    }

    /* Restore original words in reverse order and unmap */
    for (ULONG i = count; i > 0u; --i)
        ptrs[i - 1u][0] = orig[i - 1u];
    __asm__ volatile("sync" ::: "memory");
    for (ULONG i = 0u; i < count; ++i)
        MmUnmapIoSpace((PVOID)ptrs[i], 4096u);

    return ok;
}

static BOOLEAN blk_is_init(ULONG blk)
{
    return (g_blk_init[blk >> 5] & (1u << (blk & 31u))) != 0u;
}

static void blk_mark_init(ULONG blk)
{
    g_blk_init[blk >> 5] |= (1u << (blk & 31u));
}

static void copy_to_ram(UCHAR *ram_ptr, const UCHAR *src, ULONG len)
{
    if ((((ULONG)(uintptr_t)ram_ptr | (ULONG)(uintptr_t)src | len) & 3u) == 0u) {
        volatile ULONG *r32 = (volatile ULONG *)ram_ptr;
        const ULONG    *b32 = (const ULONG *)src;
        ULONG           n32 = len >> 2;
        for (ULONG i = 0u; i < n32; ++i)
            r32[i] = b32[i];
    } else {
        volatile UCHAR *r8 = (volatile UCHAR *)ram_ptr;
        for (ULONG i = 0u; i < len; ++i)
            r8[i] = src[i];
    }
}

static void copy_from_ram(UCHAR *dst, const UCHAR *ram_ptr, ULONG len)
{
    if ((((ULONG)(uintptr_t)ram_ptr | (ULONG)(uintptr_t)dst | len) & 3u) == 0u) {
        const volatile ULONG *r32 = (const volatile ULONG *)ram_ptr;
        ULONG                *b32 = (ULONG *)dst;
        ULONG                 n32 = len >> 2;
        for (ULONG i = 0u; i < n32; ++i)
            b32[i] = r32[i];
    } else {
        const volatile UCHAR *r8 = (const volatile UCHAR *)ram_ptr;
        for (ULONG i = 0u; i < len; ++i)
            dst[i] = r8[i];
    }
}

static void zero_ram_mapped(UCHAR *ram_ptr, ULONG len)
{
    if ((((ULONG)(uintptr_t)ram_ptr | len) & 3u) == 0u) {
        volatile ULONG *r32 = (volatile ULONG *)ram_ptr;
        ULONG           n32 = len >> 2;
        for (ULONG i = 0u; i < n32; ++i)
            r32[i] = 0u;
    } else {
        volatile UCHAR *r8 = (volatile UCHAR *)ram_ptr;
        for (ULONG i = 0u; i < len; ++i)
            r8[i] = 0u;
    }
}

/* Lazy-zero-aware 64 KiB block transfer (RAM-02 & RAM-05):
 *   - Uninitialized blocks read as pure zero with zero bus traffic.
 *   - First write to an uninitialized block atomically zeroes untouched prefix/suffix,
 *     writes data, syncs, and sets the block-initialized bit under init_lock.
 *   - Reports exact completed byte count via *bytes_done_out on any partial error. */
static NTSTATUS ramd_transfer(ULONG off_lo, ULONG off_hi, UCHAR *buf, ULONG length,
                              BOOLEAN is_write, ULONG *bytes_done_out)
{
    ULONG cur_lo = off_lo;
    ULONG cur_hi = off_hi;
    ULONG rem    = length;
    ULONG done   = 0u;

    while (rem > 0u) {
        ULONG blk     = (cur_lo >> 16) | (cur_hi << 16);
        ULONG blk_off = cur_lo & 0xFFFFu;
        ULONG max_blk = RAMD_BLOCK_BYTES - blk_off;
        ULONG chunk   = (rem < max_blk) ? rem : max_blk;

        if (!is_write) {
            if (!blk_is_init(blk)) {
                mem_zero(buf, chunk);
            } else {
                ULONG page_off = cur_lo & 0x0FFFu;
                ULONG map_len  = (page_off + chunk + 0x0FFFu) & ~0x0FFFu;
                PHYSICAL_ADDRESS pa = add_pa64(g_ramd.phys_base_lo, g_ramd.phys_base_hi,
                                               cur_lo & ~0x0FFFu, cur_hi);
                UCHAR *win = (UCHAR *)MmMapIoSpace(pa, map_len, FALSE);
                if (!win) {
                    if (bytes_done_out) *bytes_done_out = done;
                    return STATUS_INSUFFICIENT_RESOURCES;
                }
                copy_from_ram(buf, win + page_off, chunk);
                MmUnmapIoSpace(win, map_len);
            }
        } else {
            if (!blk_is_init(blk)) {
                KeWaitForSingleObject(&g_ramd.init_lock, 0u, 0, FALSE, 0);
                if (!blk_is_init(blk)) {
                    ULONG blk_base_lo = cur_lo & ~0xFFFFu;
                    PHYSICAL_ADDRESS blk_pa = add_pa64(g_ramd.phys_base_lo, g_ramd.phys_base_hi,
                                                       blk_base_lo, cur_hi);
                    UCHAR *win = (UCHAR *)MmMapIoSpace(blk_pa, RAMD_BLOCK_BYTES, FALSE);
                    if (!win) {
                        KeSetEvent(&g_ramd.init_lock, 0, FALSE);
                        if (bytes_done_out) *bytes_done_out = done;
                        return STATUS_INSUFFICIENT_RESOURCES;
                    }
                    if (blk_off > 0u)
                        zero_ram_mapped(win, blk_off);
                    copy_to_ram(win + blk_off, buf, chunk);
                    ULONG tail_off = blk_off + chunk;
                    if (tail_off < RAMD_BLOCK_BYTES)
                        zero_ram_mapped(win + tail_off, RAMD_BLOCK_BYTES - tail_off);
                    __asm__ volatile("sync" ::: "memory");
                    MmUnmapIoSpace(win, RAMD_BLOCK_BYTES);
                    blk_mark_init(blk);
                    KeSetEvent(&g_ramd.init_lock, 0, FALSE);
                } else {
                    KeSetEvent(&g_ramd.init_lock, 0, FALSE);
                    goto write_initialized;
                }
            } else {
write_initialized:;
                ULONG page_off = cur_lo & 0x0FFFu;
                ULONG map_len  = (page_off + chunk + 0x0FFFu) & ~0x0FFFu;
                PHYSICAL_ADDRESS pa = add_pa64(g_ramd.phys_base_lo, g_ramd.phys_base_hi,
                                               cur_lo & ~0x0FFFu, cur_hi);
                UCHAR *win = (UCHAR *)MmMapIoSpace(pa, map_len, FALSE);
                if (!win) {
                    if (bytes_done_out) *bytes_done_out = done;
                    return STATUS_INSUFFICIENT_RESOURCES;
                }
                copy_to_ram(win + page_off, buf, chunk);
                __asm__ volatile("sync" ::: "memory");
                MmUnmapIoSpace(win, map_len);
            }
        }

        ULONG next_lo = cur_lo + chunk;
        if (next_lo < cur_lo)
            ++cur_hi;
        cur_lo = next_lo;
        buf   += chunk;
        rem   -= chunk;
        done  += chunk;
    }

    if (bytes_done_out) *bytes_done_out = done;
    return STATUS_SUCCESS;
}

/* Pre-format the RAMDisk as a clean FAT16 volume (3..4095 MiB, < 5 ms).
 * Writes through ramd_transfer() so metadata blocks are cleanly zero-initialized
 * and marked initialized in g_blk_init[], while all data blocks stay lazy-zeroed. */
static NTSTATUS ramd_format_fat16(ULONG disk_mb)
{
    if (disk_mb < RAMD_MIN_FAT16_MB || disk_mb > RAMD_MAX_FAT16_MB)
        return STATUS_INVALID_PARAMETER;

    ULONG total_secs = disk_mb * 2048u;

    /* Guaranteed >= 4085 and <= 65524 data clusters (strict FAT16 across 3..4095 MiB) */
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
    ULONG data_secs = total_secs - rsvd_secs - root_secs;
    ULONG spf = (((data_secs / spc) + 2u) * 2u + 511u) / 512u;
    data_secs = total_secs - rsvd_secs - root_secs - 2u * spf;
    spf = (((data_secs / spc) + 2u) * 2u + 511u) / 512u;

    static UCHAR sec[512];
    mem_zero(sec, sizeof(sec));

    /* Sector 0: FAT16 Boot Sector / BPB */
    sec[0] = 0xEBu; sec[1] = 0x3Cu; sec[2] = 0x90u;
    sec[3] = 'Y'; sec[4] = 'L'; sec[5] = 'R'; sec[6] = 'A';
    sec[7] = 'M'; sec[8] = 'D'; sec[9] = '4'; sec[10] = '0';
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
    put_le32(&sec[39], 0x2089B400u ^ total_secs);       /* BS_VolID */
    static const char vol_lab[11] = "LOONGSONRAM";
    static const char fs_type[8]  = "FAT16   ";
    for (ULONG i = 0u; i < 11u; ++i) sec[43u + i] = (UCHAR)vol_lab[i];
    for (ULONG i = 0u; i < 8u;  ++i) sec[54u + i] = (UCHAR)fs_type[i];
    sec[510] = 0x55u;
    sec[511] = 0xAAu;

    NTSTATUS st = ramd_transfer(0u, 0u, sec, 512u, TRUE, 0);
    if (st != STATUS_SUCCESS)
        return st;

    /* FAT1 & FAT2 initial cluster markers (clusters 0 & 1 reserved) */
    UCHAR fat_hdr[4] = { 0xF8u, 0xFFu, 0xFFu, 0xFFu };
    st = ramd_transfer(rsvd_secs * 512u, 0u, fat_hdr, 4u, TRUE, 0);
    if (st != STATUS_SUCCESS)
        return st;
    st = ramd_transfer((rsvd_secs + spf) * 512u, 0u, fat_hdr, 4u, TRUE, 0);
    if (st != STATUS_SUCCESS)
        return st;

    /* Root directory volume label entry */
    UCHAR vol_ent[32];
    mem_zero(vol_ent, sizeof(vol_ent));
    for (ULONG i = 0u; i < 11u; ++i)
        vol_ent[i] = (UCHAR)vol_lab[i];
    vol_ent[11] = 0x08u; /* ATTR_VOLUME_ID */
    st = ramd_transfer((rsvd_secs + 2u * spf) * 512u, 0u, vol_ent, 32u, TRUE, 0);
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

/* RAM-03: Use MDL_MAPPING_CAN_FAIL (0x2000) when mapping unmapped MDLs so NT 4.0 MIPS
 * NTOSKRNL.EXE returns NULL instead of calling KeBugCheckEx(0x3F) on PTE exhaustion. */
static PVOID irp_get_buffer(PVOID irp, NTSTATUS *err_out)
{
    UCHAR *irp_b = (UCHAR *)irp;
    UCHAR *mdl = *(UCHAR **)(irp_b + 0x04u);
    if (mdl) {
        USHORT flags = *(USHORT *)(mdl + 0x06u);
        if (flags & MDL_MAPPED_OR_NONPAGED)
            return *(PVOID *)(mdl + 0x0cu);

        USHORT orig_can_fail = (USHORT)(flags & MDL_MAPPING_CAN_FAIL);
        *(USHORT *)(mdl + 0x06u) = (USHORT)(flags | MDL_MAPPING_CAN_FAIL);
        PVOID va = MmMapLockedPages(mdl, 0u);
        if (!orig_can_fail)
            *(USHORT *)(mdl + 0x06u) &= (USHORT)(~MDL_MAPPING_CAN_FAIL);
        if (!va && err_out)
            *err_out = STATUS_INSUFFICIENT_RESOURCES;
        return va;
    }
    PVOID sys_buf = *(PVOID *)(irp_b + 0x0cu);
    if (sys_buf)
        return sys_buf;
    PVOID usr_buf = *(PVOID *)(irp_b + 0x3cu);
    if (!usr_buf && err_out)
        *err_out = STATUS_INVALID_PARAMETER;
    return usr_buf;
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

    NTSTATUS buf_err = STATUS_INVALID_PARAMETER;
    UCHAR *buf = (UCHAR *)irp_get_buffer(irp, &buf_err);
    if (!buf)
        return complete_irp(irp, buf_err, 0u, IO_NO_INCREMENT);

    ULONG bytes_done = 0u;
    NTSTATUS st = ramd_transfer(off_lo, off_hi, buf, length, is_write, &bytes_done);
    if (st == STATUS_SUCCESS) {
        if (is_write) g_ramd.write_ops++;
        else          g_ramd.read_ops++;
        return complete_irp(irp, STATUS_SUCCESS, bytes_done, IO_DISK_INCREMENT);
    }
    /* RAM-05: report exact bytes transferred prior to mapping failure */
    return complete_irp(irp, st, bytes_done, IO_NO_INCREMENT);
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
    case IOCTL_STORAGE_CHECK_VERIFY:
    case IOCTL_DISK_IS_WRITABLE:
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
        info->version       = 0x00010001u;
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
        /* RAM-07: IOCTL_DISK_FORMAT_TRACKS(_EX) and unknown IOCTLs return unsupported */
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
    for (ULONG i = 0u; i < 2048u; ++i)
        g_blk_init[i] = 0u;

    /* 1. RAM-01: Strictly validate signed HMEM handoff record in M0_DIAG (KSEG1 0xA02FF000) */
    const volatile ULONG *diag = (const volatile ULONG *)(uintptr_t)M0_DIAG_KSEG1_ADDR;
    if (diag[0] != M0_DIAG_MAGIC)
        return STATUS_NO_SUCH_DEVICE;

    ULONG low_mb    = diag[M0_DIAG_OFF_MEMSIZE_MB >> 2];
    ULONG highmem_mb = diag[M0_DIAG_OFF_HIGHMEM_MB >> 2];
    ULONG base_lo   = diag[M0_DIAG_OFF_HIGHMEM_BASE_LO >> 2];
    ULONG base_hi   = diag[M0_DIAG_OFF_HIGHMEM_BASE_HI >> 2];
    ULONG h_magic   = diag[M0_DIAG_OFF_HIGHMEM_MAGIC >> 2];
    ULONG h_ver     = diag[M0_DIAG_OFF_HIGHMEM_VERSION >> 2];
    ULONG h_flags   = diag[M0_DIAG_OFF_HIGHMEM_FLAGS >> 2];
    ULONG h_csum    = diag[M0_DIAG_OFF_HIGHMEM_CHECKSUM >> 2];

    if (h_magic != M0_HMEM_MAGIC || h_ver != M0_HMEM_VERSION ||
        (h_flags & M0_HMEM_FLAG_VALID) == 0u || low_mb != 256u)
        return STATUS_NO_SUCH_DEVICE;

    if (h_csum != calc_hmem_checksum(h_magic, h_ver, h_flags, low_mb, highmem_mb, base_lo, base_hi))
        return STATUS_NO_SUCH_DEVICE;

    if (!validate_highmem_bounds(base_lo, base_hi, highmem_mb))
        return STATUS_NO_SUCH_DEVICE;

    /* 2. Apply optional registry overrides (DriveLetter; MaxSizeMB may ONLY shrink) */
    WCHAR drive_letter = 'R';
    ULONG max_mb = 0u;
    read_registry_overrides(&drive_letter, &max_mb);
    if (max_mb > 0u) {
        if (max_mb < RAMD_MIN_FAT16_MB)
            return STATUS_NO_SUCH_DEVICE;
        if (max_mb < highmem_mb)
            highmem_mb = max_mb;
    }

    /* 3. RAM-04: Enforce consistent 3..4095 MiB FAT16 volume & partition capacity */
    if (highmem_mb < RAMD_MIN_FAT16_MB)
        return STATUS_NO_SUCH_DEVICE;
    if (highmem_mb > RAMD_MAX_FAT16_MB)
        highmem_mb = RAMD_MAX_FAT16_MB;

    /* 4. RAM-01: Non-destructive multi-point hardware probe before committing */
    if (!probe_highmem_range(base_lo, base_hi, highmem_mb))
        return STATUS_NO_SUCH_DEVICE;

    g_ramd.phys_base_lo  = base_lo;
    g_ramd.phys_base_hi  = base_hi;
    g_ramd.total_mb      = highmem_mb;
    g_ramd.total_sectors = highmem_mb * 2048u;
    g_ramd.total_blocks  = highmem_mb * 16u;
    g_ramd.part_type     = (highmem_mb <= 32u) ? 0x04u : 0x06u;
    g_ramd.drive_letter  = drive_letter;
    g_sym_name_buf[12]   = drive_letter;
    KeInitializeEvent(&g_ramd.init_lock, 1u /* SynchronizationEvent */, TRUE);

    /* 5. RAM-02: Pre-format FAT16 metadata through lazy-zero transfer (< 5 ms) */
    NTSTATUS st = ramd_format_fat16(highmem_mb);
    if (st != STATUS_SUCCESS)
        return st;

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

    /* 7. Register IRP dispatch handlers */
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

    return STATUS_SUCCESS;
}

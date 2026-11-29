/* G2 Direct C + /sbin/fsck_msdos Verification Suite for USBCTL.EXE & FAT Engine:
 * Directly compiles nt-toolchain/usbctl.c against real FAT32 & FAT16 partition images to verify
 * RR06, RR07 (user-mode lease-first BPB bind), RR09, and R07/R08/R09/R20/R21, including
 * Section 8.1 Trace #1 (FAT2 mirror failure), ambiguous directory commit, and persistent I/O faults.
 */
#include <assert.h>
#include <fcntl.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "usbctl.c"

#define TRUE  1u
#define FALSE 0u

#define PART_LBA_START 2048u

typedef struct {
    uint8_t *disk;
    uint32_t total_sectors;
    uint32_t part_sectors;
    int      present;
    int      media_present;
    int      is_fat32;
    uint32_t media_gen;
    HANDLE   raw_lock_owner;
    uint32_t raw_lock_gen;
} MOCK_SLOT;

enum {
    FAULT_NONE              = 0,
    FAULT_SINGLE_WRITE      = 1, /* Fail once on N-th RAW_WRITE BEFORE modifying disk */
    FAULT_PERSIST_WRITE     = 2, /* Fail ALL RAW_WRITEs from N-th onward */
    FAULT_AMBIGUOUS_COMMIT  = 3, /* On N-th RAW_WRITE: write to disk FIRST, then return FALSE! */
    FAULT_AMBIGUOUS_NO_READ = 4, /* Fail N-th RAW_WRITE AND fail subsequent RAW_READs! */
};

static MOCK_SLOT g_slots[3];
static char      g_cmdline[512];
static char      g_stdout_capture[8192];
static size_t    g_stdout_len;
static jmp_buf   g_exit_jmp;
static DWORD     g_exit_code;

static int       g_fault_mode = FAULT_NONE;
static int       g_fault_write_idx = -1;
static int       g_block_reads = 0;
static int       g_fail_get_slots = 0;
static int       g_fail_open_vol = 0;
static int       g_fail_flush_vol = 0;
static uint32_t  g_flush_calls = 0u;
static uint32_t  g_eject_ioctl_calls = 0u;
static uint32_t  g_mode_ioctl_calls = 0u;
static uint32_t  g_lock_before_read_ok = 0u;
static uint32_t  g_raw_read_cnt = 0u;
static uint32_t  g_raw_write_cnt = 0u;
static void    (*g_mid_write_swap_cb)(void) = NULL;
static int       g_swap_on_write_idx = -1;

#define FAKE_STDOUT_H ((HANDLE)(uintptr_t)0x57D00001u)
#define FAKE_DRV_H    ((HANDLE)(uintptr_t)0xD8089001u)
#define FAKE_VOL_H    ((HANDLE)(uintptr_t)0xF0100001u)

typedef struct { int fd; } HOST_FILE_H;

HANDLE GetStdHandle(DWORD nStdHandle) { (void)nStdHandle; return FAKE_STDOUT_H; }
DWORD  GetLastError(void) { return 5u; }
DWORD  SetErrorMode(DWORD uMode) { return uMode; }
void   Sleep(DWORD ms) { (void)ms; }
char  *GetCommandLineA(void) { return g_cmdline; }

void ExitProcess(DWORD code)
{
    g_exit_code = code;
    longjmp(g_exit_jmp, 1);
}

HANDLE CreateFileA(const char *name, DWORD access, DWORD share, PVOID sa,
                   DWORD disp, DWORD flags, HANDLE tmpl)
{
    (void)share; (void)sa; (void)flags; (void)tmpl;
    if (strcmp(name, "\\\\.\\USB8089") == 0)
        return FAKE_DRV_H;
    if (strncmp(name, "\\\\.\\", 4) == 0 && name[5] == ':' && name[6] == 0) {
        if (g_fail_open_vol)
            return INVALID_HANDLE_VALUE;
        return FAKE_VOL_H;
    }
    int oflags = 0;
    if ((access & GENERIC_READ) && (access & GENERIC_WRITE)) oflags = O_RDWR;
    else if (access & GENERIC_WRITE) oflags = O_WRONLY;
    else oflags = O_RDONLY;
    if (disp == CREATE_ALWAYS) oflags |= O_CREAT | O_TRUNC;
    int fd = open(name, oflags, 0644);
    if (fd < 0) return INVALID_HANDLE_VALUE;
    HOST_FILE_H *hf = (HOST_FILE_H *)calloc(1, sizeof(*hf));
    hf->fd = fd;
    return (HANDLE)hf;
}

BOOL FlushFileBuffers(HANDLE h)
{
    (void)h;
    g_flush_calls++;
    return g_fail_flush_vol ? FALSE : TRUE;
}

BOOL CloseHandle(HANDLE h)
{
    if (!h || h == INVALID_HANDLE_VALUE || h == FAKE_STDOUT_H || h == FAKE_VOL_H)
        return TRUE;
    if (h == FAKE_DRV_H) {
        for (int i = 0; i < 3; ++i) {
            if (g_slots[i].raw_lock_owner == FAKE_DRV_H) {
                g_slots[i].raw_lock_owner = NULL;
                g_slots[i].raw_lock_gen   = 0u;
            }
        }
        return TRUE;
    }
    HOST_FILE_H *hf = (HOST_FILE_H *)h;
    close(hf->fd);
    free(hf);
    return TRUE;
}

BOOL DeleteFileA(const char *name) { return (unlink(name) == 0) ? TRUE : FALSE; }

BOOL WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, PVOID ovl)
{
    (void)ovl;
    if (h == FAKE_STDOUT_H) {
        size_t room = sizeof(g_stdout_capture) - 1u - g_stdout_len;
        size_t cp = (len < room) ? len : room;
        if (cp > 0u) {
            memcpy(g_stdout_capture + g_stdout_len, buf, cp);
            g_stdout_len += cp;
            g_stdout_capture[g_stdout_len] = 0;
        }
        if (written) *written = len;
        return TRUE;
    }
    HOST_FILE_H *hf = (HOST_FILE_H *)h;
    ssize_t n = write(hf->fd, buf, len);
    if (n < 0) return FALSE;
    if (written) *written = (DWORD)n;
    return ((DWORD)n == len) ? TRUE : FALSE;
}

BOOL ReadFile(HANDLE h, void *buf, DWORD len, DWORD *read_out, PVOID ovl)
{
    (void)ovl;
    HOST_FILE_H *hf = (HOST_FILE_H *)h;
    ssize_t n = read(hf->fd, buf, len);
    if (n < 0) return FALSE;
    if (read_out) *read_out = (DWORD)n;
    return TRUE;
}

DWORD SetFilePointer(HANDLE h, int32_t dist, int32_t *dist_hi, DWORD method)
{
    (void)dist_hi;
    HOST_FILE_H *hf = (HOST_FILE_H *)h;
    int whence = (method == 0u) ? SEEK_SET : (method == 1u ? SEEK_CUR : SEEK_END);
    off_t r = lseek(hf->fd, dist, whence);
    return (r < 0) ? 0xffffffffu : (DWORD)r;
}

DWORD GetFileSize(HANDLE h, DWORD *high)
{
    if (high) *high = 0u;
    HOST_FILE_H *hf = (HOST_FILE_H *)h;
    struct stat st;
    if (fstat(hf->fd, &st) != 0) return 0xffffffffu;
    return (DWORD)st.st_size;
}

BOOL DeviceIoControl(HANDLE h, DWORD code, PVOID inb, DWORD inl,
                     PVOID outb, DWORD outl, DWORD *ret, PVOID ovl)
{
    (void)ovl;
    if (ret) *ret = 0u;

    if (code == IOCTL_USB8089_GET_STATUS) {
        if (outb && outl >= sizeof(USB8089_STATUS_OUT)) {
            memset(outb, 0, sizeof(USB8089_STATUS_OUT));
            if (ret) *ret = sizeof(USB8089_STATUS_OUT);
            return TRUE;
        }
        return FALSE;
    }
    if (code == IOCTL_USB8089_GET_DEVICES || code == IOCTL_USB8089_GET_HID_INFO) {
        if (outb) memset(outb, 0, outl);
        if (ret) *ret = outl;
        return TRUE;
    }
    if (code == IOCTL_USB8089_SET_MODE) {
        g_mode_ioctl_calls++;
        return TRUE;
    }
    if (code == IOCTL_USB8089_EJECT_SLOT) {
        g_eject_ioctl_calls++;
        ULONG sl = *(ULONG *)inb;
        if (sl < 3u) {
            g_slots[sl].media_present  = 0;
            g_slots[sl].media_gen      = 0u;
            g_slots[sl].raw_lock_owner = NULL;
            g_slots[sl].raw_lock_gen   = 0u;
        }
        return TRUE;
    }
    if (code == IOCTL_USB8089_GET_SLOTS) {
        if (g_fail_get_slots || !outb || outl < sizeof(USB8089_SLOT_INFO) * 3u)
            return FALSE;
        USB8089_SLOT_INFO *si = (USB8089_SLOT_INFO *)outb;
        memset(si, 0, sizeof(USB8089_SLOT_INFO) * 3u);
        for (int i = 0; i < 3; ++i) {
            si[i].slot_index = (ULONG)i;
            if (g_slots[i].present) {
                si[i].dev_present     = 1u;
                si[i].media_present   = (ULONG)g_slots[i].media_present;
                si[i].removable       = 1u;
                si[i].total_sectors   = g_slots[i].total_sectors;
                si[i].part_start_lba  = PART_LBA_START;
                si[i].part_sectors    = g_slots[i].part_sectors;
                si[i].part_type       = g_slots[i].is_fat32 ? 0x0Cu : 0x06u;
                si[i].is_fat32        = (ULONG)g_slots[i].is_fat32;
                si[i].media_gen       = g_slots[i].media_gen;
            }
        }
        if (ret) *ret = sizeof(USB8089_SLOT_INFO) * 3u;
        return TRUE;
    }
    if (code == IOCTL_USB8089_RAW_LOCK) {
        if (!inb || inl < 4u) return FALSE;
        ULONG sl = *(ULONG *)inb;
        if (sl >= 3u || !g_slots[sl].present || !g_slots[sl].media_present) return FALSE;
        if (!g_slots[sl].is_fat32 || g_slots[sl].media_gen == 0u) return FALSE;
        if (g_slots[sl].raw_lock_owner && g_slots[sl].raw_lock_owner != h) return FALSE;
        if (g_raw_read_cnt == 0u)
            g_lock_before_read_ok = 1u;
        g_slots[sl].raw_lock_owner = h;
        g_slots[sl].raw_lock_gen   = g_slots[sl].media_gen;
        if (outb && outl >= 4u) {
            *(ULONG *)outb = g_slots[sl].media_gen;
            if (ret) *ret = 4u;
        }
        return TRUE;
    }
    if (code == IOCTL_USB8089_RAW_UNLOCK) {
        if (!inb || inl < 4u) return FALSE;
        ULONG sl = *(ULONG *)inb;
        if (sl < 3u && g_slots[sl].raw_lock_owner == h) {
            g_slots[sl].raw_lock_owner = NULL;
            g_slots[sl].raw_lock_gen   = 0u;
        }
        return TRUE;
    }
    if (code == IOCTL_USB8089_RAW_READ) {
        if (g_block_reads || !inb || inl < sizeof(USB8089_RAW_IO_HDR))
            return FALSE;
        USB8089_RAW_IO_HDR *hdr = (USB8089_RAW_IO_HDR *)inb;
        if (hdr->slot_index >= 3u) return FALSE;
        MOCK_SLOT *ms = &g_slots[hdr->slot_index];
        if (!ms->present || !ms->media_present || !ms->disk) return FALSE;
        if (hdr->media_gen != 0u && hdr->media_gen != ms->media_gen) return FALSE;
        g_raw_read_cnt++;
        uint32_t lba = (hdr->use_raw_disk ? 0u : PART_LBA_START) + hdr->start_lba;
        uint32_t bytes = hdr->sector_count * 512u;
        if (!outb || outl < bytes || lba + hdr->sector_count > ms->total_sectors) return FALSE;
        memcpy(outb, ms->disk + (size_t)lba * 512u, bytes);
        if (ret) *ret = bytes;
        return TRUE;
    }
    if (code == IOCTL_USB8089_RAW_WRITE) {
        if (!inb || inl < sizeof(USB8089_RAW_IO_HDR)) return FALSE;
        USB8089_RAW_IO_HDR *hdr = (USB8089_RAW_IO_HDR *)inb;
        if (hdr->slot_index >= 3u) return FALSE;
        MOCK_SLOT *ms = &g_slots[hdr->slot_index];
        if (g_mid_write_swap_cb && (int)g_raw_write_cnt == g_swap_on_write_idx) {
            void (*cb)(void) = g_mid_write_swap_cb;
            g_mid_write_swap_cb = NULL;
            cb();
        }
        if (!ms->present || !ms->media_present || !ms->disk || !ms->is_fat32)
            return FALSE;
        if (ms->raw_lock_owner != h || ms->raw_lock_gen != ms->media_gen ||
            hdr->media_gen == 0u || hdr->media_gen != ms->media_gen)
            return FALSE;

        int cur_w = (int)(g_raw_write_cnt++);
        uint32_t lba = (hdr->use_raw_disk ? 0u : PART_LBA_START) + hdr->start_lba;
        uint32_t bytes = hdr->sector_count * 512u;
        if (inl < sizeof(USB8089_RAW_IO_HDR) + bytes || lba + hdr->sector_count > ms->total_sectors)
            return FALSE;

        if (g_fault_mode == FAULT_SINGLE_WRITE && cur_w == g_fault_write_idx) {
            g_fault_mode = FAULT_NONE;
            return FALSE;
        }
        if (g_fault_mode == FAULT_PERSIST_WRITE && cur_w >= g_fault_write_idx) {
            return FALSE;
        }
        if (g_fault_mode == FAULT_AMBIGUOUS_COMMIT && cur_w == g_fault_write_idx) {
            /* Land the sector on disk FIRST, then return FALSE to test RR06 ambiguous commit! */
            memcpy(ms->disk + (size_t)lba * 512u, (const uint8_t *)inb + sizeof(USB8089_RAW_IO_HDR), bytes);
            g_fault_mode = FAULT_NONE;
            return FALSE;
        }
        if (g_fault_mode == FAULT_AMBIGUOUS_NO_READ && cur_w == g_fault_write_idx) {
            g_fault_mode = FAULT_NONE;
            g_block_reads = 1;
            return FALSE;
        }

        memcpy(ms->disk + (size_t)lba * 512u, (const uint8_t *)inb + sizeof(USB8089_RAW_IO_HDR), bytes);
        if (ret) *ret = bytes;
        return TRUE;
    }
    return FALSE;
}

static DWORD run_usbctl(const char *cmd)
{
    snprintf(g_cmdline, sizeof(g_cmdline), "%s", cmd);
    g_stdout_len = 0u;
    g_stdout_capture[0] = 0;
    g_exit_code = 0u;
    g_raw_read_cnt = 0u;
    g_raw_write_cnt = 0u;
    g_lock_before_read_ok = 0u;
    if (setjmp(g_exit_jmp) == 0)
        mainCRTStartup();
    for (int i = 0; i < 3; ++i) {
        if (g_slots[i].raw_lock_owner == FAKE_DRV_H) {
            g_slots[i].raw_lock_owner = NULL;
            g_slots[i].raw_lock_gen   = 0u;
        }
    }
    g_active_media_gen = 0u;
    return g_exit_code;
}

static void assert_fsck_clean_and_mirrors_equal(const MOCK_SLOT *ms, const char *tmp_part_path)
{
    const uint8_t *p = ms->disk + (size_t)PART_LBA_START * 512u;
    uint16_t rsvd = (uint16_t)p[14] | ((uint16_t)p[15] << 8);
    uint32_t spf32 = (uint32_t)p[36] | ((uint32_t)p[37] << 8) | ((uint32_t)p[38] << 16) | ((uint32_t)p[39] << 24);
    const uint8_t *fat1 = p + (size_t)rsvd * 512u;
    const uint8_t *fat2 = fat1 + (size_t)spf32 * 512u;
    assert(memcmp(fat1, fat2, (size_t)spf32 * 512u) == 0);

    FILE *f = fopen(tmp_part_path, "wb");
    assert(f != NULL);
    size_t sz = (size_t)ms->part_sectors * 512u;
    assert(fwrite(p, 1, sz, f) == sz);
    fclose(f);

    char syscmd[512];
    snprintf(syscmd, sizeof(syscmd), "/sbin/fsck_msdos -n '%s' >/dev/null 2>&1", tmp_part_path);
    int rc = system(syscmd);
    assert(rc == 0);
}

static void load_part_into_slot(int sl, const char *part_path, int is_fat32, uint32_t gen)
{
    FILE *f = fopen(part_path, "rb");
    assert(f != NULL);
    fseek(f, 0, SEEK_END);
    size_t sz = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    free(g_slots[sl].disk);
    g_slots[sl].part_sectors  = (uint32_t)(sz / 512u);
    g_slots[sl].total_sectors = PART_LBA_START + g_slots[sl].part_sectors;
    g_slots[sl].disk          = (uint8_t *)calloc(g_slots[sl].total_sectors, 512u);
    g_slots[sl].present       = 1;
    g_slots[sl].media_present = 1;
    g_slots[sl].is_fat32      = is_fat32;
    g_slots[sl].media_gen     = gen;
    g_slots[sl].raw_lock_owner= NULL;
    g_slots[sl].raw_lock_gen  = 0u;
    assert(fread(g_slots[sl].disk + (size_t)PART_LBA_START * 512u, 1, sz, f) == sz);
    fclose(f);
    g_slots[sl].disk[0x1BE + 4] = is_fat32 ? 0x0Cu : 0x06u;
    *(uint32_t *)(g_slots[sl].disk + 0x1BE + 8)  = PART_LBA_START;
    *(uint32_t *)(g_slots[sl].disk + 0x1BE + 12) = g_slots[sl].part_sectors;
    g_slots[sl].disk[510] = 0x55u; g_slots[sl].disk[511] = 0xAAu;
}

static uint8_t *g_card_b_disk = NULL;
static uint32_t g_card_b_part_secs = 0u;
static void swap_slot0_to_card_b_cb(void)
{
    /* Simulate user swapping SD card in slot 0 mid-push -> new media_gen & revoked lease! */
    g_slots[0].disk           = g_card_b_disk;
    g_slots[0].part_sectors   = g_card_b_part_secs;
    g_slots[0].total_sectors  = PART_LBA_START + g_card_b_part_secs;
    g_slots[0].media_gen      = 99u;
    g_slots[0].raw_lock_owner = NULL;
    g_slots[0].raw_lock_gen   = 0u;
}

static void write_local_file(const char *path, const void *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    assert(f != NULL);
    if (len > 0) assert(fwrite(data, 1, len, f) == len);
    fclose(f);
}

int main(int argc, char **argv)
{
    assert(argc >= 5);
    const char *fat32_a_path = argv[1];
    const char *fat32_b_path = argv[2];
    const char *fat16_path   = argv[3];
    const char *work_dir     = argv[4];

    load_part_into_slot(0, fat32_a_path, 1, 1u);
    load_part_into_slot(1, fat16_path,   0, 2u);
    g_slots[2].present = 1; g_slots[2].media_present = 0; /* Empty V: slot */

    char p_orig[256], p_new[256], p_out[256], p_fsck[256], cmd[512];
    snprintf(p_orig, sizeof(p_orig), "%s/orig.bin", work_dir);
    snprintf(p_new,  sizeof(p_new),  "%s/new.bin",  work_dir);
    snprintf(p_out,  sizeof(p_out),  "%s/out.bin",  work_dir);
    snprintf(p_fsck, sizeof(p_fsck), "%s/fsck_chk.img", work_dir);

    uint8_t pat_orig[1024], pat_new[1536], rd_buf[4096]; /* 2 clusters vs 3 clusters (512B/clus) */
    for (size_t i = 0; i < sizeof(pat_orig); ++i) pat_orig[i] = (uint8_t)(0x30u + (i & 31u));
    for (size_t i = 0; i < sizeof(pat_new); ++i)  pat_new[i]  = (uint8_t)(0xA0u ^ (i & 63u));
    write_local_file(p_orig, pat_orig, sizeof(pat_orig));
    write_local_file(p_new,  pat_new,  sizeof(pat_new));

    /* =========================================================================
     * 1. Section 8.1 Trace #1 (RR06): Direct FAT2 mirror write failure in fat_alloc_clus
     * ========================================================================= */
    g_drv = FAKE_DRV_H;
    DWORD lgen = 0u, lret = 0u, sl0 = 0u;
    assert(DeviceIoControl(g_drv, IOCTL_USB8089_RAW_LOCK, &sl0, 4u, &lgen, 4u, &lret, 0));
    FAT_VOL vol;
    assert(fat_mount_with_gen(0u, lgen, &vol));
    /* Prime FAT cache on first sector, then fail 2nd RAW_WRITE (which is FAT2 mirror write!) */
    DWORD tmp_nxt = 0u;
    assert(fat_next_clus(&vol, 2u, &tmp_nxt));
    assert(g_fat_cached_lba != 0xffffffffu);

    g_raw_write_cnt   = 0u;
    g_fault_mode      = FAULT_SINGLE_WRITE;
    g_fault_write_idx = 1; /* Write 0 = FAT1[3]=EOC succeeds; Write 1 = FAT2[3]=EOC FAILS! */
    BOOL unrec = 0u;
    DWORD c_alloc = fat_alloc_clus(&vol, 0u, &unrec);
    assert(c_alloc == 0u && unrec == 0u);
    assert(g_fat_cached_lba == 0xffffffffu); /* Cache MUST be invalidated! */
    unlock_raw_slot(0u);
    assert_fsck_clean_and_mirrors_equal(&g_slots[0], p_fsck); /* FAT1[3]==0 && FAT2[3]==0 && fsck clean! */

    /* =========================================================================
     * 2. RR06 + RR07: Full recoverable fault matrix across every write index of overwrite!
     * ========================================================================= */
    snprintf(cmd, sizeof(cmd), "usbctl push %s s ORIG.BIN", p_orig);
    assert(run_usbctl(cmd) == 0u);
    assert(g_lock_before_read_ok == 1u); /* RR07: RAW_LOCK acquired BEFORE reading BPB! */
    assert_fsck_clean_and_mirrors_equal(&g_slots[0], p_fsck);

    /* Measure total RAW_WRITEs needed to overwrite 2-cluster ORIG.BIN with 3-cluster pat_new:
     * 3 clusters * (2 FAT alloc + [link: 2*2] + 1 data) + 1 dir commit + 2*2 old chain free = 18 writes.
     * Inject a single-shot write failure at EVERY pre-commit write index w = 0 .. 13 (FAT1, FAT2,
     * cluster link FAT1/FAT2, data cluster, and directory sector commit)! */
    for (int w = 0; w <= 13; ++w) {
        g_fault_mode      = FAULT_SINGLE_WRITE;
        g_fault_write_idx = w;
        snprintf(cmd, sizeof(cmd), "usbctl push %s s ORIG.BIN", p_new);
        DWORD rc = run_usbctl(cmd);
        assert(rc != 0u && rc != 9u); /* Cleanly rolled back! */
        assert(strstr(g_stdout_capture, "rolled back cleanly") != NULL);

        /* Verify ORIG.BIN is 100% intact AND FAT1==FAT2 AND /sbin/fsck_msdos -n passes! */
        unlink(p_out);
        snprintf(cmd, sizeof(cmd), "usbctl pull s ORIG.BIN %s", p_out);
        assert(run_usbctl(cmd) == 0u);
        FILE *chk = fopen(p_out, "rb");
        assert(chk && fread(rd_buf, 1, sizeof(pat_orig), chk) == sizeof(pat_orig));
        fclose(chk);
        assert(memcmp(rd_buf, pat_orig, sizeof(pat_orig)) == 0);
        assert_fsck_clean_and_mirrors_equal(&g_slots[0], p_fsck);
    }

    /* =========================================================================
     * 3. RR06 Criterion 4: Ambiguous Directory Commit (landed on disk, returned FALSE!)
     * ========================================================================= */
    g_fault_mode      = FAULT_AMBIGUOUS_COMMIT;
    g_fault_write_idx = 13; /* Exact directory sector commit write! */
    snprintf(cmd, sizeof(cmd), "usbctl push %s s ORIG.BIN", p_new);
    DWORD amb_rc = run_usbctl(cmd);
    assert(amb_rc == 9u);
    assert(strstr(g_stdout_capture, "retained new file") != NULL);
    /* Must NOT have freed new_first_clus -> fsck_msdos clean & new 1536B file intact! */
    assert_fsck_clean_and_mirrors_equal(&g_slots[0], p_fsck);
    unlink(p_out);
    snprintf(cmd, sizeof(cmd), "usbctl pull s ORIG.BIN %s", p_out);
    assert(run_usbctl(cmd) == 0u);
    FILE *chk = fopen(p_out, "rb");
    assert(chk && fread(rd_buf, 1, sizeof(pat_new), chk) == sizeof(pat_new));
    fclose(chk);
    assert(memcmp(rd_buf, pat_new, sizeof(pat_new)) == 0);

    /* =========================================================================
     * 4. RR06 Criterion 3: Unrecoverable Persistent I/O Failures (never claim clean rollback!)
     * ========================================================================= */
    size_t disk_bytes = (size_t)g_slots[0].total_sectors * 512u;
    uint8_t *clean_snap = (uint8_t *)malloc(disk_bytes);
    memcpy(clean_snap, g_slots[0].disk, disk_bytes);

    /* 4a. Persistent write failure during old-chain release (write index 10 = after dir commit of 2-clus file) */
    g_fault_mode      = FAULT_PERSIST_WRITE;
    g_fault_write_idx = 10;
    snprintf(cmd, sizeof(cmd), "usbctl push %s s ORIG.BIN", p_orig);
    assert(run_usbctl(cmd) == 9u);
    assert(strstr(g_stdout_capture, "freeing old cluster chain failed") != NULL);
    assert(strstr(g_stdout_capture, "rolled back cleanly") == NULL);

    /* 4b. Persistent write failure during rollback after data write failure */
    memcpy(g_slots[0].disk, clean_snap, disk_bytes);
    g_fault_mode      = FAULT_PERSIST_WRITE;
    g_fault_write_idx = 2; /* Cluster 0 data write fails AND rollback FAT writes fail! */
    snprintf(cmd, sizeof(cmd), "usbctl push %s s NEWFAIL.BIN", p_orig);
    assert(run_usbctl(cmd) == 9u);
    assert(strstr(g_stdout_capture, "UNRECOVERED rollback error") != NULL);
    assert(strstr(g_stdout_capture, "rolled back cleanly") == NULL);

    /* 4c. Directory commit write fails AND re-read fails -> retains chain, reports unverified! */
    memcpy(g_slots[0].disk, clean_snap, disk_bytes);
    g_fault_mode      = FAULT_AMBIGUOUS_NO_READ;
    g_fault_write_idx = 8; /* Exact directory commit write (9th write, 0-based index 8) of 2-cluster NEWAMB.BIN */
    snprintf(cmd, sizeof(cmd), "usbctl push %s s NEWAMB.BIN", p_orig);
    assert(run_usbctl(cmd) == 9u);
    g_block_reads     = 0;
    assert(strstr(g_stdout_capture, "Unverified directory commit") != NULL);

    /* Restore clean snapshot */
    memcpy(g_slots[0].disk, clean_snap, disk_bytes);
    g_fault_mode = FAULT_NONE;
    free(clean_snap);

    /* =========================================================================
     * 5. RR07 User-Mode Mid-Push Card Swap: Card B (different SPC=4) stays 100% untouched!
     * ========================================================================= */
    FILE *fb = fopen(fat32_b_path, "rb");
    assert(fb != NULL);
    fseek(fb, 0, SEEK_END);
    size_t szb = (size_t)ftell(fb);
    fseek(fb, 0, SEEK_SET);
    g_card_b_part_secs = (uint32_t)(szb / 512u);
    g_card_b_disk = (uint8_t *)calloc(PART_LBA_START + g_card_b_part_secs, 512u);
    assert(fread(g_card_b_disk + (size_t)PART_LBA_START * 512u, 1, szb, fb) == szb);
    fclose(fb);
    uint8_t *card_b_orig = (uint8_t *)malloc((size_t)(PART_LBA_START + g_card_b_part_secs) * 512u);
    memcpy(card_b_orig, g_card_b_disk, (size_t)(PART_LBA_START + g_card_b_part_secs) * 512u);

    uint8_t *saved_card_a = g_slots[0].disk;
    g_mid_write_swap_cb = swap_slot0_to_card_b_cb;
    g_swap_on_write_idx = 2; /* Swap SD card right before data write! */
    snprintf(cmd, sizeof(cmd), "usbctl push %s s SWAP.BIN", p_orig);
    assert(run_usbctl(cmd) != 0u);
    /* Card B MUST be byte-for-byte identical to before the swap! */
    assert(memcmp(g_card_b_disk, card_b_orig, (size_t)(PART_LBA_START + g_card_b_part_secs) * 512u) == 0);
    free(card_b_orig);
    free(saved_card_a);

    /* Now with Card B properly settled at gen=99, a fresh push acquires gen=99 & uses SPC=4 cleanly! */
    snprintf(cmd, sizeof(cmd), "usbctl push %s s OKCARDB.BIN", p_orig);
    assert(run_usbctl(cmd) == 0u);
    assert_fsck_clean_and_mirrors_equal(&g_slots[0], p_fsck);

    /* R07 / R20 / R21 Round-1 regression guards on Card B */
    snprintf(cmd, sizeof(cmd), "usbctl push %s u FAT16.BIN", p_orig);
    assert(run_usbctl(cmd) != 0u); /* R09: FAT16 raw write blocked */
    snprintf(cmd, sizeof(cmd), "usbctl push %s s OKCARDB.BIN/", p_orig);
    assert(run_usbctl(cmd) != 0u); /* R07: Trailing slash blocked */
    snprintf(cmd, sizeof(cmd), "usbctl push %s s VeryLongName2026.txt", p_orig);
    assert(run_usbctl(cmd) != 0u); /* R20: Non-8.3 push blocked */
    snprintf(cmd, sizeof(cmd), "usbctl push %s s BAD*CH.TXT", p_orig);
    assert(run_usbctl(cmd) != 0u); /* R20: Illegal char blocked */
    assert_fsck_clean_and_mirrors_equal(&g_slots[0], p_fsck);

    /* =========================================================================
     * 6. RR09: Volume Flush Gating on eject, mode, and sync
     * ========================================================================= */
    g_eject_ioctl_calls = 0u;
    g_mode_ioctl_calls  = 0u;
    g_flush_calls       = 0u;

    /* 6a. Query failure -> aborts eject & mode BEFORE calling IOCTL! */
    g_fail_get_slots = 1;
    assert(run_usbctl("usbctl eject u") != 0u && g_eject_ioctl_calls == 0u);
    assert(run_usbctl("usbctl mode ohci") != 0u && g_mode_ioctl_calls == 0u);
    assert(run_usbctl("usbctl sync u") != 0u);
    g_fail_get_slots = 0;

    /* 6b. Open volume failure on mounted FAT16 U: -> aborts eject & mode! */
    g_fail_open_vol = 1;
    assert(run_usbctl("usbctl eject u") != 0u && g_eject_ioctl_calls == 0u);
    assert(run_usbctl("usbctl mode ohci") != 0u && g_mode_ioctl_calls == 0u);
    assert(run_usbctl("usbctl sync u") != 0u);
    g_fail_open_vol = 0;

    /* 6c. FlushFileBuffers failure on mounted FAT16 U: -> aborts eject & mode! */
    g_fail_flush_vol = 1;
    assert(run_usbctl("usbctl eject u") != 0u && g_eject_ioctl_calls == 0u);
    assert(run_usbctl("usbctl mode ohci") != 0u && g_mode_ioctl_calls == 0u);
    assert(run_usbctl("usbctl sync u") != 0u);
    g_fail_flush_vol = 0;

    /* 6d. Unmounted FAT32 S: & empty V: skip Win32 volume open cleanly (even if g_fail_open_vol=1!) */
    g_fail_open_vol = 1;
    assert(run_usbctl("usbctl sync s") == 0u && g_flush_calls == 3u); /* No extra FlushFileBuffers call */
    assert(run_usbctl("usbctl eject v") == 0u && g_eject_ioctl_calls == 1u);
    g_fail_open_vol = 0;

    /* 6e. Healthy mounted FAT16 U: -> flushes volume FIRST, then calls EJECT / SET_MODE! */
    uint32_t prev_flushes = g_flush_calls;
    assert(run_usbctl("usbctl mode ohci") == 0u);
    assert(g_flush_calls == prev_flushes + 1u && g_mode_ioctl_calls == 1u);
    assert(run_usbctl("usbctl eject u") == 0u);
    assert(g_flush_calls == prev_flushes + 2u && g_eject_ioctl_calls == 2u);

    free(g_slots[0].disk);
    free(g_slots[1].disk);
    printf("[PASS] RR06/RR07/RR09 + fsck_msdos: FAT mirror rollback, ambiguous dirent commit, unrecovered fault reporting, lease-first BPB bind & flush gating verified.\n");
    return 0;
}

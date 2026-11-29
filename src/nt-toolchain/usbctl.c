/* USBCTL.EXE — Yeeloong 8089B USB 1.1/2.0 Diagnostic, Hotplug & FAT32 Transfer Utility
 * Usage:
 *   usbctl                       - Show HCs, USB devices, HID channels & S:/U:/V: storage slots
 *   usbctl diag [show|clear]     - Inspect resident NT8089B.ELF watchdog & toggle SM712 banner
 *   usbctl mode <auto|ohci>      - Switch between EHCI+OHCI (480M) and pure OHCI (12M) mode
 *   usbctl rescan                - Force immediate USB bus & SD card slot rescan
 *   usbctl eject <s|u|v>         - Safely unmount / eject storage slot S:, U:, or V:
 *   usbctl ls <s|u|v> [/dir]     - List directory on FAT32 (or FAT16) USB disk / SD card
 *   usbctl pull <s|u|v> <r> <l>  - Copy file <r> from FAT32 USB/SD to local path <l>
 *   usbctl push <l> <s|u|v> <r>  - Copy local file <l> onto FAT32 USB/SD root/dir as <r>
 */
#include <stdint.h>

typedef uint8_t  BYTE, UCHAR;
typedef uint16_t WORD, USHORT;
typedef uint32_t DWORD, ULONG, BOOL;
typedef void    *HANDLE, *PVOID;

#define INVALID_HANDLE_VALUE  ((HANDLE)(uintptr_t)0xffffffffu)
#define STD_OUTPUT_HANDLE     ((DWORD)0xfffffff5u)
#define GENERIC_READ          0x80000000u
#define GENERIC_WRITE         0x40000000u
#define FILE_SHARE_READ       1u
#define FILE_SHARE_WRITE      2u
#define CREATE_ALWAYS         2u
#define OPEN_EXISTING         3u
#define FILE_ATTRIBUTE_NORMAL 0x80u

#define IOCTL_USB8089_GET_STATUS   0x80002400u
#define IOCTL_USB8089_GET_DEVICES  0x80002404u
#define IOCTL_USB8089_SET_MODE     0x80002408u
#define IOCTL_USB8089_RESCAN       0x8000240Cu
#define IOCTL_USB8089_EJECT_SLOT   0x80002410u
#define IOCTL_USB8089_RAW_READ     0x80002414u
#define IOCTL_USB8089_RAW_WRITE    0x80002418u
#define IOCTL_USB8089_GET_SLOTS    0x8000241Cu
#define IOCTL_USB8089_GET_HID_INFO 0x80002420u
#define IOCTL_USB8089_DIAG_CTRL    0x80002424u
#define IOCTL_USB8089_RAW_LOCK     0x80002428u
#define IOCTL_USB8089_RAW_UNLOCK   0x8000242Cu

#define USB8089_MAX_HCS      6u
#define USB8089_MAX_DEVS     16u
#define USB8089_MAX_SLOTS    3u
#define USB8089_MAX_HID_INFO 8u

typedef struct {
    ULONG type, pci_slot, vendor_dev, bar0, irq_level, irq_count, num_ports, operational;
    ULONG port_status[6];
} USB8089_HC_INFO;

typedef struct {
    ULONG version, force_ohci, hc_count, dev_count, poll_ticks;
    ULONG hid_kbd_events, hid_mou_events, msc_read_sectors, msc_write_sectors;
    ULONG kbd_connected, mou_connected, reap_ticks;
    USB8089_HC_INFO hcs[USB8089_MAX_HCS];
} USB8089_STATUS_OUT;

typedef struct {
    ULONG active, hc_index, hc_type, port, parent_addr, usb_addr, speed;
    ULONG vid_pid, class_info, driver_role, slot_assigned;
    char  product[36];
} USB8089_DEV_INFO;

typedef struct {
    ULONG slot_index, dev_present, media_present, write_protected, removable;
    ULONG total_sectors, part_start_lba, part_sectors, part_type, vid_pid;
    ULONG is_fat32, media_gen;
    char  vendor_prod[28];
} USB8089_SLOT_INFO;

typedef struct {
    ULONG  in_use;
    ULONG  usb_addr;
    UCHAR  ifc_num;
    UCHAR  ep_in;
    UCHAR  is_mouse;
    UCHAR  report_id;
    UCHAR  boot_fallback;
    UCHAR  btn_bit_off;
    UCHAR  btn_bit_cnt;
    UCHAR  x_bit_sz;
    USHORT x_bit_off;
    USHORT y_bit_off;
    UCHAR  y_bit_sz;
    UCHAR  wheel_bit_sz;
    USHORT wheel_bit_off;
    USHORT rdesc_len;
    ULONG  pkt_count;
    ULONG  last_len;
    UCHAR  last_pkt[8];
} USB8089_HID_DIAG;

typedef struct {
    ULONG magic, version, nt_base, hal_base, usb_base, usb_size, sm712_vram_kseg1;
    ULONG ip7_ticks, ip6_irqs, ip2_irqs, last_irq_vec, storm_events, storm_last_bit;
    ULONG high_irql_streak, max_irql_streak;
    ULONG last_epc, last_ra, last_sp, last_sr, last_irql;
    ULONG hal_breadcrumb, usb_stage, usb_detail, usb_last_err;
    ULONG freeze_latched, freeze_epc, freeze_ra, freeze_sp, freeze_sr, freeze_cause, freeze_badvaddr, freeze_irql;
    ULONG bugcheck_code, bugcheck_p1, bugcheck_p2, bugcheck_p3;
    ULONG manual_trigger;
    ULONG cs5536_valid[2];
    UCHAR cs5536_cfg[2][64];
    ULONG ec_lock_kseg0;
} USB_M0_DIAG_SHARED;

typedef struct {
    ULONG slot_index, use_raw_disk, start_lba, sector_count, media_gen;
} USB8089_RAW_IO_HDR;

extern HANDLE GetStdHandle(DWORD nStdHandle);
extern BOOL   WriteFile(HANDLE h, const void *buf, DWORD len, DWORD *written, PVOID ovl);
extern BOOL   ReadFile(HANDLE h, void *buf, DWORD len, DWORD *read_out, PVOID ovl);
extern DWORD  SetFilePointer(HANDLE h, int32_t dist, int32_t *dist_hi, DWORD method);
extern DWORD  GetFileSize(HANDLE h, DWORD *high);
extern DWORD  GetLastError(void);
extern HANDLE CreateFileA(const char *name, DWORD access, DWORD share, PVOID sa,
                          DWORD disp, DWORD flags, HANDLE tmpl);
extern BOOL   DeleteFileA(const char *name);
extern BOOL   FlushFileBuffers(HANDLE h);
extern DWORD  SetErrorMode(DWORD uMode);
extern BOOL   DeviceIoControl(HANDLE h, DWORD code, PVOID inb, DWORD inl,
                              PVOID outb, DWORD outl, DWORD *ret, PVOID ovl);
extern BOOL   CloseHandle(HANDLE h);
extern char  *GetCommandLineA(void);
extern void   Sleep(DWORD ms);
extern void   ExitProcess(DWORD code);

static HANDLE g_out;
static HANDLE g_drv;

static void mem_zero(void *p, DWORD n) { BYTE *b = (BYTE *)p; while (n--) *b++ = 0u; }
static void mem_copy(void *d, const void *s, DWORD n)
{
    BYTE *db = (BYTE *)d; const BYTE *sb = (const BYTE *)s;
    while (n--) *db++ = *sb++;
}

static void puts_s(const char *s)
{
    DWORD n = 0u, w = 0u;
    while (s[n]) n++;
    if (n) WriteFile(g_out, s, n, &w, 0);
}

static void put_hex(DWORD v, DWORD digits)
{
    static const char hx[] = "0123456789ABCDEF";
    char buf[12];
    for (DWORD i = 0u; i < digits; ++i)
        buf[i] = hx[(v >> ((digits - 1u - i) * 4u)) & 15u];
    buf[digits] = 0;
    puts_s(buf);
}

static void put_dec(DWORD v)
{
    char buf[16];
    DWORD i = 0u;
    if (v == 0u) { puts_s("0"); return; }
    while (v) { buf[i++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (i--) { DWORD w = 0u; WriteFile(g_out, &buf[i], 1u, &w, 0); }
}

static char to_up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }

static int str_eq(const char *a, const char *b)
{
    while (*a && *b) {
        if (to_up(*a) != to_up(*b)) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

static DWORD parse_slot(const char *s)
{
    char c = to_up(s[0]);
    if (c == 'S' || c == '0') return 0u;
    if (c == 'U' || c == '1') return 1u;
    if (c == 'V' || c == '2') return 2u;
    return 0xffu;
}

static DWORD split_args(char *cmd, char *argv[], DWORD max_args)
{
    DWORD argc = 0u;
    char *p = cmd;
    while (*p && argc < max_args) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (*p == '"') {
            p++; argv[argc++] = p;
            while (*p && *p != '"') p++;
        } else {
            argv[argc++] = p;
            while (*p && *p != ' ' && *p != '\t') p++;
        }
        if (*p) *p++ = 0;
    }
    return argc;
}

/* ============================================================================
 * Built-in FAT32 / FAT16 Direct Sector Engine (supports 8.3 & VFAT LFN)
 * ============================================================================ */
typedef struct {
    DWORD slot;
    DWORD media_gen;
    DWORD is_fat32;
    DWORD sec_per_clus;
    DWORD rsvd_secs;
    DWORD num_fats;
    DWORD fat_secs;
    DWORD root_ent_cnt;
    DWORD root_dir_secs;
    DWORD first_data_sec;
    DWORD root_clus;
    DWORD total_clus;
} FAT_VOL;

static BYTE  g_io_buf[sizeof(USB8089_RAW_IO_HDR) + 32768u];
static BYTE  g_clus_buf[32768u];
static BYTE  g_fat_sec_buf[512u];
static DWORD g_fat_cached_lba   = 0xffffffffu;
static DWORD g_active_media_gen = 0u;

static BOOL raw_read_secs(DWORD slot, DWORD lba, DWORD count, void *out)
{
    USB8089_RAW_IO_HDR hdr = { slot, 0u, lba, count, g_active_media_gen };
    DWORD ret = 0u;
    return DeviceIoControl(g_drv, IOCTL_USB8089_RAW_READ, &hdr, sizeof(hdr),
                           out, count * 512u, &ret, 0) && ret == count * 512u;
}

static BOOL raw_write_secs(DWORD slot, DWORD lba, DWORD count, const void *in_data)
{
    /* RR06: Unconditionally invalidate cached FAT sector on any write attempt (even if it fails) */
    g_fat_cached_lba = 0xffffffffu;
    if (g_active_media_gen == 0u)
        return 0u;
    USB8089_RAW_IO_HDR *hdr = (USB8089_RAW_IO_HDR *)g_io_buf;
    hdr->slot_index   = slot;
    hdr->use_raw_disk = 0u;
    hdr->start_lba    = lba;
    hdr->sector_count = count;
    hdr->media_gen    = g_active_media_gen;
    mem_copy(g_io_buf + sizeof(USB8089_RAW_IO_HDR), in_data, count * 512u);
    DWORD ret = 0u;
    BOOL ok = DeviceIoControl(g_drv, IOCTL_USB8089_RAW_WRITE,
                              g_io_buf, sizeof(USB8089_RAW_IO_HDR) + count * 512u,
                              0, 0u, &ret, 0);
    g_fat_cached_lba = 0xffffffffu;
    return ok;
}

static WORD rd16(const BYTE *p) { return (WORD)(p[0] | ((WORD)p[1] << 8)); }
static DWORD rd32(const BYTE *p) { return (DWORD)p[0] | ((DWORD)p[1] << 8) | ((DWORD)p[2] << 16) | ((DWORD)p[3] << 24); }
static void wr16(BYTE *p, WORD v) { p[0] = (BYTE)v; p[1] = (BYTE)(v >> 8); }
static void wr32(BYTE *p, DWORD v) { p[0] = (BYTE)v; p[1] = (BYTE)(v >> 8); p[2] = (BYTE)(v >> 16); p[3] = (BYTE)(v >> 24); }

static BOOL fat_mount_with_gen(DWORD slot, DWORD bound_gen, FAT_VOL *v)
{
    BYTE bpb[512];
    g_fat_cached_lba   = 0xffffffffu;
    g_active_media_gen = bound_gen;

    if (bound_gen == 0u) {
        /* Unlocked read path (ls/pull): trigger media probe if needed, then bind current media_gen */
        if (!raw_read_secs(slot, 0u, 1u, bpb))
            return 0u;
        USB8089_SLOT_INFO slots[USB8089_MAX_SLOTS];
        DWORD sret = 0u;
        mem_zero(slots, sizeof(slots));
        if (!DeviceIoControl(g_drv, IOCTL_USB8089_GET_SLOTS, 0, 0u, slots, sizeof(slots), &sret, 0) ||
            sret < sizeof(slots) || !slots[slot].media_present || slots[slot].media_gen == 0u)
            return 0u;
        g_active_media_gen = slots[slot].media_gen;
    }

    if (!raw_read_secs(slot, 0u, 1u, bpb))
        return 0u;
    if (bpb[510] != 0x55u || bpb[511] != 0xAAu || rd16(&bpb[11]) != 512u)
        return 0u;

    mem_zero(v, sizeof(*v));
    v->slot         = slot;
    v->media_gen    = g_active_media_gen;
    v->sec_per_clus = bpb[13];
    v->rsvd_secs    = rd16(&bpb[14]);
    v->num_fats     = bpb[16];
    v->root_ent_cnt = rd16(&bpb[17]);
    DWORD tot16     = rd16(&bpb[19]);
    DWORD tot32     = rd32(&bpb[32]);
    DWORD tot_sec   = tot16 ? tot16 : tot32;
    DWORD fsz16     = rd16(&bpb[22]);
    DWORD fsz32     = rd32(&bpb[36]);
    v->fat_secs     = fsz16 ? fsz16 : fsz32;

    if (!v->sec_per_clus || v->sec_per_clus > 64u || !v->num_fats || !v->fat_secs || !tot_sec)
        return 0u;

    v->root_dir_secs  = ((v->root_ent_cnt * 32u) + 511u) / 512u;
    DWORD meta_secs   = v->rsvd_secs + (v->num_fats * v->fat_secs) + v->root_dir_secs;
    if (tot_sec <= meta_secs)
        return 0u;
    v->first_data_sec = meta_secs;
    DWORD data_secs   = tot_sec - v->first_data_sec;
    v->total_clus     = data_secs / v->sec_per_clus;
    v->is_fat32       = (fsz16 == 0u && fsz32 != 0u) ? 1u : 0u;
    v->root_clus      = v->is_fat32 ? rd32(&bpb[44]) : 0u;
    g_fat_cached_lba  = 0xffffffffu;
    return 1u;
}

static BOOL fat_mount(DWORD slot, FAT_VOL *v)
{
    return fat_mount_with_gen(slot, 0u, v);
}

static DWORD fat_clus_to_lba(const FAT_VOL *v, DWORD clus)
{
    return v->first_data_sec + (clus - 2u) * v->sec_per_clus;
}

static BOOL fat_next_clus(const FAT_VOL *v, DWORD clus, DWORD *next_out)
{
    if (clus < 2u || clus >= v->total_clus + 2u)
        return 0;
    DWORD fat_off = v->is_fat32 ? (clus * 4u) : (clus * 2u);
    DWORD lba     = v->rsvd_secs + (fat_off / 512u);
    DWORD ent_off = fat_off & 511u;
    if (g_fat_cached_lba != lba) {
        if (!raw_read_secs(v->slot, lba, 1u, g_fat_sec_buf))
            return 0;
        g_fat_cached_lba = lba;
    }
    if (v->is_fat32) {
        DWORD v32 = rd32(&g_fat_sec_buf[ent_off]) & 0x0fffffffu;
        if (v32 == 0x0ffffff7u) return 0; /* Bad cluster */
        *next_out = v32;
        return 1u;
    }
    DWORD v16 = rd16(&g_fat_sec_buf[ent_off]);
    if (v16 == 0xfff7u) return 0; /* Bad cluster */
    *next_out = (v16 >= 0xfff8u) ? 0x0fffffffu : v16;
    return 1u;
}

/* RR06: Write cluster entry across all FAT mirrors; on partial mirror failure, restore
 * modified mirrors to orig_sec and verify all mirrors match orig_val. Sets *unrecovered_out = 1
 * if any mirror cannot be verified restored. */
static BOOL fat_set_clus(const FAT_VOL *v, DWORD clus, DWORD val, BOOL *unrecovered_out)
{
    if (unrecovered_out)
        *unrecovered_out = 0u;
    if (clus < 2u || clus >= v->total_clus + 2u)
        return 0u;
    DWORD fat_off = v->is_fat32 ? (clus * 4u) : (clus * 2u);
    DWORD sec_idx = fat_off / 512u;
    DWORD ent_off = fat_off & 511u;
    BYTE orig_sec[512];
    BYTE new_sec[512];
    if (!raw_read_secs(v->slot, v->rsvd_secs + sec_idx, 1u, orig_sec))
        return 0u;
    DWORD orig_val = v->is_fat32
        ? (rd32(&orig_sec[ent_off]) & 0x0fffffffu)
        : (DWORD)rd16(&orig_sec[ent_off]);

    mem_copy(new_sec, orig_sec, 512u);
    if (v->is_fat32) {
        DWORD hi = rd32(&new_sec[ent_off]) & 0xf0000000u;
        wr32(&new_sec[ent_off], hi | (val & 0x0fffffffu));
    } else {
        wr16(&new_sec[ent_off], (WORD)(val & 0xffffu));
    }

    for (DWORD f = 0u; f < v->num_fats; ++f) {
        DWORD mirror_lba = v->rsvd_secs + f * v->fat_secs + sec_idx;
        if (!raw_write_secs(v->slot, mirror_lba, 1u, new_sec)) {
            /* Attempt to restore mirrors 0..f back to orig_sec */
            for (DWORD m = 0u; m <= f && m < v->num_fats; ++m) {
                DWORD mlba = v->rsvd_secs + m * v->fat_secs + sec_idx;
                BYTE cur_m[512];
                BOOL need_fix = 1u;
                if (raw_read_secs(v->slot, mlba, 1u, cur_m)) {
                    DWORD got = v->is_fat32
                        ? (rd32(&cur_m[ent_off]) & 0x0fffffffu)
                        : (DWORD)rd16(&cur_m[ent_off]);
                    if (got == orig_val)
                        need_fix = 0u;
                }
                if (need_fix)
                    (void)raw_write_secs(v->slot, mlba, 1u, orig_sec);
            }
            /* Verify all FAT mirrors now match orig_val */
            BOOL all_restored = 1u;
            for (DWORD m = 0u; m < v->num_fats; ++m) {
                DWORD mlba = v->rsvd_secs + m * v->fat_secs + sec_idx;
                BYTE vsec[512];
                if (!raw_read_secs(v->slot, mlba, 1u, vsec)) {
                    all_restored = 0u;
                    break;
                }
                DWORD got = v->is_fat32
                    ? (rd32(&vsec[ent_off]) & 0x0fffffffu)
                    : (DWORD)rd16(&vsec[ent_off]);
                if (got != orig_val) {
                    all_restored = 0u;
                    break;
                }
            }
            g_fat_cached_lba = 0xffffffffu;
            if (!all_restored && unrecovered_out)
                *unrecovered_out = 1u;
            return 0u;
        }
    }
    g_fat_cached_lba = 0xffffffffu;
    return 1u;
}

static DWORD fat_alloc_clus(const FAT_VOL *v, DWORD hint_after, BOOL *unrecovered_out)
{
    if (unrecovered_out)
        *unrecovered_out = 0u;
    DWORD max_c = v->total_clus + 2u;
    DWORD start = (hint_after >= 2u && hint_after + 1u < max_c) ? (hint_after + 1u) : 2u;
    for (DWORD pass = 0u; pass < 2u; ++pass) {
        DWORD c_beg = (pass == 0u) ? start : 2u;
        DWORD c_end = (pass == 0u) ? max_c : start;
        for (DWORD c = c_beg; c < c_end; ++c) {
            DWORD cur_val = 1u;
            if (!fat_next_clus(v, c, &cur_val))
                return 0u;
            if (cur_val == 0u) {
                BOOL unrec = 0u;
                if (fat_set_clus(v, c, 0x0fffffffu, &unrec))
                    return c;
                if (unrecovered_out)
                    *unrecovered_out = unrec;
                return 0u;
            }
        }
    }
    return 0u;
}

static BOOL fat_free_chain(const FAT_VOL *v, DWORD start_clus)
{
    if (start_clus < 2u || start_clus >= 0x0ffffff8u)
        return 1u;
    DWORD c = start_clus;
    DWORD guard = 0u;
    BOOL all_ok = 1u;
    while (c >= 2u && c < 0x0ffffff8u) {
        if (guard++ > v->total_clus) {
            all_ok = 0u;
            break;
        }
        DWORD nxt = 0x0fffffffu;
        BOOL rd_ok = fat_next_clus(v, c, &nxt);
        BOOL unrec = 0u;
        if (!fat_set_clus(v, c, 0u, &unrec) || unrec)
            all_ok = 0u;
        if (!rd_ok) {
            all_ok = 0u;
            break;
        }
        if (nxt == 0u || nxt >= 0x0ffffff8u)
            break;
        c = nxt;
    }
    return all_ok;
}

static BYTE fat_lfn_checksum(const BYTE sname11[11])
{
    BYTE sum = 0u;
    for (DWORD i = 0u; i < 11u; ++i)
        sum = (BYTE)(((sum & 1u) ? 0x80u : 0x00u) + (sum >> 1) + sname11[i]);
    return sum;
}

static void format_short_name(const BYTE *de, char *out)
{
    DWORD p = 0u;
    for (DWORD i = 0u; i < 8u && de[i] != ' '; ++i) {
        char c = (char)de[i];
        if (i == 0u && (BYTE)c == 0x05u) c = (char)0xE5;
        out[p++] = c;
    }
    if (de[8] != ' ') {
        out[p++] = '.';
        for (DWORD i = 8u; i < 11u && de[i] != ' '; ++i)
            out[p++] = (char)de[i];
    }
    out[p] = 0;
}

typedef struct {
    DWORD found;
    BYTE  attr;
    DWORD first_clus;
    DWORD file_size;
    DWORD dir_lba;
    DWORD dir_off;
    BYTE  raw_83[11];
    char  name[260];
} FAT_DIRENT;

/* Returns: 1 = matched entry found, 0 = end-of-dir (no match), -1 = I/O or corrupt chain error */
static int fat_scan_dir(const FAT_VOL *v, DWORD dir_clus, const char *match_name,
                        const BYTE *match_raw83, BOOL print_list, FAT_DIRENT *out_ent)
{
    char  lfn[264];
    mem_zero(lfn, sizeof(lfn));
    BOOL  lfn_valid = 0;
    DWORD lfn_expect_ord = 0u;
    BYTE  lfn_chk = 0u;

    DWORD cur_c = dir_clus;
    DWORD root16_idx = 0u;
    DWORD guard = 0u;
    for (;;) {
        DWORD lba = 0u, secs = 0u;
        if (!v->is_fat32 && dir_clus == 0u) {
            if (root16_idx >= v->root_dir_secs) break;
            lba  = v->rsvd_secs + v->num_fats * v->fat_secs + root16_idx;
            secs = 1u;
            root16_idx++;
        } else {
            if (cur_c < 2u || cur_c >= 0x0ffffff8u) break;
            if (guard++ > v->total_clus) return -1;
            lba  = fat_clus_to_lba(v, cur_c);
            secs = v->sec_per_clus;
        }

        if (!raw_read_secs(v->slot, lba, secs, g_clus_buf))
            return -1;

        for (DWORD off = 0u; off < secs * 512u; off += 32u) {
            const BYTE *de = &g_clus_buf[off];
            if (de[0] == 0x00u) return 0; /* End of directory */
            if (de[0] == 0xE5u) { lfn_valid = 0; continue; }
            if (de[11] == 0x0Fu) {
                /* R20: Validated VFAT Long File Name slot (ordinal sequence + checksum + FstClusLO==0) */
                DWORD ord = de[0] & 0x1fu;
                if (de[26] != 0u || de[27] != 0u || ord < 1u || ord > 20u) {
                    lfn_valid = 0;
                    continue;
                }
                if (de[0] & 0x40u) {
                    mem_zero(lfn, sizeof(lfn));
                    lfn_valid = 1u;
                    lfn_expect_ord = ord;
                    lfn_chk = de[13];
                } else if (!lfn_valid || ord != lfn_expect_ord || de[13] != lfn_chk) {
                    lfn_valid = 0;
                    continue;
                }
                static const BYTE offs[13] = { 1,3,5,7,9, 14,16,18,20,22,24, 28,30 };
                DWORD base_idx = (ord - 1u) * 13u;
                for (DWORD k = 0u; k < 13u && base_idx + k < 259u; ++k) {
                    WORD wc = rd16(&de[offs[k]]);
                    if (wc == 0x0000u || wc == 0xffffu) { lfn[base_idx + k] = 0; break; }
                    lfn[base_idx + k] = (wc < 128u) ? (char)wc : '?';
                }
                lfn_expect_ord = ord - 1u;
                continue;
            }
            if (de[11] & 0x08u) { lfn_valid = 0; continue; } /* Volume label */

            char sname[16];
            format_short_name(de, sname);
            BOOL use_lfn = (lfn_valid && lfn_expect_ord == 0u &&
                            fat_lfn_checksum(de) == lfn_chk && lfn[0] != 0) ? 1u : 0u;
            const char *disp = use_lfn ? lfn : sname;
            lfn_valid = 0;

            DWORD fclus = ((DWORD)rd16(&de[20]) << 16) | rd16(&de[26]);
            if (!v->is_fat32) fclus &= 0xffffu;
            DWORD fsize = rd32(&de[28]);

            if (print_list) {
                if (de[11] & 0x10u) puts_s("  <DIR>       ");
                else {
                    puts_s("  ");
                    DWORD tmp = fsize, digs = 1u;
                    while (tmp >= 10u) { tmp /= 10u; digs++; }
                    for (DWORD sp = digs; sp < 10u; ++sp) puts_s(" ");
                    put_dec(fsize);
                    puts_s("  ");
                }
                puts_s(disp);
                puts_s("\r\n");
            }

            BOOL hit = 0u;
            if (match_raw83) {
                hit = 1u;
                for (DWORD k = 0u; k < 11u; ++k) {
                    if (de[k] != match_raw83[k]) { hit = 0u; break; }
                }
            } else if (match_name && (str_eq(disp, match_name) || str_eq(sname, match_name))) {
                hit = 1u;
            }

            if (hit) {
                if (out_ent) {
                    out_ent->found      = 1u;
                    out_ent->attr       = de[11];
                    out_ent->first_clus = fclus;
                    out_ent->file_size  = fsize;
                    out_ent->dir_lba    = lba + (off / 512u);
                    out_ent->dir_off    = off & 511u;
                    mem_copy(out_ent->raw_83, de, 11u);
                    DWORD ni = 0u;
                    while (disp[ni] && ni < 259u) { out_ent->name[ni] = disp[ni]; ni++; }
                    out_ent->name[ni] = 0;
                }
                return 1;
            }
        }

        if (v->is_fat32 || dir_clus != 0u) {
            DWORD nxt = 0u;
            if (!fat_next_clus(v, cur_c, &nxt))
                return -1;
            cur_c = nxt;
        }
    }
    return 0;
}

/* Returns: 1 = target exists, 0 = parent exists & target missing, -1 = parent missing or I/O error */
static int fat_resolve_path(const FAT_VOL *v, const char *path, DWORD *parent_clus_out,
                            const char **leaf_out, FAT_DIRENT *ent_out)
{
    DWORD cur_clus = v->is_fat32 ? v->root_clus : 0u;
    const char *p = path;
    while (*p == '/' || *p == '\\') p++;
    if (!*p) {
        if (ent_out) {
            mem_zero(ent_out, sizeof(*ent_out));
            ent_out->found = 1u;
            ent_out->attr = 0x10u;
            ent_out->first_clus = cur_clus;
        }
        if (parent_clus_out) *parent_clus_out = cur_clus;
        if (leaf_out) *leaf_out = p;
        return 1;
    }

    for (;;) {
        char comp[260];
        DWORD ci = 0u;
        const char *seg_start = p;
        while (*p && *p != '/' && *p != '\\') {
            if (ci >= 255u) return -1;
            comp[ci++] = *p++;
        }
        comp[ci] = 0;
        while (*p == '/' || *p == '\\') p++;

        if (!*p) {
            if (parent_clus_out) *parent_clus_out = cur_clus;
            if (leaf_out) *leaf_out = seg_start;
            return fat_scan_dir(v, cur_clus, comp, 0, 0, ent_out);
        }

        FAT_DIRENT sub;
        int sr = fat_scan_dir(v, cur_clus, comp, 0, 0, &sub);
        if (sr <= 0 || !(sub.attr & 0x10u))
            return -1;
        cur_clus = sub.first_clus;
    }
}

static BOOL is_valid_83_char(BYTE c)
{
    if (c <= 0x20u || c >= 0x7fu) return 0u;
    switch (c) {
    case '"': case '*': case '+': case ',': case '.': case '/': case ':':
    case ';': case '<': case '=': case '>': case '?': case '[': case '\\':
    case ']': case '|':
        return 0u;
    default:
        return 1u;
    }
}

/* R20: Strictly validate a canonical 8.3 short filename (no silent truncation or illegal chars) */
static BOOL parse_strict_83_name(const char *leaf, BYTE out11[11])
{
    if (!leaf || !leaf[0]) return 0u;
    for (DWORD i = 0u; i < 11u; ++i) out11[i] = ' ';

    DWORD base_len = 0u, ext_len = 0u;
    BOOL seen_dot = 0u;
    for (const char *p = leaf; *p; ++p) {
        if (*p == '/' || *p == '\\') return 0u;
        if (*p == '.') {
            if (seen_dot || base_len == 0u) return 0u;
            seen_dot = 1u;
            continue;
        }
        BYTE up = (BYTE)to_up(*p);
        if (!is_valid_83_char(up)) return 0u;
        if (!seen_dot) {
            if (base_len >= 8u) return 0u;
            out11[base_len++] = up;
        } else {
            if (ext_len >= 3u) return 0u;
            out11[8u + ext_len++] = up;
        }
    }
    if (base_len == 0u || (seen_dot && ext_len == 0u))
        return 0u;
    return 1u;
}

static int cmd_ls(DWORD slot, const char *path)
{
    FAT_VOL v;
    if (!fat_mount(slot, &v)) {
        puts_s("ERROR: No valid FAT16/FAT32 volume found on slot.\r\n");
        return 2;
    }
    puts_s("Volume type: ");
    puts_s(v.is_fat32 ? "FAT32" : "FAT16");
    puts_s(", cluster="); put_dec(v.sec_per_clus * 512u); puts_s("B\r\n");

    FAT_DIRENT ent;
    if (fat_resolve_path(&v, path, 0, 0, &ent) != 1 || !(ent.attr & 0x10u)) {
        puts_s("ERROR: Directory not found: "); puts_s(path); puts_s("\r\n");
        return 3;
    }
    if (fat_scan_dir(&v, ent.first_clus, 0, 0, 1, 0) < 0) {
        puts_s("ERROR: I/O error reading FAT directory.\r\n");
        return 4;
    }
    return 0;
}

static int cmd_pull(DWORD slot, const char *rem_path, const char *loc_path)
{
    FAT_VOL v;
    if (!fat_mount(slot, &v)) {
        puts_s("ERROR: Cannot mount FAT volume on slot.\r\n");
        return 2;
    }
    FAT_DIRENT ent;
    if (fat_resolve_path(&v, rem_path, 0, 0, &ent) != 1 || (ent.attr & 0x10u)) {
        puts_s("ERROR: Remote file not found: "); puts_s(rem_path); puts_s("\r\n");
        return 3;
    }

    HANDLE hf = CreateFileA(loc_path, GENERIC_WRITE, 0u, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf == INVALID_HANDLE_VALUE) {
        puts_s("ERROR: Cannot create local file: "); puts_s(loc_path); puts_s("\r\n");
        return 4;
    }

    DWORD rem = ent.file_size;
    DWORD clus = ent.first_clus;
    DWORD clus_bytes = v.sec_per_clus * 512u;
    DWORD guard = 0u;
    while (rem > 0u) {
        if (clus < 2u || clus >= 0x0ffffff8u || guard++ > v.total_clus) {
            CloseHandle(hf);
            (void)DeleteFileA(loc_path);
            puts_s("ERROR: Truncated or corrupt FAT cluster chain.\r\n");
            return 7;
        }
        if (!raw_read_secs(slot, fat_clus_to_lba(&v, clus), v.sec_per_clus, g_clus_buf)) {
            CloseHandle(hf);
            (void)DeleteFileA(loc_path);
            puts_s("ERROR: USB read error during pull.\r\n");
            return 5;
        }
        DWORD chunk = (rem > clus_bytes) ? clus_bytes : rem;
        DWORD wr = 0u;
        if (!WriteFile(hf, g_clus_buf, chunk, &wr, 0) || wr != chunk) {
            CloseHandle(hf);
            (void)DeleteFileA(loc_path);
            puts_s("ERROR: Local disk write error during pull.\r\n");
            return 6;
        }
        rem -= chunk;
        if (rem > 0u) {
            if (!fat_next_clus(&v, clus, &clus)) {
                CloseHandle(hf);
                (void)DeleteFileA(loc_path);
                puts_s("ERROR: FAT table read error during pull.\r\n");
                return 5;
            }
        }
    }
    CloseHandle(hf);
    puts_s("Pulled "); put_dec(ent.file_size); puts_s(" bytes -> "); puts_s(loc_path); puts_s("\r\n");
    return 0;
}

static void unlock_raw_slot(DWORD slot)
{
    DWORD ret = 0u;
    (void)DeviceIoControl(g_drv, IOCTL_USB8089_RAW_UNLOCK, &slot, 4u, 0, 0u, &ret, 0);
    g_active_media_gen = 0u;
}

static BOOL dirent_matches_commit(const FAT_VOL *v, const BYTE *de, const BYTE expect83[11],
                                  DWORD new_clus, DWORD fsize)
{
    if (de[0] == 0x00u || de[0] == 0xE5u)
        return 0u;
    for (DWORD k = 0u; k < 11u; ++k) {
        if (de[k] != expect83[k])
            return 0u;
    }
    DWORD dclus = ((DWORD)rd16(&de[20]) << 16) | rd16(&de[26]);
    if (!v->is_fat32)
        dclus &= 0xffffu;
    return (dclus == new_clus && rd32(&de[28]) == fsize) ? 1u : 0u;
}

static int report_push_rollback(const FAT_VOL *v, DWORD slot, DWORD new_first_clus,
                                BOOL prior_unrec, const char *msg, int clean_rc)
{
    BOOL rb_ok = fat_free_chain(v, new_first_clus);
    unlock_raw_slot(slot);
    puts_s("ERROR: ");
    puts_s(msg);
    if (!prior_unrec && rb_ok) {
        puts_s(" (rolled back cleanly).\r\n");
        return clean_rc;
    }
    puts_s(" (UNRECOVERED rollback error on clus=");
    put_dec(new_first_clus);
    puts_s("; run CHKDSK/fsck on media).\r\n");
    return 9;
}

static int cmd_push(const char *loc_path, DWORD slot, const char *rem_path)
{
    /* R07: Reject empty or trailing-slash directory paths upfront before any disk access */
    if (!rem_path || !rem_path[0]) {
        puts_s("ERROR: Invalid destination path.\r\n");
        return 4;
    }
    DWORD rlen = 0u;
    while (rem_path[rlen]) rlen++;
    if (rem_path[rlen - 1u] == '/' || rem_path[rlen - 1u] == '\\') {
        puts_s("ERROR: Destination path must name a file, not a directory.\r\n");
        return 4;
    }

    HANDLE hf = CreateFileA(loc_path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (hf == INVALID_HANDLE_VALUE) {
        puts_s("ERROR: Cannot open local file: "); puts_s(loc_path); puts_s("\r\n");
        return 2;
    }
    DWORD fsize_hi = 0u;
    DWORD fsize = GetFileSize(hf, &fsize_hi);
    if ((fsize == 0xffffffffu && GetLastError() != 0u) || fsize_hi != 0u) {
        CloseHandle(hf);
        puts_s("ERROR: Cannot query local file size (or file >= 4 GiB).\r\n");
        return 2;
    }

    /* RR07: Acquire exclusive FAT32 media lease FIRST, then read & bind BPB under locked media_gen! */
    DWORD locked_gen = 0u, lock_ret = 0u;
    if (!DeviceIoControl(g_drv, IOCTL_USB8089_RAW_LOCK, &slot, 4u,
                         &locked_gen, sizeof(locked_gen), &lock_ret, 0) ||
        lock_ret < sizeof(locked_gen) || locked_gen == 0u) {
        CloseHandle(hf);
        puts_s("ERROR: Cannot acquire exclusive FAT32 write lock (not FAT32, write-protected, or busy).\r\n");
        return 3;
    }

    FAT_VOL v;
    if (!fat_mount_with_gen(slot, locked_gen, &v) || !v.is_fat32) {
        CloseHandle(hf);
        unlock_raw_slot(slot);
        puts_s("ERROR: Cannot mount locked FAT32 volume on slot.\r\n");
        return 3;
    }

    DWORD parent_clus = 0u;
    const char *leaf = 0;
    FAT_DIRENT existing;
    mem_zero(&existing, sizeof(existing));
    int rres = fat_resolve_path(&v, rem_path, &parent_clus, &leaf, &existing);
    if (rres < 0 || !leaf || !leaf[0]) {
        CloseHandle(hf);
        unlock_raw_slot(slot);
        puts_s("ERROR: Parent directory not found or invalid destination path.\r\n");
        return 4;
    }

    BOOL exists = (rres == 1) ? 1u : 0u;
    BYTE n83[11];
    if (exists) {
        /* R07: Never overwrite an existing directory, read-only, system, or volume entry */
        if (existing.attr & 0x10u) {
            CloseHandle(hf);
            unlock_raw_slot(slot);
            puts_s("ERROR: Destination is an existing directory.\r\n");
            return 4;
        }
        if (existing.attr & (0x01u | 0x04u | 0x08u)) {
            CloseHandle(hf);
            unlock_raw_slot(slot);
            puts_s("ERROR: Destination file is read-only or protected.\r\n");
            return 4;
        }
    } else {
        /* R20: Enforce strict, collision-free 8.3 short filename on creation */
        if (!parse_strict_83_name(leaf, n83)) {
            CloseHandle(hf);
            unlock_raw_slot(slot);
            puts_s("ERROR: Destination filename must be strict 8.3 (1..8 chars + optional .1..3 ext).\r\n");
            return 4;
        }
        int col = fat_scan_dir(&v, parent_clus, 0, n83, 0, 0);
        if (col != 0) {
            CloseHandle(hf);
            unlock_raw_slot(slot);
            puts_s("ERROR: Short 8.3 filename collides with an existing directory entry.\r\n");
            return 4;
        }
    }

    /* R08/RR06: Copy-on-Write — allocate and write the entire NEW cluster chain BEFORE touching
     * either the directory entry or the existing file's old cluster chain! */
    DWORD new_first_clus = 0u, prev_clus = 0u;
    DWORD rem = fsize;
    DWORD clus_bytes = v.sec_per_clus * 512u;
    while (rem > 0u) {
        BOOL unrec = 0u;
        DWORD nc = fat_alloc_clus(&v, prev_clus, &unrec);
        if (!nc) {
            CloseHandle(hf);
            return report_push_rollback(&v, slot, new_first_clus, unrec,
                                        unrec ? "FAT mirror update failed during allocation"
                                              : "Disk full or FAT allocation failed", 5);
        }
        if (!new_first_clus)
            new_first_clus = nc;
        if (prev_clus) {
            BOOL link_unrec = 0u;
            if (!fat_set_clus(&v, prev_clus, nc, &link_unrec)) {
                BOOL free_nc_unrec = 0u;
                BOOL free_nc_ok = fat_set_clus(&v, nc, 0u, &free_nc_unrec);
                CloseHandle(hf);
                return report_push_rollback(&v, slot, new_first_clus,
                                            (link_unrec || !free_nc_ok || free_nc_unrec) ? 1u : 0u,
                                            "FAT cluster link update failed during push", 6);
            }
        }
        prev_clus = nc;

        mem_zero(g_clus_buf, clus_bytes);
        DWORD to_rd = (rem > clus_bytes) ? clus_bytes : rem;
        DWORD rd = 0u;
        if (!ReadFile(hf, g_clus_buf, to_rd, &rd, 0) || rd != to_rd) {
            CloseHandle(hf);
            return report_push_rollback(&v, slot, new_first_clus, 0u,
                                        "Local file read error during push", 6);
        }
        if (!raw_write_secs(slot, fat_clus_to_lba(&v, nc), v.sec_per_clus, g_clus_buf)) {
            CloseHandle(hf);
            return report_push_rollback(&v, slot, new_first_clus, 0u,
                                        "USB data write error during push", 6);
        }
        rem -= to_rd;
    }
    CloseHandle(hf);

    /* Commit directory entry pointing to new_first_clus */
    BYTE sec[512];
    if (exists) {
        if (!raw_read_secs(slot, existing.dir_lba, 1u, sec)) {
            return report_push_rollback(&v, slot, new_first_clus, 0u,
                                        "Failed reading directory sector", 7);
        }
        BYTE *de = &sec[existing.dir_off];
        wr16(&de[20], (WORD)(new_first_clus >> 16));
        wr16(&de[26], (WORD)(new_first_clus & 0xffffu));
        wr32(&de[28], fsize);
        if (!raw_write_secs(slot, existing.dir_lba, 1u, sec)) {
            /* RR06: Re-read directory sector to verify whether new_first_clus landed on disk! */
            BYTE chk[512];
            if (!raw_read_secs(slot, existing.dir_lba, 1u, chk)) {
                unlock_raw_slot(slot);
                puts_s("ERROR: Unverified directory commit after I/O error; retained clus=");
                put_dec(new_first_clus);
                puts_s(" (run CHKDSK/fsck on media).\r\n");
                return 9;
            }
            if (new_first_clus != existing.first_clus &&
                dirent_matches_commit(&v, &chk[existing.dir_off], existing.raw_83, new_first_clus, fsize)) {
                /* Directory entry on disk ALREADY references new_first_clus — never free new_first_clus! */
                if (existing.first_clus >= 2u)
                    (void)fat_free_chain(&v, existing.first_clus);
                unlock_raw_slot(slot);
                puts_s("ERROR: Directory write reported I/O error after on-disk commit; retained new file, check media with CHKDSK/fsck.\r\n");
                return 9;
            }
            return report_push_rollback(&v, slot, new_first_clus, 0u,
                                        "Failed committing directory sector", 7);
        }
        /* R08/RR06: Retire old cluster chain ONLY after directory entry commit succeeded, and check result! */
        if (existing.first_clus >= 2u && existing.first_clus != new_first_clus) {
            if (!fat_free_chain(&v, existing.first_clus)) {
                unlock_raw_slot(slot);
                puts_s("ERROR: New file committed, but freeing old cluster chain failed (orphan clus=");
                put_dec(existing.first_clus);
                puts_s("; run CHKDSK/fsck on media).\r\n");
                return 9;
            }
        }
    } else {
        DWORD cur_c = parent_clus, placed = 0u, guard = 0u;
        BOOL  dir_exp_unrec = 0u;
        while (!placed && cur_c >= 2u && cur_c < 0x0ffffff8u && guard++ <= v.total_clus) {
            DWORD lba  = fat_clus_to_lba(&v, cur_c);
            DWORD secs = v.sec_per_clus;
            for (DWORD s = 0u; s < secs && !placed; ++s) {
                if (!raw_read_secs(slot, lba + s, 1u, sec)) {
                    return report_push_rollback(&v, slot, new_first_clus, dir_exp_unrec,
                                                "Directory read error during push", 7);
                }
                for (DWORD off = 0u; off < 512u; off += 32u) {
                    if (sec[off] == 0x00u || sec[off] == 0xE5u) {
                        BYTE was_end = (sec[off] == 0x00u) ? 1u : 0u;
                        mem_zero(&sec[off], 32u);
                        mem_copy(&sec[off], n83, 11u);
                        sec[off + 11u] = 0x20u; /* ARCHIVE */
                        wr16(&sec[off + 20u], (WORD)(new_first_clus >> 16));
                        wr16(&sec[off + 26u], (WORD)(new_first_clus & 0xffffu));
                        wr32(&sec[off + 28u], fsize);
                        if (was_end && off + 32u < 512u)
                            sec[off + 32u] = 0x00u;
                        if (!raw_write_secs(slot, lba + s, 1u, sec)) {
                            /* RR06: Re-read directory sector to check whether new_first_clus landed! */
                            BYTE chk[512];
                            if (!raw_read_secs(slot, lba + s, 1u, chk)) {
                                unlock_raw_slot(slot);
                                puts_s("ERROR: Unverified directory commit after I/O error; retained clus=");
                                put_dec(new_first_clus);
                                puts_s(" (run CHKDSK/fsck on media).\r\n");
                                return 9;
                            }
                            if (dirent_matches_commit(&v, &chk[off], n83, new_first_clus, fsize)) {
                                unlock_raw_slot(slot);
                                puts_s("ERROR: Directory write reported I/O error after on-disk commit; retained new file, check media with CHKDSK/fsck.\r\n");
                                return 9;
                            }
                            return report_push_rollback(&v, slot, new_first_clus, dir_exp_unrec,
                                                        "Directory commit write failed", 7);
                        }
                        placed = 1u;
                        break;
                    }
                }
            }
            if (!placed) {
                DWORD nxt = 0u;
                if (!fat_next_clus(&v, cur_c, &nxt))
                    break;
                if (nxt >= 0x0ffffff8u) {
                    BOOL alloc_unrec = 0u;
                    nxt = fat_alloc_clus(&v, cur_c, &alloc_unrec);
                    if (!nxt) {
                        if (alloc_unrec) dir_exp_unrec = 1u;
                        break;
                    }
                    mem_zero(g_clus_buf, clus_bytes);
                    BOOL link_unrec = 0u;
                    if (!raw_write_secs(slot, fat_clus_to_lba(&v, nxt), v.sec_per_clus, g_clus_buf) ||
                        !fat_set_clus(&v, cur_c, nxt, &link_unrec)) {
                        BOOL fn_unrec = 0u;
                        if (!fat_set_clus(&v, nxt, 0u, &fn_unrec) || fn_unrec || link_unrec)
                            dir_exp_unrec = 1u;
                        break;
                    }
                }
                cur_c = nxt;
            }
        }
        if (!placed) {
            return report_push_rollback(&v, slot, new_first_clus, dir_exp_unrec,
                                        "No free directory entry slot", 8);
        }
    }

    unlock_raw_slot(slot);
    puts_s("Pushed "); put_dec(fsize); puts_s(" bytes -> "); puts_s(rem_path); puts_s("\r\n");
    return 0;
}

static void put_addr_mod(const USB_M0_DIAG_SHARED *d, ULONG va)
{
    puts_s("0x"); put_hex(va, 8u); puts_s(" (");
    if (d->nt_base && va >= d->nt_base && va < d->nt_base + 0x110000u) {
        puts_s("NT+0x"); put_hex(va - d->nt_base, 5u);
    } else if (d->hal_base && va >= d->hal_base && va < d->hal_base + 0x20000u) {
        puts_s("HAL+0x"); put_hex(va - d->hal_base, 4u);
    } else if (d->usb_base && d->usb_size && va >= d->usb_base && va < d->usb_base + d->usb_size) {
        puts_s("USB+0x"); put_hex(va - d->usb_base, 4u);
    } else if (va >= 0x80200000u && va < 0x80300000u) {
        puts_s("ELF+0x"); put_hex(va - 0x80200000u, 5u);
    } else if (va < 0x80000000u) {
        puts_s("USER");
    } else {
        puts_s("KDRV");
    }
    puts_s(")");
}

static int cmd_diag(DWORD argc, char *argv[])
{
    static USB_M0_DIAG_SHARED d;
    DWORD cmd = 0u, ret = 0u;
    if (argc >= 3u) {
        if (str_eq(argv[2], "show") || str_eq(argv[2], "on"))       cmd = 1u;
        else if (str_eq(argv[2], "clear") || str_eq(argv[2], "off")) cmd = 2u;
    }

    mem_zero(&d, sizeof(d));
    *(ULONG *)&d = cmd;
    if (!DeviceIoControl(g_drv, IOCTL_USB8089_DIAG_CTRL, &d, (cmd ? 4u : 0u), &d, sizeof(d), &ret, 0)) {
        puts_s("ERROR: IOCTL_USB8089_DIAG_CTRL failed.\r\n");
        return 2;
    }
    if (cmd != 0u) {
        Sleep(30u); /* Wait >= 1 IP7 tick (~10ms) for resident ELF watchdog to draw/clear SM712 VRAM */
        mem_zero(&d, sizeof(d));
        DeviceIoControl(g_drv, IOCTL_USB8089_DIAG_CTRL, 0, 0u, &d, sizeof(d), &ret, 0);
    }

    puts_s("NT8089B.ELF Resident Hardware Watchdog & Black-Box:\r\n");
    if (d.magic != 0x44494147u) {
        puts_s("  WARNING: Resident ELF block not active (magic=0x");
        put_hex(d.magic, 8u);
        puts_s("). Update NT8089B.ELF on partition 1!\r\n");
        return 1;
    }

    puts_s("  Status       : ACTIVE (ver=0x"); put_hex(d.version, 8u);
    puts_s(", CS5536 OHCI="); puts_s(d.cs5536_valid[0] ? "OK" : "N/A");
    puts_s(", EHCI="); puts_s(d.cs5536_valid[1] ? "OK" : "N/A"); puts_s(")\r\n");
    puts_s("  Module Bases : NT=0x"); put_hex(d.nt_base, 8u);
    puts_s("  HAL=0x"); put_hex(d.hal_base, 8u);
    puts_s("  USB=0x"); put_hex(d.usb_base, 8u);
    puts_s(" (+0x"); put_hex(d.usb_size, 5u); puts_s(")\r\n");
    puts_s("  IRQ Counters : IP7(Timer)="); put_dec(d.ip7_ticks);
    puts_s("  IP6(Bonito)="); put_dec(d.ip6_irqs);
    puts_s("  IP2(8259)="); put_dec(d.ip2_irqs);
    puts_s("  LastVec="); put_dec(d.last_irq_vec); puts_s("\r\n");
    puts_s("  Watchdog     : CurIRQL="); put_dec(d.last_irql);
    puts_s("  HighIRQLStreak="); put_dec(d.high_irql_streak);
    puts_s(" (Max="); put_dec(d.max_irql_streak);
    puts_s(")  Storms="); put_dec(d.storm_events);
    puts_s(" (bit="); put_dec(d.storm_last_bit); puts_s(")\r\n");
    puts_s("  Live CPU     : EPC="); put_addr_mod(&d, d.last_epc);
    puts_s("  RA="); put_addr_mod(&d, d.last_ra);
    puts_s("  SP=0x"); put_hex(d.last_sp, 8u); puts_s("\r\n");
    puts_s("  Breadcrumbs  : HAL_OP=0x"); put_hex(d.hal_breadcrumb, 8u);
    puts_s("  USB_STG=0x"); put_hex(d.usb_stage, 8u);
    puts_s("  USB_DET=0x"); put_hex(d.usb_detail, 8u);
    puts_s("  USB_ERR=0x"); put_hex(d.usb_last_err, 8u); puts_s("\r\n");

    if (d.freeze_latched || cmd == 1u) {
        puts_s("  Latched Snap : Reason="); put_dec(d.freeze_latched);
        puts_s("  EPC="); put_addr_mod(&d, d.freeze_epc);
        puts_s("  RA="); put_addr_mod(&d, d.freeze_ra); puts_s("\r\n");
    }
    if (cmd == 1u)
        puts_s("  -> On-screen SM712 top diagnostic banner ENABLED (run 'usbctl diag clear' to hide).\r\n");
    else if (cmd == 2u)
        puts_s("  -> On-screen SM712 top diagnostic banner CLEARED.\r\n");
    return 0;
}

static int show_status(void)
{
    static USB8089_STATUS_OUT st;
    static USB8089_DEV_INFO   devs[USB8089_MAX_DEVS];
    static USB8089_SLOT_INFO  slots[USB8089_MAX_SLOTS];
    static USB8089_HID_DIAG   hids[USB8089_MAX_HID_INFO];
    DWORD ret = 0u;

    if (!DeviceIoControl(g_drv, IOCTL_USB8089_GET_STATUS, 0, 0u, &st, sizeof(st), &ret, 0)) {
        puts_s("ERROR: IOCTL_USB8089_GET_STATUS failed.\r\n");
        return 2;
    }

    puts_s("Yeeloong 8089B USB 1.1/2.0 Stack (USB8089.SYS v");
    put_dec((st.version >> 16) & 0xffu); puts_s(".");
    put_dec((st.version >> 8) & 0xffu);  puts_s(".");
    put_dec(st.version & 0xffu);         puts_s("):\r\n");
    puts_s("  Mode         : ");
    puts_s(st.force_ohci ? "Force-OHCI 1.1 Compatibility\r\n" : "Auto EHCI 2.0 (480M) + Companion OHCI 1.1\r\n");
    puts_s("  Controllers  : "); put_dec(st.hc_count);
    puts_s("   Active USB Devs: "); put_dec(st.dev_count);
    puts_s("   Poll/Reap: "); put_dec(st.poll_ticks);
    puts_s("/"); put_dec(st.reap_ticks); puts_s("\r\n");
    puts_s("  HID Input    : KbdClass="); puts_s(st.kbd_connected ? "OK" : "NO");
    puts_s(" (events="); put_dec(st.hid_kbd_events);
    puts_s(")  MouClass="); puts_s(st.mou_connected ? "OK" : "NO");
    puts_s(" (events="); put_dec(st.hid_mou_events); puts_s(")\r\n");
    puts_s("  MSC Sectors  : read="); put_dec(st.msc_read_sectors);
    puts_s("  written="); put_dec(st.msc_write_sectors); puts_s("\r\n\r\n");

    puts_s("Host Controllers:\r\n");
    for (DWORD i = 0u; i < st.hc_count; ++i) {
        USB8089_HC_INFO *h = &st.hcs[i];
        puts_s("  [HC"); put_dec(i); puts_s("] ");
        puts_s((h->type == 2u) ? "EHCI " : "OHCI ");
        put_hex(h->vendor_dev & 0xffffu, 4u); puts_s(":"); put_hex(h->vendor_dev >> 16, 4u);
        puts_s("  BDF=00:"); put_hex(h->pci_slot & 31u, 2u); puts_s("."); put_dec((h->pci_slot >> 5) & 7u);
        puts_s("  BAR=0x"); put_hex(h->bar0, 8u);
        puts_s("  IRQ="); put_dec(h->irq_level);
        puts_s(" (cnt="); put_dec(h->irq_count); puts_s(")  Ports="); put_dec(h->num_ports);
        puts_s(h->operational ? " [RUN]\r\n" : " [BYPASS]\r\n");
        puts_s("        PortSC:");
        for (DWORD p = 0u; p < h->num_ports && p < 6u; ++p) {
            puts_s(" P"); put_dec(p + 1u); puts_s("=0x"); put_hex(h->port_status[p], 8u);
        }
        puts_s("\r\n");
    }

    puts_s("\r\nEnumerated USB Devices:\r\n");
    if (DeviceIoControl(g_drv, IOCTL_USB8089_GET_DEVICES, 0, 0u, devs, sizeof(devs), &ret, 0)) {
        DWORD any = 0u;
        for (DWORD i = 0u; i < USB8089_MAX_DEVS; ++i) {
            USB8089_DEV_INFO *d = &devs[i];
            if (!d->active) continue;
            any = 1u;
            puts_s("  [HC"); put_dec(d->hc_index);
            if (d->parent_addr) { puts_s(" Hub@"); put_dec(d->parent_addr); }
            puts_s(" Port "); put_dec(d->port);
            puts_s(" Addr "); put_dec(d->usb_addr); puts_s("] ");
            puts_s((d->speed == 2u) ? "HIGH(480M) " : ((d->speed == 0u) ? "LOW(1.5M)  " : "FULL(12M)  "));
            put_hex(d->vid_pid >> 16, 4u); puts_s(":"); put_hex(d->vid_pid & 0xffffu, 4u);
            puts_s("  ");
            static const char *roles[6] = { "Unclaimed", "USB-Hub", "HID-Kbd", "HID-Mouse", "MassStorage", "RTL8187B-WiFi" };
            puts_s((d->driver_role < 6u) ? roles[d->driver_role] : "Other");
            if (d->slot_assigned < 3u) {
                static const char *lets[3] = { " (S:)", " (U:)", " (V:)" };
                puts_s(lets[d->slot_assigned]);
            }
            if (d->product[0]) {
                puts_s("  \""); puts_s(d->product); puts_s("\"");
            }
            puts_s("\r\n");
        }
        if (!any) puts_s("  (no USB devices attached)\r\n");
    }

    if (DeviceIoControl(g_drv, IOCTL_USB8089_GET_HID_INFO, 0, 0u, hids, sizeof(hids), &ret, 0)) {
        DWORD any_h = 0u;
        for (DWORD i = 0u; i < USB8089_MAX_HID_INFO; ++i) {
            if (hids[i].in_use) { any_h = 1u; break; }
        }
        if (any_h) {
            puts_s("\r\nHID Input Channels:\r\n");
            for (DWORD i = 0u; i < USB8089_MAX_HID_INFO; ++i) {
                USB8089_HID_DIAG *hd = &hids[i];
                if (!hd->in_use) continue;
                puts_s("  [Addr "); put_dec(hd->usb_addr);
                puts_s(" Ifc "); put_dec(hd->ifc_num);
                puts_s(" EP 0x"); put_hex(hd->ep_in, 2u); puts_s("] ");
                puts_s(hd->is_mouse ? "Mouse" : "Kbd  ");
                puts_s(" RDesc="); put_dec(hd->rdesc_len);
                puts_s("B RepID="); put_dec(hd->report_id);
                if (hd->is_mouse) {
                    puts_s(hd->boot_fallback ? "(BootFb)" : "");
                    puts_s(" Btn="); put_dec(hd->btn_bit_off); puts_s(":"); put_dec(hd->btn_bit_cnt);
                    puts_s(" X="); put_dec(hd->x_bit_off); puts_s(":"); put_dec(hd->x_bit_sz);
                    puts_s(" Y="); put_dec(hd->y_bit_off); puts_s(":"); put_dec(hd->y_bit_sz);
                } else if (hd->boot_fallback) {
                    puts_s(" NKRO="); put_dec(hd->x_bit_off); puts_s(":"); put_dec(hd->y_bit_off);
                    puts_s(" umin=0x"); put_hex(hd->x_bit_sz, 2u);
                } else {
                    puts_s(" 6KRO="); put_dec(hd->x_bit_off); puts_s("x"); put_dec(hd->btn_bit_cnt);
                }
                puts_s(" Pkts="); put_dec(hd->pkt_count);
                if (hd->last_len) {
                    puts_s(" Last=[");
                    for (DWORD b = 0u; b < hd->last_len && b < 8u; ++b) {
                        if (b) puts_s(" ");
                        put_hex(hd->last_pkt[b], 2u);
                    }
                    puts_s("]");
                }
                puts_s("\r\n");
            }
        }
    }

    puts_s("\r\nStorage Drive Slots:\r\n");
    if (DeviceIoControl(g_drv, IOCTL_USB8089_GET_SLOTS, 0, 0u, slots, sizeof(slots), &ret, 0)) {
        static const char *snames[3] = {
            "S: [Onboard CardReader] ",
            "U: [1st Ext USB Disk]   ",
            "V: [2nd Ext USB Disk]   "
        };
        for (DWORD sl = 0u; sl < USB8089_MAX_SLOTS; ++sl) {
            USB8089_SLOT_INFO *s = &slots[sl];
            puts_s("  "); puts_s(snames[sl]); puts_s(": ");
            if (!s->dev_present) {
                puts_s("disconnected\r\n");
            } else if (!s->media_present) {
                puts_s("device present ("); puts_s(s->vendor_prod); puts_s("), NO MEDIA inserted\r\n");
            } else {
                puts_s("READY  ");
                put_dec(s->part_sectors / 2048u); puts_s(" MiB (LBA+");
                put_dec(s->part_start_lba); puts_s(", type=0x"); put_hex(s->part_type, 2u);
                if (s->is_fat32 || s->part_type == 0x0Bu || s->part_type == 0x0Cu)
                    puts_s(" FAT32->use 'usbctl ls/pull/push'");
                else if (s->part_type == 0x06u || s->part_type == 0x04u || s->part_type == 0x0Eu)
                    puts_s(" FAT16->native NT drive");
                puts_s(s->write_protected ? ", RO" : ", RW");
                puts_s(")  \""); puts_s(s->vendor_prod); puts_s("\"\r\n");
            }
        }
    }
    return 0;
}

#define FLUSH_VOL_OK      0
#define FLUSH_VOL_SKIPPED 1
#define FLUSH_VOL_ERR    (-1)

/* RR09: Explicitly distinguish flushed OK (0), skipped because empty/unmounted FAT32 (1),
 * and query/open/flush failure (-1) so eject/mode/sync never ignore a failed cache flush. */
static int flush_slot_volume(DWORD sl)
{
    static const char *vols[3] = { "\\\\.\\S:", "\\\\.\\U:", "\\\\.\\V:" };
    if (sl >= 3u)
        return FLUSH_VOL_ERR;
    USB8089_SLOT_INFO slots[USB8089_MAX_SLOTS];
    DWORD ret = 0u;
    mem_zero(slots, sizeof(slots));
    if (!DeviceIoControl(g_drv, IOCTL_USB8089_GET_SLOTS, 0, 0u, slots, sizeof(slots), &ret, 0) ||
        ret < sizeof(slots)) {
        puts_s("ERROR: Cannot query USB storage slots before flushing volume.\r\n");
        return FLUSH_VOL_ERR;
    }
    if (!slots[sl].dev_present || !slots[sl].media_present)
        return FLUSH_VOL_SKIPPED;
    if (slots[sl].is_fat32)
        return FLUSH_VOL_SKIPPED; /* Unmounted FAT32 volume: not mounted by NT 3.51 FASTFAT */
    if (slots[sl].write_protected)
        return FLUSH_VOL_SKIPPED; /* Hardware read-only media has no dirty write cache */

    HANDLE hv = CreateFileA(vols[sl], GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                            OPEN_EXISTING, 0u, 0);
    if (hv == INVALID_HANDLE_VALUE) {
        puts_s("ERROR: Cannot open mounted volume ");
        puts_s(vols[sl]);
        puts_s(" to flush write cache.\r\n");
        return FLUSH_VOL_ERR;
    }
    BOOL fok = FlushFileBuffers(hv);
    CloseHandle(hv);
    if (!fok) {
        puts_s("ERROR: FlushFileBuffers failed on ");
        puts_s(vols[sl]);
        puts_s(".\r\n");
        return FLUSH_VOL_ERR;
    }
    return FLUSH_VOL_OK;
}

void mainCRTStartup(void)
{
    SetErrorMode(1u /* SEM_FAILCRITICALERRORS */);
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    char cmdbuf[512];
    const char *raw = GetCommandLineA();
    DWORD ci = 0u;
    while (raw && raw[ci] && ci < 511u) { cmdbuf[ci] = raw[ci]; ci++; }
    cmdbuf[ci] = 0;

    char *argv[8];
    DWORD argc = split_args(cmdbuf, argv, 8u);

    g_drv = CreateFileA("\\\\.\\USB8089", GENERIC_READ | GENERIC_WRITE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (g_drv == INVALID_HANDLE_VALUE) {
        puts_s("ERROR: Cannot open \\\\.\\USB8089 (is USB8089.SYS loaded?)\r\n");
        ExitProcess(1u);
    }

    int rc = 0;
    DWORD ret = 0u;
    if (argc < 2u || str_eq(argv[1], "status") || str_eq(argv[1], "tree")) {
        rc = show_status();
    } else if (str_eq(argv[1], "diag")) {
        rc = cmd_diag(argc, argv);
    } else if (str_eq(argv[1], "mode") && argc >= 3u) {
        if (!str_eq(argv[2], "auto") && !str_eq(argv[2], "ohci")) {
            puts_s("ERROR: Mode must be 'auto' or 'ohci'.\r\n");
            rc = 2;
        } else {
            int f0 = flush_slot_volume(0u);
            int f1 = flush_slot_volume(1u);
            int f2 = flush_slot_volume(2u);
            if (f0 < 0 || f1 < 0 || f2 < 0) {
                puts_s("ERROR: Aborting mode switch because mounted volume cache flush failed.\r\n");
                rc = 3;
            } else {
                DWORD m = str_eq(argv[2], "ohci") ? 1u : 0u;
                if (!DeviceIoControl(g_drv, IOCTL_USB8089_SET_MODE, &m, 4u, 0, 0u, &ret, 0)) {
                    puts_s("ERROR: IOCTL_USB8089_SET_MODE failed.\r\n");
                    rc = 2;
                } else {
                    Sleep(200u);
                    puts_s("Switched USB mode to: ");
                    puts_s(m ? "Force-OHCI 1.1\r\n" : "Auto EHCI 2.0 + OHCI 1.1\r\n");
                    rc = show_status();
                }
            }
        }
    } else if (str_eq(argv[1], "sync")) {
        if (argc >= 3u) {
            DWORD sl = parse_slot(argv[2]);
            if (sl >= 3u) {
                puts_s("ERROR: Specify slot s, u, or v.\r\n");
                rc = 2;
            } else {
                int fr = flush_slot_volume(sl);
                if (fr < 0)
                    rc = 3;
                else if (fr == FLUSH_VOL_SKIPPED)
                    puts_s("No mounted NT FAT16 volume to flush on slot (empty or FAT32).\r\n");
                else
                    puts_s("Flushed removable USB volume buffers.\r\n");
            }
        } else {
            int f0 = flush_slot_volume(0u);
            int f1 = flush_slot_volume(1u);
            int f2 = flush_slot_volume(2u);
            if (f0 < 0 || f1 < 0 || f2 < 0) {
                rc = 3;
            } else if (f0 == FLUSH_VOL_OK || f1 == FLUSH_VOL_OK || f2 == FLUSH_VOL_OK) {
                puts_s("Flushed removable USB volume buffers.\r\n");
            } else {
                puts_s("No mounted NT FAT16 volumes required flushing.\r\n");
            }
        }
    } else if (str_eq(argv[1], "rescan")) {
        if (!DeviceIoControl(g_drv, IOCTL_USB8089_RESCAN, 0, 0u, 0, 0u, &ret, 0)) {
            puts_s("ERROR: IOCTL_USB8089_RESCAN failed.\r\n");
            rc = 2;
        } else {
            puts_s("USB bus & storage slots rescanned.\r\n");
            rc = show_status();
        }
    } else if (str_eq(argv[1], "eject") && argc >= 3u) {
        DWORD sl = parse_slot(argv[2]);
        if (sl >= 3u) {
            puts_s("ERROR: Specify slot s, u, or v.\r\n");
            rc = 2;
        } else if (flush_slot_volume(sl) < 0) {
            puts_s("ERROR: Aborting eject because volume cache flush failed.\r\n");
            rc = 3;
        } else {
            if (!DeviceIoControl(g_drv, IOCTL_USB8089_EJECT_SLOT, &sl, 4u, 0, 0u, &ret, 0)) {
                puts_s("ERROR: IOCTL_USB8089_EJECT_SLOT failed.\r\n");
                rc = 2;
            } else {
                puts_s("Slot ejected safely (run 'usbctl rescan' after inserting new media).\r\n");
            }
        }
    } else if ((str_eq(argv[1], "ls") || str_eq(argv[1], "dir")) && argc >= 3u) {
        DWORD sl = parse_slot(argv[2]);
        rc = (sl < 3u) ? cmd_ls(sl, (argc >= 4u) ? argv[3] : "/") : 2;
    } else if (str_eq(argv[1], "pull") && argc >= 5u) {
        DWORD sl = parse_slot(argv[2]);
        rc = (sl < 3u) ? cmd_pull(sl, argv[3], argv[4]) : 2;
    } else if (str_eq(argv[1], "push") && argc >= 5u) {
        DWORD sl = parse_slot(argv[3]);
        rc = (sl < 3u) ? cmd_push(argv[2], sl, argv[4]) : 2;
    } else {
        puts_s("Usage:\r\n"
               "  usbctl status                       - Show HCs, USB devices, HID & S:/U:/V: slots\r\n"
               "  usbctl diag [show|clear]            - Show ELF watchdog state & toggle SM712 banner\r\n"
               "  usbctl mode <auto|ohci>             - Switch EHCI+OHCI (480M) vs pure OHCI (12M)\r\n"
               "  usbctl rescan                       - Rescan USB ports & SD card reader\r\n"
               "  usbctl eject <s|u|v>                - Eject slot S:, U:, or V:\r\n"
               "  usbctl ls <s|u|v> [/dir]            - List FAT32/FAT16 directory directly\r\n"
               "  usbctl pull <s|u|v> <rem> <local>   - Copy file from FAT32 USB/SD to local disk\r\n"
               "  usbctl push <local> <s|u|v> <rem>   - Copy local file onto FAT32 USB/SD (strict 8.3 name)\r\n");
        rc = (argc >= 2u && !str_eq(argv[1], "help") && !str_eq(argv[1], "/?")) ? 1 : 0;
    }

    CloseHandle(g_drv);
    ExitProcess((DWORD)rc);
}

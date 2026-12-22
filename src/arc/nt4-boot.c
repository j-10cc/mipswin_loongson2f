/* Standalone Bootloader & Kernel/HAL Patcher for NT 4.0 MIPS on 8089B (NT4-8089B.ELF).
 *   Mode 1 (OS / Phase 2 GUI Setup / Desktop): UP NTOSKRNL.EXE (ts=0x32559b0a) + HAL8089B.DLL
 *   Mode 2 (Text Setup):                       MP NTKRNLMP.EXE (ts=0x32559b0a) + HAL8089B.DLL
 *
 * IMPORTANT: Unlike NT 3.51, NT 4.0 GDI display drivers run inside WIN32K.SYS in kernel mode.
 * nt4_ensure_sm712_display() deploys System32\sm712fb.dll (cached System-RAM shadow + strictly
 * 32-bit `sw` PCI VRAM blitter) and leaves Microsoft's native System32\framebuf.dll untouched
 * so sm712fb.dll can delegate mode/palette/PDEV setup via EngLoadImage(L"framebuf.dll").
 */
#include "pmon-native.h"
#include "pmon-console.h"
#include "arc.h"
#include "fat.h"
#include "file.h"
#include "qemu-ide.h"
#include "../probe/handoff/pmon_handoff.h"
#include "pmon-m0-diag.h"
#include "nt4-kernel-offsets-generated.h"
#include "nt4-sm712fb-generated.h"

#define PMON_SAFE_NOP 0x00200825u
#define NT4_BOOT_TEXT __attribute__((section(".pde.text")))

extern int nt4_arc_main(void);
extern uint32_t m0_boot_mode;
extern uint32_t m3_cache_mode;
extern uint32_t m3_tlb_resume;
extern uint32_t m3_pfn_uncached[2048];
extern void m3_reclaim_pfn_if_unmapped(uint32_t page_frame);
extern void m3_tlb_refill_80000024(void);
extern void nt4_mp_tlb_refill_80000034(void);
extern void m3_tlb_refill_800001c8(void);
extern void m3_tlb_wi_common(void);
extern void m3_tlb_wr_common(void);
extern void m3_hal_sweep_dcache(void);
extern void m3_hal_sweep_icache(void);
extern void nt4_cca2_sweep_icache(void);
extern void nt4_cca2_flush_io_buffers(void);
extern void m3_hal_flush_io_buffers(void);
extern void m3_hal_change_color_page(void);
extern void m3_hal_flush_dcache_page(void);
extern void m0_os_kernel_handoff(void);
extern void m0_setup_kernel_handoff(void);
extern void nt4_2f_dispatch(void);
extern void r14_sync_only(void);
extern void pmon_clean_refill_install(void);
extern void nt4_general_vector(void);
extern void pmon_native_general_restore_k1(void);
extern void pmon_native_general_cause(void);
extern void pmon_native_refill_load_pte(void);
extern void pmon_native_refill_clear_general(void);
extern void pmon_native_refill_clear_nested(void);
extern void nt4_flush_random_tlb(void);
extern void nt4_flush_range_tlb(void);
extern void nt4_hal_processor_idle(void);
extern void nt4_hal_stub_void(void);
extern void nt4_hal_stub_zero(void);
extern void nt4_hal_stub_one(void);
extern void nt4_hal_stub_arg0(void);
extern void nt4_hal_stub_not_supported(void);
extern const uint32_t nt4_btb_jalr_table[];
extern void r14_refill_save_pte(void);
extern void r14_refill_clear_fast(void);
extern void nt4_mp_refill_save_pte(void);
extern void nt4_mp_refill_clear_fast(void);
extern void nt4_clear_large_pages(void);
extern void nt4_pool_kseg0_reclaim_up(void);
extern void nt4_pool_kseg0_reclaim_mp(void);
extern void r14_clean_ip3(void);
extern void pmon_clean_ip3(void);
extern void r17_hal_clean_ip3(void);
extern uint32_t m2_hal_get_bus_data(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t);
extern uint32_t m2_hal_get_bus_data_by_offset(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t, uint32_t);
extern uint32_t m2_hal_set_bus_data(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t);
extern uint32_t m2_hal_set_bus_data_by_offset(uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t, uint32_t);
extern uint32_t m2_hal_translate_bus_address(uint32_t, uint32_t, uint64_t, uint32_t *, uint64_t *);
extern uint32_t m2_hal_get_interrupt_vector(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t *, uint32_t *);
extern uint32_t m2_hal_enable_irq(uint32_t, uint32_t, uint32_t);
extern void m2_hal_disable_irq(uint32_t, uint32_t);
extern void m2_init_cs5536_usb_cache(void);
extern void nt4_up_bugcheck_tramp(void);
extern void nt4_mp_bugcheck_tramp(void);
extern uint32_t m0_bugcheck_resume;
extern void nt4_pre_ioinit_tramp(void);
extern void nt4_phase1_sm712_tramp(void);
extern void pmon_text_query(uint32_t *, uint32_t *, uint32_t *, uint32_t *);
extern void pmon_text_acquire(uint8_t (*)(uint32_t, uint32_t));
extern void pmon_text_set(uint32_t, uint32_t);

static uint32_t arc_boot_status[174];
volatile uint32_t *pmon_native_report(void) { return arc_boot_status; }
uint32_t clean_tlb_slots;
uint32_t r14_large_page_resume;
uint32_t r14_pool_kseg0_resume;
uint32_t r14_nt_base;
uint32_t r14_io_init_system;
uint32_t r14_rtl_append_unicode;
uint32_t r17_hal_irq_resume;
uint32_t nt4_ex_dispatch_target;

static uint32_t m0_tlb_trampolines[10][8] __attribute__((aligned(32)));

static uint32_t peek_word(uint32_t address) { return *(volatile uint32_t *)(uintptr_t)address; }
static bool boot_ram_range(uint32_t address, uint32_t len)
{
    /* Strictly inside usable low RAM [0x80000000, 0x8ff00000), excluding top 1 MiB PMON reserve. */
    return !(address & 3u) && len != 0u &&
           address >= 0x80000000u && address < 0x8ff00000u &&
           len <= (0x8ff00000u - address);
}

void pmon_native_sweep_data(void)
{
    /* Sweep L1 D-cache (64 KiB) FIRST, then L2 (512 KiB) — Red Line #2! */
    for (uint32_t index = 0x80000000u; index < 0x80004000u; index += 32u) {
        __asm__ volatile("cache 1,0(%0)\n\tcache 1,1(%0)\n\tcache 1,2(%0)\n\tcache 1,3(%0)"
                         :: "r"(index) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
    for (uint32_t index = 0x80000000u; index < 0x80020000u; index += 32u) {
        __asm__ volatile("cache 3,0(%0)\n\tcache 3,1(%0)\n\tcache 3,2(%0)\n\tcache 3,3(%0)"
                         :: "r"(index) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
}

void pmon_native_sweep_instruction(void)
{
    for (uint32_t index = 0x80000000u; index < 0x80004000u; index += 32u) {
        __asm__ volatile("cache 0,0(%0)\n\tcache 0,1(%0)\n\tcache 0,2(%0)\n\tcache 0,3(%0)"
                         :: "r"(index) : "memory");
    }
    const uint32_t diag_all = 7u; /* ITLB_CLEAR (4) | BTB_CLEAR (2) | RAS_DISABLE (1) */
    __asm__ volatile("mtc0 %0,$22\n\tsync" :: "r"(diag_all) : "memory");
}

NT4_BOOT_TEXT static void sync_native_code(volatile uint32_t *address, bool two_words)
{
    const bool crosses_line = two_words && ((uintptr_t)address & 31u) == 28u;
    __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)" :: "r"(address) : "memory");
    if (crosses_line)
        __asm__ volatile("cache 0x15,4(%0)\n\tcache 0x17,4(%0)" :: "r"(address) : "memory");
    __asm__ volatile("sync\n\tcache 0x00,0(%0)" :: "r"(address) : "memory");
    if (crosses_line)
        __asm__ volatile("cache 0x00,4(%0)" :: "r"(address) : "memory");
    __asm__ volatile("sync" ::: "memory");
}

NT4_BOOT_TEXT static void set_native_vector(uint32_t address, uint32_t first, uint32_t second)
{
    volatile uint32_t *vector = (volatile uint32_t *)(uintptr_t)address;
    vector[0] = first;
    vector[1] = second;
    sync_native_code(vector, true);
}

static inline uint32_t m0_extract_color(uint32_t color_or_va)
{
    return ((color_or_va >= 16u) ? (color_or_va >> 12) : color_or_va) & 3u;
}

NT4_BOOT_TEXT static void m0_flush_l1_color(uint32_t color)
{
    const uint32_t start = 0x80000000u | ((color & 3u) << 12);
    for (uint32_t va = start; va < start + 4096u; va += 32u) {
        __asm__ volatile(
            "cache 1,0(%0)\n\tcache 1,1(%0)\n\tcache 1,2(%0)\n\tcache 1,3(%0)"
            :: "r"(va) : "memory");
    }
    __asm__ volatile("sync" ::: "memory");
}

NT4_BOOT_TEXT void m0_zero_page(uint32_t new_color, uint32_t old_color, uint32_t page_frame)
{
    const uint32_t physical = page_frame << 12;
    if (m3_cache_mode && page_frame < 0x10000u) {
        const uint32_t pfn_c  = page_frame & 3u;
        const uint32_t oc     = m0_extract_color(old_color);
        const uint32_t nc     = m0_extract_color(new_color);
        const uint32_t is_unc = (m3_pfn_uncached[page_frame >> 5] >> (page_frame & 31u)) & 1u;
        if (!is_unc && oc == pfn_c && nc == pfn_c && page_frame != 0x02ffu) {
            volatile uint32_t *const k0_dst = (volatile uint32_t *)(uintptr_t)(0x80000000u | physical);
            for (unsigned i = 0; i < 4096u / sizeof(*k0_dst); ++i)
                k0_dst[i] = 0;
            __asm__ volatile("sync" ::: "memory");
            return;
        }
        m0_flush_l1_color(oc);
        if (nc != oc)
            m0_flush_l1_color(nc);
        const uint32_t k0_base = 0x80000000u | physical;
        for (uint32_t va = k0_base; va < k0_base + 4096u; va += 32u)
            __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)" :: "r"(va) : "memory");
        __asm__ volatile("sync" ::: "memory");
        if (is_unc)
            m3_reclaim_pfn_if_unmapped(page_frame);
    }
    volatile uint32_t *const dst = (volatile uint32_t *)(uintptr_t)(0xa0000000u | physical);
    for (unsigned i = 0; i < 4096u / sizeof(*dst); ++i)
        dst[i] = 0;
    __asm__ volatile("sync" ::: "memory");
}

NT4_BOOT_TEXT void m0_hal_display_string(const char *text)
{
    if (!text)
        return;
    uint32_t size = 0, written;
    while (size < 4096u && text[size])
        ++size;
    (void)pmon_console_write(1, text, size, &written);
}

NT4_BOOT_TEXT void nt4_boot_puts(const char *text)
{
    m0_hal_display_string(text);
}

NT4_BOOT_TEXT void nt4_boot_hex(const char *prefix, uint32_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    char buf[9];
    if (prefix)
        m0_hal_display_string(prefix);
    for (int i = 0; i < 8; ++i)
        buf[i] = hex[(v >> (28 - i * 4)) & 15u];
    buf[8] = 0;
    m0_hal_display_string(buf);
}

NT4_BOOT_TEXT static void m0_hex(const char *prefix, uint32_t v)
{
    static const char hex[] = "0123456789ABCDEF";
    char buf[10];
    m0_hal_display_string(prefix);
    for (int i = 0; i < 8; ++i)
        buf[i] = hex[(v >> (28 - i * 4)) & 15u];
    buf[8] = ' ';
    buf[9] = 0;
    m0_hal_display_string(buf);
}

NT4_BOOT_TEXT static int m0_fail(const char *tag, uint32_t a, uint32_t b)
{
    if (M0_DIAG->magic == M0_DIAG_MAGIC) {
        M0_DIAG->hal_breadcrumb = 0xfa110000u;
        M0_DIAG->usb_detail     = a;
        M0_DIAG->usb_last_err   = b;
    }
    m0_hal_display_string("\r\nNT4-8089B FAIL ");
    m0_hal_display_string(tag);
    m0_hex(" A=", a);
    m0_hex("B=", b);
    m0_hal_display_string("\r\n");
    return 0;
}

NT4_BOOT_TEXT static void m0_hal_return_to_firmware(uint32_t routine)
{
    uint32_t sr;
    __asm__ volatile("mfc0 %0,$12" : "=r"(sr));
    sr &= ~1u;
    __asm__ volatile("mtc0 %0,$12\n\tnop\n\tnop\n\tnop" :: "r"(sr) : "memory");

    if (routine == 0u || routine == 1u) {
        /* yl2f89_shutdown: set Loongson-2F CPU GPIO0 low and configure as output. */
        *(volatile uint32_t *)(uintptr_t)0xbfe0011cu &= ~0x00000001u;
        __asm__ volatile("sync" ::: "memory");
        *(volatile uint32_t *)(uintptr_t)0xbfe00120u &= ~0x00000001u;
        __asm__ volatile("sync" ::: "memory");
    }

    if (routine == 2u || routine == 3u) {
        /* Lemote Yeeloong 8089B ENE KB3310B EC reset (REG_RESET = 0xF4EC). */
        *(volatile uint8_t *)(uintptr_t)0xbfd00381u = 0xf4u;
        *(volatile uint8_t *)(uintptr_t)0xbfd00382u = 0xecu;
        __asm__ volatile("sync" ::: "memory");
        *(volatile uint8_t *)(uintptr_t)0xbfd00383u = 0x01u;
        __asm__ volatile("sync" ::: "memory");
        /* QEMU fuloong2e fallback: i8042 reset pulse. */
        *(volatile uint8_t *)(uintptr_t)0xbfd00064u = 0xfeu;
        __asm__ volatile("sync" ::: "memory");
    }
    for (;;)
        __asm__ volatile("nop");
}

struct nt_unicode_string { uint16_t length; uint16_t max_length; const uint16_t *buffer; };
struct nt_object_attributes {
    uint32_t length; uint32_t root; const struct nt_unicode_string *name;
    uint32_t attributes; void *sd; void *sqos;
};
struct nt_io_status_block { int32_t status; uint32_t information; };

typedef int32_t (*zw_create_key_fn)(uint32_t *, uint32_t, const struct nt_object_attributes *,
                                    uint32_t, const struct nt_unicode_string *, uint32_t, uint32_t *);
typedef int32_t (*zw_set_value_key_fn)(uint32_t, const struct nt_unicode_string *, uint32_t,
                                       uint32_t, const void *, uint32_t);
typedef int32_t (*zw_query_value_key_fn)(uint32_t, const struct nt_unicode_string *, uint32_t,
                                         void *, uint32_t, uint32_t *);
typedef int32_t (*zw_create_file_fn)(uint32_t *, uint32_t, const struct nt_object_attributes *,
                                     struct nt_io_status_block *, void *, uint32_t, uint32_t,
                                     uint32_t, uint32_t, void *, uint32_t);
typedef int32_t (*zw_open_file_fn)(uint32_t *, uint32_t, const struct nt_object_attributes *,
                                   struct nt_io_status_block *, uint32_t, uint32_t);
typedef int32_t (*zw_read_file_fn)(uint32_t, uint32_t, void *, void *, struct nt_io_status_block *,
                                   void *, uint32_t, const void *, void *);
typedef int32_t (*zw_write_file_fn)(uint32_t, uint32_t, void *, void *, struct nt_io_status_block *,
                                    const void *, uint32_t, const void *, void *);
typedef int32_t (*zw_delete_file_fn)(const struct nt_object_attributes *);
typedef int32_t (*zw_query_info_file_fn)(uint32_t, struct nt_io_status_block *, void *, uint32_t, uint32_t);
typedef int32_t (*zw_set_info_file_fn)(uint32_t, struct nt_io_status_block *, const void *, uint32_t, uint32_t);
typedef int32_t (*zw_close_fn)(uint32_t);
typedef int32_t (*zw_load_driver_fn)(const struct nt_unicode_string *);
typedef uint32_t (*mi_reserve_sys_ptes_fn)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
typedef void (*mi_release_sys_ptes_fn)(uint32_t, uint32_t, uint32_t);

NT4_BOOT_TEXT static inline uint16_t rd_u16_le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

NT4_BOOT_TEXT static inline uint32_t rd_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

NT4_BOOT_TEXT static void init_ustr(struct nt_unicode_string *u, const uint16_t *s, uint16_t chars)
{
    u->length = (uint16_t)(chars * 2u);
    u->max_length = (uint16_t)((chars + 1u) * 2u);
    u->buffer = s;
}

/* NT4-R10 / NT4-F08: Three-state classification for \SystemRoot\System32\sm712fb.dll so
 * sharing conflicts / large-header valid DLLs are NEVER conflated with missing/truncated files,
 * and failed fallback NEVER binds Microsoft's unaligned framebuf.dll onto SM712 PCI VRAM! */
enum sm712fb_state {
    SM712FB_VALID = 0,
    SM712FB_MISSING_OR_CORRUPT = 1,
    SM712FB_INDETERMINATE_LOCKED = 2,
    SM712FB_UNREADABLE = 3,
};

NT4_BOOT_TEXT static enum sm712fb_state nt4_probe_sm712fb_state(uint32_t b, const struct nt_object_attributes *oa_fb)
{
    const zw_open_file_fn ZwOpenFile = (zw_open_file_fn)(uintptr_t)(b + NT4_UP_ZW_OPEN_FILE_RVA);
    const zw_read_file_fn ZwReadFile = (zw_read_file_fn)(uintptr_t)(b + NT4_UP_ZW_READ_FILE_RVA);
    const zw_query_info_file_fn ZwQueryInformationFile =
        (zw_query_info_file_fn)(uintptr_t)(b + NT4_UP_ZW_QUERY_INFO_FILE_RVA);
    const zw_close_fn ZwClose = (zw_close_fn)(uintptr_t)(b + NT4_UP_ZW_CLOSE_RVA);

    struct nt_io_status_block iosb = { 0, 0 };
    uint32_t fh = 0;
    /* SYNCHRONIZE | FILE_READ_ATTRIBUTES | FILE_READ_DATA, Share R|W|D, SYNC_IO_NONALERT | NON_DIR */
    const int32_t ost = ZwOpenFile(&fh, 0x00100081u, oa_fb, &iosb, 7u, 0x60u);
    if (ost < 0) {
        const uint32_t uost = (uint32_t)ost;
        if (uost == 0xC0000034u /* OBJECT_NAME_NOT_FOUND */ ||
            uost == 0xC000003Au /* OBJECT_PATH_NOT_FOUND */ ||
            uost == 0xC000000Fu /* NO_SUCH_FILE */ ||
            uost == 0xC0000056u /* DELETE_PENDING */)
            return SM712FB_MISSING_OR_CORRUPT;
        if (uost == 0xC0000043u /* SHARING_VIOLATION */ ||
            uost == 0xC0000022u /* ACCESS_DENIED */)
            return SM712FB_INDETERMINATE_LOCKED;
        return SM712FB_UNREADABLE;
    }

    uint32_t std_info[6] __attribute__((aligned(8))) = { 0 };
    uint8_t hdr[1024] __attribute__((aligned(4)));
    const uint32_t zero_off[2] __attribute__((aligned(8))) = { 0u, 0u };
    enum sm712fb_state res = SM712FB_UNREADABLE;

    if (ZwQueryInformationFile(fh, &iosb, std_info, sizeof(std_info), 5u /* FileStandardInformation */) >= 0 &&
        iosb.status >= 0) {
        if ((std_info[5] & 0x0000ffffu) != 0u) {
            res = SM712FB_MISSING_OR_CORRUPT;
        } else if (std_info[3] != 0u || std_info[2] > 0x01000000u) {
            res = SM712FB_INDETERMINATE_LOCKED;
        } else if (std_info[2] < 1024u) {
            res = SM712FB_MISSING_OR_CORRUPT;
        } else {
            const uint32_t eof_bytes = std_info[2];
            iosb.status = -1;
            iosb.information = 0u;
            if (ZwReadFile(fh, 0, 0, 0, &iosb, hdr, sizeof(hdr), zero_off, 0) >= 0 &&
                iosb.status >= 0 && iosb.information == sizeof(hdr)) {
                if (hdr[0] != 'M' || hdr[1] != 'Z') {
                    res = SM712FB_MISSING_OR_CORRUPT;
                } else {
                    const uint32_t pe_off = rd_u32_le(hdr + 0x3cu);
                    if (pe_off < 0x40u) {
                        res = SM712FB_MISSING_OR_CORRUPT;
                    } else if (pe_off + 24u > sizeof(hdr)) {
                        res = (eof_bytes >= pe_off + 256u) ? SM712FB_INDETERMINATE_LOCKED : SM712FB_MISSING_OR_CORRUPT;
                    } else if (rd_u32_le(hdr + pe_off) != 0x00004550u ||
                               rd_u16_le(hdr + pe_off + 4u) != 0x0166u) {
                        res = SM712FB_MISSING_OR_CORRUPT;
                    } else {
                        const uint32_t nsec = rd_u16_le(hdr + pe_off + 6u);
                        const uint32_t optsz = rd_u16_le(hdr + pe_off + 20u);
                        const uint32_t sh_base = pe_off + 24u + optsz;
                        if (nsec == 0u || nsec > 32u) {
                            res = SM712FB_MISSING_OR_CORRUPT;
                        } else if (sh_base + nsec * 40u > sizeof(hdr)) {
                            res = (eof_bytes >= sh_base + nsec * 40u)
                                  ? SM712FB_INDETERMINATE_LOCKED : SM712FB_MISSING_OR_CORRUPT;
                        } else {
                            uint32_t min_end = sh_base + nsec * 40u;
                            for (uint32_t i = 0; i < nsec; ++i) {
                                const uint32_t s_off = sh_base + i * 40u;
                                const uint32_t raw_sz = rd_u32_le(hdr + s_off + 16u);
                                const uint32_t raw_ptr = rd_u32_le(hdr + s_off + 20u);
                                if (raw_sz > 0u && raw_ptr + raw_sz > min_end)
                                    min_end = raw_ptr + raw_sz;
                            }
                            res = (eof_bytes >= min_end) ? SM712FB_VALID : SM712FB_MISSING_OR_CORRUPT;
                        }
                    }
                }
            }
        }
    }
    (void)ZwClose(fh);
    return res;
}

/* NT4-R10 / NT4-F08: Deploys embedded sm712fb.dll ONLY when proven missing or truncated.
 * Preserves existing files on sharing conflict / large header, and returns false if unusable. */
NT4_BOOT_TEXT static bool nt4_ensure_sm712fb_file(uint32_t b)
{
    static const uint16_t w_sm712fb_path[] = u"\\SystemRoot\\System32\\sm712fb.dll";
    static const uint16_t w_sm712fb_tmp[]  = u"\\SystemRoot\\System32\\sm712fb.tmp";

    struct nt_unicode_string u_fb, u_tmp;
    init_ustr(&u_fb, w_sm712fb_path, (uint16_t)(sizeof(w_sm712fb_path) / 2u - 1u));
    init_ustr(&u_tmp, w_sm712fb_tmp, (uint16_t)(sizeof(w_sm712fb_tmp) / 2u - 1u));
    struct nt_object_attributes oa_fb  = { sizeof(oa_fb),  0, &u_fb,  0x40u, 0, 0 };
    struct nt_object_attributes oa_tmp = { sizeof(oa_tmp), 0, &u_tmp, 0x40u, 0, 0 };

    const enum sm712fb_state st0 = nt4_probe_sm712fb_state(b, &oa_fb);
    if (st0 == SM712FB_VALID || st0 == SM712FB_INDETERMINATE_LOCKED)
        return true;
    if (st0 == SM712FB_UNREADABLE)
        return false;

    const zw_create_file_fn ZwCreateFile = (zw_create_file_fn)(uintptr_t)(b + NT4_UP_ZW_CREATE_FILE_RVA);
    const zw_write_file_fn ZwWriteFile = (zw_write_file_fn)(uintptr_t)(b + NT4_UP_ZW_WRITE_FILE_RVA);
    const zw_delete_file_fn ZwDeleteFile = (zw_delete_file_fn)(uintptr_t)(b + NT4_UP_ZW_DELETE_FILE_RVA);
    const zw_set_info_file_fn ZwSetInformationFile =
        (zw_set_info_file_fn)(uintptr_t)(b + NT4_UP_ZW_SET_INFO_FILE_RVA);
    const zw_close_fn ZwClose = (zw_close_fn)(uintptr_t)(b + NT4_UP_ZW_CLOSE_RVA);

    (void)ZwDeleteFile(&oa_tmp);

    struct nt_io_status_block iosb = { -1, 0 };
    uint32_t th = 0;
    /* GENERIC_WRITE | DELETE | SYNCHRONIZE (0x40110000), FILE_CREATE (2), SYNC_IO_NONALERT|NON_DIR */
    if (ZwCreateFile(&th, 0x40110000u, &oa_tmp, &iosb, 0, 0x80u, 0u, 2u, 0x60u, 0, 0) < 0)
        return false;

    const uint32_t want_len = (uint32_t)sizeof(nt4_sm712fb_dll);
    const uint32_t zero_off[2] __attribute__((aligned(8))) = { 0u, 0u };
    iosb.status = -1;
    iosb.information = 0u;
    const int32_t wst = ZwWriteFile(th, 0, 0, 0, &iosb, nt4_sm712fb_dll, want_len, zero_off, 0);
    if (wst < 0 || iosb.status < 0 || iosb.information != want_len) {
        (void)ZwClose(th);
        (void)ZwDeleteFile(&oa_tmp);
        return false;
    }

    struct {
        uint8_t  replace_if_exists;
        uint8_t  pad[3];
        uint32_t root_dir;
        uint32_t name_bytes;
        uint16_t name[40];
    } ren;
    ren.replace_if_exists = 1u;
    ren.pad[0] = 0u; ren.pad[1] = 0u; ren.pad[2] = 0u;
    ren.root_dir = 0u;
    const uint32_t path_chars = (uint32_t)(sizeof(w_sm712fb_path) / 2u - 1u);
    ren.name_bytes = path_chars * 2u;
    for (uint32_t i = 0; i < path_chars; ++i)
        ren.name[i] = w_sm712fb_path[i];

    iosb.status = -1;
    const int32_t rst = ZwSetInformationFile(th, &iosb, &ren, 12u + ren.name_bytes, 10u /* FileRenameInformation */);
    (void)ZwClose(th);
    if (rst < 0 || iosb.status < 0) {
        (void)ZwDeleteFile(&oa_tmp);
        return false;
    }
    return nt4_probe_sm712fb_state(b, &oa_fb) == SM712FB_VALID;
}

/* Carves out any top-of-SystemPteSpace virtual addresses >= 0xFB800000 before IoInitSystem loads
 * drivers, ensuring ALL KSEG2 kernel drivers (NPFS.SYS, NDIS.SYS, WIN32K.SYS, SM712.SYS, etc.)
 * land in 0xF6C00000..0xFB7FFFFF where (VA & 0x1FFFFFFF) is strictly inside Bonito64's safe PCI
 * Memory Window (0x10000000..0x1BFFFFFF, with an 8 MiB guard margin below 0xFC000000) and NEVER
 * aliases the 0x1C000000..0x1FBFFFFF Local-IO dead zone that hard-locks Loongson-2F's BIU! */
NT4_BOOT_TEXT static void nt4_vacate_kseg2_dead_zone(void)
{
    const uint32_t b = r14_nt_base;
    const mi_reserve_sys_ptes_fn MiReserveSystemPtes =
        (mi_reserve_sys_ptes_fn)(uintptr_t)(b + NT4_UP_MI_RESERVE_PTES_RVA);
    const mi_release_sys_ptes_fn MiReleaseSystemPtes =
        (mi_release_sys_ptes_fn)(uintptr_t)(b + NT4_UP_MI_RELEASE_PTES_RVA);

    const uint32_t cutoff_va = 0xfb800000u;
    const uint32_t chunk_ptes = 256u; /* 1 MiB (> 16 PTEs: bypasses lookaside bins) */

    for (unsigned i = 0; i < 96u; ++i) {
        const uint32_t pte = MiReserveSystemPtes(chunk_ptes, 0u, 0u, 0u, 0u);
        if (!pte)
            break;
        const uint32_t va = pte << 10;
        if (va >= cutoff_va) {
            /* Keep sealed permanently (zero physical RAM used; PTEs remain invalid). */
            continue;
        }
        /* Crossed below cutoff_va: merge probe back onto cluster top, then seal exact remainder. */
        MiReleaseSystemPtes(pte, chunk_ptes, 0u);
        const uint32_t top_va = va + (chunk_ptes << 12);
        if (top_va > cutoff_va) {
            uint32_t rem = (top_va - cutoff_va) >> 12;
            if (rem < 17u)
                rem = 17u;
            (void)MiReserveSystemPtes(rem, 0u, 0u, 0u, 0u);
        }
        break;
    }
}

/* Writes Yeeloong 8089B hardware service parameters into CurrentControlSet:
 *   1. Services\i8042prt\Parameters\EnableWheelDetection = 0 (prevents NT 4.0's new
 *      IntelliMouse 0xF3 200/100/80 + 0xF2 knock from putting KB3310B/Sentelic FSP
 *      touchpad into 4-byte/command mode before IoInitSystem loads i8042prt.sys).
 *   2. Services\sm712 + Device0 pointing to System32\sm712fb.dll (cached System-RAM shadow +
 *      32-bit `sw`-only VRAM blitter, eliminating 64-bit/unaligned PCI MMIO bus lockups). */
NT4_BOOT_TEXT static void nt4_apply_8089b_registry_fixes(bool load_sm712_now)
{
    const uint32_t b = r14_nt_base;
    const zw_create_key_fn ZwCreateKey = (zw_create_key_fn)(uintptr_t)(b + NT4_UP_ZW_CREATE_KEY_RVA);
    const zw_set_value_key_fn ZwSetValueKey = (zw_set_value_key_fn)(uintptr_t)(b + NT4_UP_ZW_SET_VALUE_KEY_RVA);
    const zw_query_value_key_fn ZwQueryValueKey = (zw_query_value_key_fn)(uintptr_t)(b + NT4_UP_ZW_QUERY_VALUE_KEY_RVA);
    const zw_close_fn ZwClose = (zw_close_fn)(uintptr_t)(b + NT4_UP_ZW_CLOSE_RVA);
    const zw_load_driver_fn ZwLoadDriver = (zw_load_driver_fn)(uintptr_t)(b + NT4_UP_ZW_LOAD_DRIVER_RVA);

    static const uint16_t w_i8042_path[] = u"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\i8042prt";
    static const uint16_t w_params[] = u"Parameters";
    static const uint16_t w_wheel[] = u"EnableWheelDetection";

    static const uint16_t w_svc_path[] = u"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\sm712";
    static const uint16_t w_dev0[] = u"Device0";
    static const uint16_t w_type[] = u"Type";
    static const uint16_t w_start[] = u"Start";
    static const uint16_t w_err[] = u"ErrorControl";
    static const uint16_t w_group[] = u"Group";
    static const uint16_t w_video[] = u"Video";
    static const uint16_t w_vgac[] = u"VgaCompatible";
    static const uint16_t w_idd[] = u"InstalledDisplayDrivers";
    static const uint16_t w_def_x[] = u"DefaultSettings.XResolution";
    static const uint16_t w_def_y[] = u"DefaultSettings.YResolution";
    static const uint16_t w_def_bpp[] = u"DefaultSettings.BitsPerPel";
    static const uint16_t w_def_hz[] = u"DefaultSettings.VRefresh";
    static const uint16_t w_fb_multi[] = { 's','m','7','1','2','f','b',0,0 };
    static const uint16_t w_vmap_path[] = u"\\Registry\\Machine\\Hardware\\DeviceMap\\Video";
    static const uint16_t w_vid0_name[] = u"\\Device\\Video0";
    static const uint16_t w_vid1_name[] = u"\\Device\\Video1";

    uint32_t one = 1u, zero = 0u, disp = 0;

    if (!load_sm712_now) {
        struct nt_unicode_string u_i8042;
        init_ustr(&u_i8042, w_i8042_path, (uint16_t)(sizeof(w_i8042_path) / 2u - 1u));
        struct nt_object_attributes oa_i8042 = { sizeof(oa_i8042), 0, &u_i8042, 0x40u, 0, 0 };
        uint32_t i8h = 0;
        if (ZwCreateKey(&i8h, 0x000f003fu, &oa_i8042, 0, 0, 0, &disp) >= 0) {
            struct nt_unicode_string u_par;
            init_ustr(&u_par, w_params, 10);
            struct nt_object_attributes oa_par = { sizeof(oa_par), i8h, &u_par, 0x40u, 0, 0 };
            uint32_t ph = 0;
            if (ZwCreateKey(&ph, 0x000f003fu, &oa_par, 0, 0, 0, &disp) >= 0) {
                struct nt_unicode_string vn_w;
                init_ustr(&vn_w, w_wheel, 20);
                (void)ZwSetValueKey(ph, &vn_w, 0, 4u, &zero, 4u);
                (void)ZwClose(ph);
            }
            (void)ZwClose(i8h);
        }
    }

    bool fb_ready = true;
    if (load_sm712_now)
        fb_ready = nt4_ensure_sm712fb_file(b);

    struct nt_unicode_string u_svc;
    init_ustr(&u_svc, w_svc_path, (uint16_t)(sizeof(w_svc_path) / 2u - 1u));
    struct nt_object_attributes oa_svc = { sizeof(oa_svc), 0, &u_svc, 0x40u, 0, 0 };
    uint32_t kh = 0;
    if (ZwCreateKey(&kh, 0x000f003fu, &oa_svc, 0, 0, 0, &disp) >= 0) {
        uint32_t xres = 1024u, yres = 600u, bpp = 16u, hz = 60u;
        struct nt_unicode_string vn;
        struct nt_unicode_string u_d0;
        init_ustr(&u_d0, w_dev0, 7);
        struct nt_object_attributes oa_d0 = { sizeof(oa_d0), kh, &u_d0, 0x40u, 0, 0 };
        uint32_t d0h = 0;

        if (!load_sm712_now) {
            /* Pre-IoInit: seed sm712 service defaults ONLY if Device0\InstalledDisplayDrivers is absent. */
            bool has_idd = false;
            if (ZwCreateKey(&d0h, 0x000f003fu, &oa_d0, 0, 0, 0, &disp) >= 0) {
                uint8_t qbuf[64] __attribute__((aligned(4)));
                uint32_t res_len = 0u;
                init_ustr(&vn, w_idd, 23);
                if (ZwQueryValueKey(d0h, &vn, 2u /* KeyValuePartialInformation */, qbuf, sizeof(qbuf), &res_len) >= 0 &&
                    res_len >= 16u)
                    has_idd = true;
                if (!has_idd) {
                    init_ustr(&vn, w_vgac, 13);    (void)ZwSetValueKey(d0h, &vn, 0, 4u, &zero, 4u);
                    init_ustr(&vn, w_idd, 23);     (void)ZwSetValueKey(d0h, &vn, 0, 7u, w_fb_multi, sizeof(w_fb_multi));
                    init_ustr(&vn, w_def_x, 27);   (void)ZwSetValueKey(d0h, &vn, 0, 4u, &xres, 4u);
                    init_ustr(&vn, w_def_y, 27);   (void)ZwSetValueKey(d0h, &vn, 0, 4u, &yres, 4u);
                    init_ustr(&vn, w_def_bpp, 26); (void)ZwSetValueKey(d0h, &vn, 0, 4u, &bpp, 4u);
                    init_ustr(&vn, w_def_hz, 24);  (void)ZwSetValueKey(d0h, &vn, 0, 4u, &hz, 4u);
                }
                (void)ZwClose(d0h);
            }
            if (!has_idd) {
                init_ustr(&vn, w_type, 4);  (void)ZwSetValueKey(kh, &vn, 0, 4u, &one, 4u);
                init_ustr(&vn, w_start, 5); (void)ZwSetValueKey(kh, &vn, 0, 4u, &one, 4u);
                init_ustr(&vn, w_err, 12);  (void)ZwSetValueKey(kh, &vn, 0, 4u, &zero, 4u);
                init_ustr(&vn, w_group, 5); (void)ZwSetValueKey(kh, &vn, 0, 1u, w_video, sizeof(w_video));
            }
        } else if (ZwCreateKey(&d0h, 0x000f003fu, &oa_d0, 0, 0, 0, &disp) >= 0) {
            if (fb_ready) {
                init_ustr(&vn, w_idd, 23);
                (void)ZwSetValueKey(d0h, &vn, 0, 7u, w_fb_multi, sizeof(w_fb_multi));
            }
            (void)ZwClose(d0h);
        }
        (void)ZwClose(kh);
    }

    if (load_sm712_now) {
        if (fb_ready) {
            (void)ZwLoadDriver(&u_svc);
        } else {
            /* NT4-F08: NEVER point SM712 at Microsoft's raw framebuf.dll (which lacks our cached
             * shadow surface and performs unaligned/64-bit accesses onto Loongson-2F PCI VRAM).
             * Instead, if SM712 was already registered as \Device\Video0 alongside VgaSave at
             * \Device\Video1, redirect \Device\Video0 to VgaSave so WIN32K falls back to VGA! */
            struct nt_unicode_string u_vm;
            init_ustr(&u_vm, w_vmap_path, (uint16_t)(sizeof(w_vmap_path) / 2u - 1u));
            struct nt_object_attributes oa_vm = { sizeof(oa_vm), 0, &u_vm, 0x40u, 0, 0 };
            uint32_t vmh = 0;
            if (ZwCreateKey(&vmh, 0x000f003fu, &oa_vm, 0, 0, 0, &disp) >= 0) {
                uint8_t qv1[192] __attribute__((aligned(4)));
                uint32_t rv1 = 0u;
                struct nt_unicode_string uv0, uv1;
                init_ustr(&uv0, w_vid0_name, 14);
                init_ustr(&uv1, w_vid1_name, 14);
                if (ZwQueryValueKey(vmh, &uv1, 2u, qv1, sizeof(qv1), &rv1) >= 0 && rv1 > 16u) {
                    const uint32_t vtype = rd_u32_le(qv1 + 4u);
                    const uint32_t vlen  = rd_u32_le(qv1 + 8u);
                    if (vtype == 1u && vlen > 2u && 12u + vlen <= rv1)
                        (void)ZwSetValueKey(vmh, &uv0, 0, 1u, qv1 + 12u, vlen);
                }
                (void)ZwClose(vmh);
            }
        }
    }
}

NT4_BOOT_TEXT void nt4_configure_pre_ioinit_registry(void)
{
    static uint32_t pre_ran;
    if (pre_ran)
        return;
    pre_ran = 1u;
    nt4_vacate_kseg2_dead_zone();
    nt4_apply_8089b_registry_fixes(false);
}

NT4_BOOT_TEXT void nt4_ensure_sm712_display(void)
{
    static uint32_t ran;
    if (ran)
        return;
    ran = 1u;
    nt4_apply_8089b_registry_fixes(true);
}

NT4_BOOT_TEXT static uint32_t emit_tlb_trampoline(unsigned slot, uint32_t op_word, uint32_t resume_va)
{
    volatile uint32_t *t = m0_tlb_trampolines[slot];
    const uint32_t slot_addr = (uint32_t)(uintptr_t)&m3_tlb_resume;
    const uint32_t slot_hi = (slot_addr + 0x8000u) >> 16;
    const uint32_t slot_lo = slot_addr & 0xffffu;
    const uint32_t target = (op_word == 0x42000006u)
        ? (uint32_t)(uintptr_t)m3_tlb_wr_common
        : (uint32_t)(uintptr_t)m3_tlb_wi_common;
    t[0] = 0x3c1a0000u | (slot_hi & 0xffffu);
    t[1] = 0x3c1b0000u | ((resume_va >> 16) & 0xffffu);
    t[2] = 0x377b0000u | (resume_va & 0xffffu);
    t[3] = 0xaf5b0000u | slot_lo;
    t[4] = 0x08000000u | ((target >> 2) & 0x03ffffffu);
    t[5] = PMON_SAFE_NOP;
    for (uint32_t a = (uintptr_t)t; a < (uintptr_t)(t + 6); a += 32u)
        __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)\n\tsync\n\tcache 0x00,0(%0)" :: "r"(a) : "memory");
    __asm__ volatile("sync" ::: "memory");
    return (uint32_t)(uintptr_t)t;
}

NT4_BOOT_TEXT static __attribute__((noipa)) uint32_t pmon_native_tlb_high_index(void)
{
    uint32_t wired;
    __asm__ volatile("mfc0 %0,$6\n\tnop" : "=r"(wired));
    uint32_t highest = 0;
    for (unsigned attempt = 0; attempt < 128u; ++attempt) {
        uint32_t random;
        __asm__ volatile("mtc0 %1,$6\n\tnop\n\tnop\n\tmfc0 %0,$1"
                         : "=r"(random) : "r"(wired) : "memory");
        random &= 63u;
        if (random > highest)
            highest = random;
        if (highest >= 48u)
            break;
    }
    return highest;
}

NT4_BOOT_TEXT int pmon_native_choose_hal_refill(void)
{
    if (peek_word(0x8000020cu) != 0x401b8800u)
        return m0_fail("H20C", peek_word(0x8000020cu), 0x401b8800u);

    const bool is_up = (m0_boot_mode == 1u);
    const struct {
        uint32_t address;
        void (*target)(void);
        uint32_t first, second;
    } refills[10] = {
        {is_up ? 0x80000024u : 0x80000034u,
         is_up ? m3_tlb_refill_80000024 : nt4_mp_tlb_refill_80000034, 0x42000006u, 0},
        {0x800001c8u, m3_tlb_refill_800001c8, 0x42000006u, 0},
        {is_up ? 0x8000000cu : 0x8000001cu,
         is_up ? r14_refill_save_pte : nt4_mp_refill_save_pte, 0x409ae000u, 0x8f5b0000u},
        {0x800001f0u, pmon_native_refill_load_pte, 0x401ae000u, 0x001bdd82u},
        {is_up ? 0x8000002cu : 0x8000003cu,
         is_up ? r14_refill_clear_fast : nt4_mp_refill_clear_fast, 0, 0x4080e000u},
        {0x800001d0u, pmon_native_refill_clear_nested, 0, 0x4080e000u},
        {0x80000180u, nt4_general_vector, 0x401a6800u, 0x409b8800u},
        {0x80000204u, pmon_native_general_restore_k1, 0x101a0002u, 0},
        {0x80000210u, pmon_native_refill_clear_general, 0x401a7000u, 0x4080e000u},
        {0x80000234u, pmon_native_general_cause, 0x400f6800u, 0x40986000u},
    };
    for (unsigned i = 0; i < 10u; ++i) {
        const volatile uint32_t *site = (const volatile uint32_t *)(uintptr_t)refills[i].address;
        if (site[0] != refills[i].first ||
            (site[1] != refills[i].second &&
             !(refills[i].second == 0u && site[1] == PMON_SAFE_NOP)))
            return m0_fail("HREF", refills[i].address, site[0]);
    }
    for (unsigned i = 0; i < 10u; ++i) {
        set_native_vector(refills[i].address,
                          0x08000000u | (((uintptr_t)refills[i].target >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    }
    /* Sanitize any remaining raw 0x00000000 branch/jump delay slots inside live 0x80000000..0x800002d8. */
    for (uint32_t va = 0x80000000u; va < 0x800002d8u; va += 4u) {
        volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)va;
        const uint32_t w0 = p[0];
        const uint32_t op = w0 >> 26;
        const uint32_t rs = (w0 >> 21) & 31u;
        const uint32_t rt = (w0 >> 16) & 31u;
        const uint32_t fn = w0 & 63u;
        const bool has_delay =
            (op >= 2u && op <= 7u) || (op >= 20u && op <= 23u) ||
            (op == 1u && (rt <= 3u || (rt >= 16u && rt <= 19u))) ||
            (op == 0u && rs != 0u && ((fn == 8u && (w0 & 0x001fffffu) == 8u) ||
                                      (fn == 9u && (w0 & 0x001f07ffu) == 9u)));
        if (has_delay && p[1] == 0u) {
            p[1] = PMON_SAFE_NOP;
            sync_native_code(&p[1], false);
        }
    }
    return 1;
}

NT4_BOOT_TEXT static bool is_mips_delay_carrier(uint32_t w0)
{
    const uint32_t op = w0 >> 26;
    const uint32_t rs = (w0 >> 21) & 31u;
    const uint32_t rt = (w0 >> 16) & 31u;
    const uint32_t fn = w0 & 63u;
    if ((op >= 2u && op <= 7u) || (op >= 20u && op <= 23u))
        return true;
    if (op == 1u && (rt <= 3u || (rt >= 16u && rt <= 19u)))
        return true;
    if (op == 0u && rs != 0u) {
        if (fn == 8u && (w0 & 0x001fffffu) == 8u)
            return true;
        if (fn == 9u && (w0 & 0x001f07ffu) == 9u)
            return true;
    }
    if (op == 17u && rs == 8u && (rt & 0x1cu) == 0u)
        return true;
    return false;
}

NT4_BOOT_TEXT static bool is_in_skip_range(uint32_t rva, uint32_t s1, uint32_t s2, uint32_t s3)
{
    return (s1 && rva + 0x40u >= s1 && rva < s1 + 0x200u) ||
           (s2 && rva + 0x40u >= s2 && rva < s2 + 0x200u) ||
           (s3 && rva + 0x40u >= s3 && rva < s3 + 0x200u);
}

/* Minimal-intrusion Loongson-2F .pdata sanitizer (verified clean on real 8089B in 687feb16):
 *   - Operates ONLY on .pdata function code ranges where ins[1] == 0x00000000 (never touches
 *     merged .rdata tables, never wraps jr $ra / jr $rs, and never disturbs RtlVirtualUnwind
 *     or RtlRestoreContext).
 *   - Wraps `jalr $ra, $rs; 0` (rs in 2..25 or 30) to `jal nt4_btb_jalr_r<rs>; PMON_SAFE_NOP`
 *     so KSEG0 -> WIN32K/KSEG2 indirect calls clear the 16-entry BTB before dispatch.
 *   - Replaces raw `0x00000000` branch delay slots and `mtc0 $rt, $12` hazard NOPs with PMON_SAFE_NOP. */
NT4_BOOT_TEXT static void sanitize_pe_pdata(uint32_t base, uint32_t img_size, uint32_t skip_rva1,
                                            uint32_t skip_rva2, uint32_t skip_rva3, bool wrap_jalr)
{
    if (!boot_ram_range(base, img_size) || img_size < 0x1000u)
        return;
    const uint32_t pe_off = peek_word(base + 0x3cu);
    if (pe_off < 0x40u || pe_off > 0x200u || (pe_off & 3u) || pe_off + 24u + 128u > img_size)
        return;
    const uint32_t img_base = peek_word(base + pe_off + 24u + 28u);
    const uint32_t exc_rva  = peek_word(base + pe_off + 24u + 120u);
    const uint32_t exc_sz   = peek_word(base + pe_off + 24u + 124u);
    if (!exc_rva || !exc_sz || (exc_rva & 3u) || exc_sz > 0x40000u || exc_rva >= img_size || exc_sz > img_size - exc_rva)
        return;

    const uint32_t jalr_base = (uint32_t)(uintptr_t)nt4_btb_jalr_table;

    for (uint32_t pos = 0; pos + 20u <= exc_sz; pos += 20u) {
        uint32_t bva = peek_word(base + exc_rva + pos);
        uint32_t eva = peek_word(base + exc_rva + pos + 4u);
        if (!bva || eva <= bva || (bva & 3u) || (eva & 3u))
            continue;
        if (bva >= base && eva >= base && eva - base <= img_size) {
            /* Relocated to runtime KSEG0 base. */
        } else if (bva >= img_base && eva >= img_base && eva - img_base <= img_size) {
            bva = base + (bva - img_base);
            eva = base + (eva - img_base);
        } else {
            continue;
        }

        for (uint32_t va = bva; va + 4u < eva; va += 4u) {
            if (is_in_skip_range(va - base, skip_rva1, skip_rva2, skip_rva3))
                continue;
            volatile uint32_t *ins = (volatile uint32_t *)(uintptr_t)va;
            const uint32_t w0 = ins[0];
            if (ins[1] != 0u)
                continue;
            if (wrap_jalr && (w0 & 0xfc1fffffu) == 0x0000f809u) {
                const uint32_t rs = (w0 >> 21) & 31u;
                if ((rs >= 2u && rs <= 25u) || rs == 30u) {
                    const uint32_t stub = jalr_base + (rs - 2u) * 32u;
                    set_native_vector(va, 0x0c000000u | ((stub >> 2) & 0x03ffffffu), PMON_SAFE_NOP);
                    continue;
                }
            }
            if (is_mips_delay_carrier(w0)) {
                ins[1] = PMON_SAFE_NOP;
                sync_native_code(&ins[1], false);
            } else if ((w0 & 0xffe0ffffu) == 0x40806000u) {
                for (uint32_t k = va + 4u; k < eva; k += 4u) {
                    volatile uint32_t *np = (volatile uint32_t *)(uintptr_t)k;
                    if (*np != 0u)
                        break;
                    *np = PMON_SAFE_NOP;
                    sync_native_code(np, false);
                }
            }
        }
    }
}

NT4_BOOT_TEXT static void hook_common_hal(uint32_t hal_base)
{
    const uint32_t sync_jump = 0x08000000u | (((uintptr_t)r14_sync_only >> 2) & 0x03ffffffu);
    const uint32_t stub_void = 0x08000000u | (((uintptr_t)nt4_hal_stub_void >> 2) & 0x03ffffffu);
    const uint32_t stub_zero = 0x08000000u | (((uintptr_t)nt4_hal_stub_zero >> 2) & 0x03ffffffu);
    const uint32_t stub_one  = 0x08000000u | (((uintptr_t)nt4_hal_stub_one >> 2) & 0x03ffffffu);
    const uint32_t stub_arg0 = 0x08000000u | (((uintptr_t)nt4_hal_stub_arg0 >> 2) & 0x03ffffffu);
    const uint32_t stub_nsup = 0x08000000u | (((uintptr_t)nt4_hal_stub_not_supported >> 2) & 0x03ffffffu);

    set_native_vector(hal_base + 0x2d4u,
                      0x0c000000u | (((uintptr_t)pmon_clean_refill_install >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    /* Hook HalProcessorIdle (+0x03f8) in both modes to eliminate raw 0x00000000 spin & BTB hazard. */
    set_native_vector(hal_base + 0x3f8u,
                      0x08000000u | (((uintptr_t)nt4_hal_processor_idle >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);

    if (m3_cache_mode) {
        set_native_vector(hal_base + 0x514u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_dcache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x538u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_icache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x55cu,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_dcache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x564u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_icache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x56cu,
                          0x08000000u | (((uintptr_t)m3_hal_change_color_page >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x590u,
                          0x08000000u | (((uintptr_t)m3_hal_flush_io_buffers >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d60u,
                          0x08000000u | (((uintptr_t)m3_hal_flush_dcache_page >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d78u,
                          0x08000000u | (((uintptr_t)m3_hal_flush_dcache_page >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d80u,
                          0x08000000u | (((uintptr_t)m3_hal_sweep_icache >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    } else {
        const uint32_t cca2_icache = 0x08000000u | (((uintptr_t)nt4_cca2_sweep_icache >> 2) & 0x03ffffffu);
        const uint32_t cca2_iobuf  = 0x08000000u | (((uintptr_t)nt4_cca2_flush_io_buffers >> 2) & 0x03ffffffu);
        set_native_vector(hal_base + 0x514u, sync_jump, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x538u, cca2_icache, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x55cu, sync_jump, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x564u, cca2_icache, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x56cu, cca2_icache, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x590u, cca2_iobuf, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d60u, sync_jump, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d78u, sync_jump, PMON_SAFE_NOP);
        set_native_vector(hal_base + 0x1d80u, cca2_icache, PMON_SAFE_NOP);
    }

    /* Replace ALL remaining HAL8089B.DLL 0x1d30..0x1df0 trap stubs (eliminating `0x1df0: b . ; 0`). */
    set_native_vector(hal_base + 0x1d30u, stub_nsup, PMON_SAFE_NOP); /* HalAllocateAdapterChannel */
    set_native_vector(hal_base + 0x1d38u, stub_zero, PMON_SAFE_NOP); /* HalAllocateCommonBuffer */
    set_native_vector(hal_base + 0x1d40u, stub_zero, PMON_SAFE_NOP); /* HalAllocateCrashDumpRegisters */
    set_native_vector(hal_base + 0x1d48u, stub_nsup, PMON_SAFE_NOP); /* HalAssignSlotResources */
    set_native_vector(hal_base + 0x1d50u, stub_zero, PMON_SAFE_NOP); /* HalCallBios -> FALSE */
    set_native_vector(hal_base + 0x1d58u, stub_one,  PMON_SAFE_NOP); /* HalFlushCommonBuffer -> TRUE */
    set_native_vector(hal_base + 0x1d68u, stub_void, PMON_SAFE_NOP); /* HalFreeCommonBuffer */
    set_native_vector(hal_base + 0x1d70u, stub_zero, PMON_SAFE_NOP); /* HalGetAdapter -> NULL */
    set_native_vector(hal_base + 0x1d88u, stub_zero, PMON_SAFE_NOP); /* HalReadDmaCounter -> 0 */
    set_native_vector(hal_base + 0x1d90u, stub_void, PMON_SAFE_NOP); /* HalRequestIpi */
    set_native_vector(hal_base + 0x1da0u, stub_arg0, PMON_SAFE_NOP); /* HalSetProfileInterval */
    set_native_vector(hal_base + 0x1da8u, stub_void, PMON_SAFE_NOP); /* HalStartProfileInterrupt */
    set_native_vector(hal_base + 0x1db0u, stub_void, PMON_SAFE_NOP); /* HalStopProfileInterrupt */
    set_native_vector(hal_base + 0x1db8u, stub_one,  PMON_SAFE_NOP); /* IoFlushAdapterBuffers -> TRUE */
    set_native_vector(hal_base + 0x1dc0u, stub_void, PMON_SAFE_NOP); /* IoFreeAdapterChannel */
    set_native_vector(hal_base + 0x1dc8u, stub_void, PMON_SAFE_NOP); /* IoFreeMapRegisters */
    set_native_vector(hal_base + 0x1dd0u, stub_zero, PMON_SAFE_NOP); /* IoMapTransfer -> 0 */
    set_native_vector(hal_base + 0x1dd8u, stub_one,  PMON_SAFE_NOP); /* KdPortGetByte -> CP_GET_NODATA */
    set_native_vector(hal_base + 0x1de0u, stub_one,  PMON_SAFE_NOP); /* KdPortPollByte -> CP_GET_NODATA */
    set_native_vector(hal_base + 0x1de8u, stub_void, PMON_SAFE_NOP); /* KdPortPutByte */
    set_native_vector(hal_base + 0x1df0u, stub_zero, PMON_SAFE_NOP); /* Disarm 0x1df0 spin trap itself */
    set_native_vector(hal_base + 0x5a0u,
                      0x08000000u | (((uintptr_t)m0_zero_page >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd40u,
                      0x08000000u | (((uintptr_t)pmon_text_acquire >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd48u,
                      0x08000000u | (((uintptr_t)pmon_text_query >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x1d98u,
                      0x08000000u | (((uintptr_t)pmon_text_set >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd88u,
                      0x08000000u | (((uintptr_t)m0_hal_display_string >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    r17_hal_irq_resume = hal_base + 0x191cu;
    set_native_vector(hal_base + 0x4a0u,
                      0x08000000u | (((uintptr_t)r17_hal_clean_ip3 >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xd64u,
                      0x08000000u | (((uintptr_t)m0_hal_return_to_firmware >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x1510u,
                      0x08000000u | (((uintptr_t)m2_hal_get_bus_data >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x16c8u,
                      0x08000000u | (((uintptr_t)m2_hal_get_bus_data_by_offset >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x18e0u,
                      0x08000000u | (((uintptr_t)m2_hal_set_bus_data >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0x18e8u,
                      0x08000000u | (((uintptr_t)m2_hal_set_bus_data_by_offset >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xb14u,
                      0x08000000u | (((uintptr_t)m2_hal_translate_bus_address >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xbfcu,
                      0x08000000u | (((uintptr_t)m2_hal_get_interrupt_vector >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xc70u,
                      0x08000000u | (((uintptr_t)m2_hal_enable_irq >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(hal_base + 0xc7cu,
                      0x08000000u | (((uintptr_t)m2_hal_disable_irq >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
}

NT4_BOOT_TEXT static int extract_loader_bases(uint32_t block, uint32_t *out_nt, uint32_t *out_nt_sz,
                                              uint32_t *out_hal, uint32_t *out_hal_sz)
{
    if (!boot_ram_range(block, 0x20u))
        return m0_fail("BLK", block, 0);
    const uint32_t nt_node = peek_word(block);
    if (!boot_ram_range(nt_node, 0x28u))
        return m0_fail("NTN", nt_node, 0);
    const uint32_t hal_node = peek_word(nt_node);
    if (!boot_ram_range(hal_node, 0x28u))
        return m0_fail("HLN", hal_node, 0);
    const uint32_t nt_base  = peek_word(nt_node + 0x18u);
    uint32_t       nt_size  = peek_word(nt_node + 0x20u);
    const uint32_t hal_base = peek_word(hal_node + 0x18u);
    uint32_t       hal_size = peek_word(hal_node + 0x20u);
    if (nt_size == 0u)  nt_size  = 0x00180000u;
    if (hal_size == 0u) hal_size = 0x00020000u;
    if (nt_size < 0x100000u || !boot_ram_range(nt_base, nt_size) ||
        hal_size < 0x2000u || !boot_ram_range(hal_base, hal_size))
        return m0_fail("BASE", nt_base, hal_base);
    *out_nt     = nt_base;
    *out_nt_sz  = nt_size;
    *out_hal    = hal_base;
    *out_hal_sz = hal_size;
    return 1;
}

/* NT4-F07: Complete 49-site dual-word fingerprint table covering EVERY offset in HAL8089B.DLL
 * overwritten by hook_common_hal, JTLB slot expansion (+0x02f8), and IRQ resume (+0x191c). */
static const struct {
    uint16_t rva;
    uint32_t w0;
    uint32_t w1;
} g_hal8089b_sites[] = {
    { 0x02d4u, 0x04110027u, 0x00000000u },
    { 0x02f8u, 0x240b0030u, 0xad0a0000u },
    { 0x03f8u, 0x40086000u, 0x35080001u },
    { 0x04a0u, 0x1000051eu, 0x00000000u },
    { 0x0514u, 0x3c088000u, 0x3c098001u },
    { 0x0538u, 0x3c088000u, 0x3c098001u },
    { 0x055cu, 0x1000ffedu, 0x00000000u },
    { 0x0564u, 0x1000fff4u, 0x00000000u },
    { 0x056cu, 0x3c088000u, 0x3c098001u },
    { 0x0590u, 0x1000ffe0u, 0x00000000u },
    { 0x05a0u, 0x00064300u, 0x3c098000u },
    { 0x0b14u, 0x8fa80010u, 0x8fa90014u },
    { 0x0bfcu, 0x8fa80010u, 0x8fa90014u },
    { 0x0c70u, 0x2484ffe0u, 0x10000374u },
    { 0x0c7cu, 0x2484ffe0u, 0x10000371u },
    { 0x0d40u, 0x03e00008u, 0x00000000u },
    { 0x0d48u, 0x24080050u, 0xac880000u },
    { 0x0d64u, 0x40086000u, 0x2409fffeu },
    { 0x0d88u, 0x03e00008u, 0x00000000u },
    { 0x1510u, 0x24030004u, 0x1483003bu },
    { 0x16c8u, 0x24030004u, 0x10830003u },
    { 0x18e0u, 0x03e00008u, 0x00001025u },
    { 0x18e8u, 0x03e00008u, 0x00001025u },
    { 0x191cu, 0x3c04bfe0u, 0x8c850124u },
    { 0x1d30u, 0x1000002fu, 0x341a0004u },
    { 0x1d38u, 0x1000002du, 0x341a0005u },
    { 0x1d40u, 0x1000002bu, 0x341a0006u },
    { 0x1d48u, 0x10000029u, 0x341a0007u },
    { 0x1d50u, 0x10000027u, 0x341a0009u },
    { 0x1d58u, 0x10000025u, 0x341a000eu },
    { 0x1d60u, 0x10000023u, 0x341a000fu },
    { 0x1d68u, 0x10000021u, 0x341a0011u },
    { 0x1d70u, 0x1000001fu, 0x341a0012u },
    { 0x1d78u, 0x1000001du, 0x341a001cu },
    { 0x1d80u, 0x1000001bu, 0x341a001du },
    { 0x1d88u, 0x10000019u, 0x341a0020u },
    { 0x1d90u, 0x10000017u, 0x341a0022u },
    { 0x1d98u, 0x10000015u, 0x341a0026u },
    { 0x1da0u, 0x10000013u, 0x341a0028u },
    { 0x1da8u, 0x10000011u, 0x341a002cu },
    { 0x1db0u, 0x1000000fu, 0x341a002du },
    { 0x1db8u, 0x1000000du, 0x341a0035u },
    { 0x1dc0u, 0x1000000bu, 0x341a0036u },
    { 0x1dc8u, 0x10000009u, 0x341a0037u },
    { 0x1dd0u, 0x10000007u, 0x341a0038u },
    { 0x1dd8u, 0x10000005u, 0x341a003du },
    { 0x1de0u, 0x10000003u, 0x341a003fu },
    { 0x1de8u, 0x10000001u, 0x341a0040u },
    { 0x1df0u, 0x1000ffffu, 0x00000000u },
};

NT4_BOOT_TEXT static int verify_hal8089b(uint32_t hal_base)
{
    const uint32_t h_pe_off = peek_word(hal_base + 0x3cu);
    if (h_pe_off < 0x40u || h_pe_off > 0x200u || (h_pe_off & 3u))
        return m0_fail("HALPE", h_pe_off, hal_base);
    const uint32_t *hpe = (const uint32_t *)(uintptr_t)(hal_base + h_pe_off);
    if (hpe[0] != 0x00004550u || (hpe[1] & 0xffffu) != 0x0166u || hpe[10] != 0x000002c4u)
        return m0_fail("HALHDR", hpe[0], hpe[10]);

    for (unsigned i = 0; i < sizeof(g_hal8089b_sites) / sizeof(g_hal8089b_sites[0]); ++i) {
        const uint32_t addr = hal_base + g_hal8089b_sites[i].rva;
        if (peek_word(addr) != g_hal8089b_sites[i].w0 ||
            peek_word(addr + 4u) != g_hal8089b_sites[i].w1)
            return m0_fail("HALSIG", addr, peek_word(addr));
    }
    return 1;
}

/* Mode 1: UP NTOSKRNL.EXE (Phase 2 GUI Setup & Installed Desktop). */
NT4_BOOT_TEXT int m0_os_install(uint32_t block)
{
    uint32_t nt_base = 0, nt_size = 0, hal_base = 0, hal_size = 0;
    if (!extract_loader_bases(block, &nt_base, &nt_size, &hal_base, &hal_size))
        return 0;

    /* ==================== Phase A: Zero-Mutation Mandatory Preflight (NT4-R11) ==================== */
    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
    if (prid != 0x6303u)
        return m0_fail("PRID", prid, 0x6303u);

    const uint32_t pe_off = peek_word(nt_base + 0x3cu);
    if (pe_off < 0x40u || pe_off > 0x200u || (pe_off & 3u))
        return m0_fail("PEOFF", pe_off, nt_base);
    const uint32_t *pe = (const uint32_t *)(uintptr_t)(nt_base + pe_off);
    if (pe[0] != 0x00004550u || (pe[1] & 0xffffu) != 0x0166u || pe[2] != NT4_UP_TIMESTAMP ||
        pe[10] != NT4_UP_ENTRY_RVA || pe[22] != NT4_UP_CHECKSUM)
        return m0_fail("PEHDR", pe[2], pe[22]);

    static const struct { uint32_t rva, op; } tlb_sites[] = { NT4_UP_TLB_SITES };
    const unsigned tlb_cnt = sizeof(tlb_sites) / sizeof(tlb_sites[0]);
    for (unsigned i = 0; i < tlb_cnt; ++i) {
        if (peek_word(nt_base + tlb_sites[i].rva) != tlb_sites[i].op ||
            peek_word(nt_base + tlb_sites[i].rva + 4u) != 0u)
            return m0_fail("TLB", nt_base + tlb_sites[i].rva, peek_word(nt_base + tlb_sites[i].rva));
    }

    if (peek_word(nt_base + NT4_UP_FLUSH_RAND_RVA) != 0x40083000u ||
        peek_word(nt_base + NT4_UP_FLUSH_RANGE_RVA) != 0x3c0c8000u ||
        peek_word(nt_base + NT4_UP_JTLB_48_RVA) != 0x24080030u ||
        peek_word(nt_base + NT4_UP_INIT_EPILOG_RVA) != 0x03e00008u ||
        peek_word(nt_base + NT4_UP_INIT_EPILOG_RVA + 4u) != (0x27bd0000u | NT4_UP_INIT_SP_ADJ) ||
        peek_word(nt_base + NT4_UP_LARGE_PAGE_RVA) != 0x8faf00a4u ||
        peek_word(nt_base + NT4_UP_LARGE_PAGE_RVA + 4u) != 0x8fa50084u ||
        peek_word(nt_base + NT4_UP_VIDEO_LP_BRANCH_RVA) != 0x14200073u ||
        peek_word(nt_base + NT4_UP_VIDEO_LP_BRANCH_RVA + 4u) != 0xafad0058u ||
        peek_word(nt_base + NT4_UP_SYSLOAD_VIEW_BR_RVA) != NT4_UP_SYSLOAD_VIEW_BR_ORIG ||
        peek_word(nt_base + NT4_UP_SYSLOAD_VIEW_BR_RVA + 4u) != 0u ||
        peek_word(nt_base + NT4_UP_UTLB1_TMPL_RVA + 0x0cu) != 0x409ae000u ||
        peek_word(nt_base + NT4_UP_GEN_TMPL_RVA) != 0x401a6800u)
        return m0_fail("NTSIG", nt_base, peek_word(nt_base + NT4_UP_INIT_EPILOG_RVA));

    if (!verify_hal8089b(hal_base))
        return 0;

    volatile uint32_t *ex_call = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_UP_EX_CALL_RVA);
    const uint32_t ex_orig = 0x0c000000u | (((nt_base + NT4_UP_EX_TARGET_RVA) >> 2) & 0x03ffffffu);
    const uint32_t ex_repl = 0x0c000000u | (((uintptr_t)nt4_2f_dispatch >> 2) & 0x03ffffffu);
    if (ex_call[-1] != 0x03c03025u || ex_call[1] != 0xafa80010u || *ex_call != ex_orig)
        return m0_fail("EXCALL", *ex_call, ex_orig);

    const uint32_t ioinit_target = nt_base + NT4_UP_IO_INIT_SYSTEM_RVA;
    const uint32_t expected_ioinit_jal = 0x0c000000u | ((ioinit_target >> 2) & 0x03ffffffu);
    if (peek_word(nt_base + NT4_UP_PRE_IOINIT_RVA) != expected_ioinit_jal ||
        peek_word(nt_base + NT4_UP_PRE_IOINIT_RVA + 4u) != 0x8fa40248u ||
        (peek_word(nt_base + NT4_UP_MI_RESERVE_PTES_RVA) >> 16) != 0x27bdu ||
        (peek_word(nt_base + NT4_UP_MI_RELEASE_PTES_RVA) >> 16) != 0x27bdu)
        return m0_fail("PREIO", peek_word(nt_base + NT4_UP_PRE_IOINIT_RVA), expected_ioinit_jal);

    const uint32_t append_target = nt_base + NT4_UP_RTL_APPEND_USTR_RVA;
    const uint32_t expected_jal = 0x0c000000u | ((append_target >> 2) & 0x03ffffffu);
    if (peek_word(nt_base + NT4_UP_PHASE1_SM712_RVA) != expected_jal ||
        peek_word(nt_base + NT4_UP_PHASE1_SM712_RVA + 4u) != 0x24840030u)
        return m0_fail("PH1", peek_word(nt_base + NT4_UP_PHASE1_SM712_RVA), expected_jal);

    if (peek_word(nt_base + NT4_UP_MMLOCKED_K0_BR_RVA) != NT4_UP_MMLOCKED_K0_BR_ORIG ||
        peek_word(nt_base + NT4_UP_MMLOCKED_K0_BR_RVA + 4u) != 0x0061082bu ||
        peek_word(nt_base + NT4_UP_HYPERSPACE_K0_BR_RVA) != NT4_UP_HYPERSPACE_K0_BR_ORIG ||
        peek_word(nt_base + NT4_UP_HYPERSPACE_K0_BR_RVA + 4u) != 0x0201082bu ||
        peek_word(nt_base + NT4_UP_POOL_K0_PFN_RVA) != 0x3c048000u ||
        peek_word(nt_base + NT4_UP_POOL_K0_PFN_RVA + 4u) != NT4_UP_POOL_K0_PFN_W1)
        return m0_fail("V01", peek_word(nt_base + NT4_UP_MMLOCKED_K0_BR_RVA), NT4_UP_MMLOCKED_K0_BR_ORIG);

    /* ==================== Phase B: Commit All Mandatory Patches ==================== */
    nt4_ex_dispatch_target = nt_base + NT4_UP_EX_TARGET_RVA;
    *ex_call = ex_repl;
    sync_native_code(ex_call, false);

    const uint32_t slots = pmon_native_tlb_high_index() >= 48u ? 64u : 48u;
    clean_tlb_slots = slots;
    if (slots == 64u) {
        volatile uint32_t *p1 = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_UP_JTLB_48_RVA);
        volatile uint32_t *p2 = (volatile uint32_t *)(uintptr_t)(hal_base + 0x2f8u);
        *p1 = 0x24080040u; sync_native_code(p1, false);
        *p2 = 0x240b0040u; sync_native_code(p2, false);
    }

    for (unsigned i = 0; i < tlb_cnt; ++i) {
        const uint32_t site = nt_base + tlb_sites[i].rva;
        const uint32_t tramp = emit_tlb_trampoline(i, tlb_sites[i].op, site + 8u);
        set_native_vector(site, 0x08000000u | ((tramp >> 2) & 0x03ffffffu), PMON_SAFE_NOP);
    }
    set_native_vector(nt_base + NT4_UP_FLUSH_RAND_RVA,
                      0x08000000u | (((uintptr_t)nt4_flush_random_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(nt_base + NT4_UP_FLUSH_RANGE_RVA,
                      0x08000000u | (((uintptr_t)nt4_flush_range_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);

    r14_nt_base = nt_base;
    r14_large_page_resume = nt_base + NT4_UP_LARGE_PAGE_RVA + 8u;
    set_native_vector(nt_base + NT4_UP_LARGE_PAGE_RVA,
                      0x08000000u | (((uintptr_t)nt4_clear_large_pages >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    /* Force MmMapVideoDisplay (>64 KiB) onto standard 4 KiB MmMapIoSpace PTEs (Loongson-2F has no 1 MiB JTLB PageMask). */
    {
        volatile uint32_t *v_lp = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_UP_VIDEO_LP_BRANCH_RVA);
        *v_lp = 0x10000073u;
        sync_native_code(v_lp, false);
    }
    /* Route WIN32K.SYS away from 0xDE000000 (PA_alias = 0x1E000000 Bonito dead zone) into
     * standard MiLoadImageSection + LdrRelocateImage in SystemPteSpace (< 0xFBF00000). */
    set_native_vector(nt_base + NT4_UP_SYSLOAD_VIEW_BR_RVA,
                      NT4_UP_SYSLOAD_VIEW_BR_REPL,
                      PMON_SAFE_NOP);
    set_native_vector(nt_base + NT4_UP_INIT_EPILOG_RVA,
                      0x08000000u | (((uintptr_t)r14_clean_ip3 >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);

    /* NT4-V01: In M3 cached mode, route MmMapLockedPages & MiMapPageInHyperSpace 1-page KSEG0
     * shortcuts through coherent SystemPteSpace / HyperSpace TLB PTEs and reclaim stale PFN bits
     * in MiAllocatePoolPages so live CCA=2 aliases never diverge from KSEG0 CCA=3 accesses. */
    if (m3_cache_mode) {
        volatile uint32_t *mml_br = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_UP_MMLOCKED_K0_BR_RVA);
        *mml_br = NT4_UP_MMLOCKED_K0_BR_REPL;
        sync_native_code(mml_br, false);

        volatile uint32_t *hs_br = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_UP_HYPERSPACE_K0_BR_RVA);
        *hs_br = NT4_UP_HYPERSPACE_K0_BR_REPL;
        sync_native_code(hs_br, false);

        r14_pool_kseg0_resume = nt_base + NT4_UP_POOL_K0_PFN_RVA + 8u;
        set_native_vector(nt_base + NT4_UP_POOL_K0_PFN_RVA,
                          0x08000000u | (((uintptr_t)nt4_pool_kseg0_reclaim_up >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    }

    for (unsigned i = 0; i < sizeof(nt4_up_safe_nop_rvas) / sizeof(nt4_up_safe_nop_rvas[0]); ++i) {
        volatile uint32_t *site = (volatile uint32_t *)(uintptr_t)(nt_base + nt4_up_safe_nop_rvas[i]);
        if (*site == 0u) {
            *site = PMON_SAFE_NOP;
            sync_native_code(site, false);
        }
    }

    r14_io_init_system = ioinit_target;
    {
        volatile uint32_t *io_call = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_UP_PRE_IOINIT_RVA);
        *io_call = 0x0c000000u | (((uintptr_t)nt4_pre_ioinit_tramp >> 2) & 0x03ffffffu);
        sync_native_code(io_call, false);
    }

    r14_rtl_append_unicode = append_target;
    {
        volatile uint32_t *p1_call = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_UP_PHASE1_SM712_RVA);
        *p1_call = 0x0c000000u | (((uintptr_t)nt4_phase1_sm712_tramp >> 2) & 0x03ffffffu);
        sync_native_code(p1_call, false);
    }

    hook_common_hal(hal_base);
    m0_diag_set_bases(nt_base, hal_base);
    /* Optional diagnostic banner hook (non-essential to kernel memory/execution safety). */
    if (peek_word(nt_base + NT4_UP_BUGCHECK_RVA) == NT4_UP_BUGCHECK_W0 &&
        peek_word(nt_base + NT4_UP_BUGCHECK_RVA + 4u) == NT4_UP_BUGCHECK_W1) {
        m0_bugcheck_resume = nt_base + NT4_UP_BUGCHECK_RVA + 8u;
        set_native_vector(nt_base + NT4_UP_BUGCHECK_RVA,
                          0x08000000u | (((uintptr_t)nt4_up_bugcheck_tramp >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    }
    sanitize_pe_pdata(nt_base, nt_size, NT4_UP_UTLB1_TMPL_RVA, NT4_UP_UTLB2_TMPL_RVA, NT4_UP_GEN_TMPL_RVA, true);
    sanitize_pe_pdata(hal_base, hal_size, 0u, 0u, 0u, true);
    return 1;
}

/* Mode 2: MP NTKRNLMP.EXE (Text Setup via SETUPLDR). */
NT4_BOOT_TEXT int m0_setup_install(uint32_t block)
{
    uint32_t nt_base = 0, nt_size = 0, hal_base = 0, hal_size = 0;
    if (!extract_loader_bases(block, &nt_base, &nt_size, &hal_base, &hal_size))
        return 0;

    /* ==================== Phase A: Zero-Mutation Mandatory Preflight (NT4-R11) ==================== */
    uint32_t prid;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
    if (prid != 0x6303u)
        return m0_fail("SPRID", prid, 0x6303u);

    const uint32_t pe_off = peek_word(nt_base + 0x3cu);
    if (pe_off < 0x40u || pe_off > 0x200u || (pe_off & 3u))
        return m0_fail("SPEOFF", pe_off, nt_base);
    const uint32_t *pe = (const uint32_t *)(uintptr_t)(nt_base + pe_off);
    if (pe[0] != 0x00004550u || (pe[1] & 0xffffu) != 0x0166u || pe[2] != NT4_MP_TIMESTAMP ||
        pe[10] != NT4_MP_ENTRY_RVA || pe[22] != NT4_MP_CHECKSUM)
        return m0_fail("SPEHDR", pe[2], pe[22]);

    static const struct { uint32_t rva, op; } mp_tlb[] = { NT4_MP_TLB_SITES };
    const unsigned tlb_cnt = sizeof(mp_tlb) / sizeof(mp_tlb[0]);
    for (unsigned i = 0; i < tlb_cnt; ++i) {
        if (peek_word(nt_base + mp_tlb[i].rva) != mp_tlb[i].op ||
            peek_word(nt_base + mp_tlb[i].rva + 4u) != 0u)
            return m0_fail("STLB", nt_base + mp_tlb[i].rva, peek_word(nt_base + mp_tlb[i].rva));
    }

    if (peek_word(nt_base + NT4_MP_FLUSH_RAND_RVA) != 0x40083000u ||
        peek_word(nt_base + NT4_MP_FLUSH_RANGE_RVA) != 0x3c0c8000u ||
        peek_word(nt_base + NT4_MP_JTLB_48_RVA) != 0x24080030u ||
        peek_word(nt_base + NT4_MP_INIT_EPILOG_RVA) != 0x03e00008u ||
        peek_word(nt_base + NT4_MP_INIT_EPILOG_RVA + 4u) != (0x27bd0000u | NT4_MP_INIT_SP_ADJ) ||
        peek_word(nt_base + NT4_MP_LARGE_PAGE_RVA) != 0x8faf00a4u ||
        peek_word(nt_base + NT4_MP_LARGE_PAGE_RVA + 4u) != 0x8fa50084u ||
        peek_word(nt_base + NT4_MP_VIDEO_LP_BRANCH_RVA) != 0x14200073u ||
        peek_word(nt_base + NT4_MP_VIDEO_LP_BRANCH_RVA + 4u) != 0xafad0058u ||
        peek_word(nt_base + NT4_MP_UTLB1_TMPL_RVA + 0x1cu) != 0x409ae000u ||
        peek_word(nt_base + NT4_MP_GEN_TMPL_RVA) != 0x401a6800u)
        return m0_fail("SNTS", nt_base, peek_word(nt_base + NT4_MP_INIT_EPILOG_RVA));

    if (!verify_hal8089b(hal_base))
        return 0;

    volatile uint32_t *ex_call = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_MP_EX_CALL_RVA);
    const uint32_t ex_orig = 0x0c000000u | (((nt_base + NT4_MP_EX_TARGET_RVA) >> 2) & 0x03ffffffu);
    const uint32_t ex_repl = 0x0c000000u | (((uintptr_t)nt4_2f_dispatch >> 2) & 0x03ffffffu);
    if (ex_call[-1] != 0x03c03025u || ex_call[1] != 0xafa80010u || *ex_call != ex_orig)
        return m0_fail("SEXC", *ex_call, ex_orig);

    if (peek_word(nt_base + NT4_MP_MMLOCKED_K0_BR_RVA) != NT4_MP_MMLOCKED_K0_BR_ORIG ||
        peek_word(nt_base + NT4_MP_MMLOCKED_K0_BR_RVA + 4u) != 0x0061082bu ||
        peek_word(nt_base + NT4_MP_HYPERSPACE_K0_BR_RVA) != NT4_MP_HYPERSPACE_K0_BR_ORIG ||
        peek_word(nt_base + NT4_MP_HYPERSPACE_K0_BR_RVA + 4u) != 0x0201082bu ||
        peek_word(nt_base + NT4_MP_POOL_K0_PFN_RVA) != 0x3c048000u ||
        peek_word(nt_base + NT4_MP_POOL_K0_PFN_RVA + 4u) != NT4_MP_POOL_K0_PFN_W1)
        return m0_fail("SV01", peek_word(nt_base + NT4_MP_MMLOCKED_K0_BR_RVA), NT4_MP_MMLOCKED_K0_BR_ORIG);

    /* ==================== Phase B: Commit All Mandatory Patches ==================== */
    nt4_ex_dispatch_target = nt_base + NT4_MP_EX_TARGET_RVA;
    *ex_call = ex_repl;
    sync_native_code(ex_call, false);

    const uint32_t slots = pmon_native_tlb_high_index() >= 48u ? 64u : 48u;
    clean_tlb_slots = slots;
    if (slots == 64u) {
        volatile uint32_t *p1 = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_MP_JTLB_48_RVA);
        volatile uint32_t *p2 = (volatile uint32_t *)(uintptr_t)(hal_base + 0x2f8u);
        *p1 = 0x24080040u; sync_native_code(p1, false);
        *p2 = 0x240b0040u; sync_native_code(p2, false);
    }

    for (unsigned i = 0; i < tlb_cnt; ++i) {
        const uint32_t site = nt_base + mp_tlb[i].rva;
        const uint32_t tramp = emit_tlb_trampoline(i, mp_tlb[i].op, site + 8u);
        set_native_vector(site, 0x08000000u | ((tramp >> 2) & 0x03ffffffu), PMON_SAFE_NOP);
    }
    set_native_vector(nt_base + NT4_MP_FLUSH_RAND_RVA,
                      0x08000000u | (((uintptr_t)nt4_flush_random_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(nt_base + NT4_MP_FLUSH_RANGE_RVA,
                      0x08000000u | (((uintptr_t)nt4_flush_range_tlb >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    set_native_vector(nt_base + NT4_MP_INIT_EPILOG_RVA,
                      0x08000000u | (((uintptr_t)pmon_clean_ip3 >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);

    r14_nt_base = nt_base;
    r14_large_page_resume = nt_base + NT4_MP_LARGE_PAGE_RVA + 8u;
    set_native_vector(nt_base + NT4_MP_LARGE_PAGE_RVA,
                      0x08000000u | (((uintptr_t)nt4_clear_large_pages >> 2) & 0x03ffffffu),
                      PMON_SAFE_NOP);
    /* Force MP MmMapVideoDisplay (>64 KiB) onto standard 4 KiB MmMapIoSpace PTEs. */
    {
        volatile uint32_t *v_lp = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_MP_VIDEO_LP_BRANCH_RVA);
        *v_lp = 0x10000073u;
        sync_native_code(v_lp, false);
    }

    if (m3_cache_mode) {
        volatile uint32_t *mml_br = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_MP_MMLOCKED_K0_BR_RVA);
        *mml_br = NT4_MP_MMLOCKED_K0_BR_REPL;
        sync_native_code(mml_br, false);

        volatile uint32_t *hs_br = (volatile uint32_t *)(uintptr_t)(nt_base + NT4_MP_HYPERSPACE_K0_BR_RVA);
        *hs_br = NT4_MP_HYPERSPACE_K0_BR_REPL;
        sync_native_code(hs_br, false);

        r14_pool_kseg0_resume = nt_base + NT4_MP_POOL_K0_PFN_RVA + 8u;
        set_native_vector(nt_base + NT4_MP_POOL_K0_PFN_RVA,
                          0x08000000u | (((uintptr_t)nt4_pool_kseg0_reclaim_mp >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    }

    for (unsigned i = 0; i < sizeof(nt4_mp_safe_nop_rvas) / sizeof(nt4_mp_safe_nop_rvas[0]); ++i) {
        volatile uint32_t *site = (volatile uint32_t *)(uintptr_t)(nt_base + nt4_mp_safe_nop_rvas[i]);
        if (*site == 0u) {
            *site = PMON_SAFE_NOP;
            sync_native_code(site, false);
        }
    }

    hook_common_hal(hal_base);
    m0_diag_set_bases(nt_base, hal_base);
    /* Optional diagnostic banner hook (non-essential to kernel memory/execution safety). */
    if (peek_word(nt_base + NT4_MP_BUGCHECK_RVA) == NT4_MP_BUGCHECK_W0 &&
        peek_word(nt_base + NT4_MP_BUGCHECK_RVA + 4u) == NT4_MP_BUGCHECK_W1) {
        m0_bugcheck_resume = nt_base + NT4_MP_BUGCHECK_RVA + 8u;
        set_native_vector(nt_base + NT4_MP_BUGCHECK_RVA,
                          0x08000000u | (((uintptr_t)nt4_mp_bugcheck_tramp >> 2) & 0x03ffffffu),
                          PMON_SAFE_NOP);
    }
    sanitize_pe_pdata(nt_base, nt_size, NT4_MP_UTLB1_TMPL_RVA, NT4_MP_UTLB2_TMPL_RVA, NT4_MP_GEN_TMPL_RVA, true);
    sanitize_pe_pdata(hal_base, hal_size, 0u, 0u, 0u, true);
    return 1;
}

int pmon_native_check_source(struct arc_fat_file_system *files)
{
    (void)files;
    return 0;
}

int32_t pmon_native_sector_read(void *context, uint32_t lba, uint8_t *sector)
{
    return arc_qemu_ide_read(context, lba, sector);
}

int pmon_native_status_at_load(uint32_t start, uint32_t end, uint32_t entry, uint32_t pages)
{
    (void)pages;
    if (m0_boot_mode == 1u) {
        volatile uint32_t *call = (volatile uint32_t *)(uintptr_t)NT4_OSLOADER_HANDOFF_VA;
        if (entry != NT4_OSLOADER_ENTRY || call[0] != NT4_OSLOADER_HANDOFF_INSN || call[1] != 0u)
            return 0x16;
        call[0] = 0x0c000000u | (((uintptr_t)m0_os_kernel_handoff >> 2) & 0x03ffffffu);
        call[1] = PMON_SAFE_NOP;
    } else {
        volatile uint32_t *call = (volatile uint32_t *)(uintptr_t)NT4_SETUPLDR_HANDOFF_VA;
        if (entry != NT4_SETUPLDR_ENTRY || call[0] != NT4_SETUPLDR_HANDOFF_INSN || call[1] != 0u)
            return 0x16;
        call[0] = 0x0c000000u | (((uintptr_t)m0_setup_kernel_handoff >> 2) & 0x03ffffffu);
        call[1] = PMON_SAFE_NOP;
    }
    for (uint32_t at = start; at < end; at += 32u)
        __asm__ volatile("cache 0x15,0(%0)\n\tcache 0x17,0(%0)" :: "r"(at) : "memory");
    __asm__ volatile("sync" ::: "memory");
    pmon_native_sweep_instruction();
    return 0;
}

static bool read_pmon_ram(void *context, uint32_t address, uint8_t *bytes, size_t length)
{
    (void)context;
    const volatile uint8_t *source = (const volatile uint8_t *)(uintptr_t)address;
    for (size_t i = 0; i < length; ++i)
        bytes[i] = source[i];
    return true;
}

/* Loongson-2F CPU-to-DDR Crossbar address window helpers (PA 0x3FF00000..0x3FF00058).
 * Uses 64-bit XKPHYS uncached (0x9000_0000_0000_0000 | phys_lo) with CP0.Status.KX=1, IE=0
 * and atomic 64-bit ld/sd (.set mips3; .set gp=64) matching Loongson-2F 64-bit crossbar bus. */
struct ls2f_xbar_win {
    uint64_t base;
    uint64_t mask;
    uint64_t mmap;
};

static uint64_t ls2f_read_xbar_u64(uint32_t phys_lo)
{
    uint32_t lo = 0u, hi = 0u;
    uint32_t sr_old = 0u, sr_new = 0u, xk_reg = 0u;
    __asm__ volatile(
        ".set push\n\t"
        ".set mips3\n\t"
        ".set gp=64\n\t"
        ".set noreorder\n\t"
        ".set noat\n\t"
        "mfc0   %[old], $12\n\t"
        "ori    %[nw], %[old], 0x81\n\t"
        "xori   %[nw], %[nw], 0x01\n\t"
        "mtc0   %[nw], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        "lui    %[xk], 0x9000\n\t"
        "dsll32 %[xk], %[xk], 0\n\t"
        "dsll32 %[lo], %[pa], 0\n\t"
        "dsrl32 %[lo], %[lo], 0\n\t"
        "or     %[xk], %[xk], %[lo]\n\t"
        "ld     %[lo], 0(%[xk])\n\t"
        "dsra32 %[hi], %[lo], 0\n\t"
        "sll    %[lo], %[lo], 0\n\t"
        "move   %[xk], $zero\n\t"
        "mtc0   %[old], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        ".set pop\n\t"
        : [lo] "=&r"(lo), [hi] "=&r"(hi), [old] "=&r"(sr_old),
          [nw] "=&r"(sr_new), [xk] "=&r"(xk_reg)
        : [pa] "r"(phys_lo)
        : "memory");
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

static void ls2f_write_xbar_u64(uint32_t phys_lo, uint64_t val)
{
    const uint32_t lo = (uint32_t)(val & 0xffffffffULL);
    const uint32_t hi = (uint32_t)(val >> 32);
    uint32_t sr_old = 0u, sr_new = 0u, xk_reg = 0u, tmp = 0u, v64 = 0u;
    __asm__ volatile(
        ".set push\n\t"
        ".set mips3\n\t"
        ".set gp=64\n\t"
        ".set noreorder\n\t"
        ".set noat\n\t"
        "mfc0   %[old], $12\n\t"
        "ori    %[nw], %[old], 0x81\n\t"
        "xori   %[nw], %[nw], 0x01\n\t"
        "mtc0   %[nw], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        "lui    %[xk], 0x9000\n\t"
        "dsll32 %[xk], %[xk], 0\n\t"
        "dsll32 %[tmp], %[pa], 0\n\t"
        "dsrl32 %[tmp], %[tmp], 0\n\t"
        "or     %[xk], %[xk], %[tmp]\n\t"
        "dsll32 %[v64], %[hi], 0\n\t"
        "dsll32 %[tmp], %[lo], 0\n\t"
        "dsrl32 %[tmp], %[tmp], 0\n\t"
        "or     %[v64], %[v64], %[tmp]\n\t"
        "sd     %[v64], 0(%[xk])\n\t"
        "sync\n\t"
        "move   %[v64], $zero\n\t"
        "move   %[tmp], $zero\n\t"
        "move   %[xk], $zero\n\t"
        "mtc0   %[old], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        ".set pop\n\t"
        : [old] "=&r"(sr_old), [nw] "=&r"(sr_new),
          [xk] "=&r"(xk_reg), [tmp] "=&r"(tmp), [v64] "=&r"(v64)
        : [pa] "r"(phys_lo), [lo] "r"(lo), [hi] "r"(hi)
        : "memory");
}

static uint32_t ls2f_xkphys_read_u32(uint32_t phys_lo)
{
    uint32_t val = 0u, sr_old = 0u, sr_new = 0u, xk_reg = 0u, tmp = 0u;
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        ".set noat\n\t"
        "mfc0   %[old], $12\n\t"
        "ori    %[nw], %[old], 0x81\n\t"
        "xori   %[nw], %[nw], 0x01\n\t"
        "mtc0   %[nw], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        "lui    %[xk], 0x9000\n\t"
        "dsll32 %[xk], %[xk], 0\n\t"
        "dsll32 %[tmp], %[pa], 0\n\t"
        "dsrl32 %[tmp], %[tmp], 0\n\t"
        "or     %[xk], %[xk], %[tmp]\n\t"
        "lw     %[val], 0(%[xk])\n\t"
        "mtc0   %[old], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        ".set pop\n\t"
        : [val] "=&r"(val), [old] "=&r"(sr_old), [nw] "=&r"(sr_new),
          [xk] "=&r"(xk_reg), [tmp] "=&r"(tmp)
        : [pa] "r"(phys_lo)
        : "memory");
    return val;
}

static void ls2f_xkphys_write_u32(uint32_t phys_lo, uint32_t val)
{
    uint32_t sr_old = 0u, sr_new = 0u, xk_reg = 0u, tmp = 0u;
    __asm__ volatile(
        ".set push\n\t"
        ".set noreorder\n\t"
        ".set noat\n\t"
        "mfc0   %[old], $12\n\t"
        "ori    %[nw], %[old], 0x81\n\t"
        "xori   %[nw], %[nw], 0x01\n\t"
        "mtc0   %[nw], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        "lui    %[xk], 0x9000\n\t"
        "dsll32 %[xk], %[xk], 0\n\t"
        "dsll32 %[tmp], %[pa], 0\n\t"
        "dsrl32 %[tmp], %[tmp], 0\n\t"
        "or     %[xk], %[xk], %[tmp]\n\t"
        "sw     %[val], 0(%[xk])\n\t"
        "sync\n\t"
        "mtc0   %[old], $12\n\t"
        "or     $at, $at, $zero\n\t"
        "or     $at, $at, $zero\n\t"
        ".set pop\n\t"
        : [old] "=&r"(sr_old), [nw] "=&r"(sr_new),
          [xk] "=&r"(xk_reg), [tmp] "=&r"(tmp)
        : [pa] "r"(phys_lo), [val] "r"(val)
        : "memory");
}

/* Simultaneous non-destructive 3-point probe (first, mid, last page) with dual complement
 * patterns to detect unbacked bus, internal holes, and address-line aliasing/wrap. */
static bool ls2f_probe_highmem_multipoint(uint32_t base_lo, uint32_t size_mb)
{
    if (size_mb < 3u || size_mb > 1792u)
        return false;
    const uint32_t addrs[3] = {
        base_lo,
        base_lo + ((size_mb >> 1) << 20),
        base_lo + (size_mb << 20) - 4096u
    };
    const uint32_t pats[3] = { 0x5a3c96e1u, 0x6b4da7f2u, 0x7c5eb803u };
    uint32_t orig[3];
    for (unsigned i = 0u; i < 3u; ++i)
        orig[i] = ls2f_xkphys_read_u32(addrs[i]);

    bool ok = true;
    for (unsigned i = 0u; i < 3u; ++i)
        ls2f_xkphys_write_u32(addrs[i], pats[i]);
    for (unsigned i = 0u; i < 3u; ++i) {
        if (ls2f_xkphys_read_u32(addrs[i]) != pats[i])
            ok = false;
    }
    if (ok) {
        for (unsigned i = 0u; i < 3u; ++i)
            ls2f_xkphys_write_u32(addrs[i], ~pats[i]);
        for (unsigned i = 0u; i < 3u; ++i) {
            if (ls2f_xkphys_read_u32(addrs[i]) != ~pats[i])
                ok = false;
        }
    }
    for (unsigned i = 3u; i > 0u; --i)
        ls2f_xkphys_write_u32(addrs[i - 1u], orig[i - 1u]);
    return ok;
}

/* Loongson-2F Datasheet §2.1.6 crossbar implements a 40-bit physical address space
 * (bits [39:20] in BASE/MASK/MMAP; bits [63:40] read as 0 on real Loongson-2F silicon,
 * or 0xFFFFFFFF on 64-bit sign-extended emulators). Validate contiguous 1 MiB..2 GiB
 * masks across 32-, 40-, and 64-bit upper-bit encodings. */
static bool ls2f_valid_xbar_mask(uint64_t mask, uint64_t *inv_out)
{
    if (mask == 0ULL || (mask & 0xfffffULL) != 0ULL)
        return false;
    const uint32_t hi = (uint32_t)(mask >> 32);
    if (hi != 0xffffffffu && hi != 0x000000ffu && hi != 0x00000000u)
        return false;
    const uint32_t lo = (uint32_t)(mask & 0xffffffffULL);
    const uint32_t inv_lo = ~lo;
    if ((inv_lo & (inv_lo + 1u)) != 0u)
        return false;
    *inv_out = (uint64_t)inv_lo;
    return true;
}

/* Strict Loongson-2F Datasheet §2.1.6 single-MiB crossbar resolution:
 *  - Window hit:  (PA & MASK) == BASE  (in hardware priority order WIN0..WIN3)
 *  - Output addr: (PA & ~MASK) | (MMAP & ~0xFFFFFULL)
 *  - Rejects non-contiguous masks, unaligned BASE, overlapping MMAP bits in ~MASK,
 *    and non-DDR target ports. */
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
    uint64_t inv = 0ULL;
    if (!ls2f_valid_xbar_mask(wins[w].mask, &inv))
        return false;
    const uint64_t base = wins[w].base;
    const uint64_t mmap = wins[w].mmap;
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

/* Verify BOTH low 256 MiB RAM [0, 0x10000000) and high RAM [cpu_base, cpu_base + size_mb):
 *  - Low 256 MiB must resolve contiguously to DDR port 0 at [low_ddr_start, low_ddr_end).
 *  - High RAM must resolve contiguously to DDR port 0 in [0x10000000, 0x100000000),
 *    completely disjoint from the live low-RAM DDR range [low_ddr_start, low_ddr_end). */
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
            return false; /* Cross-window alias with low 256 MiB RAM DDR range */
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
    /* Only permit reprogramming WIN3 if it is:
     *  (a) already an 8089B 0x80000000 DDR high-memory window, OR
     *  (b) the Loongson-2F / Yeeloong 8089B PMON unused 1 MiB reset placeholder at
     *      BASE=0xFFFFFFFF_F0000000 (or 0x...FFF00000), MASK=0x...FFF00000,
     *      MMAP=0 (DDR port 0, offset 0).
     * Never touch low-RAM, PCI, or unrelated active high-address windows. */
    uint64_t inv = 0ULL;
    if (!ls2f_valid_xbar_mask(w3->mask, &inv))
        return false;
    if ((w3->base & inv) != 0ULL || (w3->mmap & 3ULL) != 0ULL)
        return false;
    if (w3->base == 0x80000000ULL)
        return true;
    const uint32_t b_hi = (uint32_t)(w3->base >> 32);
    const uint32_t b_lo = (uint32_t)(w3->base & 0xffffffffULL);
    return ((b_lo == 0xf0000000u || b_lo == 0xfff00000u) &&
            (b_hi == 0xffffffffu || b_hi == 0x000000ffu || b_hi == 0u) &&
            inv == 0x000fffffULL && (w3->mmap & ~0xfffffULL) == 0ULL);
}

static void ls2f_read_all_xbar_wins(struct ls2f_xbar_win wins[4])
{
    for (unsigned i = 0u; i < 4u; ++i) {
        wins[i].base = ls2f_read_xbar_u64(0x3ff00000u + i * 8u);
        wins[i].mask = ls2f_read_xbar_u64(0x3ff00020u + i * 8u);
        wins[i].mmap = ls2f_read_xbar_u64(0x3ff00040u + i * 8u);
    }
}

struct ls2f_xbar_diag {
    uint32_t reason;
    uint32_t w0_mask_hi;
    uint32_t w0_mask_lo;
    uint32_t w3_base_hi;
    uint32_t w3_base_lo;
    uint32_t w3_mask_lo;
    uint32_t w3_mmap_lo;
};

/* Returns:
 *   1 = PMON window already valid & live (XBAR=OK)
 *   2 = programmed CPU_WIN3 & verified live (XBAR=SET)
 *   0 = unavailable / verification failed, WIN3 untouched or verified cleanly restored (XBAR=OFF)
 *   3 = WIN3 rollback readback mismatch (XBAR=ROLLBACK_FAIL; caller MUST abort boot) */
static uint32_t ls2f_ensure_highmem_window(uint32_t memsize_mb, uint32_t highmem_mb,
                                           struct ls2f_xbar_diag *diag)
{
    struct ls2f_xbar_win wins[4];
    ls2f_read_all_xbar_wins(wins);
    if (diag) {
        diag->reason     = 0u;
        diag->w0_mask_hi = (uint32_t)(wins[0].mask >> 32);
        diag->w0_mask_lo = (uint32_t)(wins[0].mask & 0xffffffffULL);
        diag->w3_base_hi = (uint32_t)(wins[3].base >> 32);
        diag->w3_base_lo = (uint32_t)(wins[3].base & 0xffffffffULL);
        diag->w3_mask_lo = (uint32_t)(wins[3].mask & 0xffffffffULL);
        diag->w3_mmap_lo = (uint32_t)(wins[3].mmap & 0xffffffffULL);
    }
    const bool init_win_ok = ls2f_verify_highmem_windows(wins, 0x90000000ULL, highmem_mb);
    if (init_win_ok && ls2f_probe_highmem_multipoint(0x90000000u, highmem_mb))
        return 1u;
    const uint32_t init_fail = init_win_ok ? 0x02u : 0x01u;

    if (!ls2f_win3_safe_to_reprogram(&wins[3])) {
        if (diag) diag->reason = 0x10u | init_fail;
        return 0u;
    }

    /* Match Linux arch/mips/loongson2ef/common/mem.c: map CPU_WIN3 at 0x80000000
     * with smallest power-of-two size covering (memsize + highmem) MiB (max 2 GiB). */
    const uint64_t total_bytes = (uint64_t)(memsize_mb + highmem_mb) << 20;
    uint64_t win_bytes = 0x20000000ULL; /* 512 MiB min */
    while (win_bytes < total_bytes && win_bytes < 0x80000000ULL)
        win_bytes <<= 1;
    const uint64_t win_mask = ~(win_bytes - 1ULL);

    /* Try DDR MMAP=0x80000000 (Linux mem.c) first, then MMAP=0x00000000 (DDR offset 0). */
    static const uint64_t k_mmaps[2] = { 0x80000000ULL, 0x00000000ULL };
    uint32_t try_diag = 0x20u | init_fail;
    for (unsigned t = 0u; t < 2u; ++t) {
        ls2f_write_xbar_u64(0x3ff00038u, 0ULL);                /* Disable WIN3 first */
        ls2f_write_xbar_u64(0x3ff00018u, 0x80000000ULL);       /* CPU_WIN3_BASE */
        ls2f_write_xbar_u64(0x3ff00058u, k_mmaps[t]);          /* CPU_WIN3_MMAP (port 0 = DDR) */
        ls2f_write_xbar_u64(0x3ff00038u, win_mask);            /* CPU_WIN3_MASK (40-bit) */

        /* Read back all 4 crossbar windows, verify exact WIN3 programming & full range. */
        struct ls2f_xbar_win rb[4];
        ls2f_read_all_xbar_wins(rb);
        uint64_t rb_inv = 0ULL;
        const bool rb_ok =
            rb[3].base == 0x80000000ULL &&
            ls2f_valid_xbar_mask(rb[3].mask, &rb_inv) &&
            (rb[3].mask & 0xffffffffULL) == (win_mask & 0xffffffffULL) &&
            (rb[3].mmap & ~0xfffffULL) == k_mmaps[t] && (rb[3].mmap & 3ULL) == 0ULL;
        if (!rb_ok) {
            try_diag = 0x30u | (t << 2) | init_fail;
            continue;
        }
        if (!ls2f_verify_highmem_windows(rb, 0x90000000ULL, highmem_mb)) {
            try_diag = 0x40u | (t << 2) | init_fail;
            continue;
        }
        if (!ls2f_probe_highmem_multipoint(0x90000000u, highmem_mb)) {
            try_diag = 0x50u | (t << 2) | init_fail;
            continue;
        }
        return 2u;
    }
    if (diag) diag->reason = try_diag;
    /* Restore original WIN3 and verify all three registers (BASE/MASK/MMAP) on readback. */
    ls2f_write_xbar_u64(0x3ff00038u, 0ULL);
    ls2f_write_xbar_u64(0x3ff00018u, wins[3].base);
    ls2f_write_xbar_u64(0x3ff00058u, wins[3].mmap);
    ls2f_write_xbar_u64(0x3ff00038u, wins[3].mask);
    const uint64_t rb_base = ls2f_read_xbar_u64(0x3ff00018u);
    const uint64_t rb_mask = ls2f_read_xbar_u64(0x3ff00038u);
    const uint64_t rb_mmap = ls2f_read_xbar_u64(0x3ff00058u);
    if (rb_base != wins[3].base || rb_mask != wins[3].mask || rb_mmap != wins[3].mmap)
        return 3u;
    return 0u;
}

void pmon_native_main(uint32_t envp, uint32_t firmware)
{
    static struct pmon_strings environment;
    static const struct pmon_memory memory = {0x0ff00000u, 0x10000000u, read_pmon_ram, 0};
    if (pmon_read_envp(&memory, envp, &environment) != PMON_OK)
        return;
    const int32_t memsize = pmon_environment_number(&environment, "memsize");
    if (memsize != 256)
        return;
    int32_t highmem = pmon_environment_number(&environment, "highmemsize");
    if (highmem < 0)
        highmem = 0;
    uint32_t viewport;
    if (pmon_console_open(firmware, &viewport))
        return;
    nt4_boot_puts("[NT4-8089B] R2 Bootloader (Loongson-2F)\r\n  [1/5] CS5536 USB cache...");
    m2_init_cs5536_usb_cache();
    /* Validate & sign PMON high-memory handoff (RAM-01): publish VALID=1 ONLY after
     * PRId==0x6303, CS5536 presence, standard DDR2 size, Loongson-2F §2.1.6 crossbar
     * verification (including low/high DDR disjointness & readback), and 3-point probe pass. */
    uint32_t prid = 0u;
    __asm__ volatile("mfc0 %0,$15" : "=r"(prid));
    const uint32_t h_base_lo = 0x90000000u;
    const uint32_t h_base_hi = 0u;
    uint32_t cand_mb = ((prid & 0xffffu) == 0x6303u && highmem > 0 &&
                        m0_is_valid_loongson2f_highmem((uint32_t)highmem))
                       ? (uint32_t)highmem : 0u;
    const bool cs5536_ok = (M0_DIAG->cs5536_valid[0] != 0u || M0_DIAG->cs5536_valid[1] != 0u);
    uint32_t xbar_rc = 0u;
    struct ls2f_xbar_diag xdiag = {0u, 0u, 0u, 0u, 0u, 0u, 0u};
    if (cand_mb > 0u && cs5536_ok)
        xbar_rc = ls2f_ensure_highmem_window((uint32_t)memsize, cand_mb, &xdiag);
    else if (cand_mb > 0u)
        xdiag.reason = 0x80u; /* cs5536_ok == false */
    const bool xbar_valid  = (xbar_rc == 1u || xbar_rc == 2u);
    const uint32_t h_mb    = xbar_valid ? cand_mb : 0u;
    const uint32_t h_flags = xbar_valid ? M0_HMEM_FLAG_VALID : 0u;
    M0_DIAG->memsize_mb       = (uint32_t)memsize;
    M0_DIAG->highmem_mb       = h_mb;
    M0_DIAG->highmem_base_lo  = (h_mb > 0u) ? h_base_lo : 0u;
    M0_DIAG->highmem_base_hi  = h_base_hi;
    M0_DIAG->highmem_magic    = M0_HMEM_MAGIC;
    M0_DIAG->highmem_version  = M0_HMEM_VERSION;
    M0_DIAG->highmem_flags    = h_flags;
    M0_DIAG->highmem_checksum = m0_hmem_checksum(M0_HMEM_MAGIC, M0_HMEM_VERSION, h_flags,
                                                 (uint32_t)memsize, h_mb,
                                                 (h_mb > 0u) ? h_base_lo : 0u, h_base_hi);
    if (xbar_rc == 3u) {
        nt4_boot_puts(" FAIL (XBAR=ROLLBACK_FAIL)\r\n[NT4-8089B] BOOT ABORT rc=0x58424152\r\n");
        return;
    }
    nt4_boot_puts(" OK");
    if (cand_mb > 0u) {
        nt4_boot_hex(" (HighRAM MiB=0x", cand_mb);
        if (xbar_rc == 1u) {
            nt4_boot_puts(" XBAR=OK)");
        } else if (xbar_rc == 2u) {
            nt4_boot_puts(" XBAR=SET)");
        } else {
            nt4_boot_hex(" XBAR=OFF r=0x", xdiag.reason);
            nt4_boot_hex(" w0=", xdiag.w0_mask_hi);
            nt4_boot_hex(":", xdiag.w0_mask_lo);
            nt4_boot_hex(" w3=", xdiag.w3_base_hi);
            nt4_boot_hex(":", xdiag.w3_base_lo);
            nt4_boot_hex("/", xdiag.w3_mask_lo);
            nt4_boot_hex("/", xdiag.w3_mmap_lo);
            nt4_boot_puts(")");
        }
    }
    nt4_boot_puts("\r\n");
    const int rc = nt4_arc_main();
    nt4_boot_hex("\r\n[NT4-8089B] BOOT ABORT rc=0x", (uint32_t)rc);
    nt4_boot_puts("\r\n");
}
